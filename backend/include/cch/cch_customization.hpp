#pragma once

#include "cch/cch_graph.hpp"
#include "graph/plf.hpp"
#include "graph/td_graph.hpp"
#include "utils/types.hpp"
#include <cstddef>

namespace catchup {

// Working state of a directed CCH arc during customization (Section 2.3).
// Invariant: when relevant == true,
//   - if exact == true:  lower is the exact travel time profile f_a (upper is empty).
//   - if exact == false: lower(tau) <= f_a(tau) <= upper(tau) for all tau in [0, period).
struct ArcWorkingState {
    bool relevant = false;
    bool exact = false;
    Duration min_tt = INF_TIME;
    Duration max_tt = INF_TIME;
    TravelTimeProfile lower;
    TravelTimeProfile upper;

    const TravelTimeProfile& upper_or_lower() const {
        return exact ? lower : upper;
    }

    // Initialize working state from an original TimeDependentGraph arc profile.
    static ArcWorkingState from_original(const TravelTimeProfile& profile,
                                         std::size_t beta = DEFAULT_APPROX_THRESHOLD_BETA,
                                         Duration epsilon = DEFAULT_APPROX_EPSILON);
};

// Algorithm 1: LowerTriangleRelax (Section 2.3).
// Relaxes target CCH arc state `target` using lower-triangle candidate (s1, s2),
// where s1 is the first arc (u -> w) and s2 is the second arc (w -> v).
// Returns true if the triangle (s1, s2) is not strictly dominated and may contribute
// to the optimal profile of `target`.
bool lower_triangle_relax(ArcWorkingState& target,
                          const ArcWorkingState& s1,
                          const ArcWorkingState& s2,
                          std::size_t beta = DEFAULT_APPROX_THRESHOLD_BETA,
                          Duration epsilon = DEFAULT_APPROX_EPSILON);

struct CustomizationStats {
    std::size_t relevant_arcs = 0;
    std::size_t total_expansions = 0;
    std::size_t triangles_evaluated = 0;
    std::size_t triangles_relaxed = 0;
    std::size_t peak_working_breakpoints = 0;
    std::size_t precust_pruned_arcs = 0;
    double elapsed_ms = 0.0;
};

// Phase 2: Full CCH Customization (Section 2.3, Algorithm 5).
// Processes CCH edges bottom-up in contraction order, running Algorithm 1 (LowerTriangleRelax)
// on all lower triangles and populating min_tt, max_tt, and expansions.
CustomizationStats customize_cch(CCHGraph& cch,
                                 const TimeDependentGraph& graph,
                                 std::size_t beta = DEFAULT_APPROX_THRESHOLD_BETA,
                                 Duration epsilon = DEFAULT_APPROX_EPSILON);

} // namespace catchup
