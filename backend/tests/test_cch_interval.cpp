#include "algorithms/cch_profile.hpp"
#include "cch/cch_customization.hpp"
#include "cch/contraction_order.hpp"
#include <cassert>
#include <cmath>
#include <iostream>
#include <vector>

using namespace catchup;

namespace {

bool approx_eq(double a, double b, double tol = 1e-4) {
    return std::abs(a - b) <= tol;
}

} // namespace

int main() {
    // 4-node graph where path 0->1->3 has a sharp valley at t = 28800 (8:00 AM)
    // and path 0->2->3 is slower in the morning but faster in the evening.
    TimeDependentGraph g(5);  // node 4 disconnected
    g.add_arc(0, 1, TravelTimeProfile({{0.0, 100.0}, {28800.0, 20.0}, {57600.0, 150.0}}), true);
    g.add_arc(1, 3, TravelTimeProfile({{0.0, 100.0}, {28800.0, 20.0}, {57600.0, 150.0}}), true);
    g.add_arc(0, 2, TravelTimeProfile({{0.0, 120.0}, {28800.0, 120.0}, {57600.0, 30.0}}), true);
    g.add_arc(2, 3, TravelTimeProfile({{0.0, 120.0}, {28800.0, 120.0}, {57600.0, 30.0}}), true);

    CCHGraph cch = CCHGraph::build(g, compute_min_degree_order(g));
    customize_cch(cch, g);
    CCHProfile prof(cch, g);

    // 1. Interior valley near t = 28800 inside [14400, 43200]
    auto r1 = prof.query_interval(0, 3, 14400.0, 43200.0);
    assert(r1.found);
    assert(r1.best_departure_time > 28700.0 && r1.best_departure_time <= 28800.0);
    assert(r1.min_travel_time <= r1.profile.evaluate(28800.0) + EPS);
    assert(approx_eq(r1.min_travel_time, g.eval_path(r1.path, r1.best_departure_time)));
    assert(r1.min_travel_time < r1.max_travel_time_in_window);
    assert(r1.path == std::vector<NodeId>({0, 1, 3}));

    // 2. Decreasing window [0, 21600] -> best at right endpoint 21600
    auto r2 = prof.query_interval(0, 3, 0.0, 21600.0);
    assert(r2.found);
    assert(approx_eq(r2.best_departure_time, 21600.0, 1.0));
    assert(approx_eq(r2.min_travel_time, g.eval_path(r2.path, r2.best_departure_time)));

    // 3. Evening window [43200, 72000] -> switches to 0->2->3
    auto r3 = prof.query_interval(0, 3, 43200.0, 72000.0);
    assert(r3.found);
    assert(approx_eq(r3.min_travel_time, g.eval_path(r3.path, r3.best_departure_time)));
    assert(r3.path == std::vector<NodeId>({0, 2, 3}));

    // 4. Disconnected node
    auto r4 = prof.query_interval(0, 4, 0.0, 86400.0);
    assert(!r4.found);

    std::cout << "test_cch_interval passed! (valley_best_dep=" << r1.best_departure_time
              << ", min_tt=" << r1.min_travel_time << ")\n";
    return 0;
}
