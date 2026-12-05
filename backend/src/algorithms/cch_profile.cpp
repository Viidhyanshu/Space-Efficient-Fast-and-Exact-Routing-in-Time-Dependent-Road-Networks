#include "algorithms/cch_profile.hpp"
#include <algorithm>
#include <queue>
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

} // namespace catchup
