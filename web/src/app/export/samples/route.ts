import { NextResponse, type NextRequest } from "next/server";
import { getSession } from "@/lib/session";
import { csvHeader, csvRow, type SampleData } from "@/lib/columns";
import { exportRange } from "@/lib/export";

const PAGE = 1000;

// Streams the rows page by page (PostgREST returns at most 1000 per request), keyed on ts so
// pages never overlap or skip.
export async function GET(request: NextRequest) {
  const { supabase: db, user, role } = await getSession();
  if (!user || !role) return new NextResponse("Unauthorized", { status: 401 });
  const sp = request.nextUrl.searchParams;
  const range = exportRange(sp.get("from"), sp.get("to"));
  if (!range) return new NextResponse("Bad date range (at most 92 days)", { status: 400 });

  const enc = new TextEncoder();
  const stream = new ReadableStream({
    async start(controller) {
      controller.enqueue(enc.encode(csvHeader() + "\n"));
      let after = range.from.toISOString();
      let first = true;
      for (;;) {
        let q = db.from("samples").select("ts, data").lt("ts", range.to.toISOString());
        q = first ? q.gte("ts", after) : q.gt("ts", after);
        const { data, error } = await q.order("ts", { ascending: true }).limit(PAGE);
        if (error) { controller.error(error); return; }
        const rows = (data ?? []) as { ts: string; data: SampleData }[];
        if (rows.length) controller.enqueue(enc.encode(rows.map((r) => csvRow(new Date(r.ts).toISOString(), r.data)).join("\n") + "\n"));
        if (rows.length < PAGE) break;
        after = rows[rows.length - 1].ts;
        first = false;
      }
      controller.close();
    },
  });
  return new NextResponse(stream, {
    headers: {
      "Content-Type": "text/csv; charset=utf-8",
      "Content-Disposition": `attachment; filename="auselia-${sp.get("from")}_${sp.get("to")}.csv"`,
      "Cache-Control": "no-store",
    },
  });
}
