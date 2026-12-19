#ifndef SCHEDULER_HPP
#define SCHEDULER_HPP

#include <condition_variable>
#include <cstddef>
#include <deque>
#include <memory>
#include <mutex>
#include <string>

#include "request.hpp"

enum class SchedulingPolicy
{
    FCFS,
    SJF,
    RR,
    DRR
};

SchedulingPolicy parseSchedulingPolicy(
    const std::string& name
);

std::string schedulingPolicyToString(
    SchedulingPolicy policy
);

class Scheduler
{
public:

    Scheduler(
        SchedulingPolicy policy,
        std::size_t quantumBytes
    );

    void addRequest(
        const std::shared_ptr<ScheduledRequest>& request
    );

    std::shared_ptr<ScheduledRequest>
    getNextRequest();

    void requeueRequest(
        const std::shared_ptr<ScheduledRequest>& request
    );

    void stop();

    bool empty() const;

    std::size_t size() const;

    SchedulingPolicy getPolicy() const;

    std::size_t getQuantumBytes() const;

private:

    SchedulingPolicy policy;

    std::size_t quantumBytes;

    std::deque<
        std::shared_ptr<ScheduledRequest>
    > requests;

    mutable std::mutex queueMutex;

    std::condition_variable queueCondition;

    bool stopping;

    std::shared_ptr<ScheduledRequest>
    selectFCFS();

    std::shared_ptr<ScheduledRequest>
    selectSJF();

    std::shared_ptr<ScheduledRequest>
    selectRR();

    std::shared_ptr<ScheduledRequest>
    selectDRR();
};

#endif