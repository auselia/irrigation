import { NextResponse, type NextRequest } from "next/server";
import { getSession } from "@/lib/session";
import { exportRange } from "@/lib/export";

const cell = (v: unknown) => {
  const s = String(v ?? "");
  const safe = /^[=+\-@\t\r]/.test(s) ? `'${s}` : s;
  return /[",\n\r]/.test(safe) ? `"${safe.replace(/"/g, '""')}"` : safe;
};

// Same layout as the lab PC's events-YYYY-MM.csv.
export async function GET(request: NextRequest) {
  const { supabase: db, user, role } = await getSession();
  if (!user || !role) return new NextResponse("Unauthorized", { status: 401 });
  const sp = request.nextUrl.searchParams;
  const range = exportRange(sp.get("from"), sp.get("to"));
  if (!range) return new NextResponse("Bad date range (at most 92 days)", { status: 400 });

  const lines = ["ts_utc,boot_id,seq,kind,target,data_json"];
  let offset = 0;
  for (;;) {
    const { data, error } = await db.from("events").select("ts, boot_id, seq, kind, target, data")
      .gte("ts", range.from.toISOString()).lt("ts", range.to.toISOString())
      .order("ts", { ascending: true }).order("boot_id").order("seq").range(offset, offset + 999);
    if (error) return new NextResponse("Export failed", { status: 500 });
    for (const e of data ?? []) {
      lines.push([new Date(e.ts).toISOString(), e.boot_id, e.seq, e.kind, e.target, JSON.stringify(e.data)].map(cell).join(","));
    }
    if (!data || data.length < 1000) break;
    offset += 1000;
  }
  return new NextResponse(lines.join("\n") + "\n", {
    headers: {
      "Content-Type": "text/csv; charset=utf-8",
      "Content-Disposition": `attachment; filename="auselia-events-${sp.get("from")}_${sp.get("to")}.csv"`,
      "Cache-Control": "no-store",
    },
  });
}
