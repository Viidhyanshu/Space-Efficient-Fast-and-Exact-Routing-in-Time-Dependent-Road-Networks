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

Duration unpack_rec(const CCHGraph& cch,
                    const TimeDependentGraph& graph,
                    ArcId arc_id,
                    Timestamp tau,
                    std::vector<ArcId>& out_orig_arcs) {
    if (arc_id == INVALID_ARC || arc_id >= cch.num_arcs()) {
        return INF_TIME;
    }

    const CCHArc& arc = cch.arc(arc_id);
    if (arc.expansions.empty()) {
        if (arc.orig_arc != INVALID_ARC) {
            out_orig_arcs.push_back(arc.orig_arc);
            return graph.arc(arc.orig_arc).profile.evaluate(tau);
        }
        return INF_TIME;
    }

    const Timestamp tau_mod = normalize_time(tau, DEFAULT_PERIOD);
    const Expansion& exp = find_expansion_at(arc.expansions, tau_mod);

    if (exp.is_original()) {
        out_orig_arcs.push_back(exp.first_arc);
        return graph.arc(exp.first_arc).profile.evaluate(tau);
    }

    if (exp.is_triangle()) {
        const Duration d1 = unpack_rec(cch, graph, exp.first_arc, tau, out_orig_arcs);
        if (d1 >= INF_TIME) return INF_TIME;
        const Duration d2 = unpack_rec(cch, graph, exp.second_arc, tau + d1, out_orig_arcs);
        if (d2 >= INF_TIME) return INF_TIME;
        return d1 + d2;
    }

    return INF_TIME;
}

std::vector<NodeId> build_node_path(const TimeDependentGraph& graph,
                                    const std::vector<ArcId>& orig_arcs) {
    std::vector<NodeId> path;
    if (orig_arcs.empty()) return path;
    path.reserve(orig_arcs.size() + 1);
    path.push_back(graph.arc(orig_arcs[0]).from);
    for (ArcId a : orig_arcs) {
        path.push_back(graph.arc(a).to);
    }
    return path;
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

UnpackResult cch_unpack(const CCHGraph& cch,
                        const TimeDependentGraph& graph,
                        ArcId arc_id,
                        Timestamp tau) {
    UnpackResult res;
    const Duration d = unpack_rec(cch, graph, arc_id, tau, res.orig_arcs);
    if (d >= INF_TIME || res.orig_arcs.empty()) {
        res.orig_arcs.clear();
        return res;
    }
    res.found = true;
    res.travel_time = d;
    res.path = build_node_path(graph, res.orig_arcs);
    return res;
}

UnpackResult cch_unpack_path(const CCHGraph& cch,
                             const TimeDependentGraph& graph,
                             const std::vector<ArcId>& cch_arcs,
                             Timestamp tau) {
    UnpackResult res;
    if (cch_arcs.empty()) return res;

    Duration total = 0.0;
    for (ArcId a : cch_arcs) {
        const Duration d = unpack_rec(cch, graph, a, tau + total, res.orig_arcs);
        if (d >= INF_TIME) {
            res.orig_arcs.clear();
            return res;
        }
        total += d;
    }
    if (res.orig_arcs.empty()) return res;

    res.found = true;
    res.travel_time = total;
    res.path = build_node_path(graph, res.orig_arcs);
    return res;
}

} // namespace catchup
