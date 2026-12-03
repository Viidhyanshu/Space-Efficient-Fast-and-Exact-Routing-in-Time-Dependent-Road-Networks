"use client";

import { useState } from "react";
import type { LatLon } from "@/types/routing";
import type { MapTheme } from "@/components/ThemeToggle";

export interface GpsButtonProps {
  theme: MapTheme;
  onLocationFound: (coords: LatLon) => void;
}

export default function GpsButton({ theme, onLocationFound }: GpsButtonProps) {
  const [locating, setLocating] = useState(false);
  const [error, setError] = useState<string | null>(null);
  const isDark = theme === "dark";

  const handleLocate = () => {
    if (!navigator.geolocation) {
      setError("Geolocation not supported");
      return;
    }

    setLocating(true);
    setError(null);

    navigator.geolocation.getCurrentPosition(
      (pos) => {
        setLocating(false);
        onLocationFound({
          lat: pos.coords.latitude,
          lon: pos.coords.longitude,
        });
      },
      (err) => {
        setLocating(false);
        setError(err.message || "Location unavailable");
      },
      { enableHighAccuracy: true, timeout: 10000, maximumAge: 30000 }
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
        className={`flex items-center gap-1.5 px-3 py-1.5 rounded-lg text-xs font-medium transition cursor-pointer disabled:opacity-60 ${
          isDark
            ? "text-slate-100 hover:bg-slate-800/90"
            : "text-slate-800 hover:bg-slate-100"
        }`}
      >
        <svg
          className={`w-4 h-4 ${locating ? "animate-pulse text-sky-400" : "text-sky-500"}`}
          viewBox="0 0 24 24"
          fill="none"
          stroke="currentColor"
          strokeWidth="2"
          strokeLinecap="round"
          strokeLinejoin="round"
        >
          <circle cx="12" cy="12" r="3" />
          <path d="M12 2v3M12 19v3M2 12h3M19 12h3" />
          <circle cx="12" cy="12" r="7" strokeOpacity="0.4" />
        </svg>
        <span>{locating ? "Locating..." : "My Location"}</span>
      </button>

      {error && (
        <div
          className={`absolute top-full right-0 mt-2 whitespace-nowrap px-3 py-1.5 rounded-lg text-xs shadow-lg border backdrop-blur-md ${
            isDark
              ? "bg-rose-950/90 text-rose-200 border-rose-800"
              : "bg-rose-50/95 text-rose-700 border-rose-200"
          }`}
        >
          {error}
        </div>
      )}
    </div>
  );
}
