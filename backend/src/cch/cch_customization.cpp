#include "cch/cch_customization.hpp"
#include "cch/cch_ops.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <thread>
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

std::vector<Breakpoint> get_exact_arc_interval(const CCHGraph& cch,
                                               const TimeDependentGraph& graph,
                                               const std::vector<ArcWorkingState>& states,
                                               ArcId arc_id,
                                               Timestamp t_start,
                                               Timestamp t_end,
                                               ProfileCache& cache) {
    if (states[arc_id].exact) {
        return states[arc_id].lower.slice_interval(t_start, t_end);
    }
    return cch_reconstruct_interval(cch, graph, arc_id, t_start, t_end, cache);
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

    const Timestamp P = DEFAULT_PERIOD;
    const TravelTimeProfile& target_upper = st.upper_or_lower();

    // Shift target_upper up slightly once so ties are preserved as active
    std::vector<Breakpoint> up_bps = target_upper.breakpoints();
    for (auto& bp : up_bps) bp.travel_time += 1e-6;
    TravelTimeProfile upper_tol(std::move(up_bps), P);

    // Compute candidate lower bounds and find sub-intervals where each candidate is not
    // strictly dominated by target_upper (i.e., L_i(tau) <= target_upper(tau) + 1e-6).
    std::vector<Timestamp> boundaries = {0.0, P};
    std::vector<std::vector<DominanceInterval>> cand_active(candidates.size());
    std::size_t active_candidates = 0;
    std::size_t last_active_idx = 0;

    for (std::size_t i = 0; i < candidates.size(); ++i) {
        const auto& p = candidates[i];
        const Duration cand_min = (p.second == INVALID_ARC)
            ? graph.arc(p.first).profile.min_travel_time()
            : (states[p.first].min_tt + states[p.second].min_tt);
        if (cand_min > st.max_tt + 1e-6) {
            continue;
        }

        const TravelTimeProfile cand_lb = (p.second == INVALID_ARC)
            ? graph.arc(p.first).profile
            : TravelTimeProfile::link(states[p.second].lower, states[p.first].lower);

        auto m = TravelTimeProfile::merge(upper_tol, cand_lb);
        if (!has_any_second(m.intervals)) {
            continue;
        }
        cand_active[i] = std::move(m.intervals);
        ++active_candidates;
        last_active_idx = i;
        for (const auto& iv : cand_active[i]) {
            boundaries.push_back(iv.start);
            boundaries.push_back(iv.end);
        }
    }

    if (active_candidates == 1) {
        const auto& p = candidates[last_active_idx];
        cch_arc.expansions.push_back(Expansion{p.first, p.second, 0.0});
        return;
    }

    std::sort(boundaries.begin(), boundaries.end());
    std::vector<Timestamp> uniq_bounds;
    for (Timestamp b : boundaries) {
        if (uniq_bounds.empty() || b - uniq_bounds.back() > EPS) {
            uniq_bounds.push_back(b);
        }
    }

    auto is_active_on = [&](std::size_t cand_idx, Timestamp mid) -> bool {
        for (const auto& iv : cand_active[cand_idx]) {
            if (mid >= iv.start - EPS && mid <= iv.end + EPS && iv.take_second) {
                return true;
            }
        }
        return false;
    };

    ProfileCache cache(cch.num_arcs());
    auto build_candidate_interval = [&](const ArcPair& p, Timestamp s, Timestamp e) -> std::vector<Breakpoint> {
        if (p.second == INVALID_ARC) {
            return graph.arc(p.first).profile.slice_interval(s, e);
        }
        auto f1 = get_exact_arc_interval(cch, graph, states, p.first, s, e, cache);
        if (f1.empty()) return {};
        const Timestamp a_s = s + f1.front().travel_time;
        const Timestamp a_e = e + f1.back().travel_time;
        auto f2 = get_exact_arc_interval(cch, graph, states, p.second, a_s, a_e, cache);
        if (f2.empty()) return {};
        std::vector<Breakpoint> linked;
        TravelTimeProfile::link_segments(f2, f1, linked);
        return linked;
    };

    std::vector<IntervalPair> final_intervals;
    for (std::size_t bi = 0; bi + 1 < uniq_bounds.size(); ++bi) {
        const Timestamp s = uniq_bounds[bi];
        const Timestamp e = uniq_bounds[bi + 1];
        if (e - s <= EPS) continue;
        const Timestamp mid = 0.5 * (s + e);

        std::vector<std::size_t> active;
        for (std::size_t ci = 0; ci < candidates.size(); ++ci) {
            if (is_active_on(ci, mid)) active.push_back(ci);
        }
        if (active.empty()) {
            // Fallback: include all candidates if numerical tolerance excluded them
            for (std::size_t ci = 0; ci < candidates.size(); ++ci) active.push_back(ci);
        }

        if (active.size() == 1) {
            const ArcPair& chosen = candidates[active[0]];
            if (!final_intervals.empty() && final_intervals.back().pair == chosen &&
                std::abs(final_intervals.back().end - s) <= EPS) {
                final_intervals.back().end = e;
            } else {
                final_intervals.push_back(IntervalPair{s, e, chosen});
            }
            continue;
        }

        std::vector<Breakpoint> cur_seg = build_candidate_interval(candidates[active[0]], s, e);
        std::vector<IntervalPair> sub_ivs = {{s, e, candidates[active[0]]}};
        std::vector<Breakpoint> merged_buf;
        std::vector<DominanceInterval> dom_ivs;

        for (std::size_t ai = 1; ai < active.size(); ++ai) {
            const ArcPair& cand_pair = candidates[active[ai]];
            std::vector<Breakpoint> cand_seg = build_candidate_interval(cand_pair, s, e);
            TravelTimeProfile::merge_segments(cur_seg, cand_seg, merged_buf, &dom_ivs);
            if (has_any_second(dom_ivs)) {
                // Overlay sub_ivs on [s, e]
                std::vector<IntervalPair> next_ivs;
                std::size_t i = 0, j = 0;
                Timestamp t = s;
                while (i < sub_ivs.size() && j < dom_ivs.size()) {
                    const Timestamp nt = std::min(sub_ivs[i].end, dom_ivs[j].end);
                    if (nt > t + EPS) {
                        const ArcPair& ch = dom_ivs[j].take_second ? cand_pair : sub_ivs[i].pair;
                        if (!next_ivs.empty() && next_ivs.back().pair == ch &&
                            std::abs(next_ivs.back().end - t) <= EPS) {
                            next_ivs.back().end = nt;
                        } else {
                            next_ivs.push_back(IntervalPair{t, nt, ch});
                        }
                    }
                    t = nt;
                    if (sub_ivs[i].end <= t + EPS) ++i;
                    if (dom_ivs[j].end <= t + EPS) ++j;
                }
                sub_ivs = std::move(next_ivs);
                cur_seg.swap(merged_buf);
            }
        }

        for (const auto& iv : sub_ivs) {
            if (!final_intervals.empty() && final_intervals.back().pair == iv.pair &&
                std::abs(final_intervals.back().end - iv.start) <= EPS) {
                final_intervals.back().end = iv.end;
            } else {
                final_intervals.push_back(iv);
            }
        }
    }

    cch_arc.expansions.reserve(final_intervals.size());
    for (const auto& iv : final_intervals) {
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

    const std::size_t mid_beta = (beta > 0) ? (2 * beta) : 0;

    if (!target.relevant) {
        target.relevant = true;
        target.exact = tri_exact;
        target.lower = std::move(tri_lower);
        if (!tri_exact) {
            target.upper = std::move(tri_upper);
        }
        refresh_scalar_bounds(target);
        maybe_approximate(target, mid_beta, epsilon);
        return true;
    }

    // Check if tri_lower can beat target's current upper bound at any departure time.
    const TravelTimeProfile& cur_upper = target.upper_or_lower();
    if (TravelTimeProfile::dominates(cur_upper, tri_lower)) {
        return false;
    }

    if (target.exact && tri_exact) {
        auto m = TravelTimeProfile::merge(target.lower, tri_lower);
        const bool improved = has_any_second(m.intervals);
        target.lower = std::move(m.merged);
        refresh_scalar_bounds(target);
        maybe_approximate(target, mid_beta, epsilon);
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
    maybe_approximate(target, mid_beta, epsilon);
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

    // Compute elimination-tree levels so nodes at the same level can be customized in parallel
    const std::size_t n = cch.num_nodes();
    std::vector<std::size_t> elim_level(n, 0);
    std::size_t max_level = 0;
    for (std::size_t r = 0; r < n; ++r) {
        const NodeId u = cch.node_at_rank(r);
        max_level = std::max(max_level, elim_level[u]);
        const NodeId p = cch.elim_parent(u);
        if (p != INVALID_NODE) {
            elim_level[p] = std::max(elim_level[p], elim_level[u] + 1);
        }
    }

    std::vector<std::vector<NodeId>> level_nodes(max_level + 1);
    for (NodeId u = 0; u < n; ++u) {
        level_nodes[elim_level[u]].push_back(u);
    }

    // Precompute the last elimination-tree level at which each arc's working state is needed,
    // plus cached lower triangles per edge so we don't recompute them.
    const std::size_t num_edges = cch.num_edges();
    std::vector<std::vector<LowerTriangle>> edge_tris(num_edges);
    std::vector<std::size_t> last_use_level(num_arcs, 0);
    for (std::size_t r = 0; r < n; ++r) {
        const NodeId u = cch.node_at_rank(r);
        const std::size_t lvl = elim_level[u];
        for (ArcId up_uv : cch.up_out_arcs(u)) {
            const std::size_t edge_id = CCHGraph::edge_of(up_uv);
            const ArcId down_vu = CCHGraph::down_arc(edge_id);
            last_use_level[up_uv] = std::max(last_use_level[up_uv], lvl);
            last_use_level[down_vu] = std::max(last_use_level[down_vu], lvl);

            edge_tris[edge_id] = cch.lower_triangles(edge_id);
            for (const auto& tri : edge_tris[edge_id]) {
                last_use_level[tri.down_uw] = std::max(last_use_level[tri.down_uw], lvl);
                last_use_level[tri.up_wv] = std::max(last_use_level[tri.up_wv], lvl);
                last_use_level[tri.down_vw] = std::max(last_use_level[tri.down_vw], lvl);
                last_use_level[tri.up_wu] = std::max(last_use_level[tri.up_wu], lvl);
            }
        }
    }

    std::vector<std::vector<ArcId>> release_at_level(max_level + 1);
    for (ArcId a = 0; a < static_cast<ArcId>(num_arcs); ++a) {
        release_at_level[last_use_level[a]].push_back(a);
    }

    // Scalar-bound precustomization:
    // 1. Basic bottom-up pass computing [pre_min, pre_max] for every arc.
    std::vector<Duration> pre_min(num_arcs, INF_TIME);
    std::vector<Duration> pre_max(num_arcs, INF_TIME);
    for (ArcId a = 0; a < static_cast<ArcId>(num_arcs); ++a) {
        const ArcId orig = cch.arc(a).orig_arc;
        if (orig != INVALID_ARC) {
            const auto& prof = graph.arc(orig).profile;
            if (!prof.empty()) {
                pre_min[a] = prof.min_travel_time();
                pre_max[a] = prof.max_travel_time();
            }
        }
    }
    for (std::size_t r = 0; r < cch.num_nodes(); ++r) {
        const NodeId u = cch.node_at_rank(r);
        for (ArcId up_uv : cch.up_out_arcs(u)) {
            const std::size_t edge_id = CCHGraph::edge_of(up_uv);
            const ArcId down_vu = CCHGraph::down_arc(edge_id);
            for (const auto& tri : edge_tris[edge_id]) {
                if (pre_min[tri.down_uw] < INF_TIME && pre_min[tri.up_wv] < INF_TIME) {
                    pre_min[up_uv] = std::min(pre_min[up_uv], pre_min[tri.down_uw] + pre_min[tri.up_wv]);
                    pre_max[up_uv] = std::min(pre_max[up_uv], pre_max[tri.down_uw] + pre_max[tri.up_wv]);
                }
                if (pre_min[tri.down_vw] < INF_TIME && pre_min[tri.up_wu] < INF_TIME) {
                    pre_min[down_vu] = std::min(pre_min[down_vu], pre_min[tri.down_vw] + pre_min[tri.up_wu]);
                    pre_max[down_vu] = std::min(pre_max[down_vu], pre_max[tri.down_vw] + pre_max[tri.up_wu]);
                }
            }
        }
    }

    // 2. Perfect top-down pass tightening upper bounds via upper triangles {u, v, x}.
    std::vector<Duration> perf_max = pre_max;
    for (std::size_t rr = cch.num_nodes(); rr > 0; --rr) {
        const NodeId u = cch.node_at_rank(rr - 1);
        for (ArcId up_ux : cch.up_out_arcs(u)) {
            const NodeId x = cch.arc(up_ux).to;
            const ArcId down_xu = CCHGraph::reverse_arc(up_ux);
            for (ArcId up_uv : cch.up_out_arcs(u)) {
                const NodeId v = cch.arc(up_uv).to;
                if (cch.rank_of(v) >= cch.rank_of(x)) continue;
                const ArcId up_vx = cch.find_arc(v, x);
                if (up_vx == INVALID_ARC) continue;
                const ArcId down_xv = CCHGraph::reverse_arc(up_vx);
                const ArcId down_vu = CCHGraph::reverse_arc(up_uv);

                if (perf_max[up_ux] < INF_TIME && perf_max[down_xv] < INF_TIME) {
                    perf_max[up_uv] = std::min(perf_max[up_uv], perf_max[up_ux] + perf_max[down_xv]);
                }
                if (perf_max[up_vx] < INF_TIME && perf_max[down_xu] < INF_TIME) {
                    perf_max[down_vu] = std::min(perf_max[down_vu], perf_max[up_vx] + perf_max[down_xu]);
                }
            }
        }
    }

    std::vector<bool> arc_pruned(num_arcs, false);
    for (ArcId a = 0; a < static_cast<ArcId>(num_arcs); ++a) {
        if (pre_min[a] < INF_TIME && perf_max[a] + EPS < pre_min[a]) {
            arc_pruned[a] = true;
            ++stats.precust_pruned_arcs;
        }
    }

    // Process nodes bottom-up by elimination-tree level (parallel within each level)
    std::size_t active_breakpoints = 0;
    auto state_bps = [](const ArcWorkingState& s) -> std::size_t {
        return s.lower.complexity() + s.upper.complexity();
    };

    struct LocalStats {
        std::size_t relevant_arcs = 0;
        std::size_t total_expansions = 0;
        std::size_t triangles_evaluated = 0;
        std::size_t triangles_relaxed = 0;
        std::size_t added_breakpoints = 0;
    };

    auto process_node = [&](NodeId u, LocalStats& ls) {
        for (ArcId up_uv : cch.up_out_arcs(u)) {
            const std::size_t edge_id = CCHGraph::edge_of(up_uv);
            const ArcId down_vu = CCHGraph::down_arc(edge_id);

            std::vector<ArcPair> up_cands;
            std::vector<ArcPair> down_cands;

            if (!arc_pruned[up_uv] && cch.arc(up_uv).orig_arc != INVALID_ARC) {
                ArcId orig = cch.arc(up_uv).orig_arc;
                states[up_uv] = ArcWorkingState::from_original(graph.arc(orig).profile, beta, epsilon);
                ls.added_breakpoints += state_bps(states[up_uv]);
                up_cands.emplace_back(orig, INVALID_ARC);
            }
            if (!arc_pruned[down_vu] && cch.arc(down_vu).orig_arc != INVALID_ARC) {
                ArcId orig = cch.arc(down_vu).orig_arc;
                states[down_vu] = ArcWorkingState::from_original(graph.arc(orig).profile, beta, epsilon);
                ls.added_breakpoints += state_bps(states[down_vu]);
                down_cands.emplace_back(orig, INVALID_ARC);
            }

            const auto& tris = edge_tris[edge_id];
            std::vector<std::size_t> up_order;
            std::vector<std::size_t> down_order;
            up_order.reserve(tris.size());
            down_order.reserve(tris.size());
            for (std::size_t ti = 0; ti < tris.size(); ++ti) {
                const auto& tri = tris[ti];
                if (!arc_pruned[up_uv] && !arc_pruned[tri.down_uw] && !arc_pruned[tri.up_wv] &&
                    pre_min[tri.down_uw] + pre_min[tri.up_wv] <= perf_max[up_uv] + EPS) {
                    up_order.push_back(ti);
                }
                if (!arc_pruned[down_vu] && !arc_pruned[tri.down_vw] && !arc_pruned[tri.up_wu] &&
                    pre_min[tri.down_vw] + pre_min[tri.up_wu] <= perf_max[down_vu] + EPS) {
                    down_order.push_back(ti);
                }
            }
            std::sort(up_order.begin(), up_order.end(), [&](std::size_t a, std::size_t b) {
                return (pre_min[tris[a].down_uw] + pre_min[tris[a].up_wv]) <
                       (pre_min[tris[b].down_uw] + pre_min[tris[b].up_wv]);
            });
            std::sort(down_order.begin(), down_order.end(), [&](std::size_t a, std::size_t b) {
                return (pre_min[tris[a].down_vw] + pre_min[tris[a].up_wu]) <
                       (pre_min[tris[b].down_vw] + pre_min[tris[b].up_wu]);
            });

            for (std::size_t ti : up_order) {
                const auto& tri = tris[ti];
                ++ls.triangles_evaluated;
                const std::size_t before_up = state_bps(states[up_uv]);
                if (lower_triangle_relax(states[up_uv], states[tri.down_uw], states[tri.up_wv],
                                         beta, epsilon)) {
                    up_cands.emplace_back(tri.down_uw, tri.up_wv);
                    ++ls.triangles_relaxed;
                }
                ls.added_breakpoints = ls.added_breakpoints - before_up + state_bps(states[up_uv]);
            }

            for (std::size_t ti : down_order) {
                const auto& tri = tris[ti];
                ++ls.triangles_evaluated;
                const std::size_t before_down = state_bps(states[down_vu]);
                if (lower_triangle_relax(states[down_vu], states[tri.down_vw], states[tri.up_wu],
                                         beta, epsilon)) {
                    down_cands.emplace_back(tri.down_vw, tri.up_wu);
                    ++ls.triangles_relaxed;
                }
                ls.added_breakpoints = ls.added_breakpoints - before_down + state_bps(states[down_vu]);
            }

            if (states[up_uv].relevant) {
                const std::size_t before_up = state_bps(states[up_uv]);
                maybe_approximate(states[up_uv], beta, epsilon);
                ls.added_breakpoints = ls.added_breakpoints - before_up + state_bps(states[up_uv]);
                finalize_arc_expansions(cch, graph, states, up_uv, up_cands);
                ++ls.relevant_arcs;
                ls.total_expansions += cch.arc(up_uv).expansions.size();
            }
            if (states[down_vu].relevant) {
                const std::size_t before_down = state_bps(states[down_vu]);
                maybe_approximate(states[down_vu], beta, epsilon);
                ls.added_breakpoints = ls.added_breakpoints - before_down + state_bps(states[down_vu]);
                finalize_arc_expansions(cch, graph, states, down_vu, down_cands);
                ++ls.relevant_arcs;
                ls.total_expansions += cch.arc(down_vu).expansions.size();
            }
        }
    };

    const std::size_t hw_threads = std::max<std::size_t>(1, std::thread::hardware_concurrency());
    for (std::size_t lvl = 0; lvl <= max_level; ++lvl) {
        const auto& nodes = level_nodes[lvl];
        if (!nodes.empty()) {
            const std::size_t num_threads = (nodes.size() >= 16)
                ? std::min(hw_threads, nodes.size() / 8)
                : 1;
            if (num_threads <= 1) {
                LocalStats ls;
                for (NodeId u : nodes) {
                    process_node(u, ls);
                }
                stats.relevant_arcs += ls.relevant_arcs;
                stats.total_expansions += ls.total_expansions;
                stats.triangles_evaluated += ls.triangles_evaluated;
                stats.triangles_relaxed += ls.triangles_relaxed;
                active_breakpoints += ls.added_breakpoints;
            } else {
                std::vector<LocalStats> tstats(num_threads);
                std::vector<std::thread> workers;
                workers.reserve(num_threads);
                for (std::size_t tid = 0; tid < num_threads; ++tid) {
                    workers.emplace_back([&, tid]() {
                        for (std::size_t idx = tid; idx < nodes.size(); idx += num_threads) {
                            process_node(nodes[idx], tstats[tid]);
                        }
                    });
                }
                for (auto& w : workers) w.join();
                for (const auto& ls : tstats) {
                    stats.relevant_arcs += ls.relevant_arcs;
                    stats.total_expansions += ls.total_expansions;
                    stats.triangles_evaluated += ls.triangles_evaluated;
                    stats.triangles_relaxed += ls.triangles_relaxed;
                    active_breakpoints += ls.added_breakpoints;
                }
            }
            stats.peak_working_breakpoints = std::max(stats.peak_working_breakpoints, active_breakpoints);
        }

        // Release working PLF memory for all arcs whose last-use level is lvl.
        for (ArcId a : release_at_level[lvl]) {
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
