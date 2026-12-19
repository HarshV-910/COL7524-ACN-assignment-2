#include "config.hpp"
#include "protocol.hpp"
#include "socket_utils.hpp"
#include "seed_control.hpp"

#include <atomic>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <mutex>
#include <random>
#include <string>
#include <thread>
#include <vector>

namespace
{
    bool readLocalFile(
        const std::string &path,
        std::string &data)
    {
        std::ifstream input(
            path,
            std::ios::binary);

        if (!input)
        {
            return false;
        }

        input.seekg(0, std::ios::end);

        std::streamsize size =
            input.tellg();

        if (size < 0)
        {
            return false;
        }

        input.seekg(0, std::ios::beg);

        data.resize(
            static_cast<std::size_t>(size));

        if (size > 0)
        {
            input.read(
                data.data(),
                size);
        }

        return input.good() || input.eof();
    }

    bool saveLocalFile(
        const std::string &path,
        const std::string &data)
    {
        std::ofstream output(
            path,
            std::ios::binary);

        if (!output)
        {
            return false;
        }

        output.write(
            data.data(),
            static_cast<std::streamsize>(
                data.size()));

        return output.good();
    }

    bool receiveResponse(
        int socketFd,
        ResponseHeader &response,
        std::string &extraBytes)
    {
        std::string header;

        bool received =
            receiveHeader(
                socketFd,
                header,
                extraBytes);

        if (!received)
        {
            std::cerr
                << "error: failed to receive response\n";

            return false;
        }

        std::string error;

        bool parsed =
            parseResponseHeader(
                header,
                response,
                error);

        if (!parsed)
        {
            std::cerr
                << "error: "
                << error
                << "\n";

            return false;
        }

        return true;
    }

    bool performPut(
        const std::string &host,
        int port,
        const std::string &localPath,
        const std::string &remoteName)
    {
        std::string fileData;

        if (!readLocalFile(localPath, fileData))
        {
            return false;
        }

        int socketFd;

        try
        {
            socketFd =
                connectToServer(
                    host,
                    port);
        }
        catch (...)
        {
            return false;
        }

        bool sentHeader =
            sendAll(
                socketFd,
                makePutRequest(
                    remoteName,
                    fileData.size()));

        if (!sentHeader)
        {
            closeSocket(socketFd);
            return false;
        }

        ResponseHeader response;
        std::string extraBytes;

        bool received =
            receiveResponse(
                socketFd,
                response,
                extraBytes);

        if (
            !received ||
            !response.success ||
            response.value != 0)
        {
            closeSocket(socketFd);
            return false;
        }

        bool sentBody =
            sendAll(
                socketFd,
                fileData);

        if (!sentBody)
        {
            closeSocket(socketFd);
            return false;
        }

        received =
            receiveResponse(
                socketFd,
                response,
                extraBytes);

        closeSocket(socketFd);

        return received &&
               response.success;
    }

    bool performGet(
        const std::string &host,
        int port,
        const std::string &remoteName)
    {
        int socketFd;

        try
        {
            socketFd =
                connectToServer(
                    host,
                    port);
        }
        catch (...)
        {
            return false;
        }

        bool sent =
            sendAll(
                socketFd,
                makeGetRequest(
                    remoteName));

        if (!sent)
        {
            closeSocket(socketFd);
            return false;
        }

        ResponseHeader response;
        std::string extraBytes;

        bool received =
            receiveResponse(
                socketFd,
                response,
                extraBytes);

        if (
            !received ||
            !response.success)
        {
            closeSocket(socketFd);
            return false;
        }

        std::string fileData;

        bool receivedFile =
            receiveExact(
                socketFd,
                fileData,
                response.value,
                extraBytes);

        closeSocket(socketFd);

        return receivedFile;
    }

    

    void printUsage(
        const char *program)
    {
        std::cerr
            << "Usage:\n"
            << "  " << program
            << " [--config PATH] put LOCAL_FILE\n"
            << "  " << program
            << " [--config PATH] get NAME\n"
            << "  " << program
            << " [--config PATH] load WORKLOAD_DIR "
            << "--requests N\n";
    }

    bool parsePositiveInteger(
        const std::string &text,
        int &value)
    {
        try
        {
            std::size_t position = 0;

            int parsed =
                std::stoi(
                    text,
                    &position);

            if (
                position != text.size() ||
                parsed <= 0)
            {
                return false;
            }

            value = parsed;

            return true;
        }
        catch (...)
        {
            return false;
        }
    }
}

int main(
    int argc,
    char *argv[])
{
    std::string configPath =
        "config.json";

    int index = 1;

    // Optional --config PATH
    if (
        index < argc &&
        std::string(argv[index]) == "--config")
    {
        if (index + 1 >= argc)
        {
            std::cerr
                << "error: --config requires a path\n";

            return 1;
        }

        configPath =
            argv[index + 1];

        index += 2;
    }

    if (index >= argc)
    {
        printUsage(argv[0]);
        return 1;
    }

    std::string command =
        argv[index++];

    AppConfig config;

    try
    {
        config =
            loadConfig(configPath);
    }
    catch (
        const std::exception &error)
    {
        std::cerr
            << "error: "
            << error.what()
            << "\n";

        return 1;
    }

    std::string host =
        config.server.ip;

    int port =
        config.server.port;

    // -------------------------------------------------
    // PUT
    // -------------------------------------------------

    if (command == "put")
    {
        if (index + 1 != argc)
        {
            printUsage(argv[0]);
            return 1;
        }

        std::string localFile =
            argv[index];

        std::filesystem::path path(
            localFile);

        std::string remoteFile =
            path.filename().string();

        if (remoteFile.empty())
        {
            std::cerr
                << "error: invalid local file path\n";

            return 1;
        }

        std::string fileData;

        if (
            !readLocalFile(
                localFile,
                fileData))
        {
            std::cerr
                << "error: cannot read local file: "
                << localFile
                << "\n";

            return 1;
        }

        int socketFd;

        try
        {
            socketFd =
                connectToServer(
                    host,
                    port);
        }
        catch (
            const std::exception &error)
        {
            std::cerr
                << "error: "
                << error.what()
                << "\n";

            return 1;
        }

        std::cout
            << "Uploading "
            << localFile
            << " as "
            << remoteFile
            << " ("
            << fileData.size()
            << " bytes)\n";

        bool sentHeader =
            sendAll(
                socketFd,
                makePutRequest(
                    remoteFile,
                    fileData.size()));

        if (!sentHeader)
        {
            std::cerr
                << "error: failed to send PUT header\n";

            closeSocket(socketFd);
            return 1;
        }

        ResponseHeader response;
        std::string extraBytes;

        bool received =
            receiveResponse(
                socketFd,
                response,
                extraBytes);

        if (
            !received ||
            !response.success ||
            response.value != 0)
        {
            std::cerr
                << "error: PUT header was rejected\n";

            closeSocket(socketFd);
            return 1;
        }

        bool sentBody =
            sendAll(
                socketFd,
                fileData);

        if (!sentBody)
        {
            std::cerr
                << "error: failed to send PUT body\n";

            closeSocket(socketFd);
            return 1;
        }

        received =
            receiveResponse(
                socketFd,
                response,
                extraBytes);

        closeSocket(socketFd);

        if (!received)
        {
            return 1;
        }

        if (!response.success)
        {
            std::cerr
                << "PUT ERROR: "
                << response.reason
                << "\n";

            return 1;
        }

        std::cout
            << "PUT completed successfully\n";

        return 0;
    }

    // -------------------------------------------------
    // GET
    // -------------------------------------------------

    if (command == "get")
    {
        if (index + 1 != argc)
        {
            printUsage(argv[0]);
            return 1;
        }

        std::string remoteFile =
            argv[index];

        int socketFd;

        try
        {
            socketFd =
                connectToServer(
                    host,
                    port);
        }
        catch (
            const std::exception &error)
        {
            std::cerr
                << "error: "
                << error.what()
                << "\n";

            return 1;
        }

        bool sent =
            sendAll(
                socketFd,
                makeGetRequest(
                    remoteFile));

        if (!sent)
        {
            std::cerr
                << "error: failed to send GET request\n";

            closeSocket(socketFd);
            return 1;
        }

        ResponseHeader response;
        std::string extraBytes;

        bool received =
            receiveResponse(
                socketFd,
                response,
                extraBytes);

        if (!received)
        {
            closeSocket(socketFd);
            return 1;
        }

        if (!response.success)
        {
            std::cerr
                << "GET ERROR: "
                << response.reason
                << "\n";

            closeSocket(socketFd);
            return 1;
        }

        std::string fileData;

        bool receivedFile =
            receiveExact(
                socketFd,
                fileData,
                response.value,
                extraBytes);

        closeSocket(socketFd);

        if (!receivedFile)
        {
            std::cerr
                << "error: incomplete GET response body\n";

            return 1;
        }

        bool saved =
            saveLocalFile(
                remoteFile,
                fileData);

        if (!saved)
        {
            std::cerr
                << "error: failed to save local file\n";

            return 1;
        }

        std::cout
            << "GET completed successfully: "
            << response.value
            << " bytes saved to "
            << remoteFile
            << "\n";

        return 0;
    }

    // -------------------------------------------------
    // LOAD
    // -------------------------------------------------

    if (command == "load")
    {
        if (index >= argc)
        {
            std::cerr
                << "error: load requires a workload directory\n";

            return 1;
        }

        std::string workloadDirectory =
            argv[index++];

        if (
            index >= argc ||
            std::string(argv[index]) != "--requests")
        {
            std::cerr
                << "error: load requires --requests N\n";

            return 1;
        }

        index++;

        if (index >= argc)
        {
            std::cerr
                << "error: --requests requires a value\n";

            return 1;
        }

        int requestCount = 0;

        if (
            !parsePositiveInteger(
                argv[index],
                requestCount))
        {
            std::cerr
                << "error: --requests must be a positive integer\n";

            return 1;
        }

        index++;

        if (index != argc)
        {
            printUsage(argv[0]);

            return 1;
        }

        std::filesystem::path workloadPath(
            workloadDirectory);

        if (
            !std::filesystem::exists(workloadPath) ||
            !std::filesystem::is_directory(workloadPath))
        {
            std::cerr
                << "error: invalid workload directory\n";

            return 1;
        }

        std::vector<std::filesystem::path>
            workloadFiles;

        for (
            const auto &entry :
            std::filesystem::recursive_directory_iterator(
                workloadPath))
        {
            if (
                entry.is_regular_file())
            {
                workloadFiles.push_back(
                    entry.path());
            }
        }

        if (workloadFiles.empty())
        {
            std::cerr
                << "error: workload directory contains no files\n";

            return 1;
        }

        std::cout
            << "Workload files: "
            << workloadFiles.size()
            << "\n";

        // ---------------------------------------------
        // STEP 1: Seed the server
        // ---------------------------------------------

        std::vector<int> seedMarkerPorts;
        seedMarkerPorts.push_back(config.server.port);
        for (const auto &backend : config.load_balancer.backends)
        {
            seedMarkerPorts.push_back(backend.port);
        }

        std::string seedMarkerError;
        if (!beginSeedMarkers(seedMarkerPorts, seedMarkerError))
        {
            std::cerr << seedMarkerError << "\n";
            return 1;
        }

        std::cout
            << "Seeding server...\n";

        for (
            const auto &file :
            workloadFiles)
        {
            std::string remoteName =
                file.filename().string();

            bool success =
                performPut(
                    host,
                    port,
                    file.string(),
                    remoteName);

            if (!success)
            {
                endSeedMarkers(seedMarkerPorts);
                std::cerr
                    << "error: failed to seed file: "
                    << file.string()
                    << "\n";

                return 1;
            }
        }

        endSeedMarkers(seedMarkerPorts);

        std::cout
            << "Seeding completed\n";

        // ---------------------------------------------
        // STEP 2: Generate concurrent workload
        // ---------------------------------------------

        int threadCount =
            config.server.client_threads;

        if (threadCount <= 0)
        {
            std::cerr
                << "error: invalid server.client_threads\n";

            return 1;
        }

        std::cout
            << "Starting load test with "
            << threadCount
            << " client threads\n";

        std::cout
            << "Total requests: "
            << requestCount
            << "\n";

        std::atomic<int> nextRequest(0);

        std::atomic<int> completedRequests(0);

        std::atomic<int> failedRequests(0);

        std::vector<std::thread> threads;

        for (
            int threadId = 0;
            threadId < threadCount;
            ++threadId)
        {
            threads.emplace_back(
                [&]()
                {
                    std::random_device randomDevice;

                    std::mt19937 generator(
                        randomDevice());

                    std::uniform_int_distribution<
                        std::size_t>
                        fileDistribution(
                            0,
                            workloadFiles.size() - 1);

                    std::uniform_int_distribution<
                        int>
                        operationDistribution(
                            0,
                            1);

                    while (true)
                    {
                        int requestNumber =
                            nextRequest.fetch_add(1);

                        if (
                            requestNumber >=
                            requestCount)
                        {
                            break;
                        }

                        const auto &file =
                            workloadFiles[fileDistribution(
                                generator)];

                        std::string remoteName =
                            file.filename().string();

                        bool doGet =
                            operationDistribution(
                                generator) == 0;

                        bool success = false;

                        if (doGet)
                        {
                            success =
                                performGet(
                                    host,
                                    port,
                                    remoteName);
                        }
                        else
                        {
                            success =
                                performPut(
                                    host,
                                    port,
                                    file.string(),
                                    remoteName);
                        }

                        if (success)
                        {
                            completedRequests.fetch_add(1);
                        }
                        else
                        {
                            failedRequests.fetch_add(1);
                        }
                    }
                });
        }

        for (
            auto &thread :
            threads)
        {
            thread.join();
        }

        std::cout
            << "Load completed\n";

        std::cout
            << "Successful requests: "
            << completedRequests.load()
            << "\n";

        std::cout
            << "Failed requests: "
            << failedRequests.load()
            << "\n";

        return failedRequests.load() == 0
                   ? 0
                   : 1;
    }

    std::cerr
        << "error: unknown command: "
        << command
        << "\n";

    printUsage(argv[0]);

    return 1;
}