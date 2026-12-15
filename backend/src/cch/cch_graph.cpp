#include "cch/cch_graph.hpp"
#include <algorithm>
#include <stdexcept>

namespace catchup {

CCHGraph CCHGraph::build(const TimeDependentGraph& graph, const std::vector<NodeId>& order) {
    const std::size_t n = graph.num_nodes();
    if (order.size() != n) {
        throw std::invalid_argument("Contraction order size must match number of nodes");
    }

    CCHGraph cch;
    cch.order_ = order;
    cch.rank_.assign(n, INVALID_NODE);
    cch.elim_parent_.assign(n, INVALID_NODE);
    for (std::size_t r = 0; r < n; ++r) {
        NodeId u = order[r];
        if (u >= n || cch.rank_[u] != INVALID_NODE) {
            throw std::invalid_argument("Invalid contraction order permutation");
        }
        cch.rank_[u] = static_cast<NodeId>(r);
    }

    // Initial upward adjacency from input graph G
    std::vector<std::vector<NodeId>> up_neighbors(n);
    for (ArcId a = 0; a < static_cast<ArcId>(graph.num_arcs()); ++a) {
        const auto& arc = graph.arc(a);
        if (arc.from == arc.to) continue;
        if (cch.rank_[arc.from] < cch.rank_[arc.to]) {
            up_neighbors[arc.from].push_back(arc.to);
        } else {
            up_neighbors[arc.to].push_back(arc.from);
        }
    }

    // Symbolic contraction using elimination-tree propagation (Dibbelt et al. 2016)
    for (std::size_t r = 0; r < n; ++r) {
        NodeId u = cch.order_[r];
        auto& nbrs = up_neighbors[u];
        if (nbrs.empty()) continue;

        std::sort(nbrs.begin(), nbrs.end());
        nbrs.erase(std::unique(nbrs.begin(), nbrs.end()), nbrs.end());

        // Find lowest-ranked upward neighbor w_min
        NodeId w_min = nbrs[0];
        for (std::size_t i = 1; i < nbrs.size(); ++i) {
            if (cch.rank_[nbrs[i]] < cch.rank_[w_min]) {
                w_min = nbrs[i];
            }
        }
        cch.elim_parent_[u] = w_min;

        // Propagate remaining upward neighbors to w_min
        for (NodeId v : nbrs) {
            if (v != w_min) {
                up_neighbors[w_min].push_back(v);
            }
        }
    }

    // Count undirected CCH edges and allocate directed arcs (2*e = up, 2*e+1 = down)
    std::size_t total_edges = 0;
    for (NodeId u = 0; u < n; ++u) {
        total_edges += up_neighbors[u].size();
    }

    cch.arcs_.resize(2 * total_edges);
    cch.up_out_.resize(n);
    cch.down_in_.resize(n);
    cch.down_out_.resize(n);

    std::size_t edge_id = 0;
    for (NodeId u = 0; u < n; ++u) {
        for (NodeId v : up_neighbors[u]) {
            ArcId up_id = up_arc(edge_id);
            ArcId down_id = down_arc(edge_id);

            cch.arcs_[up_id].from = u;
            cch.arcs_[up_id].to = v;
            cch.arcs_[down_id].from = v;
            cch.arcs_[down_id].to = u;

            cch.up_out_[u].push_back(up_id);
            cch.down_in_[u].push_back(down_id);
            cch.down_out_[v].push_back(down_id);

            ++edge_id;
        }
    }

    // Sort adjacency lists by opposite endpoint NodeId for fast binary search & triangle intersection
    for (NodeId u = 0; u < n; ++u) {
        std::sort(cch.up_out_[u].begin(), cch.up_out_[u].end(),
                  [&](ArcId a, ArcId b) { return cch.arcs_[a].to < cch.arcs_[b].to; });
        std::sort(cch.down_in_[u].begin(), cch.down_in_[u].end(),
                  [&](ArcId a, ArcId b) { return cch.arcs_[a].from < cch.arcs_[b].from; });
        std::sort(cch.down_out_[u].begin(), cch.down_out_[u].end(),
                  [&](ArcId a, ArcId b) { return cch.arcs_[a].to < cch.arcs_[b].to; });
    }

    // Map original input arcs onto directed CCH arcs
    for (ArcId a = 0; a < static_cast<ArcId>(graph.num_arcs()); ++a) {
        const auto& orig = graph.arc(a);
        if (orig.from == orig.to) continue;
        ArcId cch_id = cch.find_arc(orig.from, orig.to);
        if (cch_id != INVALID_ARC) {
            cch.arcs_[cch_id].orig_arc = a;
        }
    }

    return cch;
}

ArcId CCHGraph::find_arc(NodeId from, NodeId to) const {
    if (from >= num_nodes() || to >= num_nodes() || from == to) {
        return INVALID_ARC;
    }
    if (rank_[from] < rank_[to]) {
        // Upward arc in up_out_[from] (sorted by .to)
        const auto& adj = up_out_[from];
        auto it = std::lower_bound(adj.begin(), adj.end(), to,
                                   [&](ArcId a, NodeId target) { return arcs_[a].to < target; });
        if (it != adj.end() && arcs_[*it].to == to) {
            return *it;
        }
    } else {
        // Downward arc in down_out_[from] (sorted by .to)
        const auto& adj = down_out_[from];
        auto it = std::lower_bound(adj.begin(), adj.end(), to,
                                   [&](ArcId a, NodeId target) { return arcs_[a].to < target; });
        if (it != adj.end() && arcs_[*it].to == to) {
            return *it;
        }
    }
    return INVALID_ARC;
}

std::vector<LowerTriangle> CCHGraph::lower_triangles(std::size_t edge_id) const {
    std::vector<LowerTriangle> result;
    const ArcId up_uv = up_arc(edge_id);
    const NodeId u = arcs_[up_uv].from;
    const NodeId v = arcs_[up_uv].to;

    const auto& down_u = down_out_[u];
    const auto& down_v = down_out_[v];

    std::size_t i = 0;
    std::size_t j = 0;
    while (i < down_u.size() && j < down_v.size()) {
        NodeId wu = arcs_[down_u[i]].to;
        NodeId wv = arcs_[down_v[j]].to;
        if (wu < wv) {
            ++i;
        } else if (wv < wu) {
            ++j;
        } else {
            // Common lower-ranked neighbor w = wu = wv
            ArcId down_uw = down_u[i];
            ArcId down_vw = down_v[j];
            result.push_back(LowerTriangle{
                wu,
                down_uw,
                reverse_arc(down_vw),  // w -> v (upward)
                down_vw,
                reverse_arc(down_uw)   // w -> u (upward)
            });
            ++i;
            ++j;
        }
    }
    return result;
}

} // namespace catchup
