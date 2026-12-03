"use client";

import { useRef } from "react";
import type { MapTheme } from "@/components/ThemeToggle";

export interface CompassButtonProps {
  theme: MapTheme;
  bearing: number;
  onRotate: (bearing: number) => void;
  onResetNorth: () => void;
}

export default function CompassButton({
  theme,
  bearing,
  onRotate,
  onResetNorth,
}: CompassButtonProps) {
  const isDark = theme === "dark";
  const dragRef = useRef<{
    active: boolean;
    startAngle: number;
    startBearing: number;
    cx: number;
    cy: number;
  } | null>(null);

  const getAngleDeg = (x: number, y: number, cx: number, cy: number) =>
    (Math.atan2(y - cy, x - cx) * 180) / Math.PI;

  const handlePointerDown = (e: React.PointerEvent<HTMLButtonElement>) => {
    const rect = e.currentTarget.getBoundingClientRect();
    const cx = rect.left + rect.width / 2;
    const cy = rect.top + rect.height / 2;

    e.currentTarget.setPointerCapture(e.pointerId);
    dragRef.current = {
      active: true,
      startAngle: getAngleDeg(e.clientX, e.clientY, cx, cy),
      startBearing: bearing,
      cx,
      cy,
    };
  };

  const handlePointerMove = (e: React.PointerEvent<HTMLButtonElement>) => {
    const drag = dragRef.current;
    if (!drag || !drag.active) return;

    const dx = e.clientX - drag.cx;
    const dy = e.clientY - drag.cy;
    // Avoid jitter when pointer is dead-center over the 4px pivot
    if (dx * dx + dy * dy < 16) return;

    const currentAngle = getAngleDeg(e.clientX, e.clientY, drag.cx, drag.cy);
    const delta = currentAngle - drag.startAngle;
    onRotate(drag.startBearing - delta);
  };

  const handlePointerUp = (e: React.PointerEvent<HTMLButtonElement>) => {
    if (dragRef.current) {
      dragRef.current.active = false;
      dragRef.current = null;
    }
    if (e.currentTarget.hasPointerCapture(e.pointerId)) {
      e.currentTarget.releasePointerCapture(e.pointerId);
    }
  };

  return (
    <button
      type="button"
      onPointerDown={handlePointerDown}
      onPointerMove={handlePointerMove}
      onPointerUp={handlePointerUp}
      onPointerCancel={handlePointerUp}
      onDoubleClick={onResetNorth}
      aria-label="Drag to rotate map, double-click to reset North"
      title="Drag to rotate in any direction • Double-click for North"
      className={`fixed top-4 right-3 z-20 w-10 h-10 flex items-center justify-center rounded-full shadow-md border backdrop-blur-md transition cursor-grab active:cursor-grabbing select-none touch-none ${
        isDark
          ? "bg-slate-900/90 border-slate-700 text-slate-100 hover:bg-slate-800"
          : "bg-white/95 border-slate-200 text-slate-800 hover:bg-slate-100"
      }`}
    >
      <svg className="w-6 h-6 pointer-events-none" viewBox="0 0 24 24" fill="none">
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
