#include "algorithms/cch_ea.hpp"
#include "cch/cch_ops.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <queue>
#include <utility>
#include <vector>

namespace catchup {

namespace {

Timestamp normalize_ea_time(Timestamp tau, Timestamp period) {
    Timestamp m = std::fmod(tau, period);
    if (m < 0.0) m += period;
    if (m >= period) m -= period;
    return m;
}

const Expansion& find_ea_expansion(const std::vector<Expansion>& expansions,
                                     Timestamp tau_mod) {
    auto it = std::upper_bound(
        expansions.begin(), expansions.end(), tau_mod + EPS,
        [](Timestamp t, const Expansion& e) { return t < e.start_time; });
    if (it == expansions.begin()) {
        return expansions.back();
    }
    return *(it - 1);
}

} // namespace

CCHEarliestArrival::CCHEarliestArrival(const CCHGraph& cch, const TimeDependentGraph& graph)
    : cch_(cch), graph_(graph) {}

EarliestArrivalResult CCHEarliestArrival::query(NodeId source,
                                                NodeId target,
                                                Timestamp departure_time) const {
    const auto t0 = std::chrono::steady_clock::now();
    EarliestArrivalResult res;
    res.departure_time = departure_time;

    const std::size_t n = cch_.num_nodes();
    if (source >= n || target >= n) {
        return res;
    }

    if (source == target) {
        res.found = true;
        res.arrival_time = departure_time;
        res.travel_time = 0.0;
        res.path = {source};
        const auto t1 = std::chrono::steady_clock::now();
        res.execution_time_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
        return res;
    }

    // 1. Elimination-tree corridor & bound computation (no priority queues)
    std::vector<NodeId> s_anc;
    std::vector<bool> in_s_anc(n, false);
    for (NodeId x = source; x != INVALID_NODE; x = cch_.elim_parent(x)) {
        s_anc.push_back(x);
        in_s_anc[x] = true;
    }

    std::vector<NodeId> t_anc;
    std::vector<bool> in_t_anc(n, false);
    for (NodeId y = target; y != INVALID_NODE; y = cch_.elim_parent(y)) {
        t_anc.push_back(y);
        in_t_anc[y] = true;
    }

    // Forward upward bounds along s_anc (already in increasing rank order)
    std::vector<Duration> fwd_min(n, INF_TIME);
    std::vector<Duration> fwd_max(n, INF_TIME);
    fwd_min[source] = 0.0;
    fwd_max[source] = 0.0;
    for (NodeId u : s_anc) {
        if (fwd_min[u] >= INF_TIME) continue;
        for (ArcId a : cch_.up_out_arcs(u)) {
            const CCHArc& arc = cch_.arc(a);
            if (!arc.is_relevant()) continue;
            const NodeId v = arc.to;
            fwd_min[v] = std::min(fwd_min[v], fwd_min[u] + arc.min_tt);
            fwd_max[v] = std::min(fwd_max[v], fwd_max[u] + arc.max_tt);
        }
    }

    // Backward upward-in-rank bounds along t_anc (already in increasing rank order)
    std::vector<Duration> bwd_min(n, INF_TIME);
    std::vector<Duration> bwd_max(n, INF_TIME);
    bwd_min[target] = 0.0;
    bwd_max[target] = 0.0;
    for (NodeId v : t_anc) {
        if (bwd_min[v] >= INF_TIME) continue;
        for (ArcId a : cch_.down_in_arcs(v)) {
            const CCHArc& arc = cch_.arc(a);
            if (!arc.is_relevant()) continue;
            const NodeId p = arc.from;
            bwd_min[p] = std::min(bwd_min[p], bwd_min[v] + arc.min_tt);
            bwd_max[p] = std::min(bwd_max[p], bwd_max[v] + arc.max_tt);
        }
    }

    Duration best_upper = INF_TIME;
    for (NodeId u : s_anc) {
        if (in_t_anc[u] && fwd_max[u] < INF_TIME && bwd_max[u] < INF_TIME) {
            best_upper = std::min(best_upper, fwd_max[u] + bwd_max[u]);
        }
    }
    if (best_upper >= INF_TIME) {
        const auto t1 = std::chrono::steady_clock::now();
        res.execution_time_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
        return res;
    }

    // Admissible A* potential up_to_target[u] for upward nodes (decreasing rank order)
    std::vector<Duration> up_to_target(n, INF_TIME);
    for (auto it = s_anc.rbegin(); it != s_anc.rend(); ++it) {
        NodeId u = *it;
        if (in_t_anc[u]) {
            up_to_target[u] = std::min(up_to_target[u], bwd_min[u]);
        }
        for (ArcId a : cch_.up_out_arcs(u)) {
            const CCHArc& arc = cch_.arc(a);
            if (!arc.is_relevant() || up_to_target[arc.to] >= INF_TIME) continue;
            up_to_target[u] = std::min(up_to_target[u], arc.min_tt + up_to_target[arc.to]);
        }
    }

    // 2. Unified Corridor A* with One-Level-at-a-Time Lazy Shortcut Unpacking
    struct Continuation {
        ArcId second_arc = INVALID_ARC;
        uint32_t next_cont = INVALID_ARC;
    };

    struct PQEntry {
        Duration f_score;
        Duration d;
        Duration rem_min_tt;
        NodeId node;        // For node settle: u; for arc eval: final target v of top_arc
        ArcId arc_id;       // INVALID_ARC => settle node; else evaluate arc_id one level
        ArcId top_arc;      // Top-level CCH arc being evaluated
        uint32_t cont_id;   // Continuation stack index (INVALID_ARC if none)
        bool is_down;
        bool operator>(const PQEntry& o) const {
            if (f_score != o.f_score) return f_score > o.f_score;
            return arc_id > o.arc_id;
        }
    };

    std::vector<Continuation> conts;
    std::vector<Duration> up_dist(n, INF_TIME);
    std::vector<ArcId> up_parent_arc(n, INVALID_ARC);
    std::vector<Duration> down_dist(n, INF_TIME);
    std::vector<ArcId> down_parent_arc(n, INVALID_ARC);

    std::priority_queue<PQEntry, std::vector<PQEntry>, std::greater<PQEntry>> pq;
    up_dist[source] = 0.0;
    pq.push(PQEntry{up_to_target[source], 0.0, 0.0, source, INVALID_ARC, INVALID_ARC, INVALID_ARC, false});
    if (in_t_anc[source]) {
        down_dist[source] = 0.0;
        pq.push(PQEntry{bwd_min[source], 0.0, 0.0, source, INVALID_ARC, INVALID_ARC, INVALID_ARC, true});
    }

    while (!pq.empty()) {
        PQEntry cur = pq.top();
        pq.pop();
        if (cur.f_score > best_upper + EPS) {
            break;
        }
        ++res.queue_pops;

        if (cur.arc_id != INVALID_ARC) {
            // One-level lazy arc unpacking / evaluation on pop
            const CCHArc& arc = cch_.arc(cur.arc_id);
            const NodeId final_v = cur.node;
            const Duration h_v = cur.is_down ? bwd_min[final_v] : up_to_target[final_v];
            const Duration prev_best = cur.is_down ? down_dist[final_v] : up_dist[final_v];
            if (cur.d + arc.min_tt + cur.rem_min_tt >= prev_best - EPS) continue;

            ArcId orig_to_eval = INVALID_ARC;
            if (arc.expansions.empty()) {
                orig_to_eval = arc.orig_arc;
            } else {
                const Timestamp tau_mod = normalize_ea_time(departure_time + cur.d, DEFAULT_PERIOD);
                const Expansion& exp = find_ea_expansion(arc.expansions, tau_mod);
                if (exp.is_original()) {
                    orig_to_eval = exp.first_arc;
                } else if (exp.is_triangle()) {
                    // Push first_arc one level down, deferring second_arc on continuation stack
                    const ArcId a1 = exp.first_arc;
                    const ArcId a2 = exp.second_arc;
                    const uint32_t new_cont = static_cast<uint32_t>(conts.size());
                    conts.push_back(Continuation{a2, cur.cont_id});
                    const Duration new_rem = cur.rem_min_tt + cch_.arc(a2).min_tt;
                    const Duration lb_f = cur.d + cch_.arc(a1).min_tt + new_rem + h_v;
                    if (lb_f <= best_upper + EPS) {
                        pq.push(PQEntry{lb_f, cur.d, new_rem, final_v, a1, cur.top_arc, new_cont, cur.is_down});
                    }
                    continue;
                }
            }

            if (orig_to_eval == INVALID_ARC) continue;
            const Duration w = graph_.arc(orig_to_eval).profile.evaluate(departure_time + cur.d);
            ++res.evaluated_ttfs;
            if (w >= INF_TIME) continue;

            const Duration nd = cur.d + w;
            if (cur.cont_id != INVALID_ARC) {
                const Continuation& c = conts[cur.cont_id];
                const Duration next_rem = cur.rem_min_tt - cch_.arc(c.second_arc).min_tt;
                const Duration lb_f = nd + cch_.arc(c.second_arc).min_tt + next_rem + h_v;
                if (lb_f <= best_upper + EPS) {
                    pq.push(PQEntry{lb_f, nd, next_rem, final_v, c.second_arc, cur.top_arc, c.next_cont, cur.is_down});
                }
                continue;
            }

            if (nd < prev_best - EPS) {
                if (cur.is_down) {
                    down_dist[final_v] = nd;
                    down_parent_arc[final_v] = cur.top_arc;
                    if (final_v == target) {
                        best_upper = std::min(best_upper, nd);
                    }
                    pq.push(PQEntry{nd + bwd_min[final_v], nd, 0.0, final_v, INVALID_ARC, INVALID_ARC, INVALID_ARC, true});
                } else {
                    up_dist[final_v] = nd;
                    up_parent_arc[final_v] = cur.top_arc;
                    pq.push(PQEntry{nd + up_to_target[final_v], nd, 0.0, final_v, INVALID_ARC, INVALID_ARC, INVALID_ARC, false});
                    if (in_t_anc[final_v] && nd < down_dist[final_v] - EPS) {
                        down_dist[final_v] = nd;
                        down_parent_arc[final_v] = INVALID_ARC;
                        if (final_v == target) {
                            best_upper = std::min(best_upper, nd);
                        }
                        pq.push(PQEntry{nd + bwd_min[final_v], nd, 0.0, final_v, INVALID_ARC, INVALID_ARC, INVALID_ARC, true});
                    }
                }
            }
            continue;
        }

        const NodeId u = cur.node;
        const Duration d = cur.d;
        if (cur.is_down) {
            if (d > down_dist[u] + EPS) continue;
            if (u == target) {
                break;
            }
            for (ArcId a : cch_.down_out_arcs(u)) {
                const CCHArc& arc = cch_.arc(a);
                const NodeId v = arc.to;
                if (!in_t_anc[v] || !arc.is_relevant()) continue;
                const Duration lb_f = d + arc.min_tt + bwd_min[v];
                if (lb_f > best_upper + EPS) continue;
                if (d + arc.min_tt >= down_dist[v] - EPS) continue;
                pq.push(PQEntry{lb_f, d, 0.0, v, a, a, INVALID_ARC, true});
            }
        } else {
            if (d > up_dist[u] + EPS) continue;
            for (ArcId a : cch_.up_out_arcs(u)) {
                const CCHArc& arc = cch_.arc(a);
                const NodeId v = arc.to;
                if (!arc.is_relevant() || up_to_target[v] >= INF_TIME) continue;
                const Duration lb_f = d + arc.min_tt + up_to_target[v];
                if (lb_f > best_upper + EPS) continue;
                if (d + arc.min_tt >= up_dist[v] - EPS) continue;
                pq.push(PQEntry{lb_f, d, 0.0, v, a, a, INVALID_ARC, false});
            }
        }
    }

    if (down_dist[target] >= INF_TIME) {
        const auto t1 = std::chrono::steady_clock::now();
        res.execution_time_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
        return res;
    }

    // 3. Reconstruct CCH arc sequence (target -> meeting -> source) and unpack
    std::vector<ArcId> rev_arcs;
    NodeId cur = target;
    while (down_parent_arc[cur] != INVALID_ARC) {
        ArcId a = down_parent_arc[cur];
        rev_arcs.push_back(a);
        cur = cch_.arc(a).from;
    }
    while (cur != source) {
        ArcId a = up_parent_arc[cur];
        if (a == INVALID_ARC) break;
        rev_arcs.push_back(a);
        cur = cch_.arc(a).from;
    }
    std::reverse(rev_arcs.begin(), rev_arcs.end());

    UnpackResult unpacked = cch_unpack_path(cch_, graph_, rev_arcs, departure_time);
    if (unpacked.found) {
        res.found = true;
        res.travel_time = unpacked.travel_time;
        res.arrival_time = departure_time + unpacked.travel_time;
        res.path = std::move(unpacked.path);
    }

    const auto t1 = std::chrono::steady_clock::now();
    res.execution_time_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
    return res;
}

} // namespace catchup
