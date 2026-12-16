-- The rig as actually built: Matthias's scale P1 weighs the water jug, P2 is the control plant
-- and P3 is Hope (drought). The weighed plants are therefore p2 and p3, not p1 and p2 as in the
-- first settings. Targets and pump flow stay empty until measured, so nothing waters yet.
insert into config_versions (config, note, created_by_email) values ($json$
{
  "plants": {
    "p2": { "enabled": true, "treatment": "control", "target_g": null, "trigger_deficit_g": 40, "tolerance_g": 5,
            "max_dose_ml": 150, "max_daily_ml": 800, "pump_ml_per_s": null, "schedule": ["06:00", "14:00"], "on_deficit": true },
    "p3": { "enabled": true, "treatment": "drought", "target_g": null, "trigger_deficit_g": 40, "tolerance_g": 5,
            "max_dose_ml": 150, "max_daily_ml": 400, "pump_ml_per_s": null, "schedule": ["06:00", "14:00"], "on_deficit": true }
  },
  "timers": {
    "em":  { "enabled": false, "times": ["07:00", "15:00"], "duration_s": 60, "pump_ml_per_s": null },
    "l40": { "enabled": false, "times": [], "duration_s": 0 }
  },
  "safety": { "settle_s": 60, "max_pulse_s": 30, "stale_after_s": 180, "jug_low_g": 2000 }
}
$json$::jsonb, 'Rig as built: jug on scale P1, P2 control, P3 Hope (drought)', 'setup');
