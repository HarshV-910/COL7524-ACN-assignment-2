#ifndef METRICS_HPP
#define METRICS_HPP

#include <chrono>
#include <fstream>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>

#include "../scheduler/request.hpp"

class MetricsRecorder
{
public:
    explicit MetricsRecorder(const std::string& path)
        : startTime(std::chrono::steady_clock::now()), output(path)
    {
        if (!output)
            throw std::runtime_error("error: failed to open metrics file: " + path);

        // Required A23 CSV schema from the assignment guide.
        output << "request_id,op,filename,bytes,rounds,forfeited_bytes,arrival_ns,start_ns,finish_ns\n";
    }

    void record(const std::shared_ptr<ScheduledRequest>& request)
    {
        if (!request) return;

        const auto finishTime = std::chrono::steady_clock::now();
        const auto toNanoseconds = [this](const auto& time) {
            return std::chrono::duration_cast<std::chrono::nanoseconds>(time - startTime).count();
        };

        std::string type;
        if (request->request.type == RequestType::PUT) type = "PUT";
        else if (request->request.type == RequestType::GET) type = "GET";
        else type = "UNKNOWN";

        std::lock_guard<std::mutex> lock(metricsMutex);
        output << request->id << ','
               << type << ','
               << request->request.name << ','
               << request->totalBytes << ','
               << request->rounds << ','
               << request->forfeitedBytes << ','
               << toNanoseconds(request->arrivalTime) << ','
               << toNanoseconds(request->firstServiceTime) << ','
               << toNanoseconds(finishTime) << '\n';
        output.flush();
    }

private:
    std::chrono::steady_clock::time_point startTime;
    std::ofstream output;
    std::mutex metricsMutex;
};

#endif
