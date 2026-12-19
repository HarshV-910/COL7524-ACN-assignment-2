#include "config.hpp"
#include "protocol.hpp"
#include "socket_utils.hpp"
#include "server_options.hpp"

#include <arpa/inet.h>

#include <fstream>
#include <iostream>
#include <sys/socket.h>

namespace
{

    bool isSafeFilename(const std::string &name)
    {
        if (name.empty())
        {
            return false;
        }

        if (
            name.find('/') != std::string::npos ||
            name.find('\\') != std::string::npos ||
            name.find("..") != std::string::npos)
        {
            return false;
        }

        return true;
    }

    bool saveFile(
        const std::string &directory,
        const std::string &name,
        const std::string &data)
    {
        std::string path =
            directory + "/" + name;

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
    bool readFile(
        const std::string &directory,
        const std::string &name,
        std::string &data)
    {
        std::string path =
            directory + "/" + name;

        std::ifstream input(
            path,
            std::ios::binary);

        if (!input)
        {
            return false;
        }

        input.seekg(
            0,
            std::ios::end);

        std::streamsize size =
            input.tellg();

        if (size < 0)
        {
            return false;
        }

        input.seekg(
            0,
            std::ios::beg);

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
            loadConfig(options.configPath);

        int listenFd =
            createListeningSocket(
                config.server.ip,
                config.server.port);

        std::cout
            << "Server started on "
            << config.server.ip
            << ":"
            << config.server.port
            << "\n";

        std::cout
            << "Scheduling policy: "
            << schedulingPolicyToString(options.policy)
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

        std::cout
            << "Waiting for clients...\n";

        while (true)
        {
            sockaddr_in clientAddress{};
            socklen_t clientLength =
                sizeof(clientAddress);

            int clientFd = accept(
                listenFd,
                reinterpret_cast<sockaddr *>(
                    &clientAddress),
                &clientLength);

            if (clientFd < 0)
            {
                std::cerr
                    << "error: failed to accept client\n";

                continue;
            }

            std::cout
                << "\nClient connected\n";

            std::string header;
            std::string extraBytes;

            bool received =
                receiveHeader(
                    clientFd,
                    header,
                    extraBytes);

            if (!received)
            {
                std::cerr
                    << "error: failed to receive request header\n";

                closeSocket(clientFd);

                continue;
            }

            RequestHeader request;
            std::string error;

            bool validRequest =
                parseRequestHeader(
                    header,
                    request,
                    error);

            if (!validRequest)
            {
                std::cerr
                    << "Invalid request: "
                    << error
                    << "\n";

                sendAll(
                    clientFd,
                    makeErrorResponse(error));

                closeSocket(clientFd);

                continue;
            }

            std::cout
                << "Valid request received: ";

            if (request.type == RequestType::GET)
            {
                std::cout
                    << "GET "
                    << request.name
                    << "\n";

                if (!isSafeFilename(request.name))
                {
                    sendAll(
                        clientFd,
                        makeErrorResponse(
                            "invalid filename"));
                }
                else
                {
                    std::string fileData;

                    bool found =
                        readFile(
                            request.name,
                            fileData);

                    if (!found)
                    {
                        std::cout
                            << "Requested file not found: "
                            << request.name
                            << "\n";

                        sendAll(
                            clientFd,
                            makeErrorResponse(
                                "file not found"));
                    }
                    else
                    {
                        std::cout
                            << "Sending file: "
                            << request.name
                            << " ("
                            << fileData.size()
                            << " bytes)\n";

                        bool headerSent =
                            sendAll(
                                clientFd,
                                makeOkResponse(
                                    fileData.size()));

                        bool bodySent = false;

                        if (headerSent)
                        {
                            bodySent =
                                sendAll(
                                    clientFd,
                                    fileData);
                        }

                        if (!headerSent || !bodySent)
                        {
                            std::cerr
                                << "error: failed to send file\n";
                        }
                    }
                }
            }
            else if (request.type == RequestType::PUT)
            {
                std::cout
                    << "PUT "
                    << request.name
                    << " "
                    << request.bytes
                    << " bytes\n";

                if (!isSafeFilename(request.name))
                {
                    sendAll(
                        clientFd,
                        makeErrorResponse(
                            "invalid filename"));
                }
                else
                {
                    // Stage 1:
                    // The PUT header is valid.
                    // Tell the client that it may send the body.
                    bool acknowledged =
                        sendAll(
                            clientFd,
                            makeOkResponse(0));

                    if (!acknowledged)
                    {
                        std::cerr
                            << "error: failed to acknowledge PUT request\n";
                    }
                    else
                    {
                        std::string fileData;

                        bool receivedBody =
                            receiveExact(
                                clientFd,
                                fileData,
                                request.bytes,
                                extraBytes);

                        if (!receivedBody)
                        {
                            std::cerr
                                << "error: incomplete PUT body\n";

                            sendAll(
                                clientFd,
                                makeErrorResponse(
                                    "incomplete request body"));
                        }
                        else
                        {
                            bool saved =
                                saveFile(
                                    request.name,
                                    fileData);

                            if (!saved)
                            {
                                std::cerr
                                    << "error: failed to save file\n";

                                sendAll(
                                    clientFd,
                                    makeErrorResponse(
                                        "failed to save file"));
                            }
                            else
                            {
                                std::cout
                                    << "Stored file: "
                                    << request.name
                                    << " ("
                                    << fileData.size()
                                    << " bytes)\n";

                                // Stage 2:
                                // File was successfully stored.
                                sendAll(
                                    clientFd,
                                    makeOkResponse(
                                        fileData.size()));
                            }
                        }
                    }
                }
            }
            else
            {
                std::cout
                    << "HEALTH\n";

                sendAll(
                    clientFd,
                    makeOkResponse(0));
            }

            closeSocket(clientFd);

            std::cout
                << "Client disconnected\n";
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