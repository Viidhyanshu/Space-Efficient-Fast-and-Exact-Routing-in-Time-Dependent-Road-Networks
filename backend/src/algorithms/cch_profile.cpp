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

    using RankEntry = std::pair<NodeId, NodeId>;  // (rank[u], u)

    // 1. Forward upward bound sweep from source (increasing rank order)
    std::vector<Duration> fwd_min(n, INF_TIME);
    std::vector<Duration> fwd_max(n, INF_TIME);
    std::vector<bool> in_fwd(n, false);
    std::vector<NodeId> fwd_order;
    std::priority_queue<RankEntry, std::vector<RankEntry>, std::greater<RankEntry>> fwd_pq;

    fwd_min[source] = 0.0;
    fwd_max[source] = 0.0;
    in_fwd[source] = true;
    fwd_pq.emplace(cch_.rank_of(source), source);

    while (!fwd_pq.empty()) {
        NodeId u = fwd_pq.top().second;
        fwd_pq.pop();
        fwd_order.push_back(u);

        for (ArcId a : cch_.up_out_arcs(u)) {
            const CCHArc& arc = cch_.arc(a);
            if (!arc.is_relevant()) continue;
            const NodeId v = arc.to;
            if (!in_fwd[v]) {
                in_fwd[v] = true;
                fwd_pq.emplace(cch_.rank_of(v), v);
            }
            fwd_min[v] = std::min(fwd_min[v], fwd_min[u] + arc.min_tt);
            fwd_max[v] = std::min(fwd_max[v], fwd_max[u] + arc.max_tt);
        }
    }

    // 2. Backward upward-in-rank bound sweep from target (increasing rank order)
    std::vector<Duration> bwd_min(n, INF_TIME);
    std::vector<Duration> bwd_max(n, INF_TIME);
    std::vector<bool> in_bwd(n, false);
    std::vector<NodeId> bwd_order;
    std::priority_queue<RankEntry, std::vector<RankEntry>, std::greater<RankEntry>> bwd_pq;

    bwd_min[target] = 0.0;
    bwd_max[target] = 0.0;
    in_bwd[target] = true;
    bwd_pq.emplace(cch_.rank_of(target), target);

    while (!bwd_pq.empty()) {
        NodeId v = bwd_pq.top().second;
        bwd_pq.pop();
        bwd_order.push_back(v);

        for (ArcId a : cch_.down_in_arcs(v)) {
            const CCHArc& arc = cch_.arc(a);
            if (!arc.is_relevant()) continue;
            const NodeId p = arc.from;
            if (!in_bwd[p]) {
                in_bwd[p] = true;
                bwd_pq.emplace(cch_.rank_of(p), p);
            }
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

    // Stage 2: Reconstruct exact PLFs for all corridor arcs
    const auto t_r0 = Clock::now();
    ProfileCache cache;
    for (ArcId a : corridor.up_arcs) {
        cch_reconstruct_profile(cch_, graph_, a, cache);
    }
    for (ArcId a : corridor.down_arcs) {
        cch_reconstruct_profile(cch_, graph_, a, cache);
    }
    const auto t_r1 = Clock::now();
    res.reconstruct_time_ms = ms_since(t_r0, t_r1);

    // Stage 3: Corridor Contraction & Combine (topological rank order)
    const auto t_k0 = Clock::now();
    std::vector<NodeId> sorted_nodes = corridor.nodes;
    std::sort(sorted_nodes.begin(), sorted_nodes.end(),
              [&](NodeId a, NodeId b) { return cch_.rank_of(a) < cch_.rank_of(b); });

    std::unordered_map<NodeId, std::vector<ArcId>> up_out_map;
    std::unordered_map<NodeId, std::vector<ArcId>> up_in_map;
    for (ArcId a : corridor.up_arcs) {
        up_out_map[cch_.arc(a).from].push_back(a);
        up_in_map[cch_.arc(a).to].push_back(a);
    }

    std::unordered_map<NodeId, std::vector<ArcId>> down_out_map;
    std::unordered_map<NodeId, std::vector<ArcId>> down_in_map;
    for (ArcId a : corridor.down_arcs) {
        down_out_map[cch_.arc(a).from].push_back(a);
        down_in_map[cch_.arc(a).to].push_back(a);
    }

    // Forward upward profiles f_{s, u}
    std::unordered_map<NodeId, TravelTimeProfile> fwd_prof;
    fwd_prof[source] = TravelTimeProfile::constant(0.0);
    for (NodeId u : sorted_nodes) {
        auto fit = fwd_prof.find(u);
        if (fit == fwd_prof.end()) continue;
        const TravelTimeProfile fu = fit->second;
        auto oit = up_out_map.find(u);
        if (oit == up_out_map.end()) continue;

        for (ArcId a : oit->second) {
            const NodeId v = cch_.arc(a).to;
            TravelTimeProfile cand = TravelTimeProfile::link(cache.at(a), fu);
            auto vit = fwd_prof.find(v);
            if (vit == fwd_prof.end()) {
                fwd_prof.emplace(v, std::move(cand));
            } else {
                vit->second = TravelTimeProfile::merge(vit->second, cand).merged;
            }
        }
    }

    // Backward downward profiles f_{u, t}
    std::unordered_map<NodeId, TravelTimeProfile> bwd_prof;
    bwd_prof[target] = TravelTimeProfile::constant(0.0);
    for (NodeId v : sorted_nodes) {
        auto bit = bwd_prof.find(v);
        if (bit == bwd_prof.end()) continue;
        const TravelTimeProfile bv = bit->second;
        auto iit = down_in_map.find(v);
        if (iit == down_in_map.end()) continue;

        for (ArcId a : iit->second) {
            const NodeId p = cch_.arc(a).from;
            TravelTimeProfile cand = TravelTimeProfile::link(bv, cache.at(a));
            auto pit = bwd_prof.find(p);
            if (pit == bwd_prof.end()) {
                bwd_prof.emplace(p, std::move(cand));
            } else {
                pit->second = TravelTimeProfile::merge(pit->second, cand).merged;
            }
        }
    }

    // Combine at meeting nodes: f_{m, t} o f_{s, m}
    TravelTimeProfile total_prof;
    for (NodeId m : corridor.meeting_nodes) {
        auto fit = fwd_prof.find(m);
        auto bit = bwd_prof.find(m);
        if (fit == fwd_prof.end() || bit == bwd_prof.end()) continue;
        TravelTimeProfile cand = TravelTimeProfile::link(bit->second, fit->second);
        if (total_prof.empty()) {
            total_prof = std::move(cand);
        } else {
            total_prof = TravelTimeProfile::merge(total_prof, cand).merged;
        }
    }
    const auto t_k1 = Clock::now();
    res.contract_time_ms = ms_since(t_k0, t_k1);

    if (total_prof.empty()) {
        res.total_time_ms = ms_since(t_start, Clock::now());
        return res;
    }

    res.found = true;
    res.travel_time_profile = std::move(total_prof);

    // Stage 4: Extract path_switches across [0, DEFAULT_PERIOD)
    const auto t_e0 = Clock::now();
    auto extract_path_at = [&](Timestamp tau) -> std::vector<NodeId> {
        const Duration target_tt = res.travel_time_profile.evaluate(tau);
        NodeId best_m = INVALID_NODE;
        for (NodeId m : corridor.meeting_nodes) {
            auto fit = fwd_prof.find(m);
            auto bit = bwd_prof.find(m);
            if (fit == fwd_prof.end() || bit == bwd_prof.end()) continue;
            Duration d1 = fit->second.evaluate(tau);
            Duration d2 = bit->second.evaluate(tau + d1);
            if (std::abs((d1 + d2) - target_tt) <= 1e-5) {
                best_m = m;
                break;
            }
        }
        if (best_m == INVALID_NODE) return {};

        std::vector<ArcId> rev_up;
        NodeId cur = best_m;
        while (cur != source) {
            Duration cur_d = fwd_prof.at(cur).evaluate(tau);
            ArcId chosen = INVALID_ARC;
            auto it = up_in_map.find(cur);
            if (it != up_in_map.end()) {
                for (ArcId a : it->second) {
                    NodeId p = cch_.arc(a).from;
                    auto pit = fwd_prof.find(p);
                    if (pit == fwd_prof.end()) continue;
                    Duration dp = pit->second.evaluate(tau);
                    Duration da = cache.at(a).evaluate(tau + dp);
                    if (std::abs((dp + da) - cur_d) <= 1e-5) {
                        chosen = a;
                        cur = p;
                        break;
                    }
                }
            }
            if (chosen == INVALID_ARC) break;
            rev_up.push_back(chosen);
        }
        std::reverse(rev_up.begin(), rev_up.end());

        std::vector<ArcId> down_seq;
        cur = best_m;
        Timestamp cur_tau = tau + fwd_prof.at(best_m).evaluate(tau);
        while (cur != target) {
            Duration rem_d = bwd_prof.at(cur).evaluate(cur_tau);
            ArcId chosen = INVALID_ARC;
            auto it = down_out_map.find(cur);
            if (it != down_out_map.end()) {
                for (ArcId a : it->second) {
                    NodeId v = cch_.arc(a).to;
                    auto vit = bwd_prof.find(v);
                    if (vit == bwd_prof.end()) continue;
                    Duration da = cache.at(a).evaluate(cur_tau);
                    Duration dv = vit->second.evaluate(cur_tau + da);
                    if (std::abs((da + dv) - rem_d) <= 1e-5) {
                        chosen = a;
                        cur = v;
                        cur_tau += da;
                        break;
                    }
                }
            }
            if (chosen == INVALID_ARC) break;
            down_seq.push_back(chosen);
        }

        std::vector<ArcId> cch_arcs = std::move(rev_up);
        cch_arcs.insert(cch_arcs.end(), down_seq.begin(), down_seq.end());
        if (cch_arcs.empty()) return {};
        return cch_unpack_path(cch_, graph_, cch_arcs, tau).path;
    };

    const auto& bps = res.travel_time_profile.breakpoints();
    std::vector<std::pair<Timestamp, Timestamp>> segments;
    if (bps.empty() || bps.size() == 1) {
        segments.emplace_back(0.0, DEFAULT_PERIOD);
    } else {
        if (bps[0].departure_time > EPS) {
            segments.emplace_back(0.0, bps[0].departure_time);
        }
        for (std::size_t i = 0; i + 1 < bps.size(); ++i) {
            if (bps[i + 1].departure_time - bps[i].departure_time > EPS) {
                segments.emplace_back(bps[i].departure_time, bps[i + 1].departure_time);
            }
        }
        if (DEFAULT_PERIOD - bps.back().departure_time > EPS) {
            segments.emplace_back(bps.back().departure_time, DEFAULT_PERIOD);
        }
    }

    for (const auto& [s_t, e_t] : segments) {
        Timestamp mid = 0.5 * (s_t + e_t);
        std::vector<NodeId> p = extract_path_at(mid);
        if (!res.path_switches.empty() && res.path_switches.back().path == p) {
            res.path_switches.back().end_time = e_t;
        } else {
            res.path_switches.push_back(PathWithValidity{std::move(p), s_t, e_t});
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
