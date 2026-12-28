// Lab PC bridge sync. See docs/CONTRACT.md section 3. The bridge calls this every ~10 s, and the
// controller itself calls it over Wi-Fi once a minute (its key is kind 'controller').
//
// Auth: apikey header = project publishable key (platform gate, public by design),
// x-bridge-key = the rig's own secret, stored only as a SHA-256 hash in bridge_keys.
//
// In:  latest controller status, new samples and events (idempotent), the applied settings
//      version, and results of commands it ran.
// Out: the desired settings if newer than what the controller applied, and pending commands.

import "@supabase/functions-js/edge-runtime.d.ts";
import { withSupabase } from "@supabase/server";

const MAX_BODY = 1_000_000;
const MAX_ITEMS = 500;
const MAX_KEY_LENGTH = 200;
const COMMAND_MAX_AGE_S = 120;
const DIRECT_FRESH_MS = 180_000;

type Obj = Record<string, unknown>;
const obj = (v: unknown): Obj | null => (v && typeof v === "object" && !Array.isArray(v) ? (v as Obj) : null);
const arr = (v: unknown): unknown[] => (Array.isArray(v) ? v : []);
const iso = (v: unknown): string | null => {
  if (typeof v !== "string") return null;
  const d = new Date(v);
  // Reject clocks that are clearly wrong (no NTP yet): before 2026 or more than 10 min ahead.
  if (Number.isNaN(d.getTime()) || d.getUTCFullYear() < 2026 || d.getTime() > Date.now() + 600_000) return null;
  return d.toISOString();
};
const json = (body: unknown, status = 200) =>
  new Response(JSON.stringify(body), { status, headers: { "Content-Type": "application/json" } });

// Both callers report the same controller, so keep the newest status. The lab PC can hold an old
// one. The broker's will ({"online": false}, no time) only counts if the controller has not
// called in over Wi-Fi lately.
function newerStatus(next: Obj, cur: Obj | null, direct: boolean, nowMs: number): boolean {
  const t = iso(next.ts);
  if (!t) {
    const seen = Date.parse(String(cur?.direct_seen_at ?? ""));
    return direct || Number.isNaN(seen) || nowMs - seen > DIRECT_FRESH_MS;
  }
  const before = Date.parse(String(obj(cur?.status)?.ts ?? ""));
  return Number.isNaN(before) || Date.parse(t) >= before;
}

async function sha256Hex(input: string): Promise<string> {
  const digest = await crypto.subtle.digest("SHA-256", new TextEncoder().encode(input));
  return Array.from(new Uint8Array(digest)).map((b) => b.toString(16).padStart(2, "0")).join("");
}

// A sample's data is a flat CSV row: column -> number | boolean | string | null.
function cleanSample(v: unknown): { ts: string; data: Obj } | null {
  const o = obj(v);
  const ts = iso(o?.ts);
  const data = obj(o?.data);
  if (!ts || !data) return null;
  const out: Obj = {};
  let n = 0;
  for (const [k, val] of Object.entries(data)) {
    if (++n > 200 || !/^[a-z0-9_]{1,40}$/.test(k)) continue;
    if (val === null || typeof val === "boolean") out[k] = val;
    else if (typeof val === "number" && Number.isFinite(val)) out[k] = val;
    else if (typeof val === "string") out[k] = val.slice(0, 100);
  }
  return { ts, data: out };
}

function cleanEvent(v: unknown): Obj | null {
  const o = obj(v);
  const ts = iso(o?.ts);
  const seq = Number(o?.seq);
  const boot = typeof o?.boot_id === "string" ? o.boot_id : "";
  const kind = typeof o?.kind === "string" ? o.kind : "";
  if (!ts || !Number.isInteger(seq) || seq < 0 || !/^[A-Za-z0-9]{1,32}$/.test(boot) || !/^[a-z_]{1,40}$/.test(kind)) {
    return null;
  }
  const data = obj(o?.data) ?? {};
  if (JSON.stringify(data).length > 10_000) return null;
  const target = typeof o?.target === "string" ? o.target.slice(0, 20) : "";
  return { boot_id: boot, seq, ts, kind, target, data };
}

export default {
  fetch: withSupabase({ auth: ["publishable", "secret"] }, async (req, ctx) => {
    if (req.method !== "POST") return json({ error: "method not allowed" }, 405);

    const key = req.headers.get("x-bridge-key");
    if (!key || key.length < 32 || key.length > MAX_KEY_LENGTH) return json({ error: "unauthorized" }, 401);
    const db = ctx.supabaseAdmin;
    const { data: found } = await db.from("bridge_keys").select("id, kind").eq("key_hash", await sha256Hex(key)).maybeSingle();
    if (!found) return json({ error: "unauthorized" }, 401);
    const direct = found.kind === "controller";

    if (Number(req.headers.get("content-length") ?? "0") > MAX_BODY) return json({ error: "body too large" }, 413);
    const raw = await req.text();
    if (raw.length > MAX_BODY) return json({ error: "body too large" }, 413);
    let body: Obj;
    try {
      body = obj(JSON.parse(raw)) ?? {};
    } catch {
      return json({ error: "invalid JSON" }, 400);
    }

    const now = new Date().toISOString();

    // 1. Samples and events. Duplicates are ignored, so the bridge can always re-send.
    const samples = arr(body.samples).slice(0, MAX_ITEMS).map(cleanSample).filter((x) => x !== null);
    if (samples.length) {
      const { error } = await db.from("samples").upsert(samples, { onConflict: "ts", ignoreDuplicates: true });
      if (error) {
        console.error("samples failed", error);
        return json({ error: "samples failed" }, 500);
      }
    }
    const events = arr(body.events).slice(0, MAX_ITEMS).map(cleanEvent).filter((x) => x !== null);
    if (events.length) {
      const { error } = await db.from("events").upsert(events, { onConflict: "boot_id,seq", ignoreDuplicates: true });
      if (error) {
        console.error("events failed", error);
        return json({ error: "events failed" }, 500);
      }
    }

    // 2. Controller status and applied settings version. The newest of the two callers wins.
    const status = obj(body.status);
    const applied = obj(body.applied);
    const { data: cur } = await db.from("controller_status")
      .select("status, applied, direct_seen_at").eq("id", 1).maybeSingle();
    const patch: Obj = { updated_at: now, [direct ? "direct_seen_at" : "bridge_seen_at"]: now };
    if (status && JSON.stringify(status).length <= 5000 && newerStatus(status, cur, direct, Date.now())) {
      patch.status = status;
    }
    if (applied && JSON.stringify(applied).length <= 5000 &&
        Number(applied.version ?? 0) >= Number(obj(cur?.applied)?.version ?? 0)) {
      patch.applied = applied;
    }
    await db.from("controller_status").update(patch).eq("id", 1);

    // 3. Command results. Only commands that were handed out can finish.
    for (const r of arr(body.results).slice(0, 20)) {
      const o = obj(r);
      const id = Number(o?.id);
      if (!o || !Number.isInteger(id)) continue;
      const result = { ok: o.ok === true, error: typeof o.error === "string" ? o.error.slice(0, 200) : undefined };
      await db.from("commands")
        .update({ status: o.ok === true ? "done" : "failed", result, finished_at: now })
        .eq("id", id).eq("status", "sent");
    }

    // 4. Expire stale commands (pending too long, or sent with no result), then hand out the rest.
    const cutoff = new Date(Date.now() - COMMAND_MAX_AGE_S * 1000).toISOString();
    await db.from("commands").update({ status: "expired", finished_at: now })
      .eq("status", "pending").lt("created_at", cutoff);
    await db.from("commands").update({ status: "failed", result: { ok: false, error: "no result from the controller" }, finished_at: now })
      .eq("status", "sent").lt("sent_at", cutoff);
    const { data: cmds } = await db.from("commands")
      .update({ status: "sent", sent_at: now })
      .eq("status", "pending")
      .select("id, kind, target, payload, created_at")
      .order("id", { ascending: true });

    // 5. Desired settings, only when newer than what the controller says it applied.
    const appliedVersion = Number(applied?.version ?? 0);
    const { data: latest } = await db.from("config_versions")
      .select("version, config").order("version", { ascending: false }).limit(1).maybeSingle();
    const config = latest && latest.version > appliedVersion ? { ...latest.config, version: latest.version } : null;

    return json({
      ok: true,
      stored: { samples: samples.length, events: events.length },
      config,
      commands: (cmds ?? []).map((c) => {
        const p = (c.payload ?? {}) as Obj;
        return { id: c.id, kind: c.kind, target: c.target, ...p, issued_at: c.created_at };
      }),
    });
  }),
};
