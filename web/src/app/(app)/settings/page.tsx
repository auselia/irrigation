import { Badge, Card, PageTitle } from "@/components/ui";
import SettingsForm from "@/components/settings-form";
import { canOperate, requireMember } from "@/lib/session";
import { controllerStatus, latestConfig, type ConfigRow } from "@/lib/data";
import { diffSettings, LIMITS, showValue } from "@/lib/config";
import { fill, tr, type Strings } from "@/lib/i18n";
import { fmtDateTime } from "@/lib/time";
import type { PlantId, TimerId } from "@/lib/columns";

function Field({ name, label, help, value, range, step = "any", optional }: {
  name: string; label: string; help?: string; value: unknown; range?: [number, number]; step?: string; optional?: boolean;
}) {
  return (
    <label className="flex flex-col gap-1">
      <span className="label">{label}</span>
      <input name={name} type="number" inputMode="decimal" step={step} min={range?.[0]} max={range?.[1]}
        defaultValue={value === null || value === undefined ? "" : String(value)} required={!optional} className="field" />
      {help && <span className="text-xs text-ink2">{help}</span>}
    </label>
  );
}
function TimesField({ name, label, value, help }: { name: string; label: string; value: string[]; help: string }) {
  return (
    <label className="flex flex-col gap-1">
      <span className="label">{label}</span>
      <input name={name} type="text" defaultValue={value.join(", ")} placeholder="06:00, 14:00" className="field" />
      <span className="text-xs text-ink2">{help}</span>
    </label>
  );
}
function Check({ name, label, checked }: { name: string; label: string; checked: boolean }) {
  return (
    <label className="flex items-center gap-2 text-sm">
      <input type="checkbox" name={name} defaultChecked={checked} className="h-4 w-4 accent-[var(--accent)]" />
      {label}
    </label>
  );
}

function History({ rows, t, lang }: { rows: ConfigRow[]; t: Strings; lang: "es" | "en" }) {
  return (
    <ul className="flex flex-col divide-y divide-border">
      {rows.slice(0, 20).map((r, i) => {
        const prev = rows[i + 1];
        const changes = prev ? diffSettings(prev.config, r.config) : [];
        return (
          <li key={r.version} className="py-2.5 text-sm">
            <div className="flex flex-wrap gap-x-2">
              <span className="font-medium">{t.version} {r.version}</span>
              <span className="text-ink2">{fmtDateTime(r.created_at, lang)} · {t.by} {r.created_by_email || "—"}</span>
            </div>
            {r.note && <p className="mt-0.5 italic text-ink2">“{r.note}”</p>}
            {prev && (
              <ul className="mt-1 font-mono text-xs text-ink2">
                {changes.length ? changes.slice(0, 20).map((c) => (
                  <li key={c.path}>{c.path}: {showValue(c.from)} → <span className="text-ink">{showValue(c.to)}</span></li>
                )) : <li>{t.noChanges}</li>}
              </ul>
            )}
          </li>
        );
      })}
    </ul>
  );
}

export default async function SettingsPage() {
  const { supabase: db, role, t, lang } = await requireMember();
  const [cfg, status, { data: hist }] = await Promise.all([
    latestConfig(db),
    controllerStatus(db),
    db.from("config_versions").select("version, config, note, created_by_email, created_at").order("version", { ascending: false }).limit(21),
  ]);
  if (!cfg) return <PageTitle>{t.settingsTitle}</PageTitle>;
  const s = cfg.config;
  const editable = canOperate(role);

  const applied = status?.applied ?? {};
  const appliedV = Number(applied.version ?? 0);
  const rejected = applied.ok === false && appliedV === cfg.version;
  const appliedBadge = rejected
    ? <Badge tone="down">{fill(t.rejected, { v: appliedV, errors: ((applied.errors as string[]) ?? []).join("; ") })}</Badge>
    : appliedV >= cfg.version ? <Badge tone="ok">{t.applied} · v{appliedV}</Badge>
    : <Badge tone="warn">{t.waiting} · v{cfg.version}</Badge>;

  return (
    <>
      <PageTitle sub={editable ? t.settingsIntro : t.settingsReadOnly}>{t.settingsTitle}</PageTitle>
      <div className="mb-4">{appliedBadge}</div>

      <SettingsForm saveLabel={t.save} disabled={!editable}>
        <input type="hidden" name="base_version" value={cfg.version} />
        <div className="grid gap-4 lg:grid-cols-2">
          {(Object.entries(s.plants) as [PlantId, NonNullable<(typeof s.plants)[PlantId]>][]).map(([id, p]) => (
            <Card key={id} title={`${id.toUpperCase()} · ${p.treatment === "control" ? t.control : t.drought}`}>
              <input type="hidden" name={`${id}.present`} value="1" />
              <div className="mb-3 flex flex-wrap items-center gap-4">
                <Check name={`${id}.enabled`} label={t.enabled} checked={p.enabled} />
                <label className="flex items-center gap-2 text-sm">
                  {t.treatment}
                  <select name={`${id}.treatment`} defaultValue={p.treatment} className="field w-auto">
                    <option value="control">{t.control}</option>
                    <option value="drought">{t.drought}</option>
                  </select>
                </label>
              </div>
              <div className="grid grid-cols-2 gap-3">
                <Field name={`${id}.target_g`} label={t.f_target_g} help={t.f_target_g_help} value={p.target_g} range={LIMITS.target_g} optional />
                <Field name={`${id}.pump_ml_per_s`} label={t.f_pump_ml_per_s} help={t.f_pump_ml_per_s_help} value={p.pump_ml_per_s} range={LIMITS.pump_ml_per_s} optional />
                <Field name={`${id}.trigger_deficit_g`} label={t.f_trigger_deficit_g} help={t.f_trigger_deficit_g_help} value={p.trigger_deficit_g} range={LIMITS.trigger_deficit_g} />
                <Field name={`${id}.tolerance_g`} label={t.f_tolerance_g} value={p.tolerance_g} range={LIMITS.tolerance_g} />
                <Field name={`${id}.max_dose_ml`} label={t.f_max_dose_ml} value={p.max_dose_ml} range={LIMITS.max_dose_ml} />
                <Field name={`${id}.max_daily_ml`} label={t.f_max_daily_ml} value={p.max_daily_ml} range={LIMITS.max_daily_ml} />
                <div className="col-span-2"><TimesField name={`${id}.schedule`} label={t.f_schedule} value={p.schedule} help={t.f_times_help} /></div>
                <Field name={`${id}.timer_s`} label={t.f_timer_s} help={t.f_timer_s_help} value={p.timer_s} range={LIMITS.timer_s} step="1" optional />
                <div className="col-span-2"><Check name={`${id}.on_deficit`} label={t.f_on_deficit} checked={p.on_deficit} /></div>
              </div>
            </Card>
          ))}

          {(Object.entries(s.timers) as [TimerId, NonNullable<(typeof s.timers)[TimerId]>][]).map(([id, g]) => (
            <Card key={id} title={tr(t, `timer_${id}`, id)}>
              <input type="hidden" name={`${id}.present`} value="1" />
              <div className="mb-3"><Check name={`${id}.enabled`} label={t.enabled} checked={g.enabled} /></div>
              <div className="grid grid-cols-2 gap-3">
                <TimesField name={`${id}.times`} label={t.f_schedule} value={g.times} help={t.f_times_help} />
                <Field name={`${id}.duration_s`} label={t.f_duration_s} value={g.duration_s} range={LIMITS.duration_s} step="1" />
              </div>
            </Card>
          ))}

          <Card title={t.safety}>
            <div className="grid grid-cols-2 gap-3">
              <Field name="safety.settle_s" label={t.f_settle_s} value={s.safety.settle_s} range={LIMITS.settle_s} step="1" />
              <Field name="safety.max_pulse_s" label={t.f_max_pulse_s} value={s.safety.max_pulse_s} range={LIMITS.max_pulse_s} step="1" />
              <Field name="safety.stale_after_s" label={t.f_stale_after_s} value={s.safety.stale_after_s} range={LIMITS.stale_after_s} step="1" />
              <Field name="safety.jug_low_g" label={t.f_jug_low_g} value={s.safety.jug_low_g} range={LIMITS.jug_low_g} step="1" />
            </div>
          </Card>
        </div>
        {editable && (
          <label className="flex flex-col gap-1">
            <span className="label">{t.changeNote}</span>
            <input name="note" type="text" maxLength={500} className="field" />
          </label>
        )}
      </SettingsForm>

      <Card title={t.history} className="mt-6">
        <History rows={(hist ?? []) as ConfigRow[]} t={t} lang={lang} />
      </Card>
    </>
  );
}
