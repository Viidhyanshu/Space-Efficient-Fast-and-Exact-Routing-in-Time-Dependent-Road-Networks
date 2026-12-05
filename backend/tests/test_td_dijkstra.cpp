#include "algorithms/td_dijkstra.hpp"

#include <cassert>
#include <cmath>
#include <iostream>

using namespace catchup;

namespace {

bool approx_eq(double a, double b, double tol = 1e-6) {
    return std::abs(a - b) <= tol;
}

} // namespace

int main() {
    // Diamond network:
    // City route: 0 -> 1 -> 3 (fast at night: 100+100=200s, slow at 08:00 rush: 300+300=600s)
    // Bypass route: 0 -> 2 -> 3 (constant 350s)
    // Isolated node: 4
    TimeDependentGraph g(5);

    TravelTimeProfile city({
        {0.0, 100.0},
        {21600.0, 100.0},
        {28800.0, 300.0},
        {36000.0, 100.0},
    });
    TravelTimeProfile bypass = TravelTimeProfile::constant(175.0);

    g.add_arc(0, 1, city);
    g.add_arc(1, 3, city);
    g.add_arc(0, 2, bypass);
    g.add_arc(2, 3, bypass);

    TDDijkstra dijkstra(g);

    // 1. Source == Target
    auto self_res = dijkstra.query(0, 0, 7200.0);
    assert(self_res.found);
    assert(approx_eq(self_res.travel_time, 0.0));
    assert((self_res.path == std::vector<NodeId>{0}));

    // 2. Unreachable target
    auto unreach_res = dijkstra.query(0, 4, 7200.0);
    assert(!unreach_res.found);

    // 3. Off-peak (02:00 = 7200s): city route 0 -> 1 -> 3 wins (200s < 350s)
    auto night_res = dijkstra.query(0, 3, 7200.0);
    assert(night_res.found);
    assert((night_res.path == std::vector<NodeId>{0, 1, 3}));
    assert(approx_eq(night_res.travel_time, 200.0));
    assert(approx_eq(g.eval_path(night_res.path, 7200.0), night_res.travel_time));

    // 4. Morning rush (08:00 = 28800s): bypass route 0 -> 2 -> 3 wins (350s < 600s)
    auto rush_res = dijkstra.query(0, 3, 28800.0);
    assert(rush_res.found);
    assert((rush_res.path == std::vector<NodeId>{0, 2, 3}));
    assert(approx_eq(rush_res.travel_time, 350.0));
    assert(approx_eq(g.eval_path(rush_res.path, 28800.0), rush_res.travel_time));

    std::cout << "test_td_dijkstra passed!\n";
    return 0;
}
