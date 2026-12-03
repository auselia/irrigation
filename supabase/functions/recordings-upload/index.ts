// Receives the files of the lab logger's watch folder (tools/upload_recordings.py, run on the
// Auselia watch PC) and stores them in the private `recordings` bucket, overwriting the
// previous copy, since the daily files keep growing during the day.
//
//   PUT /functions/v1/recordings-upload?name=events_20261203.csv
//   apikey: <publishable key>          (platform gate, as for devices)
//   X-Upload-Token: <RECORDINGS_UPLOAD_TOKEN secret>
//   body: the file bytes
//
// Only flat file names are accepted, so the PC can never write outside the bucket's top level.

import "@supabase/functions-js/edge-runtime.d.ts";
import { withSupabase } from "@supabase/server";

const jsonResponse = (body: unknown, status = 200) =>
  new Response(JSON.stringify(body), { status, headers: { "Content-Type": "application/json" } });

const MAX_BYTES = 50 * 1024 * 1024;
const NAME_RE = /^[A-Za-z0-9][A-Za-z0-9._-]{0,99}$/;

async function sha256(s: string): Promise<Uint8Array> {
  return new Uint8Array(await crypto.subtle.digest("SHA-256", new TextEncoder().encode(s)));
}

// Compares digests, so the comparison takes the same time whatever the token's length or content.
async function tokenMatches(given: string | null, expected: string | undefined): Promise<boolean> {
  if (!given || !expected || given.length > 200) return false;
  const [a, b] = await Promise.all([sha256(given), sha256(expected)]);
  let diff = 0;
  for (let i = 0; i < a.length; i++) diff |= a[i] ^ b[i];
  return diff === 0;
}

export default {
  fetch: withSupabase({ auth: ["publishable", "secret"] }, async (req, ctx) => {
    if (req.method !== "PUT") return jsonResponse({ error: "method not allowed" }, 405);

    if (!(await tokenMatches(req.headers.get("x-upload-token"), Deno.env.get("RECORDINGS_UPLOAD_TOKEN")))) {
      return jsonResponse({ error: "invalid or missing X-Upload-Token" }, 401);
    }

    const name = new URL(req.url).searchParams.get("name") ?? "";
    if (!NAME_RE.test(name) || name.includes("..")) return jsonResponse({ error: "bad file name" }, 400);

    if (Number(req.headers.get("content-length") ?? "0") > MAX_BYTES) {
      return jsonResponse({ error: "file too large" }, 413);
    }
    const bytes = new Uint8Array(await req.arrayBuffer());
    if (bytes.length > MAX_BYTES) return jsonResponse({ error: "file too large" }, 413);

    const { error } = await ctx.supabaseAdmin.storage.from("recordings").upload(name, bytes, {
      upsert: true,
      contentType: name.endsWith(".csv") ? "text/csv" : name.endsWith(".png") ? "image/png"
        : name.endsWith(".log") || name.endsWith(".txt") ? "text/plain" : "application/octet-stream",
    });
    if (error) {
      console.error("recordings-upload storage failed", name, error);
      return jsonResponse({ error: "storage failed" }, 502);
    }
    return jsonResponse({ ok: true, name, bytes: bytes.length });
  }),
};
