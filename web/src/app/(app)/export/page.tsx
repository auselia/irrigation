import { Card, PageTitle } from "@/components/ui";
import { requireMember } from "@/lib/session";
import { labDay, daysAgo } from "@/lib/time";

export default async function ExportPage() {
  const { t } = await requireMember();
  const today = labDay(new Date());
  const weekAgo = labDay(daysAgo(7));
  const dates = (
    <div className="flex flex-wrap gap-3">
      <label className="flex flex-col gap-1"><span className="label">{t.from}</span>
        <input type="date" name="from" defaultValue={weekAgo} max={today} required className="field w-44" /></label>
      <label className="flex flex-col gap-1"><span className="label">{t.to}</span>
        <input type="date" name="to" defaultValue={today} max={today} required className="field w-44" /></label>
    </div>
  );
  return (
    <>
      <PageTitle sub={t.exportIntro}>{t.exportTitle}</PageTitle>
      <div className="grid gap-4 lg:grid-cols-2">
        <Card>
          <form action="/export/samples" method="get" className="flex flex-col gap-4">
            {dates}
            <div><button type="submit" className="rounded-lg bg-accent px-4 py-2 text-sm font-semibold text-accent-ink">{t.exportSamples}</button></div>
          </form>
        </Card>
        <Card>
          <form action="/export/events" method="get" className="flex flex-col gap-4">
            {dates}
            <div><button type="submit" className="rounded-lg bg-accent px-4 py-2 text-sm font-semibold text-accent-ink">{t.exportEvents}</button></div>
          </form>
        </Card>
      </div>
      <p className="mt-3 text-xs text-ink2">{t.exportMax}</p>
    </>
  );
}
