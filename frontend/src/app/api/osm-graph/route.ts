import { NextRequest, NextResponse } from "next/server";
import type { AlternativeRoute, RouteStep } from "@/types/routing";

const API_BASE = process.env.NEXT_PUBLIC_API_URL ?? "http://localhost:8080";
const ADMIN_API_KEY = process.env.ADMIN_API_KEY ?? "";

function backendLoadHeaders(): Record<string, string> {
  const h: Record<string, string> = { "Content-Type": "text/plain" };
  if (ADMIN_API_KEY) h["X-API-Key"] = ADMIN_API_KEY;
  return h;
}

interface OverpassNode {
  type: "node";
  id: number;
  lat: number;
  lon: number;
}

interface OverpassWay {
  type: "way";
  id: number;
  nodes: number[];
  tags?: Record<string, string>;
}

type OverpassElement = OverpassNode | OverpassWay;

function haversineMeters(lat1: number, lon1: number, lat2: number, lon2: number): number {
  const toRad = (d: number) => (d * Math.PI) / 180;
  const dLat = toRad(lat2 - lat1);
  const dLon = toRad(lon2 - lon1);
  const a =
    Math.sin(dLat / 2) ** 2 +
    Math.cos(toRad(lat1)) * Math.cos(toRad(lat2)) * Math.sin(dLon / 2) ** 2;
  return 6371000 * 2 * Math.atan2(Math.sqrt(a), Math.sqrt(1 - a));
}

function speedForHighway(hw?: string): number {
  switch (hw) {
    case "motorway":
    case "motorway_link":
      return 22.0; // ~80 km/h
    case "trunk":
    case "trunk_link":
      return 18.0; // ~65 km/h
    case "primary":
    case "primary_link":
      return 15.0; // ~54 km/h
    case "secondary":
    case "secondary_link":
      return 12.5; // ~45 km/h
    case "tertiary":
    case "tertiary_link":
      return 10.0; // ~36 km/h
    default:
      return 8.0; // ~29 km/h
  }
}

const bboxCache = new Map<string, string>();
const altCache = new Map<string, AlternativeRoute[]>();

interface OsrmStep {
  name?: string;
  ref?: string;
  distance: number;
  duration: number;
  maneuver?: {
    type?: string;
    modifier?: string;
  };
}

interface OsrmRoute {
  duration: number;
  distance: number;
  legs?: { summary?: string; steps?: OsrmStep[] }[];
  geometry: {
    coordinates: [number, number][];
  };
}

function formatStepInstruction(step: OsrmStep): string {
  const type = step.maneuver?.type ?? "continue";
  const mod = step.maneuver?.modifier ? step.maneuver.modifier.replace(/-/g, " ") : "";
  const road = step.name || step.ref || "";
  const onto = road ? ` onto ${road}` : "";

  switch (type) {
    case "depart":
      return road ? `Head ${mod || "forward"} on ${road}` : `Depart ${mod || "forward"}`;
    case "arrive":
      return "Arrive at destination";
    case "turn":
      return `Turn ${mod || "ahead"}${onto}`;
    case "new name":
    case "continue":
      return `Continue${mod ? ` ${mod}` : ""}${onto}`;
    case "merge":
      return `Merge ${mod}${onto}`;
    case "on ramp":
    case "off ramp":
      return `Take ramp ${mod}${onto}`;
    case "fork":
      return `Keep ${mod || "ahead"} at fork${onto}`;
    case "roundabout":
    case "rotary":
      return `Enter roundabout${onto}`;
    default:
      return `${type}${mod ? ` ${mod}` : ""}${onto}`;
  }
}

async function fetchOsrmAlternatives(
  srcLat: number,
  srcLon: number,
  dstLat: number,
  dstLon: number
): Promise<AlternativeRoute[]> {
  const key = `${srcLat.toFixed(3)},${srcLon.toFixed(3)}->${dstLat.toFixed(3)},${dstLon.toFixed(3)}`;
  const cached = altCache.get(key);
  if (cached) return cached;

  try {
    const url = `https://router.project-osrm.org/route/v1/driving/${srcLon},${srcLat};${dstLon},${dstLat}?alternatives=true&steps=true&overview=full&geometries=geojson`;
    const res = await fetch(url, {
      headers: { "User-Agent": "RouteWise-CATCHUp/1.0", Accept: "application/json" },
      signal: AbortSignal.timeout(12000),
    });
    if (!res.ok) return [];
    const data = (await res.json()) as { code?: string; routes?: OsrmRoute[] };
    if (data.code !== "Ok" || !data.routes) return [];

    const alts: AlternativeRoute[] = data.routes.map((r, idx) => {
      const leg = r.legs?.[0];
      const steps: RouteStep[] = (leg?.steps ?? []).map((st) => ({
        instruction: formatStepInstruction(st),
        roadName: st.name || st.ref || "",
        maneuverType: st.maneuver?.type ?? "continue",
        modifier: st.maneuver?.modifier,
        distanceMeters: st.distance,
        durationSec: st.duration,
      }));
      return {
        summary: leg?.summary ? `via ${leg.summary}` : idx === 0 ? "Fastest route" : `Alternative ${idx}`,
        distanceMeters: r.distance,
        durationSec: r.duration,
        coordinates: r.geometry.coordinates,
        steps,
      };
    });

    altCache.set(key, alts);
    return alts;
  } catch {
    return [];
  }
}

async function fetchOsrmCorridorGraph(
  srcLat: number,
  srcLon: number,
  dstLat: number,
  dstLon: number,
  minStepMeters: number
): Promise<string | null> {
  try {
    const url = `https://router.project-osrm.org/route/v1/driving/${srcLon},${srcLat};${dstLon},${dstLat}?alternatives=true&overview=full&geometries=geojson`;
    const res = await fetch(url, {
      headers: { "User-Agent": "RouteWise-CATCHUp/1.0", Accept: "application/json" },
      signal: AbortSignal.timeout(15000),
    });
    if (!res.ok) return null;
    const data = (await res.json()) as { code?: string; routes?: OsrmRoute[] };
    if (data.code !== "Ok" || !data.routes || data.routes.length === 0) return null;

    const nodes: { lat: number; lon: number }[] = [];
    const coordToId = new Map<string, number>();
    const getOrAdd = (lon: number, lat: number): number => {
      const key = `${lat.toFixed(5)},${lon.toFixed(5)}`;
      const existing = coordToId.get(key);
      if (existing !== undefined) return existing;
      const id = nodes.length;
      nodes.push({ lat, lon });
      coordToId.set(key, id);
      return id;
    };

    const arcLines: string[] = [];
    const seenArc = new Set<string>();

    data.routes.forEach((route, rIdx) => {
      const coords = route.geometry.coordinates;
      if (coords.length < 2) return;
      const avgSpeed = Math.max(8.0, route.distance / Math.max(1.0, route.duration));
      const factor = rIdx === 0 ? 1.15 : 0.75; // Route 0 heavier rush-hour peak, alt route steadier

      const decimated: [number, number][] = [coords[0]];
      let last = coords[0];
      for (let i = 1; i + 1 < coords.length; i++) {
        if (haversineMeters(last[1], last[0], coords[i][1], coords[i][0]) >= minStepMeters) {
          decimated.push(coords[i]);
          last = coords[i];
        }
      }
      decimated.push(coords[coords.length - 1]);

      for (let i = 0; i + 1 < decimated.length; i++) {
        const [lon1, lat1] = decimated[i];
        const [lon2, lat2] = decimated[i + 1];
        const u = getOrAdd(lon1, lat1);
        const v = getOrAdd(lon2, lat2);
        if (u === v) continue;

        const dist = Math.max(5.0, haversineMeters(lat1, lon1, lat2, lon2));
        const ff = dist / avgSpeed;
        const d0 = ff.toFixed(2);
        const dM = (ff * (1.0 + 0.65 * factor)).toFixed(2);
        const dMid = (ff * 1.1).toFixed(2);
        const dE = (ff * (1.0 + 0.85 * factor)).toFixed(2);
        const prof = `5 0 ${d0} 30600 ${dM} 43200 ${dMid} 64800 ${dE} 79200 ${d0}`;

        if (!seenArc.has(`${u}->${v}`)) {
          seenArc.add(`${u}->${v}`);
          arcLines.push(`${u} ${v} ${prof}`);
        }
        if (!seenArc.has(`${v}->${u}`)) {
          seenArc.add(`${v}->${u}`);
          arcLines.push(`${v} ${u} ${prof}`);
        }
      }
    });

    if (nodes.length < 2 || arcLines.length === 0) return null;
    const lines = [`${nodes.length} ${arcLines.length}`];
    for (let i = 0; i < nodes.length; i++) {
      lines.push(`${i} ${nodes[i].lat.toFixed(6)} ${nodes[i].lon.toFixed(6)}`);
    }
    lines.push(...arcLines);
    return lines.join("\n");
  } catch {
    return null;
  }
}

export async function GET(req: NextRequest) {
  const { searchParams } = new URL(req.url);
  const srcLat = Number(searchParams.get("srcLat"));
  const srcLon = Number(searchParams.get("srcLon"));
  const dstLat = Number(searchParams.get("dstLat"));
  const dstLon = Number(searchParams.get("dstLon"));

  if (
    !Number.isFinite(srcLat) ||
    !Number.isFinite(srcLon) ||
    !Number.isFinite(dstLat) ||
    !Number.isFinite(dstLon)
  ) {
    return NextResponse.json({ error: "Invalid coordinates" }, { status: 400 });
  }

  const mode = searchParams.get("mode");
  if (mode === "alternatives") {
    const alternatives = await fetchOsrmAlternatives(srcLat, srcLon, dstLat, dstLon);
    return NextResponse.json({ ok: true, alternatives });
  }

  const skipAlts = searchParams.get("skipAlts") === "1";

  const spanLat = Math.abs(dstLat - srcLat);
  const spanLon = Math.abs(dstLon - srcLon);
  const pad = Math.max(0.025, Math.min(0.06, Math.max(spanLat, spanLon) * 0.2));

  const south = Math.min(srcLat, dstLat) - pad;
  const north = Math.max(srcLat, dstLat) + pad;
  const west = Math.min(srcLon, dstLon) - pad;
  const east = Math.max(srcLon, dstLon) + pad;

  const isWide = Math.max(spanLat, spanLon) > 0.1;
  const highwayRegex = isWide
    ? "motorway|motorway_link|trunk|trunk_link|primary|primary_link|secondary|secondary_link|tertiary"
    : "motorway|motorway_link|trunk|trunk_link|primary|primary_link|secondary|secondary_link|tertiary|unclassified|residential";

  const isIntercity = Math.max(spanLat, spanLon) > 0.45;
  const cacheKey = isIntercity
    ? `od:${srcLat.toFixed(3)},${srcLon.toFixed(3)}->${dstLat.toFixed(3)},${dstLon.toFixed(3)}`
    : `${south.toFixed(2)},${west.toFixed(2)},${north.toFixed(2)},${east.toFixed(2)}:${isWide}`;
  const altsPromise = skipAlts
    ? Promise.resolve([] as AlternativeRoute[])
    : fetchOsrmAlternatives(srcLat, srcLon, dstLat, dstLon);

  const cachedPayload = bboxCache.get(cacheKey);
  if (cachedPayload) {
    const [loadRes, alternatives] = await Promise.all([
      fetch(`${API_BASE}/api/graph/load`, {
        method: "POST",
        headers: backendLoadHeaders(),
        body: cachedPayload,
      }),
      altsPromise,
    ]);
    if (loadRes.ok) {
      const stats = (await loadRes.json()) as { graph_id?: string };
      return NextResponse.json({
        ok: true,
        cached: true,
        graph_id: stats.graph_id ?? null,
        stats,
        alternatives,
      });
    }
  }

  // For intercity/cross-country routes (> ~50 km), build real highway corridor graph via OSRM
  if (isIntercity) {
    const stepM = Math.max(spanLat, spanLon) > 2.0 ? 1500 : 400;
    const osrmPayload = await fetchOsrmCorridorGraph(srcLat, srcLon, dstLat, dstLon, stepM);
    if (osrmPayload) {
      bboxCache.set(cacheKey, osrmPayload);
      const [loadRes, alternatives] = await Promise.all([
        fetch(`${API_BASE}/api/graph/load`, {
          method: "POST",
          headers: backendLoadHeaders(),
          body: osrmPayload,
        }),
        altsPromise,
      ]);
      if (loadRes.ok) {
        const stats = (await loadRes.json()) as { graph_id?: string };
        return NextResponse.json({
          ok: true,
          source: "osrm-corridor",
          graph_id: stats.graph_id ?? null,
          stats,
          alternatives,
        });
      }
    }
  }

  const query = `[out:json][timeout:20];(way["highway"~"${highwayRegex}"](${south},${west},${north},${east});>;);out body;`;

  const overpassEndpoints = [
    "https://maps.mail.ru/osm/tools/overpass/api/interpreter",
    "https://overpass-api.de/api/interpreter",
    "https://overpass.kumi.systems/api/interpreter",
  ];

  try {
    const data = await Promise.any(
      overpassEndpoints.map(async (endpoint) => {
        const ovRes = await fetch(endpoint, {
          method: "POST",
          headers: {
            "Content-Type": "application/x-www-form-urlencoded",
            "User-Agent": "RouteWise-CATCHUp/1.0",
            Accept: "application/json",
          },
          body: `data=${encodeURIComponent(query)}`,
          signal: AbortSignal.timeout(20000),
        });
        if (!ovRes.ok) throw new Error(`HTTP ${ovRes.status}`);
        const text = await ovRes.text();
        if (!text.trim().startsWith("{")) throw new Error("Non-JSON response");
        const parsed = JSON.parse(text) as { elements?: OverpassElement[] };
        if (!parsed.elements || parsed.elements.length === 0) {
          throw new Error("Empty elements");
        }
        return parsed;
      })
    );

    const elements = data.elements ?? [];

    const osmNodes = new Map<number, { lat: number; lon: number }>();
    const ways: OverpassWay[] = [];
    for (const el of elements) {
      if (el.type === "node") {
        osmNodes.set(el.id, { lat: el.lat, lon: el.lon });
      } else if (el.type === "way" && Array.isArray(el.nodes) && el.nodes.length >= 2) {
        ways.push(el);
      }
    }

    if (ways.length === 0) {
      return NextResponse.json({ error: "No OSM roads found in bbox" }, { status: 404 });
    }

    // Build undirected adjacency to extract largest connected component
    const adj = new Map<number, number[]>();
    const addUndir = (u: number, v: number) => {
      let lu = adj.get(u);
      if (!lu) {
        lu = [];
        adj.set(u, lu);
      }
      lu.push(v);
      let lv = adj.get(v);
      if (!lv) {
        lv = [];
        adj.set(v, lv);
      }
      lv.push(u);
    };

    for (const w of ways) {
      for (let i = 0; i + 1 < w.nodes.length; i++) {
        const u = w.nodes[i];
        const v = w.nodes[i + 1];
        if (u !== v && osmNodes.has(u) && osmNodes.has(v)) {
          addUndir(u, v);
        }
      }
    }

    // Find largest connected component
    const visited = new Set<number>();
    let bestComp: number[] = [];
    for (const start of adj.keys()) {
      if (visited.has(start)) continue;
      const comp: number[] = [];
      const stack = [start];
      visited.add(start);
      while (stack.length > 0) {
        const cur = stack.pop()!;
        comp.push(cur);
        for (const nxt of adj.get(cur) ?? []) {
          if (!visited.has(nxt)) {
            visited.add(nxt);
            stack.push(nxt);
          }
        }
      }
      if (comp.length > bestComp.length) {
        bestComp = comp;
      }
    }

    if (bestComp.length < 2) {
      return NextResponse.json({ error: "Connected road component too small" }, { status: 404 });
    }

    // Decimate degree-2 shape nodes along ways (keep intersections + points every >= 250m)
    // so CCH customization finishes in < 1s while routes still follow real road curves.
    const keptWays: { nodes: number[]; tags?: Record<string, string> }[] = [];
    const keptSet = new Set<number>();
    const bestSet = new Set(bestComp);

    for (const w of ways) {
      const filtered: number[] = [];
      let lastKeptCoord: { lat: number; lon: number } | null = null;
      for (let i = 0; i < w.nodes.length; i++) {
        const nid = w.nodes[i];
        if (!bestSet.has(nid)) continue;
        const coord = osmNodes.get(nid)!;
        const deg = adj.get(nid)?.length ?? 0;
        const isEndpoint = i === 0 || i === w.nodes.length - 1;
        const isIntersection = deg !== 2;
        const farEnough =
          lastKeptCoord === null ||
          haversineMeters(lastKeptCoord.lat, lastKeptCoord.lon, coord.lat, coord.lon) >= 250;

        if (isEndpoint || isIntersection || farEnough) {
          filtered.push(nid);
          keptSet.add(nid);
          lastKeptCoord = coord;
        }
      }
      if (filtered.length >= 2) {
        keptWays.push({ nodes: filtered, tags: w.tags });
      }
    }

    const keptNodes = Array.from(keptSet);
    const idMap = new Map<number, number>();
    keptNodes.forEach((osmId, idx) => idMap.set(osmId, idx));

    const arcLines: string[] = [];
    const seenArc = new Set<string>();

    const pushArc = (uIdx: number, vIdx: number, uCoord: { lat: number; lon: number }, vCoord: { lat: number; lon: number }, speed: number, factor: number) => {
      const key = `${uIdx}->${vIdx}`;
      if (seenArc.has(key)) return;
      seenArc.add(key);
      const dist = Math.max(5.0, haversineMeters(uCoord.lat, uCoord.lon, vCoord.lat, vCoord.lon));
      const ff = dist / speed;
      // 6-breakpoint 24h rush-hour profile (00:00, 08:30, 12:00, 18:00, 22:00)
      const d0 = ff.toFixed(2);
      const dM = (ff * (1.0 + 0.65 * factor)).toFixed(2);
      const dMid = (ff * 1.1).toFixed(2);
      const dE = (ff * (1.0 + 0.85 * factor)).toFixed(2);
      arcLines.push(`${uIdx} ${vIdx} 5 0 ${d0} 30600 ${dM} 43200 ${dMid} 64800 ${dE} 79200 ${d0}`);
    };

    for (const w of keptWays) {
      const hw = w.tags?.highway;
      const speed = speedForHighway(hw);
      const oneway = w.tags?.oneway === "yes" || hw === "motorway" || (hw?.endsWith("_link") ?? false);
      const factor = hw === "motorway" || hw === "trunk" || hw === "primary" ? 1.2 : 0.7;

      for (let i = 0; i + 1 < w.nodes.length; i++) {
        const uIdx = idMap.get(w.nodes[i]);
        const vIdx = idMap.get(w.nodes[i + 1]);
        if (uIdx === undefined || vIdx === undefined || uIdx === vIdx) continue;
        const uc = osmNodes.get(w.nodes[i])!;
        const vc = osmNodes.get(w.nodes[i + 1])!;
        pushArc(uIdx, vIdx, uc, vc, speed, factor);
        if (!oneway) {
          pushArc(vIdx, uIdx, vc, uc, speed, factor);
        }
      }
    }

    const lines: string[] = [`${keptNodes.length} ${arcLines.length}`];
    for (let i = 0; i < keptNodes.length; i++) {
      const c = osmNodes.get(keptNodes[i])!;
      lines.push(`${i} ${c.lat.toFixed(6)} ${c.lon.toFixed(6)}`);
    }
    lines.push(...arcLines);

    const payload = lines.join("\n");
    bboxCache.set(cacheKey, payload);
    const [loadRes, alternatives] = await Promise.all([
      fetch(`${API_BASE}/api/graph/load`, {
        method: "POST",
        headers: backendLoadHeaders(),
        body: payload,
      }),
      altsPromise,
    ]);

    if (!loadRes.ok) {
      return NextResponse.json({ error: "Backend failed to load OSM graph" }, { status: 502 });
    }
    const stats = (await loadRes.json()) as { graph_id?: string };
    return NextResponse.json({
      ok: true,
      graph_id: stats.graph_id ?? null,
      stats,
      alternatives,
    });
  } catch (err) {
    const fallbackPayload = await fetchOsrmCorridorGraph(srcLat, srcLon, dstLat, dstLon, 150);
    if (fallbackPayload) {
      bboxCache.set(cacheKey, fallbackPayload);
      const [loadRes, alternatives] = await Promise.all([
        fetch(`${API_BASE}/api/graph/load`, {
          method: "POST",
          headers: backendLoadHeaders(),
          body: fallbackPayload,
        }),
        altsPromise,
      ]);
      if (loadRes.ok) {
        const stats = (await loadRes.json()) as { graph_id?: string };
        return NextResponse.json({
          ok: true,
          source: "osrm-fallback",
          graph_id: stats.graph_id ?? null,
          stats,
          alternatives,
        });
      }
    }
    return NextResponse.json(
      { error: err instanceof Error ? err.message : "OSM fetch failed" },
      { status: 502 }
    );
  }
}
