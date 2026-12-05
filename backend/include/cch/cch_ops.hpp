#pragma once

#include "cch/cch_graph.hpp"
#include "graph/td_graph.hpp"
#include "utils/types.hpp"

namespace catchup {

// Algorithm 2: Eval (Section 3.1 / 3.3).
// Evaluates the exact travel time of directed CCH arc `arc_id` at departure time `tau`
// by binary-searching its sorted `expansions` list and recursing on lower-triangle arcs.
Duration cch_eval(const CCHGraph& cch,
                  const TimeDependentGraph& graph,
                  ArcId arc_id,
                  Timestamp tau);

} // namespace catchup
