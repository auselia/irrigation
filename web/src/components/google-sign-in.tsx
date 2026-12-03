"use client";

// Google's own "Sign in with Google" button (Google Identity Services). Google hands the browser
// an ID token and Supabase verifies it (signInWithIdToken), so the Google popup names this site,
// admin.auselia.com, rather than the Supabase project URL the redirect flow showed.
// The client ID must be in Supabase's Google provider "Client IDs" and this origin must be an
// authorized JavaScript origin of that client in Google Cloud.

import { useEffect, useRef, useState } from "react";
import { useRouter } from "next/navigation";
import { createClient } from "@/lib/supabase/client";

type CredentialResponse = { credential: string };
type GoogleId = {
  initialize(o: { client_id: string; callback: (r: CredentialResponse) => void; nonce: string; ux_mode: "popup"; use_fedcm_for_button?: boolean }): void;
  renderButton(el: HTMLElement, o: Record<string, string | number>): void;
};
declare global {
  interface Window { google?: { accounts: { id: GoogleId } } }
}

const SCRIPT = "https://accounts.google.com/gsi/client";

async function sha256Hex(s: string): Promise<string> {
  const d = await crypto.subtle.digest("SHA-256", new TextEncoder().encode(s));
  return Array.from(new Uint8Array(d)).map((b) => b.toString(16).padStart(2, "0")).join("");
}

function loadScript(): Promise<void> {
  if (window.google?.accounts?.id) return Promise.resolve();
  return new Promise((resolve, reject) => {
    const existing = document.querySelector<HTMLScriptElement>(`script[src="${SCRIPT}"]`);
    const el = existing ?? Object.assign(document.createElement("script"), { src: SCRIPT, async: true });
    el.addEventListener("load", () => resolve());
    el.addEventListener("error", () => reject(new Error("gsi load failed")));
    if (!existing) document.head.appendChild(el);
  });
}

export default function GoogleSignIn({ next, lang, errorText }: { next: string; lang: "es" | "en"; errorText: string }) {
  const box = useRef<HTMLDivElement>(null);
  const router = useRouter();
  const [failed, setFailed] = useState(false);

  useEffect(() => {
    let cancelled = false;
    (async () => {
      const raw = crypto.randomUUID();
      const hashed = await sha256Hex(raw);
      await loadScript();
      const id = window.google?.accounts.id;
      if (cancelled || !id || !box.current) return;
      id.initialize({
        client_id: process.env.NEXT_PUBLIC_GOOGLE_CLIENT_ID!,
        nonce: hashed,
        ux_mode: "popup",
        use_fedcm_for_button: true,
        callback: async ({ credential }) => {
          const { error } = await createClient().auth.signInWithIdToken({ provider: "google", token: credential, nonce: raw });
          if (error) {
            // The before-user-created hook rejects emails that are not on the people list.
            router.replace(`/login?error=${/not.*(allowed|list)|hook/i.test(error.message) ? "not_allowed" : "generic"}`);
            return;
          }
          router.replace(next);
          router.refresh();
        },
      });
      id.renderButton(box.current, {
        type: "standard", theme: "outline", size: "large", text: "signin_with", shape: "pill",
        logo_alignment: "left", width: box.current.offsetWidth || 300, locale: lang,
      });
    })().catch(() => !cancelled && setFailed(true));
    return () => { cancelled = true; };
  }, [next, lang, router]);

  return (
    <>
      <div ref={box} className="flex min-h-11 w-full justify-center" />
      {failed && <p className="mt-3 text-sm text-ink2">{errorText}</p>}
    </>
  );
}
