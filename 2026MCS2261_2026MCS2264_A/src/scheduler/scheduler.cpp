#include "scheduler.hpp"

#include <algorithm>
#include <cctype>
#include <stdexcept>

SchedulingPolicy parseSchedulingPolicy(
    const std::string& name
)
{
    std::string policyName = name;

    std::transform(
        policyName.begin(),
        policyName.end(),
        policyName.begin(),
        [](unsigned char character)
        {
            return std::tolower(character);
        }
    );

    if (policyName == "fcfs")
    {
        return SchedulingPolicy::FCFS;
    }

    if (policyName == "sjf")
    {
        return SchedulingPolicy::SJF;
    }

    if (policyName == "rr")
    {
        return SchedulingPolicy::RR;
    }

    if (policyName == "drr")
    {
        return SchedulingPolicy::DRR;
    }

    throw std::runtime_error(
        "unknown scheduling policy: " + name
    );
}

std::string schedulingPolicyToString(
    SchedulingPolicy policy
)
{
    switch (policy)
    {
        case SchedulingPolicy::FCFS:
            return "FCFS";

        case SchedulingPolicy::SJF:
            return "SJF";

        case SchedulingPolicy::RR:
            return "RR";

        case SchedulingPolicy::DRR:
            return "DRR";
    }

    return "UNKNOWN";
}

Scheduler::Scheduler(
    SchedulingPolicy policyValue,
    std::size_t quantumBytesValue
)
    : policy(policyValue),
      quantumBytes(quantumBytesValue),
      stopping(false)
{
    if (
        quantumBytes == 0 &&
        (
            policy == SchedulingPolicy::RR ||
            policy == SchedulingPolicy::DRR
        )
    )
    {
        throw std::runtime_error(
            "quantum bytes must be greater than zero"
        );
    }
}

void Scheduler::addRequest(
    const std::shared_ptr<ScheduledRequest>& request
)
{
    if (!request)
    {
        return;
    }

    {
        std::lock_guard<std::mutex> lock(
            queueMutex
        );

        if (stopping)
        {
            return;
        }

        requests.push_back(request);
    }

    queueCondition.notify_one();
}

std::shared_ptr<ScheduledRequest>
Scheduler::getNextRequest()
{
    std::unique_lock<std::mutex> lock(
        queueMutex
    );

    queueCondition.wait(
        lock,
        [this]()
        {
            return
                stopping ||
                !requests.empty();
        }
    );

    if (
        stopping &&
        requests.empty()
    )
    {
        return nullptr;
    }

    switch (policy)
    {
        case SchedulingPolicy::FCFS:
            return selectFCFS();

        case SchedulingPolicy::SJF:
            return selectSJF();

        case SchedulingPolicy::RR:
            return selectRR();

        case SchedulingPolicy::DRR:
            return selectDRR();
    }

    return nullptr;
}

void Scheduler::requeueRequest(
    const std::shared_ptr<ScheduledRequest>& request
)
{
    if (!request)
    {
        return;
    }

    {
        std::lock_guard<std::mutex> lock(
            queueMutex
        );

        if (stopping)
        {
            return;
        }

        requests.push_back(request);
    }

    queueCondition.notify_one();
}

void Scheduler::stop()
{
    {
        std::lock_guard<std::mutex> lock(
            queueMutex
        );

        stopping = true;
    }

    queueCondition.notify_all();
}

bool Scheduler::empty() const
{
    std::lock_guard<std::mutex> lock(
        queueMutex
    );

    return requests.empty();
}

std::size_t Scheduler::size() const
{
    std::lock_guard<std::mutex> lock(
        queueMutex
    );

    return requests.size();
}

SchedulingPolicy Scheduler::getPolicy() const
{
    return policy;
}

std::size_t Scheduler::getQuantumBytes() const
{
    return quantumBytes;
}

std::shared_ptr<ScheduledRequest>
Scheduler::selectFCFS()
{
    auto request = requests.front();

    requests.pop_front();

    return request;
}

std::shared_ptr<ScheduledRequest>
Scheduler::selectSJF()
{
    auto iterator =
        std::min_element(
            requests.begin(),
            requests.end(),
            [](
                const std::shared_ptr<ScheduledRequest>& left,
                const std::shared_ptr<ScheduledRequest>& right
            )
            {
                if (
                    left->remainingBytes ==
                    right->remainingBytes
                )
                {
                    return left->id < right->id;
                }

                return
                    left->remainingBytes <
                    right->remainingBytes;
            }
        );

    auto request = *iterator;

    requests.erase(iterator);

    return request;
}

std::shared_ptr<ScheduledRequest>
Scheduler::selectRR()
{
    auto request = requests.front();

    requests.pop_front();

    return request;
}

std::shared_ptr<ScheduledRequest>
Scheduler::selectDRR()
{
    auto request = requests.front();

    requests.pop_front();

    return request;
}