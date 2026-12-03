"use client";

import { useMemo, useState } from "react";
import { CartesianGrid, Legend, Line, LineChart, ReferenceArea, ResponsiveContainer, Tooltip, XAxis, YAxis } from "recharts";

type Point = Record<string, number>;
type Series = { key: string; label: string; color: string };

const tooltipStyle = { background: "var(--bg)", border: "1px solid var(--border)", borderRadius: 8, color: "var(--ink)" };

// Line chart with drag-to-zoom on the x axis (the y axis refits to what is visible), double-click
// or the button to reset, and channels shown/hidden by clicking the legend.
function ZoomChart({ data, series, xKey, initial, height, xUnit, yLog, yFmt, valueFmt, band, resetLabel, hint }: {
  data: Point[]; series: Series[]; xKey: string; initial: [number, number]; height: number; xUnit: string;
  yLog?: boolean; yFmt?: (v: number) => string; valueFmt: (v: number) => string; band?: [number, number];
  resetLabel: string; hint: string;
}) {
  const [range, setRange] = useState<[number, number]>(initial);
  const [drag, setDrag] = useState<[number, number] | null>(null);
  const [hidden, setHidden] = useState<Set<string>>(new Set());
  const zoomed = range[0] !== initial[0] || range[1] !== initial[1];

  const visible = useMemo(() => data.filter((p) => p[xKey] >= range[0] && p[xKey] <= range[1]), [data, xKey, range]);
  const shown = series.filter((s) => !hidden.has(s.key));

  const finish = () => {
    if (drag) {
      const [a, b] = drag[0] < drag[1] ? drag : [drag[1], drag[0]];
      // Ignore clicks and tiny drags (fewer than ~3 samples wide).
      if (visible.filter((p) => p[xKey] >= a && p[xKey] <= b).length >= 3) setRange([a, b]);
    }
    setDrag(null);
  };

  return (
    <div>
      <div className="mb-1 flex items-center justify-between gap-3 text-xs text-ink2">
        <span>{hint}</span>
        <button type="button" onClick={() => setRange(initial)} disabled={!zoomed}
          className="shrink-0 rounded-md border border-border px-2 py-0.5 disabled:opacity-40">{resetLabel}</button>
      </div>
      <div style={{ height }} className="w-full select-none text-xs" onDoubleClick={() => setRange(initial)}>
        <ResponsiveContainer width="100%" height="100%">
          <LineChart data={visible} margin={{ top: 8, right: 8, bottom: 0, left: 0 }}
            onMouseDown={(e) => { if (e?.activeLabel != null) setDrag([Number(e.activeLabel), Number(e.activeLabel)]); }}
            onMouseMove={(e) => { if (drag && e?.activeLabel != null) setDrag([drag[0], Number(e.activeLabel)]); }}
            onMouseUp={finish} onMouseLeave={() => setDrag(null)}>
            <CartesianGrid stroke="var(--border)" vertical={false} />
            {band && band[1] > range[0] && band[0] < range[1] && (
              <ReferenceArea x1={Math.max(band[0], range[0])} x2={Math.min(band[1], range[1])} fill="var(--chart-2)" fillOpacity={0.12} />
            )}
            <XAxis dataKey={xKey} type="number" domain={range} allowDataOverflow unit={xUnit}
              stroke="var(--ink2)" tickLine={false} axisLine={false} minTickGap={40}
              tickFormatter={(v) => String(Number(Number(v).toPrecision(4)))} />
            <YAxis scale={yLog ? "log" : "auto"} domain={["auto", "auto"]} allowDataOverflow stroke="var(--ink2)"
              tickLine={false} axisLine={false} width={60} tickFormatter={yFmt} />
            <Tooltip labelFormatter={(v) => `${Number(v).toFixed(1)}${xUnit}`}
              formatter={(v, name) => [valueFmt(Number(v)), series.find((s) => s.key === name)?.label ?? name]}
              contentStyle={tooltipStyle} />
            <Legend wrapperStyle={{ cursor: "pointer" }}
              onClick={(e) => {
                const key = String((e as { dataKey?: unknown }).dataKey ?? "");
                setHidden((h) => {
                  const n = new Set(h);
                  if (n.has(key)) n.delete(key); else if (n.size < series.length - 1) n.add(key);
                  return n;
                });
              }}
              formatter={(v) => <span style={{ opacity: hidden.has(String(v)) ? 0.35 : 1 }}>{series.find((s) => s.key === v)?.label ?? v}</span>} />
            {series.map((s) => (
              <Line key={s.key} dataKey={s.key} hide={hidden.has(s.key)} stroke={s.color} dot={false}
                strokeWidth={shown.length > 1 ? 1 : 1.3} isAnimationActive={false} />
            ))}
            {drag && <ReferenceArea x1={drag[0]} x2={drag[1]} fill="var(--ink2)" fillOpacity={0.12} />}
          </LineChart>
        </ResponsiveContainer>
      </div>
    </div>
  );
}

export function WaveChart({ data, series, resetLabel, hint }: { data: Point[]; series: Series[]; resetLabel: string; hint: string }) {
  return (
    <ZoomChart data={data} series={series} xKey="t" initial={[-200, 1500]} height={340} xUnit=" µs"
      yFmt={(v) => `${Number(v).toFixed(0)} mV`} valueFmt={(v) => `${v.toFixed(1)} mV`} resetLabel={resetLabel} hint={hint} />
  );
}

export function SpectrumChart({ data, series, resetLabel, hint }: { data: Point[]; series: Series[]; resetLabel: string; hint: string }) {
  const max = data.length ? data[data.length - 1].khz : 0;
  return (
    <ZoomChart data={data} series={series} xKey="khz" initial={[0, max]} height={280} xUnit=" kHz" yLog band={[100, 500]}
      yFmt={(v) => Number(v).toExponential(0)} valueFmt={(v) => v.toFixed(1)} resetLabel={resetLabel} hint={hint} />
  );
}
