#include "graph/td_graph.hpp"

#include <stdexcept>

namespace catchup {

TimeDependentGraph::TimeDependentGraph(std::size_t num_nodes)
    : locations_(num_nodes), out_adj_(num_nodes), in_adj_(num_nodes) {}

NodeId TimeDependentGraph::add_node(double lat, double lon) {
    const NodeId id = static_cast<NodeId>(locations_.size());
    locations_.push_back(NodeLocation{lat, lon});
    out_adj_.emplace_back();
    in_adj_.emplace_back();
    return id;
}

ArcId TimeDependentGraph::add_arc(NodeId from,
                                  NodeId to,
                                  TravelTimeProfile profile,
                                  bool enforce_fifo) {
    if (from >= locations_.size() || to >= locations_.size()) {
        throw std::out_of_range("NodeId out of range in add_arc");
    }
    if (enforce_fifo) {
        profile = profile.enforce_fifo();
    } else if (!profile.is_fifo()) {
        throw std::invalid_argument("Arc travel time profile violates FIFO property");
    }

    const ArcId id = static_cast<ArcId>(arcs_.size());
    arcs_.push_back(InputArc{from, to, id, std::move(profile)});
    out_adj_[from].push_back(id);
    in_adj_[to].push_back(id);
    return id;
}

void TimeDependentGraph::update_arc_profile(ArcId id,
                                              TravelTimeProfile profile,
                                              bool enforce_fifo) {
    if (id >= arcs_.size()) {
        throw std::out_of_range("ArcId out of range in update_arc_profile");
    }
    if (enforce_fifo) {
        profile = profile.enforce_fifo();
    } else if (!profile.is_fifo()) {
        throw std::invalid_argument("Updated travel time profile violates FIFO property");
    }
    arcs_[id].profile = std::move(profile);
}

ArcId TimeDependentGraph::find_arc(NodeId u, NodeId v) const {
    if (u >= out_adj_.size() || v >= locations_.size()) {
        return INVALID_ARC;
    }
    for (ArcId aid : out_adj_[u]) {
        if (arcs_[aid].to == v) {
            return aid;
        }
    }
    return INVALID_ARC;
}

Duration TimeDependentGraph::eval_path(const std::vector<NodeId>& path, Timestamp tau) const {
    if (path.size() <= 1) {
        return 0.0;
    }
    Timestamp current_time = tau;
    for (std::size_t i = 0; i + 1 < path.size(); ++i) {
        const ArcId aid = find_arc(path[i], path[i + 1]);
        if (aid == INVALID_ARC) {
            return INF_TIME;
        }
        current_time += arcs_[aid].profile.evaluate(current_time);
    }
    return current_time - tau;
}

} // namespace catchup
