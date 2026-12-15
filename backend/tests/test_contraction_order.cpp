#include "cch/cch_customization.hpp"
#include "cch/cch_graph.hpp"
#include "cch/contraction_order.hpp"
#include <algorithm>
#include <cassert>
#include <iostream>
#include <vector>

using namespace catchup;

namespace {

void assert_valid_permutation(const std::vector<NodeId>& order, std::size_t n) {
    assert(order.size() == n);
    std::vector<bool> seen(n, false);
    for (NodeId u : order) {
        assert(u < n);
        assert(!seen[u]);
        seen[u] = true;
    }
}

} // namespace

int main() {
    // 1. 8x8 geographic grid graph (64 nodes)
    const int W = 8;
    const int H = 8;
    const std::size_t N = static_cast<std::size_t>(W * H);
    TimeDependentGraph grid;
    for (int r = 0; r < H; ++r) {
        for (int c = 0; c < W; ++c) {
            grid.add_node(28.5 + 0.01 * r, 77.2 + 0.01 * c);
        }
    }
    auto prof = TravelTimeProfile::constant(30.0);
    for (int r = 0; r < H; ++r) {
        for (int c = 0; c < W; ++c) {
            NodeId u = static_cast<NodeId>(r * W + c);
            if (c + 1 < W) {
                NodeId v = static_cast<NodeId>(r * W + (c + 1));
                grid.add_arc(u, v, prof);
                grid.add_arc(v, u, prof);
            }
            if (r + 1 < H) {
                NodeId v = static_cast<NodeId>((r + 1) * W + c);
                grid.add_arc(u, v, prof);
                grid.add_arc(v, u, prof);
            }
        }
    }

    auto min_deg = compute_min_degree_order(grid);
    assert_valid_permutation(min_deg, N);
    CCHGraph cch_md = CCHGraph::build(grid, min_deg);
    assert(cch_md.num_nodes() == N);

    auto nd_order = compute_inertial_nested_dissection_order(grid, /*base_threshold=*/8);
    assert_valid_permutation(nd_order, N);
    CCHGraph cch_nd = CCHGraph::build(grid, nd_order);
    assert(cch_nd.num_nodes() == N);
    CustomizationStats stats = customize_cch(cch_nd, grid);
    assert(stats.relevant_arcs + stats.precust_pruned_arcs == cch_nd.num_arcs());

    // 2. Degenerate coordinates (all 0, 0) fallback to minimum-degree
    TimeDependentGraph no_coords(16);
    for (NodeId i = 0; i + 1 < 16; ++i) {
        no_coords.add_arc(i, i + 1, prof);
        no_coords.add_arc(i + 1, i, prof);
    }
    auto nd_fallback = compute_inertial_nested_dissection_order(no_coords, /*base_threshold=*/4);
    assert_valid_permutation(nd_fallback, 16);

    // 3. Empty graph
    TimeDependentGraph empty_g(0);
    assert(compute_min_degree_order(empty_g).empty());
    assert(compute_inertial_nested_dissection_order(empty_g).empty());

    // 4. Barbell graph with 2-node bottleneck: FlowCutter finds small separator
    TimeDependentGraph barbell;
    for (NodeId i = 0; i < 9; ++i) {
        barbell.add_node(0.0, static_cast<double>(i) * 0.001);
    }
    barbell.add_node(0.0, 0.05);
    barbell.add_node(0.0, 0.051);
    for (NodeId i = 11; i < 20; ++i) {
        barbell.add_node(0.0, 0.1 + static_cast<double>(i) * 0.001);
    }
    for (NodeId i = 0; i < 9; ++i) {
        for (NodeId j = i + 1; j < 9; ++j) {
            barbell.add_arc(i, j, prof);
            barbell.add_arc(j, i, prof);
        }
    }
    for (NodeId i = 11; i < 20; ++i) {
        for (NodeId j = i + 1; j < 20; ++j) {
            barbell.add_arc(i, j, prof);
            barbell.add_arc(j, i, prof);
        }
    }
    barbell.add_arc(8, 9, prof);
    barbell.add_arc(9, 8, prof);
    barbell.add_arc(9, 10, prof);
    barbell.add_arc(10, 9, prof);
    barbell.add_arc(10, 11, prof);
    barbell.add_arc(11, 10, prof);

    auto bb_order = compute_inertial_nested_dissection_order(barbell, /*base_threshold=*/4);
    assert_valid_permutation(bb_order, 20);
    CCHGraph cch_bb = CCHGraph::build(barbell, bb_order);
    // Top-level separator must be one of the bridge nodes {8, 9, 10, 11} with minimal fill-in
    NodeId top = bb_order.back();
    assert(top >= 8 && top <= 11);
    assert(cch_bb.num_edges() <= 85);

    std::cout << "test_contraction_order passed! (grid_nd_edges=" << cch_nd.num_edges()
              << ", grid_md_edges=" << cch_md.num_edges() << ")\n";
    return 0;
}
