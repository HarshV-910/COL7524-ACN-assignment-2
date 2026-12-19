#include "seed_control.hpp"

#include <cerrno>
#include <csignal>
#include <cstdio>
#include <fstream>
#include <set>
#include <string>
#include <unistd.h>

std::string seedMarkerPath(int serverPort)
{
    return "/tmp/col7524_seed_" + std::to_string(serverPort) + ".marker";
}

namespace
{
    bool writeMarker(int port, pid_t pid, std::string& error)
    {
        const std::string path = seedMarkerPath(port);

        std::ifstream existing(path);
        if (existing)
        {
            long long oldPid = 0;
            existing >> oldPid;
            existing.close();

            if (oldPid > 0 && kill(static_cast<pid_t>(oldPid), 0) == 0)
            {
                error = "error: another load seed phase is already active";
                return false;
            }

            std::remove(path.c_str());
        }

        std::ofstream output(path, std::ios::out | std::ios::trunc);
        if (!output)
        {
            error = "error: cannot create internal seed marker";
            return false;
        }

        output << static_cast<long long>(pid) << '\n';
        if (!output.good())
        {
            output.close();
            std::remove(path.c_str());
            error = "error: cannot write internal seed marker";
            return false;
        }

        output.close();
        return true;
    }
}

bool beginSeedMarkers(const std::vector<int>& ports, std::string& error)
{
    error.clear();

    std::set<int> uniquePorts(ports.begin(), ports.end());
    std::vector<int> created;

    for (int port : uniquePorts)
    {
        if (port <= 0 || !writeMarker(port, getpid(), error))
        {
            endSeedMarkers(created);
            return false;
        }
        created.push_back(port);
    }

    return true;
}

void endSeedMarkers(const std::vector<int>& ports)
{
    std::set<int> uniquePorts(ports.begin(), ports.end());
    for (int port : uniquePorts)
    {
        std::remove(seedMarkerPath(port).c_str());
    }
}

bool isSeedPhaseActive(int serverPort)
{
    const std::string path = seedMarkerPath(serverPort);

    std::ifstream input(path);
    if (!input)
    {
        return false;
    }

    long long pidValue = 0;
    input >> pidValue;
    input.close();

    if (pidValue <= 0)
    {
        std::remove(path.c_str());
        return false;
    }

    if (kill(static_cast<pid_t>(pidValue), 0) == 0 || errno == EPERM)
    {
        return true;
    }

    std::remove(path.c_str());
    return false;
}
