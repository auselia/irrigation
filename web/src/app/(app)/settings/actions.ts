"use server";

import { revalidatePath } from "next/cache";
import { createClient } from "@/lib/supabase/server";
import { getLang } from "@/lib/session";
import { STR, fill } from "@/lib/i18n";
import { latestConfig } from "@/lib/data";
import { settingsFromForm } from "@/lib/config";

export type SaveState = { ok: boolean; messages: string[]; fields: string[] } | null;

export async function saveSettings(_: SaveState, formData: FormData): Promise<SaveState> {
  const t = STR[await getLang()];
  const db = await createClient();
  const current = await latestConfig(db);
  if (!current) return { ok: false, messages: [t.errGeneric], fields: [] };

  // Optimistic lock: refuse if someone else saved since this form was loaded.
  if (String(formData.get("base_version")) !== String(current.version)) {
    return { ok: false, messages: [fill(t.errStale, { v: current.version })], fields: [] };
  }

  const label = (field: string) => {
    const [scope, key] = field.split(".");
    const name = (t as Record<string, string>)[`f_${key}`] ?? key;
    return scope === "safety" ? name : `${scope.toUpperCase()} · ${name}`;
  };
  const { settings, errors } = settingsFromForm(formData, current.config);
  if (errors.length) {
    return {
      ok: false,
      fields: errors.map((e) => e.field),
      messages: errors.map((e) =>
        e.key === "range" ? fill(t.errRange, { field: label(e.field), min: e.range![0], max: e.range![1] })
        : e.key === "times" ? fill(t.errTimes, { field: label(e.field) })
        : fill(t.errRequired, { field: label(e.field) })),
    };
  }

  const { data, error } = await db.rpc("save_config", {
    new_config: settings,
    change_note: String(formData.get("note") ?? "").slice(0, 500),
  });
  if (error) {
    const m = error.message;
    const msg = m.includes("not_allowed") ? t.errNotAllowed
      : m.includes("too_many_changes") ? t.errTooMany
      : m.includes("invalid_config") ? m.replace(/^.*invalid_config:\s*/, "")
      : t.errGeneric;
    return { ok: false, messages: [msg], fields: [] };
  }
  revalidatePath("/settings");
  return { ok: true, messages: [fill(t.saved, { v: Number(data) })], fields: [] };
}
