#pragma once

#include "algorithms/query_result.hpp"
#include "graph/td_graph.hpp"

namespace catchup {

// Baseline label-setting Time-Dependent Dijkstra algorithm (Section 2.1).
// Used as the exactness oracle and benchmark baseline for CATCHUp.
class TDDijkstra {
public:
    explicit TDDijkstra(const TimeDependentGraph& graph);

    EarliestArrivalResult query(NodeId source, NodeId target, Timestamp departure_time) const;

private:
    const TimeDependentGraph& graph_;
};

} // namespace catchup
