#pragma once

#include "algorithms/query_result.hpp"
#include "cch/cch_graph.hpp"
#include "graph/td_graph.hpp"
#include "utils/types.hpp"
#include <vector>

namespace catchup {

// Stage 1 output of CCH-Profile (Section 3.3.2):
// The pruned upward-downward search corridor between source and target.
struct ProfileCorridor {
    bool found = false;
    Duration best_upper = INF_TIME;
    std::vector<NodeId> nodes;
    std::vector<ArcId> up_arcs;
    std::vector<ArcId> down_arcs;
    std::vector<NodeId> meeting_nodes;
};

// Phase 3 CCH-Profile Query (Section 3.3.2 / Section 2.4.2).
class CCHProfile {
public:
    CCHProfile(const CCHGraph& cch, const TimeDependentGraph& graph);

    // Stage 1: Extract the pruned bidirectional bound corridor C for (source, target).
    ProfileCorridor extract_corridor(NodeId source, NodeId target) const;

    // Full 4-stage CCH-Profile query returning exact travel_time_profile and path_switches.
    ProfileQueryResult query(NodeId source, NodeId target) const;

    // CCH-Interval query (Section 2.1 / 3.2): find optimal departure time tau* in
    // [window_start, window_end] minimizing travel time f_{st}(tau).
    IntervalQueryResult query_interval(NodeId source,
                                       NodeId target,
                                       Timestamp window_start,
                                       Timestamp window_end) const;

private:
    const CCHGraph& cch_;
    const TimeDependentGraph& graph_;
};

} // namespace catchup
