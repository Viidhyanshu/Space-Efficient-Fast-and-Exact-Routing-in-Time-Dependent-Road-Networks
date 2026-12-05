#include "cch/cch_ops.hpp"
#include <cassert>
#include <cmath>
#include <iostream>
#include <vector>

using namespace catchup;

namespace {

bool approx_eq(double a, double b, double tol = 1e-6) {
    return std::abs(a - b) <= tol;
}

} // namespace

int main() {
    // 4-node graph with contraction order [0, 1, 2, 3]:
    // 1 -> 0 (time-dependent), 0 -> 2 (time-dependent), 2 -> 3 (time-dependent), 1 -> 3 (direct)
    TimeDependentGraph g(4);
    TravelTimeProfile p10({{0.0, 100.0}, {43200.0, 200.0}});
    TravelTimeProfile p02({{0.0, 150.0}, {43200.0, 50.0}});
    TravelTimeProfile p23({{0.0, 80.0}, {43200.0, 120.0}});
    TravelTimeProfile p13_direct({{0.0, 400.0}, {43200.0, 300.0}});

    g.add_arc(1, 0, p10, true);
    g.add_arc(0, 2, p02, true);
    ArcId a23 = g.add_arc(2, 3, p23, true);
    ArcId a13 = g.add_arc(1, 3, p13_direct, true);

    CCHGraph cch = CCHGraph::build(g, {0, 1, 2, 3});

    ArcId cch_10 = cch.find_arc(1, 0);
    ArcId cch_02 = cch.find_arc(0, 2);
    ArcId cch_12 = cch.find_arc(1, 2);
    ArcId cch_23 = cch.find_arc(2, 3);
    ArcId cch_13 = cch.find_arc(1, 3);

    // 1. Base arc fallback (expansions empty, orig_arc set)
    assert(approx_eq(cch_eval(cch, g, cch_10, 0.0), p10.evaluate(0.0)));
    assert(approx_eq(cch_eval(cch, g, cch_02, 43200.0), p02.evaluate(43200.0)));

    // 2. Two-level nested expansion:
    //    1 -> 2 expands via (1 -> 0, 0 -> 2) for all t >= 0
    //    1 -> 3 uses original direct arc on [0, 21600), triangle (1->2, 2->3) on [21600, 64800),
    //    and wraps around to original direct arc on [64800, 86400).
    cch.arc(cch_12).expansions.push_back(Expansion::make_triangle(cch_10, cch_02, 0.0));
    cch.arc(cch_13).expansions.push_back(Expansion::make_original(a13, 0.0));
    cch.arc(cch_13).expansions.push_back(Expansion::make_triangle(cch_12, cch_23, 21600.0));
    cch.arc(cch_13).expansions.push_back(Expansion::make_original(a13, 64800.0));

    // Check [0, 21600) -> direct 1->3
    assert(approx_eq(cch_eval(cch, g, cch_13, 10000.0), g.eval_path({1, 3}, 10000.0)));
    // Check [21600, 64800) -> nested 1->0->2->3
    assert(approx_eq(cch_eval(cch, g, cch_13, 43200.0), g.eval_path({1, 0, 2, 3}, 43200.0)));
    // Check [64800, 86400) -> direct 1->3
    assert(approx_eq(cch_eval(cch, g, cch_13, 75000.0), g.eval_path({1, 3}, 75000.0)));

    // 3. Test periodic wrap-around when first start_time > 0
    cch.arc(cch_23).expansions.push_back(Expansion::make_original(a23, 10000.0));
    assert(approx_eq(cch_eval(cch, g, cch_23, 5000.0), p23.evaluate(5000.0)));
    // And tau >= DEFAULT_PERIOD wraps cleanly
    assert(approx_eq(cch_eval(cch, g, cch_13, DEFAULT_PERIOD + 43200.0),
                     g.eval_path({1, 0, 2, 3}, 43200.0)));

    // 4. Invalid / irrelevant arc returns INF_TIME
    ArcId cch_31 = cch.find_arc(3, 1);
    assert(cch_eval(cch, g, cch_31, 0.0) == INF_TIME);
    assert(cch_eval(cch, g, INVALID_ARC, 0.0) == INF_TIME);

    std::cout << "test_cch_eval passed!\n";
    return 0;
}
