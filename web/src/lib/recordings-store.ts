import type { SupabaseClient } from "@supabase/supabase-js";
import { dayOf, parseIndex, type IndexRow } from "@/lib/recordings";

// Storage access for the recordings pages. Everything goes through the signed-in user's client,
// so the bucket's RLS (can_view) decides what anyone can read.

const BUCKET = "recordings";
export const LINK_SECONDS = 3600;

export async function listFiles(db: SupabaseClient) {
  const { data, error } = await db.storage.from(BUCKET).list("", { limit: 1000, sortBy: { column: "name", order: "desc" } });
  return { files: (data ?? []).filter((f) => f.id), error };
}

export async function listDays(db: SupabaseClient): Promise<string[]> {
  const { files } = await listFiles(db);
  return [...new Set(files.map((f) => (f.name.startsWith("events_") ? dayOf(f.name) : null)).filter((d): d is string => !!d))]
    .sort()
    .reverse();
}

export async function dayIndex(db: SupabaseClient, day: string): Promise<IndexRow[] | null> {
  const { data } = await db.storage.from(BUCKET).download(`events_${day}.csv`);
  return data ? parseIndex(await data.text()) : null;
}

export async function dayBinary(db: SupabaseClient, day: string): Promise<ArrayBuffer | null> {
  const { data } = await db.storage.from(BUCKET).download(`watch_${day}.bin`);
  return data ? data.arrayBuffer() : null;
}

export async function signedLinks(db: SupabaseClient, names: string[]): Promise<Map<string, string>> {
  if (!names.length) return new Map();
  const { data } = await db.storage.from(BUCKET).createSignedUrls(names, LINK_SECONDS, { download: true });
  return new Map((data ?? []).flatMap((l) => (l.signedUrl && l.path ? [[l.path, l.signedUrl] as const] : [])));
}
