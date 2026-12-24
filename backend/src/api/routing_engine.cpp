#include "api/routing_engine.hpp"
#include "cch/contraction_order.hpp"
#include "utils/network_loader.hpp"
#include <algorithm>
#include <chrono>
#include <iomanip>
#include <sstream>
#include <stdexcept>

namespace catchup {

RoutingEngine::RoutingEngine(TimeDependentGraph graph,
                             std::size_t beta,
                             Duration epsilon)
    : graph_(std::move(graph)), beta_(beta), epsilon_(epsilon) {
    const auto t0 = std::chrono::steady_clock::now();
    std::vector<NodeId> order = compute_inertial_nested_dissection_order(graph_);
    cch_ = CCHGraph::build(graph_, order);
    const auto t1 = std::chrono::steady_clock::now();
    phase1_time_ms_ = std::chrono::duration<double, std::milli>(t1 - t0).count();

    customization_stats_ = customize_cch(cch_, graph_, beta_, epsilon_);
}

EarliestArrivalResult RoutingEngine::query_ea(NodeId source,
                                              NodeId target,
                                              Timestamp dep_time) const {
    CCHEarliestArrival ea(cch_, graph_);
    return ea.query(source, target, dep_time);
}

EarliestArrivalResult RoutingEngine::query_ea_coords(double src_lat, double src_lon,
                                                     double dst_lat, double dst_lon,
                                                     Timestamp dep_time) const {
    NodeId s = find_nearest_node(graph_, src_lat, src_lon);
    NodeId t = find_nearest_node(graph_, dst_lat, dst_lon);
    return query_ea(s, t, dep_time);
}

ProfileQueryResult RoutingEngine::query_profile(NodeId source, NodeId target) const {
    CCHProfile profiler(cch_, graph_);
    return profiler.query(source, target);
}

ProfileQueryResult RoutingEngine::query_profile_coords(double src_lat, double src_lon,
                                                       double dst_lat, double dst_lon) const {
    NodeId s = find_nearest_node(graph_, src_lat, src_lon);
    NodeId t = find_nearest_node(graph_, dst_lat, dst_lon);
    return query_profile(s, t);
}

IntervalQueryResult RoutingEngine::query_interval(NodeId source, NodeId target,
                                                  Timestamp window_start,
                                                  Timestamp window_end) const {
    CCHProfile profiler(cch_, graph_);
    return profiler.query_interval(source, target, window_start, window_end);
}

IntervalQueryResult RoutingEngine::query_interval_coords(double src_lat, double src_lon,
                                                         double dst_lat, double dst_lon,
                                                         Timestamp window_start,
                                                         Timestamp window_end) const {
    NodeId s = find_nearest_node(graph_, src_lat, src_lon);
    NodeId t = find_nearest_node(graph_, dst_lat, dst_lon);
    return query_interval(s, t, window_start, window_end);
}

EarliestArrivalResult RoutingEngine::query_dijkstra_baseline(NodeId source,
                                                             NodeId target,
                                                             Timestamp dep_time) const {
    TDDijkstra dijk(graph_);
    return dijk.query(source, target, dep_time);
}

CustomizationStats RoutingEngine::update_arc_profile(ArcId arc_id,
                                                       TravelTimeProfile profile,
                                                       bool enforce_fifo) {
    graph_.update_arc_profile(arc_id, std::move(profile), enforce_fifo);
    customization_stats_ = customize_cch(cch_, graph_, beta_, epsilon_);
    return customization_stats_;
}

CustomizationStats RoutingEngine::apply_congestion_multiplier(ArcId arc_id,
                                                              double multiplier) {
    if (arc_id >= graph_.num_arcs()) {
        throw std::out_of_range("ArcId out of range");
    }
    if (multiplier <= 0.0) {
        throw std::invalid_argument("Congestion multiplier must be > 0");
    }
    const auto& old_bps = graph_.arc(arc_id).profile.breakpoints();
    std::vector<Breakpoint> scaled;
    scaled.reserve(old_bps.size());
    for (const auto& bp : old_bps) {
        scaled.push_back(Breakpoint{bp.departure_time, bp.travel_time * multiplier});
    }
    return update_arc_profile(
        arc_id, TravelTimeProfile(std::move(scaled), graph_.arc(arc_id).profile.period()), true);
}

CustomizationStats RoutingEngine::apply_congestion_multipliers(
    const std::vector<std::pair<ArcId, double>>& updates) {
    for (const auto& [arc_id, multiplier] : updates) {
        if (arc_id >= graph_.num_arcs()) {
            throw std::out_of_range("ArcId out of range");
        }
        if (multiplier <= 0.0) {
            throw std::invalid_argument("Congestion multiplier must be > 0");
        }
    }
    if (updates.empty()) {
        return customization_stats_;
    }
    for (const auto& [arc_id, multiplier] : updates) {
        const auto& old_bps = graph_.arc(arc_id).profile.breakpoints();
        std::vector<Breakpoint> scaled;
        scaled.reserve(old_bps.size());
        for (const auto& bp : old_bps) {
            scaled.push_back(Breakpoint{bp.departure_time, bp.travel_time * multiplier});
        }
        graph_.update_arc_profile(
            arc_id, TravelTimeProfile(std::move(scaled), graph_.arc(arc_id).profile.period()), true);
    }
    customization_stats_ = customize_cch(cch_, graph_, beta_, epsilon_);
    return customization_stats_;
}

void RoutingEngine::swap_customized(TimeDependentGraph new_graph,
                                    CCHGraph new_cch,
                                    CustomizationStats new_stats) {
    graph_ = std::move(new_graph);
    cch_ = std::move(new_cch);
    customization_stats_ = new_stats;
}

bool RoutingEngine::covers_coords(double src_lat, double src_lon,
                                  double dst_lat, double dst_lon,
                                  double pad) const {
    if (graph_.num_nodes() == 0) return false;
    double min_lat = graph_.node_location(0).lat;
    double max_lat = min_lat;
    double min_lon = graph_.node_location(0).lon;
    double max_lon = min_lon;
    for (NodeId u = 1; u < graph_.num_nodes(); ++u) {
        const auto& loc = graph_.node_location(u);
        min_lat = std::min(min_lat, loc.lat);
        max_lat = std::max(max_lat, loc.lat);
        min_lon = std::min(min_lon, loc.lon);
        max_lon = std::max(max_lon, loc.lon);
    }
    return src_lat >= min_lat - pad && src_lat <= max_lat + pad &&
           dst_lat >= min_lat - pad && dst_lat <= max_lat + pad &&
           src_lon >= min_lon - pad && src_lon <= max_lon + pad &&
           dst_lon >= min_lon - pad && dst_lon <= max_lon + pad;
}

void RoutingEngine::load_graph(TimeDependentGraph new_graph) {
    graph_ = std::move(new_graph);
    const auto t0 = std::chrono::steady_clock::now();
    std::vector<NodeId> order = compute_inertial_nested_dissection_order(graph_);
    cch_ = CCHGraph::build(graph_, order);
    const auto t1 = std::chrono::steady_clock::now();
    phase1_time_ms_ = std::chrono::duration<double, std::milli>(t1 - t0).count();
    customization_stats_ = customize_cch(cch_, graph_, beta_, epsilon_);
}

void RoutingEngine::append_path_coords_json(std::string& out,
                                            const std::vector<NodeId>& path) const {
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(6);
    oss << "[";
    for (std::size_t i = 0; i < path.size(); ++i) {
        if (i > 0) oss << ",";
        const auto& loc = graph_.node_location(path[i]);
        oss << "[" << loc.lon << "," << loc.lat << "]";
    }
    oss << "]";
    out += oss.str();
}

std::string RoutingEngine::stats_json() const {
    const std::size_t expansion_bytes =
        customization_stats_.total_expansions * sizeof(Expansion);
    double min_lat = 0.0, max_lat = 0.0, min_lon = 0.0, max_lon = 0.0;
    if (graph_.num_nodes() > 0) {
        min_lat = max_lat = graph_.node_location(0).lat;
        min_lon = max_lon = graph_.node_location(0).lon;
        for (NodeId u = 1; u < graph_.num_nodes(); ++u) {
            const auto& loc = graph_.node_location(u);
            min_lat = std::min(min_lat, loc.lat);
            max_lat = std::max(max_lat, loc.lat);
            min_lon = std::min(min_lon, loc.lon);
            max_lon = std::max(max_lon, loc.lon);
        }
    }
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(3);
    oss << "{"
        << "\"nodes\":" << graph_.num_nodes() << ","
        << "\"arcs\":" << graph_.num_arcs() << ","
        << "\"cch_edges\":" << cch_.num_edges() << ","
        << "\"cch_arcs\":" << cch_.num_arcs() << ","
        << "\"relevant_cch_arcs\":" << customization_stats_.relevant_arcs << ","
        << "\"total_expansions\":" << customization_stats_.total_expansions << ","
        << "\"expansion_memory_bytes\":" << expansion_bytes << ","
        << "\"phase1_time_ms\":" << phase1_time_ms_ << ","
        << "\"customization_time_ms\":" << customization_stats_.elapsed_ms << ","
        << "\"beta\":" << beta_ << ","
        << "\"epsilon\":" << epsilon_ << ","
        << std::setprecision(6)
        << "\"bounds\":{\"min_lat\":" << min_lat
        << ",\"max_lat\":" << max_lat
        << ",\"min_lon\":" << min_lon
        << ",\"max_lon\":" << max_lon << "}"
        << "}";
    return oss.str();
}

std::string RoutingEngine::ea_to_json(const EarliestArrivalResult& res,
                                      const EarliestArrivalResult* baseline) const {
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(3);
    oss << "{"
        << "\"found\":" << (res.found ? "true" : "false") << ","
        << "\"departure_time\":" << res.departure_time << ","
        << "\"arrival_time\":" << (res.found ? res.arrival_time : 0.0) << ","
        << "\"travel_time\":" << (res.found ? res.travel_time : 0.0) << ","
        << "\"queue_pops\":" << res.queue_pops << ","
        << "\"evaluated_ttfs\":" << res.evaluated_ttfs << ","
        << "\"execution_time_ms\":" << res.execution_time_ms << ",";
    if (baseline != nullptr) {
        double speedup = (res.execution_time_ms > 0.0)
                             ? (baseline->execution_time_ms / res.execution_time_ms)
                             : 1.0;
        oss << "\"baseline_time_ms\":" << baseline->execution_time_ms << ","
            << "\"baseline_queue_pops\":" << baseline->queue_pops << ","
            << "\"speedup\":" << speedup << ",";
    }
    oss << "\"nodes\":[";
    for (std::size_t i = 0; i < res.path.size(); ++i) {
        if (i > 0) oss << ",";
        oss << res.path[i];
    }
    oss << "],\"coordinates\":";
    std::string prefix = oss.str();
    append_path_coords_json(prefix, res.path);
    prefix += "}";
    return prefix;
}

std::string RoutingEngine::profile_to_json(const ProfileQueryResult& res) const {
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(3);
    oss << "{"
        << "\"found\":" << (res.found ? "true" : "false") << ","
        << "\"distinct_paths\":" << res.distinct_paths << ","
        << "\"min_travel_time\":"
        << (res.found ? res.travel_time_profile.min_travel_time() : 0.0) << ","
        << "\"max_travel_time\":"
        << (res.found ? res.travel_time_profile.max_travel_time() : 0.0) << ","
        << "\"corridor_time_ms\":" << res.corridor_time_ms << ","
        << "\"reconstruct_time_ms\":" << res.reconstruct_time_ms << ","
        << "\"contract_time_ms\":" << res.contract_time_ms << ","
        << "\"extract_time_ms\":" << res.extract_time_ms << ","
        << "\"total_time_ms\":" << res.total_time_ms << ","
        << "\"breakpoints\":[";

    const auto& bps = res.travel_time_profile.breakpoints();
    for (std::size_t i = 0; i < bps.size(); ++i) {
        if (i > 0) oss << ",";
        oss << "{\"t\":" << bps[i].departure_time << ",\"d\":" << bps[i].travel_time << "}";
    }
    oss << "],\"path_switches\":[";

    std::string out = oss.str();
    for (std::size_t i = 0; i < res.path_switches.size(); ++i) {
        if (i > 0) out += ",";
        const auto& sw = res.path_switches[i];
        std::ostringstream sw_oss;
        sw_oss << std::fixed << std::setprecision(3);
        sw_oss << "{\"start_time\":" << sw.start_time
               << ",\"end_time\":" << sw.end_time
               << ",\"coordinates\":";
        out += sw_oss.str();
        append_path_coords_json(out, sw.path);
        out += "}";
    }
    out += "]}";
    return out;
}

std::string RoutingEngine::interval_to_json(const IntervalQueryResult& res) const {
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(3);
    oss << "{"
        << "\"found\":" << (res.found ? "true" : "false") << ","
        << "\"window_start\":" << res.window_start << ","
        << "\"window_end\":" << res.window_end << ","
        << "\"best_departure_time\":" << res.best_departure_time << ","
        << "\"best_arrival_time\":" << res.best_arrival_time << ","
        << "\"min_travel_time\":" << (res.found ? res.min_travel_time : 0.0) << ","
        << "\"max_travel_time_in_window\":" << res.max_travel_time_in_window << ","
        << "\"execution_time_ms\":" << res.execution_time_ms << ","
        << "\"coordinates\":";
    std::string out = oss.str();
    append_path_coords_json(out, res.path);
    out += "}";
    return out;
}

} // namespace catchup
