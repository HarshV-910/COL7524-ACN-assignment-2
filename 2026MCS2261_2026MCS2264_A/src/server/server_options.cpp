#include "config.hpp"
#include "protocol.hpp"
#include "socket_utils.hpp"
#include "server_options.hpp"

#include "../scheduler/scheduler.hpp"

#include <limits>

namespace
{

bool parsePositiveNumber(
    const std::string& text,
    std::size_t& value
)
{
    if (text.empty())
    {
        return false;
    }

    std::size_t parsed = 0;

    for (char character : text)
    {
        if (
            character < '0' ||
            character > '9'
        )
        {
            return false;
        }

        std::size_t digit =
            static_cast<std::size_t>(
                character - '0'
            );

        if (
            parsed >
            (
                std::numeric_limits<std::size_t>::max() -
                digit
            ) / 10
        )
        {
            return false;
        }

        parsed =
            parsed * 10 +
            digit;
    }

    if (parsed == 0)
    {
        return false;
    }

    value = parsed;

    return true;
}

bool parsePolicy(
    const std::string& text,
    SchedulingPolicy& policy
)
{
    if (text == "fcfs")
    {
        policy = SchedulingPolicy::FCFS;
        return true;
    }

    if (text == "sjf")
    {
        policy = SchedulingPolicy::SJF;
        return true;
    }

    if (text == "rr")
    {
        policy = SchedulingPolicy::RR;
        return true;
    }

    if (text == "drr")
    {
        policy = SchedulingPolicy::DRR;
        return true;
    }

    return false;
}

}

bool parseServerOptions(
    int argc,
    char* argv[],
    ServerOptions& options,
    std::string& error
)
{
    error.clear();

    bool schedProvided = false;
    bool fileProvided = false;
    bool quantumProvided = false;

    for (int index = 1; index < argc; ++index)
    {
        std::string argument = argv[index];

        if (argument == "--sched")
        {
            if (
                index + 1 >= argc ||
                schedProvided
            )
            {
                error =
                    "error: --sched requires exactly one value";
                return false;
            }

            std::string value = argv[++index];

            if (!parsePolicy(value, options.policy))
            {
                error =
                    "error: invalid scheduling policy '" +
                    value +
                    "'";
                return false;
            }

            schedProvided = true;
        }
        else if (argument == "--quantum")
        {
            if (
                index + 1 >= argc ||
                quantumProvided
            )
            {
                error =
                    "error: --quantum requires exactly one value";
                return false;
            }

            std::string value = argv[++index];

            if (
                !parsePositiveNumber(
                    value,
                    options.quantum
                )
            )
            {
                error =
                    "error: --quantum must be a positive integer";
                return false;
            }

            quantumProvided = true;
        }
        else if (argument == "--file")
        {
            if (
                index + 1 >= argc ||
                fileProvided
            )
            {
                error =
                    "error: --file requires exactly one value";
                return false;
            }

            options.fileDirectory =
                argv[++index];

            if (options.fileDirectory.empty())
            {
                error =
                    "error: --file path cannot be empty";
                return false;
            }

            fileProvided = true;
        }
        else if (argument == "--p")
        {
            if (index + 1 >= argc)
            {
                error =
                    "error: --p requires a value";
                return false;
            }

            std::string value = argv[++index];

            if (
                !parsePositiveNumber(
                    value,
                    options.packetization
                )
            )
            {
                error =
                    "error: --p must be a positive integer";
                return false;
            }
        }
        else if (argument == "--config")
        {
            if (index + 1 >= argc)
            {
                error =
                    "error: --config requires a path";
                return false;
            }

            options.configPath =
                argv[++index];
        }
        else if (argument == "--metrics-out")
        {
            if (index + 1 >= argc)
            {
                error =
                    "error: --metrics-out requires a path";
                return false;
            }

            options.metricsPath =
                argv[++index];
        }
        else
        {
            error =
                "error: unknown argument '" +
                argument +
                "'";
            return false;
        }
    }

    if (!schedProvided)
    {
        error =
            "error: missing required argument --sched";
        return false;
    }

    if (!fileProvided)
    {
        error =
            "error: missing required argument --file";
        return false;
    }

    bool requiresQuantum =
        options.policy == SchedulingPolicy::RR ||
        options.policy == SchedulingPolicy::DRR;

    if (
        requiresQuantum &&
        !quantumProvided
    )
    {
        error =
            "error: --quantum is required for rr and drr";
        return false;
    }

    if (
        !requiresQuantum &&
        quantumProvided
    )
    {
        error =
            "error: --quantum is only valid for rr and drr";
        return false;
    }

    return true;
}
