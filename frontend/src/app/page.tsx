"use client";

import { useCallback, useState } from "react";
import type { Map as MapLibreMap } from "maplibre-gl";
import { RoutingMap } from "@/components/RoutingMap";
import { ThemeToggle, type MapTheme } from "@/components/ThemeToggle";
import { GpsButton } from "@/components/GpsButton";
import { ZoomControls } from "@/components/ZoomControls";
import { CompassButton } from "@/components/CompassButton";
import { SearchBar } from "@/components/SearchBar";
import type { LatLon } from "@/types/routing";

export default function Home() {
  const [theme, setTheme] = useState<MapTheme>("light");
  const [userLocation, setUserLocation] = useState<LatLon | null>(null);
  const [searchedLocation, setSearchedLocation] = useState<
    (LatLon & { label?: string }) | null
  >(null);
  const [mapInstance, setMapInstance] = useState<MapLibreMap | null>(null);
  const [bearing, setBearing] = useState<number>(0);

  const handleZoomIn = useCallback(() => {
    mapInstance?.zoomIn({ duration: 250 });
  }, [mapInstance]);

  const handleZoomOut = useCallback(() => {
    mapInstance?.zoomOut({ duration: 250 });
  }, [mapInstance]);

  const handleResetNorth = useCallback(() => {
    mapInstance?.easeTo({ bearing: 0, pitch: 0, duration: 400 });
  }, [mapInstance]);

  return (
    <main className="relative w-screen h-screen overflow-hidden">
      {/* Top-left Search Bar */}
      <SearchBar theme={theme} onSelectLocation={setSearchedLocation} />

      {/* Top-right Compass button */}
      <CompassButton
        theme={theme}
        bearing={bearing}
        onResetNorth={handleResetNorth}
      />

      {/* Bottom-right control stack: Theme -> GPS -> Zoom (above ScaleControl) */}
      <div className="fixed bottom-16 right-3 z-20 flex flex-col items-center gap-2">
        <ThemeToggle
          theme={theme}
          onToggle={() => setTheme((prev) => (prev === "dark" ? "light" : "dark"))}
        />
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
        searchedLocation={searchedLocation}
        onMapReady={setMapInstance}
        onBearingChange={setBearing}
      />
    </main>
  );
}
