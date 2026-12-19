#include "protocol.hpp"

#include <iostream>

void testRequest(
    const std::string& message
)
{
    RequestHeader request;
    std::string error;

    bool success =
        parseRequestHeader(
            message,
            request,
            error
        );

    std::cout << "Message: ";

    for (char character : message)
    {
        if (character == '\n')
        {
            std::cout << "\\n";
        }
        else
        {
            std::cout << character;
        }
    }

    std::cout << "\n";

    if (!success)
    {
        std::cout
            << "Result: ERROR -> "
            << error
            << "\n\n";

        return;
    }

    std::cout << "Result: SUCCESS\n";

    if (request.type == RequestType::GET)
    {
        std::cout << "Type: GET\n";
        std::cout
            << "Name: "
            << request.name
            << "\n";
    }
    else if (request.type == RequestType::PUT)
    {
        std::cout << "Type: PUT\n";
        std::cout
            << "Name: "
            << request.name
            << "\n";

        std::cout
            << "Bytes: "
            << request.bytes
            << "\n";
    }
    else
    {
        std::cout << "Type: HEALTH\n";
    }

    std::cout << "\n";
}

int main()
{
    std::cout
        << "===== VALID REQUEST TESTS =====\n\n";

    testRequest("GET report.txt\n");

    testRequest("PUT notes.txt 512\n");

    testRequest("HEALTH\n");

    std::cout
        << "===== INVALID REQUEST TESTS =====\n\n";

    testRequest("GET\n");

    testRequest("PUT notes.txt abc\n");

    testRequest("UNKNOWN hello\n");

    std::cout
        << "===== MESSAGE GENERATION =====\n\n";

    std::cout
        << makeGetRequest("data.txt");

    std::cout
        << makePutRequest("upload.txt", 1234);

    std::cout
        << makeHealthRequest();

    std::cout
        << makeOkResponse(99);

    std::cout
        << makeErrorResponse("file not found");

    return 0;
}
