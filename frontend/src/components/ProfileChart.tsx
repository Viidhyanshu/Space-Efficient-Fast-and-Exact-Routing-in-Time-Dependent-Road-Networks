"use client";

import type { PathInterval, ProfileQueryResult, RoadNode } from "@/types/routing";

interface ProfileChartProps {
  profile: ProfileQueryResult;
  nodes: RoadNode[];
  currentDepartureTime: number;
  selectedIntervalIndex: number | null;
  onSelectInterval: (interval: PathInterval, index: number) => void;
}

export function formatTimeOfDay(seconds: number): string {
  const norm = ((seconds % 86400) + 86400) % 86400;
  const h = Math.floor(norm / 3600);
  const m = Math.floor((norm % 3600) / 60);
  return `${String(h).padStart(2, "0")}:${String(m).padStart(2, "0")}`;
}

export function formatDuration(seconds: number): string {
  const mins = Math.floor(seconds / 60);
  const secs = Math.round(seconds % 60);
  if (mins === 0) return `${secs}s`;
  return `${mins}m ${secs}s`;
}

export default function ProfileChart({
  profile,
  nodes,
  currentDepartureTime,
  selectedIntervalIndex,
  onSelectInterval,
}: ProfileChartProps) {
  const pts = profile.travelTimeProfile;
  if (pts.length === 0) return null;

  const width = 520;
  const height = 160;
  const padL = 42;
  const padR = 14;
  const padT = 14;
  const padB = 26;
  const innerW = width - padL - padR;
  const innerH = height - padT - padB;

  const minTT = Math.min(...pts.map((p) => p.travelTime));
  const maxTT = Math.max(...pts.map((p) => p.travelTime));
  const rangeTT = Math.max(1, maxTT - minTT);

  const toX = (t: number) => padL + (t / 86400) * innerW;
  const toY = (tt: number) => padT + innerH - ((tt - minTT) / rangeTT) * innerH;

  const polylinePoints = pts.map((p) => `${toX(p.departureTime)},${toY(p.travelTime)}`).join(" ");
  const areaPoints = `${toX(0)},${padT + innerH} ${polylinePoints} ${toX(86400)},${padT + innerH}`;
  const cursorX = toX(currentDepartureTime);

  const nodeLabel = (id: number) => nodes.find((n) => n.id === id)?.label ?? `${id}`;

  return (
    <div className="space-y-3">
      <div className="flex items-center justify-between text-xs text-slate-400">
        <span>24h Travel Time Profile f_st(τ) (Algorithm 4)</span>
        <span>
          {profile.distinctPathCount} distinct path{profile.distinctPathCount === 1 ? "" : "s"} ·{" "}
          {profile.metrics.pathSwitches} switch{profile.metrics.pathSwitches === 1 ? "" : "es"}
        </span>
      </div>

      {/* SVG Piecewise Linear Function Chart */}
      <div className="bg-slate-950/70 border border-slate-800 rounded-lg p-2">
        <svg viewBox={`0 0 ${width} ${height}`} className="w-full h-auto overflow-visible">
          {/* Grid lines */}
          {[0, 0.5, 1].map((frac) => {
            const y = padT + innerH * (1 - frac);
            const val = minTT + rangeTT * frac;
            return (
              <g key={frac}>
                <line
                  x1={padL}
                  y1={y}
                  x2={width - padR}
                  y2={y}
                  stroke="#1e293b"
                  strokeDasharray="3 3"
                />
                <text x={padL - 6} y={y + 3} textAnchor="end" className="fill-slate-500 text-[10px]">
                  {Math.round(val / 60)}m
                </text>
              </g>
            );
          })}

          {/* X-axis ticks */}
          {[0, 21600, 43200, 64800, 86400].map((t) => (
            <text
              key={t}
              x={toX(t)}
              y={height - 6}
              textAnchor="middle"
              className="fill-slate-500 text-[10px]"
            >
              {formatTimeOfDay(t)}
            </text>
          ))}

          {/* Area under PLF */}
          <polygon points={areaPoints} fill="rgba(56, 189, 248, 0.12)" />

          {/* Travel time curve */}
          <polyline
            fill="none"
            stroke="#38bdf8"
            strokeWidth="2.2"
            points={polylinePoints}
          />

          {/* Current departure time cursor */}
          <line
            x1={cursorX}
            y1={padT}
            x2={cursorX}
            y2={padT + innerH}
            stroke="#f59e0b"
            strokeWidth="1.5"
            strokeDasharray="4 3"
          />
        </svg>
      </div>

      {/* Path Switches (Algorithm 6: UnpackPaths) */}
      <div className="space-y-1.5">
        <div className="text-xs font-medium text-slate-300">
          Shortest Path Switches Over Day (Algorithm 6: UnpackPaths)
        </div>
        <div className="max-h-40 overflow-y-auto space-y-1.5 pr-1">
          {profile.pathIntervals.map((interval, idx) => {
            const active = selectedIntervalIndex === idx;
            return (
              <button
                key={`${interval.startTime}-${idx}`}
                onClick={() => onSelectInterval(interval, idx)}
                className={`w-full text-left px-2.5 py-2 rounded-lg border text-xs transition ${
                  active
                    ? "bg-sky-500/15 border-sky-400 text-sky-100"
                    : "bg-slate-900/70 border-slate-800 text-slate-300 hover:border-slate-700"
                }`}
              >
                <div className="flex items-center justify-between font-mono text-[11px]">
                  <span className="text-sky-300">
                    {formatTimeOfDay(interval.startTime)} – {formatTimeOfDay(interval.endTime)}
                  </span>
                  <span className="text-slate-400">~{formatDuration(interval.avgTravelTime)}</span>
                </div>
                <div className="mt-1 text-[11px] text-slate-400 truncate">
                  {interval.path.map(nodeLabel).join(" → ")}
                </div>
              </button>
            );
          })}
        </div>
      </div>
    </div>
  );
}
