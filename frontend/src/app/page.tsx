"use client";

import { useCallback, useState } from "react";
import type { Map as MapLibreMap } from "maplibre-gl";
import { RoutingMap } from "@/components/RoutingMap";
import { ThemeToggle, type MapTheme } from "@/components/ThemeToggle";
import { GpsButton } from "@/components/GpsButton";
import { ZoomControls } from "@/components/ZoomControls";
import type { LatLon } from "@/types/routing";

export default function Home() {
  const [theme, setTheme] = useState<MapTheme>("light");
  const [userLocation, setUserLocation] = useState<LatLon | null>(null);
  const [mapInstance, setMapInstance] = useState<MapLibreMap | null>(null);
  const isDark = theme === "dark";

  const handleZoomIn = useCallback(() => {
    mapInstance?.zoomIn({ duration: 250 });
  }, [mapInstance]);

  const handleZoomOut = useCallback(() => {
    mapInstance?.zoomOut({ duration: 250 });
  }, [mapInstance]);

  return (
    <main className="relative w-screen h-screen overflow-hidden">
      {/* Top-right Theme Toggle */}
      <div
        className={`fixed top-4 right-3 z-20 p-1 rounded-xl shadow-md backdrop-blur-md border transition ${
          isDark
            ? "bg-slate-900/90 border-slate-700"
            : "bg-white/95 border-slate-200"
        }`}
      >
        <ThemeToggle
          theme={theme}
          onToggle={() => setTheme((prev) => (prev === "dark" ? "light" : "dark"))}
        />
      </div>

      {/* Bottom-right Google Maps style GPS + Zoom stack (above ScaleControl) */}
      <div className="fixed bottom-11 right-3 z-20 flex flex-col items-center gap-2">
        <GpsButton theme={theme} onLocationFound={setUserLocation} />
        <ZoomControls
          theme={theme}
          onZoomIn={handleZoomIn}
          onZoomOut={handleZoomOut}
        />
      </div>

      <RoutingMap
        theme={theme}
        userLocation={userLocation}
        onMapReady={setMapInstance}
      />
    </main>
  );
}
