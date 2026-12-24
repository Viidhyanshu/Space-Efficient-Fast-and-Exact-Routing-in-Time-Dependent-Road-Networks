import type { AlternativeRoute, RoadArc, RoadNode } from "@/types/routing";

const API_BASE = process.env.NEXT_PUBLIC_API_URL ?? "http://localhost:8080";

export interface EngineStats {
  graph_id?: string;
  nodes: number;
  arcs: number;
  cch_edges: number;
  cch_arcs: number;
  relevant_cch_arcs: number;
  total_expansions: number;
  expansion_memory_bytes: number;
  phase1_time_ms: number;
  customization_time_ms: number;
  beta: number;
  epsilon: number;
  bounds?: {
    min_lat: number;
    max_lat: number;
    min_lon: number;
    max_lon: number;
  };
}

export interface RouteResponse {
  found: boolean;
  departure_time: number;
  arrival_time: number;
  travel_time: number;
  queue_pops: number;
  evaluated_ttfs: number;
  execution_time_ms: number;
  baseline_time_ms?: number;
  baseline_queue_pops?: number;
  speedup?: number;
  nodes: number[];
  coordinates: [number, number][];
}

export interface ProfileBreakpoint {
  t: number;
  d: number;
}

export interface ProfileSwitch {
  start_time: number;
  end_time: number;
  coordinates: [number, number][];
}

export interface ProfileResponse {
  found: boolean;
  distinct_paths: number;
  min_travel_time: number;
  max_travel_time: number;
  corridor_time_ms: number;
  reconstruct_time_ms: number;
  contract_time_ms: number;
  extract_time_ms: number;
  total_time_ms: number;
  breakpoints: ProfileBreakpoint[];
  path_switches: ProfileSwitch[];
}

export interface IntervalResponse {
  found: boolean;
  window_start: number;
  window_end: number;
  best_departure_time: number;
  best_arrival_time: number;
  min_travel_time: number;
  max_travel_time_in_window: number;
  execution_time_ms: number;
  coordinates: [number, number][];
}

export interface GraphResponse {
  nodes: RoadNode[];
  arcs: RoadArc[];
}

async function getJson<T>(path: string): Promise<T> {
  const res = await fetch(`${API_BASE}${path}`);
  if (!res.ok) {
    throw new Error(`API ${path} failed (${res.status})`);
  }
  return (await res.json()) as T;
}

export async function fetchStats(): Promise<EngineStats> {
  return getJson<EngineStats>("/api/stats");
}

function withGraphId(path: string, graphId?: string | null): string {
  if (!graphId) return path;
  const sep = path.includes("?") ? "&" : "?";
  return `${path}${sep}graph_id=${encodeURIComponent(graphId)}`;
}

export async function fetchGraph(graphId?: string | null): Promise<GraphResponse> {
  return getJson<GraphResponse>(withGraphId("/api/graph", graphId));
}

export interface OsmLoadResult {
  graphId: string | null;
  stats: EngineStats | null;
  alternatives: AlternativeRoute[];
}

export async function fetchAlternatives(
  srcLat: number,
  srcLon: number,
  dstLat: number,
  dstLon: number
): Promise<AlternativeRoute[]> {
  try {
    const res = await fetch(
      `/api/osm-graph?mode=alternatives&srcLat=${srcLat}&srcLon=${srcLon}&dstLat=${dstLat}&dstLon=${dstLon}`
    );
    if (!res.ok) return [];
    const data = (await res.json()) as { alternatives?: AlternativeRoute[] };
    return data.alternatives ?? [];
  } catch {
    return [];
  }
}

export async function loadOsmGraph(
  srcLat: number,
  srcLon: number,
  dstLat: number,
  dstLon: number,
  skipAlts = false
): Promise<OsmLoadResult> {
  try {
    const res = await fetch(
      `/api/osm-graph?srcLat=${srcLat}&srcLon=${srcLon}&dstLat=${dstLat}&dstLon=${dstLon}${skipAlts ? "&skipAlts=1" : ""}`
    );
    if (!res.ok) return { graphId: null, stats: null, alternatives: [] };
    const data = (await res.json()) as {
      ok?: boolean;
      graph_id?: string | null;
      stats?: EngineStats;
      alternatives?: AlternativeRoute[];
    };
    return {
      graphId: data.graph_id ?? data.stats?.graph_id ?? null,
      stats: data.stats ?? null,
      alternatives: data.alternatives ?? [],
    };
  } catch {
    return { graphId: null, stats: null, alternatives: [] };
  }
}

export async function fetchRoute(
  srcLat: number,
  srcLon: number,
  dstLat: number,
  dstLon: number,
  depSec: number,
  graphId?: string | null
): Promise<RouteResponse> {
  return getJson<RouteResponse>(
    withGraphId(
      `/api/route?src_lat=${srcLat}&src_lon=${srcLon}&dst_lat=${dstLat}&dst_lon=${dstLon}&dep=${depSec}&compare=0`,
      graphId
    )
  );
}

export async function fetchProfile(
  srcLat: number,
  srcLon: number,
  dstLat: number,
  dstLon: number,
  graphId?: string | null
): Promise<ProfileResponse> {
  return getJson<ProfileResponse>(
    withGraphId(
      `/api/profile?src_lat=${srcLat}&src_lon=${srcLon}&dst_lat=${dstLat}&dst_lon=${dstLon}`,
      graphId
    )
  );
}

export async function fetchInterval(
  srcLat: number,
  srcLon: number,
  dstLat: number,
  dstLon: number,
  startSec: number,
  endSec: number,
  graphId?: string | null
): Promise<IntervalResponse> {
  return getJson<IntervalResponse>(
    withGraphId(
      `/api/interval?src_lat=${srcLat}&src_lon=${srcLon}&dst_lat=${dstLat}&dst_lon=${dstLon}&start=${startSec}&end=${endSec}`,
      graphId
    )
  );
}

export async function updateTraffic(
  arcId: number,
  multiplier: number,
  graphId?: string | null
): Promise<EngineStats> {
  const qs = graphId ? `?graph_id=${encodeURIComponent(graphId)}` : "";
  const res = await fetch(`/api/traffic/update${qs}`, {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify({ arc: arcId, multiplier }),
  });
  if (!res.ok) {
    throw new Error(`Traffic update failed (${res.status})`);
  }
  return (await res.json()) as EngineStats;
}
