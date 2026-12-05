#pragma once

#include "graph/plf.hpp"
#include "utils/types.hpp"
#include <vector>

namespace catchup {

struct NodeLocation {
    double lat = 0.0;
    double lon = 0.0;
};

struct InputArc {
    NodeId from = INVALID_NODE;
    NodeId to = INVALID_NODE;
    ArcId id = INVALID_ARC;
    TravelTimeProfile profile;
};

// Directed time-dependent road network G = (V, A) (Section 2.1).
class TimeDependentGraph {
public:
    explicit TimeDependentGraph(std::size_t num_nodes = 0);

    NodeId add_node(double lat = 0.0, double lon = 0.0);

    // Add directed arc u -> v with a FIFO-compliant travel time profile.
    // Throws std::invalid_argument if profile violates FIFO (unless enforce_fifo = true).
    ArcId add_arc(NodeId from, NodeId to, TravelTimeProfile profile, bool enforce_fifo = false);

    // Update an existing arc's travel time profile (for Phase 2 re-customization).
    void update_arc_profile(ArcId id, TravelTimeProfile profile, bool enforce_fifo = false);

    std::size_t num_nodes() const { return out_adj_.size(); }
    std::size_t num_arcs() const { return arcs_.size(); }

    const NodeLocation& node_location(NodeId u) const { return locations_[u]; }
    const InputArc& arc(ArcId id) const { return arcs_[id]; }
    const std::vector<ArcId>& out_arcs(NodeId u) const { return out_adj_[u]; }
    const std::vector<ArcId>& in_arcs(NodeId v) const { return in_adj_[v]; }

    // Lookup directed arc u -> v, or INVALID_ARC if absent.
    ArcId find_arc(NodeId u, NodeId v) const;

    // Exact path evaluation EVAL([v_1, ..., v_k], tau) from Section 2.1.
    Duration eval_path(const std::vector<NodeId>& path, Timestamp tau) const;

private:
    std::vector<NodeLocation> locations_;
    std::vector<InputArc> arcs_;
    std::vector<std::vector<ArcId>> out_adj_;
    std::vector<std::vector<ArcId>> in_adj_;
};

} // namespace catchup
