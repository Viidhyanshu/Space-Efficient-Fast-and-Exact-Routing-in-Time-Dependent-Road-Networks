#include "cch/cch_ops.hpp"
#include <algorithm>
#include <cmath>

namespace catchup {

namespace {

Timestamp normalize_time(Timestamp tau, Timestamp period) {
    Timestamp m = std::fmod(tau, period);
    if (m < 0.0) m += period;
    if (m >= period) m -= period;
    return m;
}

const Expansion& find_expansion_at(const std::vector<Expansion>& expansions,
                                   Timestamp tau_mod) {
    auto it = std::upper_bound(
        expansions.begin(), expansions.end(), tau_mod + EPS,
        [](Timestamp t, const Expansion& e) { return t < e.start_time; });
    if (it == expansions.begin()) {
        return expansions.back();
    }
    return *(it - 1);
}

} // namespace

Duration cch_eval(const CCHGraph& cch,
                  const TimeDependentGraph& graph,
                  ArcId arc_id,
                  Timestamp tau) {
    if (arc_id == INVALID_ARC || arc_id >= cch.num_arcs()) {
        return INF_TIME;
    }

    const CCHArc& arc = cch.arc(arc_id);
    if (arc.expansions.empty()) {
        if (arc.orig_arc != INVALID_ARC) {
            return graph.arc(arc.orig_arc).profile.evaluate(tau);
        }
        return INF_TIME;
    }

    const Timestamp tau_mod = normalize_time(tau, DEFAULT_PERIOD);
    const Expansion& exp = find_expansion_at(arc.expansions, tau_mod);

    if (exp.is_original()) {
        return graph.arc(exp.first_arc).profile.evaluate(tau);
    }

    if (exp.is_triangle()) {
        const Duration d1 = cch_eval(cch, graph, exp.first_arc, tau);
        if (d1 >= INF_TIME) return INF_TIME;
        const Duration d2 = cch_eval(cch, graph, exp.second_arc, tau + d1);
        if (d2 >= INF_TIME) return INF_TIME;
        return d1 + d2;
    }

    return INF_TIME;
}

} // namespace catchup
