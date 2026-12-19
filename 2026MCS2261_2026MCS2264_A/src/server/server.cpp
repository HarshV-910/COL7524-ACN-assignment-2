#include "config.hpp"
#include "protocol.hpp"
#include "socket_utils.hpp"
#include "seed_control.hpp"
#include <fstream>
#include <filesystem>
#include "server_options.hpp"
#include "server_runtime.hpp"
#include "request_handler.hpp"

#include <arpa/inet.h>

#include <chrono>
#include <csignal>
#include <cerrno>
#include <iostream>
#include <memory>
#include <thread>
#include <vector>

#include <sys/socket.h>

namespace
{
    bool isSafeFilename(const std::string &name)
    {
        if (name.empty()) return false;
        return name.find('/') == std::string::npos &&
               name.find('\\') == std::string::npos &&
               name != "." && name != "..";
    }

    std::size_t getRequestSize(
        const RequestHeader &request,
        const std::string &fileDirectory,
        std::string &error)
    {
        error.clear();

        if (request.type == RequestType::PUT)
        {
            return request.bytes;
        }

        if (request.type == RequestType::GET)
        {
            std::filesystem::path filePath =
                std::filesystem::path(fileDirectory) / request.name;

            std::error_code fileError;

            if (
                !std::filesystem::exists(
                    filePath,
                    fileError))
            {
                error = "file not found";

                return 0;
            }

            std::uintmax_t size =
                std::filesystem::file_size(
                    filePath,
                    fileError);

            if (fileError)
            {
                error =
                    "failed to determine file size";

                return 0;
            }

            return static_cast<std::size_t>(size);
        }

        return 0;
    }
    std::atomic<bool> g_running{true};

    void handleSignal(int)
    {
        g_running.store(false);
    }

    void processConnection(
        int clientFd,
        ServerRuntime &runtime)
    {
        try
        {
            setReceiveTimeout(clientFd, 5000);

            std::string header;
            std::string extraBytes;

            if (!receiveHeader(clientFd, header, extraBytes))
            {
                closeSocket(clientFd);
                return;
            }

            RequestHeader request;
            std::string error;
            if (!parseRequestHeader(header, request, error))
            {
                sendAll(clientFd, makeErrorResponse(error));
                closeSocket(clientFd);
                return;
            }

            if (request.type == RequestType::HEALTH)
            {
                sendAll(clientFd, makeOkResponse(runtime.scheduler.size()));
                closeSocket(clientFd);
                return;
            }

            if (!isSafeFilename(request.name))
            {
                sendAll(clientFd, makeErrorResponse("invalid filename"));
                closeSocket(clientFd);
                return;
            }

            std::string sizeError;
            std::size_t requestSize = getRequestSize(request, runtime.fileDirectory, sizeError);
            if (!sizeError.empty())
            {
                sendAll(clientFd, makeErrorResponse(sizeError));
                closeSocket(clientFd);
                return;
            }

            auto scheduledRequest = std::make_shared<ScheduledRequest>();
            scheduledRequest->id = runtime.nextRequestId.fetch_add(1);
            scheduledRequest->clientFd = clientFd;
            scheduledRequest->request = request;
            scheduledRequest->extraBytes = std::move(extraBytes);
            if (request.type == RequestType::GET)
            {
                std::ifstream input(
                    std::filesystem::path(runtime.fileDirectory) / request.name,
                    std::ios::binary);
                if (!input)
                {
                    sendAll(clientFd, makeErrorResponse("file not found"));
                    closeSocket(clientFd);
                    return;
                }
                input.seekg(0, std::ios::end);
                const std::streamsize size = input.tellg();
                input.seekg(0, std::ios::beg);
                if (size < 0)
                {
                    sendAll(clientFd, makeErrorResponse("failed to determine file size"));
                    closeSocket(clientFd);
                    return;
                }
                scheduledRequest->transferData.resize(static_cast<std::size_t>(size));
                if (size > 0)
                    input.read(scheduledRequest->transferData.data(), size);
                if (!input.good() && !input.eof())
                {
                    sendAll(clientFd, makeErrorResponse("failed to read file"));
                    closeSocket(clientFd);
                    return;
                }
                requestSize = scheduledRequest->transferData.size();
            }

            scheduledRequest->totalBytes = requestSize;
            scheduledRequest->remainingBytes = requestSize;

            // `client load` marks only its initial seed phase through a
            // local, process-validated marker. This is internal coordination
            // and never changes the GET/PUT/HEALTH wire protocol.
            if (request.type == RequestType::PUT)
            {
                scheduledRequest->isSeeding =
                    isSeedPhaseActive(runtime.serverPort);
            }

            // A18: arrival is the moment the fully parsed request is ready
            // to enter the admitted-request queue.
            scheduledRequest->arrivalTime = std::chrono::steady_clock::now();
            runtime.scheduler.addRequest(scheduledRequest);
        }
        catch (...)
        {
            closeSocket(clientFd);
        }
    }

    void workerLoop(
        ServerRuntime &runtime)
    {
        while (true)
        {
            std::shared_ptr<ScheduledRequest> request =
                runtime.scheduler.getNextRequest();

            if (!request)
            {
                break;
            }

            handleScheduledRequest(
                request,
                runtime);
        }
    }
}
int main(int argc, char *argv[])
{
    try
    {
        ServerOptions options;

        std::string optionError;

        if (
            !parseServerOptions(
                argc,
                argv,
                options,
                optionError))
        {
            std::cerr
                << optionError
                << "\n";

            return 1;
        }

        AppConfig config =
            loadConfig(
                options.configPath);

        ServerRuntime runtime(
            options.policy,
            options.quantum,
            options.fileDirectory,
            options.packetization,
            options.metricsPath,
            config.server.port);

        int listenFd =
            createListeningSocket(
                config.server.ip,
                config.server.port);

        std::signal(SIGINT, handleSignal);
        std::signal(SIGTERM, handleSignal);
        setReceiveTimeout(listenFd, 200);

        std::cout
            << "Server started on "
            << config.server.ip
            << ":"
            << config.server.port
            << "\n";

        std::cout
            << "Scheduling policy: "
            << schedulingPolicyToString(
                   options.policy)
            << "\n";

        if (
            options.policy == SchedulingPolicy::RR ||
            options.policy == SchedulingPolicy::DRR)
        {
            std::cout
                << "Quantum: "
                << options.quantum
                << " bytes\n";
        }

        std::cout
            << "File directory: "
            << options.fileDirectory
            << "\n";

        std::cout
            << "Packetization (--p): "
            << options.packetization
            << " line(s) per write\n";

        std::cout
            << "Metrics output: "
            << options.metricsPath
            << "\n";

        std::vector<std::thread> workers;

        for (
            int i = 0;
            i < config.server.server_threads; ++i)
        {
            workers.emplace_back(
                workerLoop,
                std::ref(runtime));
        }

        std::cout
            << "Worker threads: "
            << config.server.server_threads
            << "\n";

        std::cout
            << "Waiting for clients...\n";

        std::vector<std::thread> admissionThreads;

        while (g_running.load())
        {
            sockaddr_in clientAddress{};
            socklen_t clientLength = sizeof(clientAddress);

            int clientFd = accept(
                listenFd,
                reinterpret_cast<sockaddr*>(&clientAddress),
                &clientLength);

            if (clientFd < 0)
            {
                if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)
                    continue;
                std::cerr << "error: failed to accept client\n";
                continue;
            }

            admissionThreads.emplace_back(
                processConnection,
                clientFd,
                std::ref(runtime));
        }

        for (auto &thread : admissionThreads)
        {
            if (thread.joinable())
                thread.join();
        }

        runtime.scheduler.stop();

        for (auto &worker : workers)
        {
            if (worker.joinable())
            {
                worker.join();
            }
        }

        closeSocket(listenFd);

        return 0;
    }
    catch (const std::exception &error)
    {
        std::cerr
            << error.what()
            << "\n";

        return 1;
    }
}