#include "utils/network_loader.hpp"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <limits>
#include <random>
#include <sstream>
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

TimeDependentGraph load_dimacs_from_streams(std::istream& gr_in,
                                            std::istream* co_in,
                                            std::istream* td_in,
                                            double weight_to_seconds,
                                            bool synthesize_rush_hour) {
    struct RawEdge {
        NodeId u;
        NodeId v;
        double weight;
    };

    std::size_t n = 0;
    std::size_t m_hint = 0;
    bool saw_header = false;
    std::vector<RawEdge> raw_edges;
    std::string line;

    while (std::getline(gr_in, line)) {
        if (line.empty() || line[0] == 'c') continue;
        std::istringstream iss(line);
        char kind = 0;
        iss >> kind;
        if (kind == 'p') {
            std::string fmt;
            if (!(iss >> fmt >> n >> m_hint)) {
                throw std::runtime_error("Invalid DIMACS .gr problem line");
            }
            saw_header = true;
            raw_edges.reserve(m_hint);
        } else if (kind == 'a') {
            std::size_t u1 = 0, v1 = 0;
            double w = 0.0;
            if (!(iss >> u1 >> v1 >> w) || u1 == 0 || v1 == 0) {
                throw std::runtime_error("Invalid DIMACS .gr arc line");
            }
            n = std::max(n, std::max(u1, v1));
            raw_edges.push_back(RawEdge{static_cast<NodeId>(u1 - 1), static_cast<NodeId>(v1 - 1), w});
        }
    }

    if (!saw_header && raw_edges.empty()) {
        throw std::runtime_error("Empty or invalid DIMACS .gr stream");
    }

    std::vector<NodeLocation> locs(n, NodeLocation{0.0, 0.0});
    if (co_in != nullptr) {
        while (std::getline(*co_in, line)) {
            if (line.empty() || line[0] == 'c' || line[0] == 'p') continue;
            std::istringstream iss(line);
            char kind = 0;
            iss >> kind;
            if (kind == 'v') {
                std::size_t id1 = 0;
                double x = 0.0, y = 0.0;
                if (!(iss >> id1 >> x >> y) || id1 == 0 || id1 > n) continue;
                double lon = (std::abs(x) > 180.0) ? (x * 1e-6) : x;
                double lat = (std::abs(y) > 90.0) ? (y * 1e-6) : y;
                locs[id1 - 1] = NodeLocation{lat, lon};
            }
        }
    }

    TimeDependentGraph graph;
    for (std::size_t i = 0; i < n; ++i) {
        graph.add_node(locs[i].lat, locs[i].lon);
    }

    // Track (u, v) -> ArcId if we need to overlay .td profiles
    std::vector<std::vector<std::pair<NodeId, ArcId>>> uv_arcs;
    if (td_in != nullptr) {
        uv_arcs.resize(n);
    }

    std::mt19937 rng(42);
    std::uniform_real_distribution<double> sev_dist(0.25, 0.95);
    for (const auto& re : raw_edges) {
        if (re.u >= n || re.v >= n || re.u == re.v) continue;
        Duration ff = std::max(1.0, re.weight * weight_to_seconds);
        TravelTimeProfile prof = (td_in == nullptr && synthesize_rush_hour)
            ? generate_rush_hour_profile(ff, sev_dist(rng), sev_dist(rng), 24)
            : TravelTimeProfile::constant(ff);
        ArcId aid = graph.add_arc(re.u, re.v, std::move(prof), true);
        if (td_in != nullptr) {
            uv_arcs[re.u].emplace_back(re.v, aid);
        }
    }

    if (td_in != nullptr) {
        while (std::getline(*td_in, line)) {
            if (line.empty() || line[0] == 'c' || line[0] == 'p') continue;
            std::istringstream iss(line);
            std::size_t u1 = 0, v1 = 0, k = 0;
            if (!(iss >> u1 >> v1 >> k) || u1 == 0 || v1 == 0 || k == 0) continue;
            NodeId u = static_cast<NodeId>(u1 - 1);
            NodeId v = static_cast<NodeId>(v1 - 1);
            if (u >= n || v >= n) continue;

            std::vector<Breakpoint> bps;
            bps.reserve(k);
            for (std::size_t i = 0; i < k; ++i) {
                Timestamp t = 0.0;
                Duration d = 0.0;
                if (!(iss >> t >> d)) break;
                bps.push_back(Breakpoint{t, d});
            }
            if (bps.size() != k) continue;
            TravelTimeProfile prof = TravelTimeProfile(std::move(bps)).enforce_fifo();
            for (const auto& [nbr, aid] : uv_arcs[u]) {
                if (nbr == v) {
                    graph.update_arc_profile(aid, prof, false);
                }
            }
        }
    }

    return graph;
}

TimeDependentGraph load_dimacs_from_files(const std::string& gr_path,
                                          const std::string& co_path,
                                          const std::string& td_path,
                                          double weight_to_seconds,
                                          bool synthesize_rush_hour) {
    std::ifstream gr_file(gr_path);
    if (!gr_file.is_open()) {
        throw std::runtime_error("Cannot open DIMACS .gr file: " + gr_path);
    }

    std::ifstream co_file;
    std::istream* co_ptr = nullptr;
    if (!co_path.empty()) {
        co_file.open(co_path);
        if (!co_file.is_open()) {
            throw std::runtime_error("Cannot open DIMACS .co file: " + co_path);
        }
        co_ptr = &co_file;
    }

    std::ifstream td_file;
    std::istream* td_ptr = nullptr;
    if (!td_path.empty()) {
        td_file.open(td_path);
        if (!td_file.is_open()) {
            throw std::runtime_error("Cannot open DIMACS .td file: " + td_path);
        }
        td_ptr = &td_file;
    }

    return load_dimacs_from_streams(gr_file, co_ptr, td_ptr, weight_to_seconds, synthesize_rush_hour);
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
