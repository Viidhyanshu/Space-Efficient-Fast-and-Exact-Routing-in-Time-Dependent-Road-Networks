#include "api/routing_engine.hpp"
#include "utils/network_loader.hpp"
#include <cassert>
#include <cmath>
#include <iostream>
#include <string>

using namespace catchup;

int main() {
    TimeDependentGraph city = generate_city_grid(8, 8);
    RoutingEngine engine(std::move(city));

    // 1. EA vs Dijkstra baseline
    auto ea = engine.query_ea(0, 63, 28800.0);
    auto base = engine.query_dijkstra_baseline(0, 63, 28800.0);
    assert(ea.found && base.found);
    assert(std::abs(ea.travel_time - base.travel_time) <= 1e-4);

    // 2. Coordinate-snapped EA
    const auto& src_loc = engine.graph().node_location(0);
    const auto& dst_loc = engine.graph().node_location(63);
    auto ea_coords = engine.query_ea_coords(src_loc.lat, src_loc.lon,
                                            dst_loc.lat, dst_loc.lon, 28800.0);
    assert(ea_coords.found);
    assert(std::abs(ea_coords.travel_time - ea.travel_time) <= 1e-4);

    // 3. Profile and Interval queries
    auto prof = engine.query_profile(0, 63);
    assert(prof.found);
    assert(!prof.path_switches.empty());

    auto iv = engine.query_interval(0, 63, 21600.0, 43200.0);
    assert(iv.found);
    assert(iv.min_travel_time <= ea.travel_time + 1e-4);

    // 4. Live traffic re-customization on first arc of optimal path
    assert(ea.path.size() >= 2);
    ArcId first_arc = engine.graph().find_arc(ea.path[0], ea.path[1]);
    assert(first_arc != INVALID_ARC);
    auto new_stats = engine.apply_congestion_multiplier(first_arc, 3.0);
    assert(new_stats.relevant_arcs > 0);
    auto ea_after = engine.query_ea(0, 63, 28800.0);
    auto base_after = engine.query_dijkstra_baseline(0, 63, 28800.0);
    assert(ea_after.found && base_after.found);
    assert(std::abs(ea_after.travel_time - base_after.travel_time) <= 1e-4);
    assert(ea_after.travel_time >= ea.travel_time - 1e-6);

    // 5. JSON serialization checks
    std::string s_json = engine.stats_json();
    std::string e_json = engine.ea_to_json(ea, &base);
    std::string p_json = engine.profile_to_json(prof);
    std::string i_json = engine.interval_to_json(iv);

    assert(s_json.find("\"total_expansions\":") != std::string::npos);
    assert(e_json.find("\"coordinates\":") != std::string::npos);
    assert(e_json.find("\"speedup\":") != std::string::npos);
    assert(p_json.find("\"path_switches\":") != std::string::npos);
    assert(i_json.find("\"best_departure_time\":") != std::string::npos);

    std::cout << "test_routing_engine passed! (ea_ms=" << ea.execution_time_ms
              << ", base_ms=" << base.execution_time_ms << ")\n";
    return 0;
}
