"use client";

import type { MapTheme } from "@/components/ThemeToggle";

export interface CompassButtonProps {
  theme: MapTheme;
  bearing: number;
  onResetNorth: () => void;
}

export default function CompassButton({
  theme,
  bearing,
  onResetNorth,
}: CompassButtonProps) {
  const isDark = theme === "dark";

  return (
    <button
      type="button"
      onClick={onResetNorth}
      aria-label="Reset map orientation to North"
      title="Reset bearing to North"
      className={`fixed top-4 right-3 z-20 w-10 h-10 flex items-center justify-center rounded-full shadow-md border backdrop-blur-md transition cursor-pointer ${
        isDark
          ? "bg-slate-900/90 border-slate-700 text-slate-100 hover:bg-slate-800"
          : "bg-white/95 border-slate-200 text-slate-800 hover:bg-slate-100"
      }`}
    >
      <svg className="w-6 h-6" viewBox="0 0 24 24" fill="none">
        {/* Outer compass ring */}
        <circle
          cx="12"
          cy="12"
          r="9.5"
          stroke={isDark ? "#475569" : "#cbd5e1"}
          strokeWidth="1.5"
        />
        {/* Cardinal tick marks */}
        <path
          d="M12 2.5v1.6M12 19.9v1.6M2.5 12h1.6M19.9 12h1.6"
          stroke={isDark ? "#64748b" : "#94a3b8"}
          strokeWidth="1.4"
          strokeLinecap="round"
        />
        {/* Rotating compass needle */}
        <g
          className="transition-transform duration-100"
          style={{
            transform: `rotate(${-bearing}deg)`,
            transformOrigin: "12px 12px",
          }}
        >
          <polygon points="12,5 14.4,12 12,11 9.6,12" fill="#ef4444" />
          <polygon
            points="12,19 14.4,12 12,13 9.6,12"
            fill={isDark ? "#94a3b8" : "#475569"}
          />
          <circle cx="12" cy="12" r="1.3" fill={isDark ? "#f8fafc" : "#0f172a"} />
        </g>
      </svg>
    </button>
  );
}
