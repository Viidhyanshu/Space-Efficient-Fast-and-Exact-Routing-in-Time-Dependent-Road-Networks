#include "graph/td_graph.hpp"

#include <cassert>
#include <cmath>
#include <iostream>
#include <stdexcept>

using namespace catchup;

namespace {

bool approx_eq(double a, double b, double tol = 1e-6) {
    return std::abs(a - b) <= tol;
}

} // namespace

int main() {
    TimeDependentGraph g;
    const NodeId n0 = g.add_node(49.0094, 8.4044);
    const NodeId n1 = g.add_node(49.0135, 8.4195);
    const NodeId n2 = g.add_node(49.0069, 8.4037);

    assert(g.num_nodes() == 3);

    TravelTimeProfile p01({{0.0, 100.0}, {28800.0, 300.0}, {57600.0, 100.0}});
    TravelTimeProfile p12({{0.0, 200.0}, {28800.0, 400.0}, {57600.0, 200.0}});

    const ArcId a01 = g.add_arc(n0, n1, p01);
    const ArcId a12 = g.add_arc(n1, n2, p12);
    assert(g.num_arcs() == 2);
    assert(g.find_arc(n0, n1) == a01);
    assert(g.find_arc(n1, n2) == a12);
    assert(g.find_arc(n0, n2) == INVALID_ARC);
    assert(g.out_arcs(n0).size() == 1);
    assert(g.in_arcs(n1).size() == 1);

    // Verify EVAL([n0, n1, n2], 28800) = f01(28800) + f12(28800 + f01(28800))
    const Duration expected = p01.evaluate(28800.0) + p12.evaluate(28800.0 + p01.evaluate(28800.0));
    assert(approx_eq(g.eval_path({n0, n1, n2}, 28800.0), expected));
    assert(approx_eq(g.eval_path({n0}, 28800.0), 0.0));
    assert(g.eval_path({n0, n2}, 28800.0) == INF_TIME);

    // Reject non-FIFO arc when enforce_fifo = false
    bool threw = false;
    try {
        g.add_arc(n2, n0, TravelTimeProfile({{0.0, 300.0}, {100.0, 50.0}}), false);
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    assert(threw);

    // Enforce FIFO when flag is true
    const ArcId a20 = g.add_arc(n2, n0, TravelTimeProfile({{0.0, 300.0}, {100.0, 50.0}}), true);
    assert(g.arc(a20).profile.is_fifo());

    // Update profile
    g.update_arc_profile(a01, TravelTimeProfile::constant(150.0));
    assert(approx_eq(g.arc(a01).profile.evaluate(28800.0), 150.0));

    std::cout << "test_td_graph passed!\n";
    return 0;
}
