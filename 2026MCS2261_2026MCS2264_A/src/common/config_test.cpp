#include "config.hpp"

#include <iostream>

int main(int argc, char* argv[])
{
    std::string configPath = "config.json";

    if (argc == 2)
    {
        configPath = argv[1];
    }

    try
    {
        AppConfig config = loadConfig(configPath);

        std::cout << "Configuration loaded successfully\n\n";

        std::cout << "Server\n";
        std::cout << "IP: " << config.server.ip << "\n";
        std::cout << "Port: " << config.server.port << "\n";
        std::cout << "Server threads: "
                  << config.server.server_threads << "\n";
        std::cout << "Client threads: "
                  << config.server.client_threads << "\n\n";

        std::cout << "Load Balancer\n";
        std::cout << "IP: "
                  << config.load_balancer.ip << "\n";

        std::cout << "Port: "
                  << config.load_balancer.port << "\n";

        std::cout << "Health interval: "
                  << config.load_balancer.health_interval_ms
                  << " ms\n\n";

        std::cout << "Backends\n";

        for (std::size_t i = 0;
             i < config.load_balancer.backends.size();
             ++i)
        {
            std::cout
                << "Backend " << i + 1 << ": "
                << config.load_balancer.backends[i].ip
                << ":"
                << config.load_balancer.backends[i].port
                << "\n";
        }

        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << "\n";
        return 1;
    }
}
