#ifndef SERVER_RUNTIME_HPP
#define SERVER_RUNTIME_HPP

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>

#include "../scheduler/scheduler.hpp"
#include "metrics.hpp"

struct ServerRuntime
{
    Scheduler scheduler;

    std::string fileDirectory;

    std::size_t packetization;

    int serverPort;

    MetricsRecorder metrics;

    std::atomic<std::uint64_t> nextRequestId;

    ServerRuntime(
        SchedulingPolicy policy,
        std::size_t quantum,
        const std::string &directory,
        std::size_t packetizationValue,
        const std::string &metricsPath,
        int serverPortValue)
        : scheduler(
              policy,
              quantum),
          fileDirectory(directory),
          packetization(packetizationValue),
          serverPort(serverPortValue),
          metrics(metricsPath),
          nextRequestId(1)
    {
    }
};

#endif