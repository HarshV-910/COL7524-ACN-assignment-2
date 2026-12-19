#include "socket_utils.hpp"

#include <iostream>

int main()
{
    try
    {
        std::cout
            << "Connecting to 127.0.0.1:9100...\n";

        int socketFd =
            connectToServer(
                "127.0.0.1",
                9100
            );

        std::cout
            << "Connected successfully\n";

        closeSocket(socketFd);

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
