// Server-side reads, all through the signed-in user's RLS-scoped client.
import type { SupabaseClient } from "@supabase/supabase-js";
import type { SampleData } from "./columns";
import type { Settings } from "./config";
import type { EventRow, StatusRow } from "./rig";

export type ConfigRow = { version: number; config: Settings; note: string; created_by_email: string; created_at: string };
export type CommandRow = {
  id: number; kind: string; target: string; payload: Record<string, unknown>; status: string;
  result: Record<string, unknown> | null; created_by_email: string; created_at: string;
};

export async function latestConfig(db: SupabaseClient): Promise<ConfigRow | null> {
  const { data } = await db.from("config_versions")
    .select("version, config, note, created_by_email, created_at")
    .order("version", { ascending: false }).limit(1).maybeSingle();
  return (data as ConfigRow | null) ?? null;
}

export async function latestSample(db: SupabaseClient): Promise<{ ts: string; data: SampleData } | null> {
  const { data } = await db.from("samples").select("ts, data").order("ts", { ascending: false }).limit(1).maybeSingle();
  return (data as { ts: string; data: SampleData } | null) ?? null;
}

export async function controllerStatus(db: SupabaseClient): Promise<StatusRow | null> {
  const { data } = await db.from("controller_status").select("status, applied, bridge_seen_at, direct_seen_at").eq("id", 1).maybeSingle();
  return (data as StatusRow | null) ?? null;
}

export async function eventsSince(db: SupabaseClient, since: Date, target?: string, limit = 1000): Promise<EventRow[]> {
  let q = db.from("events").select("boot_id, seq, ts, kind, target, data").gte("ts", since.toISOString());
  if (target) q = q.eq("target", target);
  const { data } = await q.order("ts", { ascending: false }).limit(limit);
  return (data as EventRow[] | null) ?? [];
}

export async function recentCommands(db: SupabaseClient, target?: string, limit = 10): Promise<CommandRow[]> {
  let q = db.from("commands").select("id, kind, target, payload, status, result, created_by_email, created_at");
  if (target) q = q.eq("target", target);
  const { data } = await q.order("id", { ascending: false }).limit(limit);
  return (data as CommandRow[] | null) ?? [];
}

export async function series(db: SupabaseClient, cols: string[], from: Date, to: Date, bucketS: number) {
  const { data } = await db.rpc("sample_series", {
    cols, from_ts: from.toISOString(), to_ts: to.toISOString(), bucket_s: bucketS,
  });
  return ((data ?? []) as { ts: string; data: Record<string, number> }[]);
}
