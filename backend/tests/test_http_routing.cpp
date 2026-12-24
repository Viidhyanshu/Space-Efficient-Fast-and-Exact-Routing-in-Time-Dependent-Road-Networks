#include "api/http_server.hpp"
#include "utils/network_loader.hpp"
#include <cassert>
#include <cstdlib>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

using namespace catchup;

int main() {
    TimeDependentGraph city = generate_city_grid(6, 6);
    RoutingEngine engine(std::move(city));

    // 1. OPTIONS preflight
    auto r_opt = handle_http_request(engine, "OPTIONS", "/api/route");
    assert(r_opt.status_code == 204);

    // 2. GET /api/health & /api/stats
    auto r_health = handle_http_request(engine, "GET", "/api/health");
    assert(r_health.status_code == 200);
    assert(r_health.body.find("\"status\":\"ok\"") != std::string::npos);

    auto r_stats = handle_http_request(engine, "GET", "/api/stats");
    assert(r_stats.status_code == 200);
    assert(r_stats.body.find("\"nodes\":36") != std::string::npos);

    auto r_graph = handle_http_request(engine, "GET", "/api/graph");
    assert(r_graph.status_code == 200);
    assert(r_graph.body.find("\"arcs\":[") != std::string::npos);

    // 3. GET /api/route (by node IDs and by coordinates)
    auto r_route = handle_http_request(engine, "GET", "/api/route?src=0&dst=35&dep=28800");
    assert(r_route.status_code == 200);
    assert(r_route.body.find("\"found\":true") != std::string::npos);
    assert(r_route.body.find("\"speedup\":") != std::string::npos);

    const auto& l0 = engine.graph().node_location(0);
    const auto& l35 = engine.graph().node_location(35);
    std::string coord_url = "/api/route?src_lat=" + std::to_string(l0.lat) +
                            "&src_lon=" + std::to_string(l0.lon) +
                            "&dst_lat=" + std::to_string(l35.lat) +
                            "&dst_lon=" + std::to_string(l35.lon) + "&dep=28800&compare=0";
    auto r_route_coords = handle_http_request(engine, "GET", coord_url);
    assert(r_route_coords.status_code == 200);
    assert(r_route_coords.body.find("\"found\":true") != std::string::npos);

    // 4. GET /api/profile & /api/interval
    auto r_prof = handle_http_request(engine, "GET", "/api/profile?src=0&dst=35");
    assert(r_prof.status_code == 200);
    assert(r_prof.body.find("\"breakpoints\":[") != std::string::npos);

    auto r_iv = handle_http_request(engine, "GET", "/api/interval?src=0&dst=35&start=25200&end=36000");
    assert(r_iv.status_code == 200);
    assert(r_iv.body.find("\"best_departure_time\":") != std::string::npos);

    // 5. Write endpoints require ADMIN_API_KEY and reject oversized payloads
    setenv("ADMIN_API_KEY", "test-secret", 1);
    auto r_unauth_load = handle_http_request(engine, "POST", "/api/graph/load", "0 0\n");
    assert(r_unauth_load.status_code == 401);
    auto r_unauth_upd = handle_http_request(engine, "POST", "/api/traffic/update",
                                            "{\"arc\":0,\"multiplier\":2.0}");
    assert(r_unauth_upd.status_code == 401);
    auto r_wrong_key = handle_http_request(engine, "POST", "/api/traffic/update",
                                           "{\"arc\":0,\"multiplier\":2.0}", "wrong");
    assert(r_wrong_key.status_code == 401);

    auto r_upd = handle_http_request(engine, "POST", "/api/traffic/update",
                                     "{\"arc\":0,\"multiplier\":2.0}", "test-secret");
    assert(r_upd.status_code == 200);
    assert(r_upd.body.find("\"customization_time_ms\":") != std::string::npos);

    std::string huge_body(11 * 1024 * 1024, 'x');
    auto r_huge = handle_http_request(engine, "POST", "/api/graph/load", huge_body, "test-secret");
    assert(r_huge.status_code == 413);

    // 6. Error handling (400 / 404) & out-of-bounds does not swap graph
    auto r_400 = handle_http_request(engine, "GET", "/api/route");
    assert(r_400.status_code == 400);

    auto r_oob = handle_http_request(
        engine, "GET",
        "/api/route?src_lat=19.076&src_lon=72.877&dst_lat=18.520&dst_lon=73.856&dep=28800");
    assert(r_oob.status_code == 400);
    assert(r_oob.body.find("outside loaded map coverage") != std::string::npos);
    assert(engine.graph().num_nodes() == 36);

    auto r_404 = handle_http_request(engine, "GET", "/api/unknown");
    assert(r_404.status_code == 404);

    // 7. Concurrent read-only queries share the immutable graph safely
    assert(r_stats.body.find("\"bounds\":{") != std::string::npos);
    std::vector<std::thread> threads;
    for (int t = 0; t < 4; ++t) {
        threads.emplace_back([&engine, t]() {
            double dep = 25200.0 + t * 3600.0;
            auto r = handle_http_request(
                engine, "GET", "/api/route?src=0&dst=35&dep=" + std::to_string(dep));
            assert(r.status_code == 200);
            assert(r.body.find("\"found\":true") != std::string::npos);
        });
    }
    for (auto& th : threads) th.join();

    // 8. GraphStore isolates dynamic graphs (Option B) without touching default engine (Option A)
    GraphStore store(engine, 2);
    const std::string tiny_a =
        "2 1\n"
        "0 28.600000 77.200000\n"
        "1 28.610000 77.210000\n"
        "0 1 2 0 100 43200 100\n";
    const std::string tiny_b =
        "3 2\n"
        "0 19.070000 72.870000\n"
        "1 19.080000 72.880000\n"
        "2 19.090000 72.890000\n"
        "0 1 2 0 100 43200 100\n"
        "1 2 2 0 100 43200 100\n";
    const std::string tiny_c =
        "2 1\n"
        "0 12.970000 77.590000\n"
        "1 12.980000 77.600000\n"
        "0 1 2 0 100 43200 100\n";

    auto ra = handle_http_request(store, "POST", "/api/graph/load", tiny_a, "test-secret");
    assert(ra.status_code == 200);
    assert(ra.body.find("\"graph_id\":\"g1\"") != std::string::npos);

    auto rb = handle_http_request(store, "POST", "/api/graph/load", tiny_b, "test-secret");
    assert(rb.status_code == 200);
    assert(rb.body.find("\"graph_id\":\"g2\"") != std::string::npos);

    // Default engine still has 36 nodes; g1 has 2; g2 has 3
    assert(handle_http_request(store, "GET", "/api/stats").body.find("\"nodes\":36") != std::string::npos);
    assert(handle_http_request(store, "GET", "/api/stats?graph_id=g1").body.find("\"nodes\":2") != std::string::npos);
    assert(handle_http_request(store, "GET", "/api/stats?graph_id=g2").body.find("\"nodes\":3") != std::string::npos);

    // Touch g1 so g2 becomes LRU, then add g3 -> g2 is evicted
    assert(handle_http_request(store, "GET", "/api/stats?graph_id=g1").status_code == 200);
    auto rc = handle_http_request(store, "POST", "/api/graph/load", tiny_c, "test-secret");
    assert(rc.status_code == 200);
    assert(rc.body.find("\"graph_id\":\"g3\"") != std::string::npos);
    assert(handle_http_request(store, "GET", "/api/stats?graph_id=g1").status_code == 200);
    assert(handle_http_request(store, "GET", "/api/stats?graph_id=g2").status_code == 404);
    assert(handle_http_request(store, "GET", "/api/stats?graph_id=g3").status_code == 200);

    // 9. Hardening: reject out-of-bounds graph counts and invalid arc endpoints
    auto r_bad_size = handle_http_request(store, "POST", "/api/graph/load",
                                          "999999999 0\n", "test-secret");
    assert(r_bad_size.status_code == 400);
    assert(r_bad_size.body.find("exceeds maximum") != std::string::npos);

    auto r_bad_arc = handle_http_request(store, "POST", "/api/graph/load",
                                         "2 1\n0 12.97 77.59\n1 12.98 77.60\n0 9 2 0 100 43200 100\n",
                                         "test-secret");
    assert(r_bad_arc.status_code == 400);

    // 10. Concurrent readers + writers + eviction against thread-safe GraphStore
    {
        GraphStore stress_store(engine, 4);
        std::vector<std::thread> workers;
        for (int t = 0; t < 6; ++t) {
            workers.emplace_back([&stress_store, &tiny_a, t]() {
                for (int i = 0; i < 15; ++i) {
                    if (t % 3 == 0 && i % 5 == 0) {
                        auto r = handle_http_request(stress_store, "POST", "/api/graph/load",
                                                     tiny_a, "test-secret");
                        assert(r.status_code == 200);
                    } else if (t % 3 == 1 && i % 7 == 0) {
                        auto r = handle_http_request(stress_store, "POST", "/api/traffic/update",
                                                     "{\"arc\":0,\"multiplier\":1.5}", "test-secret");
                        assert(r.status_code == 200);
                    } else {
                        auto r = handle_http_request(
                            stress_store, "GET",
                            "/api/route?src=0&dst=35&dep=" + std::to_string(25200 + i * 300) + "&compare=0");
                        assert(r.status_code == 200);
                        assert(r.body.find("\"found\":true") != std::string::npos);
                    }
                }
            });
        }
        for (auto& w : workers) w.join();
    }

    std::cout << "test_http_routing passed!\n";
    return 0;
}
