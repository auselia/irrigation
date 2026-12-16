import AutoRefresh from "@/components/auto-refresh";
import { notFound } from "next/navigation";
import { Badge, Card, PageTitle, Stat, fmt } from "@/components/ui";
import TimeChart from "@/components/time-chart";
import DoseForm from "@/components/dose-form";
import { canOperate, requireMember } from "@/lib/session";
import { eventsSince, latestConfig, latestSample, recentCommands, series } from "@/lib/data";
import { activeAlarms, dailyUse, deliveredSince, plantState, wateringsFor } from "@/lib/rig";
import { fill, tr } from "@/lib/i18n";
import { fmtDateTime, labDay, labMidnight } from "@/lib/time";
import { WEIGHED, type PlantId } from "@/lib/columns";

const STATE_TONE = { ok: "ok", alarm: "down", off: "idle", setup: "warn", nodata: "warn", timer: "ok" } as const;
const CMD_TONE = { pending: "warn", sent: "warn", done: "ok", failed: "down", expired: "idle" } as const;
const DAY = 86400_000;

export default async function PlantPage({ params }: PageProps<"/plants/[id]">) {
  const { id: raw } = await params;
  const id = raw as PlantId;
  if (!WEIGHED.includes(id)) notFound();
  const { supabase: db, role, t, lang } = await requireMember();
  const now = new Date();
  const cfg = await latestConfig(db);
  const p = cfg?.config.plants?.[id];
  if (!p) notFound();

  const w = `${id}_weight_g`, sm = `${id}_soil_moisture_pct`, st = `${id}_soil_t_c`;
  const [sample, events, cmds, week, hourly] = await Promise.all([
    latestSample(db),
    eventsSince(db, new Date(now.getTime() - 30 * DAY)),
    recentCommands(db, id),
    series(db, [w, sm, st], new Date(now.getTime() - 7 * DAY), now, 900),
    series(db, [w], labMidnight(labDay(new Date(now.getTime() - 14 * DAY))), now, 3600),
  ]);
  const latest = sample?.data ?? null;
  const alarms = activeAlarms(events);
  const state = plantState(id, cfg!.config, latest, alarms);
  const waterings = wateringsFor(events, id);

  const points = week.map((r) => ({ t: new Date(r.ts).getTime(), [w]: r.data[w] ?? null, [sm]: r.data[sm] ?? null, [st]: r.data[st] ?? null }));

  // Daily use: first and last hourly weight of each lab day, plus water given that day.
  const byDay = new Map<string, { first: number | null; last: number | null }>();
  for (const r of hourly) {
    const v = r.data[w];
    if (typeof v !== "number") continue;
    const d = labDay(new Date(r.ts));
    const cur = byDay.get(d) ?? { first: v, last: v };
    cur.last = v;
    byDay.set(d, cur);
  }
  const today = labDay(now);
  const days = [...byDay.entries()]
    .filter(([d]) => d !== today)
    .map(([d, v]) => {
      const given = waterings
        .filter((e) => labDay(new Date(e.ts)) === d)
        .reduce((s, e) => s + Math.max(0, Number(e.data?.delivered_g ?? 0) || 0), 0);
      return { day: d, ...v, delivered: given };
    });
  const use = dailyUse(days).slice(-14).reverse();

  return (
    <>
      <AutoRefresh />
      <PageTitle>
        <span className="mr-3">{id.toUpperCase()} · {p.treatment === "control" ? t.control : t.drought}</span>
        <Badge tone={STATE_TONE[state]}>{tr(t, `state_${state}`, state)}</Badge>
      </PageTitle>

      <div className="mb-4 grid grid-cols-2 gap-3 rounded-xl border border-border bg-bg p-4 sm:grid-cols-5">
        <Stat label={t.weight} value={fmt(latest?.[w])} unit="g" sub={p.target_g ? `${t.target} ${fmt(p.target_g)} g` : undefined} />
        <Stat label={t.waterToday} value={fmt(deliveredSince(events, id, labMidnight(today)))} unit="ml" sub={`max ${fmt(p.max_daily_ml)} ml`} />
        <Stat label={t.soil} value={fmt(latest?.[sm], 1)} unit="%" />
        <Stat label={t.temperature} value={fmt(latest?.[st], 1)} unit="°C" />
        <Stat label="EC" value={fmt(latest?.[`${id}_soil_ec_us_cm`])} unit="µS/cm" />
      </div>

      <div className="grid gap-4 lg:grid-cols-2">
        <Card title={t.weightChart}>
          {points.length ? (
            <TimeChart data={points} series={[{ key: w, label: t.weight, color: "var(--chart-1)", unit: "g" }]}
              reference={p.target_g ? { y: p.target_g, label: t.target } : null} />
          ) : <p className="text-sm text-ink2">{t.noData}</p>}
        </Card>
        <Card title={t.soilChart}>
          {points.length ? (
            <TimeChart data={points} series={[
              { key: sm, label: t.soil, color: "var(--chart-3)", unit: "%" },
              { key: st, label: t.temperature, color: "var(--chart-2)", unit: "°C" },
            ]} />
          ) : <p className="text-sm text-ink2">{t.noData}</p>}
        </Card>

        <Card title={t.dailyUse}>
          <p className="mb-3 text-xs text-ink2">{t.dailyUseHelp}</p>
          {use.length ? (
            <table className="w-full text-sm tabular-nums">
              <tbody>
                {use.map((u) => (
                  <tr key={u.day} className="border-t border-border">
                    <td className="py-1.5 text-ink2">{u.day}</td>
                    <td className="py-1.5 text-right">{u.use_g === null ? "—" : `${fmt(u.use_g)} g`}</td>
                  </tr>
                ))}
              </tbody>
            </table>
          ) : <p className="text-sm text-ink2">{t.noData}</p>}
        </Card>

        <Card title={t.waterNow}>
          {canOperate(role) ? (
            <>
              <p className="mb-3 text-xs text-ink2">{t.waterNowHelp}</p>
              <DoseForm plant={id} label="ml" sendLabel={t.send} max={Math.min(300, p.max_dose_ml)}
                confirmText={fill(t.waterNowConfirm, { plant: id.toUpperCase(), ml: "{ml}" })} />
            </>
          ) : <p className="text-sm text-ink2">{t.settingsReadOnly}</p>}
          <h3 className="label mb-2 mt-5">{t.commands}</h3>
          {cmds.length ? (
            <ul className="flex flex-col gap-1.5 text-sm">
              {cmds.map((c) => (
                <li key={c.id} className="flex flex-wrap items-center gap-2">
                  <Badge tone={CMD_TONE[c.status as keyof typeof CMD_TONE] ?? "idle"}>{tr(t, `cmd_${c.status}`, c.status)}</Badge>
                  <span>{c.kind === "dose" ? `${c.payload.ml} ml` : String(c.payload.code ?? c.kind)}</span>
                  <span className="text-xs text-ink2">{fmtDateTime(c.created_at, lang)} · {c.created_by_email}</span>
                  {typeof c.result?.error === "string" && <span className="text-xs text-status-critical">{c.result.error}</span>}
                </li>
              ))}
            </ul>
          ) : <p className="text-sm text-ink2">{t.noCommands}</p>}
        </Card>
      </div>

      <Card title={t.waterings} className="mt-4">
        {waterings.length ? (
          <div className="overflow-x-auto">
            <table className="w-full text-sm tabular-nums">
              <thead className="text-left">
                <tr className="label">
                  <th className="pb-2 font-normal">{t.colTime}</th><th className="pb-2 font-normal">{t.colReason}</th>
                  <th className="pb-2 text-right font-normal">{t.colGiven}</th><th className="pb-2 text-right font-normal">{t.colPump}</th>
                  <th className="pb-2 pl-4 font-normal">{t.colStop}</th>
                </tr>
              </thead>
              <tbody>
                {waterings.slice(0, 50).map((e) => {
                  const start = events.find((s) => s.kind === "watering_start" && s.target === id && s.ts <= e.ts);
                  const reason = String(start?.data?.reason ?? "");
                  const stop = String(e.data?.stop ?? "");
                  return (
                    <tr key={`${e.boot_id}-${e.seq}`} className="border-t border-border">
                      <td className="py-1.5">{fmtDateTime(e.ts, lang)}</td>
                      <td className="py-1.5">{reason ? tr(t, `reason_${reason}`, reason) : "—"}</td>
                      <td className="py-1.5 text-right">{fmt(Number(e.data?.delivered_g))} g</td>
                      <td className="py-1.5 text-right">{fmt(Number(e.data?.pump_s), 1)} s</td>
                      <td className={`py-1.5 pl-4 ${stop && stop !== "target_reached" ? "text-status-critical" : ""}`}>
                        {stop ? tr(t, `stop_${stop}`, stop) : "—"}
                      </td>
                    </tr>
                  );
                })}
              </tbody>
            </table>
          </div>
        ) : <p className="text-sm text-ink2">{t.noWaterings}</p>}
      </Card>
    </>
  );
}
