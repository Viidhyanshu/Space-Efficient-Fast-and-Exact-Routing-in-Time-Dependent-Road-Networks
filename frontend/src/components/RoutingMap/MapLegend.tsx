"use client";

export default function MapLegend() {
  return (
    <div className="absolute bottom-4 left-4 z-[1000] bg-slate-900/90 backdrop-blur border border-slate-700/80 rounded-lg px-3 py-2 text-xs text-slate-200 flex flex-wrap gap-3 shadow-lg">
      <span className="flex items-center gap-1.5">
        <span className="w-2.5 h-2.5 rounded-full bg-emerald-500 inline-block" /> Source (s)
      </span>
      <span className="flex items-center gap-1.5">
        <span className="w-2.5 h-2.5 rounded-full bg-rose-500 inline-block" /> Target (t)
      </span>
      <span className="flex items-center gap-1.5">
        <span className="w-3 h-1 bg-sky-400 inline-block rounded" /> Shortest Path
      </span>
      <span className="flex items-center gap-1.5">
        <span className="w-2.5 h-2.5 rounded-full bg-blue-500 inline-block" /> Your Location
      </span>
    </div>
  );
}
