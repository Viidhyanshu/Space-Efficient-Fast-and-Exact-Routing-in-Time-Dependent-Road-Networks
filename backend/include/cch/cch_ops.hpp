#pragma once

#include "cch/cch_graph.hpp"
#include "graph/plf.hpp"
#include "graph/td_graph.hpp"
#include "utils/types.hpp"
#include <unordered_map>
#include <vector>

namespace catchup {

struct UnpackResult {
    bool found = false;
    Duration travel_time = INF_TIME;
    std::vector<ArcId> orig_arcs;
    std::vector<NodeId> path;
};

// Reusable memoization cache for Algorithm 4 (ReconstructTravelTimeFunction).
// Caches reconstructed exact profiles for CCH arcs across a corridor/query.
using ProfileCache = std::unordered_map<ArcId, TravelTimeProfile>;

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

// Algorithm 4: ReconstructTravelTimeFunction (Section 2.3.2).
// Reconstructs the exact TravelTimeProfile of directed CCH arc `arc_id` from its
// `expansions` using memoization in `cache` and dual-buffer merging.
const TravelTimeProfile& cch_reconstruct_profile(const CCHGraph& cch,
                                                 const TimeDependentGraph& graph,
                                                 ArcId arc_id,
                                                 ProfileCache& cache);

// Convenience overload with a local temporary cache.
TravelTimeProfile cch_reconstruct_profile(const CCHGraph& cch,
                                          const TimeDependentGraph& graph,
                                          ArcId arc_id);

// Interval-restricted reconstruction: reconstructs exact breakpoints of `arc_id`
// covering [t_start, t_end] (inclusive endpoints) by following only expansions
// active in [t_start, t_end] and propagating arrival windows to child arcs.
std::vector<Breakpoint> cch_reconstruct_interval(const CCHGraph& cch,
                                                 const TimeDependentGraph& graph,
                                                 ArcId arc_id,
                                                 Timestamp t_start,
                                                 Timestamp t_end,
                                                 ProfileCache& cache);

} // namespace catchup
