#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>

namespace catchup {

using NodeId = uint32_t;
using ArcId = uint32_t;
using Timestamp = double;
using Duration = double;

inline constexpr NodeId INVALID_NODE = std::numeric_limits<NodeId>::max();
inline constexpr ArcId INVALID_ARC = std::numeric_limits<ArcId>::max();
inline constexpr Duration INF_TIME = std::numeric_limits<Duration>::infinity();

// Default 24-hour periodic time horizon T = [0, 86400) seconds (Section 2.1 / 2.4.2)
inline constexpr Timestamp DEFAULT_PERIOD = 86400.0;

// Numerical tolerance for piecewise linear sweep comparisons
inline constexpr double EPS = 1e-9;

// Default customization approximation parameters from Section 3.3.1:
// threshold beta = 1000 breakpoints, max error epsilon = 1.0 s
inline constexpr std::size_t DEFAULT_APPROX_THRESHOLD_BETA = 1000;
inline constexpr Duration DEFAULT_APPROX_EPSILON = 1.0;

} // namespace catchup
