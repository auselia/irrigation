import { Card, Dot, PageTitle, Stat, fmt } from "@/components/ui";
import { requireMember } from "@/lib/session";
import { controllerStatus, eventsSince, latestSample } from "@/lib/data";
import { systemHealth } from "@/lib/rig";
import { agoText, tr } from "@/lib/i18n";
import { fmtDateTime, daysAgo } from "@/lib/time";

function uptime(s: unknown): string {
  const n = Number(s);
  if (!Number.isFinite(n) || n < 0) return "—";
  const d = Math.floor(n / 86400), h = Math.floor((n % 86400) / 3600), m = Math.floor((n % 3600) / 60);
  return d ? `${d} d ${h} h` : h ? `${h} h ${m} min` : `${m} min`;
}

export default async function SystemPage() {
  const { supabase: db, t, lang } = await requireMember();
  const [status, sample, events] = await Promise.all([
    controllerStatus(db),
    latestSample(db),
    eventsSince(db, daysAgo(7), undefined, 100),
  ]);
  const h = systemHealth(status, sample?.ts ?? null);
  const st = status?.status ?? {};

  return (
    <>
      <PageTitle>{t.systemTitle}</PageTitle>
      <div className="grid gap-4 lg:grid-cols-2">
        <Card title={<span className="flex items-center gap-2"><Dot tone={h.controller} />{t.controller}</span>}>
          <div className="grid grid-cols-2 gap-3 sm:grid-cols-3">
            <Stat label={t.firmware} value={<span className="text-sm">{String(st.fw ?? "—")}</span>} />
            <Stat label={t.uptime} value={<span className="text-sm">{uptime(st.uptime_s)}</span>} />
            <Stat label={t.ip} value={<span className="text-sm">{String(st.ip ?? "—")}</span>} />
            <Stat label={t.clock} value={<span className="text-sm">{st.ntp_synced === false ? t.notSynced : st.ntp_synced ? t.synced : "—"}</span>} />
            <Stat label={t.configVersion} value={<span className="text-sm">{String(status?.applied?.version ?? "—")}</span>} />
            <Stat label={t.modbusErrors} value={fmt(st.modbus_errors_1h)} />
          </div>
          <p className="mt-3 text-xs text-ink2">{agoText(t, h.ctrlAge)}</p>
        </Card>
        <Card title={<span className="flex items-center gap-2"><Dot tone={h.bridge} />{t.labPc}</span>}>
          <p className="text-sm">{agoText(t, h.bridgeAge)}</p>
          <p className="mt-2 text-xs text-ink2">{t.offlineHelp}</p>
        </Card>
        <Card title={<span className="flex items-center gap-2"><Dot tone={h.uplink} />{t.wifiUplink}</span>}>
          <p className="text-sm">{agoText(t, h.uplinkAge)}</p>
          <p className="mt-2 text-xs text-ink2">{t.uplinkHelp}</p>
        </Card>
      </div>

      <Card title={t.events} className="mt-4">
        {events.length ? (
          <div className="overflow-x-auto">
            <table className="w-full text-sm">
              <tbody>
                {events.map((e) => (
                  <tr key={`${e.boot_id}-${e.seq}`} className="border-t border-border align-top">
                    <td className="whitespace-nowrap py-1.5 pr-3 text-ink2">{fmtDateTime(e.ts, lang)}</td>
                    <td className="py-1.5 pr-3">{e.target ? e.target.toUpperCase() : "—"}</td>
                    <td className="py-1.5 pr-3 font-medium">{e.kind}</td>
                    <td className="py-1.5 font-mono text-xs text-ink2">
                      {e.kind === "alarm" ? tr(t, `alarm_${String(e.data?.code)}`, JSON.stringify(e.data)) : JSON.stringify(e.data)}
                    </td>
                  </tr>
                ))}
              </tbody>
            </table>
          </div>
        ) : <p className="text-sm text-ink2">{t.noEvents}</p>}
      </Card>
    </>
  );
}
