import { notFound } from "next/navigation";
import { Card, Notice, PageTitle } from "@/components/ui";
import { requireMember } from "@/lib/session";
import { tr } from "@/lib/i18n";
import { addPerson, changeRole, removePerson } from "./actions";

const ROLES = ["admin", "operator", "viewer"] as const;

export default async function PeoplePage({ searchParams }: PageProps<"/people">) {
  const { supabase: db, role, t, user } = await requireMember();
  if (role !== "admin") notFound();
  const { error } = (await searchParams) as { error?: string };
  const { data } = await db.from("people").select("email, role, name").order("email");
  const me = (user.email ?? "").toLowerCase();
  const message = error === "email" ? t.errEmail : error === "exists" ? t.errExists : error ? t.errGeneric : null;

  return (
    <>
      <PageTitle sub={t.peopleIntro}>{t.peopleTitle}</PageTitle>
      {message && <div className="mb-4"><Notice tone="error">{message}</Notice></div>}
      <Card>
        <ul className="flex flex-col divide-y divide-border">
          {(data ?? []).map((p) => (
            <li key={p.email} className="flex flex-wrap items-center gap-3 py-2.5 text-sm">
              <span className="min-w-0 flex-1">
                <span className="font-medium">{p.name || p.email}</span>
                {p.name && <span className="ml-2 text-ink2">{p.email}</span>}
                {p.email === me && <span className="ml-2 text-xs text-ink2">({t.you})</span>}
              </span>
              {p.email === me ? (
                <span className="text-ink2">{tr(t, `role_${p.role}`, p.role)}</span>
              ) : (
                <>
                  <form action={changeRole} className="flex items-center gap-2">
                    <input type="hidden" name="email" value={p.email} />
                    <select name="role" defaultValue={p.role} className="field w-auto">
                      {ROLES.map((r) => <option key={r} value={r}>{tr(t, `role_${r}`, r)}</option>)}
                    </select>
                    <button type="submit" className="rounded-md border border-border px-2 py-1 text-xs">OK</button>
                  </form>
                  <form action={removePerson}>
                    <input type="hidden" name="email" value={p.email} />
                    <button type="submit" className="text-xs text-status-critical underline">{t.remove}</button>
                  </form>
                </>
              )}
            </li>
          ))}
        </ul>
        <form action={addPerson} className="mt-4 flex flex-wrap items-end gap-3 border-t border-border pt-4">
          <label className="flex flex-1 flex-col gap-1"><span className="label">{t.email}</span>
            <input name="email" type="email" required className="field min-w-56" /></label>
          <label className="flex flex-col gap-1"><span className="label">{t.name}</span>
            <input name="name" type="text" className="field w-40" /></label>
          <label className="flex flex-col gap-1"><span className="label">{t.role}</span>
            <select name="role" defaultValue="viewer" className="field w-auto">
              {ROLES.map((r) => <option key={r} value={r}>{tr(t, `role_${r}`, r)}</option>)}
            </select></label>
          <button type="submit" className="rounded-lg bg-accent px-4 py-2 text-sm font-semibold text-accent-ink">{t.add}</button>
        </form>
      </Card>
    </>
  );
}
