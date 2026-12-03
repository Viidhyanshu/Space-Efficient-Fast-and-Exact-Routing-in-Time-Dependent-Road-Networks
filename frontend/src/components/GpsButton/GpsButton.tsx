"use client";

import { useState } from "react";
import type { LatLon } from "@/types/routing";
import type { MapTheme } from "@/components/ThemeToggle";

export interface GpsButtonProps {
  theme: MapTheme;
  onLocationFound: (coords: LatLon) => void;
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
      if (data.success && typeof data.latitude === "number" && typeof data.longitude === "number") {
        return { lat: data.latitude, lon: data.longitude };
      }
    }
  } catch {
    // Both IP fallbacks failed
  }

  return null;
}

export default function GpsButton({ theme, onLocationFound }: GpsButtonProps) {
  const [locating, setLocating] = useState(false);
  const [notice, setNotice] = useState<string | null>(null);
  const isDark = theme === "dark";

  const showNotice = (msg: string) => {
    setNotice(msg);
    setTimeout(() => setNotice(null), 3500);
  };

  const fallbackToIp = async () => {
    const coords = await fetchIpLocation();
    setLocating(false);
    if (coords) {
      onLocationFound(coords);
      showNotice("Approximate IP location used (GPS blocked)");
    } else {
      showNotice("Location unavailable — allow Location in browser settings");
    }
  };

  const handleLocate = () => {
    setLocating(true);
    setNotice(null);

    if (!navigator.geolocation) {
      void fallbackToIp();
      return;
    }

    navigator.geolocation.getCurrentPosition(
      (pos) => {
        setLocating(false);
        onLocationFound({
          lat: pos.coords.latitude,
          lon: pos.coords.longitude,
        });
      },
      () => {
        void fallbackToIp();
      },
      { enableHighAccuracy: true, timeout: 8000, maximumAge: 30000 }
    );
  };

  return (
    <div className="relative">
      <button
        type="button"
        onClick={handleLocate}
        disabled={locating}
        aria-label="Fetch current GPS location"
        title="Center on my current location"
        className={`w-9 h-9 flex items-center justify-center rounded-xl shadow-md border backdrop-blur-md transition cursor-pointer disabled:opacity-60 ${
          isDark
            ? "bg-slate-900/90 border-slate-700 text-slate-100 hover:bg-slate-800"
            : "bg-white/95 border-slate-200 text-slate-800 hover:bg-slate-100"
        }`}
      >
        <svg
          className={`w-4 h-4 ${locating ? "animate-pulse text-sky-500" : ""}`}
          viewBox="0 0 24 24"
          fill="none"
          stroke="currentColor"
          strokeWidth="2.2"
          strokeLinecap="round"
          strokeLinejoin="round"
        >
          <circle cx="12" cy="12" r="3" fill="currentColor" />
          <circle cx="12" cy="12" r="7" />
          <path d="M12 2v3M12 19v3M2 12h3M19 12h3" />
        </svg>
      </button>

      {notice && (
        <div
          className={`absolute right-full top-1/2 -translate-y-1/2 mr-2 whitespace-nowrap px-3 py-1.5 rounded-lg text-xs shadow-lg border backdrop-blur-md ${
            isDark
              ? "bg-slate-900/95 text-slate-200 border-slate-700"
              : "bg-white/95 text-slate-700 border-slate-200"
          }`}
        >
          {notice}
        </div>
      )}
    </div>
  );
}
