import { redirect } from "next/navigation";
import Wordmark from "@/components/wordmark";
import { signInWithGoogle } from "@/app/actions";
import { getLang, getSession } from "@/lib/session";
import { STR } from "@/lib/i18n";

export default async function LoginPage({ searchParams }: { searchParams: Promise<{ error?: string; next?: string }> }) {
  const { user, role } = await getSession();
  if (user && role) redirect("/");
  const { error, next } = await searchParams;
  const t = STR[await getLang()];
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
        <form action={signInWithGoogle} className="mt-6">
          {next && <input type="hidden" name="next" value={next} />}
          <button type="submit" className="flex w-full items-center justify-center gap-2 rounded-lg bg-accent px-4 py-2.5 text-sm font-semibold text-accent-ink">
            <svg viewBox="0 0 24 24" width="16" height="16" aria-hidden="true">
              <path fill="currentColor" d="M21.35 11.1H12v2.98h5.35c-.23 1.4-1.66 4.1-5.35 4.1-3.22 0-5.85-2.67-5.85-5.96S8.78 6.26 12 6.26c1.83 0 3.06.78 3.76 1.45l2.57-2.47C16.68 3.7 14.55 2.75 12 2.75 6.9 2.75 2.75 6.9 2.75 12S6.9 21.25 12 21.25c6.92 0 9.5-4.86 9.5-7.4 0-.5-.05-.88-.15-1.25Z" />
            </svg>
            {t.loginGoogle}
          </button>
        </form>
      </div>
    </main>
  );
}
