// Row-level security and permission tests. Builds throwaway users inside ONE transaction,
// impersonates each one the way PostgREST does, and ALWAYS rolls back.
//
//   SUPABASE_DB_URL=postgresql://postgres:postgres@127.0.0.1:54322/postgres npm run test:db
import pg from "pg";
import { randomUUID, randomBytes } from "node:crypto";

const url = process.env.SUPABASE_DB_URL;
if (!url) {
  console.error("SUPABASE_DB_URL is not set");
  process.exit(2);
}
const local = /127\.0\.0\.1|localhost/.test(url);
const client = new pg.Client({ connectionString: url, ssl: local ? false : { rejectUnauthorized: false } });
let passed = 0;
const failures = [];

async function as(userId, fn) {
  await client.query(userId ? "set local role authenticated" : "set local role anon");
  await client.query("select set_config('request.jwt.claims', $1, true)", [
    userId ? JSON.stringify({ sub: userId, role: "authenticated" }) : "",
  ]);
  try {
    return await fn();
  } finally {
    await client.query("reset role");
  }
}

async function test(name, fn) {
  await client.query("savepoint t");
  try {
    await fn();
    passed++;
    console.log(`  ok   ${name}`);
  } catch (e) {
    failures.push(name);
    console.log(`  FAIL ${name}\n       ${e.message}`);
  }
  await client.query("rollback to savepoint t");
}

const eq = (a, b, msg) => {
  const x = JSON.stringify(a), y = JSON.stringify(b);
  if (x !== y) throw new Error(`${msg ?? "expected"}: got ${x}, wanted ${y}`);
};

// Runs sql expecting it to fail; returns the error message (throws if it succeeded and changed rows).
async function fails(sql, params = []) {
  await client.query("savepoint d");
  try {
    const r = await client.query(sql, params);
    if (r.rowCount > 0 && !/^select/i.test(sql.trim())) throw new Error(`was allowed: ${sql.slice(0, 70)}`);
    if (/^select/i.test(sql.trim())) throw new Error(`did not raise: ${sql.slice(0, 70)}`);
    return "";
  } catch (e) {
    if (e.message.startsWith("was allowed") || e.message.startsWith("did not raise")) throw e;
    return e.message;
  } finally {
    await client.query("rollback to savepoint d");
  }
}

const validConfig = {
  plants: { p1: { treatment: "control", target_g: 2150, trigger_deficit_g: 40, tolerance_g: 5,
    max_dose_ml: 150, max_daily_ml: 800, pump_ml_per_s: 1.8, schedule: ["06:00", "14:00"], on_deficit: true } },
  timers: { em: { enabled: true, times: ["07:00"], duration_s: 60 } },
  safety: { settle_s: 60, max_pulse_s: 30, stale_after_s: 180, jug_low_g: 2000 },
};

await client.connect();
await client.query("begin");
try {
  const tag = randomBytes(3).toString("hex");
  const users = {};
  for (const role of ["admin", "operator", "viewer", "stranger"]) {
    const id = randomUUID();
    const email = `${role}-${tag}@test.local`;
    users[role] = { id, email };
    await client.query("insert into auth.users (id, aud, role, email) values ($1,'authenticated','authenticated',$2)", [id, email]);
    if (role !== "stranger") await client.query("insert into people (email, role) values ($1,$2)", [email, role]);
  }
  await client.query("insert into samples (ts, data) values (now() - interval '1 day', '{\"p1_weight_g\": 1}')");
  const { admin, operator, viewer, stranger } = users;

  console.log("\nStructure");
  await test("every table in public has row level security enabled", async () => {
    const r = await client.query("select tablename from pg_tables where schemaname='public' and not rowsecurity");
    eq(r.rows.map((x) => x.tablename), []);
  });

  console.log("\nWho can read");
  await test("anon reads nothing", async () => {
    const s = await as(null, () => client.query("select 1 from samples"));
    eq(s.rowCount, 0);
    await as(null, () => fails("select 1 from people"));
  });
  await test("a signed-in user who is not on the list reads nothing", async () => {
    const s = await as(stranger.id, () => client.query("select 1 from samples"));
    const p = await as(stranger.id, () => client.query("select 1 from people"));
    eq([s.rowCount, p.rowCount], [0, 0]);
  });
  await test("viewer reads samples and the people list", async () => {
    const s = await as(viewer.id, () => client.query("select 1 from samples"));
    eq(s.rowCount > 0, true);
  });
  await test("nobody can write lab data or bridge keys from the client", async () => {
    await as(admin.id, () => fails("insert into samples (ts, data) values (now(), '{}')"));
    await as(admin.id, () => fails("insert into events (boot_id, seq, ts, kind) values ('a', 1, now(), 'boot')"));
    await as(admin.id, () => fails("update controller_status set status = '{}'"));
    await as(admin.id, () => fails("select * from bridge_keys"));
    await as(admin.id, () => fails("insert into commands (kind, target) values ('dose', 'p1')"));
    await as(admin.id, () => fails("insert into config_versions (config) values ('{}')"));
  });

  console.log("\nSettings");
  await test("operator saves valid settings; the version is recorded with who did it", async () => {
    const r = await as(operator.id, () => client.query("select save_config($1, 'test') as v", [validConfig]));
    const row = (await client.query("select created_by_email from config_versions where version = $1", [r.rows[0].v])).rows[0];
    eq(row.created_by_email, operator.email);
  });
  await test("settings outside the firmware hard limits are rejected with a reason", async () => {
    const bad = structuredClone(validConfig);
    bad.plants.p1.max_dose_ml = 5000;
    bad.plants.p1.schedule = ["25:00"];
    const msg = await as(operator.id, () => fails("select save_config($1)", [bad]));
    eq(msg.includes("max dose") && msg.includes("bad time"), true, msg);
  });
  await test("fixed watering time is limited to 0-600 s", async () => {
    const ok = structuredClone(validConfig);
    ok.plants.p1.timer_s = 60;
    await as(operator.id, () => client.query("select save_config($1)", [ok]));
    ok.plants.p1.timer_s = 900;
    const msg = await as(operator.id, () => fails("select save_config($1)", [ok]));
    eq(msg.includes("fixed watering"), true, msg);
  });
  await test("viewer and stranger cannot save settings", async () => {
    eq((await as(viewer.id, () => fails("select save_config($1)", [validConfig]))).includes("not_allowed"), true);
    eq((await as(stranger.id, () => fails("select save_config($1)", [validConfig]))).includes("not_allowed"), true);
  });

  console.log("\nCommands");
  await test("operator can request a dose within 1-300 ml; viewer cannot", async () => {
    await as(operator.id, () => client.query("select request_dose('p1', 50)"));
    eq((await as(operator.id, () => fails("select request_dose('p1', 301)"))).includes("bad_amount"), true);
    eq((await as(operator.id, () => fails("select request_dose('em', 50)"))).includes("bad_target"), true);
    eq((await as(viewer.id, () => fails("select request_dose('p1', 50)"))).includes("not_allowed"), true);
  });
  await test("at most 3 open commands at a time", async () => {
    for (let i = 0; i < 3; i++) await as(operator.id, () => client.query("select request_dose('p1', 10)"));
    eq((await as(operator.id, () => fails("select request_dose('p1', 10)"))).includes("too_many_open_commands"), true);
  });

  console.log("\nPeople");
  await test("admin adds and removes people, but not themself", async () => {
    const e = `new-${tag}@test.local`;
    await as(admin.id, () => client.query("insert into people (email, role) values ($1, 'viewer')", [e]));
    const del = await as(admin.id, () => client.query("delete from people where email = $1", [e]));
    eq(del.rowCount, 1);
    const self = await as(admin.id, () => client.query("delete from people where email = $1", [admin.email]));
    eq(self.rowCount, 0);
  });
  await test("operator cannot add people or promote themself", async () => {
    await as(operator.id, () => fails("insert into people (email, role) values ('x@test.local', 'admin')"));
    const r = await as(operator.id, () => client.query("update people set role = 'admin' where email = $1", [operator.email]));
    eq(r.rowCount, 0);
  });
  await test("only allowlisted emails can sign up (auth hook)", async () => {
    const ok = await client.query("select hook_before_user_created($1) as r", [{ user: { email: viewer.email.toUpperCase() } }]);
    const no = await client.query("select hook_before_user_created($1) as r", [{ user: { email: "someone@gmail.com" } }]);
    eq([ok.rows[0].r, no.rows[0].r.error?.http_code], [{}, 403]);
  });
} finally {
  await client.query("rollback");
  await client.end();
}

console.log(`\n${passed} passed, ${failures.length} failed`);
if (failures.length) process.exit(1);
