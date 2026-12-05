#pragma once

#include "algorithms/query_result.hpp"
#include "graph/td_graph.hpp"

namespace catchup {

// Baseline non-label-setting TD-Profile-Dijkstra (Section 2.1).
// Used as the exactness oracle for 24-hour profile queries.
class TDProfileDijkstra {
public:
    explicit TDProfileDijkstra(const TimeDependentGraph& graph);

    ProfileQueryResult query(NodeId source, NodeId target) const;

private:
    const TimeDependentGraph& graph_;
};

} // namespace catchup
