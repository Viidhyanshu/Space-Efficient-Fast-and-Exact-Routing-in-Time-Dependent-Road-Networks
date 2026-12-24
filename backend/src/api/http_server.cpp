#include "api/http_server.hpp"
#include "utils/network_loader.hpp"
#include <algorithm>
#include <arpa/inet.h>
#include <atomic>
#include <cctype>
#include <cerrno>
#include <condition_variable>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <netinet/in.h>
#include <poll.h>
#include <queue>
#include <sstream>
#include <stdexcept>
#include <sys/socket.h>
#include <sys/time.h>
#include <thread>
#include <unistd.h>
#include <unordered_map>
#include <vector>

namespace catchup {

namespace {

std::string url_decode(const std::string& input) {
    std::string out;
    out.reserve(input.size());
    for (std::size_t i = 0; i < input.size(); ++i) {
        if (input[i] == '+') {
            out.push_back(' ');
        } else if (input[i] == '%' && i + 2 < input.size()) {
            auto hex_val = [](char c) -> int {
                if (c >= '0' && c <= '9') return c - '0';
                if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
                if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
                return -1;
            };
            int hi = hex_val(input[i + 1]);
            int lo = hex_val(input[i + 2]);
            if (hi >= 0 && lo >= 0) {
                out.push_back(static_cast<char>((hi << 4) | lo));
                i += 2;
            } else {
                out.push_back(input[i]);
            }
        } else {
            out.push_back(input[i]);
        }
    }
    return out;
}

std::string escape_json(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    std::ostringstream oss;
                    oss << "\\u" << std::hex << std::setw(4) << std::setfill('0') << static_cast<int>(c);
                    out += oss.str();
                } else {
                    out.push_back(static_cast<char>(c));
                }
        }
    }
    return out;
}

bool constant_time_equal(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) return false;
    volatile unsigned char diff = 0;
    for (std::size_t i = 0; i < a.size(); ++i) {
        diff = static_cast<unsigned char>(diff | (static_cast<unsigned char>(a[i]) ^ static_cast<unsigned char>(b[i])));
    }
    return diff == 0;
}

bool send_all(int fd, const char* data, std::size_t len) {
    std::size_t sent = 0;
    int flags = 0;
#ifdef MSG_NOSIGNAL
    flags |= MSG_NOSIGNAL;
#endif
    while (sent < len) {
        ssize_t n = ::send(fd, data + sent, len - sent, flags);
        if (n < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        if (n == 0) return false;
        sent += static_cast<std::size_t>(n);
    }
    return true;
}

std::unordered_map<std::string, std::string> parse_query_params(const std::string& query) {
    std::unordered_map<std::string, std::string> params;
    std::size_t pos = 0;
    while (pos < query.size()) {
        std::size_t amp = query.find('&', pos);
        std::string pair = (amp == std::string::npos)
                               ? query.substr(pos)
                               : query.substr(pos, amp - pos);
        std::size_t eq = pair.find('=');
        if (eq != std::string::npos) {
            params[url_decode(pair.substr(0, eq))] = url_decode(pair.substr(eq + 1));
        }
        if (amp == std::string::npos) break;
        pos = amp + 1;
    }
    return params;
}

bool resolve_od(const RoutingEngine& engine,
                const std::unordered_map<std::string, std::string>& params,
                NodeId& src,
                NodeId& dst,
                std::string& error_out) {
    auto it_s = params.find("src");
    auto it_t = params.find("dst");
    if (it_s != params.end() && it_t != params.end()) {
        src = static_cast<NodeId>(std::stoul(it_s->second));
        dst = static_cast<NodeId>(std::stoul(it_t->second));
        return true;
    }

    auto it_slat = params.find("src_lat");
    auto it_slon = params.find("src_lon");
    auto it_dlat = params.find("dst_lat");
    auto it_dlon = params.find("dst_lon");
    if (it_slat != params.end() && it_slon != params.end() &&
        it_dlat != params.end() && it_dlon != params.end()) {
        double slat = std::stod(it_slat->second);
        double slon = std::stod(it_slon->second);
        double dlat = std::stod(it_dlat->second);
        double dlon = std::stod(it_dlon->second);
        if (!engine.covers_coords(slat, slon, dlat, dlon)) {
            error_out = "Coordinates outside loaded map coverage";
            return false;
        }
        src = find_nearest_node(engine.graph(), slat, slon);
        dst = find_nearest_node(engine.graph(), dlat, dlon);
        if (src == INVALID_NODE || dst == INVALID_NODE) {
            error_out = "No road node found near coordinates";
            return false;
        }
        return true;
    }
    error_out = "Missing src/dst or coordinates";
    return false;
}

constexpr std::size_t MAX_REQUEST_BODY_BYTES = 10 * 1024 * 1024; // 10 MB

bool is_authorized_admin(const std::string& api_key) {
    const char* expected = std::getenv("ADMIN_API_KEY");
    if (expected == nullptr || expected[0] == '\0') {
        return false;
    }
    return constant_time_equal(api_key, std::string(expected));
}

bool is_authorized_internal(const std::string& internal_key) {
    const char* expected = std::getenv("INTERNAL_API_KEY");
    if (expected == nullptr || expected[0] == '\0') {
        return true; // Optional in local dev; enforced whenever INTERNAL_API_KEY is set.
    }
    return constant_time_equal(internal_key, std::string(expected));
}

std::string status_text(int code) {
    switch (code) {
        case 200: return "OK";
        case 204: return "No Content";
        case 400: return "Bad Request";
        case 401: return "Unauthorized";
        case 404: return "Not Found";
        case 413: return "Payload Too Large";
        case 503: return "Service Unavailable";
        default: return "Internal Server Error";
    }
}

bool extract_json_number(const std::string& json, const std::string& key, double& out) {
    const std::string pattern = "\"" + key + "\"";
    std::size_t pos = json.find(pattern);
    if (pos == std::string::npos) return false;
    pos = json.find(':', pos + pattern.size());
    if (pos == std::string::npos) return false;
    ++pos;
    while (pos < json.size() && std::isspace(static_cast<unsigned char>(json[pos]))) {
        ++pos;
    }
    if (pos >= json.size()) return false;
    out = std::stod(json.substr(pos));
    return true;
}

} // namespace

HttpResponse handle_http_request(RoutingEngine& engine,
                                 const std::string& method,
                                 const std::string& target_url,
                                 const std::string& body,
                                 const std::string& api_key) {
    if (method == "OPTIONS") {
        return HttpResponse{204, "text/plain", ""};
    }

    if (body.size() > MAX_REQUEST_BODY_BYTES) {
        return HttpResponse{413, "application/json",
                            "{\"error\":\"Payload too large\"}"};
    }

    std::string path = target_url;
    std::string query;
    std::size_t qpos = target_url.find('?');
    if (qpos != std::string::npos) {
        path = target_url.substr(0, qpos);
        query = target_url.substr(qpos + 1);
    }
    auto params = parse_query_params(query);

    try {
        if (method == "GET" && path == "/api/health") {
            return HttpResponse{200, "application/json",
                                "{\"status\":\"ok\",\"engine\":\"CATCHUp\"}"};
        }

        if (method == "GET" && path == "/api/stats") {
            return HttpResponse{200, "application/json", engine.stats_json()};
        }

        if (method == "GET" && path == "/api/graph") {
            const auto& g = engine.graph();
            std::ostringstream oss;
            oss << std::fixed << std::setprecision(6);
            oss << "{\"nodes\":[";
            for (NodeId u = 0; u < g.num_nodes(); ++u) {
                if (u > 0) oss << ",";
                const auto& loc = g.node_location(u);
                oss << "{\"id\":" << u << ",\"lat\":" << loc.lat << ",\"lon\":" << loc.lon << "}";
            }
            oss << "],\"arcs\":[";
            for (ArcId a = 0; a < g.num_arcs(); ++a) {
                if (a > 0) oss << ",";
                const auto& arc = g.arc(a);
                oss << "{\"id\":" << a << ",\"from\":" << arc.from << ",\"to\":" << arc.to << "}";
            }
            oss << "]}";
            return HttpResponse{200, "application/json", oss.str()};
        }

        if (method == "GET" && path == "/api/route") {
            NodeId src = INVALID_NODE;
            NodeId dst = INVALID_NODE;
            std::string err;
            if (!resolve_od(engine, params, src, dst, err)) {
                return HttpResponse{400, "application/json",
                                    "{\"error\":\"" + err + "\"}"};
            }
            Timestamp dep = params.count("dep") ? std::stod(params["dep"]) : 28800.0;
            bool compare = !params.count("compare") || params["compare"] != "0";

            auto ea = engine.query_ea(src, dst, dep);
            if (compare) {
                auto base = engine.query_dijkstra_baseline(src, dst, dep);
                return HttpResponse{200, "application/json", engine.ea_to_json(ea, &base)};
            }
            return HttpResponse{200, "application/json", engine.ea_to_json(ea)};
        }

        if (method == "GET" && path == "/api/profile") {
            NodeId src = INVALID_NODE;
            NodeId dst = INVALID_NODE;
            std::string err;
            if (!resolve_od(engine, params, src, dst, err)) {
                return HttpResponse{400, "application/json",
                                    "{\"error\":\"" + err + "\"}"};
            }
            auto prof = engine.query_profile(src, dst);
            return HttpResponse{200, "application/json", engine.profile_to_json(prof)};
        }

        if (method == "GET" && path == "/api/interval") {
            NodeId src = INVALID_NODE;
            NodeId dst = INVALID_NODE;
            std::string err;
            if (!resolve_od(engine, params, src, dst, err)) {
                return HttpResponse{400, "application/json",
                                    "{\"error\":\"" + err + "\"}"};
            }
            Timestamp start = params.count("start") ? std::stod(params["start"]) : 25200.0;
            Timestamp end = params.count("end") ? std::stod(params["end"]) : 36000.0;
            auto iv = engine.query_interval(src, dst, start, end);
            return HttpResponse{200, "application/json", engine.interval_to_json(iv)};
        }

        if (method == "POST" && path == "/api/graph/load") {
            if (!is_authorized_admin(api_key)) {
                return HttpResponse{401, "application/json",
                                    "{\"error\":\"Unauthorized\"}"};
            }
            std::istringstream iss(body);
            TimeDependentGraph loaded = load_graph_from_stream(iss);
            if (loaded.num_nodes() == 0) {
                return HttpResponse{400, "application/json",
                                    "{\"error\":\"Empty graph\"}"};
            }
            engine.load_graph(std::move(loaded));
            return HttpResponse{200, "application/json", engine.stats_json()};
        }

        if (method == "POST" && path == "/api/traffic/update") {
            if (!is_authorized_admin(api_key)) {
                return HttpResponse{401, "application/json",
                                    "{\"error\":\"Unauthorized\"}"};
            }
            double arc_val = -1.0;
            double mult_val = -1.0;
            if (params.count("arc") && params.count("multiplier")) {
                arc_val = std::stod(params["arc"]);
                mult_val = std::stod(params["multiplier"]);
            } else {
                extract_json_number(body, "arc", arc_val);
                extract_json_number(body, "multiplier", mult_val);
            }
            if (arc_val < 0.0 || mult_val <= 0.0) {
                return HttpResponse{400, "application/json",
                                    "{\"error\":\"Invalid arc or multiplier\"}"};
            }
            engine.apply_congestion_multiplier(static_cast<ArcId>(arc_val), mult_val);
            return HttpResponse{200, "application/json", engine.stats_json()};
        }

        if (method == "POST" && path == "/api/traffic/batch") {
            if (!is_authorized_admin(api_key)) {
                return HttpResponse{401, "application/json",
                                    "{\"error\":\"Unauthorized\"}"};
            }
            std::vector<std::pair<ArcId, double>> updates;
            std::size_t arr_pos = body.find('[');
            std::size_t pos = (arr_pos == std::string::npos) ? 0 : arr_pos + 1;
            while (pos < body.size()) {
                std::size_t obj_start = body.find('{', pos);
                if (obj_start == std::string::npos) break;
                std::size_t obj_end = body.find('}', obj_start + 1);
                if (obj_end == std::string::npos) {
                    return HttpResponse{400, "application/json",
                                        "{\"error\":\"Malformed JSON object in batch\"}"};
                }
                const std::string obj = body.substr(obj_start, obj_end - obj_start + 1);
                double arc_val = -1.0;
                double mult_val = -1.0;
                extract_json_number(obj, "arc", arc_val);
                extract_json_number(obj, "multiplier", mult_val);
                if (arc_val < 0.0 || mult_val <= 0.0) {
                    return HttpResponse{400, "application/json",
                                        "{\"error\":\"Invalid arc or multiplier in batch\"}"};
                }
                updates.emplace_back(static_cast<ArcId>(arc_val), mult_val);
                pos = obj_end + 1;
            }
            if (updates.empty()) {
                return HttpResponse{400, "application/json",
                                    "{\"error\":\"Empty batch updates\"}"};
            }
            engine.apply_congestion_multipliers(updates);
            return HttpResponse{200, "application/json", engine.stats_json()};
        }
    } catch (const std::exception& ex) {
        return HttpResponse{400, "application/json",
                            "{\"error\":\"" + escape_json(ex.what()) + "\"}"};
    }

    return HttpResponse{404, "application/json", "{\"error\":\"Not found\"}"};
}

GraphStore::GraphStore(RoutingEngine& default_engine, std::size_t max_dynamic)
    : default_engine_(default_engine),
      default_mutex_(std::make_shared<std::shared_mutex>()),
      max_dynamic_(max_dynamic) {}

RoutingEngine* GraphStore::get(const std::string& graph_id) {
    return acquire(graph_id).ptr();
}

EngineHandle GraphStore::acquire(const std::string& graph_id) {
    if (graph_id.empty()) {
        return EngineHandle{nullptr, &default_engine_, default_mutex_};
    }
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = entries_.find(graph_id);
    if (it == entries_.end()) {
        return EngineHandle{};
    }
    lru_.splice(lru_.begin(), lru_, it->second.lru_it);
    return EngineHandle{it->second.engine, nullptr, it->second.rw_mutex};
}

std::string GraphStore::add(TimeDependentGraph graph) {
    auto engine = std::make_shared<RoutingEngine>(std::move(graph));
    auto rw_mutex = std::make_shared<std::shared_mutex>();

    std::lock_guard<std::mutex> lock(mutex_);
    const std::string id = "g" + std::to_string(next_id_++);
    lru_.push_front(id);
    entries_.emplace(id, Entry{std::move(engine), std::move(rw_mutex), lru_.begin()});
    while (entries_.size() > max_dynamic_ && !lru_.empty()) {
        const std::string victim = lru_.back();
        lru_.pop_back();
        entries_.erase(victim);
    }
    return id;
}

std::size_t GraphStore::dynamic_count() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return entries_.size();
}

HttpResponse handle_http_request(GraphStore& store,
                                 const std::string& method,
                                 const std::string& target_url,
                                 const std::string& body,
                                 const std::string& api_key) {
    if (method == "OPTIONS") {
        return HttpResponse{204, "text/plain", ""};
    }
    if (body.size() > MAX_REQUEST_BODY_BYTES) {
        return HttpResponse{413, "application/json",
                            "{\"error\":\"Payload too large\"}"};
    }

    std::string path = target_url;
    std::string query;
    std::size_t qpos = target_url.find('?');
    if (qpos != std::string::npos) {
        path = target_url.substr(0, qpos);
        query = target_url.substr(qpos + 1);
    }
    auto params = parse_query_params(query);

    if (method == "POST" && path == "/api/graph/load") {
        if (!is_authorized_admin(api_key)) {
            return HttpResponse{401, "application/json",
                                "{\"error\":\"Unauthorized\"}"};
        }
        try {
            std::istringstream iss(body);
            TimeDependentGraph loaded = load_graph_from_stream(iss);
            if (loaded.num_nodes() == 0) {
                return HttpResponse{400, "application/json",
                                    "{\"error\":\"Empty graph\"}"};
            }
            const std::string gid = store.add(std::move(loaded));
            EngineHandle added = store.acquire(gid);
            std::string stats;
            if (added.valid()) {
                std::shared_lock<std::shared_mutex> rlock(*added.rw_mutex);
                stats = added.ptr()->stats_json();
            }
            if (!stats.empty() && stats.front() == '{') {
                stats.insert(1, "\"graph_id\":\"" + gid + "\",");
            }
            return HttpResponse{200, "application/json", stats};
        } catch (const std::exception& ex) {
            return HttpResponse{400, "application/json",
                                "{\"error\":\"" + escape_json(ex.what()) + "\"}"};
        }
    }

    std::string graph_id;
    auto it_gid = params.find("graph_id");
    if (it_gid != params.end()) {
        graph_id = it_gid->second;
    }
    EngineHandle handle = store.acquire(graph_id);
    if (!handle.valid()) {
        return HttpResponse{404, "application/json",
                            "{\"error\":\"Graph not found or expired\"}"};
    }

    const bool is_write = (method == "POST");
    if (is_write && path == "/api/traffic/batch") {
        if (!is_authorized_admin(api_key)) {
            return HttpResponse{401, "application/json",
                                "{\"error\":\"Unauthorized\"}"};
        }
        try {
            std::vector<std::pair<ArcId, double>> updates;
            std::size_t arr_pos = body.find('[');
            std::size_t pos = (arr_pos == std::string::npos) ? 0 : arr_pos + 1;
            while (pos < body.size()) {
                std::size_t obj_start = body.find('{', pos);
                if (obj_start == std::string::npos) break;
                std::size_t obj_end = body.find('}', obj_start + 1);
                if (obj_end == std::string::npos) {
                    return HttpResponse{400, "application/json",
                                        "{\"error\":\"Malformed JSON object in batch\"}"};
                }
                const std::string obj = body.substr(obj_start, obj_end - obj_start + 1);
                double arc_val = -1.0;
                double mult_val = -1.0;
                extract_json_number(obj, "arc", arc_val);
                extract_json_number(obj, "multiplier", mult_val);
                if (arc_val < 0.0 || mult_val <= 0.0) {
                    return HttpResponse{400, "application/json",
                                        "{\"error\":\"Invalid arc or multiplier in batch\"}"};
                }
                updates.emplace_back(static_cast<ArcId>(arc_val), mult_val);
                pos = obj_end + 1;
            }
            if (updates.empty()) {
                return HttpResponse{400, "application/json",
                                    "{\"error\":\"Empty batch updates\"}"};
            }

            // Snapshot graph & CCH under shared lock so reads continue during customize_cch.
            TimeDependentGraph g_copy;
            CCHGraph c_copy;
            std::size_t beta = 0;
            Duration epsilon = 0.0;
            {
                std::shared_lock<std::shared_mutex> rlock(*handle.rw_mutex);
                g_copy = handle.ptr()->graph();
                c_copy = handle.ptr()->cch();
                beta = handle.ptr()->beta();
                epsilon = handle.ptr()->epsilon();
            }
            for (const auto& [arc_id, mult] : updates) {
                if (arc_id >= g_copy.num_arcs()) {
                    throw std::out_of_range("ArcId out of range");
                }
                const auto& old_bps = g_copy.arc(arc_id).profile.breakpoints();
                std::vector<Breakpoint> scaled;
                scaled.reserve(old_bps.size());
                for (const auto& bp : old_bps) {
                    scaled.push_back(Breakpoint{bp.departure_time, bp.travel_time * mult});
                }
                g_copy.update_arc_profile(
                    arc_id, TravelTimeProfile(std::move(scaled), g_copy.arc(arc_id).profile.period()), true);
            }
            CustomizationStats stats = customize_cch(c_copy, g_copy, beta, epsilon);
            std::string json_stats;
            {
                std::unique_lock<std::shared_mutex> wlock(*handle.rw_mutex);
                handle.ptr()->swap_customized(std::move(g_copy), std::move(c_copy), stats);
                json_stats = handle.ptr()->stats_json();
            }
            return HttpResponse{200, "application/json", json_stats};
        } catch (const std::exception& ex) {
            return HttpResponse{400, "application/json",
                                "{\"error\":\"" + escape_json(ex.what()) + "\"}"};
        }
    }
    if (is_write) {
        std::unique_lock<std::shared_mutex> wlock(*handle.rw_mutex);
        return handle_http_request(*handle.ptr(), method, target_url, body, api_key);
    }
    std::shared_lock<std::shared_mutex> rlock(*handle.rw_mutex);
    return handle_http_request(*handle.ptr(), method, target_url, body, api_key);
}

HttpServer::HttpServer(RoutingEngine& engine) : engine_(engine) {}

namespace {

void send_http_response(int client_fd, const HttpResponse& resp, bool keep_alive = false) {
    std::ostringstream out;
    out << "HTTP/1.1 " << resp.status_code << " " << status_text(resp.status_code) << "\r\n"
        << "Content-Type: " << resp.content_type << "\r\n"
        << "Content-Length: " << resp.body.size() << "\r\n"
        << "X-Content-Type-Options: nosniff\r\n";
    if (keep_alive) {
        out << "Connection: keep-alive\r\n"
            << "Keep-Alive: timeout=1, max=100\r\n\r\n";
    } else {
        out << "Connection: close\r\n\r\n";
    }
    out << resp.body;
    const std::string wire = out.str();
    send_all(client_fd, wire.data(), wire.size());
}

void handle_client_socket(int client_fd, GraphStore& store, std::atomic<std::size_t>& queued_count) {
    timeval tv{};
    tv.tv_sec = 2;
    tv.tv_usec = 0;
    ::setsockopt(client_fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    ::setsockopt(client_fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
#ifdef SO_NOSIGPIPE
    int nosig = 1;
    ::setsockopt(client_fd, SOL_SOCKET, SO_NOSIGPIPE, &nosig, sizeof(nosig));
#endif

    constexpr int MAX_KEEPALIVE_REQUESTS = 100;
    std::string pending;
    char buf[8192];

    for (int req_idx = 0; req_idx < MAX_KEEPALIVE_REQUESTS; ++req_idx) {
        if (req_idx > 0 && pending.empty()) {
            // Never pin a worker thread on an idle keep-alive socket when work is waiting.
            if (queued_count.load(std::memory_order_relaxed) > 0) {
                break;
            }
            pollfd pfd{};
            pfd.fd = client_fd;
            pfd.events = POLLIN;
            int pr = ::poll(&pfd, 1, 25);
            if (pr <= 0 || !(pfd.revents & POLLIN)) {
                break;
            }
        }
        std::size_t header_end = std::string::npos;
        while ((header_end = pending.find("\r\n\r\n")) == std::string::npos) {
            ssize_t n = ::recv(client_fd, buf, sizeof(buf), 0);
            if (n <= 0) break;
            pending.append(buf, static_cast<std::size_t>(n));
            if (pending.size() > 65536) break;
        }

        header_end = pending.find("\r\n\r\n");
        if (header_end == std::string::npos) {
            break;
        }

        std::string header_block = pending.substr(0, header_end);
        std::string body = pending.substr(header_end + 4);
        pending.clear();

        // Parse Content-Length, Connection, X-API-Key, and X-Internal-Key (case-insensitive)
        std::size_t content_length = 0;
        bool bad_content_length = false;
        std::string api_key;
        std::string internal_key;
        std::string connection_hdr;
        {
            std::string lower_hdr = header_block;
            for (char& ch : lower_hdr) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            std::size_t cl_pos = lower_hdr.find("content-length:");
            if (cl_pos != std::string::npos) {
                std::size_t val_start = cl_pos + 15;
                std::size_t val_end = header_block.find("\r\n", val_start);
                std::string cl_str = (val_end == std::string::npos)
                                         ? header_block.substr(val_start)
                                         : header_block.substr(val_start, val_end - val_start);
                while (!cl_str.empty() && (cl_str.front() == ' ' || cl_str.front() == '\t')) {
                    cl_str.erase(cl_str.begin());
                }
                while (!cl_str.empty() && (cl_str.back() == ' ' || cl_str.back() == '\t')) {
                    cl_str.pop_back();
                }
                try {
                    if (cl_str.empty() || !std::all_of(cl_str.begin(), cl_str.end(),
                            [](unsigned char c) { return std::isdigit(c) != 0; })) {
                        bad_content_length = true;
                    } else {
                        content_length = static_cast<std::size_t>(std::stoull(cl_str));
                    }
                } catch (const std::exception&) {
                    bad_content_length = true;
                }
            }
            auto extract_header = [&](const std::string& lower_name) -> std::string {
                std::size_t pos = lower_hdr.find(lower_name);
                if (pos == std::string::npos) return "";
                std::size_t val_start = pos + lower_name.size();
                while (val_start < header_block.size() &&
                       (header_block[val_start] == ' ' || header_block[val_start] == '\t')) {
                    ++val_start;
                }
                std::size_t val_end = header_block.find("\r\n", val_start);
                return (val_end == std::string::npos)
                           ? header_block.substr(val_start)
                           : header_block.substr(val_start, val_end - val_start);
            };
            api_key = extract_header("x-api-key:");
            internal_key = extract_header("x-internal-key:");
            connection_hdr = extract_header("connection:");
            for (char& ch : connection_hdr) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        }

        HttpResponse resp;
        bool keep_alive = false;
        if (bad_content_length) {
            resp = HttpResponse{400, "application/json", "{\"error\":\"Invalid Content-Length\"}"};
        } else if (content_length > MAX_REQUEST_BODY_BYTES) {
            resp = HttpResponse{413, "application/json", "{\"error\":\"Payload too large\"}"};
        } else {
            while (body.size() < content_length) {
                ssize_t n = ::recv(client_fd, buf, sizeof(buf), 0);
                if (n <= 0) break;
                body.append(buf, static_cast<std::size_t>(n));
                if (body.size() > MAX_REQUEST_BODY_BYTES) break;
            }
            if (body.size() < content_length) {
                break;
            }
            if (body.size() > content_length) {
                pending = body.substr(content_length);
                body.resize(content_length);
            }

            std::istringstream hss(header_block);
            std::string method;
            std::string target_url;
            std::string version;
            hss >> method >> target_url >> version;

            keep_alive = (req_idx + 1 < MAX_KEEPALIVE_REQUESTS) &&
                         (queued_count.load(std::memory_order_relaxed) == 0) &&
                         ((version == "HTTP/1.1" && connection_hdr.find("close") == std::string::npos) ||
                          connection_hdr.find("keep-alive") != std::string::npos);

            std::string path_only = target_url;
            std::size_t qpos = target_url.find('?');
            if (qpos != std::string::npos) path_only = target_url.substr(0, qpos);

            if (path_only != "/api/health" && method != "OPTIONS" &&
                !is_authorized_internal(internal_key)) {
                resp = HttpResponse{401, "application/json", "{\"error\":\"Unauthorized\"}"};
            } else {
                resp = handle_http_request(store, method, target_url, body, api_key);
            }
        }

        send_http_response(client_fd, resp, keep_alive);
        if (!keep_alive) break;
    }
    ::close(client_fd);
}

} // namespace

bool HttpServer::serve(uint16_t port, const std::string& bind_addr) {
    std::signal(SIGPIPE, SIG_IGN);

    std::size_t max_dynamic = 64;
    if (const char* env = std::getenv("MAX_DYNAMIC_GRAPHS")) {
        try {
            max_dynamic = std::max<std::size_t>(1, std::min<std::size_t>(256, std::stoull(env)));
        } catch (...) {}
    }

    std::size_t num_workers = std::max<std::size_t>(
        4, std::min<std::size_t>(16, std::thread::hardware_concurrency()));
    if (const char* env = std::getenv("WORKER_THREADS")) {
        try {
            num_workers = std::max<std::size_t>(2, std::min<std::size_t>(64, std::stoull(env)));
        } catch (...) {}
    }
    std::size_t max_queue_size = 1024;
    if (const char* env = std::getenv("MAX_QUEUE_SIZE")) {
        try {
            max_queue_size = std::max<std::size_t>(64, std::min<std::size_t>(8192, std::stoull(env)));
        } catch (...) {}
    }
    int listen_backlog = 512;
    if (const char* env = std::getenv("LISTEN_BACKLOG")) {
        try {
            listen_backlog = std::max(64, std::min(4096, std::stoi(env)));
        } catch (...) {}
    }

    GraphStore store(engine_, max_dynamic);
    int server_fd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (server_fd < 0) return false;

    int opt = 1;
    ::setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    if (bind_addr == "0.0.0.0") {
        addr.sin_addr.s_addr = INADDR_ANY;
    } else if (::inet_pton(AF_INET, bind_addr.c_str(), &addr.sin_addr) != 1) {
        ::close(server_fd);
        return false;
    }

    if (::bind(server_fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0) {
        ::close(server_fd);
        return false;
    }
    if (::listen(server_fd, listen_backlog) < 0) {
        ::close(server_fd);
        return false;
    }

    std::mutex queue_mutex;
    std::condition_variable queue_cv;
    std::queue<int> conn_queue;
    std::atomic<std::size_t> queued_count{0};
    bool stopping = false;

    std::vector<std::thread> workers;
    workers.reserve(num_workers);
    for (std::size_t i = 0; i < num_workers; ++i) {
        workers.emplace_back([&]() {
            while (true) {
                int fd = -1;
                {
                    std::unique_lock<std::mutex> lock(queue_mutex);
                    queue_cv.wait(lock, [&]() { return stopping || !conn_queue.empty(); });
                    if (stopping && conn_queue.empty()) return;
                    fd = conn_queue.front();
                    conn_queue.pop();
                    queued_count.store(conn_queue.size(), std::memory_order_relaxed);
                }
                handle_client_socket(fd, store, queued_count);
            }
        });
    }

    std::cout << "RouteWise CATCHUp server listening on http://" << bind_addr << ":" << port
              << " (" << num_workers << " workers, max_queue=" << max_queue_size
              << ", backlog=" << listen_backlog
              << ", max_dynamic=" << max_dynamic << ")\n";

    while (true) {
        int client_fd = ::accept(server_fd, nullptr, nullptr);
        if (client_fd < 0) continue;

        bool enqueued = false;
        {
            std::lock_guard<std::mutex> lock(queue_mutex);
            if (conn_queue.size() < max_queue_size) {
                conn_queue.push(client_fd);
                queued_count.store(conn_queue.size(), std::memory_order_relaxed);
                enqueued = true;
            }
        }
        if (enqueued) {
            queue_cv.notify_one();
        } else {
            send_http_response(client_fd,
                               HttpResponse{503, "application/json", "{\"error\":\"Server busy\"}"});
            ::close(client_fd);
        }
    }

    {
        std::lock_guard<std::mutex> lock(queue_mutex);
        stopping = true;
    }
    queue_cv.notify_all();
    for (auto& w : workers) w.join();
    ::close(server_fd);
    return true;
}

} // namespace catchup
