#include "algorithms/cch_profile.hpp"
#include "cch/cch_ops.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <queue>
#include <set>
#include <unordered_map>
#include <utility>

namespace catchup {

CCHProfile::CCHProfile(const CCHGraph& cch, const TimeDependentGraph& graph)
    : cch_(cch), graph_(graph) {}

ProfileCorridor CCHProfile::extract_corridor(NodeId source, NodeId target) const {
    ProfileCorridor corridor;
    const std::size_t n = cch_.num_nodes();
    if (source >= n || target >= n) {
        return corridor;
    }

    if (source == target) {
        corridor.found = true;
        corridor.best_upper = 0.0;
        corridor.nodes = {source};
        corridor.meeting_nodes = {source};
        return corridor;
    }

    // 1. Forward upward bound sweep from source along elimination-tree ancestors (increasing rank)
    std::vector<Duration> fwd_min(n, INF_TIME);
    std::vector<Duration> fwd_max(n, INF_TIME);
    std::vector<bool> in_fwd(n, false);
    std::vector<NodeId> fwd_order;
    for (NodeId x = source; x != INVALID_NODE; x = cch_.elim_parent(x)) {
        in_fwd[x] = true;
        fwd_order.push_back(x);
    }

    fwd_min[source] = 0.0;
    fwd_max[source] = 0.0;
    for (NodeId u : fwd_order) {
        if (fwd_min[u] >= INF_TIME) continue;
        for (ArcId a : cch_.up_out_arcs(u)) {
            const CCHArc& arc = cch_.arc(a);
            if (!arc.is_relevant()) continue;
            const NodeId v = arc.to;
            fwd_min[v] = std::min(fwd_min[v], fwd_min[u] + arc.min_tt);
            fwd_max[v] = std::min(fwd_max[v], fwd_max[u] + arc.max_tt);
        }
    }

    // 2. Backward upward-in-rank bound sweep from target along elimination-tree ancestors
    std::vector<Duration> bwd_min(n, INF_TIME);
    std::vector<Duration> bwd_max(n, INF_TIME);
    std::vector<bool> in_bwd(n, false);
    std::vector<NodeId> bwd_order;
    for (NodeId y = target; y != INVALID_NODE; y = cch_.elim_parent(y)) {
        in_bwd[y] = true;
        bwd_order.push_back(y);
    }

    bwd_min[target] = 0.0;
    bwd_max[target] = 0.0;
    for (NodeId v : bwd_order) {
        if (bwd_min[v] >= INF_TIME) continue;
        for (ArcId a : cch_.down_in_arcs(v)) {
            const CCHArc& arc = cch_.arc(a);
            if (!arc.is_relevant()) continue;
            const NodeId p = arc.from;
            bwd_min[p] = std::min(bwd_min[p], bwd_min[v] + arc.min_tt);
            bwd_max[p] = std::min(bwd_max[p], bwd_max[v] + arc.max_tt);
        }
    }

    // 3. Compute global upper bound best_upper across meeting nodes F(s) \cap B(t)
    Duration best_upper = INF_TIME;
    for (NodeId u : fwd_order) {
        if (in_bwd[u]) {
            best_upper = std::min(best_upper, fwd_max[u] + bwd_max[u]);
        }
    }
    if (best_upper >= INF_TIME) {
        return corridor;
    }
    corridor.found = true;
    corridor.best_upper = best_upper;

    // 4. Exact corridor pruning in decreasing rank order
    //    up_to_target[u]: min lower bound from u to target via upward arcs then meeting node
    std::vector<Duration> up_to_target(n, INF_TIME);
    for (auto it = fwd_order.rbegin(); it != fwd_order.rend(); ++it) {
        NodeId u = *it;
        if (in_bwd[u]) {
            up_to_target[u] = std::min(up_to_target[u], bwd_min[u]);
            if (fwd_min[u] + bwd_min[u] <= best_upper + EPS) {
                corridor.meeting_nodes.push_back(u);
            }
        }
        for (ArcId a : cch_.up_out_arcs(u)) {
            const CCHArc& arc = cch_.arc(a);
            if (!arc.is_relevant() || up_to_target[arc.to] >= INF_TIME) continue;
            up_to_target[u] = std::min(up_to_target[u], arc.min_tt + up_to_target[arc.to]);
        }
    }

    //    from_source[v]: min lower bound from source to v via meeting node then downward arcs
    std::vector<Duration> from_source(n, INF_TIME);
    for (auto it = bwd_order.rbegin(); it != bwd_order.rend(); ++it) {
        NodeId u = *it;
        if (in_fwd[u]) {
            from_source[u] = std::min(from_source[u], fwd_min[u]);
        }
        if (from_source[u] >= INF_TIME) continue;
        for (ArcId a : cch_.down_out_arcs(u)) {
            const CCHArc& arc = cch_.arc(a);
            if (!arc.is_relevant() || !in_bwd[arc.to]) continue;
            from_source[arc.to] = std::min(from_source[arc.to], from_source[u] + arc.min_tt);
        }
    }

    // Collect corridor nodes and corridor arcs
    std::vector<bool> node_in_corridor(n, false);
    for (NodeId u : fwd_order) {
        for (ArcId a : cch_.up_out_arcs(u)) {
            const CCHArc& arc = cch_.arc(a);
            if (!arc.is_relevant() || up_to_target[arc.to] >= INF_TIME) continue;
            if (fwd_min[u] + arc.min_tt + up_to_target[arc.to] <= best_upper + EPS) {
                corridor.up_arcs.push_back(a);
                node_in_corridor[u] = true;
                node_in_corridor[arc.to] = true;
            }
        }
    }

    for (NodeId u : bwd_order) {
        if (from_source[u] >= INF_TIME) continue;
        for (ArcId a : cch_.down_out_arcs(u)) {
            const CCHArc& arc = cch_.arc(a);
            if (!arc.is_relevant() || !in_bwd[arc.to]) continue;
            if (from_source[u] + arc.min_tt + bwd_min[arc.to] <= best_upper + EPS) {
                corridor.down_arcs.push_back(a);
                node_in_corridor[u] = true;
                node_in_corridor[arc.to] = true;
            }
        }
    }

    for (NodeId u = 0; u < n; ++u) {
        if (node_in_corridor[u]) {
            corridor.nodes.push_back(u);
        }
    }

    return corridor;
}

ProfileQueryResult CCHProfile::query(NodeId source, NodeId target) const {
    using Clock = std::chrono::steady_clock;
    auto ms_since = [](Clock::time_point a, Clock::time_point b) {
        return std::chrono::duration<double, std::milli>(b - a).count();
    };

    const auto t_start = Clock::now();
    ProfileQueryResult res;

    // Stage 1: Corridor Extraction
    const auto t_c0 = Clock::now();
    ProfileCorridor corridor = extract_corridor(source, target);
    const auto t_c1 = Clock::now();
    res.corridor_time_ms = ms_since(t_c0, t_c1);

    if (!corridor.found) {
        res.total_time_ms = ms_since(t_start, Clock::now());
        return res;
    }

    if (source == target) {
        res.found = true;
        res.travel_time_profile = TravelTimeProfile::constant(0.0);
        res.path_switches.push_back(PathWithValidity{{source}, 0.0, DEFAULT_PERIOD});
        res.distinct_paths = 1;
        res.total_time_ms = ms_since(t_start, Clock::now());
        return res;
    }

    // Stage 2 & 3: Lazy bound-guided reconstruction + Corridor Contraction into s-t shortcut
    const auto t_r0 = Clock::now();
    ProfileCache cache;
    double reconstruct_ms_acc = 0.0;

    std::vector<NodeId> sorted_nodes = corridor.nodes;
    std::sort(sorted_nodes.begin(), sorted_nodes.end(),
              [&](NodeId a, NodeId b) { return cch_.rank_of(a) < cch_.rank_of(b); });

    std::unordered_map<NodeId, std::vector<ArcId>> up_out_map;
    for (ArcId a : corridor.up_arcs) {
        up_out_map[cch_.arc(a).from].push_back(a);
    }

    std::unordered_map<NodeId, std::vector<ArcId>> down_in_map;
    for (ArcId a : corridor.down_arcs) {
        down_in_map[cch_.arc(a).to].push_back(a);
    }

    struct CorridorExp {
        Timestamp start = 0.0;
        Timestamp end = DEFAULT_PERIOD;
        uint32_t first_id = INVALID_ARC;
        uint32_t second_id = INVALID_ARC;
        bool is_cch_arc = false;

        bool same_op(const CorridorExp& o) const {
            return first_id == o.first_id && second_id == o.second_id && is_cch_arc == o.is_cch_arc;
        }
    };

    struct CorridorShortcut {
        Duration min_tt = INF_TIME;
        Duration max_tt = INF_TIME;
        bool materialized = false;
        ArcId cch_arc = INVALID_ARC;
        TravelTimeProfile profile;
        std::vector<CorridorExp> exps;
    };

    std::vector<CorridorShortcut> shortcuts;
    auto ensure_materialized = [&](auto& self_mat, uint32_t id) -> const TravelTimeProfile& {
        CorridorShortcut& sc = shortcuts[id];
        if (sc.materialized) return sc.profile;
        if (sc.cch_arc != INVALID_ARC) {
            const auto tr0 = Clock::now();
            sc.profile = cch_reconstruct_profile(cch_, graph_, sc.cch_arc, cache);
            reconstruct_ms_acc += ms_since(tr0, Clock::now());
            sc.min_tt = sc.profile.min_travel_time();
            sc.max_tt = sc.profile.max_travel_time();
            sc.materialized = true;
            return sc.profile;
        }
        if (sc.exps.size() == 1 && !sc.exps[0].is_cch_arc) {
            const auto& f1 = self_mat(self_mat, sc.exps[0].first_id);
            const auto& f2 = self_mat(self_mat, sc.exps[0].second_id);
            sc.profile = TravelTimeProfile::link(f2, f1);
            sc.min_tt = sc.profile.min_travel_time();
            sc.max_tt = sc.profile.max_travel_time();
            sc.materialized = true;
            return sc.profile;
        }
        sc.materialized = true;
        return sc.profile;
    };

    auto add_cch_shortcut = [&](ArcId cch_arc) -> uint32_t {
        uint32_t id = static_cast<uint32_t>(shortcuts.size());
        const CCHArc& a = cch_.arc(cch_arc);
        shortcuts.push_back(CorridorShortcut{
            a.min_tt,
            a.max_tt,
            false,
            cch_arc,
            TravelTimeProfile{},
            {CorridorExp{0.0, DEFAULT_PERIOD, cch_arc, INVALID_ARC, true}}
        });
        return id;
    };

    auto link_shortcuts = [&](uint32_t first_id, uint32_t second_id) -> uint32_t {
        uint32_t id = static_cast<uint32_t>(shortcuts.size());
        shortcuts.push_back(CorridorShortcut{
            shortcuts[first_id].min_tt + shortcuts[second_id].min_tt,
            shortcuts[first_id].max_tt + shortcuts[second_id].max_tt,
            false,
            INVALID_ARC,
            TravelTimeProfile{},
            {CorridorExp{0.0, DEFAULT_PERIOD, first_id, second_id, false}}
        });
        return id;
    };

    auto merge_shortcuts = [&](uint32_t cur_id, uint32_t cand_id) -> uint32_t {
        if (shortcuts[cur_id].max_tt <= shortcuts[cand_id].min_tt + EPS) {
            return cur_id;
        }
        if (shortcuts[cand_id].max_tt + EPS < shortcuts[cur_id].min_tt) {
            return cand_id;
        }

        const TravelTimeProfile& p1 = ensure_materialized(ensure_materialized, cur_id);
        const TravelTimeProfile& p2 = ensure_materialized(ensure_materialized, cand_id);
        auto m = TravelTimeProfile::merge(p1, p2);
        bool any_second = false;
        for (const auto& iv : m.intervals) {
            if (iv.take_second) {
                any_second = true;
                break;
            }
        }
        if (!any_second) return cur_id;

        const auto& e1 = shortcuts[cur_id].exps;
        const auto& e2 = shortcuts[cand_id].exps;
        std::vector<CorridorExp> merged_exps;

        for (const auto& iv : m.intervals) {
            const auto& src = iv.take_second ? e2 : e1;
            for (const auto& se : src) {
                const Timestamp s = std::max(iv.start, se.start);
                const Timestamp e = std::min(iv.end, se.end);
                if (e - s <= EPS) continue;
                CorridorExp piece{s, e, se.first_id, se.second_id, se.is_cch_arc};
                if (!merged_exps.empty() && merged_exps.back().same_op(piece) &&
                    std::abs(merged_exps.back().end - s) <= EPS) {
                    merged_exps.back().end = e;
                } else {
                    merged_exps.push_back(piece);
                }
            }
        }

        uint32_t id = static_cast<uint32_t>(shortcuts.size());
        const Duration mn = m.merged.min_travel_time();
        const Duration mx = m.merged.max_travel_time();
        shortcuts.push_back(CorridorShortcut{
            mn, mx, true, INVALID_ARC, std::move(m.merged), std::move(merged_exps)
        });
        return id;
    };

    std::unordered_map<ArcId, uint32_t> cch_shortcut_id;
    auto get_cch_shortcut = [&](ArcId a) -> uint32_t {
        auto it = cch_shortcut_id.find(a);
        if (it != cch_shortcut_id.end()) return it->second;
        uint32_t id = add_cch_shortcut(a);
        cch_shortcut_id.emplace(a, id);
        return id;
    };

    // Track tightest upper bound per node during forward/backward contraction
    std::unordered_map<NodeId, Duration> fwd_best_max;
    std::unordered_map<NodeId, Duration> bwd_best_max;

    // Forward upward contraction from source: s -> u
    std::unordered_map<NodeId, uint32_t> fwd_sc;
    for (NodeId u : sorted_nodes) {
        if (u == source) {
            auto oit = up_out_map.find(u);
            if (oit == up_out_map.end()) continue;
            for (ArcId a : oit->second) {
                const NodeId v = cch_.arc(a).to;
                const Duration cand_min = cch_.arc(a).min_tt;
                auto bmit = fwd_best_max.find(v);
                if (bmit != fwd_best_max.end() && cand_min > bmit->second + EPS) continue;

                uint32_t cand_id = get_cch_shortcut(a);
                auto vit = fwd_sc.find(v);
                if (vit == fwd_sc.end()) {
                    fwd_sc.emplace(v, cand_id);
                    fwd_best_max[v] = shortcuts[cand_id].max_tt;
                } else {
                    vit->second = merge_shortcuts(vit->second, cand_id);
                    fwd_best_max[v] = std::min(fwd_best_max[v], shortcuts[vit->second].max_tt);
                }
            }
            continue;
        }
        auto fit = fwd_sc.find(u);
        if (fit == fwd_sc.end()) continue;
        const uint32_t fu_id = fit->second;
        auto oit = up_out_map.find(u);
        if (oit == up_out_map.end()) continue;
        for (ArcId a : oit->second) {
            const NodeId v = cch_.arc(a).to;
            const Duration cand_min = shortcuts[fu_id].min_tt + cch_.arc(a).min_tt;
            auto bmit = fwd_best_max.find(v);
            if (bmit != fwd_best_max.end() && cand_min > bmit->second + EPS) continue;

            uint32_t cand_id = link_shortcuts(fu_id, get_cch_shortcut(a));
            auto vit = fwd_sc.find(v);
            if (vit == fwd_sc.end()) {
                fwd_sc.emplace(v, cand_id);
                fwd_best_max[v] = shortcuts[cand_id].max_tt;
            } else {
                vit->second = merge_shortcuts(vit->second, cand_id);
                fwd_best_max[v] = std::min(fwd_best_max[v], shortcuts[vit->second].max_tt);
            }
        }
    }

    // Backward downward contraction from target: u -> t
    std::unordered_map<NodeId, uint32_t> bwd_sc;
    for (NodeId v : sorted_nodes) {
        if (v == target) {
            auto iit = down_in_map.find(v);
            if (iit == down_in_map.end()) continue;
            for (ArcId a : iit->second) {
                const NodeId p = cch_.arc(a).from;
                const Duration cand_min = cch_.arc(a).min_tt;
                auto bmit = bwd_best_max.find(p);
                if (bmit != bwd_best_max.end() && cand_min > bmit->second + EPS) continue;

                uint32_t cand_id = get_cch_shortcut(a);
                auto pit = bwd_sc.find(p);
                if (pit == bwd_sc.end()) {
                    bwd_sc.emplace(p, cand_id);
                    bwd_best_max[p] = shortcuts[cand_id].max_tt;
                } else {
                    pit->second = merge_shortcuts(pit->second, cand_id);
                    bwd_best_max[p] = std::min(bwd_best_max[p], shortcuts[pit->second].max_tt);
                }
            }
            continue;
        }
        auto bit = bwd_sc.find(v);
        if (bit == bwd_sc.end()) continue;
        const uint32_t bv_id = bit->second;
        auto iit = down_in_map.find(v);
        if (iit == down_in_map.end()) continue;
        for (ArcId a : iit->second) {
            const NodeId p = cch_.arc(a).from;
            const Duration cand_min = cch_.arc(a).min_tt + shortcuts[bv_id].min_tt;
            auto bmit = bwd_best_max.find(p);
            if (bmit != bwd_best_max.end() && cand_min > bmit->second + EPS) continue;

            uint32_t cand_id = link_shortcuts(get_cch_shortcut(a), bv_id);
            auto pit = bwd_sc.find(p);
            if (pit == bwd_sc.end()) {
                bwd_sc.emplace(p, cand_id);
                bwd_best_max[p] = shortcuts[cand_id].max_tt;
            } else {
                pit->second = merge_shortcuts(pit->second, cand_id);
                bwd_best_max[p] = std::min(bwd_best_max[p], shortcuts[pit->second].max_tt);
            }
        }
    }

    // Combine at meeting nodes into single s-t shortcut
    uint32_t st_shortcut_id = INVALID_ARC;
    for (NodeId m : corridor.meeting_nodes) {
        if (m == source && m == target) continue;
        uint32_t cand_id = INVALID_ARC;
        if (m == source) {
            auto bit = bwd_sc.find(m);
            if (bit != bwd_sc.end()) cand_id = bit->second;
        } else if (m == target) {
            auto fit = fwd_sc.find(m);
            if (fit != fwd_sc.end()) cand_id = fit->second;
        } else {
            auto fit = fwd_sc.find(m);
            auto bit = bwd_sc.find(m);
            if (fit != fwd_sc.end() && bit != bwd_sc.end()) {
                cand_id = link_shortcuts(fit->second, bit->second);
            }
        }
        if (cand_id == INVALID_ARC) continue;
        if (st_shortcut_id == INVALID_ARC) {
            st_shortcut_id = cand_id;
        } else {
            st_shortcut_id = merge_shortcuts(st_shortcut_id, cand_id);
        }
    }
    const auto t_k1 = Clock::now();
    res.reconstruct_time_ms = reconstruct_ms_acc;
    res.contract_time_ms = std::max(0.0, ms_since(t_r0, t_k1) - reconstruct_ms_acc);

    if (st_shortcut_id == INVALID_ARC) {
        res.total_time_ms = ms_since(t_start, Clock::now());
        return res;
    }

    const TravelTimeProfile& final_prof = ensure_materialized(ensure_materialized, st_shortcut_id);
    if (final_prof.empty()) {
        res.total_time_ms = ms_since(t_start, Clock::now());
        return res;
    }

    res.found = true;
    res.travel_time_profile = final_prof;

    // Stage 4: Algorithm 6 (UNPACKPATHS / COMBINE) across [0, DEFAULT_PERIOD)
    const auto t_e0 = Clock::now();
    struct ArcIntervalPath {
        Timestamp start = 0.0;
        Timestamp end = 0.0;
        std::vector<ArcId> orig_arcs;
    };

    auto append_path_iv = [](std::vector<ArcIntervalPath>& out, ArcIntervalPath&& item) {
        if (item.end - item.start <= EPS) return;
        if (!out.empty() && out.back().orig_arcs == item.orig_arcs &&
            std::abs(out.back().end - item.start) <= EPS) {
            out.back().end = item.end;
        } else {
            out.push_back(std::move(item));
        }
    };

    auto combine_paths = [&](const std::vector<ArcIntervalPath>& p1,
                             const std::vector<ArcIntervalPath>& p2,
                             const TravelTimeProfile& f1,
                             Timestamp dep_s,
                             Timestamp dep_e) -> std::vector<ArcIntervalPath> {
        std::vector<ArcIntervalPath> mapped_p2;
        mapped_p2.reserve(p2.size());
        for (const auto& iv2 : p2) {
            Timestamp ts = std::clamp(f1.departure_for_arrival(iv2.start), dep_s, dep_e);
            Timestamp te = std::clamp(f1.departure_for_arrival(iv2.end), dep_s, dep_e);
            if (te > ts + EPS) {
                mapped_p2.push_back(ArcIntervalPath{ts, te, iv2.orig_arcs});
            }
        }

        std::vector<ArcIntervalPath> out;
        std::size_t i = 0, j = 0;
        while (i < p1.size() && j < mapped_p2.size()) {
            const Timestamp s = std::max(p1[i].start, mapped_p2[j].start);
            const Timestamp e = std::min(p1[i].end, mapped_p2[j].end);
            if (e > s + EPS) {
                std::vector<ArcId> combined = p1[i].orig_arcs;
                combined.insert(combined.end(), mapped_p2[j].orig_arcs.begin(),
                                mapped_p2[j].orig_arcs.end());
                append_path_iv(out, ArcIntervalPath{s, e, std::move(combined)});
            }
            if (p1[i].end <= mapped_p2[j].end + EPS) ++i;
            else ++j;
        }
        return out;
    };

    auto unpack_cch_paths = [&](auto& self_cch, ArcId arc_id, Timestamp t_s, Timestamp t_e)
        -> std::vector<ArcIntervalPath> {
        std::vector<ArcIntervalPath> out;
        if (t_e - t_s <= EPS) return out;
        const CCHArc& arc = cch_.arc(arc_id);
        if (arc.expansions.empty()) {
            if (arc.orig_arc != INVALID_ARC) {
                append_path_iv(out, ArcIntervalPath{t_s, t_e, {arc.orig_arc}});
            }
            return out;
        }

        const Timestamp P = DEFAULT_PERIOD;
        const long long k_start = static_cast<long long>(std::floor(t_s / P));
        const long long k_end = static_cast<long long>(std::floor((t_e - EPS) / P));
        const std::size_t m = arc.expansions.size();

        for (long long k = k_start; k <= k_end; ++k) {
            const Timestamp offset = static_cast<double>(k) * P;
            const Timestamp loc_s = std::max(t_s - offset, 0.0);
            const Timestamp loc_e = std::min(t_e - offset, P);
            if (loc_e <= loc_s + EPS) continue;

            auto handle_exp = [&](Timestamp s_l, Timestamp e_l, const Expansion& exp) {
                if (e_l <= s_l + EPS) return;
                const Timestamp abs_s = s_l + offset;
                const Timestamp abs_e = e_l + offset;
                if (exp.is_original()) {
                    append_path_iv(out, ArcIntervalPath{abs_s, abs_e, {exp.first_arc}});
                } else if (exp.is_triangle()) {
                    auto p1 = self_cch(self_cch, exp.first_arc, abs_s, abs_e);
                    const TravelTimeProfile& f1 = cch_reconstruct_profile(cch_, graph_, exp.first_arc, cache);
                    const Timestamp a_s = abs_s + f1.evaluate(abs_s);
                    const Timestamp a_e = abs_e + f1.evaluate(abs_e);
                    auto p2 = self_cch(self_cch, exp.second_arc, a_s, a_e);
                    for (auto& cp : combine_paths(p1, p2, f1, abs_s, abs_e)) {
                        append_path_iv(out, std::move(cp));
                    }
                }
            };

            if (arc.expansions[0].start_time > EPS) {
                handle_exp(std::max(loc_s, 0.0), std::min(loc_e, arc.expansions[0].start_time),
                           arc.expansions.back());
            }
            for (std::size_t idx = 0; idx < m; ++idx) {
                const Timestamp iv_s = arc.expansions[idx].start_time;
                const Timestamp iv_e = (idx + 1 < m) ? arc.expansions[idx + 1].start_time : P;
                handle_exp(std::max(loc_s, iv_s), std::min(loc_e, iv_e), arc.expansions[idx]);
            }
        }
        return out;
    };

    auto unpack_shortcut_paths = [&](auto& self_sc, uint32_t sc_id, Timestamp t_s, Timestamp t_e)
        -> std::vector<ArcIntervalPath> {
        std::vector<ArcIntervalPath> out;
        if (t_e - t_s <= EPS) return out;
        const Timestamp P = DEFAULT_PERIOD;
        const long long k_start = static_cast<long long>(std::floor(t_s / P));
        const long long k_end = static_cast<long long>(std::floor((t_e - EPS) / P));
        const auto& exps = shortcuts[sc_id].exps;

        for (long long k = k_start; k <= k_end; ++k) {
            const Timestamp offset = static_cast<double>(k) * P;
            const Timestamp loc_s = std::max(t_s - offset, 0.0);
            const Timestamp loc_e = std::min(t_e - offset, P);
            if (loc_e <= loc_s + EPS) continue;

            for (const auto& exp : exps) {
                const Timestamp s_l = std::max(loc_s, exp.start);
                const Timestamp e_l = std::min(loc_e, exp.end);
                if (e_l <= s_l + EPS) continue;
                const Timestamp abs_s = s_l + offset;
                const Timestamp abs_e = e_l + offset;

                if (exp.is_cch_arc) {
                    for (auto& cp : unpack_cch_paths(unpack_cch_paths, exp.first_id, abs_s, abs_e)) {
                        append_path_iv(out, std::move(cp));
                    }
                } else {
                    auto p1 = self_sc(self_sc, exp.first_id, abs_s, abs_e);
                    const TravelTimeProfile& f1 = ensure_materialized(ensure_materialized, exp.first_id);
                    const Timestamp a_s = abs_s + f1.evaluate(abs_s);
                    const Timestamp a_e = abs_e + f1.evaluate(abs_e);
                    auto p2 = self_sc(self_sc, exp.second_id, a_s, a_e);
                    for (auto& cp : combine_paths(p1, p2, f1, abs_s, abs_e)) {
                        append_path_iv(out, std::move(cp));
                    }
                }
            }
        }
        return out;
    };

    std::vector<ArcIntervalPath> raw_switches =
        unpack_shortcut_paths(unpack_shortcut_paths, st_shortcut_id, 0.0, DEFAULT_PERIOD);

    for (const auto& sw : raw_switches) {
        std::vector<NodeId> node_path;
        if (!sw.orig_arcs.empty()) {
            node_path.reserve(sw.orig_arcs.size() + 1);
            node_path.push_back(graph_.arc(sw.orig_arcs[0]).from);
            for (ArcId a : sw.orig_arcs) {
                node_path.push_back(graph_.arc(a).to);
            }
        }
        if (!res.path_switches.empty() && res.path_switches.back().path == node_path) {
            res.path_switches.back().end_time = sw.end;
        } else {
            res.path_switches.push_back(PathWithValidity{std::move(node_path), sw.start, sw.end});
        }
    }

    std::set<std::vector<NodeId>> uniq;
    for (const auto& sw : res.path_switches) {
        if (!sw.path.empty()) uniq.insert(sw.path);
    }
    res.distinct_paths = uniq.size();

    const auto t_e1 = Clock::now();
    res.extract_time_ms = ms_since(t_e0, t_e1);
    res.total_time_ms = ms_since(t_start, t_e1);
    return res;
}

IntervalQueryResult CCHProfile::query_interval(NodeId source,
                                               NodeId target,
                                               Timestamp window_start,
                                               Timestamp window_end) const {
    const auto t_start = std::chrono::steady_clock::now();
    IntervalQueryResult res;
    if (window_end < window_start) {
        std::swap(window_start, window_end);
    }
    window_start = std::clamp(window_start, 0.0, DEFAULT_PERIOD);
    window_end = std::clamp(window_end, 0.0, DEFAULT_PERIOD);
    res.window_start = window_start;
    res.window_end = window_end;

    ProfileQueryResult prof_res = query(source, target);
    if (!prof_res.found) {
        res.execution_time_ms = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - t_start).count();
        return res;
    }

    // Candidate extrema of a PLF on [window_start, window_end] are endpoints and interior breakpoints
    std::vector<Timestamp> candidates = {window_start, window_end};
    for (const auto& bp : prof_res.travel_time_profile.breakpoints()) {
        if (bp.departure_time > window_start + EPS && bp.departure_time < window_end - EPS) {
            candidates.push_back(bp.departure_time);
        }
    }
    std::sort(candidates.begin(), candidates.end());

    Timestamp best_tau = window_start;
    Duration min_tt = INF_TIME;
    Duration max_tt = 0.0;
    for (Timestamp tau : candidates) {
        Duration d = prof_res.travel_time_profile.evaluate(tau);
        if (d < min_tt - EPS) {
            min_tt = d;
            best_tau = tau;
        }
        if (d > max_tt) {
            max_tt = d;
        }
    }

    res.found = true;
    res.best_departure_time = best_tau;
    res.best_arrival_time = best_tau + min_tt;
    res.min_travel_time = min_tt;
    res.max_travel_time_in_window = max_tt;
    res.profile = std::move(prof_res.travel_time_profile);

    for (const auto& sw : prof_res.path_switches) {
        if (best_tau >= sw.start_time - EPS && best_tau <= sw.end_time + EPS) {
            res.path = sw.path;
            break;
        }
    }

    res.execution_time_ms = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - t_start).count();
    return res;
}

} // namespace catchup
