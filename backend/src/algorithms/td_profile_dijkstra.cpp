#include "algorithms/td_profile_dijkstra.hpp"

#include <chrono>
#include <functional>
#include <queue>
#include <utility>
#include <vector>

namespace catchup {

TDProfileDijkstra::TDProfileDijkstra(const TimeDependentGraph& graph) : graph_(graph) {}

ProfileQueryResult TDProfileDijkstra::query(NodeId source, NodeId target) const {
    const auto t_start = std::chrono::high_resolution_clock::now();

    ProfileQueryResult res;
    const std::size_t n = graph_.num_nodes();
    if (source >= n || target >= n) {
        return res;
    }

    if (source == target) {
        res.found = true;
        res.travel_time_profile = TravelTimeProfile::constant(0.0);
        return res;
    }

    std::vector<TravelTimeProfile> labels(n);
    std::vector<bool> has_label(n, false);
    std::vector<Duration> min_key(n, INF_TIME);

    using QueueItem = std::pair<Duration, NodeId>;
    std::priority_queue<QueueItem, std::vector<QueueItem>, std::greater<QueueItem>> pq;

    has_label[source] = true;
    min_key[source] = 0.0;
    pq.emplace(0.0, source);

    while (!pq.empty()) {
        const auto [key, u] = pq.top();
        pq.pop();

        // Terminate once minimum queue key exceeds max_tau f_t(tau) (Section 2.1).
        if (has_label[target] && key > labels[target].max_travel_time() + EPS) {
            break;
        }
        if (key > min_key[u] + EPS) {
            continue;
        }

        for (ArcId aid : graph_.out_arcs(u)) {
            const InputArc& arc = graph_.arc(aid);
            const NodeId v = arc.to;

            TravelTimeProfile candidate =
                (u == source) ? arc.profile : TravelTimeProfile::link(arc.profile, labels[u]);

            if (!has_label[v]) {
                labels[v] = std::move(candidate);
                has_label[v] = true;
                min_key[v] = labels[v].min_travel_time();
                pq.emplace(min_key[v], v);
            } else if (candidate.min_travel_time() <= labels[v].max_travel_time() + EPS) {
                if (!TravelTimeProfile::dominates(labels[v], candidate)) {
                    labels[v] = TravelTimeProfile::merge(labels[v], candidate).merged;
                    min_key[v] = labels[v].min_travel_time();
                    pq.emplace(min_key[v], v);
                }
            }
        }
    }

    if (has_label[target]) {
        res.found = true;
        res.travel_time_profile = std::move(labels[target]);
    }

    const auto t_end = std::chrono::high_resolution_clock::now();
    res.total_time_ms =
        std::chrono::duration<double, std::milli>(t_end - t_start).count();
    return res;
}

} // namespace catchup
