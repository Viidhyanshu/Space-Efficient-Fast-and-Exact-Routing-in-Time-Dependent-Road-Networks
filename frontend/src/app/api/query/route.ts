import { NextRequest, NextResponse } from "next/server";
import { findNearestNode, runDemoEarliestArrival } from "@/lib/demoNetwork";

const BACKEND_URL = process.env.CATCHUP_BACKEND_URL;

export async function POST(req: NextRequest) {
  const body = await req.json();
  const {
    sourceNode,
    targetNode,
    sourceLat,
    sourceLon,
    targetLat,
    targetLon,
    departureTime = 28800,
  } = body as {
    sourceNode?: number;
    targetNode?: number;
    sourceLat?: number;
    sourceLon?: number;
    targetLat?: number;
    targetLon?: number;
    departureTime?: number;
  };

  if (BACKEND_URL) {
    try {
      const res = await fetch(`${BACKEND_URL}/query`, {
        method: "POST",
        headers: { "Content-Type": "application/json" },
        body: JSON.stringify(body),
      });
      if (res.ok) {
        const data = await res.json();
        return NextResponse.json({
          ...data,
          metrics: { ...data.metrics, mode: "backend" },
        });
      }
    } catch {
      // Fall back to demo network
    }
  }

  const s =
    typeof sourceNode === "number"
      ? sourceNode
      : typeof sourceLat === "number" && typeof sourceLon === "number"
      ? findNearestNode(sourceLat, sourceLon).id
      : 0;

  const t =
    typeof targetNode === "number"
      ? targetNode
      : typeof targetLat === "number" && typeof targetLon === "number"
      ? findNearestNode(targetLat, targetLon).id
      : 11;

  const result = runDemoEarliestArrival(s, t, departureTime);
  return NextResponse.json(result);
}
