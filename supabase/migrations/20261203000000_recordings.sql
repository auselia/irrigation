-- Recordings of the Auselia watch PC (Nexys 4 logger in the microelectronics lab), shown at
-- /recordings. The PC pushes the files of its watch folder through the recordings-upload Edge
-- Function, the only write path (service role, gated by the RECORDINGS_UPLOAD_TOKEN secret).
-- Everyone on the people list can list the bucket and download, like the rest of the site.

insert into storage.buckets (id, name, public, file_size_limit)
values ('recordings', 'recordings', false, 52428800)
on conflict (id) do nothing;

create policy recordings_select on storage.objects for select
  to authenticated
  using (bucket_id = 'recordings' and can_view());
