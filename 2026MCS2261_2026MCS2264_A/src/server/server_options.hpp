#ifndef SERVER_OPTIONS_HPP
#define SERVER_OPTIONS_HPP

#include <cstddef>
#include <string>

#include "../scheduler/scheduler.hpp"

struct ServerOptions
{
    SchedulingPolicy policy;

    std::size_t quantum;

    std::string fileDirectory;

    std::size_t packetization;

    std::string configPath;

    std::string metricsPath;

    ServerOptions()
        : policy(SchedulingPolicy::FCFS),
          quantum(0),
          packetization(1),
          configPath("config.json"),
          metricsPath("metrics.csv")
    {
    }
};

bool parseServerOptions(
    int argc,
    char* argv[],
    ServerOptions& options,
    std::string& error
);

#endif
