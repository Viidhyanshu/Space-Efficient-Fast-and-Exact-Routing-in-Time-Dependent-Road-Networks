import type { LatLon } from "@/types/routing";

export interface GeolocationResult {
  coords: LatLon;
  approximate: boolean;
}

async function fetchIpLocation(): Promise<LatLon | null> {
  try {
    const res = await fetch("https://ipapi.co/json/");
    if (res.ok) {
      const data = await res.json();
      if (typeof data.latitude === "number" && typeof data.longitude === "number") {
        return { lat: data.latitude, lon: data.longitude };
      }
    }
  } catch {
    // Try secondary fallback
  }

  try {
    const res = await fetch("https://ipwho.is/");
    if (res.ok) {
      const data = await res.json();
      if (
        data.success &&
        typeof data.latitude === "number" &&
        typeof data.longitude === "number"
      ) {
        return { lat: data.latitude, lon: data.longitude };
      }
    }
  } catch {
    // Both IP fallbacks failed
  }

  return null;
}

export function getCurrentLocation(): Promise<GeolocationResult | null> {
  return new Promise((resolve) => {
    const resolveWithIpFallback = async () => {
      const ipCoords = await fetchIpLocation();
      resolve(ipCoords ? { coords: ipCoords, approximate: true } : null);
    };

    if (typeof navigator === "undefined" || !navigator.geolocation) {
      void resolveWithIpFallback();
      return;
    }

    navigator.geolocation.getCurrentPosition(
      (pos) => {
        resolve({
          coords: {
            lat: pos.coords.latitude,
            lon: pos.coords.longitude,
          },
          approximate: false,
        });
      },
      () => {
        void resolveWithIpFallback();
      },
      { enableHighAccuracy: true, timeout: 8000, maximumAge: 30000 }
    );
  });
}
