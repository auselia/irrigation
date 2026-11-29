-- Auselia irrigation rig: website mirror of the lab PC data, plus settings and commands.
-- See docs/CONTRACT.md. One lab, one rig: no orgs. Access is an allowlist of emails with a role.
--
-- Writes from the lab come only through the bridge-sync Edge Function (service role).
-- Writes from people go only through the security-definer functions at the bottom, which check
-- the caller's role and validate input; the tables themselves are read-only to the website.

-- ============ people (allowlist) ============
create table people (
  email text primary key check (email = lower(email) and email like '%@%'),
  role text not null check (role in ('admin', 'operator', 'viewer')),
  name text not null default '',
  created_at timestamptz not null default now()
);

-- Role of the signed-in user, or null if they are not on the list.
create or replace function my_role()
returns text
language sql
stable
security definer
set search_path = public
as $$
  select p.role from people p
  join auth.users u on lower(u.email) = p.email
  where u.id = auth.uid();
$$;

create or replace function my_email()
returns text
language sql
stable
security definer
set search_path = public
as $$
  select lower(email) from auth.users where id = auth.uid();
$$;

-- coalesce: never return null. `if not can_operate()` with a null would silently let a
-- signed-in stranger through.
create or replace function can_view() returns boolean language sql stable security definer set search_path = public
  as $$ select coalesce(my_role() is not null, false) $$;
create or replace function can_operate() returns boolean language sql stable security definer set search_path = public
  as $$ select coalesce(my_role() in ('admin', 'operator'), false) $$;
create or replace function is_admin() returns boolean language sql stable security definer set search_path = public
  as $$ select coalesce(my_role() = 'admin', false) $$;

alter table people enable row level security;
create policy people_select on people for select using (can_view());
create policy people_insert on people for insert with check (is_admin());
create policy people_update on people for update using (is_admin()) with check (is_admin());
-- An admin can remove anyone except themself, so the lab can't lock itself out by accident.
create policy people_delete on people for delete using (
  is_admin() and email <> my_email()
);

-- Auth hook: only allowlisted emails can create an account at all (enable it under
-- Authentication > Hooks > Before User Created). RLS above already hides everything from
-- anyone not on the list; this also stops strangers from filling auth.users.
create or replace function hook_before_user_created(event jsonb)
returns jsonb
language plpgsql
security definer
set search_path = public
as $$
begin
  if exists (select 1 from people where email = lower(event -> 'user' ->> 'email')) then
    return '{}'::jsonb;
  end if;
  return jsonb_build_object('error', jsonb_build_object(
    'http_code', 403, 'message', 'This account is not on the Auselia lab list.'));
end;
$$;
grant execute on function hook_before_user_created(jsonb) to supabase_auth_admin;
revoke execute on function hook_before_user_created(jsonb) from authenticated, anon, public;

-- ============ lab data (written by the bridge only) ============
create table samples (
  ts timestamptz primary key,
  data jsonb not null check (jsonb_typeof(data) = 'object' and octet_length(data::text) <= 20000),
  received_at timestamptz not null default now()
);

create table events (
  boot_id text not null check (char_length(boot_id) between 1 and 32),
  seq bigint not null,
  ts timestamptz not null,
  kind text not null check (char_length(kind) <= 40),
  target text not null default '' check (char_length(target) <= 20),
  data jsonb not null default '{}'::jsonb check (octet_length(data::text) <= 10000),
  received_at timestamptz not null default now(),
  primary key (boot_id, seq)
);
create index idx_events_ts on events (ts desc);
create index idx_events_target_ts on events (target, ts desc);

create table controller_status (
  id smallint primary key default 1 check (id = 1),
  status jsonb not null default '{}'::jsonb,       -- latest MQTT status message
  applied jsonb not null default '{}'::jsonb,      -- latest config/applied message
  bridge_seen_at timestamptz,                      -- last time the lab PC called in
  updated_at timestamptz not null default now()
);
insert into controller_status (id) values (1);

-- ============ settings and commands (written by people, through functions) ============
create table config_versions (
  version bigint generated always as identity primary key,
  config jsonb not null,
  note text not null default '' check (char_length(note) <= 500),
  created_by uuid references auth.users(id),
  created_by_email text not null default '',
  created_at timestamptz not null default now()
);

create table commands (
  id bigint generated always as identity primary key,
  kind text not null check (kind in ('dose', 'reset_alarm')),
  target text not null check (target ~ '^(p[1-5]|em|l40|jug|system)$'),
  payload jsonb not null default '{}'::jsonb,
  status text not null default 'pending' check (status in ('pending', 'sent', 'done', 'failed', 'expired')),
  result jsonb,
  created_by uuid references auth.users(id),
  created_by_email text not null default '',
  created_at timestamptz not null default now(),
  sent_at timestamptz,
  finished_at timestamptz
);
create index idx_commands_open on commands (status) where status in ('pending', 'sent');
create index idx_commands_created on commands (created_at desc);

-- Device identity for the lab PC bridge. Only ever read by the Edge Function (service role).
create table bridge_keys (
  id bigint generated always as identity primary key,
  key_hash text not null unique,
  label text not null default '',
  created_at timestamptz not null default now()
);

alter table samples enable row level security;
alter table events enable row level security;
alter table controller_status enable row level security;
alter table config_versions enable row level security;
alter table commands enable row level security;
alter table bridge_keys enable row level security;

create policy samples_select on samples for select using (can_view());
create policy events_select on events for select using (can_view());
create policy controller_status_select on controller_status for select using (can_view());
create policy config_versions_select on config_versions for select using (can_view());
create policy commands_select on commands for select using (can_view());

revoke insert, update, delete on samples, events, controller_status, config_versions, commands from anon, authenticated;
revoke all on bridge_keys from anon, authenticated;
revoke all on people from anon;

-- ============ validation (mirrors the firmware hard limits in docs/CONTRACT.md) ============
create or replace function config_errors(c jsonb)
returns text[]
language plpgsql
immutable
as $$
declare
  errs text[] := '{}';
  k text;
  p jsonb;
  t text;
  num numeric;
begin
  if jsonb_typeof(c) <> 'object' or jsonb_typeof(c -> 'plants') <> 'object'
     or jsonb_typeof(c -> 'timers') <> 'object' or jsonb_typeof(c -> 'safety') <> 'object' then
    return array['settings must have plants, timers and safety'];
  end if;
  if octet_length(c::text) > 20000 then
    return array['settings are too large'];
  end if;

  for k, p in select * from jsonb_each(c -> 'plants') loop
    if k !~ '^p[1-5]$' then errs := errs || format('unknown plant %s', k); continue; end if;
    if coalesce(p ->> 'treatment', '') not in ('control', 'drought') then
      errs := errs || format('%s: treatment must be control or drought', k);
    end if;
    if p ? 'target_g' and jsonb_typeof(p -> 'target_g') <> 'null'
       and not ((p ->> 'target_g')::numeric between 100 and 30000) then
      errs := errs || format('%s: target must be 100 to 30000 g', k);
    end if;
    if not (coalesce((p ->> 'max_dose_ml')::numeric, -1) between 1 and 300) then
      errs := errs || format('%s: max dose must be 1 to 300 ml', k);
    end if;
    if not (coalesce((p ->> 'max_daily_ml')::numeric, -1) between 0 and 2000) then
      errs := errs || format('%s: daily cap must be 0 to 2000 ml', k);
    end if;
    if not (coalesce((p ->> 'trigger_deficit_g')::numeric, -1) between 1 and 2000) then
      errs := errs || format('%s: deficit must be 1 to 2000 g', k);
    end if;
    if not (coalesce((p ->> 'tolerance_g')::numeric, -1) between 1 and 200) then
      errs := errs || format('%s: tolerance must be 1 to 200 g', k);
    end if;
    if p ? 'pump_ml_per_s' and jsonb_typeof(p -> 'pump_ml_per_s') <> 'null'
       and not ((p ->> 'pump_ml_per_s')::numeric > 0 and (p ->> 'pump_ml_per_s')::numeric <= 50) then
      errs := errs || format('%s: pump flow must be above 0 and at most 50 ml/s', k);
    end if;
    for t in select jsonb_array_elements_text(coalesce(p -> 'schedule', '[]'::jsonb)) loop
      if t !~ '^([01][0-9]|2[0-3]):[0-5][0-9]$' then errs := errs || format('%s: bad time %s', k, t); end if;
    end loop;
  end loop;

  for k, p in select * from jsonb_each(c -> 'timers') loop
    if k not in ('em', 'l40') then errs := errs || format('unknown timer group %s', k); continue; end if;
    if not (coalesce((p ->> 'duration_s')::numeric, -1) between 0 and 600) then
      errs := errs || format('%s: duration must be 0 to 600 s', k);
    end if;
    for t in select jsonb_array_elements_text(coalesce(p -> 'times', '[]'::jsonb)) loop
      if t !~ '^([01][0-9]|2[0-3]):[0-5][0-9]$' then errs := errs || format('%s: bad time %s', k, t); end if;
    end loop;
  end loop;

  num := (c -> 'safety' ->> 'max_pulse_s')::numeric;
  if not (coalesce(num, -1) between 1 and 60) then errs := errs || 'max pulse must be 1 to 60 s'::text; end if;
  num := (c -> 'safety' ->> 'settle_s')::numeric;
  if not (coalesce(num, -1) between 10 and 600) then errs := errs || 'settle time must be 10 to 600 s'::text; end if;
  num := (c -> 'safety' ->> 'stale_after_s')::numeric;
  if not (coalesce(num, -1) between 60 and 3600) then errs := errs || 'stale data limit must be 60 to 3600 s'::text; end if;

  return errs;
exception when invalid_text_representation then
  return array['a number field contains text'];
end;
$$;

-- Save a new settings version. Returns the new version number. Operators and admins only.
create or replace function save_config(new_config jsonb, change_note text default '')
returns bigint
language plpgsql
security definer
set search_path = public
as $$
declare
  errs text[];
  v bigint;
begin
  if not can_operate() then raise exception 'not_allowed'; end if;
  errs := config_errors(new_config);
  if array_length(errs, 1) > 0 then
    raise exception 'invalid_config: %', array_to_string(errs, '; ');
  end if;
  -- At most 30 saves an hour: plenty for people, a ceiling for a runaway script.
  if (select count(*) from config_versions where created_at > now() - interval '1 hour') >= 30 then
    raise exception 'too_many_changes';
  end if;
  insert into config_versions (config, note, created_by, created_by_email)
  values (new_config - 'version', left(coalesce(change_note, ''), 500), auth.uid(),
          coalesce(my_email(), ''))
  returning version into v;
  return v;
end;
$$;

-- One capped dose for a weighed plant. The firmware still applies its own caps and lockouts.
create or replace function request_dose(plant text, ml numeric)
returns bigint
language plpgsql
security definer
set search_path = public
as $$
declare
  v bigint;
begin
  if not can_operate() then raise exception 'not_allowed'; end if;
  if plant !~ '^p[1-5]$' then raise exception 'bad_target'; end if;
  if ml is null or ml < 1 or ml > 300 then raise exception 'bad_amount'; end if;
  if (select count(*) from commands where status in ('pending', 'sent')) >= 3 then
    raise exception 'too_many_open_commands';
  end if;
  insert into commands (kind, target, payload, created_by, created_by_email)
  values ('dose', plant, jsonb_build_object('ml', round(ml)), auth.uid(),
          coalesce(my_email(), ''))
  returning id into v;
  return v;
end;
$$;

create or replace function request_alarm_reset(target_id text, alarm_code text)
returns bigint
language plpgsql
security definer
set search_path = public
as $$
declare
  v bigint;
begin
  if not can_operate() then raise exception 'not_allowed'; end if;
  if target_id !~ '^(p[1-5]|em|l40|jug|system)$' then raise exception 'bad_target'; end if;
  if alarm_code !~ '^[a-z_]{1,40}$' then raise exception 'bad_code'; end if;
  if (select count(*) from commands where status in ('pending', 'sent')) >= 3 then
    raise exception 'too_many_open_commands';
  end if;
  insert into commands (kind, target, payload, created_by, created_by_email)
  values ('reset_alarm', target_id, jsonb_build_object('code', alarm_code), auth.uid(),
          coalesce(my_email(), ''))
  returning id into v;
  return v;
end;
$$;

revoke all on function save_config(jsonb, text), request_dose(text, numeric), request_alarm_reset(text, text) from public, anon;
grant execute on function save_config(jsonb, text), request_dose(text, numeric), request_alarm_reset(text, text) to authenticated;

-- ============ charts: bucketed averages ============
-- Charts over days need averages, not every minute (PostgREST returns at most 1000 rows).
-- Security invoker, so the samples RLS above still decides who sees anything.
create or replace function sample_series(cols text[], from_ts timestamptz, to_ts timestamptz, bucket_s integer)
returns table(ts timestamptz, data jsonb)
language sql
stable
security invoker
set search_path = public
as $$
  select b, jsonb_object_agg(c, round(v, 3))
  from (
    select to_timestamp(floor(extract(epoch from s.ts) / bucket_s) * bucket_s) as b, c, avg((s.data ->> c)::numeric) as v
    from samples s, unnest(cols) as c
    where s.ts >= from_ts and s.ts < to_ts
      and jsonb_typeof(s.data -> c) = 'number'
      and array_length(cols, 1) <= 20
      and bucket_s >= 60
      and to_ts - from_ts <= interval '400 days'
    group by 1, 2
  ) x
  group by b
  order by b;
$$;
grant execute on function sample_series(text[], timestamptz, timestamptz, integer) to authenticated;

-- ============ starting settings (config/plants.yaml) ============
-- target_g and pump_ml_per_s are null until measured: the controller never waters a plant
-- while either is null (docs/CONTRACT.md 1.4).
insert into config_versions (config, note, created_by_email) values ($json$
{
  "plants": {
    "p1": { "enabled": true, "treatment": "control", "target_g": null, "trigger_deficit_g": 40, "tolerance_g": 5,
            "max_dose_ml": 150, "max_daily_ml": 800, "pump_ml_per_s": null, "schedule": ["06:00", "14:00"], "on_deficit": true },
    "p2": { "enabled": true, "treatment": "drought", "target_g": null, "trigger_deficit_g": 40, "tolerance_g": 5,
            "max_dose_ml": 150, "max_daily_ml": 400, "pump_ml_per_s": null, "schedule": ["06:00", "14:00"], "on_deficit": true }
  },
  "timers": {
    "em":  { "enabled": false, "times": ["07:00", "15:00"], "duration_s": 60, "pump_ml_per_s": null },
    "l40": { "enabled": false, "times": [], "duration_s": 0 }
  },
  "safety": { "settle_s": 60, "max_pulse_s": 30, "stale_after_s": 180, "jug_low_g": 2000 }
}
$json$::jsonb, 'Initial settings from config/plants.yaml', 'setup');
