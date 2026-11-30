"use client";

import { useActionState, startTransition, type ReactNode } from "react";
import { saveSettings, type SaveState } from "@/app/(app)/settings/actions";

// Submits by hand instead of through <form action>, so a rejected save keeps what the person
// typed (React resets a form after its action runs).
export default function SettingsForm({ children, saveLabel, disabled }: { children: ReactNode; saveLabel: string; disabled: boolean }) {
  const [state, action, pending] = useActionState<SaveState, FormData>(saveSettings, null);
  return (
    <form
      onSubmit={(e) => {
        e.preventDefault();
        const fd = new FormData(e.currentTarget);
        startTransition(() => action(fd));
      }}
      className="flex flex-col gap-4"
    >
      <fieldset disabled={disabled || pending} className="flex flex-col gap-4">{children}</fieldset>
      {state && (
        <div className={`rounded-lg border px-3 py-2 text-sm ${state.ok ? "border-status-ok/40 bg-status-ok/10" : "border-status-critical/40 bg-status-critical/10"}`}>
          {state.messages.map((m) => <p key={m}>{m}</p>)}
        </div>
      )}
      {!disabled && (
        <div>
          <button type="submit" disabled={pending} className="rounded-lg bg-accent px-5 py-2.5 text-sm font-semibold text-accent-ink disabled:opacity-50">
            {saveLabel}
          </button>
        </div>
      )}
    </form>
  );
}
