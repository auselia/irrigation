-- Fixed-time watering for weighed plants (timer_s): while a plant has no target weight, each
-- scheduled time runs its pump for timer_s seconds. Same 0-600 s limit as the timer groups and
-- the firmware.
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
    if p ? 'timer_s' and jsonb_typeof(p -> 'timer_s') <> 'null'
       and not ((p ->> 'timer_s')::numeric between 0 and 600) then
      errs := errs || format('%s: fixed watering must be 0 to 600 s', k);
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
