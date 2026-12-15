#include "graph/plf.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace catchup {

namespace {

Timestamp wrap_time(Timestamp t, Timestamp period) {
    if (period <= 0.0) {
        throw std::invalid_argument("TravelTimeProfile period must be positive");
    }
    Timestamp norm = std::fmod(t, period);
    if (norm < 0.0) {
        norm += period;
    }
    // Guard against -0.0 or floating-point rounding hitting period exactly
    if (norm >= period) {
        norm -= period;
    }
    return norm;
}

Duration interpolate(Timestamp t, Timestamp t1, Duration y1, Timestamp t2, Duration y2) {
    const Timestamp dt = t2 - t1;
    if (dt <= EPS) {
        return y1;
    }
    const double ratio = (t - t1) / dt;
    return y1 + ratio * (y2 - y1);
}

std::vector<Breakpoint> unroll_over_period(const TravelTimeProfile& prof) {
    const Timestamp P = prof.period();
    const auto& bps = prof.breakpoints();
    std::vector<Breakpoint> out;
    if (bps.empty()) {
        return out;
    }
    out.reserve(bps.size() + 2);
    if (bps.front().departure_time > EPS) {
        out.push_back(Breakpoint{0.0, prof.evaluate(0.0)});
    }
    for (const auto& bp : bps) {
        out.push_back(bp);
    }
    out.push_back(Breakpoint{P, out.front().travel_time});
    return out;
}

void compact_collinear(std::vector<Breakpoint>& pts) {
    if (pts.size() < 3) return;
    std::vector<Breakpoint> compact;
    compact.reserve(pts.size());
    for (const auto& bp : pts) {
        while (compact.size() >= 2) {
            const auto& p0 = compact[compact.size() - 2];
            const auto& p1 = compact[compact.size() - 1];
            const Duration interp =
                interpolate(p1.departure_time, p0.departure_time, p0.travel_time,
                            bp.departure_time, bp.travel_time);
            if (std::abs(interp - p1.travel_time) <= 1e-7) {
                compact.pop_back();
            } else {
                break;
            }
        }
        compact.push_back(bp);
    }
    pts = std::move(compact);
}

} // namespace

TravelTimeProfile::TravelTimeProfile(std::vector<Breakpoint> breakpoints, Timestamp period)
    : breakpoints_(std::move(breakpoints)), period_(period) {
    if (period_ <= 0.0) {
        throw std::invalid_argument("TravelTimeProfile period must be positive");
    }
    normalize_and_compute_bounds();
}

TravelTimeProfile TravelTimeProfile::constant(Duration travel_time, Timestamp period) {
    return TravelTimeProfile({Breakpoint{0.0, travel_time}}, period);
}

void TravelTimeProfile::normalize_and_compute_bounds() {
    if (breakpoints_.empty()) {
        min_tt_ = INF_TIME;
        max_tt_ = INF_TIME;
        return;
    }

    // Wrap all departure times into [0, period_)
    for (auto& bp : breakpoints_) {
        bp.departure_time = wrap_time(bp.departure_time, period_);
    }

    std::sort(breakpoints_.begin(), breakpoints_.end(),
              [](const Breakpoint& a, const Breakpoint& b) {
                  return a.departure_time < b.departure_time;
              });

    // Deduplicate identical timestamps (keep last defined value if duplicate)
    std::vector<Breakpoint> deduped;
    deduped.reserve(breakpoints_.size());
    for (const auto& bp : breakpoints_) {
        if (!deduped.empty() &&
            std::abs(bp.departure_time - deduped.back().departure_time) <= EPS) {
            deduped.back().travel_time = bp.travel_time;
        } else {
            deduped.push_back(bp);
        }
    }
    breakpoints_ = std::move(deduped);

    min_tt_ = breakpoints_.front().travel_time;
    max_tt_ = breakpoints_.front().travel_time;
    for (const auto& bp : breakpoints_) {
        min_tt_ = std::min(min_tt_, bp.travel_time);
        max_tt_ = std::max(max_tt_, bp.travel_time);
    }
}

Duration TravelTimeProfile::evaluate(Timestamp tau) const {
    if (breakpoints_.empty()) {
        return INF_TIME;
    }
    if (breakpoints_.size() == 1) {
        return breakpoints_.front().travel_time;
    }

    const Timestamp norm_t = wrap_time(tau, period_);

    // Binary search for the first breakpoint strictly after norm_t
    auto it = std::upper_bound(
        breakpoints_.begin(), breakpoints_.end(), norm_t,
        [](Timestamp val, const Breakpoint& bp) { return val < bp.departure_time; });

    if (it == breakpoints_.begin()) {
        // Wrap around from last breakpoint of previous period to first breakpoint
        const auto& p1 = breakpoints_.back();
        const auto& p2 = breakpoints_.front();
        return interpolate(norm_t, p1.departure_time - period_, p1.travel_time,
                           p2.departure_time, p2.travel_time);
    }
    if (it == breakpoints_.end()) {
        // Wrap around from last breakpoint to first breakpoint of next period
        const auto& p1 = breakpoints_.back();
        const auto& p2 = breakpoints_.front();
        return interpolate(norm_t, p1.departure_time, p1.travel_time,
                           p2.departure_time + period_, p2.travel_time);
    }

    const auto& p1 = *(it - 1);
    const auto& p2 = *it;
    return interpolate(norm_t, p1.departure_time, p1.travel_time,
                       p2.departure_time, p2.travel_time);
}

Timestamp TravelTimeProfile::departure_for_arrival(Timestamp arrival_time) const {
    if (breakpoints_.empty()) {
        return INF_TIME;
    }
    if (breakpoints_.size() == 1) {
        return arrival_time - breakpoints_.front().travel_time;
    }

    const auto f_unrolled = unroll_over_period(*this);
    const Timestamp a0 = f_unrolled.front().departure_time + f_unrolled.front().travel_time;

    // Shift arrival_time by integer multiples of period_ into [a0, a0 + period_)
    const double k = std::floor((arrival_time - a0) / period_);
    Timestamp norm_arr = arrival_time - k * period_;
    if (norm_arr < a0 - EPS) {
        norm_arr += period_;
    }

    // Binary search for segment [i, i+1] whose arrival interval brackets norm_arr
    size_t lo = 0;
    size_t hi = f_unrolled.size() - 2;
    while (lo < hi) {
        const size_t mid = lo + (hi - lo) / 2;
        const Timestamp a_mid_end =
            f_unrolled[mid + 1].departure_time + f_unrolled[mid + 1].travel_time;
        if (a_mid_end + EPS < norm_arr) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }

    const Timestamp t1 = f_unrolled[lo].departure_time;
    const Timestamp a1 = t1 + f_unrolled[lo].travel_time;
    const Timestamp t2 = f_unrolled[lo + 1].departure_time;
    const Timestamp a2 = t2 + f_unrolled[lo + 1].travel_time;

    Timestamp norm_dep = t1;
    if (a2 - a1 > EPS) {
        const double ratio = std::clamp((norm_arr - a1) / (a2 - a1), 0.0, 1.0);
        norm_dep = t1 + ratio * (t2 - t1);
    }

    return norm_dep + k * period_;
}

bool TravelTimeProfile::is_fifo() const {
    if (breakpoints_.empty()) {
        return false;
    }
    for (const auto& bp : breakpoints_) {
        if (bp.travel_time <= 0.0) {
            return false;
        }
    }
    if (breakpoints_.size() == 1) {
        return true;
    }

    const size_t n = breakpoints_.size();
    for (size_t i = 0; i + 1 < n; ++i) {
        const Timestamp arr_curr = breakpoints_[i].departure_time + breakpoints_[i].travel_time;
        const Timestamp arr_next =
            breakpoints_[i + 1].departure_time + breakpoints_[i + 1].travel_time;
        if (arr_next + EPS < arr_curr) {
            return false;
        }
    }

    // Check periodic wrap-around segment [n-1 -> 0 + period_]
    const Timestamp arr_last = breakpoints_.back().departure_time + breakpoints_.back().travel_time;
    const Timestamp arr_wrap =
        (breakpoints_.front().departure_time + period_) + breakpoints_.front().travel_time;
    return arr_wrap + EPS >= arr_last;
}

TravelTimeProfile TravelTimeProfile::enforce_fifo() const {
    if (breakpoints_.empty()) {
        return *this;
    }

    std::vector<Breakpoint> pts = breakpoints_;
    for (auto& bp : pts) {
        if (bp.travel_time <= EPS) {
            bp.travel_time = EPS;
        }
    }

    const size_t n = pts.size();
    if (n > 1) {
        // At most two passes around the periodic cycle suffice to propagate arrival-time monotonicity.
        for (int pass = 0; pass < 2; ++pass) {
            bool changed = false;
            for (size_t i = 0; i + 1 < n; ++i) {
                const Timestamp arr_curr = pts[i].departure_time + pts[i].travel_time;
                const Timestamp arr_next = pts[i + 1].departure_time + pts[i + 1].travel_time;
                if (arr_next < arr_curr) {
                    pts[i + 1].travel_time = arr_curr - pts[i + 1].departure_time;
                    changed = true;
                }
            }
            const Timestamp arr_last = pts.back().departure_time + pts.back().travel_time;
            const Timestamp arr_wrap = (pts.front().departure_time + period_) + pts.front().travel_time;
            if (arr_wrap < arr_last) {
                pts.front().travel_time = arr_last - (pts.front().departure_time + period_);
                changed = true;
            }
            if (!changed) {
                break;
            }
        }
    }

    return TravelTimeProfile(std::move(pts), period_);
}

TravelTimeProfile TravelTimeProfile::link(const TravelTimeProfile& g, const TravelTimeProfile& f) {
    if (f.empty() || g.empty()) {
        return TravelTimeProfile({}, f.period());
    }
    const Timestamp P = f.period();

    // Fast path 1: g is constant
    if (g.is_constant()) {
        const Duration c = g.breakpoints().front().travel_time;
        std::vector<Breakpoint> pts = f.breakpoints();
        for (auto& bp : pts) {
            bp.travel_time += c;
        }
        return TravelTimeProfile(std::move(pts), P);
    }

    // Fast path 2: f is constant -> h(tau) = c + g(tau + c)
    if (f.is_constant()) {
        const Duration c = f.breakpoints().front().travel_time;
        std::vector<Breakpoint> pts;
        pts.reserve(g.complexity());
        for (const auto& bp : g.breakpoints()) {
            pts.push_back(Breakpoint{bp.departure_time - c, c + bp.travel_time});
        }
        return TravelTimeProfile(std::move(pts), P);
    }

    // Build unwrapped breakpoints of f covering [0, P]
    std::vector<Breakpoint> f_unrolled;
    f_unrolled.reserve(f.complexity() + 2);
    const auto& f_bps = f.breakpoints();
    if (f_bps.front().departure_time > EPS) {
        f_unrolled.push_back(Breakpoint{0.0, f.evaluate(0.0)});
    }
    for (const auto& bp : f_bps) {
        f_unrolled.push_back(bp);
    }
    f_unrolled.push_back(Breakpoint{P, f_unrolled.front().travel_time});

    // Build unwrapped breakpoints of g covering [a(0), a(0) + P]
    const auto& g_bps = g.breakpoints();
    const Timestamp a_start = f_unrolled.front().departure_time + f_unrolled.front().travel_time;
    const Timestamp a_end = a_start + P;

    const long long k_start = static_cast<long long>(std::floor(a_start / P)) - 1;
    std::vector<Breakpoint> g_unrolled;
    for (long long k = k_start; ; ++k) {
        bool past_end = false;
        for (const auto& bp : g_bps) {
            const Timestamp t = bp.departure_time + static_cast<double>(k) * P;
            g_unrolled.push_back(Breakpoint{t, bp.travel_time});
            if (t > a_end + EPS) {
                past_end = true;
            }
        }
        if (past_end) {
            break;
        }
    }

    // Coordinated linear sweep over f_unrolled segments and g_unrolled breakpoints
    std::vector<Breakpoint> result;
    link_segments(g_unrolled, f_unrolled, result);
    if (result.size() > 1 && std::abs(result.back().departure_time - P) <= EPS) {
        result.pop_back();
    }
    return TravelTimeProfile(std::move(result), P);
}

std::vector<Breakpoint> TravelTimeProfile::slice_interval(Timestamp t_start, Timestamp t_end) const {
    std::vector<Breakpoint> seg;
    if (breakpoints_.empty() || t_end < t_start - EPS) {
        return seg;
    }
    if (t_end <= t_start + EPS) {
        seg.push_back(Breakpoint{t_start, evaluate(t_start)});
        return seg;
    }

    seg.push_back(Breakpoint{t_start, evaluate(t_start)});
    const Timestamp P = period_;
    const long long k_start = static_cast<long long>(std::floor(t_start / P));
    const long long k_end = static_cast<long long>(std::floor(t_end / P));
    for (long long k = k_start; k <= k_end; ++k) {
        const double offset = static_cast<double>(k) * P;
        for (const auto& bp : breakpoints_) {
            const Timestamp t = bp.departure_time + offset;
            if (t > t_start + EPS && t < t_end - EPS) {
                seg.push_back(Breakpoint{t, bp.travel_time});
            }
        }
    }
    seg.push_back(Breakpoint{t_end, evaluate(t_end)});
    return seg;
}

void TravelTimeProfile::link_segments(const std::vector<Breakpoint>& g_seg,
                                      const std::vector<Breakpoint>& f_seg,
                                      std::vector<Breakpoint>& out) {
    out.clear();
    if (f_seg.empty() || g_seg.empty()) return;

    out.reserve(f_seg.size() + g_seg.size());
    const Timestamp a_start = f_seg.front().departure_time + f_seg.front().travel_time;

    size_t j = 0;
    while (j + 1 < g_seg.size() && g_seg[j + 1].departure_time <= a_start + EPS) {
        ++j;
    }

    auto eval_g_at = [&](Timestamp a, size_t& idx) -> Duration {
        while (idx + 1 < g_seg.size() && g_seg[idx + 1].departure_time <= a + EPS) {
            ++idx;
        }
        if (idx + 1 >= g_seg.size()) {
            return g_seg.back().travel_time;
        }
        if (a <= g_seg[idx].departure_time + EPS) {
            return g_seg[idx].travel_time;
        }
        return interpolate(a, g_seg[idx].departure_time, g_seg[idx].travel_time,
                           g_seg[idx + 1].departure_time, g_seg[idx + 1].travel_time);
    };

    for (size_t i = 0; i + 1 < f_seg.size(); ++i) {
        const Timestamp t1 = f_seg[i].departure_time;
        const Duration y1 = f_seg[i].travel_time;
        const Timestamp a1 = t1 + y1;

        const Timestamp t2 = f_seg[i + 1].departure_time;
        const Duration y2 = f_seg[i + 1].travel_time;
        const Timestamp a2 = t2 + y2;

        out.push_back(Breakpoint{t1, y1 + eval_g_at(a1, j)});

        if (a2 > a1 + EPS) {
            size_t k = j + 1;
            while (k < g_seg.size() && g_seg[k].departure_time < a2 - EPS) {
                const Timestamp s = g_seg[k].departure_time;
                if (s > a1 + EPS) {
                    const double alpha = (s - a1) / (a2 - a1);
                    const Timestamp tau_star = t1 + alpha * (t2 - t1);
                    const Duration f_star = y1 + alpha * (y2 - y1);
                    out.push_back(Breakpoint{tau_star, f_star + g_seg[k].travel_time});
                }
                ++k;
            }
        }
    }

    // Emit final endpoint of f_seg
    const Timestamp t_last = f_seg.back().departure_time;
    const Duration y_last = f_seg.back().travel_time;
    out.push_back(Breakpoint{t_last, y_last + eval_g_at(t_last + y_last, j)});

    compact_collinear(out);
}

MergeResult TravelTimeProfile::merge(const TravelTimeProfile& f,
                                     const TravelTimeProfile& g) {
    const Timestamp P = f.empty() ? g.period() : f.period();
    if (f.empty()) {
        return {g, {DominanceInterval{0.0, P, true}}};
    }
    if (g.empty()) {
        return {f, {DominanceInterval{0.0, P, false}}};
    }

    // Fast bound checks before sweeping
    if (f.max_travel_time() <= g.min_travel_time() + EPS) {
        return {f, {DominanceInterval{0.0, P, false}}};
    }
    if (g.max_travel_time() + EPS < f.min_travel_time()) {
        return {g, {DominanceInterval{0.0, P, true}}};
    }

    const auto f_unrolled = unroll_over_period(f);
    const auto g_unrolled = unroll_over_period(g);

    std::vector<Breakpoint> merged_pts;
    std::vector<DominanceInterval> intervals;
    merge_segments(f_unrolled, g_unrolled, merged_pts, &intervals);
    if (merged_pts.size() > 1 && std::abs(merged_pts.back().departure_time - P) <= EPS) {
        merged_pts.pop_back();
    }
    return {TravelTimeProfile(std::move(merged_pts), P), std::move(intervals)};
}

void TravelTimeProfile::merge_segments(const std::vector<Breakpoint>& f_seg,
                                       const std::vector<Breakpoint>& g_seg,
                                       std::vector<Breakpoint>& out,
                                       std::vector<DominanceInterval>* out_intervals) {
    out.clear();
    if (out_intervals) out_intervals->clear();
    if (f_seg.empty()) {
        out = g_seg;
        if (out_intervals && g_seg.size() >= 2) {
            out_intervals->push_back(DominanceInterval{
                g_seg.front().departure_time, g_seg.back().departure_time, true});
        }
        return;
    }
    if (g_seg.empty()) {
        out = f_seg;
        if (out_intervals && f_seg.size() >= 2) {
            out_intervals->push_back(DominanceInterval{
                f_seg.front().departure_time, f_seg.back().departure_time, false});
        }
        return;
    }
    if (f_seg.size() == 1 && g_seg.size() == 1) {
        const bool take_g = g_seg[0].travel_time < f_seg[0].travel_time - EPS;
        out.push_back(Breakpoint{f_seg[0].departure_time,
                                 std::min(f_seg[0].travel_time, g_seg[0].travel_time)});
        (void)take_g;
        return;
    }

    out.reserve(f_seg.size() + g_seg.size());

    auto push_interval = [&](Timestamp a, Timestamp b, bool take_second) {
        if (!out_intervals || b - a <= EPS) return;
        if (!out_intervals->empty() && out_intervals->back().take_second == take_second &&
            std::abs(out_intervals->back().end - a) <= EPS) {
            out_intervals->back().end = b;
        } else {
            out_intervals->push_back(DominanceInterval{a, b, take_second});
        }
    };

    size_t i = 0;
    size_t j = 0;
    Timestamp t = std::max(f_seg.front().departure_time, g_seg.front().departure_time);

    while (i + 1 < f_seg.size() && f_seg[i + 1].departure_time <= t + EPS) ++i;
    while (j + 1 < g_seg.size() && g_seg[j + 1].departure_time <= t + EPS) ++j;

    while (i + 1 < f_seg.size() && j + 1 < g_seg.size()) {
        const Timestamp t_next =
            std::min(f_seg[i + 1].departure_time, g_seg[j + 1].departure_time);

        if (t_next - t > EPS) {
            const Duration f0 = interpolate(t, f_seg[i].departure_time, f_seg[i].travel_time,
                                            f_seg[i + 1].departure_time, f_seg[i + 1].travel_time);
            const Duration f1 = interpolate(t_next, f_seg[i].departure_time, f_seg[i].travel_time,
                                            f_seg[i + 1].departure_time, f_seg[i + 1].travel_time);
            const Duration g0 = interpolate(t, g_seg[j].departure_time, g_seg[j].travel_time,
                                            g_seg[j + 1].departure_time, g_seg[j + 1].travel_time);
            const Duration g1 = interpolate(t_next, g_seg[j].departure_time, g_seg[j].travel_time,
                                            g_seg[j + 1].departure_time, g_seg[j + 1].travel_time);

            const double d0 = f0 - g0;
            const double d1 = f1 - g1;

            if ((d0 > EPS && d1 < -EPS) || (d0 < -EPS && d1 > EPS)) {
                const double alpha = d0 / (d0 - d1);
                const Timestamp t_cross = t + alpha * (t_next - t);
                const Duration y_cross = f0 + alpha * (f1 - f0);

                out.push_back(Breakpoint{t, std::min(f0, g0)});
                push_interval(t, t_cross, g0 < f0 - EPS);

                out.push_back(Breakpoint{t_cross, y_cross});
                push_interval(t_cross, t_next, g1 < f1 - EPS);
            } else {
                const Duration f_mid = 0.5 * (f0 + f1);
                const Duration g_mid = 0.5 * (g0 + g1);
                out.push_back(Breakpoint{t, std::min(f0, g0)});
                push_interval(t, t_next, g_mid < f_mid - EPS);
            }
        }

        t = t_next;
        if (f_seg[i + 1].departure_time <= t + EPS) ++i;
        if (g_seg[j + 1].departure_time <= t + EPS) ++j;
    }

    const Duration f_end = f_seg.back().travel_time;
    const Duration g_end = g_seg.back().travel_time;
    out.push_back(Breakpoint{t, std::min(f_end, g_end)});

    compact_collinear(out);
}

bool TravelTimeProfile::dominates(const TravelTimeProfile& a, const TravelTimeProfile& b) {
    if (a.empty()) return false;
    if (b.empty()) return true;
    if (a.max_travel_time() <= b.min_travel_time() + EPS) return true;
    if (a.min_travel_time() > b.max_travel_time() + EPS) return false;

    const auto a_unrolled = unroll_over_period(a);
    const auto b_unrolled = unroll_over_period(b);

    size_t i = 0;
    size_t j = 0;
    Timestamp t = 0.0;
    while (i + 1 < a_unrolled.size() && j + 1 < b_unrolled.size()) {
        const Timestamp t_next =
            std::min(a_unrolled[i + 1].departure_time, b_unrolled[j + 1].departure_time);
        const Duration a0 = interpolate(t, a_unrolled[i].departure_time, a_unrolled[i].travel_time,
                                        a_unrolled[i + 1].departure_time, a_unrolled[i + 1].travel_time);
        const Duration b0 = interpolate(t, b_unrolled[j].departure_time, b_unrolled[j].travel_time,
                                        b_unrolled[j + 1].departure_time, b_unrolled[j + 1].travel_time);
        if (a0 > b0 + EPS) return false;

        t = t_next;
        if (a_unrolled[i + 1].departure_time <= t + EPS) ++i;
        if (b_unrolled[j + 1].departure_time <= t + EPS) ++j;
    }
    return true;
}

namespace {

void douglas_peucker_recursive(const std::vector<Breakpoint>& pts,
                               size_t start_idx,
                               size_t end_idx,
                               Duration tol,
                               std::vector<bool>& keep) {
    if (end_idx <= start_idx + 1) {
        return;
    }

    const Timestamp t1 = pts[start_idx].departure_time;
    const Duration y1 = pts[start_idx].travel_time;
    const Timestamp t2 = pts[end_idx].departure_time;
    const Duration y2 = pts[end_idx].travel_time;

    Duration max_err = -1.0;
    size_t max_idx = start_idx;

    for (size_t i = start_idx + 1; i < end_idx; ++i) {
        const Duration approx_y = interpolate(pts[i].departure_time, t1, y1, t2, y2);
        const Duration err = std::abs(pts[i].travel_time - approx_y);
        if (err > max_err) {
            max_err = err;
            max_idx = i;
        }
    }

    if (max_err > tol) {
        keep[max_idx] = true;
        douglas_peucker_recursive(pts, start_idx, max_idx, tol, keep);
        douglas_peucker_recursive(pts, max_idx, end_idx, tol, keep);
    }
}

} // namespace

ApproximatedProfile TravelTimeProfile::approximate_bounds(Duration epsilon) const {
    if (breakpoints_.size() <= 2 || epsilon <= 0.0) {
        return {*this, *this};
    }

    const auto orig = unroll_over_period(*this);
    const size_t m = orig.size();

    // Use tol = epsilon / 2 so shifting by +/- epsilon / 2 yields total spread <= epsilon
    const Duration half_eps = 0.5 * epsilon;
    std::vector<bool> keep(m, false);
    keep.front() = true;
    keep.back() = true;
    douglas_peucker_recursive(orig, 0, m - 1, half_eps, keep);

    std::vector<size_t> approx_indices;
    approx_indices.reserve(m);
    for (size_t i = 0; i < m; ++i) {
        if (keep[i]) {
            approx_indices.push_back(i);
        }
    }

    const size_t k = approx_indices.size();
    std::vector<Breakpoint> lb_pts;
    std::vector<Breakpoint> ub_pts;
    lb_pts.reserve(k);
    ub_pts.reserve(k);

    for (size_t idx : approx_indices) {
        lb_pts.push_back(Breakpoint{
            orig[idx].departure_time,
            std::max(EPS, orig[idx].travel_time - half_eps),
        });
        ub_pts.push_back(Breakpoint{
            orig[idx].departure_time,
            orig[idx].travel_time + half_eps,
        });
    }

    // Tighten each approximated breakpoint back towards orig by the smaller adjacent segment error
    auto min_lb_gap_on_segment = [&](size_t seg) -> Duration {
        const size_t i0 = approx_indices[seg];
        const size_t i1 = approx_indices[seg + 1];
        Duration min_gap = INF_TIME;
        for (size_t i = i0; i <= i1; ++i) {
            const Duration lb_val = interpolate(
                orig[i].departure_time, lb_pts[seg].departure_time, lb_pts[seg].travel_time,
                lb_pts[seg + 1].departure_time, lb_pts[seg + 1].travel_time);
            min_gap = std::min(min_gap, orig[i].travel_time - lb_val);
        }
        return std::max(0.0, min_gap);
    };

    auto min_ub_gap_on_segment = [&](size_t seg) -> Duration {
        const size_t i0 = approx_indices[seg];
        const size_t i1 = approx_indices[seg + 1];
        Duration min_gap = INF_TIME;
        for (size_t i = i0; i <= i1; ++i) {
            const Duration ub_val = interpolate(
                orig[i].departure_time, ub_pts[seg].departure_time, ub_pts[seg].travel_time,
                ub_pts[seg + 1].departure_time, ub_pts[seg + 1].travel_time);
            min_gap = std::min(min_gap, ub_val - orig[i].travel_time);
        }
        return std::max(0.0, min_gap);
    };

    for (size_t s = 1; s + 1 < k; ++s) {
        const Duration move_lb = std::min(min_lb_gap_on_segment(s - 1), min_lb_gap_on_segment(s));
        lb_pts[s].travel_time += move_lb;

        const Duration move_ub = std::min(min_ub_gap_on_segment(s - 1), min_ub_gap_on_segment(s));
        ub_pts[s].travel_time = std::max(EPS, ub_pts[s].travel_time - move_ub);
    }

    // Drop the duplicate endpoint at P before constructing periodic TravelTimeProfiles
    lb_pts.pop_back();
    ub_pts.pop_back();

    return {
        TravelTimeProfile(std::move(lb_pts), period_),
        TravelTimeProfile(std::move(ub_pts), period_),
    };
}

} // namespace catchup
