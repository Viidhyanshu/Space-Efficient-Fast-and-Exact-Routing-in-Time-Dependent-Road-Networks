"use client";

import dynamic from "next/dynamic";
import { useCallback, useEffect, useMemo, useState } from "react";
import {
  Activity,
  ArrowLeftRight,
  Clock,
  LocateFixed,
  MapPin,
  Navigation,
  Route as RouteIcon,
} from "lucide-react";
import ProfileChart, { formatDuration, formatTimeOfDay } from "@/components/ProfileChart";
import { findNearestNode } from "@/lib/demoNetwork";
import type {
  EarliestArrivalResult,
  NetworkData,
  PathInterval,
  ProfileQueryResult,
} from "@/types/routing";

const RoutingMap = dynamic(() => import("@/components/RoutingMap"), {
  ssr: false,
  loading: () => (
    <div className="w-full h-full min-h-[420px] rounded-xl border border-slate-800 bg-slate-950 flex items-center justify-center text-sm text-slate-400">
      Loading interactive map…
    </div>
  ),
});

export default function Home() {
  const [network, setNetwork] = useState<NetworkData>({ nodes: [], arcs: [], mode: "demo" });
  const [sourceNode, setSourceNode] = useState<number>(0);
  const [targetNode, setTargetNode] = useState<number>(11);
  const [selectionMode, setSelectionMode] = useState<"source" | "target">("source");
  const [queryMode, setQueryMode] = useState<"earliest" | "profile">("earliest");
  const [departureTime, setDepartureTime] = useState<number>(28800); // 08:00 AM default

  const [userLocation, setUserLocation] = useState<{ lat: number; lon: number } | null>(null);
  const [geoStatus, setGeoStatus] = useState<string | null>(null);

  const [eaResult, setEaResult] = useState<EarliestArrivalResult | null>(null);
  const [profileResult, setProfileResult] = useState<ProfileQueryResult | null>(null);
  const [selectedIntervalIdx, setSelectedIntervalIdx] = useState<number | null>(null);
  const [loading, setLoading] = useState<boolean>(false);

  // Load road network on mount
  useEffect(() => {
    fetch("/api/network")
      .then((r) => r.json())
      .then((data: NetworkData) => setNetwork(data))
      .catch(() => {});
  }, []);

  // Run Earliest-Arrival query when parameters change
  useEffect(() => {
    if (queryMode !== "earliest" || network.nodes.length === 0) return;
    let cancelled = false;
    setLoading(true);
    fetch("/api/query", {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({ sourceNode, targetNode, departureTime }),
    })
      .then((r) => r.json())
      .then((data: EarliestArrivalResult) => {
        if (!cancelled) setEaResult(data);
      })
      .finally(() => {
        if (!cancelled) setLoading(false);
      });
    return () => {
      cancelled = true;
    };
  }, [queryMode, sourceNode, targetNode, departureTime, network.nodes.length]);

  // Run Profile query when in profile mode
  useEffect(() => {
    if (queryMode !== "profile" || network.nodes.length === 0) return;
    let cancelled = false;
    setLoading(true);
    setSelectedIntervalIdx(null);
    fetch("/api/profile", {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({ sourceNode, targetNode }),
    })
      .then((r) => r.json())
      .then((data: ProfileQueryResult) => {
        if (!cancelled) {
          setProfileResult(data);
          if (data.pathIntervals.length > 0) setSelectedIntervalIdx(0);
        }
      })
      .finally(() => {
        if (!cancelled) setLoading(false);
      });
    return () => {
      cancelled = true;
    };
  }, [queryMode, sourceNode, targetNode, network.nodes.length]);

  const handleUseMyLocation = useCallback(() => {
    if (!navigator.geolocation) {
      setGeoStatus("Geolocation is not supported by your browser.");
      return;
    }
    setGeoStatus("Locating…");
    navigator.geolocation.getCurrentPosition(
      (pos) => {
        const coords = { lat: pos.coords.latitude, lon: pos.coords.longitude };
        setUserLocation(coords);
        if (network.nodes.length > 0) {
          const nearest = findNearestNode(coords.lat, coords.lon, network.nodes);
          setSourceNode(nearest.id);
          setGeoStatus(`Snapped to ${nearest.label ?? `Node ${nearest.id}`}`);
        } else {
          setGeoStatus("Location acquired.");
        }
      },
      (err) => {
        setGeoStatus(`Location unavailable (${err.message}). Click a node on the map instead.`);
      },
      { enableHighAccuracy: true, timeout: 8000 }
    );
  }, [network.nodes]);

  const handleSelectNode = useCallback(
    (nodeId: number) => {
      if (selectionMode === "source") {
        setSourceNode(nodeId);
        setSelectionMode("target");
      } else {
        setTargetNode(nodeId);
        setSelectionMode("source");
      }
    },
    [selectionMode]
  );

  const handleSelectInterval = useCallback((interval: PathInterval, index: number) => {
    setSelectedIntervalIdx(index);
    setDepartureTime(interval.startTime);
  }, []);

  const activePath = useMemo(() => {
    if (queryMode === "earliest") {
      return eaResult?.path ?? [];
    }
    if (profileResult && selectedIntervalIdx !== null) {
      return profileResult.pathIntervals[selectedIntervalIdx]?.path ?? [];
    }
    return [];
  }, [queryMode, eaResult, profileResult, selectedIntervalIdx]);

  const nodeLabel = useCallback(
    (id: number) => network.nodes.find((n) => n.id === id)?.label ?? `Node ${id}`,
    [network.nodes]
  );

  return (
    <div className="min-h-screen bg-slate-950 text-slate-100 flex flex-col">
      {/* Header */}
      <header className="border-b border-slate-800 bg-slate-900/60 backdrop-blur px-5 py-3 flex flex-wrap items-center justify-between gap-3">
        <div className="flex items-center gap-3">
          <div className="w-9 h-9 rounded-lg bg-sky-500/15 border border-sky-500/40 flex items-center justify-center text-sky-400">
            <Navigation className="w-5 h-5" />
          </div>
          <div>
            <h1 className="text-base font-semibold tracking-tight text-white">
              RouteWise · CATCHUp
            </h1>
            <p className="text-xs text-slate-400">
              Space-Efficient, Fast &amp; Exact Routing in Time-Dependent Road Networks
            </p>
          </div>
        </div>

        <div className="flex items-center gap-2 text-xs">
          <span
            className={`px-2.5 py-1 rounded-full border font-medium ${
              network.mode === "backend"
                ? "bg-emerald-500/10 border-emerald-500/40 text-emerald-300"
                : "bg-amber-500/10 border-amber-500/40 text-amber-300"
            }`}
          >
            {network.mode === "backend" ? "C++ CATCHUp Engine" : "Demo Graph Mode"}
          </span>
        </div>
      </header>

      {/* Main Content */}
      <main className="flex-1 grid grid-cols-1 lg:grid-cols-12 gap-4 p-4">
        {/* Left Control & Analytics Sidebar */}
        <aside className="lg:col-span-4 xl:col-span-4 flex flex-col gap-4 bg-slate-900/50 border border-slate-800 rounded-xl p-4 overflow-y-auto">
          {/* Source / Target & Geolocation */}
          <section className="space-y-3">
            <div className="flex items-center justify-between">
              <h2 className="text-xs font-semibold uppercase tracking-wider text-slate-400">
                Origin &amp; Destination
              </h2>
              <button
                onClick={handleUseMyLocation}
                className="inline-flex items-center gap-1.5 text-xs px-2.5 py-1 rounded-md bg-sky-500/15 hover:bg-sky-500/25 text-sky-300 border border-sky-500/30 transition"
              >
                <LocateFixed className="w-3.5 h-3.5" />
                Use My Location
              </button>
            </div>

            {geoStatus && (
              <p className="text-[11px] text-sky-300/90 bg-sky-950/40 border border-sky-900/60 rounded-md px-2.5 py-1.5">
                {geoStatus}
              </p>
            )}

            <div className="grid grid-cols-[1fr_auto_1fr] items-end gap-2">
              <div>
                <label className="block text-[11px] text-slate-400 mb-1">
                  Source (s)
                </label>
                <select
                  value={sourceNode}
                  onChange={(e) => setSourceNode(Number(e.target.value))}
                  className="w-full bg-slate-950 border border-slate-700 rounded-lg px-2.5 py-1.5 text-xs text-slate-100 focus:outline-none focus:border-emerald-500"
                >
                  {network.nodes.map((n) => (
                    <option key={n.id} value={n.id}>
                      {n.label ?? `Node ${n.id}`}
                    </option>
                  ))}
                </select>
              </div>

              <button
                onClick={() => {
                  setSourceNode(targetNode);
                  setTargetNode(sourceNode);
                }}
                title="Swap source and target"
                className="p-2 rounded-lg bg-slate-950 border border-slate-700 hover:border-slate-500 text-slate-300"
              >
                <ArrowLeftRight className="w-3.5 h-3.5" />
              </button>

              <div>
                <label className="block text-[11px] text-slate-400 mb-1">
                  Target (t)
                </label>
                <select
                  value={targetNode}
                  onChange={(e) => setTargetNode(Number(e.target.value))}
                  className="w-full bg-slate-950 border border-slate-700 rounded-lg px-2.5 py-1.5 text-xs text-slate-100 focus:outline-none focus:border-rose-500"
                >
                  {network.nodes.map((n) => (
                    <option key={n.id} value={n.id}>
                      {n.label ?? `Node ${n.id}`}
                    </option>
                  ))}
                </select>
              </div>
            </div>

            <div className="flex items-center gap-2 text-[11px] text-slate-400">
              <MapPin className="w-3.5 h-3.5 text-slate-500" />
              <span>Map click sets:</span>
              <button
                onClick={() => setSelectionMode("source")}
                className={`px-2 py-0.5 rounded border ${
                  selectionMode === "source"
                    ? "border-emerald-500/60 bg-emerald-500/15 text-emerald-300"
                    : "border-slate-800 text-slate-400"
                }`}
              >
                Source (s)
              </button>
              <button
                onClick={() => setSelectionMode("target")}
                className={`px-2 py-0.5 rounded border ${
                  selectionMode === "target"
                    ? "border-rose-500/60 bg-rose-500/15 text-rose-300"
                    : "border-slate-800 text-slate-400"
                }`}
              >
                Target (t)
              </button>
            </div>
          </section>

          {/* Query Mode Tabs (Section 2.4.1 vs 2.4.2) */}
          <div className="grid grid-cols-2 gap-1.5 p-1 bg-slate-950 border border-slate-800 rounded-lg text-xs">
            <button
              onClick={() => setQueryMode("earliest")}
              className={`py-1.5 rounded-md font-medium transition ${
                queryMode === "earliest"
                  ? "bg-sky-500/20 text-sky-300 border border-sky-500/40"
                  : "text-slate-400 hover:text-slate-200"
              }`}
            >
              Earliest-Arrival (2.4.1)
            </button>
            <button
              onClick={() => setQueryMode("profile")}
              className={`py-1.5 rounded-md font-medium transition ${
                queryMode === "profile"
                  ? "bg-sky-500/20 text-sky-300 border border-sky-500/40"
                  : "text-slate-400 hover:text-slate-200"
              }`}
            >
              Profile Query (2.4.2)
            </button>
          </div>

          {/* Earliest-Arrival Controls & Result */}
          {queryMode === "earliest" && (
            <section className="space-y-4">
              <div className="space-y-2">
                <div className="flex items-center justify-between text-xs">
                  <span className="flex items-center gap-1.5 text-slate-300 font-medium">
                    <Clock className="w-3.5 h-3.5 text-amber-400" />
                    Departure Time (τ)
                  </span>
                  <span className="font-mono text-amber-300 font-semibold">
                    {formatTimeOfDay(departureTime)}
                  </span>
                </div>
                <input
                  type="range"
                  min={0}
                  max={86100}
                  step={300}
                  value={departureTime}
                  onChange={(e) => setDepartureTime(Number(e.target.value))}
                  className="w-full accent-sky-400"
                />
                <div className="flex gap-1.5 text-[11px]">
                  {[
                    { label: "02:00 Off-Peak", sec: 7200 },
                    { label: "08:00 AM Rush", sec: 28800 },
                    { label: "17:30 PM Rush", sec: 63000 },
                  ].map((preset) => (
                    <button
                      key={preset.sec}
                      onClick={() => setDepartureTime(preset.sec)}
                      className={`flex-1 py-1 px-1.5 rounded border transition ${
                        departureTime === preset.sec
                          ? "bg-amber-500/15 border-amber-500/50 text-amber-200"
                          : "bg-slate-950 border-slate-800 text-slate-400 hover:border-slate-700"
                      }`}
                    >
                      {preset.label}
                    </button>
                  ))}
                </div>
              </div>

              {eaResult && (
                <div className="bg-slate-950/80 border border-slate-800 rounded-xl p-3 space-y-3">
                  <div className="flex items-center justify-between">
                    <span className="text-xs font-semibold text-slate-200 flex items-center gap-1.5">
                      <RouteIcon className="w-3.5 h-3.5 text-sky-400" />
                      Shortest Path Result
                    </span>
                    {loading && <span className="text-[11px] text-slate-400">Updating…</span>}
                  </div>

                  <div className="grid grid-cols-2 gap-2 text-xs">
                    <div className="bg-slate-900 rounded-lg p-2 border border-slate-800/80">
                      <div className="text-[11px] text-slate-400">Travel Time</div>
                      <div className="text-sm font-semibold text-sky-300 mt-0.5">
                        {formatDuration(eaResult.travelTime)}
                      </div>
                    </div>
                    <div className="bg-slate-900 rounded-lg p-2 border border-slate-800/80">
                      <div className="text-[11px] text-slate-400">Arrival Time</div>
                      <div className="text-sm font-semibold text-emerald-300 mt-0.5">
                        {formatTimeOfDay(eaResult.arrivalTime)}
                      </div>
                    </div>
                  </div>

                  <div className="text-xs">
                    <div className="text-[11px] text-slate-400 mb-1">
                      Unpacked Path (Algorithm 3)
                    </div>
                    <div className="text-slate-200 bg-slate-900/90 border border-slate-800 rounded-lg p-2 text-[11px] leading-relaxed">
                      {eaResult.path.map(nodeLabel).join(" → ")}
                    </div>
                  </div>

                  {/* Query Metrics */}
                  <div className="pt-2 border-t border-slate-800/80 grid grid-cols-3 gap-2 text-[11px]">
                    <div>
                      <div className="text-slate-500">Queue Pops</div>
                      <div className="font-mono text-slate-200">{eaResult.metrics.queuePops}</div>
                    </div>
                    <div>
                      <div className="text-slate-500">Eval TTFs</div>
                      <div className="font-mono text-slate-200">
                        {eaResult.metrics.evaluatedTTFs}
                      </div>
                    </div>
                    <div>
                      <div className="text-slate-500">Latency</div>
                      <div className="font-mono text-slate-200">
                        {eaResult.metrics.executionTimeMs} ms
                      </div>
                    </div>
                  </div>
                </div>
              )}
            </section>
          )}

          {/* Profile Query Controls & Chart */}
          {queryMode === "profile" && profileResult && (
            <section className="space-y-3">
              <ProfileChart
                profile={profileResult}
                nodes={network.nodes}
                currentDepartureTime={departureTime}
                selectedIntervalIndex={selectedIntervalIdx}
                onSelectInterval={handleSelectInterval}
              />

              <div className="bg-slate-950/80 border border-slate-800 rounded-xl p-3">
                <div className="text-[11px] font-medium text-slate-400 flex items-center gap-1.5 mb-2">
                  <Activity className="w-3.5 h-3.5 text-sky-400" />
                  Profile Query Phases (Table 4)
                </div>
                <div className="grid grid-cols-4 gap-2 text-[11px]">
                  <div>
                    <div className="text-slate-500">Corridor</div>
                    <div className="font-mono text-slate-200">
                      {profileResult.metrics.corridorTimeMs} ms
                    </div>
                  </div>
                  <div>
                    <div className="text-slate-500">Reconstruct</div>
                    <div className="font-mono text-slate-200">
                      {profileResult.metrics.reconstructTimeMs} ms
                    </div>
                  </div>
                  <div>
                    <div className="text-slate-500">Contract</div>
                    <div className="font-mono text-slate-200">
                      {profileResult.metrics.contractTimeMs} ms
                    </div>
                  </div>
                  <div>
                    <div className="text-slate-500">Extract</div>
                    <div className="font-mono text-slate-200">
                      {profileResult.metrics.extractTimeMs} ms
                    </div>
                  </div>
                </div>
              </div>
            </section>
          )}
        </aside>

        {/* Right Interactive Map */}
        <section className="lg:col-span-8 xl:col-span-8 min-h-[540px] lg:min-h-[calc(100vh-7.5rem)]">
          <RoutingMap
            nodes={network.nodes}
            arcs={network.arcs}
            sourceNode={sourceNode}
            targetNode={targetNode}
            activePath={activePath}
            corridorArcIds={eaResult?.corridorArcIds}
            departureTime={departureTime}
            userLocation={userLocation}
            selectionMode={selectionMode}
            onSelectNode={handleSelectNode}
          />
        </section>
      </main>
    </div>
  );
}
