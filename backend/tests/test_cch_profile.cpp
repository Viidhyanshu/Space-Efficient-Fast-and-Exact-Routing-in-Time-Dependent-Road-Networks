#include "algorithms/cch_profile.hpp"
#include "algorithms/td_profile_dijkstra.hpp"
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

TravelTimeProfile make_rush_profile(Duration base, Duration peak, double phase) {
    std::vector<Breakpoint> bps;
    for (int i = 0; i < 12; ++i) {
        Timestamp t = static_cast<Timestamp>(i) * 7200.0;
        Duration d = base + peak * (0.5 + 0.5 * std::sin(2.0 * M_PI * t / DEFAULT_PERIOD + phase));
        bps.push_back({t, d});
    }
    return TravelTimeProfile(std::move(bps)).enforce_fifo();
}

} // namespace

int main() {
    // 1. 6x6 grid + 1 disconnected node
    const int W = 6;
    const int H = 6;
    TimeDependentGraph g;
    for (int r = 0; r < H; ++r) {
        for (int c = 0; c < W; ++c) {
            g.add_node(28.5 + 0.01 * r, 77.2 + 0.01 * c);
        }
    }
    NodeId disconnected = g.add_node(29.0, 78.0);

    for (int r = 0; r < H; ++r) {
        for (int c = 0; c < W; ++c) {
            NodeId u = static_cast<NodeId>(r * W + c);
            double phase = 0.4 * (r + c);
            if (c + 1 < W) {
                NodeId v = static_cast<NodeId>(r * W + (c + 1));
                g.add_arc(u, v, make_rush_profile(40.0 + 5.0 * r, 40.0, phase));
                g.add_arc(v, u, make_rush_profile(45.0 + 4.0 * c, 30.0, phase + 1.0));
            }
            if (r + 1 < H) {
                NodeId v = static_cast<NodeId>((r + 1) * W + c);
                g.add_arc(u, v, make_rush_profile(35.0 + 6.0 * c, 45.0, phase + 0.5));
                g.add_arc(v, u, make_rush_profile(50.0 + 3.0 * r, 25.0, phase + 1.5));
            }
        }
    }

    auto order = compute_inertial_nested_dissection_order(g, /*base_threshold=*/6);
    CCHGraph cch = CCHGraph::build(g, order);
    customize_cch(cch, g);

    CCHProfile cch_prof(cch, g);
    TDProfileDijkstra oracle(g);

    // Same node
    auto r_same = cch_prof.query(0, 0);
    assert(r_same.found && r_same.distinct_paths == 1);
    assert(r_same.travel_time_profile.evaluate(0.0) == 0.0);

    // Disconnected node
    auto r_unreach = cch_prof.query(0, disconnected);
    assert(!r_unreach.found);

    // Compare against TDProfileDijkstra across multiple OD pairs
    const std::vector<std::pair<NodeId, NodeId>> pairs = {
        {0, 35}, {35, 0}, {5, 30}, {2, 27}
    };
    for (const auto& [s, t] : pairs) {
        ProfileQueryResult r_cch = cch_prof.query(s, t);
        ProfileQueryResult r_oracle = oracle.query(s, t);
        assert(r_cch.found && r_oracle.found);

        for (int dep = 0; dep < 86400; dep += 120) {
            Timestamp tau = static_cast<Timestamp>(dep);
            Duration d_cch = r_cch.travel_time_profile.evaluate(tau);
            Duration d_ora = r_oracle.travel_time_profile.evaluate(tau);
            assert(approx_eq(d_cch, d_ora));
        }

        // Verify path_switches cover [0, DEFAULT_PERIOD) contiguously and evaluate accurately
        assert(!r_cch.path_switches.empty());
        assert(approx_eq(r_cch.path_switches.front().start_time, 0.0));
        assert(approx_eq(r_cch.path_switches.back().end_time, DEFAULT_PERIOD));
        for (std::size_t i = 0; i < r_cch.path_switches.size(); ++i) {
            const auto& sw = r_cch.path_switches[i];
            if (i + 1 < r_cch.path_switches.size()) {
                assert(approx_eq(sw.end_time, r_cch.path_switches[i + 1].start_time));
            }
            assert(!sw.path.empty());
            assert(sw.path.front() == s && sw.path.back() == t);
            Timestamp mid = 0.5 * (sw.start_time + sw.end_time);
            assert(approx_eq(g.eval_path(sw.path, mid),
                             r_cch.travel_time_profile.evaluate(mid)));
        }
    }

    // 2. Explicit path-switching diamond (distinct_paths >= 2)
    TimeDependentGraph g_sw(4);
    g_sw.add_arc(0, 1, TravelTimeProfile({{0.0, 50.0}, {43200.0, 250.0}, {72000.0, 60.0}}), true);
    g_sw.add_arc(1, 3, TravelTimeProfile({{0.0, 50.0}, {43200.0, 250.0}, {72000.0, 60.0}}), true);
    g_sw.add_arc(0, 2, TravelTimeProfile({{0.0, 200.0}, {43200.0, 40.0}, {72000.0, 200.0}}), true);
    g_sw.add_arc(2, 3, TravelTimeProfile({{0.0, 200.0}, {43200.0, 40.0}, {72000.0, 200.0}}), true);

    CCHGraph cch_sw = CCHGraph::build(g_sw, compute_min_degree_order(g_sw));
    customize_cch(cch_sw, g_sw);
    CCHProfile prof_sw(cch_sw, g_sw);
    auto res_sw = prof_sw.query(0, 3);
    assert(res_sw.found);
    assert(res_sw.distinct_paths == 2);

    // 3. Verify UNPACKPATHS/COMBINE captures path switches even when merged PLF is collinear/constant
    TimeDependentGraph g_col(4);
    g_col.add_arc(0, 1, TravelTimeProfile::constant(50.0), true);
    g_col.add_arc(1, 3, TravelTimeProfile::constant(50.0), true);
    g_col.add_arc(0, 2, TravelTimeProfile({{0.0, 80.0}, {30000.0, 40.0}, {60000.0, 80.0}}), true);
    g_col.add_arc(2, 3, TravelTimeProfile::constant(40.0), true);
    CCHGraph cch_col = CCHGraph::build(g_col, compute_min_degree_order(g_col));
    customize_cch(cch_col, g_col);
    CCHProfile prof_col(cch_col, g_col);
    auto res_col = prof_col.query(0, 3);
    assert(res_col.found);
    assert(res_col.distinct_paths == 2);
    assert(res_col.path_switches.size() >= 3);

    // 4. Verify dominated corridor branch is pruned cleanly by scalar bounds
    TimeDependentGraph g_pruned(4);
    g_pruned.add_arc(0, 1, make_rush_profile(30.0, 20.0, 0.0), true);
    g_pruned.add_arc(1, 3, make_rush_profile(40.0, 15.0, 1.0), true);
    g_pruned.add_arc(0, 2, make_rush_profile(500.0, 100.0, 0.5), true);
    g_pruned.add_arc(2, 3, make_rush_profile(500.0, 100.0, 1.5), true);
    CCHGraph cch_pruned = CCHGraph::build(g_pruned, compute_min_degree_order(g_pruned));
    customize_cch(cch_pruned, g_pruned);
    CCHProfile prof_pruned(cch_pruned, g_pruned);
    auto res_pruned = prof_pruned.query(0, 3);
    assert(res_pruned.found);
    assert(res_pruned.distinct_paths == 1);
    assert(res_pruned.path_switches.size() == 1);
    assert((res_pruned.path_switches[0].path == std::vector<NodeId>{0, 1, 3}));

    std::cout << "test_cch_profile passed! (diamond_switches=" << res_sw.path_switches.size()
              << ", distinct_paths=" << res_sw.distinct_paths << ")\n";
    return 0;
}
