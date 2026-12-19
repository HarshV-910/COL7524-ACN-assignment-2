#ifndef REQUEST_HANDLER_HPP
#define REQUEST_HANDLER_HPP

#include <memory>

#include "server_runtime.hpp"
#include "../scheduler/request.hpp"

void handleScheduledRequest(
    const std::shared_ptr<ScheduledRequest>& request,
    ServerRuntime& runtime
);

#endif