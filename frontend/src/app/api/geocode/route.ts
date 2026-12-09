import { NextRequest, NextResponse } from "next/server";

export interface GeocodeSuggestion {
  id: string;
  name: string;
  subtitle: string;
  lat: number;
  lon: number;
}

interface PhotonFeature {
  properties: {
    osm_id?: number;
    name?: string;
    city?: string;
    state?: string;
    country?: string;
    street?: string;
  };
  geometry: {
    coordinates: [number, number];
  };
}

interface NominatimItem {
  place_id: number;
  osm_id?: number;
  lat: string;
  lon: string;
  name?: string;
  display_name: string;
  address?: {
    road?: string;
    city?: string;
    town?: string;
    village?: string;
    state?: string;
    country?: string;
  };
}

const geocodeCache = new Map<string, GeocodeSuggestion[]>();
const MAX_CACHE_ENTRIES = 500;

function cacheSet(key: string, value: GeocodeSuggestion[]) {
  if (geocodeCache.size >= MAX_CACHE_ENTRIES) {
    const oldestKey = geocodeCache.keys().next().value;
    if (oldestKey !== undefined) geocodeCache.delete(oldestKey);
  }
  geocodeCache.set(key, value);
}

async function queryPhoton(
  q: string,
  lat: string | null,
  lon: string | null
): Promise<GeocodeSuggestion[]> {
  const params = new URLSearchParams({ q, limit: "5" });
  if (lat && lon) {
    params.set("lat", lat);
    params.set("lon", lon);
  }
  const res = await fetch(`https://photon.komoot.io/api/?${params.toString()}`, {
    headers: { "User-Agent": "RouteWise-CATCHUp/1.0", Accept: "application/json" },
    signal: AbortSignal.timeout(4500),
  });
  if (!res.ok) throw new Error(`Photon HTTP ${res.status}`);
  const data = (await res.json()) as { features?: PhotonFeature[] };
  const mapped: GeocodeSuggestion[] =
    data.features?.map((f, idx) => {
      const p = f.properties;
      const name = p.name || p.street || p.city || q;
      const subtitle = [p.street, p.city, p.state, p.country]
        .filter((v, i, arr) => Boolean(v) && v !== name && arr.indexOf(v) === i)
        .join(", ");
      return {
        id: `p-${p.osm_id ?? idx}-${idx}`,
        name,
        subtitle,
        lat: f.geometry.coordinates[1],
        lon: f.geometry.coordinates[0],
      };
    }) ?? [];
  if (mapped.length === 0) throw new Error("Photon empty");
  return mapped;
}

async function queryNominatim(q: string): Promise<GeocodeSuggestion[]> {
  const params = new URLSearchParams({
    q,
    format: "jsonv2",
    addressdetails: "1",
    limit: "5",
  });
  const res = await fetch(
    `https://nominatim.openstreetmap.org/search?${params.toString()}`,
    {
      headers: { "User-Agent": "RouteWise-CATCHUp/1.0", Accept: "application/json" },
      signal: AbortSignal.timeout(4500),
    }
  );
  if (!res.ok) throw new Error(`Nominatim HTTP ${res.status}`);
  const data = (await res.json()) as NominatimItem[];
  const mapped: GeocodeSuggestion[] = data.map((item, idx) => {
    const parts = item.display_name.split(",").map((s) => s.trim());
    const name = item.name || parts[0] || q;
    const addr = item.address;
    const subtitle = addr
      ? [addr.road, addr.city || addr.town || addr.village, addr.state, addr.country]
          .filter((v, i, arr) => Boolean(v) && v !== name && arr.indexOf(v) === i)
          .join(", ")
      : parts.slice(1, 4).join(", ");
    return {
      id: `n-${item.place_id ?? item.osm_id ?? idx}-${idx}`,
      name,
      subtitle,
      lat: Number(item.lat),
      lon: Number(item.lon),
    };
  });
  if (mapped.length === 0) throw new Error("Nominatim empty");
  return mapped;
}

export async function GET(req: NextRequest) {
  const { searchParams } = new URL(req.url);
  const q = searchParams.get("q")?.trim() ?? "";
  if (q.length < 2) {
    return NextResponse.json({ results: [] });
  }

  const latRaw = searchParams.get("lat");
  const lonRaw = searchParams.get("lon");
  const latNum = latRaw !== null ? Number(latRaw) : NaN;
  const lonNum = lonRaw !== null ? Number(lonRaw) : NaN;
  const hasBias = Number.isFinite(latNum) && Number.isFinite(lonNum);
  const biasKey = hasBias ? `${latNum.toFixed(1)},${lonNum.toFixed(1)}` : "";
  const cacheKey = `${q.toLowerCase()}|${biasKey}`;

  const cached = geocodeCache.get(cacheKey);
  if (cached) {
    return NextResponse.json({ results: cached, cached: true });
  }

  try {
    const results = await Promise.any([
      queryPhoton(q, hasBias ? String(latNum) : null, hasBias ? String(lonNum) : null),
      queryNominatim(q),
    ]);
    cacheSet(cacheKey, results);
    return NextResponse.json({ results });
  } catch {
    return NextResponse.json({ results: [] });
  }
}
