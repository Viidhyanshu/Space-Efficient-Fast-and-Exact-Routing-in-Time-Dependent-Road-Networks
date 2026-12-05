#include "utils/network_loader.hpp"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <limits>
#include <random>
#include <stdexcept>
#include <vector>

namespace catchup {

namespace {

constexpr double EARTH_RADIUS_M = 6371000.0;

double deg_to_rad(double deg) {
    return deg * M_PI / 180.0;
}

double gaussian(double x, double mu, double sigma) {
    double z = (x - mu) / sigma;
    return std::exp(-0.5 * z * z);
}

} // namespace

double haversine_meters(double lat1, double lon1, double lat2, double lon2) {
    const double dlat = deg_to_rad(lat2 - lat1);
    const double dlon = deg_to_rad(lon2 - lon1);
    const double a = std::sin(dlat * 0.5) * std::sin(dlat * 0.5) +
                     std::cos(deg_to_rad(lat1)) * std::cos(deg_to_rad(lat2)) *
                         std::sin(dlon * 0.5) * std::sin(dlon * 0.5);
    const double c = 2.0 * std::atan2(std::sqrt(a), std::sqrt(1.0 - a));
    return EARTH_RADIUS_M * c;
}

TravelTimeProfile generate_rush_hour_profile(Duration free_flow_sec,
                                             double morning_severity,
                                             double evening_severity,
                                             std::size_t samples) {
    if (free_flow_sec <= 0.0) {
        free_flow_sec = 1.0;
    }
    if (samples < 2) {
        return TravelTimeProfile::constant(free_flow_sec);
    }

    std::vector<Breakpoint> bps;
    bps.reserve(samples);
    for (std::size_t i = 0; i < samples; ++i) {
        Timestamp t = (DEFAULT_PERIOD * static_cast<double>(i)) / static_cast<double>(samples);
        double m_peak = morning_severity * gaussian(t, 30600.0, 5400.0);  // ~08:30
        double e_peak = evening_severity * gaussian(t, 64800.0, 6300.0);  // ~18:00
        Duration tt = free_flow_sec * (1.0 + m_peak + e_peak);
        bps.push_back(Breakpoint{t, tt});
    }
    return TravelTimeProfile(std::move(bps), DEFAULT_PERIOD).enforce_fifo();
}

TimeDependentGraph generate_city_grid(int rows,
                                      int cols,
                                      double center_lat,
                                      double center_lon,
                                      double spacing_deg,
                                      uint32_t seed) {
    if (rows <= 0 || cols <= 0) {
        return TimeDependentGraph(0);
    }

    TimeDependentGraph graph;
    const double start_lat = center_lat - 0.5 * (rows - 1) * spacing_deg;
    const double start_lon = center_lon - 0.5 * (cols - 1) * spacing_deg;

    for (int r = 0; r < rows; ++r) {
        for (int c = 0; c < cols; ++c) {
            graph.add_node(start_lat + r * spacing_deg, start_lon + c * spacing_deg);
        }
    }

    std::mt19937 rng(seed);
    std::uniform_real_distribution<double> sev_dist(0.25, 1.15);

    auto add_road = [&](NodeId u, NodeId v, double speed_mps, double m_sev, double e_sev) {
        const auto& lu = graph.node_location(u);
        const auto& lv = graph.node_location(v);
        const double dist_m = std::max(10.0, haversine_meters(lu.lat, lu.lon, lv.lat, lv.lon));
        const Duration ff = dist_m / speed_mps;
        graph.add_arc(u, v, generate_rush_hour_profile(ff, m_sev, e_sev, 24), true);
    };

    for (int r = 0; r < rows; ++r) {
        for (int c = 0; c < cols; ++c) {
            NodeId u = static_cast<NodeId>(r * cols + c);
            const bool row_arterial = (r % 3 == 0);
            const bool col_arterial = (c % 3 == 0);

            if (c + 1 < cols) {
                NodeId v = static_cast<NodeId>(r * cols + (c + 1));
                double speed = row_arterial ? 14.0 : 8.5;
                add_road(u, v, speed, sev_dist(rng), sev_dist(rng));
                add_road(v, u, speed, sev_dist(rng), sev_dist(rng));
            }
            if (r + 1 < rows) {
                NodeId v = static_cast<NodeId>((r + 1) * cols + c);
                double speed = col_arterial ? 14.0 : 8.5;
                add_road(u, v, speed, sev_dist(rng), sev_dist(rng));
                add_road(v, u, speed, sev_dist(rng), sev_dist(rng));
            }
            // Diagonal arterial bypasses for richer route-switching behavior
            if (row_arterial && col_arterial && r + 1 < rows && c + 1 < cols) {
                NodeId v = static_cast<NodeId>((r + 1) * cols + (c + 1));
                add_road(u, v, 17.0, sev_dist(rng) * 1.2, sev_dist(rng) * 0.7);
                add_road(v, u, 17.0, sev_dist(rng) * 0.7, sev_dist(rng) * 1.2);
            }
        }
    }

    return graph;
}

TimeDependentGraph load_graph_from_stream(std::istream& in) {
    std::size_t n = 0;
    std::size_t m = 0;
    if (!(in >> n >> m)) {
        throw std::runtime_error("Failed to read node/arc counts from stream");
    }

    std::vector<NodeLocation> locs(n);
    for (std::size_t i = 0; i < n; ++i) {
        NodeId id = 0;
        double lat = 0.0;
        double lon = 0.0;
        if (!(in >> id >> lat >> lon)) {
            throw std::runtime_error("Failed to read node record");
        }
        if (id >= n) {
            throw std::runtime_error("Node ID out of range in graph stream");
        }
        locs[id] = NodeLocation{lat, lon};
    }

    TimeDependentGraph graph;
    for (std::size_t i = 0; i < n; ++i) {
        graph.add_node(locs[i].lat, locs[i].lon);
    }

    for (std::size_t j = 0; j < m; ++j) {
        NodeId u = 0;
        NodeId v = 0;
        std::size_t k = 0;
        if (!(in >> u >> v >> k) || k == 0) {
            throw std::runtime_error("Failed to read arc header");
        }
        std::vector<Breakpoint> bps;
        bps.reserve(k);
        for (std::size_t b = 0; b < k; ++b) {
            Timestamp t = 0.0;
            Duration d = 0.0;
            if (!(in >> t >> d)) {
                throw std::runtime_error("Failed to read arc breakpoint");
            }
            bps.push_back(Breakpoint{t, d});
        }
        graph.add_arc(u, v, TravelTimeProfile(std::move(bps)), true);
    }

    return graph;
}

TimeDependentGraph load_graph_from_file(const std::string& path) {
    std::ifstream file(path);
    if (!file.is_open()) {
        throw std::runtime_error("Cannot open graph file: " + path);
    }
    return load_graph_from_stream(file);
}

NodeId find_nearest_node(const TimeDependentGraph& graph, double lat, double lon) {
    const std::size_t n = graph.num_nodes();
    if (n == 0) return INVALID_NODE;

    NodeId best = 0;
    double best_dist = std::numeric_limits<double>::infinity();
    for (NodeId u = 0; u < n; ++u) {
        const auto& loc = graph.node_location(u);
        double d = haversine_meters(lat, lon, loc.lat, loc.lon);
        if (d < best_dist) {
            best_dist = d;
            best = u;
        }
    }
    return best;
}

} // namespace catchup
