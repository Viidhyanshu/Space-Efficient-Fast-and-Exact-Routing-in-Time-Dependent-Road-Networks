#include "algorithms/cch_ea.hpp"
#include "cch/cch_ops.hpp"
#include <algorithm>
#include <chrono>
#include <queue>
#include <utility>
#include <vector>

namespace catchup {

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

    // 1. Backward bound search from target in topological (increasing rank) order
    //    along downward CCH arcs entering visited nodes.
    std::vector<Duration> bwd_min(n, INF_TIME);
    std::vector<Duration> bwd_max(n, INF_TIME);
    std::vector<bool> in_bwd(n, false);

    using RankEntry = std::pair<NodeId, NodeId>;  // (rank[v], v)
    std::priority_queue<RankEntry, std::vector<RankEntry>, std::greater<RankEntry>> rank_pq;

    bwd_min[target] = 0.0;
    bwd_max[target] = 0.0;
    in_bwd[target] = true;
    rank_pq.emplace(cch_.rank_of(target), target);

    while (!rank_pq.empty()) {
        auto [r, v] = rank_pq.top();
        rank_pq.pop();
        ++res.queue_pops;

        for (ArcId a : cch_.down_in_arcs(v)) {
            const CCHArc& arc = cch_.arc(a);
            if (!arc.is_relevant()) continue;
            const NodeId p = arc.from;
            const Duration cand_min = bwd_min[v] + arc.min_tt;
            const Duration cand_max = bwd_max[v] + arc.max_tt;

            if (!in_bwd[p]) {
                in_bwd[p] = true;
                rank_pq.emplace(cch_.rank_of(p), p);
            }
            if (cand_min < bwd_min[p]) bwd_min[p] = cand_min;
            if (cand_max < bwd_max[p]) bwd_max[p] = cand_max;
        }
    }

    // 2. Forward time-dependent upward search from source
    std::vector<Duration> fwd_dist(n, INF_TIME);
    std::vector<ArcId> fwd_parent_arc(n, INVALID_ARC);
    std::vector<NodeId> meeting_candidates;

    using DistEntry = std::pair<Duration, NodeId>;
    std::priority_queue<DistEntry, std::vector<DistEntry>, std::greater<DistEntry>> fwd_pq;

    Duration best_upper = INF_TIME;
    fwd_dist[source] = 0.0;
    fwd_pq.emplace(0.0, source);

    while (!fwd_pq.empty()) {
        auto [d, u] = fwd_pq.top();
        fwd_pq.pop();
        if (d > fwd_dist[u]) continue;
        if (d > best_upper + EPS) break;
        ++res.queue_pops;

        if (in_bwd[u]) {
            best_upper = std::min(best_upper, d + bwd_max[u]);
            if (d + bwd_min[u] <= best_upper + EPS) {
                meeting_candidates.push_back(u);
            }
        }

        for (ArcId a : cch_.up_out_arcs(u)) {
            const CCHArc& arc = cch_.arc(a);
            if (!arc.is_relevant()) continue;
            if (d + arc.min_tt > best_upper + EPS) continue;

            const Duration w = cch_eval(cch_, graph_, a, departure_time + d);
            ++res.evaluated_ttfs;
            if (w >= INF_TIME) continue;

            const Duration nd = d + w;
            if (nd < fwd_dist[arc.to]) {
                fwd_dist[arc.to] = nd;
                fwd_parent_arc[arc.to] = a;
                fwd_pq.emplace(nd, arc.to);
            }
        }
    }

    if (meeting_candidates.empty()) {
        const auto t1 = std::chrono::steady_clock::now();
        res.execution_time_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
        return res;
    }

    // 3. Downward time-dependent search from candidate meeting nodes to target
    std::vector<Duration> down_dist(n, INF_TIME);
    std::vector<ArcId> down_parent_arc(n, INVALID_ARC);
    std::priority_queue<DistEntry, std::vector<DistEntry>, std::greater<DistEntry>> down_pq;

    for (NodeId m : meeting_candidates) {
        if (fwd_dist[m] + bwd_min[m] <= best_upper + EPS) {
            if (fwd_dist[m] < down_dist[m]) {
                down_dist[m] = fwd_dist[m];
                down_pq.emplace(down_dist[m], m);
            }
        }
    }

    while (!down_pq.empty()) {
        auto [d, u] = down_pq.top();
        down_pq.pop();
        if (d > down_dist[u]) continue;
        ++res.queue_pops;

        if (u == target) {
            break;
        }
        if (d + bwd_min[u] > best_upper + EPS) continue;

        for (ArcId a : cch_.down_out_arcs(u)) {
            const CCHArc& arc = cch_.arc(a);
            const NodeId v = arc.to;
            if (!in_bwd[v] || !arc.is_relevant()) continue;
            if (d + arc.min_tt + bwd_min[v] > best_upper + EPS) continue;

            const Duration w = cch_eval(cch_, graph_, a, departure_time + d);
            ++res.evaluated_ttfs;
            if (w >= INF_TIME) continue;

            const Duration nd = d + w;
            if (nd < down_dist[v]) {
                down_dist[v] = nd;
                down_parent_arc[v] = a;
                down_pq.emplace(nd, v);
            }
        }
    }

    if (down_dist[target] >= INF_TIME) {
        const auto t1 = std::chrono::steady_clock::now();
        res.execution_time_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
        return res;
    }

    // 4. Reconstruct CCH arc sequence (target -> meeting -> source) and unpack
    std::vector<ArcId> rev_arcs;
    NodeId cur = target;
    while (down_parent_arc[cur] != INVALID_ARC) {
        ArcId a = down_parent_arc[cur];
        rev_arcs.push_back(a);
        cur = cch_.arc(a).from;
    }
    while (cur != source) {
        ArcId a = fwd_parent_arc[cur];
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
