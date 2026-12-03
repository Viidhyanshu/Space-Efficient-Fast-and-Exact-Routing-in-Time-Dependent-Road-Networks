"use client";

import { useState } from "react";
import { RoutingMap } from "@/components/RoutingMap";
import { ThemeToggle, type MapTheme } from "@/components/ThemeToggle";
import { GpsButton } from "@/components/GpsButton";
import type { LatLon } from "@/types/routing";

export default function Home() {
  const [theme, setTheme] = useState<MapTheme>("dark");
  const [userLocation, setUserLocation] = useState<LatLon | null>(null);
  const isDark = theme === "dark";

  return (
    <main className="relative w-screen h-screen overflow-hidden">
      <div
        className={`fixed top-4 right-4 z-20 flex items-center gap-1 p-1 rounded-xl shadow-lg backdrop-blur-md border transition ${
          isDark
            ? "bg-slate-900/85 border-slate-700"
            : "bg-white/90 border-slate-200"
        }`}
      >
        <GpsButton theme={theme} onLocationFound={setUserLocation} />
        <div className={`w-px h-5 ${isDark ? "bg-slate-700" : "bg-slate-200"}`} />
        <ThemeToggle
          theme={theme}
          onToggle={() => setTheme((prev) => (prev === "dark" ? "light" : "dark"))}
        />
      </div>

      <RoutingMap theme={theme} userLocation={userLocation} />
    </main>
  );
}
