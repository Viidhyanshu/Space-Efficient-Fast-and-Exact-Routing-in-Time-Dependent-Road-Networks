# RouteWise — CATCHUp Time-Dependent Routing Engine

A full-stack C++20 and Next.js implementation of **CATCHUp** (*Customizable Approximated Time-dependent Contraction Hierarchies through Unpacking*), based on the research paper:

> **Space-Efficient, Fast and Exact Routing in Time-Dependent Road Networks**  
> Ben Strasser, Dorothea Wagner, Tim Zeitz (2021)

---

## Architecture & Paper Mapping

| Component | Paper Section | Implementation |
| --- | --- | --- |
| Periodic PLF (`Breakpoint` 16B, `evaluate`, `is_fifo`, `enforce_fifo`, `link`, `merge`, `departure_for_arrival`, `approximate_bounds`) | §2.1, §2.3 | [`backend/include/graph/plf.hpp`](backend/include/graph/plf.hpp), [`backend/src/graph/plf.cpp`](backend/src/graph/plf.cpp) |
| Time-Dependent Graph & `EVAL` | §2.1 | [`backend/include/graph/td_graph.hpp`](backend/include/graph/td_graph.hpp), [`backend/src/graph/td_graph.cpp`](backend/src/graph/td_graph.cpp) |
| `TD-Dijkstra` & `TD-Profile-Dijkstra` Oracles | §2.1 | [`backend/src/algorithms/td_dijkstra.cpp`](backend/src/algorithms/td_dijkstra.cpp), [`backend/src/algorithms/td_profile_dijkstra.cpp`](backend/src/algorithms/td_profile_dijkstra.cpp) |
| 16-byte `Expansion` Triples & `CCHGraph` Supergraph | §2.2 | [`backend/include/cch/cch_graph.hpp`](backend/include/cch/cch_graph.hpp), [`backend/src/cch/cch_graph.cpp`](backend/src/cch/cch_graph.cpp) |
| Phase 1: Minimum-Degree & Iterative FlowCutter Inertial Nested Dissection | §2.2 | [`backend/src/cch/contraction_order.cpp`](backend/src/cch/contraction_order.cpp) |
| Phase 2: Precustomization, Algorithm 1 (`LowerTriangleRelax`), & Parallel `customize_cch` | §2.3 (Algs 1, 5) | [`backend/src/cch/cch_customization.cpp`](backend/src/cch/cch_customization.cpp) |
| Algorithms 2–4 (`Eval`, `Unpack`, Interval `ReconstructTravelTimeFunction`) | §2.3–§2.4 (Algs 2–4) | [`backend/src/cch/cch_ops.cpp`](backend/src/cch/cch_ops.cpp) |
| Phase 3: `CCH-EA` Query (Elimination-Tree Corridor, A\*, One-Level Lazy Unpacking) | §2.4.1 | [`backend/src/algorithms/cch_ea.cpp`](backend/src/algorithms/cch_ea.cpp) |
| Phase 3: `CCH-Profile` (Elimination-Tree Corridor, Rank-Order `s–t` Shortcut Contraction, Alg 6 `UNPACKPATHS`/`COMBINE`) & `CCH-Interval` | §2.4.2 (Alg 6) | [`backend/src/algorithms/cch_profile.cpp`](backend/src/algorithms/cch_profile.cpp) |
| Road Network Ingestion (DIMACS `.gr`/`.co`/`.td`, CSV, OSM Overpass JSON, Synthetic Grid) | — | [`backend/src/utils/network_loader.cpp`](backend/src/utils/network_loader.cpp) |
| HTTP Server & `RoutingEngine` Facade | — | [`backend/src/api/routing_engine.cpp`](backend/src/api/routing_engine.cpp), [`backend/src/api/http_server.cpp`](backend/src/api/http_server.cpp) |
| Interactive MapLibre GL JS Frontend | — | [`frontend/src/app/page.tsx`](frontend/src/app/page.tsx), [`frontend/src/components/CatchupPanel/CatchupPanel.tsx`](frontend/src/components/CatchupPanel/CatchupPanel.tsx) |

---

## Quick Start

### 1. Build & Test Backend (C++20)

```bash
cd backend
make all
make test
```

Run the CATCHUp benchmark suite (`CCH-EA` vs `TD-Dijkstra`, 4-stage `CCH-Profile` Table-4 breakdown, and 16B `Expansion` memory footprint):

```bash
cd backend
make bench
```

### 2. Start the Routing Server

```bash
cd backend
./bin/routing_engine --port 8080 --grid 12 12
# Or load a real road network (DIMACS, CSV, or OSM Overpass JSON):
# ./bin/routing_engine --port 8080 --dimacs graph.gr coords.co profiles.td
# ./bin/routing_engine --port 8080 --csv nodes.csv edges.csv
# ./bin/routing_engine --port 8080 --osm osm_export.json
```

Available REST endpoints:
- `GET /api/health` — Engine status
- `GET /api/stats` — Nodes, arcs, CCH edges, 16-byte `Expansion` count & memory, Phase 1 & Phase 2 timings
- `GET /api/graph` — Road network nodes and arcs
- `GET /api/route?src_lat=...&src_lon=...&dst_lat=...&dst_lon=...&dep=28800&compare=1` — `CCH-EA` query + `TD-Dijkstra` baseline comparison
- `GET /api/profile?src_lat=...&src_lon=...&dst_lat=...&dst_lon=...` — 24h `CCH-Profile` PLF & path switches
- `GET /api/interval?src_lat=...&src_lon=...&dst_lat=...&dst_lon=...&start=0&end=86400` — Optimal departure-time window query
- `POST /api/traffic/update` — Live congestion multiplier (`{"arc":0,"multiplier":3.0}`) + Phase 2 re-customization

### 3. Start the Frontend

```bash
cd frontend
npm install
npm run dev
```

Open `http://localhost:3000` in your browser, open **Directions**, pick an Origin & Destination on the map, scrub the 24-hour departure slider, inspect the 24h travel-time profile chart, and test live 3× traffic incident re-customization.
