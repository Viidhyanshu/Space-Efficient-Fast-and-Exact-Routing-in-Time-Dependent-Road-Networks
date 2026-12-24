#pragma once

#include "api/routing_engine.hpp"
#include <cstddef>
#include <cstdint>
#include <list>
#include <memory>
#include <string>
#include <unordered_map>

namespace catchup {

struct HttpResponse {
    int status_code = 200;
    std::string content_type = "application/json";
    std::string body;
};

// Bounded LRU cache of isolated RoutingEngine instances for Option B (multi-map per search).
// The default startup engine (Option A) is never evicted or overwritten by dynamic loads.
class GraphStore {
public:
    explicit GraphStore(RoutingEngine& default_engine, std::size_t max_dynamic = 16);

    RoutingEngine& default_engine() { return default_engine_; }
    const RoutingEngine& default_engine() const { return default_engine_; }

    // Look up a graph by id. Empty id returns the default engine; unknown id returns nullptr.
    RoutingEngine* get(const std::string& graph_id);

    // Insert a newly loaded graph under a fresh unique id, evicting the least-recently-used
    // dynamic graph if max_dynamic_ is exceeded.
    std::string add(TimeDependentGraph graph);

    std::size_t dynamic_count() const { return entries_.size(); }

private:
    RoutingEngine& default_engine_;
    std::size_t max_dynamic_;
    uint64_t next_id_ = 1;
    std::list<std::string> lru_;
    std::unordered_map<std::string, std::pair<std::unique_ptr<RoutingEngine>,
                                              std::list<std::string>::iterator>> entries_;
};

// Pure request dispatchers (unit-testable without binding sockets).
HttpResponse handle_http_request(RoutingEngine& engine,
                                 const std::string& method,
                                 const std::string& target_url,
                                 const std::string& body = "",
                                 const std::string& api_key = "");

HttpResponse handle_http_request(GraphStore& store,
                                 const std::string& method,
                                 const std::string& target_url,
                                 const std::string& body = "",
                                 const std::string& api_key = "");

// Lightweight POSIX TCP HTTP/1.1 server with CORS enabled.
class HttpServer {
public:
    explicit HttpServer(RoutingEngine& engine);

    // Blocking accept loop on bind_addr:port (defaults to 127.0.0.1).
    // Returns false on socket bind/listen failure.
    bool serve(uint16_t port, const std::string& bind_addr = "127.0.0.1");

private:
    RoutingEngine& engine_;
};

} // namespace catchup
