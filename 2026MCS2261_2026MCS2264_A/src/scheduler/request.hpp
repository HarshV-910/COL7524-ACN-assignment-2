#ifndef SCHEDULER_REQUEST_HPP
#define SCHEDULER_REQUEST_HPP

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <string>
#include <atomic>

#include "../common/protocol.hpp"

struct ScheduledRequest
{
    // Unique identifier for this request.
    std::uint64_t id;

    // Connected client socket.
    int clientFd;

    // Original protocol request.
    RequestHeader request;

    // Bytes received after the request header.
    // Important for PUT because one recv() may contain
    // both the header and part of the body.
    std::string extraBytes;

    // Size used by the scheduler as the amount of work.
    std::size_t totalBytes;

    // Work still remaining.
    std::size_t remainingBytes;

    // Total bytes already served.
    std::size_t bytesServed;

    // Number of times this request has received service.
    std::size_t rounds;

    // Bytes of RR quantum that were forfeited.
    std::size_t forfeitedBytes;

    // Number of times the RR oversized-line escape (A14) was used.
    std::size_t a14EscapeCount;

    // DRR deficit counter.
    std::size_t deficit;

    // -------------------------------------------------
    // Persistent transfer state for RR / DRR preemption
    // -------------------------------------------------

    // Cached GET file contents.
    std::string transferData;

    // Current byte offset inside the GET file.
    std::size_t transferOffset;

    // Whether the GET response header has already been sent.
    bool responseHeaderSent;

    // Whether the PUT request has already been acknowledged.
    bool putAcknowledged;

    // PUT bytes received so far.
    std::string putData;

    // Time when the request entered the scheduler.
    std::chrono::steady_clock::time_point arrivalTime;

    // Time when service first started.
    std::chrono::steady_clock::time_point firstServiceTime;

    // Whether the request has started execution.
    bool started;

    // Whether the request has finished execution.
    bool completed;

    bool success;

    // Whether this request belongs to workload seeding.
    // Seeding requests should not appear in experiment metrics.
    bool isSeeding;

    // Whether metrics have already been recorded for this request.
    std::atomic<bool> metricsRecorded{false};

    ScheduledRequest()
        : id(0),
          clientFd(-1),
          totalBytes(0),
          remainingBytes(0),
          bytesServed(0),
          rounds(0),
          forfeitedBytes(0),
          a14EscapeCount(0),
          deficit(0),
          transferOffset(0),
          responseHeaderSent(false),
          putAcknowledged(false),
          started(false),
          completed(false),
          success(false),
          isSeeding(false)
    {
    }
};

#endif