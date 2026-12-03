import Link from "next/link";
import Wordmark from "@/components/wordmark";
import Nav from "@/components/nav";
import { setLang, signOut } from "@/app/actions";
import { requireMember } from "@/lib/session";

export default async function AppLayout({ children }: LayoutProps<"/">) {
  const { t, lang, user } = await requireMember();
  // For now the site only offers the lab recordings; the irrigation pages still exist at their
  // URLs but are hidden from the menu until the rig is running.
  const items = [{ href: "/recordings", label: t.navRecordings }];
  return (
    <>
      <header className="border-b border-border bg-bg">
        <div className="mx-auto flex max-w-6xl flex-wrap items-center gap-x-4 gap-y-2 px-4 py-3">
          <Link href="/" className="mr-2"><Wordmark size={24} /></Link>
          <div className="order-3 w-full sm:order-none sm:w-auto sm:flex-1"><Nav items={items} /></div>
          <div className="ml-auto flex items-center gap-3 text-xs text-ink2">
            <form action={setLang}>
              <input type="hidden" name="lang" value={lang === "es" ? "en" : "es"} />
              <button type="submit" className="rounded-md border border-border px-2 py-1 font-mono">{lang === "es" ? "EN" : "ES"}</button>
            </form>
            <span className="hidden md:inline" title={user.email ?? ""}>{user.email}</span>
            <form action={signOut}>
              <button type="submit" className="underline">{t.signOut}</button>
            </form>
          </div>
        </div>
      </header>
      <main className="mx-auto w-full max-w-6xl flex-1 px-4 py-6">{children}</main>
    </>
  );
}
