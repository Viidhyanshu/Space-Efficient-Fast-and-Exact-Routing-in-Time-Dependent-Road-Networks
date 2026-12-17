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
      className={`fixed top-3 right-3 sm:top-4 sm:right-3 z-20 w-12 h-12 flex items-center justify-center rounded-full shadow-md border backdrop-blur-md transition cursor-grab active:cursor-grabbing select-none touch-none ${
        isDark
          ? "bg-slate-900/90 border-slate-700 text-slate-100 hover:bg-slate-800"
          : "bg-white/95 border-slate-200 text-slate-800 hover:bg-slate-100"
      }`}
    >
      <div
        className="relative w-10 h-10 flex items-center justify-center pointer-events-none"
        style={{ transform: `rotate(${-bearing}deg)` }}
      >
        <span className="absolute top-0 left-1/2 -translate-x-1/2 text-[8px] font-bold leading-none text-[#ef4444]">
          N
        </span>
        <span className="absolute bottom-0 left-1/2 -translate-x-1/2 text-[8px] font-bold leading-none opacity-75">
          S
        </span>
        <span className="absolute left-0 top-1/2 -translate-y-1/2 text-[8px] font-bold leading-none opacity-75">
          W
        </span>
        <span className="absolute right-0 top-1/2 -translate-y-1/2 text-[8px] font-bold leading-none opacity-75">
          E
        </span>
        <i
          className="fa-regular fa-compass text-[18px]"
          style={{ transform: "rotate(-45deg)" }}
        />
      </div>
    </button>
  );
}
