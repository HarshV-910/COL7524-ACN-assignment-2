#ifndef SOCKET_UTILS_HPP
#define SOCKET_UTILS_HPP

#include <string>

int createListeningSocket(
    const std::string& ip,
    int port,
    int backlog = 128
);

int connectToServer(
    const std::string& ip,
    int port
);

void setReceiveTimeout(
    int socketFd,
    int timeoutMs
);

void closeSocket(int socketFd);

#endif