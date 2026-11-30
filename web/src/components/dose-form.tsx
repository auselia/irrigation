"use client";

import { useActionState, useState } from "react";
import { requestDose, type ActionState } from "@/app/command-actions";

export default function DoseForm({ plant, label, confirmText, sendLabel, max }: {
  plant: string; label: string; confirmText: string; sendLabel: string; max: number;
}) {
  const [state, action, pending] = useActionState<ActionState, FormData>(requestDose, null);
  const [ml, setMl] = useState("50");
  return (
    <form
      action={action}
      onSubmit={(e) => {
        if (!window.confirm(confirmText.replace("{ml}", ml))) e.preventDefault();
      }}
      className="flex flex-wrap items-end gap-2"
    >
      <input type="hidden" name="plant" value={plant} />
      <label className="flex flex-col gap-1">
        <span className="label">{label}</span>
        <input name="ml" type="number" min={1} max={max} step={1} value={ml} onChange={(e) => setMl(e.target.value)}
          className="field w-28" required />
      </label>
      <button type="submit" disabled={pending} className="rounded-lg bg-accent px-4 py-2 text-sm font-semibold text-accent-ink disabled:opacity-50">
        {sendLabel}
      </button>
      {state && <span className={`text-sm ${state.ok ? "text-ink2" : "text-status-critical"}`}>{state.message}</span>}
    </form>
  );
}
