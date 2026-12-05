#include "algorithms/td_dijkstra.hpp"
#include "algorithms/td_profile_dijkstra.hpp"

#include <cassert>
#include <cmath>
#include <iostream>

using namespace catchup;

namespace {

bool approx_eq(double a, double b, double tol = 1e-4) {
    return std::abs(a - b) <= tol;
}

} // namespace

int main() {
    // 5-node network with time-dependent path switching
    TimeDependentGraph g(5);

    TravelTimeProfile city({
        {0.0, 100.0},
        {21600.0, 100.0},
        {28800.0, 320.0}, // 08:00 rush hour
        {36000.0, 120.0},
        {61200.0, 280.0}, // 17:00 rush hour
        {72000.0, 100.0},
    });
    TravelTimeProfile bypass = TravelTimeProfile::constant(180.0);

    g.add_arc(0, 1, city);
    g.add_arc(1, 3, city);
    g.add_arc(0, 2, bypass);
    g.add_arc(2, 3, bypass);
    g.add_arc(3, 4, TravelTimeProfile::constant(50.0));

    TDProfileDijkstra prof_dijkstra(g);
    TDDijkstra ea_dijkstra(g);

    auto prof_res = prof_dijkstra.query(0, 4);
    assert(prof_res.found);
    assert(prof_res.travel_time_profile.is_fifo());

    // Verify 24h profile matches point-by-point TD-Dijkstra across the entire day
    for (Timestamp tau = 0.0; tau < DEFAULT_PERIOD; tau += 60.0) {
        const auto ea_res = ea_dijkstra.query(0, 4, tau);
        assert(ea_res.found);
        const Duration prof_tt = prof_res.travel_time_profile.evaluate(tau);
        assert(approx_eq(prof_tt, ea_res.travel_time));
    }

    std::cout << "test_td_profile_dijkstra passed! (|f_st|="
              << prof_res.travel_time_profile.complexity() << ")\n";
    return 0;
}
