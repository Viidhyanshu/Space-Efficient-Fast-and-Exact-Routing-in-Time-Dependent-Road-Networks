#include "algorithms/cch_ea.hpp"
#include "algorithms/td_dijkstra.hpp"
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
    // 6x6 grid + 1 disconnected node (node 36)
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
            double phase = 0.3 * (r + c);
            if (c + 1 < W) {
                NodeId v = static_cast<NodeId>(r * W + (c + 1));
                g.add_arc(u, v, make_rush_profile(40.0 + 5.0 * r, 30.0, phase));
                g.add_arc(v, u, make_rush_profile(45.0 + 4.0 * c, 25.0, phase + 1.0));
            }
            if (r + 1 < H) {
                NodeId v = static_cast<NodeId>((r + 1) * W + c);
                g.add_arc(u, v, make_rush_profile(35.0 + 6.0 * c, 35.0, phase + 0.5));
                g.add_arc(v, u, make_rush_profile(50.0 + 3.0 * r, 20.0, phase + 1.5));
            }
        }
    }

    auto order = compute_inertial_nested_dissection_order(g, /*base_threshold=*/6);
    CCHGraph cch = CCHGraph::build(g, order);
    customize_cch(cch, g);

    CCHEarliestArrival cch_ea(cch, g);
    TDDijkstra dijk(g);

    // Same source and target
    auto same_res = cch_ea.query(0, 0, 3600.0);
    assert(same_res.found && same_res.travel_time == 0.0);
    assert(same_res.path == std::vector<NodeId>{0});

    // Unreachable node
    auto unreach = cch_ea.query(0, disconnected, 3600.0);
    assert(!unreach.found);

    // Verify exact agreement with TDDijkstra across multiple OD pairs & departure times
    const std::vector<std::pair<NodeId, NodeId>> pairs = {
        {0, 35}, {35, 0}, {5, 30}, {2, 27}, {14, 19}
    };
    for (const auto& [s, t] : pairs) {
        for (int dep = 0; dep < 86400; dep += 7200) {
            Timestamp tau = static_cast<Timestamp>(dep);
            auto r_cch = cch_ea.query(s, t, tau);
            auto r_dijk = dijk.query(s, t, tau);
            assert(r_cch.found == r_dijk.found);
            assert(r_cch.found);
            assert(approx_eq(r_cch.travel_time, r_dijk.travel_time));
            assert(approx_eq(r_cch.arrival_time, r_dijk.arrival_time));
            assert(!r_cch.path.empty());
            assert(r_cch.path.front() == s && r_cch.path.back() == t);
            assert(approx_eq(g.eval_path(r_cch.path, tau), r_cch.travel_time));
        }
    }

    // Verify one-level lazy unpacking on deeply nested approximated shortcuts (beta=4)
    CCHGraph cch_approx = CCHGraph::build(g, order);
    customize_cch(cch_approx, g, /*beta=*/4, /*epsilon=*/1.0);
    CCHEarliestArrival cch_ea_approx(cch_approx, g);
    for (const auto& [s, t] : pairs) {
        for (int dep = 0; dep < 86400; dep += 10800) {
            Timestamp tau = static_cast<Timestamp>(dep);
            auto r_cch = cch_ea_approx.query(s, t, tau);
            auto r_dijk = dijk.query(s, t, tau);
            assert(r_cch.found == r_dijk.found && r_cch.found);
            assert(approx_eq(r_cch.travel_time, r_dijk.travel_time));
            assert(approx_eq(g.eval_path(r_cch.path, tau), r_cch.travel_time));
        }
    }

    std::cout << "test_cch_ea passed!\n";
    return 0;
}
