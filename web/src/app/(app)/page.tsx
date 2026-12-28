import Link from "next/link";
import AutoRefresh from "@/components/auto-refresh";
import { Badge, Card, Dot, Notice, PageTitle, Stat, fmt } from "@/components/ui";
import { resetAlarm } from "@/app/command-actions";
import { canOperate, requireMember } from "@/lib/session";
import { controllerStatus, eventsSince, latestConfig, latestSample } from "@/lib/data";
import { activeAlarms, deliveredSince, plantState, systemHealth, timerIds, vpdKpa, wateringsFor } from "@/lib/rig";
import { agoText, tr } from "@/lib/i18n";
import { ago, labDay, labMidnight } from "@/lib/time";
import type { PlantId } from "@/lib/columns";

const STATE_TONE = { ok: "ok", alarm: "down", off: "idle", setup: "warn", nodata: "warn", timer: "ok" } as const;

function HealthItem({ label, health, text }: { label: string; health: "ok" | "down"; text: string }) {
  return (
    <div className="flex items-center gap-2">
      <Dot tone={health} />
      <span className="text-sm font-medium">{label}</span>
      <span className="text-xs text-ink2">{text}</span>
    </div>
  );
}

const plantName = (id: string) => id.toUpperCase();

export default async function OverviewPage() {
  const { supabase: db, role, t } = await requireMember();
  const now = new Date();
  const [cfg, sample, status, events] = await Promise.all([
    latestConfig(db),
    latestSample(db),
    controllerStatus(db),
    eventsSince(db, new Date(now.getTime() - 30 * 86400_000)),
  ]);
  const settings = cfg?.config ?? null;
  const latest = sample?.data ?? null;
  const health = systemHealth(status, sample?.ts ?? null, now.getTime());
  const alarms = activeAlarms(events);
  const todayStart = labMidnight(labDay(now));
  const plants = Object.keys(settings?.plants ?? {}) as PlantId[];
  const operate = canOperate(role);

  const airT = latest?.air_t_c, airRh = latest?.air_rh_pct;
  const vpd = typeof airT === "number" && typeof airRh === "number" ? vpdKpa(airT, airRh) : null;

  return (
    <>
      <AutoRefresh />
      <PageTitle>{t.navOverview}</PageTitle>

      <Card className="mb-4">
        <div className="flex flex-wrap gap-x-8 gap-y-2">
          <HealthItem label={t.controller} health={health.controller === "ok" ? "ok" : "down"}
            text={health.controller === "ok" ? t.online : `${t.offline} · ${agoText(t, health.ctrlAge)}`} />
          <HealthItem label={t.labPc} health={health.bridge === "ok" ? "ok" : "down"}
            text={health.bridge === "ok" ? t.online : `${t.offline} · ${agoText(t, health.bridgeAge)}`} />
          <HealthItem label={t.wifiUplink} health={health.uplink}
            text={health.uplink === "ok" ? t.online : `${t.offline} · ${agoText(t, health.uplinkAge)}`} />
          <HealthItem label={t.data} health={health.data === "ok" ? "ok" : "down"} text={agoText(t, health.sampleAge)} />
        </div>
        {(health.controller !== "ok" || health.data !== "ok") && <p className="mt-3 text-xs text-ink2">{t.offlineHelp}</p>}
        {health.bridge !== "ok" && health.uplink === "ok" && <p className="mt-3 text-xs text-ink2">{t.uplinkHelp}</p>}
      </Card>

      {alarms.length > 0 && (
        <section className="mb-4 rounded-xl border border-status-critical/40 bg-status-critical/10 p-4">
          <h2 className="mb-2 font-[family-name:var(--font-display)] text-sm font-semibold">{t.alarms}</h2>
          <ul className="flex flex-col gap-2">
            {alarms.map((a) => (
              <li key={`${a.target}-${a.code}`} className="flex flex-wrap items-center gap-x-3 gap-y-1 text-sm">
                <Dot tone="down" />
                <span className="font-medium">{a.target === "system" ? t.controller : plantName(a.target)}</span>
                <span>{tr(t, `alarm_${a.code}`, a.message || a.code)}</span>
                <span className="text-xs text-ink2">{agoText(t, ago(a.ts, now.getTime()))}</span>
                {operate && (
                  <form action={resetAlarm} className="ml-auto">
                    <input type="hidden" name="target" value={a.target} />
                    <input type="hidden" name="code" value={a.code} />
                    <button type="submit" className="rounded-md border border-border bg-bg px-2 py-0.5 text-xs">{t.resetAlarm}</button>
                  </form>
                )}
              </li>
            ))}
          </ul>
        </section>
      )}

      <h2 className="label mb-2">{t.plants}</h2>
      <div className="mb-6 grid gap-3 sm:grid-cols-2 lg:grid-cols-3">
        {plants.map((id) => {
          const p = settings!.plants[id]!;
          const state = plantState(id, settings, latest, alarms);
          const last = wateringsFor(events, id)[0];
          return (
            <Link key={id} href={`/plants/${id}`} className="rounded-xl border border-border bg-bg p-4 hover:border-accent">
              <div className="mb-3 flex items-center justify-between gap-2">
                <div className="font-[family-name:var(--font-display)] font-semibold">
                  {plantName(id)} <span className="font-normal text-ink2">· {p.treatment === "control" ? t.control : t.drought}</span>
                </div>
                <Badge tone={STATE_TONE[state]}>{tr(t, `state_${state}`, state)}</Badge>
              </div>
              <div className="grid grid-cols-2 gap-3">
                <Stat label={t.weight} value={fmt(latest?.[`${id}_weight_g`])} unit="g"
                  sub={p.target_g ? `${t.target} ${fmt(p.target_g)} g` : undefined} />
                <Stat label={t.waterToday} value={fmt(deliveredSince(events, id, todayStart))} unit="ml" />
                <Stat label={t.soil} value={fmt(latest?.[`${id}_soil_moisture_pct`], 1)} unit="%" />
                <Stat label={t.lastWatering} value={<span className="text-sm">{last ? agoText(t, ago(last.ts, now.getTime())) : t.never}</span>} />
              </div>
              {state === "setup" && <p className="mt-3 text-xs text-ink2">{t.setupHelp}</p>}
            </Link>
          );
        })}
      </div>

      <div className="grid gap-3 lg:grid-cols-2">
        <Card title={t.timerGroups}>
          <ul className="flex flex-col gap-3">
            {timerIds(settings).map((id) => {
              const g = settings!.timers[id]!;
              return (
                <li key={id} className="flex flex-wrap items-center justify-between gap-2 text-sm">
                  <span className="font-medium">{tr(t, `timer_${id}`, id)}</span>
                  <span className="text-ink2">
                    {g.enabled && g.times.length ? `${g.times.join(", ")} · ${g.duration_s} s` : t.timerOff}
                  </span>
                  <span className="tabular-nums">{fmt(deliveredSince(events, id, todayStart))} ml {t.waterToday.toLowerCase()}</span>
                </li>
              );
            })}
          </ul>
        </Card>
        <Card title={t.environment}>
          <div className="grid grid-cols-2 gap-3 sm:grid-cols-4">
            <Stat label={t.temperature} value={fmt(airT, 1)} unit="°C" />
            <Stat label={t.humidity} value={fmt(airRh, 0)} unit="%" />
            <Stat label={t.vpd} value={fmt(vpd, 2)} unit="kPa" />
            <Stat label={t.jug} value={fmt(latest?.jug_weight_g)} unit="g" />
          </div>
        </Card>
      </div>

      {!sample && <div className="mt-4"><Notice>{t.noData}</Notice></div>}
    </>
  );
}
