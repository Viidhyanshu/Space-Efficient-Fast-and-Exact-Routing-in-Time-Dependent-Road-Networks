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

TravelTimeProfile merge_profiles_divide_and_conquer(std::vector<TravelTimeProfile>& profiles,
                                                   std::size_t lo,
                                                   std::size_t hi) {
    if (lo + 1 == hi) {
        return std::move(profiles[lo]);
    }
    std::size_t mid = lo + (hi - lo) / 2;
    TravelTimeProfile left = merge_profiles_divide_and_conquer(profiles, lo, mid);
    TravelTimeProfile right = merge_profiles_divide_and_conquer(profiles, mid, hi);
    return TravelTimeProfile::merge(left, right).merged;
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

const TravelTimeProfile& cch_reconstruct_profile(const CCHGraph& cch,
                                                 const TimeDependentGraph& graph,
                                                 ArcId arc_id,
                                                 ProfileCache& cache) {
    auto it = cache.find(arc_id);
    if (it != cache.end()) {
        return it->second;
    }

    if (arc_id == INVALID_ARC || arc_id >= cch.num_arcs()) {
        return cache.emplace(arc_id, TravelTimeProfile{}).first->second;
    }

    const CCHArc& arc = cch.arc(arc_id);
    if (arc.expansions.empty()) {
        if (arc.orig_arc != INVALID_ARC) {
            return cache.emplace(arc_id, graph.arc(arc.orig_arc).profile).first->second;
        }
        return cache.emplace(arc_id, TravelTimeProfile{}).first->second;
    }

    // Deduplicate (first_arc, second_arc) pairs across periodic intervals
    std::vector<std::pair<ArcId, ArcId>> unique_pairs;
    unique_pairs.reserve(arc.expansions.size());
    for (const auto& exp : arc.expansions) {
        std::pair<ArcId, ArcId> key{exp.first_arc, exp.second_arc};
        if (std::find(unique_pairs.begin(), unique_pairs.end(), key) == unique_pairs.end()) {
            unique_pairs.push_back(key);
        }
    }

    std::vector<TravelTimeProfile> candidates;
    candidates.reserve(unique_pairs.size());
    for (const auto& [a1, a2] : unique_pairs) {
        if (a2 == INVALID_ARC) {
            if (a1 != INVALID_ARC) {
                candidates.push_back(graph.arc(a1).profile);
            }
        } else {
            const TravelTimeProfile& f1 = cch_reconstruct_profile(cch, graph, a1, cache);
            const TravelTimeProfile& f2 = cch_reconstruct_profile(cch, graph, a2, cache);
            if (!f1.empty() && !f2.empty()) {
                candidates.push_back(TravelTimeProfile::link(f2, f1));
            }
        }
    }

    if (candidates.empty()) {
        return cache.emplace(arc_id, TravelTimeProfile{}).first->second;
    }

    TravelTimeProfile reconstructed =
        merge_profiles_divide_and_conquer(candidates, 0, candidates.size());
    return cache.emplace(arc_id, std::move(reconstructed)).first->second;
}

TravelTimeProfile cch_reconstruct_profile(const CCHGraph& cch,
                                          const TimeDependentGraph& graph,
                                          ArcId arc_id) {
    ProfileCache cache;
    return cch_reconstruct_profile(cch, graph, arc_id, cache);
}

} // namespace catchup
