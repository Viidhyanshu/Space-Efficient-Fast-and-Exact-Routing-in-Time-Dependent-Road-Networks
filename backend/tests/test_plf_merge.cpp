#include "graph/plf.hpp"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <iostream>

using namespace catchup;

namespace {

bool approx_eq(double a, double b, double tol = 1e-5) {
    return std::abs(a - b) <= tol;
}

} // namespace

int main() {
    // 1. Crossing functions like Fig. 2b / Fig. 3
    // f: 100s at 00:00, spikes to 300s at 08:00, back to 100s at 16:00
    TravelTimeProfile f({
        {0.0, 100.0},
        {28800.0, 300.0},
        {57600.0, 100.0},
    });

    // g: constant 180s (highway bypass)
    TravelTimeProfile g = TravelTimeProfile::constant(180.0);

    auto res = TravelTimeProfile::merge(f, g);
    assert(res.merged.is_fifo());

    // Verify min(f, g) across 24h every 10s
    for (Timestamp tau = 0.0; tau < DEFAULT_PERIOD; tau += 10.0) {
        const Duration expected = std::min(f.evaluate(tau), g.evaluate(tau));
        assert(approx_eq(res.merged.evaluate(tau), expected));
    }

    // Verify dominance intervals:
    // f = 100 + 200*(t/28800) hits 180 at t = 0.4 * 28800 = 11520s (03:12)
    // f = 300 - 200*((t-28800)/28800) hits 180 at t = 28800 + 0.6 * 28800 = 46080s (12:48)
    // So g < f on (11520, 46080), and f <= g on [0, 11520) and [46080, 86400)
    assert(res.intervals.size() == 3);
    assert(!res.intervals[0].take_second);
    assert(approx_eq(res.intervals[0].start, 0.0));
    assert(approx_eq(res.intervals[0].end, 11520.0));

    assert(res.intervals[1].take_second);
    assert(approx_eq(res.intervals[1].start, 11520.0));
    assert(approx_eq(res.intervals[1].end, 46080.0));

    assert(!res.intervals[2].take_second);
    assert(approx_eq(res.intervals[2].start, 46080.0));
    assert(approx_eq(res.intervals[2].end, 86400.0));

    // 2. Dominance check
    auto faster = TravelTimeProfile::constant(90.0);
    assert(TravelTimeProfile::dominates(faster, f));
    assert(!TravelTimeProfile::dominates(f, faster));
    assert(TravelTimeProfile::dominates(res.merged, f));
    assert(TravelTimeProfile::dominates(res.merged, g));

    // 3. Interval-sliced merge over [10000, 50000]
    const Timestamp t0 = 10000.0;
    const Timestamp t1 = 50000.0;
    auto f_seg = f.slice_interval(t0, t1);
    auto g_seg = g.slice_interval(t0, t1);
    std::vector<Breakpoint> merged_seg;
    std::vector<DominanceInterval> seg_ivs;
    TravelTimeProfile::merge_segments(f_seg, g_seg, merged_seg, &seg_ivs);
    assert(!merged_seg.empty());
    assert(approx_eq(merged_seg.front().departure_time, t0));
    assert(approx_eq(merged_seg.back().departure_time, t1));
    assert(seg_ivs.size() == 3);
    assert(approx_eq(seg_ivs[0].start, t0) && approx_eq(seg_ivs[0].end, 11520.0) && !seg_ivs[0].take_second);
    assert(approx_eq(seg_ivs[1].start, 11520.0) && approx_eq(seg_ivs[1].end, 46080.0) && seg_ivs[1].take_second);
    assert(approx_eq(seg_ivs[2].start, 46080.0) && approx_eq(seg_ivs[2].end, t1) && !seg_ivs[2].take_second);

    std::cout << "test_plf_merge passed!\n";
    return 0;
}
