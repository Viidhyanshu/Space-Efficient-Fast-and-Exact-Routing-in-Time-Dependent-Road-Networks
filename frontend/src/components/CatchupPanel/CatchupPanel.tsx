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

function formatClock12h(sec: number): string {
  const s = ((Math.floor(sec) % 86400) + 86400) % 86400;
  const h24 = Math.floor(s / 3600);
  const m = Math.floor((s % 3600) / 60);
  const period = h24 >= 12 ? "PM" : "AM";
  const h12 = h24 % 12 === 0 ? 12 : h24 % 12;
  return `${h12}:${String(m).padStart(2, "0")} ${period}`;
}

function formatDuration(sec: number): string {
  if (sec < 60) return `${Math.max(1, Math.round(sec))} sec`;
  const totalMin = Math.round(sec / 60);
  const h = Math.floor(totalMin / 60);
  const m = totalMin % 60;
  if (h === 0) return `${m} min`;
  if (m === 0) return `${h} hr`;
  return `${h} hr ${m} min`;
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
  const [showTechDetails, setShowTechDetails] = useState(false);

  useEffect(() => {
    if (typeof window !== "undefined" && window.innerWidth < 640) {
      setCollapsed(true);
    }
  }, []);

  const isDark = theme === "dark";
  const cardCls = isDark
    ? "bg-slate-900/95 text-slate-100 border-slate-700/80"
    : "bg-white/96 text-slate-900 border-slate-200/90";
  const subCls = isDark ? "text-slate-400" : "text-slate-500";
  const borderCls = isDark ? "border-slate-700/80" : "border-slate-200/90";

  // Build SVG curve + shaded gradient area points for the 24-hour travel time chart
  const svgW = 340;
  const svgH = 104;
  const padL = 44;
  const padR = 10;
  const padT = 10;
  const padB = 20;
  const plotW = svgW - padL - padR;
  const plotH = svgH - padT - padB;

  let polyPoints = "";
  let areaPoints = "";
  const cursorX = padL + (departureSec / 86400) * plotW;
  let bestX: number | null = null;

  if (profile && profile.found && profile.breakpoints.length > 0) {
    const bps = profile.breakpoints;
    const minD = profile.min_travel_time;
    const maxD = Math.max(profile.max_travel_time, minD + 1);
    const pts = [...bps, { t: 86400, d: bps[0].d }];
    polyPoints = pts
      .map((bp) => {
        const x = padL + (bp.t / 86400) * plotW;
        const y = padT + plotH - ((bp.d - minD) / (maxD - minD)) * plotH;
        return `${x.toFixed(1)},${y.toFixed(1)}`;
      })
      .join(" ");
    areaPoints = `${padL},${padT + plotH} ${polyPoints} ${padL + plotW},${padT + plotH}`;
    if (interval && interval.found) {
      bestX = padL + (interval.best_departure_time / 86400) * plotW;
    }
  }

  const sliderPct = Math.min(100, Math.max(0, (departureSec / 86340) * 100));

  const timeSavedSec =
    route && route.found && interval && interval.found
      ? route.travel_time - interval.min_travel_time
      : 0;
  const canSuggestBetterTime =
    interval &&
    interval.found &&
    timeSavedSec >= 120 &&
    Math.abs(interval.best_departure_time - departureSec) >= 300;

  return (
    <div
      className={`${
        directionsOpen ? "hidden sm:block " : ""
      }fixed bottom-3 left-3 right-[4.25rem] sm:left-auto sm:right-16 sm:bottom-4 sm:w-[392px] z-30 rounded-2xl border p-4 shadow-xl backdrop-blur-md ${cardCls}`}
    >
      {/* Header */}
      <div className={`flex items-center justify-between gap-2 ${collapsed ? "" : "mb-3.5"}`}>
        <button
          type="button"
          onClick={() => setCollapsed((c) => !c)}
          aria-expanded={!collapsed}
          className="flex items-center gap-2 min-w-0 cursor-pointer text-left"
        >
          <span
            className={`inline-block h-3 w-3 shrink-0 rounded-full ${
              backendConnected ? "bg-emerald-600" : "bg-amber-500"
            }`}
          />
          <span className="text-[15px] font-bold tracking-tight truncate">
            Trip Time Planner
          </span>
        </button>
        <div className="flex items-center gap-1.5 shrink-0">
          <button
            type="button"
            onClick={() => setCollapsed((c) => !c)}
            aria-label={collapsed ? "Expand Trip Time Planner" : "Collapse Trip Time Planner"}
            className={`p-1 rounded-full transition cursor-pointer ${
              isDark ? "hover:bg-slate-800 text-slate-300" : "hover:bg-slate-100 text-slate-600"
            }`}
          >
            <svg
              className={`w-4 h-4 transition-transform ${collapsed ? "rotate-180" : ""}`}
              viewBox="0 0 24 24"
              fill="none"
              stroke="currentColor"
              strokeWidth="2.2"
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
          <div className="mb-3.5">
            <div className="flex items-center justify-between gap-2 mb-2.5">
              <span className="text-xs font-semibold">When are you leaving?</span>
              <span
                className={`inline-flex items-center gap-1.5 rounded-lg border px-2.5 py-1 text-xs font-semibold tabular-nums ${borderCls} ${
                  isDark ? "bg-slate-800/70" : "bg-white"
                }`}
              >
                <svg className="w-3.5 h-3.5 opacity-80" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2">
                  <circle cx="12" cy="12" r="9" />
                  <path d="M12 7v5l3 2" strokeLinecap="round" />
                </svg>
                {formatClock12h(departureSec)}
              </span>
            </div>
            <input
              type="range"
              min={0}
              max={86340}
              step={300}
              value={departureSec}
              onChange={(e) => onChangeDepartureSec(Number(e.target.value))}
              aria-label="Departure time"
              className="w-full h-2 rounded-full appearance-none cursor-pointer accent-emerald-600"
              style={{
                background: `linear-gradient(to right, #3b9f75 0%, #3b9f75 ${sliderPct}%, ${
                  isDark ? "#334155" : "#e2e8f0"
                } ${sliderPct}%, ${isDark ? "#334155" : "#e2e8f0"} 100%)`,
              }}
            />
            <div className={`flex justify-between text-[10px] mt-1.5 tabular-nums ${subCls}`}>
              <span>12 AM</span>
              <span>6 AM</span>
              <span>12 PM</span>
              <span>6 PM</span>
              <span>12 AM</span>
            </div>
          </div>

          {/* Trip Summary Cards */}
          {route && route.found ? (
            <div className="grid grid-cols-2 gap-2.5 mb-3">
              <div
                className={`flex items-center gap-2.5 rounded-xl border px-3 py-2.5 ${
                  isDark
                    ? "bg-emerald-500/10 border-emerald-500/20"
                    : "bg-emerald-50/60 border-emerald-100"
                }`}
              >
                <span
                  className={`flex h-9 w-9 shrink-0 items-center justify-center rounded-full ${
                    isDark ? "bg-emerald-500/20 text-emerald-300" : "bg-emerald-100/80 text-emerald-700"
                  }`}
                >
                  <svg className="w-4 h-4" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2">
                    <circle cx="12" cy="12" r="9" />
                    <path d="M12 7v5l3 2" strokeLinecap="round" />
                  </svg>
                </span>
                <div className="min-w-0">
                  <div className={`text-[11px] font-medium ${isDark ? "text-emerald-300" : "text-emerald-700"}`}>
                    Trip Duration
                  </div>
                  <div className="text-[15px] font-bold leading-tight tabular-nums truncate">
                    {formatDuration(route.travel_time)}
                  </div>
                  <div className={`text-[10px] truncate ${subCls}`}>Estimated drive time</div>
                </div>
              </div>

              <div
                className={`flex items-center gap-2.5 rounded-xl border px-3 py-2.5 ${
                  isDark
                    ? "bg-sky-500/10 border-sky-500/20"
                    : "bg-sky-50/60 border-sky-100"
                }`}
              >
                <span
                  className={`flex h-9 w-9 shrink-0 items-center justify-center rounded-full ${
                    isDark ? "bg-sky-500/20 text-sky-300" : "bg-sky-100/90 text-blue-600"
                  }`}
                >
                  <svg className="w-4 h-4" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2">
                    <path d="M5 21V4h11l-1.5 4L16 12H5" strokeLinecap="round" strokeLinejoin="round" />
                  </svg>
                </span>
                <div className="min-w-0">
                  <div className={`text-[11px] font-medium ${isDark ? "text-sky-300" : "text-blue-700"}`}>
                    Estimated Arrival
                  </div>
                  <div className="text-[15px] font-bold leading-tight tabular-nums truncate">
                    {formatClock12h(departureSec + route.travel_time)}
                  </div>
                  <div className={`text-[10px] truncate ${subCls}`}>Based on traffic</div>
                </div>
              </div>
            </div>
          ) : (
            <div className={`text-xs leading-relaxed mb-3 rounded-xl border px-3 py-2.5 ${borderCls} ${subCls}`}>
              {loading
                ? "Finding the best time to travel..."
                : backendConnected
                  ? "Pick a starting point and destination in Directions to see travel times throughout the day."
                  : "Live routing is currently unavailable. Please make sure the routing server is running."}
            </div>
          )}

          {/* Best Departure Tip */}
          {canSuggestBetterTime && interval && (
            <div
              className={`flex items-center justify-between gap-2.5 rounded-xl border px-3 py-2.5 mb-3.5 ${
                isDark
                  ? "bg-emerald-500/12 border-emerald-500/25 text-emerald-200"
                  : "bg-emerald-50/75 border-emerald-200/80 text-emerald-900"
              }`}
            >
              <div className="flex items-center gap-2.5 min-w-0">
                <span className="flex h-7 w-7 shrink-0 items-center justify-center rounded-full bg-emerald-600 text-white">
                  <svg className="w-4 h-4" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2.8">
                    <path d="m5 12 4.5 4.5L19 7" strokeLinecap="round" strokeLinejoin="round" />
                  </svg>
                </span>
                <div className="min-w-0 text-xs">
                  <div className="leading-snug">
                    Leave at <strong>{formatClock12h(interval.best_departure_time)}</strong> to save{" "}
                    <strong>{formatDuration(timeSavedSec)}</strong>
                  </div>
                  <div className={`text-[10.5px] ${subCls}`}>
                    Arrive by {formatClock12h(interval.best_departure_time + interval.min_travel_time)}
                  </div>
                </div>
              </div>
              <button
                type="button"
                onClick={() => onChangeDepartureSec(Math.round(interval.best_departure_time / 300) * 300)}
                className="shrink-0 rounded-lg bg-emerald-600 hover:bg-emerald-700 text-white px-3.5 py-1.5 text-xs font-semibold transition cursor-pointer shadow-sm"
              >
                Use
              </button>
            </div>
          )}

          {/* 24-Hour Traffic Chart */}
          {polyPoints && (
            <div className="mb-3">
              <div className="flex items-center justify-between text-xs mb-2">
                <span className="font-semibold">Traffic throughout the day</span>
                <div className="flex items-center gap-3 text-[11px]">
                  <span className={`flex items-center gap-1 ${subCls}`}>
                    <span className="inline-block h-2 w-2 rounded-full bg-rose-500" />
                    Selected
                  </span>
                  {bestX !== null && (
                    <span className={`flex items-center gap-1 ${subCls}`}>
                      <span className="inline-block h-2 w-2 rounded-full bg-emerald-500" />
                      Fastest
                    </span>
                  )}
                </div>
              </div>
              <div className={`rounded-xl border p-1.5 ${borderCls} ${isDark ? "bg-slate-800/60" : "bg-white"}`}>
                <svg
                  viewBox={`0 0 ${svgW} ${svgH}`}
                  className="w-full h-[104px] block"
                  role="img"
                  aria-label="Travel time throughout the day"
                >
                  <defs>
                    <linearGradient id="trafficFill" x1="0" y1="0" x2="0" y2="1">
                      <stop offset="0%" stopColor="#3b82f6" stopOpacity={isDark ? "0.35" : "0.26"} />
                      <stop offset="100%" stopColor="#3b82f6" stopOpacity="0.02" />
                    </linearGradient>
                  </defs>

                  {/* Y-axis traffic level labels */}
                  <text x="4" y={padT + 8} fontSize="8.5" fontWeight="600" fill="#e11d48">
                    Heavy
                  </text>
                  <text x="4" y={padT + plotH / 2 + 3} fontSize="8.5" fontWeight="600" fill="#d97706">
                    Mod
                  </text>
                  <text x="4" y={padT + plotH - 1} fontSize="8.5" fontWeight="600" fill="#2563eb">
                    Light
                  </text>

                  {/* Area + Curve */}
                  <polygon points={areaPoints} fill="url(#trafficFill)" />
                  <polyline
                    fill="none"
                    stroke="#2563eb"
                    strokeWidth="2.2"
                    strokeLinejoin="round"
                    strokeLinecap="round"
                    points={polyPoints}
                  />

                  {/* Fastest & Selected markers */}
                  {bestX !== null && (
                    <line
                      x1={bestX}
                      y1={padT - 4}
                      x2={bestX}
                      y2={padT + plotH}
                      stroke="#10b981"
                      strokeWidth="1.6"
                      strokeDasharray="3 3"
                    />
                  )}
                  <line
                    x1={cursorX}
                    y1={padT - 4}
                    x2={cursorX}
                    y2={padT + plotH}
                    stroke="#e11d48"
                    strokeWidth="1.8"
                  />

                  {/* X-axis labels */}
                  {[
                    { label: "12 AM", f: 0, anchor: "start" as const },
                    { label: "6 AM", f: 0.25, anchor: "middle" as const },
                    { label: "12 PM", f: 0.5, anchor: "middle" as const },
                    { label: "6 PM", f: 0.75, anchor: "middle" as const },
                    { label: "12 AM", f: 1, anchor: "end" as const },
                  ].map((tick) => (
                    <text
                      key={`${tick.label}-${tick.f}`}
                      x={padL + tick.f * plotW}
                      y={svgH - 4}
                      fontSize="8.5"
                      textAnchor={tick.anchor}
                      fill={isDark ? "#94a3b8" : "#64748b"}
                    >
                      {tick.label}
                    </text>
                  ))}
                </svg>
              </div>
              {profile && profile.distinct_paths > 1 && (
                <div className={`text-[11px] mt-1.5 ${subCls}`}>
                  Best route changes depending on departure time ({profile.distinct_paths} options).
                </div>
              )}
            </div>
          )}

          {/* Traffic Simulation Button */}
          {route && route.found && (
            <button
              type="button"
              onClick={onSimulateTraffic}
              className={`w-full inline-flex items-center justify-center gap-2 rounded-xl border text-xs font-semibold py-2.5 transition cursor-pointer ${
                isDark
                  ? "bg-transparent hover:bg-emerald-500/10 text-emerald-300 border-emerald-500/50"
                  : "bg-white hover:bg-emerald-50 text-emerald-700 border-emerald-600/70"
              }`}
            >
              <svg className="w-4 h-4" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2">
                <path d="M4 16l5-5 4 3 7-7" strokeLinecap="round" strokeLinejoin="round" />
                <circle cx="4" cy="16" r="1.5" fill="currentColor" />
                <circle cx="9" cy="11" r="1.5" fill="currentColor" />
                <circle cx="13" cy="14" r="1.5" fill="currentColor" />
                <circle cx="20" cy="7" r="1.5" fill="currentColor" />
              </svg>
              Simulate Heavy Traffic
            </button>
          )}

          {/* Collapsible Technical Details */}
          {(stats || (route && route.found)) && (
            <div className={`mt-3 pt-2.5 border-t ${borderCls}`}>
              <button
                type="button"
                onClick={() => setShowTechDetails((s) => !s)}
                className="flex items-center justify-between w-full text-xs cursor-pointer"
              >
                <span className="font-semibold">Technical details</span>
                <span className={`inline-flex items-center gap-1 font-medium ${isDark ? "text-emerald-300" : "text-emerald-700"}`}>
                  {showTechDetails ? "Show less" : "Show details"}
                  <svg
                    className={`w-3.5 h-3.5 transition-transform ${showTechDetails ? "rotate-180" : ""}`}
                    viewBox="0 0 24 24"
                    fill="none"
                    stroke="currentColor"
                    strokeWidth="2.2"
                    strokeLinecap="round"
                    strokeLinejoin="round"
                  >
                    <path d="m6 9 6 6 6-6" />
                  </svg>
                </span>
              </button>
              {showTechDetails && (
                <div className="grid grid-cols-2 gap-2.5 mt-2.5 text-[11px] tabular-nums">
                  {stats && (
                    <>
                      <div className="flex items-center gap-2">
                        <span className={`flex h-6 w-6 shrink-0 items-center justify-center rounded-full ${isDark ? "bg-slate-800 text-slate-300" : "bg-slate-100 text-slate-600"}`}>
                          <svg className="w-3.5 h-3.5" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2">
                            <path d="M9 3v6H3M15 3v6h6M9 21v-6H3M15 21v-6h6" strokeLinecap="round" strokeLinejoin="round" />
                          </svg>
                        </span>
                        <span className={subCls}>Intersections: <strong className={isDark ? "text-slate-200" : "text-slate-800"}>{stats.nodes}</strong></span>
                      </div>
                      <div className="flex items-center gap-2">
                        <span className={`flex h-6 w-6 shrink-0 items-center justify-center rounded-full ${isDark ? "bg-emerald-500/15 text-emerald-300" : "bg-emerald-50 text-emerald-700"}`}>
                          <svg className="w-3.5 h-3.5" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2">
                            <ellipse cx="12" cy="6" rx="7" ry="3" />
                            <path d="M5 6v6c0 1.66 3.13 3 7 3s7-1.34 7-3V6M5 12v6c0 1.66 3.13 3 7 3s7-1.34 7-3v-6" />
                          </svg>
                        </span>
                        <span className={subCls}>Index: <strong className={isDark ? "text-slate-200" : "text-slate-800"}>{(stats.expansion_memory_bytes / 1024).toFixed(1)} KB</strong></span>
                      </div>
                    </>
                  )}
                  {route && route.found && (
                    <>
                      <div className="flex items-center gap-2">
                        <span className={`flex h-6 w-6 shrink-0 items-center justify-center rounded-full ${isDark ? "bg-emerald-500/15 text-emerald-300" : "bg-emerald-50 text-emerald-700"}`}>
                          <svg className="w-3.5 h-3.5" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2">
                            <circle cx="12" cy="13" r="8" />
                            <path d="M12 9v4l2 2M9 2h6" strokeLinecap="round" />
                          </svg>
                        </span>
                        <span className={subCls}>Search time: <strong className={isDark ? "text-slate-200" : "text-slate-800"}>{route.execution_time_ms.toFixed(2)} ms</strong></span>
                      </div>
                      <div className="flex items-center gap-2">
                        <span className={`flex h-6 w-6 shrink-0 items-center justify-center rounded-full ${isDark ? "bg-emerald-500/15 text-emerald-300" : "bg-emerald-50 text-emerald-700"}`}>
                          <svg className="w-3.5 h-3.5" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2">
                            <path d="M12 3l7 3v6c0 4.5-3 7.5-7 9-4-1.5-7-4.5-7-9V6l7-3z" strokeLinejoin="round" />
                            <path d="m9 12 2 2 4-4" strokeLinecap="round" strokeLinejoin="round" />
                          </svg>
                        </span>
                        <span className={subCls}>Steps checked: <strong className={isDark ? "text-slate-200" : "text-slate-800"}>{route.queue_pops}</strong></span>
                      </div>
                    </>
                  )}
                </div>
              )}
            </div>
          )}
        </>
      )}
    </div>
  );
}
