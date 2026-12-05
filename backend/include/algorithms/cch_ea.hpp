#pragma once

#include "algorithms/query_result.hpp"
#include "cch/cch_graph.hpp"
#include "graph/td_graph.hpp"
#include "utils/types.hpp"

namespace catchup {

// Phase 3: Bidirectional Time-Dependent CCH Earliest-Arrival Query (CCH-EA, Section 3.2).
class CCHEarliestArrival {
public:
    CCHEarliestArrival(const CCHGraph& cch, const TimeDependentGraph& graph);

    EarliestArrivalResult query(NodeId source,
                                NodeId target,
                                Timestamp departure_time) const;

private:
    const CCHGraph& cch_;
    const TimeDependentGraph& graph_;
};

} // namespace catchup
