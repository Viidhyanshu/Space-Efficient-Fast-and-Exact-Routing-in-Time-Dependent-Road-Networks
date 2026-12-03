"use client";

import dynamic from "next/dynamic";

const RoutingMap = dynamic(
  () => import("@/components/RoutingMap").then((mod) => mod.RoutingMap),
  {
    ssr: false,
    loading: () => (
      <div className="w-full h-full min-h-[500px] rounded-xl border border-slate-800 bg-slate-950 flex items-center justify-center text-sm text-slate-400">
        Loading map…
      </div>
    ),
  }
);

export default function Home() {
  return (
    <main className="min-h-screen bg-slate-950 p-4 flex flex-col">
      <div className="flex-1 h-[calc(100vh-2rem)]">
        <RoutingMap />
      </div>
    </main>
  );
}
