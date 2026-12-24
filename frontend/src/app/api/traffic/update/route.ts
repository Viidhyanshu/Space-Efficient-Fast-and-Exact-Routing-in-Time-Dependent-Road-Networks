import { timingSafeEqual } from "crypto";
import { NextRequest, NextResponse } from "next/server";

const API_BASE = process.env.NEXT_PUBLIC_API_URL ?? "http://localhost:8080";
const ADMIN_API_KEY = process.env.ADMIN_API_KEY ?? "";

function isAuthorized(provided: string | null): boolean {
  if (!ADMIN_API_KEY || !provided) return false;
  const a = Buffer.from(provided);
  const b = Buffer.from(ADMIN_API_KEY);
  if (a.length !== b.length) return false;
  return timingSafeEqual(a, b);
}

export async function POST(req: NextRequest) {
  if (!ADMIN_API_KEY) {
    return NextResponse.json(
      { error: "ADMIN_API_KEY not configured on server" },
      { status: 500 }
    );
  }

  if (!isAuthorized(req.headers.get("x-api-key"))) {
    return NextResponse.json({ error: "Unauthorized" }, { status: 401 });
  }

  let body: string;
  try {
    body = await req.text();
  } catch {
    return NextResponse.json({ error: "Invalid request body" }, { status: 400 });
  }

  const graphId = req.nextUrl.searchParams.get("graph_id");
  const qs = graphId ? `?graph_id=${encodeURIComponent(graphId)}` : "";

  const res = await fetch(`${API_BASE}/api/traffic/update${qs}`, {
    method: "POST",
    headers: {
      "Content-Type": "application/json",
      "X-API-Key": ADMIN_API_KEY,
    },
    body,
  });

  const text = await res.text();
  return new NextResponse(text, {
    status: res.status,
    headers: { "Content-Type": "application/json" },
  });
}
