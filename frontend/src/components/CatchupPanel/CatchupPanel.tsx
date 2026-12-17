"use client";

import { useEffect, useState } from "react";
import type { MapTheme } from "@/components/ThemeToggle";
import type {
  EngineStats,
  IntervalResponse,
  ProfileResponse,
  RouteResponse,
} from "@/lib/catchupApi";

export interface CatchupPanelProps {
  theme: MapTheme;
  stats: EngineStats | null;
  route: RouteResponse | null;
  profile: ProfileResponse | null;
  interval: IntervalResponse | null;
  departureSec: number;
  onChangeDepartureSec: (sec: number) => void;
  onSimulateTraffic: () => void;
  backendConnected: boolean;
  loading: boolean;
  directionsOpen?: boolean;
}

function formatClock(sec: number): string {
  const s = Math.max(0, Math.floor(sec)) % 86400;
  const h = Math.floor(s / 3600);
  const m = Math.floor((s % 3600) / 60);
  return `${String(h).padStart(2, "0")}:${String(m).padStart(2, "0")}`;
}

function formatDuration(sec: number): string {
  if (sec < 60) return `${sec.toFixed(1)} s`;
  const m = Math.floor(sec / 60);
  const s = Math.round(sec % 60);
  return `${m}m ${s}s`;
}

export default function CatchupPanel({
  theme,
  stats,
  route,
  profile,
  interval,
  departureSec,
  onChangeDepartureSec,
  onSimulateTraffic,
  backendConnected,
  loading,
  directionsOpen = false,
}: CatchupPanelProps) {
  const [collapsed, setCollapsed] = useState(false);

  useEffect(() => {
    if (typeof window !== "undefined" && window.innerWidth < 640) {
      setCollapsed(true);
    }
  }, []);

  const isDark = theme === "dark";
  const cardCls = isDark
    ? "bg-slate-900/92 text-slate-100 border-slate-700/80"
    : "bg-white/94 text-slate-900 border-slate-200";
  const subCls = isDark ? "text-slate-400" : "text-slate-500";
  const pillCls = isDark ? "bg-slate-800 text-slate-200" : "bg-slate-100 text-slate-700";

  // Build SVG polyline points for 24h PLF chart
  const svgW = 300;
  const svgH = 74;
  let polyPoints = "";
  const cursorX = (departureSec / 86400) * svgW;
  let bestX: number | null = null;

  if (profile && profile.found && profile.breakpoints.length > 0) {
    const bps = profile.breakpoints;
    const minD = profile.min_travel_time;
    const maxD = Math.max(profile.max_travel_time, minD + 1);
    const pts = [...bps, { t: 86400, d: bps[0].d }];
    polyPoints = pts
      .map((bp) => {
        const x = (bp.t / 86400) * svgW;
        const y = svgH - 8 - ((bp.d - minD) / (maxD - minD)) * (svgH - 16);
        return `${x.toFixed(1)},${y.toFixed(1)}`;
      })
      .join(" ");
    if (interval && interval.found) {
      bestX = (interval.best_departure_time / 86400) * svgW;
    }
  }

  return (
    <div
      className={`${
        directionsOpen ? "hidden sm:block " : ""
      }fixed bottom-3 left-3 right-[4.25rem] sm:left-auto sm:right-16 sm:bottom-4 sm:w-[340px] z-30 rounded-2xl border p-3 sm:p-3.5 shadow-xl backdrop-blur-md ${cardCls}`}
    >
      <div className={`flex items-center justify-between gap-2 ${collapsed ? "" : "mb-2"}`}>
        <button
          type="button"
          onClick={() => setCollapsed((c) => !c)}
          aria-expanded={!collapsed}
          className="flex items-center gap-2 min-w-0 cursor-pointer text-left"
        >
          <span
            className={`inline-block h-2.5 w-2.5 shrink-0 rounded-full ${
              backendConnected ? "bg-emerald-500" : "bg-amber-500"
            }`}
          />
          <span className="text-[11px] sm:text-xs font-semibold tracking-wide uppercase truncate">
            CATCHUp TD-CCH
          </span>
        </button>
        <div className="flex items-center gap-1.5 shrink-0">
          {stats ? (
            <span className={`text-[10px] sm:text-[11px] px-2 py-0.5 rounded-full font-mono ${pillCls}`}>
              {stats.nodes}N · {(stats.expansion_memory_bytes / 1024).toFixed(1)} KB
            </span>
          ) : (
            <span className={`text-[10px] sm:text-[11px] px-2 py-0.5 rounded-full font-mono ${pillCls}`}>
              {formatClock(departureSec)}
            </span>
          )}
          <button
            type="button"
            onClick={() => setCollapsed((c) => !c)}
            aria-label={collapsed ? "Expand CATCHUp panel" : "Collapse CATCHUp panel"}
            className={`p-1 rounded-full transition cursor-pointer ${
              isDark ? "hover:bg-slate-800 text-slate-300" : "hover:bg-slate-100 text-slate-600"
            }`}
          >
            <svg
              className={`w-3.5 h-3.5 transition-transform ${collapsed ? "rotate-180" : ""}`}
              viewBox="0 0 24 24"
              fill="none"
              stroke="currentColor"
              strokeWidth="2.4"
              strokeLinecap="round"
              strokeLinejoin="round"
            >
              <path d="m6 9 6 6 6-6" />
            </svg>
          </button>
        </div>
      </div>

      {!collapsed && (
        <>
          {/* Departure Time Slider */}
      <div className="mb-2.5">
        <div className="flex items-center justify-between text-xs mb-1">
          <span className={subCls}>Departure Time</span>
          <span className="font-mono font-semibold">{formatClock(departureSec)}</span>
        </div>
        <input
          type="range"
          min={0}
          max={86340}
          step={300}
          value={departureSec}
          onChange={(e) => onChangeDepartureSec(Number(e.target.value))}
          className="w-full accent-sky-500 cursor-pointer"
        />
      </div>

      {/* Route & Baseline Telemetry */}
      {route && route.found ? (
        <div className="grid grid-cols-3 gap-1.5 mb-2.5 text-center">
          <div className={`rounded-lg p-1.5 ${pillCls}`}>
            <div className={`text-[10px] ${subCls}`}>Travel Time</div>
            <div className="text-xs font-semibold">{formatDuration(route.travel_time)}</div>
          </div>
          <div className={`rounded-lg p-1.5 ${pillCls}`}>
            <div className={`text-[10px] ${subCls}`}>CCH-EA</div>
            <div className="text-xs font-mono font-semibold">
              {route.execution_time_ms.toFixed(2)} ms
            </div>
          </div>
          <div className={`rounded-lg p-1.5 ${pillCls}`}>
            <div className={`text-[10px] ${subCls}`}>Pops</div>
            <div className="text-xs font-mono font-semibold">
              {route.queue_pops}
              {route.baseline_queue_pops ? `/${route.baseline_queue_pops}` : ""}
            </div>
          </div>
        </div>
      ) : (
        <div className={`text-xs mb-2 ${subCls}`}>
          {loading
            ? "Computing time-dependent shortest path..."
            : backendConnected
              ? "Open Directions and pick Origin & Destination to route."
              : "Start backend (`./bin/routing_engine`) on :8080 for live routing."}
        </div>
      )}

      {/* 24h PLF Profile Chart */}
      {polyPoints && (
        <div className="mb-2">
          <div className="flex items-center justify-between text-[11px] mb-1">
            <span className={subCls}>
              24h Profile ({profile?.distinct_paths ?? 1} path
              {(profile?.distinct_paths ?? 1) > 1 ? "s" : ""})
            </span>
            {interval && interval.found && (
              <span className="text-emerald-500 font-mono font-medium">
                Best: {formatClock(interval.best_departure_time)} (
                {formatDuration(interval.min_travel_time)})
              </span>
            )}
          </div>
          <svg
            viewBox={`0 0 ${svgW} ${svgH}`}
            className={`w-full h-[74px] rounded-lg ${isDark ? "bg-slate-800/80" : "bg-slate-100"}`}
          >
            <polyline
              fill="none"
              stroke="#38bdf8"
              strokeWidth="2.2"
              points={polyPoints}
            />
            {bestX !== null && (
              <line
                x1={bestX}
                y1={0}
                x2={bestX}
                y2={svgH}
                stroke="#10b981"
                strokeWidth="1.5"
                strokeDasharray="3 3"
              />
            )}
            <line
              x1={cursorX}
              y1={0}
              x2={cursorX}
              y2={svgH}
              stroke="#f43f5e"
              strokeWidth="1.8"
            />
          </svg>
        </div>
      )}

      {/* Live Re-customization Action */}
      {route && route.found && (
        <button
          type="button"
          onClick={onSimulateTraffic}
          className="w-full rounded-lg bg-amber-500/90 hover:bg-amber-500 text-slate-950 font-semibold text-xs py-1.5 transition cursor-pointer"
        >
          Simulate 3× Congestion &amp; Re-Customize
        </button>
      )}
        </>
      )}
    </div>
  );
}
