#include "cch/cch_customization.hpp"
#include "cch/cch_ops.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <utility>

namespace catchup {

namespace {

void refresh_scalar_bounds(ArcWorkingState& state) {
    if (!state.relevant) {
        state.min_tt = INF_TIME;
        state.max_tt = INF_TIME;
        return;
    }
    state.min_tt = state.lower.min_travel_time();
    state.max_tt = state.upper_or_lower().max_travel_time();
}

void maybe_approximate(ArcWorkingState& state, std::size_t beta, Duration epsilon) {
    if (!state.relevant || beta == 0) return;

    if (state.exact) {
        if (state.lower.complexity() > beta) {
            auto approx = state.lower.approximate_bounds(epsilon);
            state.lower = std::move(approx.lower_bound);
            state.upper = std::move(approx.upper_bound);
            state.exact = false;
            refresh_scalar_bounds(state);
        }
        return;
    }

    if (state.lower.complexity() > beta) {
        auto approx_l = state.lower.approximate_bounds(epsilon);
        state.lower = std::move(approx_l.lower_bound);
    }
    if (state.upper.complexity() > beta) {
        auto approx_u = state.upper.approximate_bounds(epsilon);
        state.upper = std::move(approx_u.upper_bound);
    }
    refresh_scalar_bounds(state);
}

bool has_any_second(const std::vector<DominanceInterval>& intervals) {
    for (const auto& iv : intervals) {
        if (iv.take_second) return true;
    }
    return false;
}

using ArcPair = std::pair<ArcId, ArcId>;

struct IntervalPair {
    Timestamp start = 0.0;
    Timestamp end = 0.0;
    ArcPair pair{INVALID_ARC, INVALID_ARC};
};

std::vector<IntervalPair> overlay_intervals(const std::vector<IntervalPair>& current,
                                            const std::vector<DominanceInterval>& incoming,
                                            const ArcPair& incoming_pair) {
    std::vector<IntervalPair> out;
    std::size_t i = 0;
    std::size_t j = 0;
    Timestamp t = 0.0;

    while (i < current.size() && j < incoming.size()) {
        const Timestamp next_t = std::min(current[i].end, incoming[j].end);
        if (next_t > t + EPS) {
            const ArcPair& chosen = incoming[j].take_second ? incoming_pair : current[i].pair;
            if (!out.empty() && out.back().pair == chosen &&
                std::abs(out.back().end - t) <= EPS) {
                out.back().end = next_t;
            } else {
                out.push_back(IntervalPair{t, next_t, chosen});
            }
        }
        t = next_t;
        if (current[i].end <= t + EPS) ++i;
        if (incoming[j].end <= t + EPS) ++j;
    }
    return out;
}

TravelTimeProfile get_exact_arc_profile(const CCHGraph& cch,
                                        const TimeDependentGraph& graph,
                                        const std::vector<ArcWorkingState>& states,
                                        ArcId arc_id) {
    if (states[arc_id].exact) {
        return states[arc_id].lower;
    }
    return cch_reconstruct_profile(cch, graph, arc_id);
}

void finalize_arc_expansions(CCHGraph& cch,
                             const TimeDependentGraph& graph,
                             const std::vector<ArcWorkingState>& states,
                             ArcId arc_id,
                             const std::vector<ArcPair>& candidates) {
    if (candidates.empty()) return;

    CCHArc& cch_arc = cch.arc(arc_id);
    const ArcWorkingState& st = states[arc_id];
    cch_arc.min_tt = st.min_tt;
    cch_arc.max_tt = st.max_tt;
    cch_arc.expansions.clear();

    if (candidates.size() == 1) {
        const auto& p = candidates[0];
        cch_arc.expansions.push_back(Expansion{p.first, p.second, 0.0});
        return;
    }

    auto build_candidate_profile = [&](const ArcPair& p) -> TravelTimeProfile {
        if (p.second == INVALID_ARC) {
            return graph.arc(p.first).profile;
        }
        TravelTimeProfile f1 = get_exact_arc_profile(cch, graph, states, p.first);
        TravelTimeProfile f2 = get_exact_arc_profile(cch, graph, states, p.second);
        return TravelTimeProfile::link(f2, f1);
    };

    TravelTimeProfile cur_profile = build_candidate_profile(candidates[0]);
    std::vector<IntervalPair> intervals = {{0.0, cur_profile.period(), candidates[0]}};

    for (std::size_t i = 1; i < candidates.size(); ++i) {
        TravelTimeProfile cand_prof = build_candidate_profile(candidates[i]);
        auto merged = TravelTimeProfile::merge(cur_profile, cand_prof);
        if (has_any_second(merged.intervals)) {
            intervals = overlay_intervals(intervals, merged.intervals, candidates[i]);
            cur_profile = std::move(merged.merged);
        }
    }

    cch_arc.expansions.reserve(intervals.size());
    for (const auto& iv : intervals) {
        cch_arc.expansions.push_back(Expansion{iv.pair.first, iv.pair.second, iv.start});
    }
}

} // namespace

ArcWorkingState ArcWorkingState::from_original(const TravelTimeProfile& profile,
                                               std::size_t beta,
                                               Duration epsilon) {
    ArcWorkingState state;
    if (profile.empty()) return state;

    state.relevant = true;
    state.exact = true;
    state.lower = profile;
    refresh_scalar_bounds(state);
    maybe_approximate(state, beta, epsilon);
    return state;
}

bool lower_triangle_relax(ArcWorkingState& target,
                          const ArcWorkingState& s1,
                          const ArcWorkingState& s2,
                          std::size_t beta,
                          Duration epsilon) {
    if (!s1.relevant || !s2.relevant) {
        return false;
    }

    // Scalar bound pruning: if min(s1) + min(s2) > max(target), triangle is strictly dominated.
    const Duration tri_min = s1.min_tt + s2.min_tt;
    if (target.relevant && tri_min > target.max_tt + EPS) {
        return false;
    }

    TravelTimeProfile tri_lower = TravelTimeProfile::link(s2.lower, s1.lower);
    const bool tri_exact = s1.exact && s2.exact;
    TravelTimeProfile tri_upper;
    if (!tri_exact) {
        tri_upper = TravelTimeProfile::link(s2.upper_or_lower(), s1.upper_or_lower());
    }

    if (!target.relevant) {
        target.relevant = true;
        target.exact = tri_exact;
        target.lower = std::move(tri_lower);
        if (!tri_exact) {
            target.upper = std::move(tri_upper);
        }
        refresh_scalar_bounds(target);
        maybe_approximate(target, beta, epsilon);
        return true;
    }

    // Check if tri_lower can beat target's current upper bound at any departure time.
    const TravelTimeProfile& cur_upper = target.upper_or_lower();
    if (TravelTimeProfile::dominates(cur_upper, tri_lower)) {
        // cur_upper(tau) <= tri_lower(tau) for all tau:
        // Wait: if cur_upper == tri_lower everywhere, could it tie?
        // Strictly speaking, dominates(a, b) means a(tau) <= b(tau) for all tau,
        // so target already achieves <= tri_lower everywhere.
        return false;
    }

    if (target.exact && tri_exact) {
        auto m = TravelTimeProfile::merge(target.lower, tri_lower);
        const bool improved = has_any_second(m.intervals);
        target.lower = std::move(m.merged);
        refresh_scalar_bounds(target);
        maybe_approximate(target, beta, epsilon);
        return improved;
    }

    // At least one side is approximated: merge lower bounds and upper bounds independently.
    auto m_low = TravelTimeProfile::merge(target.lower, tri_lower);
    const TravelTimeProfile& tri_up_ref = tri_exact ? tri_lower : tri_upper;
    auto m_up = TravelTimeProfile::merge(cur_upper, tri_up_ref);

    target.exact = false;
    target.lower = std::move(m_low.merged);
    target.upper = std::move(m_up.merged);
    refresh_scalar_bounds(target);
    maybe_approximate(target, beta, epsilon);
    return true;
}

CustomizationStats customize_cch(CCHGraph& cch,
                                 const TimeDependentGraph& graph,
                                 std::size_t beta,
                                 Duration epsilon) {
    const auto t0 = std::chrono::steady_clock::now();
    CustomizationStats stats;

    const std::size_t num_arcs = cch.num_arcs();
    std::vector<ArcWorkingState> states(num_arcs);

    // Precompute the last rank r at which each arc's working state is needed,
    // plus cached lower triangles per edge so we don't recompute them.
    const std::size_t num_edges = cch.num_edges();
    std::vector<std::vector<LowerTriangle>> edge_tris(num_edges);
    std::vector<std::size_t> last_use_rank(num_arcs, 0);
    for (std::size_t r = 0; r < cch.num_nodes(); ++r) {
        const NodeId u = cch.node_at_rank(r);
        for (ArcId up_uv : cch.up_out_arcs(u)) {
            const std::size_t edge_id = CCHGraph::edge_of(up_uv);
            const ArcId down_vu = CCHGraph::down_arc(edge_id);
            last_use_rank[up_uv] = std::max(last_use_rank[up_uv], r);
            last_use_rank[down_vu] = std::max(last_use_rank[down_vu], r);

            edge_tris[edge_id] = cch.lower_triangles(edge_id);
            for (const auto& tri : edge_tris[edge_id]) {
                last_use_rank[tri.down_uw] = std::max(last_use_rank[tri.down_uw], r);
                last_use_rank[tri.up_wv] = std::max(last_use_rank[tri.up_wv], r);
                last_use_rank[tri.down_vw] = std::max(last_use_rank[tri.down_vw], r);
                last_use_rank[tri.up_wu] = std::max(last_use_rank[tri.up_wu], r);
            }
        }
    }

    std::vector<std::vector<ArcId>> release_at_rank(cch.num_nodes());
    for (ArcId a = 0; a < static_cast<ArcId>(num_arcs); ++a) {
        release_at_rank[last_use_rank[a]].push_back(a);
    }

    // Process edges bottom-up in contraction order:
    // for each node u by increasing rank, process all upward arcs (u -> v) (i.e. edge e = {u, v}).
    std::size_t active_breakpoints = 0;
    auto state_bps = [](const ArcWorkingState& s) -> std::size_t {
        return s.lower.complexity() + s.upper.complexity();
    };

    for (std::size_t r = 0; r < cch.num_nodes(); ++r) {
        const NodeId u = cch.node_at_rank(r);
        for (ArcId up_uv : cch.up_out_arcs(u)) {
            const std::size_t edge_id = CCHGraph::edge_of(up_uv);
            const ArcId down_vu = CCHGraph::down_arc(edge_id);

            std::vector<ArcPair> up_cands;
            std::vector<ArcPair> down_cands;

            if (cch.arc(up_uv).orig_arc != INVALID_ARC) {
                ArcId orig = cch.arc(up_uv).orig_arc;
                states[up_uv] = ArcWorkingState::from_original(graph.arc(orig).profile, beta, epsilon);
                active_breakpoints += state_bps(states[up_uv]);
                up_cands.emplace_back(orig, INVALID_ARC);
            }
            if (cch.arc(down_vu).orig_arc != INVALID_ARC) {
                ArcId orig = cch.arc(down_vu).orig_arc;
                states[down_vu] = ArcWorkingState::from_original(graph.arc(orig).profile, beta, epsilon);
                active_breakpoints += state_bps(states[down_vu]);
                down_cands.emplace_back(orig, INVALID_ARC);
            }

            const auto& tris = edge_tris[edge_id];
            for (const auto& tri : tris) {
                ++stats.triangles_evaluated;
                const std::size_t before_up = state_bps(states[up_uv]);
                if (lower_triangle_relax(states[up_uv], states[tri.down_uw], states[tri.up_wv],
                                         beta, epsilon)) {
                    up_cands.emplace_back(tri.down_uw, tri.up_wv);
                    ++stats.triangles_relaxed;
                }
                active_breakpoints = active_breakpoints - before_up + state_bps(states[up_uv]);

                ++stats.triangles_evaluated;
                const std::size_t before_down = state_bps(states[down_vu]);
                if (lower_triangle_relax(states[down_vu], states[tri.down_vw], states[tri.up_wu],
                                         beta, epsilon)) {
                    down_cands.emplace_back(tri.down_vw, tri.up_wu);
                    ++stats.triangles_relaxed;
                }
                active_breakpoints = active_breakpoints - before_down + state_bps(states[down_vu]);
            }

            if (states[up_uv].relevant) {
                finalize_arc_expansions(cch, graph, states, up_uv, up_cands);
                ++stats.relevant_arcs;
                stats.total_expansions += cch.arc(up_uv).expansions.size();
            }
            if (states[down_vu].relevant) {
                finalize_arc_expansions(cch, graph, states, down_vu, down_cands);
                ++stats.relevant_arcs;
                stats.total_expansions += cch.arc(down_vu).expansions.size();
            }
            stats.peak_working_breakpoints = std::max(stats.peak_working_breakpoints, active_breakpoints);
        }

        // Release working PLF memory for all arcs whose last-use rank is r.
        for (ArcId a : release_at_rank[r]) {
            active_breakpoints -= state_bps(states[a]);
            states[a].lower = TravelTimeProfile{};
            states[a].upper = TravelTimeProfile{};
            states[a].exact = false;
        }
    }

    const auto t1 = std::chrono::steady_clock::now();
    stats.elapsed_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
    return stats;
}

} // namespace catchup
