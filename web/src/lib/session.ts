import { cache } from "react";
import { cookies } from "next/headers";
import { redirect } from "next/navigation";
import { createClient } from "@/lib/supabase/server";
import { STR, type Lang } from "@/lib/i18n";

export type Role = "admin" | "operator" | "viewer";

export async function getLang(): Promise<Lang> {
  const v = (await cookies()).get("lang")?.value;
  return v === "en" ? "en" : "es";
}

// One lookup per request: who is signed in and what their role is (null = not on the list).
export const getSession = cache(async () => {
  const supabase = await createClient();
  const { data: { user } } = await supabase.auth.getUser();
  if (!user) return { supabase, user: null, role: null as Role | null };
  const { data } = await supabase.rpc("my_role");
  const role = data === "admin" || data === "operator" || data === "viewer" ? (data as Role) : null;
  return { supabase, user, role };
});

// For pages: signed in and on the list, or redirected/blocked.
export async function requireMember() {
  const s = await getSession();
  if (!s.user) redirect("/login");
  if (!s.role) redirect("/no-access");
  const lang = await getLang();
  return { ...s, user: s.user, role: s.role, lang, t: STR[lang] };
}

export const canOperate = (role: Role | null) => role === "admin" || role === "operator";
