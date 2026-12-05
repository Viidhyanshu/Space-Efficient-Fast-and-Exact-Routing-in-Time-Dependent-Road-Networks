#include "algorithms/td_dijkstra.hpp"

#include <algorithm>
#include <chrono>
#include <functional>
#include <queue>
#include <utility>
#include <vector>

namespace catchup {

TDDijkstra::TDDijkstra(const TimeDependentGraph& graph) : graph_(graph) {}

EarliestArrivalResult TDDijkstra::query(NodeId source,
                                        NodeId target,
                                        Timestamp departure_time) const {
    const auto t_start = std::chrono::high_resolution_clock::now();

    EarliestArrivalResult res;
    res.departure_time = departure_time;

    const std::size_t n = graph_.num_nodes();
    if (source >= n || target >= n) {
        return res;
    }

    if (source == target) {
        res.found = true;
        res.arrival_time = departure_time;
        res.travel_time = 0.0;
        res.path = {source};
        return res;
    }

    std::vector<Timestamp> ea(n, INF_TIME);
    std::vector<NodeId> parent(n, INVALID_NODE);

    using QueueItem = std::pair<Timestamp, NodeId>;
    std::priority_queue<QueueItem, std::vector<QueueItem>, std::greater<QueueItem>> pq;

    ea[source] = departure_time;
    pq.emplace(departure_time, source);

    while (!pq.empty()) {
        const auto [curr_ea, u] = pq.top();
        pq.pop();

        if (curr_ea > ea[u]) {
            continue;
        }
        res.queue_pops++;

        // Label-setting: once target is popped, earliest arrival at target is final.
        if (u == target) {
            res.found = true;
            res.arrival_time = curr_ea;
            res.travel_time = curr_ea - departure_time;

            NodeId curr = target;
            while (curr != INVALID_NODE) {
                res.path.push_back(curr);
                if (curr == source) {
                    break;
                }
                curr = parent[curr];
            }
            std::reverse(res.path.begin(), res.path.end());
            break;
        }

        for (ArcId aid : graph_.out_arcs(u)) {
            const InputArc& arc = graph_.arc(aid);
            res.evaluated_ttfs++;
            const Timestamp next_ea = curr_ea + arc.profile.evaluate(curr_ea);
            if (next_ea < ea[arc.to]) {
                ea[arc.to] = next_ea;
                parent[arc.to] = u;
                pq.emplace(next_ea, arc.to);
            }
        }
    }

    const auto t_end = std::chrono::high_resolution_clock::now();
    res.execution_time_ms =
        std::chrono::duration<double, std::milli>(t_end - t_start).count();
    return res;
}

} // namespace catchup
