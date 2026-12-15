#pragma once

#include "graph/plf.hpp"
#include "graph/td_graph.hpp"
#include "utils/types.hpp"
#include <cstddef>
#include <vector>

namespace catchup {

// 16-byte expansion triple (Section 3.1 / 3.3).
// Represents either:
//   - An original input arc: (orig_arc_id, INVALID_ARC, start_time)
//   - A lower triangle:      (first_cch_arc, second_cch_arc, start_time)
struct Expansion {
    ArcId first_arc = INVALID_ARC;
    ArcId second_arc = INVALID_ARC;
    Timestamp start_time = 0.0;

    bool is_original() const {
        return second_arc == INVALID_ARC && first_arc != INVALID_ARC;
    }

    bool is_triangle() const {
        return first_arc != INVALID_ARC && second_arc != INVALID_ARC;
    }

    static Expansion make_original(ArcId orig_arc, Timestamp start = 0.0) {
        return Expansion{orig_arc, INVALID_ARC, start};
    }

    static Expansion make_triangle(ArcId a1, ArcId a2, Timestamp start = 0.0) {
        return Expansion{a1, a2, start};
    }
};

static_assert(sizeof(Expansion) == 16, "Expansion must be 16 bytes");

// Directed CCH arc data (upward: 2*e, downward: 2*e + 1).
struct CCHArc {
    NodeId from = INVALID_NODE;
    NodeId to = INVALID_NODE;
    ArcId orig_arc = INVALID_ARC;  // Original TimeDependentGraph ArcId if present
    Duration min_tt = INF_TIME;    // Scalar lower bound b_min
    Duration max_tt = INF_TIME;    // Scalar upper bound b_max
    std::vector<Expansion> expansions;

    bool is_relevant() const { return min_tt < INF_TIME; }
};

// A lower triangle {u, w, v} of undirected CCH edge e = {u, v} (rank[u] < rank[v]),
// where rank[w] < rank[u] < rank[v].
struct LowerTriangle {
    NodeId w = INVALID_NODE;
    ArcId down_uw = INVALID_ARC;  // u -> w (downward)
    ArcId up_wv = INVALID_ARC;    // w -> v (upward)
    ArcId down_vw = INVALID_ARC;  // v -> w (downward)
    ArcId up_wu = INVALID_ARC;    // w -> u (upward)
};

// Customizable Contraction Hierarchy (CCH) supergraph G+ (Section 2.2).
// Undirected CCH edges e in [0, num_edges) each have two directed arcs:
//   - up_arc(e)   = 2*e     (u -> v, rank[u] < rank[v])
//   - down_arc(e) = 2*e + 1 (v -> u, rank[u] < rank[v])
class CCHGraph {
public:
    CCHGraph() = default;

    // Build chordal CCH supergraph G+ from G and a contraction order (order[r] = node at rank r).
    static CCHGraph build(const TimeDependentGraph& graph, const std::vector<NodeId>& order);

    static constexpr ArcId up_arc(std::size_t edge_id) {
        return static_cast<ArcId>(2 * edge_id);
    }
    static constexpr ArcId down_arc(std::size_t edge_id) {
        return static_cast<ArcId>(2 * edge_id + 1);
    }
    static constexpr std::size_t edge_of(ArcId arc_id) {
        return static_cast<std::size_t>(arc_id >> 1);
    }
    static constexpr bool is_upward(ArcId arc_id) { return (arc_id & 1u) == 0; }
    static constexpr bool is_downward(ArcId arc_id) { return (arc_id & 1u) == 1; }
    static constexpr ArcId reverse_arc(ArcId arc_id) { return arc_id ^ 1u; }

    std::size_t num_nodes() const { return rank_.size(); }
    std::size_t num_edges() const { return arcs_.size() / 2; }
    std::size_t num_arcs() const { return arcs_.size(); }

    const std::vector<NodeId>& order() const { return order_; }
    const std::vector<NodeId>& rank() const { return rank_; }
    NodeId node_at_rank(std::size_t r) const { return order_[r]; }
    NodeId rank_of(NodeId u) const { return rank_[u]; }
    NodeId elim_parent(NodeId u) const { return elim_parent_[u]; }
    const std::vector<NodeId>& elim_parents() const { return elim_parent_; }

    const CCHArc& arc(ArcId id) const { return arcs_[id]; }
    CCHArc& arc(ArcId id) { return arcs_[id]; }

    // Upward arcs u -> v (rank[u] < rank[v])
    const std::vector<ArcId>& up_out_arcs(NodeId u) const { return up_out_[u]; }
    // Downward arcs v -> u (rank[u] < rank[v]) entering u
    const std::vector<ArcId>& down_in_arcs(NodeId u) const { return down_in_[u]; }
    // Downward arcs u -> w (rank[w] < rank[u]) leaving u
    const std::vector<ArcId>& down_out_arcs(NodeId u) const { return down_out_[u]; }

    // Lookup directed CCH arc from -> to, or INVALID_ARC if absent.
    ArcId find_arc(NodeId from, NodeId to) const;

    // Enumerate all lower triangles {u, w, v} for undirected CCH edge e = {u, v}.
    std::vector<LowerTriangle> lower_triangles(std::size_t edge_id) const;

private:
    std::vector<NodeId> order_;
    std::vector<NodeId> rank_;
    std::vector<NodeId> elim_parent_;
    std::vector<CCHArc> arcs_;
    std::vector<std::vector<ArcId>> up_out_;
    std::vector<std::vector<ArcId>> down_in_;
    std::vector<std::vector<ArcId>> down_out_;
};

} // namespace catchup
