"use client";

import { CartesianGrid, Line, LineChart, ReferenceLine, ResponsiveContainer, Tooltip, XAxis, YAxis } from "recharts";

type Point = { t: number } & Record<string, number | null>;
type Series = { key: string; label: string; color: string; unit: string };

const LAB_TZ = "America/Santiago";
const tick = (ms: number) =>
  new Intl.DateTimeFormat("es-CL", { timeZone: LAB_TZ, day: "numeric", month: "short" }).format(ms);
const full = (ms: number) =>
  new Intl.DateTimeFormat("es-CL", { timeZone: LAB_TZ, day: "numeric", month: "short", hour: "2-digit", minute: "2-digit", hourCycle: "h23" }).format(ms);

export default function TimeChart({ data, series, reference, height = 220 }: {
  data: Point[]; series: Series[]; reference?: { y: number; label: string } | null; height?: number;
}) {
  return (
    <div style={{ height }} className="w-full text-xs">
      <ResponsiveContainer width="100%" height="100%">
        <LineChart data={data} margin={{ top: 8, right: 8, bottom: 0, left: 0 }}>
          <CartesianGrid stroke="var(--border)" vertical={false} />
          <XAxis dataKey="t" type="number" scale="time" domain={["dataMin", "dataMax"]} tickFormatter={tick}
            stroke="var(--ink2)" tickLine={false} axisLine={false} minTickGap={40} />
          <YAxis stroke="var(--ink2)" tickLine={false} axisLine={false} width={48} domain={["auto", "auto"]} />
          <Tooltip
            labelFormatter={(v) => full(Number(v))}
            formatter={(v, name) => {
              const s = series.find((x) => x.key === name);
              return [`${Number(v).toLocaleString("es-CL", { maximumFractionDigits: 1 })} ${s?.unit ?? ""}`, s?.label ?? name];
            }}
            contentStyle={{ background: "var(--bg)", border: "1px solid var(--border)", borderRadius: 8, color: "var(--ink)" }}
          />
          {reference && (
            <ReferenceLine y={reference.y} stroke="var(--chart-2)" strokeDasharray="4 4"
              label={{ value: reference.label, position: "insideTopRight", fill: "var(--ink2)", fontSize: 11 }} />
          )}
          {series.map((s) => (
            <Line key={s.key} dataKey={s.key} name={s.key} stroke={s.color} dot={false} strokeWidth={1.8}
              isAnimationActive={false} connectNulls={false} />
          ))}
        </LineChart>
      </ResponsiveContainer>
    </div>
  );
}
