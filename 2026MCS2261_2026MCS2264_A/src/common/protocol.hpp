#ifndef PROTOCOL_HPP
#define PROTOCOL_HPP

#include <cstddef>
#include <string>

enum class RequestType
{
    GET,
    PUT,
    HEALTH
};

struct RequestHeader
{
    RequestType type;

    std::string name;
    std::size_t bytes;
};

struct ResponseHeader
{
    bool success;

    std::size_t value;
    std::string reason;
};

// Send all bytes, even if send() performs a short write.
bool sendAll(
    int socketFd,
    const char *data,
    std::size_t size);

bool sendAll(
    int socketFd,
    const std::string &data);

// Read until '\n'.
// Anything received after '\n' is preserved in extraBytes.
bool receiveHeader(
    int socketFd,
    std::string &header,
    std::string &extraBytes);

// Read exactly 'bytes' bytes.
// 'extraBytes' is consumed first.
bool receiveExact(
    int socketFd,
    std::string &output,
    std::size_t bytes,
    std::string &extraBytes);

// Parse protocol headers.
bool parseRequestHeader(
    const std::string &header,
    RequestHeader &request,
    std::string &error);

bool parseResponseHeader(
    const std::string &header,
    ResponseHeader &response,
    std::string &error);

// Create protocol messages.
std::string makeGetRequest(
    const std::string &name);

std::string makePutRequest(
    const std::string &name,
    std::size_t bytes);

std::string makeHealthRequest();

std::string makeStartMetricsRequest();

std::string makeOkResponse(
    std::size_t value);

std::string makeErrorResponse(
    const std::string &reason);

#endif
