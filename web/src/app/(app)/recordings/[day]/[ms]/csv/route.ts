import { getSession } from "@/lib/session";
import { findRecord, isDay, recordCsv } from "@/lib/recordings";
import { dayBinary } from "@/lib/recordings-store";

// One record as CSV, for spreadsheets and AI chats. Storage RLS still decides access.
export async function GET(_req: Request, { params }: { params: Promise<{ day: string; ms: string }> }) {
  const { day, ms } = await params;
  if (!isDay(day) || !/^\d{10,16}$/.test(ms)) return new Response("not found", { status: 404 });
  const { supabase: db, user, role } = await getSession();
  if (!user || !role) return new Response("forbidden", { status: 403 });
  const bin = await dayBinary(db, day);
  const r = bin ? findRecord(bin, Number(ms)) : null;
  if (!r) return new Response("not found", { status: 404 });
  return new Response(recordCsv(r), {
    headers: {
      "Content-Type": "text/csv; charset=utf-8",
      "Content-Disposition": `attachment; filename="auselia_${day}_${r.type}_${r.counter}.csv"`,
      "Cache-Control": "private, no-store",
    },
  });
}
