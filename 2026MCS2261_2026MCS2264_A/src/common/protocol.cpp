#include "protocol.hpp"

#include <cerrno>
#include <cstring>
#include <sstream>

#include <sys/socket.h>
#include <unistd.h>

namespace
{
    bool isValidName(const std::string& name)
    {
        if (name.empty())
        {
            return false;
        }

        if (name.find('\n') != std::string::npos)
        {
            return false;
        }

        return true;
    }

    bool parseUnsignedNumber(
        const std::string& text,
        std::size_t& value
    )
    {
        if (text.empty())
        {
            return false;
        }

        for (char character : text)
        {
            if (character < '0' || character > '9')
            {
                return false;
            }
        }

        try
        {
            value = std::stoull(text);
        }
        catch (...)
        {
            return false;
        }

        return true;
    }
}

bool sendAll(
    int socketFd,
    const char* data,
    std::size_t size
)
{
    std::size_t totalSent = 0;

    while (totalSent < size)
    {
        ssize_t sent = send(
            socketFd,
            data + totalSent,
            size - totalSent,
            0
        );

        if (sent < 0)
        {
            if (errno == EINTR)
            {
                continue;
            }

            return false;
        }

        if (sent == 0)
        {
            return false;
        }

        totalSent += static_cast<std::size_t>(sent);
    }

    return true;
}

bool sendAll(
    int socketFd,
    const std::string& data
)
{
    return sendAll(
        socketFd,
        data.data(),
        data.size()
    );
}

bool receiveHeader(
    int socketFd,
    std::string& header,
    std::string& extraBytes
)
{
    header.clear();
    extraBytes.clear();

    constexpr std::size_t BUFFER_SIZE = 4096;

    char buffer[BUFFER_SIZE];

    while (true)
    {
        ssize_t received = recv(
            socketFd,
            buffer,
            BUFFER_SIZE,
            0
        );

        if (received < 0)
        {
            if (errno == EINTR)
            {
                continue;
            }

            return false;
        }

        if (received == 0)
        {
            return false;
        }

        std::string receivedData(
            buffer,
            static_cast<std::size_t>(received)
        );

        std::size_t newlinePosition =
            receivedData.find('\n');

        if (newlinePosition != std::string::npos)
        {
            header += receivedData.substr(
                0,
                newlinePosition + 1
            );

            extraBytes =
                receivedData.substr(newlinePosition + 1);

            return true;
        }

        header += receivedData;

        if (header.size() > 8192)
        {
            return false;
        }
    }
}

bool receiveExact(
    int socketFd,
    std::string& output,
    std::size_t bytes,
    std::string& extraBytes
)
{
    output.clear();

    if (extraBytes.size() >= bytes)
    {
        output = extraBytes.substr(0, bytes);

        extraBytes.erase(0, bytes);

        return true;
    }

    output = extraBytes;
    extraBytes.clear();

    constexpr std::size_t BUFFER_SIZE = 4096;

    char buffer[BUFFER_SIZE];

    while (output.size() < bytes)
    {
        std::size_t remaining =
            bytes - output.size();

        std::size_t want =
            remaining < BUFFER_SIZE
                ? remaining
                : BUFFER_SIZE;

        ssize_t received = recv(
            socketFd,
            buffer,
            want,
            0
        );

        if (received < 0)
        {
            if (errno == EINTR)
            {
                continue;
            }

            return false;
        }

        if (received == 0)
        {
            return false;
        }

        output.append(
            buffer,
            static_cast<std::size_t>(received)
        );
    }

    return true;
}

bool parseRequestHeader(
    const std::string& header,
    RequestHeader& request,
    std::string& error
)
{
    error.clear();

    if (
        header.empty() ||
        header.back() != '\n'
    )
    {
        error = "request header must end with newline";
        return false;
    }

    std::string line =
        header.substr(0, header.size() - 1);

    std::istringstream input(line);

    std::string command;

    input >> command;

    if (command == "GET")
    {
        std::string name;
        std::string extra;

        input >> name;
        input >> extra;

        if (
            !isValidName(name) ||
            !extra.empty()
        )
        {
            error = "invalid GET request";
            return false;
        }

        request.type = RequestType::GET;
        request.name = name;
        request.bytes = 0;

        return true;
    }

    if (command == "PUT")
    {
        std::string name;
        std::string bytesText;
        std::string extra;

        input >> name >> bytesText;
        input >> extra;

        if (
            !isValidName(name) ||
            !extra.empty()
        )
        {
            error = "invalid PUT request";
            return false;
        }

        std::size_t bytes;

        if (
            !parseUnsignedNumber(
                bytesText,
                bytes
            )
        )
        {
            error = "invalid PUT byte count";
            return false;
        }

        request.type = RequestType::PUT;
        request.name = name;
        request.bytes = bytes;

        return true;
    }

    if (command == "HEALTH")
    {
        std::string extra;

        input >> extra;

        if (!extra.empty())
        {
            error = "invalid HEALTH request";
            return false;
        }

        request.type = RequestType::HEALTH;
        request.name.clear();
        request.bytes = 0;

        return true;
    }

    error = "unknown request command";

    return false;
}

bool parseResponseHeader(
    const std::string& header,
    ResponseHeader& response,
    std::string& error
)
{
    error.clear();

    if (
        header.empty() ||
        header.back() != '\n'
    )
    {
        error = "response header must end with newline";
        return false;
    }

    std::string line =
        header.substr(0, header.size() - 1);

    std::istringstream input(line);

    std::string status;

    input >> status;

    if (status == "OK")
    {
        std::string valueText;
        std::string extra;

        input >> valueText;
        input >> extra;

        if (!extra.empty())
        {
            error = "invalid OK response";
            return false;
        }

        std::size_t value;

        if (
            !parseUnsignedNumber(
                valueText,
                value
            )
        )
        {
            error = "invalid OK value";
            return false;
        }

        response.success = true;
        response.value = value;
        response.reason.clear();

        return true;
    }

    if (status == "ERR")
    {
        std::string reason;

        std::getline(input, reason);

        if (
            !reason.empty() &&
            reason.front() == ' '
        )
        {
            reason.erase(0, 1);
        }

        if (reason.empty())
        {
            error = "ERR response has no reason";
            return false;
        }

        response.success = false;
        response.value = 0;
        response.reason = reason;

        return true;
    }

    error = "unknown response status";

    return false;
}

std::string makeGetRequest(
    const std::string& name
)
{
    return "GET " + name + "\n";
}

std::string makePutRequest(
    const std::string& name,
    std::size_t bytes
)
{
    return
        "PUT " +
        name +
        " " +
        std::to_string(bytes) +
        "\n";
}

std::string makeHealthRequest()
{
    return "HEALTH\n";
}

std::string makeOkResponse(
    std::size_t value
)
{
    return
        "OK " +
        std::to_string(value) +
        "\n";
}

std::string makeErrorResponse(
    const std::string& reason
)
{
    return
        "ERR " +
        reason +
        "\n";
}
