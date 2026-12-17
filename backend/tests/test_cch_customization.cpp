#include "algorithms/cch_ea.hpp"
#include "algorithms/td_dijkstra.hpp"
#include "algorithms/td_profile_dijkstra.hpp"
#include "cch/cch_customization.hpp"
#include "cch/cch_ops.hpp"
#include "cch/contraction_order.hpp"
#include "utils/network_loader.hpp"
#include <cassert>
#include <cmath>
#include <iostream>
#include <vector>

using namespace catchup;

namespace {

bool approx_eq(double a, double b, double tol = 1e-5) {
    return std::abs(a - b) <= tol;
}

TravelTimeProfile make_sinusoidal_profile(std::size_t num_points,
                                          Duration base,
                                          Duration amp,
                                          double phase = 0.0) {
    std::vector<Breakpoint> bps;
    bps.reserve(num_points);
    for (std::size_t i = 0; i < num_points; ++i) {
        Timestamp t = (DEFAULT_PERIOD * static_cast<double>(i)) / static_cast<double>(num_points);
        Duration d = base + amp * std::sin(2.0 * M_PI * t / DEFAULT_PERIOD + phase);
        bps.push_back({t, d});
    }
    return TravelTimeProfile(std::move(bps)).enforce_fifo();
}

} // namespace

int main() {
    // 5-node graph:
    //   0 -> 1 -> 4  (fast in morning, slow at noon)
    //   0 -> 2 -> 3 -> 4  (slow in morning, fast at noon)
    //   0 -> 4  (direct slow highway, beats both only at midnight? no, let's make it competitive around 64800)
    // Contraction order: [1, 2, 3, 0, 4] so {0, 4} is the top-level edge!
    // Contracting 1, 2, 3 pushes all paths into lower triangles of {0, 4}!
    TimeDependentGraph g(5);
    g.add_arc(0, 1, TravelTimeProfile({{0.0, 50.0}, {43200.0, 250.0}, {72000.0, 80.0}}), true);
    g.add_arc(1, 4, TravelTimeProfile({{0.0, 50.0}, {43200.0, 250.0}, {72000.0, 80.0}}), true);

    g.add_arc(0, 2, TravelTimeProfile({{0.0, 200.0}, {43200.0, 40.0}, {72000.0, 150.0}}), true);
    g.add_arc(2, 3, TravelTimeProfile({{0.0, 150.0}, {43200.0, 40.0}, {72000.0, 150.0}}), true);
    g.add_arc(3, 4, TravelTimeProfile({{0.0, 150.0}, {43200.0, 40.0}, {72000.0, 150.0}}), true);

    g.add_arc(0, 4, TravelTimeProfile({{0.0, 300.0}, {43200.0, 300.0}, {64800.0, 110.0}}), true);

    CCHGraph cch = CCHGraph::build(g, {1, 2, 3, 0, 4});
    CustomizationStats stats = customize_cch(cch, g);
    assert(stats.relevant_arcs > 0);
    assert(stats.total_expansions > 0);

    ArcId cch_04 = cch.find_arc(0, 4);
    assert(cch_04 != INVALID_ARC);
    assert(cch.arc(cch_04).is_relevant());
    assert(cch.arc(cch_04).expansions.size() >= 2);

    TDProfileDijkstra oracle(g);
    ProfileQueryResult oracle_res = oracle.query(0, 4);
    assert(oracle_res.found);

    TravelTimeProfile rec = cch_reconstruct_profile(cch, g, cch_04);
    for (int t = 0; t < 86400; t += 300) {
        Timestamp tau = static_cast<Timestamp>(t);
        Duration expected = oracle_res.travel_time_profile.evaluate(tau);
        Duration via_eval = cch_eval(cch, g, cch_04, tau);
        Duration via_rec = rec.evaluate(tau);
        auto unpacked = cch_unpack(cch, g, cch_04, tau);
        assert(unpacked.found);
        assert(approx_eq(via_eval, expected));
        assert(approx_eq(via_rec, expected));
        assert(approx_eq(unpacked.travel_time, expected));
        assert(approx_eq(g.eval_path(unpacked.path, tau), expected));
    }

    // Also test with small beta = 10 to trigger bound approximation during customization
    TimeDependentGraph g2(4);
    g2.add_arc(0, 1, make_sinusoidal_profile(50, 100.0, 30.0, 0.0), true);
    g2.add_arc(1, 3, make_sinusoidal_profile(50, 120.0, 40.0, 1.0), true);
    g2.add_arc(0, 2, make_sinusoidal_profile(50, 110.0, 35.0, 2.0), true);
    g2.add_arc(2, 3, make_sinusoidal_profile(50, 110.0, 35.0, 3.0), true);

    CCHGraph cch2 = CCHGraph::build(g2, {1, 2, 0, 3});
    CustomizationStats stats2 = customize_cch(cch2, g2, /*beta=*/10, /*epsilon=*/1.0);
    assert(stats2.peak_working_breakpoints > 0);
    assert(stats2.total_expansions > 0);

    ArcId cch2_03 = cch2.find_arc(0, 3);
    assert(cch2_03 != INVALID_ARC);
    assert(cch2.arc(cch2_03).is_relevant());

    TDDijkstra dijk2(g2);
    for (int t = 0; t < 86400; t += 600) {
        Timestamp tau = static_cast<Timestamp>(t);
        auto ea = dijk2.query(0, 3, tau);
        assert(ea.found);
        Duration via_eval = cch_eval(cch2, g2, cch2_03, tau);
        assert(approx_eq(via_eval, ea.travel_time, 1e-4));
        assert(cch2.arc(cch2_03).min_tt <= ea.travel_time + 1e-5);
        assert(ea.travel_time <= cch2.arc(cch2_03).max_tt + 1e-5);
    }

    // Test perfect precustomization pruning: slow direct arc 0->1 (1000s) dominated by 0->2->1 (20+30=50s)
    TimeDependentGraph g3(3);
    g3.add_arc(0, 1, TravelTimeProfile::constant(1000.0), true);
    g3.add_arc(0, 2, TravelTimeProfile::constant(20.0), true);
    g3.add_arc(2, 1, TravelTimeProfile::constant(30.0), true);
    CCHGraph cch3 = CCHGraph::build(g3, {0, 1, 2});
    CustomizationStats stats3 = customize_cch(cch3, g3);
    assert(stats3.precust_pruned_arcs >= 1);
    assert(!cch3.arc(cch3.find_arc(0, 1)).is_relevant());

    // Test beta=8 customization exactness on 12x12 city grid
    TimeDependentGraph city12 = generate_city_grid(12, 12);
    auto order12 = compute_inertial_nested_dissection_order(city12, 16);
    CCHGraph cch12 = CCHGraph::build(city12, order12);
    CustomizationStats stats12 = customize_cch(cch12, city12, /*beta=*/8, /*epsilon=*/1.0);
    assert(stats12.relevant_arcs > 0 && stats12.total_expansions > 0);
    CCHEarliestArrival ea12(cch12, city12);
    TDDijkstra dijk12(city12);
    for (int t = 0; t < 86400; t += 14400) {
        auto r1 = ea12.query(0, 143, static_cast<Timestamp>(t));
        auto r2 = dijk12.query(0, 143, static_cast<Timestamp>(t));
        assert(r1.found && r2.found);
        assert(approx_eq(r1.travel_time, r2.travel_time, 1e-4));
    }

    std::cout << "test_cch_customization passed! (relevant_arcs=" << stats.relevant_arcs
              << ", expansions=" << stats.total_expansions << ")\n";
    return 0;
}
