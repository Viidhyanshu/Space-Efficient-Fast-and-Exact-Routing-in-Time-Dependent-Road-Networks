# RouteWise — CATCHUp Time-Dependent Routing Engine

A full-stack **C++20** and **Next.js** implementation of **CATCHUp** (*Customizable Approximated Time-dependent Contraction Hierarchies through Unpacking*), based on the research paper:

> **Space-Efficient, Fast and Exact Routing in Time-Dependent Road Networks**  
> Ben Strasser, Dorothea Wagner, Tim Zeitz (2021)

RouteWise computes **exact** time-dependent earliest-arrival routes (`CCH-EA`), full 24-hour travel-time profiles with exact path switches (`CCH-Profile`), and optimal departure-time windows (`CCH-Interval`) over periodic piecewise-linear travel-time functions (PLFs), while keeping the CCH index compact via **16-byte `Expansion` triples**.

---

## System Architecture

```mermaid
flowchart LR
    subgraph Input["1. Network Ingestion"]
        G["TD Graph + PLFs<br/>(DIMACS / CSV / OSM / Grid)"]
    end

    subgraph P1["2. Phase 1: Preprocessing (Metric-Independent)"]
        ND["Iterative FlowCutter<br/>Nested Dissection"]
        CCH["Bidirected CCH Supergraph<br/>+ Elimination Tree"]
        ND --> CCH
    end

    subgraph P2["3. Phase 2: Parallel Customization"]
        PRE["Basic + Perfect<br/>Scalar Precustomization"]
        REL["LowerTriangleRelax<br/>+ Douglas-Peucker Bounds"]
        REC["Interval-Restricted<br/>Expansion Finalization"]
        PRE --> REL --> REC
    end

    subgraph P3["4. Phase 3: Exact Queries"]
        EA["CCH-EA<br/>Elimination-Tree A* + Lazy Unpack"]
        PROF["CCH-Profile & Interval<br/>s-t Contraction + Alg 6 Combine"]
    end

    G --> P1 --> P2 --> P3
```

---

## Space-Efficient Index Design

Unlike naive time-dependent CH implementations that permanently store full piecewise-linear functions on every shortcut, `CCHArc` discards all temporary `ArcWorkingState` PLFs once an arc's last-use elimination-tree level is processed and retains only:

* **Scalar bounds:** `min_tt` and `max_tt`
* **16-byte `Expansion` triples:** `(first_arc, second_arc, start_time)` — distinguishing original arcs (`second_arc == INVALID_ARC`) from lower triangles `{u, w, v}` (`static_assert(sizeof(Expansion) == 16)`)

```mermaid
xychart-beta
    title "Index Footprint: Input PLFs vs 16B Expansion Index (KB)"
    x-axis ["10x10 (100N)", "20x20 (400N)", "30x30 (900N)", "50x50 (2500N)"]
    y-axis "Memory (KB)" 0 --> 4000
    bar [141.75, 606.75, 1380.00, 3891.75]
    bar [25.03, 161.20, 487.48, 2011.03]
```

*(First bar = total input PLF breakpoint memory; second bar = 16-byte `Expansion` index memory. Across `10×10` to `50×50` grids, **74.5%–88.9%** of relevant CCH arcs require only a single expansion.)*

---

## Phase 1: Contraction Order & CCH Supergraph

`contraction_order.cpp` computes a nested dissection ordering using **iterative FlowCutter** over 4 inertial geographic projections (`0°`, `90°`, `45°`, `-45°`):

```mermaid
flowchart TD
    A["Subgraph V (|V| > base_threshold)"] --> B["Project onto 4 Inertial Axes<br/>(lon * cos(lat), lat)"]
    B --> C["Seed S (outer 1/6) & T (opposite 1/6)"]
    C --> D["Incremental Dinic Max-Flow / Min Vertex Cut"]
    D --> E{"Balanced or<br/>max iters?"}
    E -- No --> F["Absorb smaller side + piercing node"]
    F --> D
    E -- Yes --> G["Pick Pareto-optimal cut<br/>min sep / min(|L|, |R|)"]
    G --> H["Recurse on Left & Right;<br/>Order Separator Last (Min-Degree)"]
```

`CCHGraph::build` then performs symbolic contraction by propagating upward neighbors to the lowest-ranked upward neighbor `w_min`, recording `elim_parent_` (`w_min`) to form the **elimination tree**.

---

## Phase 2: Parallel Customization & Interval Reconstruction

Customization runs in two scalar passes followed by parallel bottom-up PLF customization across independent nodes at each elimination-tree level:

```mermaid
flowchart TD
    S1["1. Basic Precustomization (bottom-up min/max)"] --> S2["2. Perfect Precustomization (top-down upper-triangle pruning)"]
    S2 --> S3["3. Elimination-Tree Level Loop (parallel per level)"]
    S3 --> S4["Sort lower triangles by b_uw + b_wv"]
    S4 --> S5["LowerTriangleRelax + deferred 2*beta Douglas-Peucker"]
    S5 --> S6["Tighten to beta & finalize_arc_expansions<br/>(reconstruct only overlapping bands)"]
    S6 --> S7["Release ArcWorkingState PLFs at last-use level"]
```

---

## Phase 3: Exact Query Algorithms

### `CCH-EA` (Earliest-Arrival Query)
```mermaid
flowchart LR
    Q1["Walk s & t up elim_parent_<br/>(no priority queues)"] --> Q2["Compute bwd_min/max<br/>& best_upper"]
    Q2 --> Q3["Upward A* potential<br/>up_to_target[u]"]
    Q3 --> Q4["Unified Corridor A*<br/>One-Level Lazy Unpacking"]
    Q4 --> Q5["Unpack optimal path<br/>to original arcs"]
```

### `CCH-Profile` (24-Hour Travel-Time Profile & Path Switches)
1. **Corridor Extraction:** Elimination-tree ancestor walks + backward/forward bound pruning (`extract_corridor`).
2. **Lazy Bound-Pruned `s–t` Contraction:** Contracts intermediate corridor nodes in ascending rank order directly into a virtual `s–t` shortcut, skipping dominated branches via `[min_tt, max_tt]` and reconstructing CCH profiles on demand via flat `ProfileCache`.
3. **Algorithm 6 (`UNPACKPATHS` / `COMBINE`):** Recursively unpacks `s–t` and CCH `Expansion` intervals using `departure_for_arrival`, capturing all path switches even inside collinear PLF segments.

---

## Benchmark Results

Measured with `cd backend && make bench` (`-O3`, synthetic city grids with 24-breakpoint rush-hour PLFs and arterial bypasses):

| Network | Nodes / Arcs | CCH Edges | Customize (ms) | Expansions | Index vs Input (KB) | Single-Exp Arcs | `CCH-EA` vs `TD-Dijkstra` |
| --- | --- | --- | --- | --- | --- | --- | --- |
| Grid 10×10 (`beta=1000`) | 100 / 378 | 629 | 19.66 ms | 1,602 | 25.03 / 141.75 | 88.87% | 0.02 ms / 0.01 ms |
| Grid 20×20 (`beta=1000`) | 400 / 1,618 | 3,693 | 261.83 ms | 10,317 | 161.20 / 606.75 | 85.48% | 0.05 ms / 0.05 ms |
| Grid 30×30 (`beta=1000`) | 900 / 3,680 | 9,974 | 1,517.98 ms | 31,199 | 487.48 / 1,380.00 | 80.50% | 0.13 ms / 0.10 ms |
| Grid 30×30 (`beta=8`) | 900 / 3,680 | 9,974 | 5,898.56 ms | 31,199 | 487.48 / 1,380.00 | 80.50% | 0.16 ms / 0.09 ms |
| Grid 50×50 (`beta=1000`) | 2,500 / 10,378 | 34,274 | 15,762.87 ms | 128,706 | 2,011.03 / 3,891.75 | 74.47% | 1.29 ms / 0.40 ms |

```mermaid
xychart-beta
    title "Phase 2 Customization Time Across Grid Sizes (ms)"
    x-axis ["10x10", "20x20", "30x30", "50x50"]
    y-axis "Time (ms)" 0 --> 16500
    line [19.66, 261.83, 1517.98, 15762.87]
```

*(Note: on small 100–2,500 node grids, `TD-Dijkstra` already finishes in `<0.5 ms`; CATCHUp's query speedups appear on larger real-world road networks, which can be loaded directly via `--dimacs`, `--csv`, or `--osm`.)*

---

## Architecture & Paper Mapping

| Component | Paper Section | Implementation |
| --- | --- | --- |
| Periodic PLF (`Breakpoint` 16B, `evaluate`, `is_fifo`, `enforce_fifo`, `link`, `merge`, `departure_for_arrival`, `approximate_bounds`, interval slicing) | §2.1, §2.3 | [`backend/include/graph/plf.hpp`](backend/include/graph/plf.hpp), [`backend/src/graph/plf.cpp`](backend/src/graph/plf.cpp) |
| Time-Dependent Graph & `EVAL` | §2.1 | [`backend/include/graph/td_graph.hpp`](backend/include/graph/td_graph.hpp), [`backend/src/graph/td_graph.cpp`](backend/src/graph/td_graph.cpp) |
| `TD-Dijkstra` & `TD-Profile-Dijkstra` Oracles | §2.1 | [`backend/src/algorithms/td_dijkstra.cpp`](backend/src/algorithms/td_dijkstra.cpp), [`backend/src/algorithms/td_profile_dijkstra.cpp`](backend/src/algorithms/td_profile_dijkstra.cpp) |
| 16-byte `Expansion` Triples & `CCHGraph` Supergraph + Elimination Tree | §2.2 | [`backend/include/cch/cch_graph.hpp`](backend/include/cch/cch_graph.hpp), [`backend/src/cch/cch_graph.cpp`](backend/src/cch/cch_graph.cpp) |
| Phase 1: Minimum-Degree & Iterative FlowCutter Inertial Nested Dissection | §2.2 | [`backend/src/cch/contraction_order.cpp`](backend/src/cch/contraction_order.cpp) |
| Phase 2: Precustomization, Algorithm 1 (`LowerTriangleRelax`), & Parallel `customize_cch` | §2.3 (Algs 1, 5) | [`backend/src/cch/cch_customization.cpp`](backend/src/cch/cch_customization.cpp) |
| Algorithms 2–4 (`Eval`, `Unpack`, Interval `ReconstructTravelTimeFunction`, Flat `ProfileCache`) | §2.3–§2.4 (Algs 2–4) | [`backend/src/cch/cch_ops.cpp`](backend/src/cch/cch_ops.cpp) |
| Phase 3: `CCH-EA` Query (Elimination-Tree Corridor, A\*, One-Level Lazy Unpacking) | §2.4.1 | [`backend/src/algorithms/cch_ea.cpp`](backend/src/algorithms/cch_ea.cpp) |
| Phase 3: `CCH-Profile` (Elimination-Tree Corridor, Rank-Order `s–t` Shortcut Contraction, Alg 6 `UNPACKPATHS`/`COMBINE`) & `CCH-Interval` | §2.4.2 (Alg 6) | [`backend/src/algorithms/cch_profile.cpp`](backend/src/algorithms/cch_profile.cpp) |
| Road Network Ingestion (DIMACS `.gr`/`.co`/`.td`, CSV, OSM Overpass JSON, Synthetic Grid) | — | [`backend/src/utils/network_loader.cpp`](backend/src/utils/network_loader.cpp) |
| HTTP Server & `RoutingEngine` Facade | — | [`backend/src/api/routing_engine.cpp`](backend/src/api/routing_engine.cpp), [`backend/src/api/http_server.cpp`](backend/src/api/http_server.cpp) |
| Interactive MapLibre GL JS Frontend | — | [`frontend/src/app/page.tsx`](frontend/src/app/page.tsx), [`frontend/src/components/CatchupPanel/CatchupPanel.tsx`](frontend/src/components/CatchupPanel/CatchupPanel.tsx) |

---

## Quick Start

### 1. Build, Test & Benchmark (C++20)

```bash
cd backend
make all
make test     # Runs all 24 unit & stress tests
make bench    # Runs the benchmark suite
```

Run `benchmark_catchup` on custom grids or real-world road networks:

```bash
cd backend
./bin/benchmark_catchup --grid 30 30 --beta 8
./bin/benchmark_catchup --dimacs path/to/USA-road-t.NY.gr path/to/USA-road-d.NY.co [profiles.td]
./bin/benchmark_catchup --csv nodes.csv edges.csv
./bin/benchmark_catchup --osm osm_export.json
```

### 2. Start the Routing Server

```bash
cd backend
./bin/routing_engine --port 8080 --grid 12 12
# Or load a real road network:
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
