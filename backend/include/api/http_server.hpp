#pragma once

#include "api/routing_engine.hpp"
#include <cstdint>
#include <string>

namespace catchup {

struct HttpResponse {
    int status_code = 200;
    std::string content_type = "application/json";
    std::string body;
};

// Pure request dispatcher (unit-testable without binding sockets).
HttpResponse handle_http_request(RoutingEngine& engine,
                                 const std::string& method,
                                 const std::string& target_url,
                                 const std::string& body = "",
                                 const std::string& api_key = "");

// Lightweight POSIX TCP HTTP/1.1 server with CORS enabled.
class HttpServer {
public:
    explicit HttpServer(RoutingEngine& engine);

    // Blocking accept loop on 0.0.0.0:port. Returns false on socket bind/listen failure.
    bool serve(uint16_t port);

private:
    RoutingEngine& engine_;
};

} // namespace catchup
