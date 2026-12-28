-- The controller can call bridge-sync itself, over Wi-Fi, when the lab PC is down
-- (docs/CONTRACT.md section 3). Its key is kind 'controller'. Its calls do not count as the lab PC.
alter table bridge_keys add column kind text not null default 'bridge' check (kind in ('bridge', 'controller'));
alter table controller_status add column direct_seen_at timestamptz;  -- last time the controller called in over Wi-Fi
