#ifndef CONFIG_HPP
#define CONFIG_HPP

#include <string>
#include <vector>

struct ServerConfig
{
    std::string ip;
    int port;
    int server_threads;
    int client_threads;
};

struct BackendConfig
{
    std::string ip;
    int port;
};

struct LoadBalancerConfig
{
    std::string ip;
    int port;
    int health_interval_ms;

    std::vector<BackendConfig> backends;
};

struct AppConfig
{
    ServerConfig server;
    LoadBalancerConfig load_balancer;
};

AppConfig loadConfig(const std::string& path);

#endif
