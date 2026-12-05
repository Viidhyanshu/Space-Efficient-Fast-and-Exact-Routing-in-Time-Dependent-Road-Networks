#pragma once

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

} // namespace catchup
