#include "socket_utils.hpp"
#include <sys/time.h>
#include <cstring>
#include <stdexcept>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

int createListeningSocket(
    const std::string& ip,
    int port,
    int backlog
)
{
    int socketFd = socket(
        AF_INET,
        SOCK_STREAM,
        0
    );

    if (socketFd < 0)
    {
        throw std::runtime_error(
            "error: failed to create server socket"
        );
    }

    int option = 1;

    if (
        setsockopt(
            socketFd,
            SOL_SOCKET,
            SO_REUSEADDR,
            &option,
            sizeof(option)
        ) < 0
    )
    {
        close(socketFd);

        throw std::runtime_error(
            "error: failed to set SO_REUSEADDR"
        );
    }

    sockaddr_in address{};

    address.sin_family = AF_INET;
    address.sin_port =
        htons(static_cast<uint16_t>(port));

    if (
        inet_pton(
            AF_INET,
            ip.c_str(),
            &address.sin_addr
        ) != 1
    )
    {
        close(socketFd);

        throw std::runtime_error(
            "error: invalid IP address '" + ip + "'"
        );
    }

    if (
        bind(
            socketFd,
            reinterpret_cast<sockaddr*>(&address),
            sizeof(address)
        ) < 0
    )
    {
        close(socketFd);

        throw std::runtime_error(
            "error: failed to bind to "
            + ip
            + ":"
            + std::to_string(port)
        );
    }

    if (
        listen(socketFd, backlog) < 0
    )
    {
        close(socketFd);

        throw std::runtime_error(
            "error: failed to listen on socket"
        );
    }

    return socketFd;
}

int connectToServer(
    const std::string& ip,
    int port
)
{
    int socketFd = socket(
        AF_INET,
        SOCK_STREAM,
        0
    );

    if (socketFd < 0)
    {
        throw std::runtime_error(
            "error: failed to create client socket"
        );
    }

    sockaddr_in address{};

    address.sin_family = AF_INET;
    address.sin_port =
        htons(static_cast<uint16_t>(port));

    if (
        inet_pton(
            AF_INET,
            ip.c_str(),
            &address.sin_addr
        ) != 1
    )
    {
        close(socketFd);

        throw std::runtime_error(
            "error: invalid server IP '" + ip + "'"
        );
    }

    if (
        connect(
            socketFd,
            reinterpret_cast<sockaddr*>(&address),
            sizeof(address)
        ) < 0
    )
    {
        close(socketFd);

        throw std::runtime_error(
            "error: failed to connect to "
            + ip
            + ":"
            + std::to_string(port)
        );
    }

    return socketFd;
}

void setReceiveTimeout(
    int socketFd,
    int timeoutMs
)
{
    timeval timeout{};

    timeout.tv_sec =
        timeoutMs / 1000;

    timeout.tv_usec =
        (timeoutMs % 1000) * 1000;

    if (
        setsockopt(
            socketFd,
            SOL_SOCKET,
            SO_RCVTIMEO,
            &timeout,
            sizeof(timeout)
        ) < 0
    )
    {
        throw std::runtime_error(
            "error: failed to set socket receive timeout"
        );
    }
}

void closeSocket(int socketFd)
{
    if (socketFd >= 0)
    {
        close(socketFd);
    }
}
