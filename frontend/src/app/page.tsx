"use client";

import { useCallback, useState } from "react";
import type { Map as MapLibreMap } from "maplibre-gl";
import { RoutingMap } from "@/components/RoutingMap";
import { ThemeToggle, type MapTheme } from "@/components/ThemeToggle";
import { GpsButton } from "@/components/GpsButton";
import { ZoomControls } from "@/components/ZoomControls";
import { CompassButton } from "@/components/CompassButton";
import { SearchBar } from "@/components/SearchBar";
import { DirectionsPanel, type LocationPoint } from "@/components/DirectionsPanel";
import type { LatLon } from "@/types/routing";

export default function Home() {
  const [theme, setTheme] = useState<MapTheme>("light");
  const [userLocation, setUserLocation] = useState<LatLon | null>(null);
  const [searchedLocation, setSearchedLocation] = useState<LocationPoint | null>(null);

  const [directionsOpen, setDirectionsOpen] = useState(false);
  const [origin, setOrigin] = useState<LocationPoint | null>(null);
  const [destination, setDestination] = useState<LocationPoint | null>(null);
  const [activeField, setActiveField] = useState<"origin" | "destination">("origin");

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

  const handleOpenDirections = useCallback(() => {
    if (searchedLocation && !destination) {
      setDestination(searchedLocation);
    }
    setDirectionsOpen(true);
  }, [searchedLocation, destination]);

  const handleSwap = useCallback(() => {
    setOrigin(destination);
    setDestination(origin);
  }, [origin, destination]);

  const handleMapClick = useCallback(
    (coords: LatLon) => {
      if (!directionsOpen) return;
      if (activeField === "origin") {
        setOrigin(coords);
        setActiveField("destination");
      } else {
        setDestination(coords);
      }
    },
    [directionsOpen, activeField]
  );

  return (
    <main className="relative w-screen h-screen overflow-hidden">
      {/* Top-left Search Bar or Directions Panel */}
      {directionsOpen ? (
        <DirectionsPanel
          theme={theme}
          origin={origin}
          destination={destination}
          activeField={activeField}
          onChangeActiveField={setActiveField}
          onChangeOrigin={setOrigin}
          onChangeDestination={setDestination}
          onLocationFound={setUserLocation}
          onSwap={handleSwap}
          onClose={() => setDirectionsOpen(false)}
        />
      ) : (
        <SearchBar
          theme={theme}
          onSelectLocation={setSearchedLocation}
          onDirectionsClick={handleOpenDirections}
        />
      )}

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
        originLocation={origin}
        destinationLocation={destination}
        onMapClick={handleMapClick}
        onMapReady={setMapInstance}
        onBearingChange={setBearing}
      />
    </main>
  );
}
