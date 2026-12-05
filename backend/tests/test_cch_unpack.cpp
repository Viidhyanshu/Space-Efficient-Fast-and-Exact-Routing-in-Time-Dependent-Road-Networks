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
    TimeDependentGraph g(4);
    TravelTimeProfile p10({{0.0, 100.0}, {43200.0, 200.0}});
    TravelTimeProfile p02({{0.0, 150.0}, {43200.0, 50.0}});
    TravelTimeProfile p23({{0.0, 80.0}, {43200.0, 120.0}});
    TravelTimeProfile p13_direct({{0.0, 400.0}, {43200.0, 300.0}});

    ArcId a10 = g.add_arc(1, 0, p10, true);
    ArcId a02 = g.add_arc(0, 2, p02, true);
    ArcId a23 = g.add_arc(2, 3, p23, true);
    ArcId a13 = g.add_arc(1, 3, p13_direct, true);

    CCHGraph cch = CCHGraph::build(g, {0, 1, 2, 3});

    ArcId cch_10 = cch.find_arc(1, 0);
    ArcId cch_02 = cch.find_arc(0, 2);
    ArcId cch_12 = cch.find_arc(1, 2);
    ArcId cch_23 = cch.find_arc(2, 3);
    ArcId cch_13 = cch.find_arc(1, 3);

    cch.arc(cch_12).expansions.push_back(Expansion::make_triangle(cch_10, cch_02, 0.0));
    cch.arc(cch_13).expansions.push_back(Expansion::make_original(a13, 0.0));
    cch.arc(cch_13).expansions.push_back(Expansion::make_triangle(cch_12, cch_23, 21600.0));
    cch.arc(cch_13).expansions.push_back(Expansion::make_original(a13, 64800.0));

    // 1. Direct base arc unpack
    auto r10 = cch_unpack(cch, g, cch_10, 0.0);
    assert(r10.found);
    assert(r10.orig_arcs == std::vector<ArcId>{a10});
    assert(r10.path == std::vector<NodeId>({1, 0}));
    assert(approx_eq(r10.travel_time, p10.evaluate(0.0)));

    // 2. Time-dependent switching on cch_13:
    // At t = 10000 -> direct [1, 3]
    auto r_morning = cch_unpack(cch, g, cch_13, 10000.0);
    assert(r_morning.found);
    assert(r_morning.orig_arcs == std::vector<ArcId>{a13});
    assert(r_morning.path == std::vector<NodeId>({1, 3}));
    assert(approx_eq(r_morning.travel_time, g.eval_path(r_morning.path, 10000.0)));

    // At t = 43200 -> unpacked [1, 0, 2, 3]
    auto r_noon = cch_unpack(cch, g, cch_13, 43200.0);
    assert(r_noon.found);
    assert(r_noon.orig_arcs == std::vector<ArcId>({a10, a02, a23}));
    assert(r_noon.path == std::vector<NodeId>({1, 0, 2, 3}));
    assert(approx_eq(r_noon.travel_time, g.eval_path(r_noon.path, 43200.0)));

    // 3. Multi-arc CCH path unpack: {cch_12, cch_23}
    auto r_multi = cch_unpack_path(cch, g, {cch_12, cch_23}, 43200.0);
    assert(r_multi.found);
    assert(r_multi.orig_arcs == std::vector<ArcId>({a10, a02, a23}));
    assert(r_multi.path == std::vector<NodeId>({1, 0, 2, 3}));
    assert(approx_eq(r_multi.travel_time, r_noon.travel_time));

    // 4. Irrelevant / invalid arc returns not found
    ArcId cch_31 = cch.find_arc(3, 1);
    auto r_bad = cch_unpack(cch, g, cch_31, 0.0);
    assert(!r_bad.found);
    assert(r_bad.travel_time == INF_TIME);
    assert(r_bad.orig_arcs.empty());
    assert(r_bad.path.empty());

    std::cout << "test_cch_unpack passed!\n";
    return 0;
}
