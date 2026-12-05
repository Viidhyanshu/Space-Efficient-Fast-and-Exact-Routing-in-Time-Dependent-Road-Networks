#include "algorithms/cch_profile.hpp"
#include "cch/cch_customization.hpp"
#include "cch/contraction_order.hpp"
#include <cassert>
#include <cmath>
#include <iostream>
#include <vector>

using namespace catchup;

int main() {
    // 6x6 grid + 1 disconnected node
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
            if (c + 1 < W) {
                NodeId v = static_cast<NodeId>(r * W + (c + 1));
                g.add_arc(u, v, TravelTimeProfile({{0.0, 40.0}, {43200.0, 80.0}}), true);
                g.add_arc(v, u, TravelTimeProfile({{0.0, 45.0}, {43200.0, 75.0}}), true);
            }
            if (r + 1 < H) {
                NodeId v = static_cast<NodeId>((r + 1) * W + c);
                g.add_arc(u, v, TravelTimeProfile({{0.0, 35.0}, {43200.0, 90.0}}), true);
                g.add_arc(v, u, TravelTimeProfile({{0.0, 50.0}, {43200.0, 70.0}}), true);
            }
        }
    }

    auto order = compute_inertial_nested_dissection_order(g, /*base_threshold=*/6);
    CCHGraph cch = CCHGraph::build(g, order);
    customize_cch(cch, g);

    CCHProfile profiler(cch, g);

    // 1. Trivial same-node corridor
    auto c_same = profiler.extract_corridor(0, 0);
    assert(c_same.found && c_same.best_upper == 0.0);
    assert(c_same.nodes == std::vector<NodeId>{0});

    // 2. Unreachable corridor
    auto c_unreach = profiler.extract_corridor(0, disconnected);
    assert(!c_unreach.found);

    // 3. Corner-to-corner corridor (0 -> 35)
    auto c_0_35 = profiler.extract_corridor(0, 35);
    assert(c_0_35.found);
    assert(c_0_35.best_upper < INF_TIME);
    assert(!c_0_35.meeting_nodes.empty());
    assert(!c_0_35.nodes.empty());
    assert(!c_0_35.up_arcs.empty() || !c_0_35.down_arcs.empty());

    std::cout << "test_cch_corridor passed! (corridor_nodes=" << c_0_35.nodes.size()
              << ", up_arcs=" << c_0_35.up_arcs.size()
              << ", down_arcs=" << c_0_35.down_arcs.size()
              << ", best_upper=" << c_0_35.best_upper << ")\n";
    return 0;
}
