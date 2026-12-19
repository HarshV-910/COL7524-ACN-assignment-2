#include "request_handler.hpp"

#include "protocol.hpp"
#include "socket_utils.hpp"

#include <algorithm>
#include <fstream>
#include <iostream>
#include <limits>
#include <cstdio>
#include <functional>
#include <thread>
#include <unistd.h>

#include <sys/socket.h>

namespace
{
    bool saveFile(
        const std::string &directory,
        const std::string &name,
        const std::string &data)
    {
        // Write to a temporary file and atomically replace the destination.
        // This prevents a concurrent GET from observing a truncated PUT.
        const std::string path = directory + "/" + name;
        const std::string tempPath = path + ".tmp." + std::to_string(::getpid()) + "." + std::to_string(std::hash<std::thread::id>{}(std::this_thread::get_id()));

        std::ofstream output(tempPath, std::ios::binary);
        if (!output)
            return false;

        output.write(data.data(), static_cast<std::streamsize>(data.size()));
        if (!output.good())
        {
            output.close();
            std::remove(tempPath.c_str());
            return false;
        }
        output.close();

        if (std::rename(tempPath.c_str(), path.c_str()) != 0)
        {
            std::remove(tempPath.c_str());
            return false;
        }
        return true;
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

    std::size_t getNextLineLength(
        const std::string &data,
        std::size_t offset)
    {
        if (offset >= data.size())
        {
            return 0;
        }

        std::size_t newline =
            data.find(
                '\n',
                offset);

        if (newline == std::string::npos)
        {
            return data.size() - offset;
        }

        return newline - offset + 1;
    }

    bool receiveUpTo(
        int socketFd,
        std::string &output,
        std::string &extraBytes,
        std::size_t bytes)
    {
        output.clear();

        if (bytes == 0)
        {
            return true;
        }

        std::size_t fromExtra =
            std::min(
                bytes,
                extraBytes.size());

        if (fromExtra > 0)
        {
            output.append(
                extraBytes.data(),
                fromExtra);

            extraBytes.erase(
                0,
                fromExtra);
        }

        constexpr std::size_t BUFFER_SIZE =
            4096;

        char buffer[BUFFER_SIZE];

        while (output.size() < bytes)
        {
            std::size_t remaining =
                bytes - output.size();

            std::size_t want =
                std::min(
                    remaining,
                    BUFFER_SIZE);

            ssize_t received =
                recv(
                    socketFd,
                    buffer,
                    want,
                    0);

            if (received <= 0)
            {
                return false;
            }

            output.append(
                buffer,
                static_cast<std::size_t>(
                    received));
        }

        return true;
    }

    void completeRequest(
        const std::shared_ptr<ScheduledRequest> &request)
    {
        request->remainingBytes = 0;
        request->success = true;
        request->completed = true;
    }

    void failRequest(
        const std::shared_ptr<ScheduledRequest> &request,
        const std::string &reason)
    {
        sendAll(
            request->clientFd,
            makeErrorResponse(reason));

        request->success = false;
        request->completed = true;
    }

    class RequestMetricsGuard
    {
    public:
        RequestMetricsGuard(
            const std::shared_ptr<ScheduledRequest> &requestValue,
            ServerRuntime &runtimeValue)
            : request(requestValue),
              runtime(runtimeValue)
        {
        }

        ~RequestMetricsGuard()
        {
            if (
                !request ||
                !request->started ||
                !request->completed ||
                request->isSeeding)
            {
                return;
            }

            bool expected = false;

            if (
                request->metricsRecorded.compare_exchange_strong(
                    expected,
                    true))
            {
                runtime.metrics.record(
                    request);
            }
        }

    private:
        std::shared_ptr<ScheduledRequest> request;

        ServerRuntime &runtime;
    };

    std::size_t getRoundAllowance(
        const std::shared_ptr<ScheduledRequest> &request,
        ServerRuntime &runtime)
    {
        SchedulingPolicy policy =
            runtime.scheduler.getPolicy();

        if (
            policy == SchedulingPolicy::FCFS ||
            policy == SchedulingPolicy::SJF)
        {
            return request->remainingBytes;
        }

        std::size_t quantum =
            runtime.scheduler.getQuantumBytes();

        if (policy == SchedulingPolicy::RR)
        {
            return quantum;
        }

        // DRR:
        // allowance = previous deficit + quantum.
        if (
            request->deficit >
            std::numeric_limits<std::size_t>::max() -
                quantum)
        {
            request->deficit =
                std::numeric_limits<std::size_t>::max();
        }
        else
        {
            request->deficit += quantum;
        }

        return request->deficit;
    }

    void requeueIfNeeded(
        const std::shared_ptr<ScheduledRequest> &request,
        ServerRuntime &runtime)
    {
        if (!request->completed)
        {
            runtime.scheduler.requeueRequest(
                request);
        }
    }

    void handleGet(
        const std::shared_ptr<ScheduledRequest> &request,
        ServerRuntime &runtime,
        std::size_t allowance)
    {
        SchedulingPolicy policy =
            runtime.scheduler.getPolicy();

        // First round: load the file and send response header.
        if (!request->responseHeaderSent)
        {
            // GET data is snapshotted at admission, so the declared size and
            // body remain consistent even if a concurrent PUT replaces the file.
            if (request->transferData.empty())
            {
                bool found =
                    readFile(
                        runtime.fileDirectory,
                        request->request.name,
                        request->transferData);

                if (!found)
                {
                    failRequest(
                        request,
                        "file not found");

                    closeSocket(
                        request->clientFd);

                    return;
                }
            }

            bool headerSent =
                sendAll(
                    request->clientFd,
                    makeOkResponse(
                        request->transferData.size()));

            if (!headerSent)
            {
                request->success = false;
                request->completed = true;

                closeSocket(
                    request->clientFd);

                return;
            }

            request->responseHeaderSent = true;

            // Empty file finishes immediately.
            if (request->transferData.empty())
            {
                completeRequest(request);

                closeSocket(
                    request->clientFd);

                return;
            }
        }

        std::size_t allowanceRemaining =
            allowance;

        while (
            request->transferOffset <
            request->transferData.size())
        {
            std::size_t lineLength =
                getNextLineLength(
                    request->transferData,
                    request->transferOffset);

            if (lineLength == 0)
            {
                break;
            }

            bool oversizedEscape = false;

            // RR A14:
            // If a line itself is larger than Q,
            // send the entire line and end the round.
            if (
                policy == SchedulingPolicy::RR &&
                lineLength >
                    runtime.scheduler.getQuantumBytes())
            {
                if (
                    request->bytesServed == 0 ||
                    allowanceRemaining ==
                        runtime.scheduler.getQuantumBytes())
                {
                    oversizedEscape = true;
                }
            }

            if (
                !oversizedEscape &&
                lineLength > allowanceRemaining)
            {
                break;
            }

            std::string packet;

            std::size_t linesInPacket = 0;

            while (
                request->transferOffset <
                    request->transferData.size() &&
                linesInPacket <
                    runtime.packetization)
            {
                std::size_t nextLineLength =
                    getNextLineLength(
                        request->transferData,
                        request->transferOffset);

                if (nextLineLength == 0)
                {
                    break;
                }

                bool nextOversizedEscape = false;

                if (
                    policy == SchedulingPolicy::RR &&
                    nextLineLength >
                        runtime.scheduler.getQuantumBytes() &&
                    packet.empty() &&
                    allowanceRemaining ==
                        runtime.scheduler.getQuantumBytes())
                {
                    nextOversizedEscape = true;
                }

                if (
                    !nextOversizedEscape &&
                    nextLineLength >
                        allowanceRemaining)
                {
                    break;
                }

                packet.append(
                    request->transferData,
                    request->transferOffset,
                    nextLineLength);

                request->transferOffset +=
                    nextLineLength;

                request->bytesServed +=
                    nextLineLength;

                if (
                    nextOversizedEscape)
                {
                    request->a14EscapeCount++;

                    allowanceRemaining = 0;
                    linesInPacket++;

                    break;
                }

                allowanceRemaining -=
                    nextLineLength;

                linesInPacket++;

                if (allowanceRemaining == 0)
                {
                    break;
                }
            }

            if (packet.empty())
            {
                break;
            }

            bool sent =
                sendAll(
                    request->clientFd,
                    packet);

            if (!sent)
            {
                request->success = false;
                request->completed = true;

                closeSocket(
                    request->clientFd);

                return;
            }

            if (allowanceRemaining == 0)
            {
                break;
            }
        }

        request->remainingBytes =
            request->transferData.size() -
            request->transferOffset;

        if (request->remainingBytes == 0)
        {
            completeRequest(request);

            closeSocket(
                request->clientFd);

            return;
        }

        // RR forfeits unused allowance when
        // the next whole line does not fit.
        if (policy == SchedulingPolicy::RR)
        {
            if (allowanceRemaining > 0)
            {
                request->forfeitedBytes +=
                    allowanceRemaining;
            }
        }
        else if (policy == SchedulingPolicy::DRR)
        {
            // DRR keeps unused allowance.
            request->deficit =
                allowanceRemaining;
        }

        requeueIfNeeded(
            request,
            runtime);
    }

    void handlePut(
        const std::shared_ptr<ScheduledRequest> &request,
        ServerRuntime &runtime,
        std::size_t allowance)
    {
        if (!request->putAcknowledged)
        {
            bool acknowledged =
                sendAll(
                    request->clientFd,
                    makeOkResponse(0));

            if (!acknowledged)
            {
                request->success = false;
                request->completed = true;

                closeSocket(
                    request->clientFd);

                return;
            }

            request->putAcknowledged = true;
        }

        std::size_t bytesThisRound =
            std::min(
                allowance,
                request->remainingBytes);

        std::string receivedData;

        bool received =
            receiveUpTo(
                request->clientFd,
                receivedData,
                request->extraBytes,
                bytesThisRound);

        if (!received)
        {
            failRequest(
                request,
                "incomplete request body");

            closeSocket(
                request->clientFd);

            return;
        }

        request->putData +=
            receivedData;

        request->bytesServed +=
            receivedData.size();

        request->remainingBytes -=
            receivedData.size();

        if (request->remainingBytes == 0)
        {
            bool saved =
                saveFile(
                    runtime.fileDirectory,
                    request->request.name,
                    request->putData);

            if (!saved)
            {
                failRequest(
                    request,
                    "failed to save file");

                closeSocket(
                    request->clientFd);

                return;
            }

            completeRequest(request);

            // Protocol requires final confirmation.
            sendAll(
                request->clientFd,
                makeOkResponse(0));

            closeSocket(
                request->clientFd);

            return;
        }

        // PUT has no line-based forfeiture.
        // Under DRR, PUT consumes the allowance exactly.
        if (
            runtime.scheduler.getPolicy() ==
            SchedulingPolicy::DRR)
        {
            request->deficit = 0;
        }

        requeueIfNeeded(
            request,
            runtime);
    }
}

void handleScheduledRequest(
    const std::shared_ptr<ScheduledRequest> &request,
    ServerRuntime &runtime)
{
    if (!request)
    {
        return;
    }

    RequestMetricsGuard metricsGuard(
        request,
        runtime);

    // A request may be scheduled multiple times
    // under RR and DRR.
    request->rounds++;

    if (!request->started)
    {
        request->started = true;

        request->firstServiceTime =
            std::chrono::steady_clock::now();
    }

    const RequestHeader &protocolRequest =
        request->request;

    if (
        protocolRequest.type == RequestType::GET)
    {
        std::size_t allowance =
            getRoundAllowance(
                request,
                runtime);

        handleGet(
            request,
            runtime,
            allowance);

        return;
    }

    if (
        protocolRequest.type == RequestType::PUT)
    {
        std::size_t allowance =
            getRoundAllowance(
                request,
                runtime);

        handlePut(
            request,
            runtime,
            allowance);

        return;
    }

    request->success = false;
    request->completed = true;

    closeSocket(
        request->clientFd);
}