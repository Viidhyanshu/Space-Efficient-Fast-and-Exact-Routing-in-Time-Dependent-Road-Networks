#pragma once

#include "cch/cch_graph.hpp"
#include "graph/td_graph.hpp"
#include "utils/types.hpp"
#include <vector>

namespace catchup {

struct UnpackResult {
    bool found = false;
    Duration travel_time = INF_TIME;
    std::vector<ArcId> orig_arcs;
    std::vector<NodeId> path;
};

// Algorithm 2: Eval (Section 3.1 / 3.3).
// Evaluates the exact travel time of directed CCH arc `arc_id` at departure time `tau`
// by binary-searching its sorted `expansions` list and recursing on lower-triangle arcs.
Duration cch_eval(const CCHGraph& cch,
                  const TimeDependentGraph& graph,
                  ArcId arc_id,
                  Timestamp tau);

// Algorithm 3: Unpack (Section 3.1 / 3.3).
// Unpacks a single directed CCH arc `arc_id` at departure time `tau` into original
// TimeDependentGraph arcs and node path, returning the exact travel time.
UnpackResult cch_unpack(const CCHGraph& cch,
                        const TimeDependentGraph& graph,
                        ArcId arc_id,
                        Timestamp tau);

// Unpacks a sequence of directed CCH arcs starting at departure time `tau`.
UnpackResult cch_unpack_path(const CCHGraph& cch,
                             const TimeDependentGraph& graph,
                             const std::vector<ArcId>& cch_arcs,
                             Timestamp tau);

} // namespace catchup
