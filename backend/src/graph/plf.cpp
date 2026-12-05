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
    result.reserve(f_unrolled.size() + g_unrolled.size());

    size_t j = 0;
    while (j + 1 < g_unrolled.size() && g_unrolled[j + 1].departure_time <= a_start + EPS) {
        ++j;
    }

    auto eval_g_at = [&](Timestamp a, size_t& idx) -> Duration {
        while (idx + 1 < g_unrolled.size() && g_unrolled[idx + 1].departure_time <= a + EPS) {
            ++idx;
        }
        if (idx + 1 >= g_unrolled.size()) {
            return g_unrolled.back().travel_time;
        }
        return interpolate(a, g_unrolled[idx].departure_time, g_unrolled[idx].travel_time,
                           g_unrolled[idx + 1].departure_time, g_unrolled[idx + 1].travel_time);
    };

    for (size_t i = 0; i + 1 < f_unrolled.size(); ++i) {
        const Timestamp t1 = f_unrolled[i].departure_time;
        const Duration y1 = f_unrolled[i].travel_time;
        const Timestamp a1 = t1 + y1;

        const Timestamp t2 = f_unrolled[i + 1].departure_time;
        const Duration y2 = f_unrolled[i + 1].travel_time;
        const Timestamp a2 = t2 + y2;

        // Emit breakpoint at start of f's segment
        result.push_back(Breakpoint{t1, y1 + eval_g_at(a1, j)});

        // Emit intermediate breakpoints where arrival time a(tau) crosses g's breakpoints
        if (a2 > a1 + EPS) {
            size_t k = j + 1;
            while (k < g_unrolled.size() && g_unrolled[k].departure_time < a2 - EPS) {
                const Timestamp s = g_unrolled[k].departure_time;
                if (s > a1 + EPS) {
                    const double alpha = (s - a1) / (a2 - a1);
                    const Timestamp tau_star = t1 + alpha * (t2 - t1);
                    const Duration f_star = y1 + alpha * (y2 - y1);
                    result.push_back(Breakpoint{tau_star, f_star + g_unrolled[k].travel_time});
                }
                ++k;
            }
        }
    }

    // Remove strictly redundant collinear interior breakpoints to keep |g o f| compact
    if (result.size() >= 3) {
        std::vector<Breakpoint> compact;
        compact.reserve(result.size());
        for (const auto& bp : result) {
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
        result = std::move(compact);
    }

    return TravelTimeProfile(std::move(result), P);
}

} // namespace catchup
