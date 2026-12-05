#include "cch/cch_customization.hpp"
#include <algorithm>

namespace catchup {

namespace {

void refresh_scalar_bounds(ArcWorkingState& state) {
    if (!state.relevant) {
        state.min_tt = INF_TIME;
        state.max_tt = INF_TIME;
        return;
    }
    state.min_tt = state.lower.min_travel_time();
    state.max_tt = state.upper_or_lower().max_travel_time();
}

void maybe_approximate(ArcWorkingState& state, std::size_t beta, Duration epsilon) {
    if (!state.relevant || beta == 0) return;

    if (state.exact) {
        if (state.lower.complexity() > beta) {
            auto approx = state.lower.approximate_bounds(epsilon);
            state.lower = std::move(approx.lower_bound);
            state.upper = std::move(approx.upper_bound);
            state.exact = false;
            refresh_scalar_bounds(state);
        }
        return;
    }

    if (state.lower.complexity() > beta) {
        auto approx_l = state.lower.approximate_bounds(epsilon);
        state.lower = std::move(approx_l.lower_bound);
    }
    if (state.upper.complexity() > beta) {
        auto approx_u = state.upper.approximate_bounds(epsilon);
        state.upper = std::move(approx_u.upper_bound);
    }
    refresh_scalar_bounds(state);
}

bool has_any_second(const std::vector<DominanceInterval>& intervals) {
    for (const auto& iv : intervals) {
        if (iv.take_second) return true;
    }
    return false;
}

} // namespace

ArcWorkingState ArcWorkingState::from_original(const TravelTimeProfile& profile,
                                               std::size_t beta,
                                               Duration epsilon) {
    ArcWorkingState state;
    if (profile.empty()) return state;

    state.relevant = true;
    state.exact = true;
    state.lower = profile;
    refresh_scalar_bounds(state);
    maybe_approximate(state, beta, epsilon);
    return state;
}

bool lower_triangle_relax(ArcWorkingState& target,
                          const ArcWorkingState& s1,
                          const ArcWorkingState& s2,
                          std::size_t beta,
                          Duration epsilon) {
    if (!s1.relevant || !s2.relevant) {
        return false;
    }

    // Scalar bound pruning: if min(s1) + min(s2) > max(target), triangle is strictly dominated.
    const Duration tri_min = s1.min_tt + s2.min_tt;
    if (target.relevant && tri_min > target.max_tt + EPS) {
        return false;
    }

    TravelTimeProfile tri_lower = TravelTimeProfile::link(s2.lower, s1.lower);
    const bool tri_exact = s1.exact && s2.exact;
    TravelTimeProfile tri_upper;
    if (!tri_exact) {
        tri_upper = TravelTimeProfile::link(s2.upper_or_lower(), s1.upper_or_lower());
    }

    if (!target.relevant) {
        target.relevant = true;
        target.exact = tri_exact;
        target.lower = std::move(tri_lower);
        if (!tri_exact) {
            target.upper = std::move(tri_upper);
        }
        refresh_scalar_bounds(target);
        maybe_approximate(target, beta, epsilon);
        return true;
    }

    // Check if tri_lower can beat target's current upper bound at any departure time.
    const TravelTimeProfile& cur_upper = target.upper_or_lower();
    if (TravelTimeProfile::dominates(cur_upper, tri_lower)) {
        // cur_upper(tau) <= tri_lower(tau) for all tau:
        // Wait: if cur_upper == tri_lower everywhere, could it tie?
        // Strictly speaking, dominates(a, b) means a(tau) <= b(tau) for all tau,
        // so target already achieves <= tri_lower everywhere.
        return false;
    }

    if (target.exact && tri_exact) {
        auto m = TravelTimeProfile::merge(target.lower, tri_lower);
        const bool improved = has_any_second(m.intervals);
        target.lower = std::move(m.merged);
        refresh_scalar_bounds(target);
        maybe_approximate(target, beta, epsilon);
        return improved;
    }

    // At least one side is approximated: merge lower bounds and upper bounds independently.
    auto m_low = TravelTimeProfile::merge(target.lower, tri_lower);
    const TravelTimeProfile& tri_up_ref = tri_exact ? tri_lower : tri_upper;
    auto m_up = TravelTimeProfile::merge(cur_upper, tri_up_ref);

    target.exact = false;
    target.lower = std::move(m_low.merged);
    target.upper = std::move(m_up.merged);
    refresh_scalar_bounds(target);
    maybe_approximate(target, beta, epsilon);
    return true;
}

} // namespace catchup
