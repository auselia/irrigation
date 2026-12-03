"use client";

import { useState } from "react";
import { CartesianGrid, Legend, Line, LineChart, ReferenceArea, ResponsiveContainer, Tooltip, XAxis, YAxis } from "recharts";

type Wave = { t: number } & Record<string, number>;
type Spec = { khz: number } & Record<string, number>;
type Series = { key: string; label: string; color: string };

const tooltipStyle = { background: "var(--bg)", border: "1px solid var(--border)", borderRadius: 8, color: "var(--ink)" };

export function WaveChart({ data, series }: { data: Wave[]; series: Series[] }) {
  return (
    <div style={{ height: 320 }} className="w-full text-xs">
      <ResponsiveContainer width="100%" height="100%">
        <LineChart data={data} margin={{ top: 8, right: 8, bottom: 0, left: 0 }}>
          <CartesianGrid stroke="var(--border)" vertical={false} />
          <XAxis dataKey="t" type="number" domain={[-200, 1500]} allowDataOverflow unit=" µs"
            stroke="var(--ink2)" tickLine={false} axisLine={false} minTickGap={40} />
          <YAxis stroke="var(--ink2)" tickLine={false} axisLine={false} width={52} unit=" mV" />
          <Tooltip labelFormatter={(v) => `${Number(v).toFixed(1)} µs`}
            formatter={(v, name) => [`${Number(v).toFixed(1)} mV`, series.find((s) => s.key === name)?.label ?? name]}
            contentStyle={tooltipStyle} />
          <Legend formatter={(v) => series.find((s) => s.key === v)?.label ?? v} />
          {series.map((s) => (
            <Line key={s.key} dataKey={s.key} stroke={s.color} dot={false} strokeWidth={1} isAnimationActive={false} />
          ))}
        </LineChart>
      </ResponsiveContainer>
    </div>
  );
}

export function SpectrumChart({ data, series }: { data: Spec[]; series: Series[] }) {
  return (
    <div style={{ height: 260 }} className="w-full text-xs">
      <ResponsiveContainer width="100%" height="100%">
        <LineChart data={data} margin={{ top: 8, right: 8, bottom: 0, left: 0 }}>
          <CartesianGrid stroke="var(--border)" vertical={false} />
          <ReferenceArea x1={100} x2={500} fill="var(--chart-2)" fillOpacity={0.12} />
          <XAxis dataKey="khz" type="number" domain={[0, "dataMax"]} unit=" kHz" stroke="var(--ink2)" tickLine={false} axisLine={false} />
          <YAxis scale="log" domain={["auto", "auto"]} allowDataOverflow stroke="var(--ink2)" tickLine={false} axisLine={false} width={52}
            tickFormatter={(v) => Number(v).toExponential(0)} />
          <Tooltip labelFormatter={(v) => `${Number(v).toFixed(0)} kHz`}
            formatter={(v, name) => [Number(v).toFixed(1), series.find((s) => s.key === name)?.label ?? name]}
            contentStyle={tooltipStyle} />
          <Legend formatter={(v) => series.find((s) => s.key === v)?.label ?? v} />
          {series.map((s) => (
            <Line key={s.key} dataKey={s.key} stroke={s.color} dot={false} strokeWidth={1.2} isAnimationActive={false} />
          ))}
        </LineChart>
      </ResponsiveContainer>
    </div>
  );
}

export function CopyBox({ text, copyLabel, copiedLabel }: { text: string; copyLabel: string; copiedLabel: string }) {
  const [done, setDone] = useState(false);
  return (
    <div>
      <textarea readOnly value={text} rows={8}
        className="w-full rounded-lg border border-border bg-page p-3 font-mono text-xs text-ink" />
      <button type="button" className="mt-2 rounded-lg bg-accent px-3 py-1.5 text-sm font-semibold text-accent-ink"
        onClick={async () => { await navigator.clipboard.writeText(text); setDone(true); setTimeout(() => setDone(false), 2000); }}>
        {done ? copiedLabel : copyLabel}
      </button>
    </div>
  );
}
