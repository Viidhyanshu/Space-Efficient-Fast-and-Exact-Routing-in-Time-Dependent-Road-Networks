"use client";

import { useState } from "react";
import type { LatLon } from "@/types/routing";
import type { MapTheme } from "@/components/ThemeToggle";
import { getCurrentLocation } from "@/lib/geolocation";

export interface GpsButtonProps {
  theme: MapTheme;
  onLocationFound: (coords: LatLon, zoom?: number) => void;
}

export default function GpsButton({ theme, onLocationFound }: GpsButtonProps) {
  const [locating, setLocating] = useState(false);
  const [zoomedIn, setZoomedIn] = useState(false);
  const [notice, setNotice] = useState<string | null>(null);
  const isDark = theme === "dark";

  const showNotice = (msg: string) => {
    setNotice(msg);
    setTimeout(() => setNotice(null), 3500);
  };

  const handleLocate = async () => {
    setLocating(true);
    setNotice(null);

    const result = await getCurrentLocation();
    setLocating(false);

    if (result) {
      const nextZoomedIn = !zoomedIn;
      setZoomedIn(nextZoomedIn);
      onLocationFound(result.coords, nextZoomedIn ? 18.5 : 14);
      if (result.approximate) {
        showNotice("Approximate IP location used (GPS blocked)");
      }
    } else {
      showNotice("Location unavailable — allow Location in browser settings");
    }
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
