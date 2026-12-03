"use client";

import type { MapTheme } from "@/components/ThemeToggle";

export interface TrafficDelaysCardProps {
  theme: MapTheme;
}

export default function TrafficDelaysCard({ theme }: TrafficDelaysCardProps) {
  const isDark = theme === "dark";

  return (
    <section className="px-5 py-4 space-y-1.5">
      <h3
        className={`text-[15px] font-semibold leading-snug ${
          isDark ? "text-slate-100" : "text-slate-900"
        }`}
      >
        Delays
      </h3>
      <p
        className={`text-[13px] ${
          isDark ? "text-slate-400" : "text-slate-600"
        }`}
      >
        Moderate traffic in this area
      </p>
      <p
        className={`pt-2 text-[13.5px] leading-relaxed ${
          isDark ? "text-slate-200" : "text-slate-800"
        }`}
      >
        No known road disruptions. Traffic incidents will show up here.
      </p>
    </section>
  );
}
