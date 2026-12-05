#pragma once

#include "graph/plf.hpp"
#include "utils/types.hpp"
#include <cstddef>
#include <vector>

namespace catchup {

// Shared result structure for earliest-arrival queries (Section 2.1, 2.4.1, Table 3).
struct EarliestArrivalResult {
    bool found = false;
    Timestamp departure_time = 0.0;
    Timestamp arrival_time = INF_TIME;
    Duration travel_time = INF_TIME;
    std::vector<NodeId> path;
    std::size_t queue_pops = 0;
    std::size_t evaluated_ttfs = 0;
    double execution_time_ms = 0.0;
};

// Path with its validity interval [start_time, end_time) from Algorithm 6: UnpackPaths.
struct PathWithValidity {
    std::vector<NodeId> path;
    Timestamp start_time = 0.0;
    Timestamp end_time = DEFAULT_PERIOD;
};

// Shared result structure for 24h profile queries (Section 2.1, 2.4.2, Table 4).
struct ProfileQueryResult {
    bool found = false;
    TravelTimeProfile travel_time_profile;
    std::vector<PathWithValidity> path_switches;
    std::size_t distinct_paths = 0;
    double corridor_time_ms = 0.0;
    double reconstruct_time_ms = 0.0;
    double contract_time_ms = 0.0;
    double extract_time_ms = 0.0;
    double total_time_ms = 0.0;
};

} // namespace catchup
