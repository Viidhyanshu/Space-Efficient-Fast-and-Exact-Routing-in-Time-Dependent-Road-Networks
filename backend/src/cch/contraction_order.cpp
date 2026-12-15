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

        // Add fill-in edges among remaining neighbors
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

        for (int v : nbrs) {
            pq.emplace(adj[v].size(), v);
        }
    }

    for (NodeId u : subset) {
        local_idx[u] = -1;
    }
    return result;
}

// Dinic max-flow for minimum vertex separator between source_count prefix and sink_count suffix
// of `proj` (InertialFlowCutter-style unit-capacity vertex-split flow network).
struct FlowSeparator {
    bool valid = false;
    std::vector<NodeId> left;
    std::vector<NodeId> right;
    std::vector<NodeId> sep;
};

FlowSeparator compute_flow_vertex_separator(const std::vector<std::vector<NodeId>>& global_adj,
                                            const std::vector<std::pair<double, NodeId>>& proj,
                                            std::vector<int>& local_idx) {
    FlowSeparator res;
    const int k = static_cast<int>(proj.size());
    if (k < 4) return res;

    for (int i = 0; i < k; ++i) {
        local_idx[proj[i].second] = i;
    }

    const int term = std::max(1, k / 6);
    const int S = 2 * k;
    const int T = 2 * k + 1;
    const int V = 2 * k + 2;
    const int INF_CAP = k + 1;

    struct Edge {
        int to;
        int rev;
        int cap;
    };
    std::vector<std::vector<Edge>> fg(V);
    auto add_edge = [&](int u, int v, int cap) {
        fg[u].push_back(Edge{v, static_cast<int>(fg[v].size()), cap});
        fg[v].push_back(Edge{u, static_cast<int>(fg[u].size()) - 1, 0});
    };

    std::vector<bool> in_S(k, false);
    std::vector<bool> in_T(k, false);
    for (int i = 0; i < k; ++i) {
        const bool is_term = (i < term || i >= k - term);
        add_edge(2 * i, 2 * i + 1, is_term ? INF_CAP : 1);
    }
    for (int i = 0; i < term; ++i) {
        in_S[i] = true;
        add_edge(S, 2 * i, INF_CAP);
    }
    for (int i = k - term; i < k; ++i) {
        in_T[i] = true;
        add_edge(2 * i + 1, T, INF_CAP);
    }
    for (int i = 0; i < k; ++i) {
        NodeId u = proj[i].second;
        for (NodeId v : global_adj[u]) {
            int j = local_idx[v];
            if (j >= 0 && j != i) {
                add_edge(2 * i + 1, 2 * j, INF_CAP);
            }
        }
    }

    // Dinic's algorithm (run incrementally as terminals grow)
    std::vector<int> level(V);
    std::vector<int> ptr(V);
    auto bfs = [&]() -> bool {
        std::fill(level.begin(), level.end(), -1);
        level[S] = 0;
        std::queue<int> q;
        q.push(S);
        while (!q.empty()) {
            int u = q.front();
            q.pop();
            for (const auto& e : fg[u]) {
                if (e.cap > 0 && level[e.to] < 0) {
                    level[e.to] = level[u] + 1;
                    q.push(e.to);
                }
            }
        }
        return level[T] >= 0;
    };
    auto dfs = [&](auto& self, int u, int pushed) -> int {
        if (pushed == 0 || u == T) return pushed;
        for (int& cid = ptr[u]; cid < static_cast<int>(fg[u].size()); ++cid) {
            auto& e = fg[u][cid];
            if (level[e.to] != level[u] + 1 || e.cap <= 0) continue;
            int tr = self(self, e.to, std::min(pushed, e.cap));
            if (tr == 0) continue;
            e.cap -= tr;
            fg[e.to][e.rev].cap += tr;
            return tr;
        }
        return 0;
    };

    // Iterative FlowCutter: grow smaller side until balanced or max iterations reached
    std::vector<FlowSeparator> frontier;
    for (int iter = 0; iter < 8; ++iter) {
        while (bfs()) {
            std::fill(ptr.begin(), ptr.end(), 0);
            while (dfs(dfs, S, INF_CAP) > 0) {}
        }

        std::vector<bool> vis(V, false);
        std::queue<int> q;
        vis[S] = true;
        q.push(S);
        while (!q.empty()) {
            int u = q.front();
            q.pop();
            for (const auto& e : fg[u]) {
                if (e.cap > 0 && !vis[e.to]) {
                    vis[e.to] = true;
                    q.push(e.to);
                }
            }
        }

        FlowSeparator cur;
        std::vector<int> sep_indices;
        for (int i = 0; i < k; ++i) {
            NodeId u = proj[i].second;
            if (vis[2 * i] && !vis[2 * i + 1]) {
                cur.sep.push_back(u);
                sep_indices.push_back(i);
            } else if (vis[2 * i]) {
                cur.left.push_back(u);
            } else {
                cur.right.push_back(u);
            }
        }
        cur.valid = !cur.left.empty() && !cur.right.empty();
        if (cur.valid) {
            frontier.push_back(std::move(cur));
        }
        if (sep_indices.empty() ||
            (!frontier.empty() &&
             std::min(frontier.back().left.size(), frontier.back().right.size()) >= static_cast<std::size_t>(k / 3))) {
            break;
        }

        // Grow smaller side by absorbing its side + one piercing node from separator
        const bool grow_left = (frontier.empty() ? true : frontier.back().left.size() <= frontier.back().right.size());
        if (grow_left) {
            for (int i = 0; i < k; ++i) {
                if (vis[2 * i] && vis[2 * i + 1] && !in_S[i]) {
                    in_S[i] = true;
                    fg[2 * i][0].cap = INF_CAP;
                    add_edge(S, 2 * i, INF_CAP);
                }
            }
            int pierce = sep_indices.front();
            if (!in_T[pierce]) {
                in_S[pierce] = true;
                fg[2 * pierce][0].cap = INF_CAP;
                add_edge(S, 2 * pierce, INF_CAP);
            } else {
                break;
            }
        } else {
            for (int i = 0; i < k; ++i) {
                if (!vis[2 * i] && !in_T[i]) {
                    in_T[i] = true;
                    fg[2 * i][0].cap = INF_CAP;
                    add_edge(2 * i + 1, T, INF_CAP);
                }
            }
            int pierce = sep_indices.back();
            if (!in_S[pierce]) {
                in_T[pierce] = true;
                fg[2 * pierce][0].cap = INF_CAP;
                add_edge(2 * pierce + 1, T, INF_CAP);
            } else {
                break;
            }
        }
    }

    for (int i = 0; i < k; ++i) {
        local_idx[proj[i].second] = -1;
    }
    auto cut_score = [](const FlowSeparator& fs) -> double {
        const double min_side = static_cast<double>(std::min(fs.left.size(), fs.right.size()));
        return static_cast<double>(fs.sep.size()) / std::max(1.0, min_side);
    };
    if (!frontier.empty()) {
        std::size_t best_idx = 0;
        double best_sc = cut_score(frontier[0]);
        for (std::size_t fi = 1; fi < frontier.size(); ++fi) {
            const double sc = cut_score(frontier[fi]);
            if (sc < best_sc - 1e-12 ||
                (std::abs(sc - best_sc) <= 1e-12 && frontier[fi].sep.size() < frontier[best_idx].sep.size())) {
                best_sc = sc;
                best_idx = fi;
            }
        }
        res = std::move(frontier[best_idx]);
    }
    return res;
}

void nested_dissection_rec(const TimeDependentGraph& graph,
                           const std::vector<std::vector<NodeId>>& global_adj,
                           const std::vector<NodeId>& nodes,
                           std::size_t base_threshold,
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

    double best_score = 1e18;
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

        FlowSeparator cut = compute_flow_vertex_separator(global_adj, proj, local_idx);
        if (cut.valid) {
            const double min_side = static_cast<double>(std::min(cut.left.size(), cut.right.size()));
            const double score = static_cast<double>(cut.sep.size()) / std::max(1.0, min_side);
            if (!found_split || score < best_score - 1e-12 ||
                (std::abs(score - best_score) <= 1e-12 && cut.sep.size() < best_sep.size())) {
                best_score = score;
                best_left = std::move(cut.left);
                best_right = std::move(cut.right);
                best_sep = std::move(cut.sep);
                found_split = true;
            }
        }
    }

    if (!found_split) {
        auto sub_order = min_degree_subset(global_adj, nodes, local_idx);
        out_order.insert(out_order.end(), sub_order.begin(), sub_order.end());
        return;
    }

    nested_dissection_rec(graph, global_adj, best_left, base_threshold,
                          local_idx, out_order);
    nested_dissection_rec(graph, global_adj, best_right, base_threshold,
                          local_idx, out_order);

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
    std::vector<int> local_idx(n, -1);
    std::vector<NodeId> order;
    order.reserve(n);

    nested_dissection_rec(graph, adj, all_nodes, base_threshold, local_idx, order);
    return order;
}

} // namespace catchup
