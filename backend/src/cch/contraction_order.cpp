#include "cch/contraction_order.hpp"
#include <algorithm>
#include <cmath>
#include <queue>
#include <utility>

namespace catchup {

namespace {

std::vector<std::vector<NodeId>> build_undirected_adj(const TimeDependentGraph& graph) {
    const std::size_t n = graph.num_nodes();
    std::vector<std::vector<NodeId>> adj(n);
    for (ArcId a = 0; a < static_cast<ArcId>(graph.num_arcs()); ++a) {
        const auto& arc = graph.arc(a);
        if (arc.from == arc.to) continue;
        adj[arc.from].push_back(arc.to);
        adj[arc.to].push_back(arc.from);
    }
    for (NodeId u = 0; u < n; ++u) {
        std::sort(adj[u].begin(), adj[u].end());
        adj[u].erase(std::unique(adj[u].begin(), adj[u].end()), adj[u].end());
    }
    return adj;
}

// Minimum-degree ordering on a subset of nodes `subset` using the induced subgraph of `adj`.
std::vector<NodeId> min_degree_subset(const std::vector<std::vector<NodeId>>& global_adj,
                                      const std::vector<NodeId>& subset,
                                      std::vector<int>& local_idx) {
    const std::size_t k = subset.size();
    std::vector<NodeId> result;
    result.reserve(k);
    if (k == 0) return result;
    if (k == 1) {
        result.push_back(subset[0]);
        return result;
    }

    for (std::size_t i = 0; i < k; ++i) {
        local_idx[subset[i]] = static_cast<int>(i);
    }

    std::vector<std::vector<int>> adj(k);
    for (std::size_t i = 0; i < k; ++i) {
        NodeId u = subset[i];
        for (NodeId v : global_adj[u]) {
            int j = local_idx[v];
            if (j >= 0 && j != static_cast<int>(i)) {
                adj[i].push_back(j);
            }
        }
        std::sort(adj[i].begin(), adj[i].end());
    }

    using HeapEntry = std::pair<std::size_t, int>;
    std::priority_queue<HeapEntry, std::vector<HeapEntry>, std::greater<HeapEntry>> pq;
    std::vector<bool> contracted(k, false);
    for (std::size_t i = 0; i < k; ++i) {
        pq.emplace(adj[i].size(), static_cast<int>(i));
    }

    while (!pq.empty()) {
        auto [deg, u] = pq.top();
        pq.pop();
        if (contracted[u] || deg != adj[u].size()) continue;

        contracted[u] = true;
        result.push_back(subset[u]);

        // Collect active neighbors of u and remove u from their adjacency lists
        std::vector<int> nbrs;
        nbrs.reserve(adj[u].size());
        for (int v : adj[u]) {
            if (!contracted[v]) nbrs.push_back(v);
        }

        for (int v : nbrs) {
            auto& av = adj[v];
            av.erase(std::remove(av.begin(), av.end(), u), av.end());
        }

        // Add fill-in edges among remaining neighbors (capped to avoid O(k^2) blowup)
        if (nbrs.size() <= 32) {
            for (std::size_t a = 0; a < nbrs.size(); ++a) {
                int x = nbrs[a];
                for (std::size_t b = a + 1; b < nbrs.size(); ++b) {
                    int y = nbrs[b];
                    if (!std::binary_search(adj[x].begin(), adj[x].end(), y)) {
                        adj[x].insert(std::lower_bound(adj[x].begin(), adj[x].end(), y), y);
                        adj[y].insert(std::lower_bound(adj[y].begin(), adj[y].end(), x), x);
                    }
                }
            }
        }

        for (int v : nbrs) {
            pq.emplace(adj[v].size(), v);
        }
    }

    for (NodeId u : subset) {
        local_idx[u] = -1;
    }
    return result;
}

void nested_dissection_rec(const TimeDependentGraph& graph,
                           const std::vector<std::vector<NodeId>>& global_adj,
                           const std::vector<NodeId>& nodes,
                           std::size_t base_threshold,
                           std::vector<int>& side_mark,
                           std::vector<int>& local_idx,
                           std::vector<NodeId>& out_order) {
    if (nodes.size() <= base_threshold) {
        auto sub_order = min_degree_subset(global_adj, nodes, local_idx);
        out_order.insert(out_order.end(), sub_order.begin(), sub_order.end());
        return;
    }

    // Compute mean latitude for cosine longitude scaling
    double mean_lat = 0.0;
    for (NodeId u : nodes) {
        mean_lat += graph.node_location(u).lat;
    }
    mean_lat /= static_cast<double>(nodes.size());
    const double cos_lat = std::cos(mean_lat * M_PI / 180.0);

    // 4 inertial directions in (x, y) = (lon * cos(lat), lat)
    const double dirs[4][2] = {{1.0, 0.0}, {0.0, 1.0}, {1.0, 1.0}, {1.0, -1.0}};

    std::size_t best_sep_size = nodes.size() + 1;
    std::vector<NodeId> best_left;
    std::vector<NodeId> best_right;
    std::vector<NodeId> best_sep;
    bool found_split = false;

    for (const auto& dir : dirs) {
        std::vector<std::pair<double, NodeId>> proj;
        proj.reserve(nodes.size());
        for (NodeId u : nodes) {
            const auto& loc = graph.node_location(u);
            double x = loc.lon * cos_lat;
            double y = loc.lat;
            proj.emplace_back(dir[0] * x + dir[1] * y, u);
        }
        std::sort(proj.begin(), proj.end(),
                  [](const auto& a, const auto& b) {
                      if (a.first != b.first) return a.first < b.first;
                      return a.second < b.second;
                  });

        if (proj.back().first - proj.front().first <= 1e-12) {
            continue;  // Degenerate coordinates along this axis
        }

        const std::size_t mid = proj.size() / 2;
        for (std::size_t i = 0; i < mid; ++i) side_mark[proj[i].second] = 0;
        for (std::size_t i = mid; i < proj.size(); ++i) side_mark[proj[i].second] = 1;

        // Vertex cover of crossing edges: collect boundary nodes on left vs right,
        // and pick the smaller boundary as the vertex separator S.
        std::vector<NodeId> left_bnd;
        std::vector<NodeId> right_bnd;
        for (std::size_t i = 0; i < mid; ++i) {
            NodeId u = proj[i].second;
            for (NodeId v : global_adj[u]) {
                if (side_mark[v] == 1) {
                    left_bnd.push_back(u);
                    break;
                }
            }
        }
        for (std::size_t i = mid; i < proj.size(); ++i) {
            NodeId u = proj[i].second;
            for (NodeId v : global_adj[u]) {
                if (side_mark[v] == 0) {
                    right_bnd.push_back(u);
                    break;
                }
            }
        }

        const bool use_left = left_bnd.size() <= right_bnd.size();
        const std::vector<NodeId>& sep = use_left ? left_bnd : right_bnd;

        if (sep.size() < best_sep_size) {
            best_sep_size = sep.size();
            best_sep = sep;
            for (NodeId s : sep) side_mark[s] = 2;

            best_left.clear();
            best_right.clear();
            for (std::size_t i = 0; i < proj.size(); ++i) {
                NodeId u = proj[i].second;
                if (side_mark[u] == 0) best_left.push_back(u);
                else if (side_mark[u] == 1) best_right.push_back(u);
            }
            found_split = !best_left.empty() && !best_right.empty();
        }

        for (NodeId u : nodes) side_mark[u] = -1;
    }

    if (!found_split) {
        auto sub_order = min_degree_subset(global_adj, nodes, local_idx);
        out_order.insert(out_order.end(), sub_order.begin(), sub_order.end());
        return;
    }

    nested_dissection_rec(graph, global_adj, best_left, base_threshold,
                          side_mark, local_idx, out_order);
    nested_dissection_rec(graph, global_adj, best_right, base_threshold,
                          side_mark, local_idx, out_order);

    // Order separator nodes last (highest ranks) using minimum-degree on the separator
    auto sep_order = min_degree_subset(global_adj, best_sep, local_idx);
    out_order.insert(out_order.end(), sep_order.begin(), sep_order.end());
}

} // namespace

std::vector<NodeId> compute_min_degree_order(const TimeDependentGraph& graph) {
    const std::size_t n = graph.num_nodes();
    std::vector<NodeId> all_nodes(n);
    for (std::size_t i = 0; i < n; ++i) all_nodes[i] = static_cast<NodeId>(i);

    auto adj = build_undirected_adj(graph);
    std::vector<int> local_idx(n, -1);
    return min_degree_subset(adj, all_nodes, local_idx);
}

std::vector<NodeId> compute_inertial_nested_dissection_order(
    const TimeDependentGraph& graph,
    std::size_t base_threshold) {
    const std::size_t n = graph.num_nodes();
    std::vector<NodeId> all_nodes(n);
    for (std::size_t i = 0; i < n; ++i) all_nodes[i] = static_cast<NodeId>(i);

    auto adj = build_undirected_adj(graph);
    std::vector<int> side_mark(n, -1);
    std::vector<int> local_idx(n, -1);
    std::vector<NodeId> order;
    order.reserve(n);

    nested_dissection_rec(graph, adj, all_nodes, base_threshold, side_mark, local_idx, order);
    return order;
}

} // namespace catchup
