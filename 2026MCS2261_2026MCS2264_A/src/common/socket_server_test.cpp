#include "socket_utils.hpp"
#include <arpa/inet.h>
#include <sys/socket.h>
#include <iostream>

int main()
{
    try
    {
        int listenFd =
            createListeningSocket(
                "127.0.0.1",
                9100
            );

        std::cout
            << "Socket server listening on 127.0.0.1:9100\n";

        std::cout
            << "Waiting for one client...\n";

        sockaddr_in clientAddress{};
        socklen_t clientLength =
            sizeof(clientAddress);

        int clientFd =
            accept(
                listenFd,
                reinterpret_cast<sockaddr*>(
                    &clientAddress
                ),
                &clientLength
            );

        if (clientFd < 0)
        {
            std::cerr
                << "error: failed to accept client\n";

            closeSocket(listenFd);

            return 1;
        }

        std::cout
            << "Client connected successfully\n";

        closeSocket(clientFd);
        closeSocket(listenFd);

        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr
            << error.what()
            << "\n";

        return 1;
    }
}
