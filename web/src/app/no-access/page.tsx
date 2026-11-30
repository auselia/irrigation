import { redirect } from "next/navigation";
import { signOut } from "@/app/actions";
import { getLang, getSession } from "@/lib/session";
import { STR, fill } from "@/lib/i18n";

export default async function NoAccessPage() {
  const { user, role } = await getSession();
  if (!user) redirect("/login");
  if (role) redirect("/");
  const t = STR[await getLang()];
  return (
    <main className="flex flex-1 items-center justify-center px-4 py-12">
      <div className="w-full max-w-sm rounded-2xl border border-border bg-bg p-8">
        <h1 className="font-[family-name:var(--font-display)] text-xl font-semibold">{t.notListedTitle}</h1>
        <p className="mt-3 text-sm text-ink2">{fill(t.notListedBody, { email: user.email ?? "" })}</p>
        <form action={signOut} className="mt-6">
          <button type="submit" className="text-sm underline">{t.signOut}</button>
        </form>
      </div>
    </main>
  );
}
