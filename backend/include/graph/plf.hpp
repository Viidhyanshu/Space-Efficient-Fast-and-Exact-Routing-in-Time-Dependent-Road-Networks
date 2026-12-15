#pragma once

#include "utils/types.hpp"
#include <cstddef>
#include <vector>

namespace catchup {

// Breakpoint (departure_time, travel_time) in a periodic piecewise linear function.
// 16 bytes in memory (2 x 64-bit IEEE-754 doubles), matching Section 3.3.1 (Fig. 10).
struct Breakpoint {
    Timestamp departure_time = 0.0;
    Duration travel_time = 0.0;
};

static_assert(sizeof(Breakpoint) == 16, "Breakpoint must be 16 bytes");

struct DominanceInterval {
    Timestamp start = 0.0;
    Timestamp end = 0.0;
    bool take_second = false;
};

struct MergeResult;
struct ApproximatedProfile;

// Periodic piecewise linear travel time function f : R -> R>0 (Section 2.1).
class TravelTimeProfile {
public:
    TravelTimeProfile() = default;
    explicit TravelTimeProfile(std::vector<Breakpoint> breakpoints,
                               Timestamp period = DEFAULT_PERIOD);

    // Construct a constant (time-independent) travel time function.
    static TravelTimeProfile constant(Duration travel_time,
                                      Timestamp period = DEFAULT_PERIOD);

    // Evaluate f(tau) via binary search + linear interpolation with periodic wrap-around.
    Duration evaluate(Timestamp tau) const;

    // Inverted arrival-time function: given arrival time alpha, return departure time tau
    // such that tau + f(tau) == alpha (used in Algorithm 6: Combine, Section 2.4.2).
    Timestamp departure_for_arrival(Timestamp arrival_time) const;

    // Check strict positivity (f(tau) > 0) and FIFO property across the entire period:
    // for all sigma <= tau, sigma + f(sigma) <= tau + f(tau) (Section 2.1).
    bool is_fifo() const;

    // Return a FIFO-compliant copy by clamping arrival times monotonically (including wrap-around).
    TravelTimeProfile enforce_fifo() const;

    // Link two travel time functions: (g o f)(tau) = f(tau) + g(tau + f(tau)) (Section 2.1).
    // Traverses first f (arc uv), then g (arc vw).
    static TravelTimeProfile link(const TravelTimeProfile& g, const TravelTimeProfile& f);

    // Merge two travel time functions: min(f, g) with exact dominance intervals (Section 2.1).
    static MergeResult merge(const TravelTimeProfile& f, const TravelTimeProfile& g);

    // Returns true iff a(tau) <= b(tau) for all tau in [0, period) (Section 2.3 pruning).
    static bool dominates(const TravelTimeProfile& a, const TravelTimeProfile& b);

    // Extract unwrapped breakpoints covering [t_start, t_end] (inclusive endpoints).
    std::vector<Breakpoint> slice_interval(Timestamp t_start, Timestamp t_end) const;

    // Interval-restricted link: links f_seg (on [t_start, t_end]) with g_seg
    // (covering arrival times of f_seg), writing breakpoints on [t_start, t_end] into `out`.
    static void link_segments(const std::vector<Breakpoint>& g_seg,
                              const std::vector<Breakpoint>& f_seg,
                              std::vector<Breakpoint>& out);

    // Interval-restricted merge: merges f_seg and g_seg (both covering [t_start, t_end]),
    // writing breakpoints on [t_start, t_end] into `out` and optional dominance intervals.
    static void merge_segments(const std::vector<Breakpoint>& f_seg,
                               const std::vector<Breakpoint>& g_seg,
                               std::vector<Breakpoint>& out,
                               std::vector<DominanceInterval>* out_intervals = nullptr);

    // Douglas-Peucker approximation into tightened lower and upper bound PLFs (Section 2.3).
    ApproximatedProfile approximate_bounds(Duration epsilon = DEFAULT_APPROX_EPSILON) const;

    // Complexity |f| = number of breakpoints (Section 2.1).
    size_t complexity() const { return breakpoints_.size(); }
    bool empty() const { return breakpoints_.empty(); }
    bool is_constant() const { return breakpoints_.size() <= 1; }

    Duration min_travel_time() const { return min_tt_; }
    Duration max_travel_time() const { return max_tt_; }
    Timestamp period() const { return period_; }
    const std::vector<Breakpoint>& breakpoints() const { return breakpoints_; }

private:
    std::vector<Breakpoint> breakpoints_;
    Timestamp period_ = DEFAULT_PERIOD;
    Duration min_tt_ = 0.0;
    Duration max_tt_ = 0.0;

    void normalize_and_compute_bounds();
};

struct MergeResult {
    TravelTimeProfile merged;
    std::vector<DominanceInterval> intervals;
};

struct ApproximatedProfile {
    TravelTimeProfile lower_bound;
    TravelTimeProfile upper_bound;
};

} // namespace catchup
