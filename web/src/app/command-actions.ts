"use server";

import { revalidatePath } from "next/cache";
import { createClient } from "@/lib/supabase/server";
import { getLang } from "@/lib/session";
import { STR } from "@/lib/i18n";

export type ActionState = { ok: boolean; message: string } | null;

function friendly(msg: string, t: (typeof STR)["es"]): string {
  if (msg.includes("not_allowed")) return t.errNotAllowed;
  if (msg.includes("bad_amount")) return t.errBadAmount;
  if (msg.includes("too_many_open_commands")) return t.errTooManyCommands;
  return t.errGeneric;
}

// The database functions check the role and the limits; these only pass input through and
// turn the error into a sentence.
export async function requestDose(_: ActionState, formData: FormData): Promise<ActionState> {
  const t = STR[await getLang()];
  const plant = String(formData.get("plant") ?? "");
  const ml = Number(String(formData.get("ml") ?? "").replace(",", "."));
  if (!Number.isFinite(ml) || ml < 1 || ml > 300) return { ok: false, message: t.errBadAmount };
  const db = await createClient();
  const { error } = await db.rpc("request_dose", { plant, ml });
  if (error) return { ok: false, message: friendly(error.message, t) };
  revalidatePath(`/plants/${plant}`);
  return { ok: true, message: t.cmd_pending };
}

export async function resetAlarm(formData: FormData) {
  const db = await createClient();
  const { error } = await db.rpc("request_alarm_reset", {
    target_id: String(formData.get("target") ?? ""),
    alarm_code: String(formData.get("code") ?? ""),
  });
  if (error) console.error("reset alarm failed", error.message);
  revalidatePath("/");
}
