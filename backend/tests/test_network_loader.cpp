#include "algorithms/cch_ea.hpp"
#include "algorithms/cch_profile.hpp"
#include "algorithms/td_dijkstra.hpp"
#include "cch/cch_customization.hpp"
#include "cch/contraction_order.hpp"
#include "utils/network_loader.hpp"
#include <cassert>
#include <cmath>
#include <iostream>
#include <sstream>

using namespace catchup;

int main() {
    // 1. Haversine sanity check (~111.195 km per degree of latitude)
    double d_deg = haversine_meters(0.0, 0.0, 1.0, 0.0);
    assert(d_deg > 111000.0 && d_deg < 111400.0);

    // 2. Rush-hour profile sanity check
    TravelTimeProfile rush = generate_rush_hour_profile(60.0, 0.6, 0.8, 24);
    assert(rush.is_fifo());
    assert(rush.evaluate(30600.0) > rush.evaluate(3600.0));  // 08:30 > 01:00
    assert(rush.evaluate(64800.0) > rush.evaluate(3600.0));  // 18:00 > 01:00

    // 3. Synthetic 10x10 city grid end-to-end with CCH-EA and CCH-Profile
    TimeDependentGraph city = generate_city_grid(10, 10);
    assert(city.num_nodes() == 100);
    assert(city.num_arcs() > 300);

    auto order = compute_inertial_nested_dissection_order(city, /*base_threshold=*/12);
    CCHGraph cch = CCHGraph::build(city, order);
    customize_cch(cch, city);

    CCHEarliestArrival ea(cch, city);
    TDDijkstra dijk(city);
    for (int t = 0; t < 86400; t += 14400) {
        auto r1 = ea.query(0, 99, static_cast<Timestamp>(t));
        auto r2 = dijk.query(0, 99, static_cast<Timestamp>(t));
        assert(r1.found && r2.found);
        assert(std::abs(r1.travel_time - r2.travel_time) <= 1e-4);
    }

    // 4. Nearest node snapping
    const auto& loc_55 = city.node_location(55);
    assert(find_nearest_node(city, loc_55.lat + 1e-5, loc_55.lon - 1e-5) == 55);

    // 5. Stream loader
    std::istringstream iss(
        "3 2\n"
        "0 28.600 77.200\n"
        "1 28.610 77.210\n"
        "2 28.620 77.220\n"
        "0 1 2 0 100 43200 150\n"
        "1 2 2 0 80 43200 120\n");
    TimeDependentGraph loaded = load_graph_from_stream(iss);
    assert(loaded.num_nodes() == 3);
    assert(loaded.num_arcs() == 2);
    assert(std::abs(loaded.node_location(1).lat - 28.610) < 1e-9);
    assert(std::abs(loaded.arc(0).profile.evaluate(0.0) - 100.0) < 1e-6);

    // 6. DIMACS .gr + .co + .td loader
    std::istringstream gr_in(
        "c sample\n"
        "p sp 3 2\n"
        "a 1 2 500\n"
        "a 2 3 600\n");
    std::istringstream co_in(
        "p aux sp co 3\n"
        "v 1 77200000 28600000\n"
        "v 2 77210000 28610000\n"
        "v 3 77220000 28620000\n");
    std::istringstream td_in("1 2 2 0 40 43200 75\n");
    TimeDependentGraph dimacs_g = load_dimacs_from_streams(gr_in, &co_in, &td_in, 0.1, false);
    assert(dimacs_g.num_nodes() == 3 && dimacs_g.num_arcs() == 2);
    assert(std::abs(dimacs_g.node_location(0).lat - 28.6) < 1e-6);
    assert(std::abs(dimacs_g.arc(0).profile.evaluate(0.0) - 40.0) < 1e-6);
    assert(std::abs(dimacs_g.arc(1).profile.evaluate(0.0) - 60.0) < 1e-6);

    // 7. CSV loader
    std::istringstream csv_n("id,lat,lon\n10,28.60,77.20\n20,28.61,77.21\n");
    std::istringstream csv_e("from,to,profile\n10,20,0:30;43200:55\n");
    TimeDependentGraph csv_g = load_csv_from_streams(csv_n, csv_e, false);
    assert(csv_g.num_nodes() == 2 && csv_g.num_arcs() == 1);
    assert(std::abs(csv_g.arc(0).profile.evaluate(0.0) - 30.0) < 1e-6);

    // 8. OSM Overpass JSON loader
    std::istringstream osm_in(
        R"({"elements":[)"
        R"({"type":"node","id":101,"lat":28.600,"lon":77.200},)"
        R"({"type":"node","id":102,"lat":28.610,"lon":77.200},)"
        R"({"type":"way","id":500,"nodes":[101,102],"tags":{"highway":"primary"}})"
        R"(]})");
    TimeDependentGraph osm_g = load_osm_json_from_stream(osm_in, false);
    assert(osm_g.num_nodes() == 2 && osm_g.num_arcs() == 2);

    std::cout << "test_network_loader passed! (city_nodes=" << city.num_nodes()
              << ", city_arcs=" << city.num_arcs() << ")\n";
    return 0;
}
