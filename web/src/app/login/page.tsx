import { redirect } from "next/navigation";
import Wordmark from "@/components/wordmark";
import GoogleSignIn from "@/components/google-sign-in";
import { safeNext } from "@/lib/safe-next";
import { getLang, getSession } from "@/lib/session";
import { STR } from "@/lib/i18n";

export default async function LoginPage({ searchParams }: { searchParams: Promise<{ error?: string; next?: string }> }) {
  const { user, role } = await getSession();
  if (user && role) redirect("/");
  const { error, next } = await searchParams;
  const lang = await getLang();
  const t = STR[lang];
  const message =
    error === "not_allowed" ? t.loginErrorNotAllowed
    : error === "expired" ? t.loginErrorExpired
    : error ? t.loginErrorGeneric
    : null;

  return (
    <main className="flex flex-1 items-center justify-center px-4 py-12">
      <div className="w-full max-w-sm rounded-2xl border border-border bg-bg p-8">
        <Wordmark size={30} />
        <h1 className="mt-6 font-[family-name:var(--font-display)] text-xl font-semibold">{t.loginTitle}</h1>
        <p className="mt-1 text-sm text-ink2">{t.loginSubtitle}</p>
        {message && (
          <p className="mt-5 rounded-lg border border-status-critical/40 bg-status-critical/10 px-3 py-2 text-sm">{message}</p>
        )}
        <div className="mt-6">
          <GoogleSignIn next={safeNext(next)} lang={lang} errorText={t.loginErrorGeneric} />
        </div>
      </div>
    </main>
  );
}
