"use server";

import { redirect } from "next/navigation";
import { revalidatePath } from "next/cache";
import { createClient } from "@/lib/supabase/server";

const ROLES = new Set(["admin", "operator", "viewer"]);

// RLS on people allows these only for admins; everything else is input cleanup.
export async function addPerson(formData: FormData) {
  const email = String(formData.get("email") ?? "").trim().toLowerCase();
  const role = String(formData.get("role") ?? "");
  const name = String(formData.get("name") ?? "").trim().slice(0, 100);
  if (!/^[^@\s]+@[^@\s]+\.[^@\s]+$/.test(email) || email.length > 320) redirect("/people?error=email");
  if (!ROLES.has(role)) redirect("/people?error=generic");
  const db = await createClient();
  const { error } = await db.from("people").insert({ email, role, name });
  if (error) redirect(`/people?error=${error.code === "23505" ? "exists" : "generic"}`);
  revalidatePath("/people");
}

export async function changeRole(formData: FormData) {
  const email = String(formData.get("email") ?? "");
  const role = String(formData.get("role") ?? "");
  if (!ROLES.has(role)) return;
  const db = await createClient();
  await db.from("people").update({ role }).eq("email", email);
  revalidatePath("/people");
}

export async function removePerson(formData: FormData) {
  const db = await createClient();
  await db.from("people").delete().eq("email", String(formData.get("email") ?? ""));
  revalidatePath("/people");
}
