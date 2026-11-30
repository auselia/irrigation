import type { ReactNode } from "react";
import type { Health } from "@/lib/rig";

export function Card({ title, right, children, className = "" }: { title?: ReactNode; right?: ReactNode; children: ReactNode; className?: string }) {
  return (
    <section className={`rounded-xl border border-border bg-bg p-4 ${className}`}>
      {(title || right) && (
        <div className="mb-3 flex items-center justify-between gap-3">
          {title && <h2 className="font-[family-name:var(--font-display)] text-sm font-semibold">{title}</h2>}
          {right}
        </div>
      )}
      {children}
    </section>
  );
}

const TONE = {
  ok: "bg-status-ok",
  warn: "bg-status-stress",
  down: "bg-status-critical",
  idle: "bg-status-idle",
} as const;
export type Tone = keyof typeof TONE;

export function Dot({ tone }: { tone: Tone | Health }) {
  return <span aria-hidden="true" className={`inline-block h-2 w-2 shrink-0 rounded-full ${TONE[tone]}`} />;
}

export function Badge({ tone, children }: { tone: Tone; children: ReactNode }) {
  return (
    <span className="inline-flex items-center gap-1.5 rounded-full border border-border px-2 py-0.5 text-xs text-ink2">
      <Dot tone={tone} />
      {children}
    </span>
  );
}

export function Stat({ label, value, unit, sub }: { label: string; value: ReactNode; unit?: string; sub?: ReactNode }) {
  return (
    <div>
      <div className="label">{label}</div>
      <div className="mt-0.5 font-[family-name:var(--font-display)] text-lg font-semibold tabular-nums">
        {value}
        {unit && <span className="ml-1 text-xs font-normal text-ink2">{unit}</span>}
      </div>
      {sub && <div className="text-xs text-ink2">{sub}</div>}
    </div>
  );
}

export function PageTitle({ children, sub }: { children: ReactNode; sub?: ReactNode }) {
  return (
    <div className="mb-5">
      <h1 className="font-[family-name:var(--font-display)] text-2xl font-semibold tracking-tight">{children}</h1>
      {sub && <p className="mt-1 max-w-2xl text-sm text-ink2">{sub}</p>}
    </div>
  );
}

export function Notice({ tone = "ok", children }: { tone?: "ok" | "error"; children: ReactNode }) {
  const cls = tone === "error" ? "border-status-critical/40 bg-status-critical/10" : "border-status-ok/40 bg-status-ok/10";
  return <p className={`rounded-lg border px-3 py-2 text-sm ${cls}`}>{children}</p>;
}

export const fmt = (v: unknown, digits = 0) =>
  typeof v === "number" && Number.isFinite(v)
    ? v.toLocaleString("es-CL", { minimumFractionDigits: digits, maximumFractionDigits: digits })
    : "—";
