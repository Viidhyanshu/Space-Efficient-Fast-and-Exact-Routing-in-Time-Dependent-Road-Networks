#pragma once

#include "graph/td_graph.hpp"
#include "utils/types.hpp"
#include <cstddef>
#include <vector>

namespace catchup {

// Phase 1: Metric-independent contraction ordering (Section 2.2).

// Greedy minimum-degree ordering on the undirected underlying graph of G.
// Works on any graph (including graphs without geographic coordinates).
std::vector<NodeId> compute_min_degree_order(const TimeDependentGraph& graph);

// Geographic Inertial Nested Dissection ordering using NodeLocation (lat, lon).
// Recursively bisects the graph along the axis yielding the smallest vertex separator,
// falling back to minimum-degree ordering for subgraphs of size <= base_threshold.
std::vector<NodeId> compute_inertial_nested_dissection_order(
    const TimeDependentGraph& graph,
    std::size_t base_threshold = 32);

} // namespace catchup
