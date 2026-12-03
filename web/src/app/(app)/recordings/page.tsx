import { Card, Notice, PageTitle } from "@/components/ui";
import { requireMember } from "@/lib/session";
import { fill } from "@/lib/i18n";
import { fmtDateTime } from "@/lib/time";

// Files of the Auselia watch PC (see supabase/migrations/20261203000000_recordings.sql).
// Storage RLS (can_view) decides who can list them and get download links.

const LINK_SECONDS = 3600;

function size(n: number): string {
  if (n < 1024) return `${n} B`;
  if (n < 1024 * 1024) return `${(n / 1024).toFixed(1)} KB`;
  return `${(n / 1024 / 1024).toFixed(1)} MB`;
}

export default async function RecordingsPage() {
  const { supabase: db, t, lang } = await requireMember();

  const { data: files, error } = await db.storage
    .from("recordings")
    .list("", { limit: 1000, sortBy: { column: "name", order: "desc" } });
  const rows = (files ?? []).filter((f) => f.id);

  const { data: links } = rows.length
    ? await db.storage.from("recordings").createSignedUrls(rows.map((f) => f.name), LINK_SECONDS, { download: true })
    : { data: [] };
  const urlByName = new Map((links ?? []).map((l) => [l.path, l.signedUrl]));
  const total = rows.reduce((s, f) => s + Number(f.metadata?.size ?? 0), 0);

  return (
    <>
      <PageTitle sub={fill(t.recordingsIntro, { n: rows.length, size: size(total) })}>{t.recordingsTitle}</PageTitle>
      {error && <Notice tone="error">{t.recordingsError}</Notice>}
      <Card>
        {rows.length ? (
          <div className="overflow-x-auto">
            <table className="w-full text-sm">
              <thead className="text-left text-ink2">
                <tr className="border-b border-border">
                  <th className="py-2 pr-4 font-medium">{t.recordingsFile}</th>
                  <th className="py-2 pr-4 font-medium">{t.recordingsUpdated}</th>
                  <th className="py-2 text-right font-medium">{t.recordingsSize}</th>
                </tr>
              </thead>
              <tbody>
                {rows.map((f) => {
                  const url = urlByName.get(f.name);
                  return (
                    <tr key={f.name} className="border-b border-border last:border-0">
                      <td className="py-2 pr-4 font-mono">
                        {url ? <a href={url} className="underline">{f.name}</a> : f.name}
                      </td>
                      <td className="py-2 pr-4 text-ink2">{f.updated_at ? fmtDateTime(f.updated_at, lang) : ""}</td>
                      <td className="py-2 text-right text-ink2">{size(Number(f.metadata?.size ?? 0))}</td>
                    </tr>
                  );
                })}
              </tbody>
            </table>
          </div>
        ) : (
          <p className="text-sm text-ink2">{t.recordingsEmpty}</p>
        )}
      </Card>
    </>
  );
}
