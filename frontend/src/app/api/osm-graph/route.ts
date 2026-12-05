import { NextRequest, NextResponse } from "next/server";

const API_BASE = process.env.NEXT_PUBLIC_API_URL ?? "http://localhost:8080";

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

  const cacheKey = `${south.toFixed(2)},${west.toFixed(2)},${north.toFixed(2)},${east.toFixed(2)}:${isWide}`;
  const cachedPayload = bboxCache.get(cacheKey);
  if (cachedPayload) {
    const loadRes = await fetch(`${API_BASE}/api/graph/load`, {
      method: "POST",
      headers: { "Content-Type": "text/plain" },
      body: cachedPayload,
    });
    if (loadRes.ok) {
      const stats = await loadRes.json();
      return NextResponse.json({ ok: true, cached: true, stats });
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
    const loadRes = await fetch(`${API_BASE}/api/graph/load`, {
      method: "POST",
      headers: { "Content-Type": "text/plain" },
      body: payload,
    });

    if (!loadRes.ok) {
      return NextResponse.json({ error: "Backend failed to load OSM graph" }, { status: 502 });
    }
    const stats = await loadRes.json();
    return NextResponse.json({ ok: true, stats });
  } catch (err) {
    return NextResponse.json(
      { error: err instanceof Error ? err.message : "OSM fetch failed" },
      { status: 502 }
    );
  }
}
