// يختبر src/main.cpp الحقيقي عبر HTTP: node test_fw.mjs <البرنامج>
import { spawn } from 'node:child_process';
import fs from 'node:fs';
import os from 'node:os';
import net from 'node:net';
const bin = process.argv[2], ROOT = new URL('../../', import.meta.url).pathname;
let bad = 0, count = 0;
const ok = (n, v) => { count++; if (!v) bad++; console.log((v ? 'OK    ' : 'FAIL  ') + n); };
const wait = (ms) => new Promise((r) => setTimeout(r, ms));
const until = async (f, ms = 9000) => { for (let i = 0; i < ms; i += 50) { try { if (await f()) return true; } catch {} await wait(50); } return false; };
const freePort = () => new Promise((r) => { const s = net.createServer().listen(0, '127.0.0.1', () => { const p = s.address().port; s.close(() => r(p)); }); });
const disk = () => fs.mkdtempSync(os.tmpdir() + '/fw-');
async function boot(DISK, env = {}) {
  const PORT = await freePort(), p = spawn(bin, { env: { ...process.env, DISK, PORT, ...env } });
  const d = { p, err: '', code: null, tok: '', disk: DISK };
  p.stderr.on('data', (x) => (d.err += x)); p.on('exit', (c, s) => (d.code = s || c));
  d.req = async (m, u, body, h = {}) => {
    const r = await fetch(`http://127.0.0.1:${PORT}${u}`, { method: m, body, headers: { ...(d.tok ? { User_Token: d.tok } : {}), ...h }, signal: AbortSignal.timeout(20000) });
    const t = await r.text(); let j = null; try { j = JSON.parse(t); } catch {}
    return { s: r.status, t, j, h: r.headers };
  };
  d.json = (u, o) => d.req('POST', u, JSON.stringify(o), { 'Content-Type': 'application/json' });
  d.raw = (u, b) => d.req('POST', u, b, { 'Content-Type': 'application/octet-stream' });
  d.form = (u, o) => d.req('POST', u, new URLSearchParams(o));
  d.login = async (username, password) => { const r = await d.json('/login', { username, password }); if (r.s === 200) d.tok = r.j.token; return r; };
  d.pin = (n, v) => p.stdin.write(`pin ${n} ${v}\n`);
  d.kill = async () => { if (d.code === null) { p.kill('SIGKILL'); await until(() => d.code !== null); } };
  d.exited = (ms = 12000) => until(() => d.code !== null, ms);
  if (!(await until(() => d.req('GET', '/settings/get_stat').then((r) => r.s === 200), 40000))) console.log(d.err);
  return d;
}

// ---------- المسارات والمصادقة ----------
let D = disk(), d = await boot(D);
ok('no route is shadowed by an earlier one', !d.err.includes('SHADOWED') && d.err.includes('ROUTE'));
const OPEN = new Set(['/login', '/login/reset_request', '/login/reset_status', '/settings/get_stat', '/settings/scan_wifi', '/em', '/em/check', '/em/logout']);
const open = [];
for (const [, m, u] of d.err.matchAll(/ROUTE (\d+) (\S+)/g)) {
  if (OPEN.has(u)) continue;
  const mm = { 1: 'GET', 2: 'POST', 4: 'DELETE' }[m], r = await d.req(mm, u, mm === 'POST' ? '{"x":1}' : undefined, mm === 'POST' ? { 'Content-Type': 'application/json' } : {});
  if (r.s !== 401 && r.s !== 403) open.push(`${mm} ${u} -> ${r.s}`);
}
ok('every other route refuses anonymous requests ' + open.join(', '), !open.length);

// ---------- الدخول وكلمات المرور ----------
ok('wrong password refused', (await d.login('admin', 'nope')).s === 401);
let r = await d.login('admin', 'admin123');
ok('default login works and asks for a change', r.s === 200 && r.j.mustChange && r.j.role === 'admin');
const first = d.tok; await d.login('admin', 'admin123');
const second = d.tok; d.tok = first;
ok('two sessions at once', (await d.req('GET', '/hdusage')).s === 200);
await d.req('POST', '/logout'); const a1 = (await d.req('GET', '/hdusage')).s; d.tok = second;
ok('logout ends only its own session', a1 === 401 && (await d.req('GET', '/hdusage')).s === 200);
r = (await d.req('GET', '/settings/get_pass')).j;
ok('defaults are reported', r.defAp && r.defUp && r.defEm);
ok('defaults cannot be set again', (await d.json('/settings/save_pass', { ap: 'admin123' })).s === 400);
r = await d.json('/settings/save_pass', { ap: 'newadmin1', up: 'newuser12', em: 'emkey1234' });
const old = d.tok; d.tok = r.j.token;
ok('change returns a working token', (await d.req('GET', '/hdusage')).s === 200);
d.tok = old; ok('old token is dead', (await d.req('GET', '/hdusage')).s === 401);
d.tok = r.j.token; r = (await d.req('GET', '/settings/get_pass')).j;
ok('nothing default remains', !r.defAp && !r.defUp && !r.defEm);
ok('passwords stored hashed', !fs.readFileSync(D + '/fs_d/users.json', 'utf8').includes('newadmin1'));
const admin = d.tok; await d.login('user', 'newuser12');
ok('user role cannot change settings', (await d.json('/settings/save_pin', { pin: '5' })).s === 401 && (await d.req('GET', '/script/list')).s === 401);
d.tok = admin;

// ---------- إعادة ضبط كلمة المرور بالزر ----------
ok('bad pin numbers refused', (await d.json('/settings/save_pin', { pin: '99' })).s === 400 && (await d.json('/settings/save_pin', { pin: '12' })).s === 400);
ok('good pin saved', (await d.json('/settings/save_pin', { pin: '3' })).s === 200);
r = await d.req('POST', '/login/reset_request');
ok('reset request reaches its handler with the new pin', r.s === 200 && r.j.pin === 3 && r.j.hold === false);
await wait(300); ok('nothing resets without the button', (await d.login('admin', 'admin123')).s === 401);
d.pin(3, 0); await wait(500); d.pin(3, 1);
ok('button press resets passwords', await until(async () => (await d.login('admin', 'admin123')).s === 200, 3000));
await d.raw('/script/run?name=bus', 'i2c.begin(3, 4)'); await until(async () => (await d.req('GET', '/script/list')).j[0]?.state === 'running');
r = await d.req('POST', '/login/reset_request');
ok('pin shared with I2C asks for a long press', r.j?.hold === true);
await d.json('/settings/save_pass', { ap: 'newadmin1' }).then((x) => (d.tok = x.j.token));
await d.req('POST', '/login/reset_request'); await wait(100);
d.pin(3, 0); await wait(600); d.pin(3, 1); await wait(200);
ok('short low on the I2C line does not reset', (await d.json('/login', { username: 'admin', password: 'admin123' })).s === 401);
d.pin(3, 0); await wait(2400); d.pin(3, 1);
ok('long press does', (await d.login('admin', 'admin123')).s === 200);
await d.raw('/script/run?name=bus', 'gpio.mode(3, "out")'); await wait(500);
ok('pin driven by a script is refused', (await d.req('POST', '/login/reset_request')).s === 409);
await d.req('POST', '/script/stop?name=all');

// ---------- صفحة الطوارئ والملفات ----------
r = await d.form('/em/check', { pass: 'emkey1234' }); const ck = (r.h.get('set-cookie') || '').split(';')[0];
ok('emergency key works', r.s === 200 && ck.length > 20 && (await d.form('/em/check', { pass: '1234' })).s === 401);
const adm = d.tok; d.tok = '';
ok('emergency session can list files', (await d.req('GET', '/api/list?path=/d', undefined, { Cookie: ck })).j.files.some((f) => f.name === 'users.json'));
d.tok = adm;
ok('save, read, rename, delete a file', (await d.form('/api/save?path=/x/y.txt', { content: 'مرحبا & =%' })).s === 200 && (await d.req('GET', '/api/read?path=/x/y.txt')).t === 'مرحبا & =%' &&
  (await d.req('POST', '/api/rename?old=/x/y.txt&new=/x/z.txt')).s === 200 && (await d.req('DELETE', '/api/delete?path=/x')).s === 200 && (await d.req('GET', '/api/read?path=/x/z.txt')).s === 400);
ok('path traversal refused', (await d.req('GET', '/api/read?path=/../nvs_ota')).s === 400);

// ---------- درايفر موقّع حقيقي + تطبيق متجر + سجل ----------
const drv = fs.readFileSync(ROOT + 'drivers/apps/bme280.drv'), evil = Buffer.from(drv); evil[evil.length - 100] ^= 1;
ok('tampered driver refused', (await d.raw('/drv/install', evil)).s >= 400);
ok('signed driver installs', (await d.raw('/drv/install', drv)).s === 200 && (await d.req('GET', '/drv/list')).t.includes('bme280'));
const app = 'mqtt.sensor("t",{name="T",unit="C"}) mqtt.set("t",21.5) storage.set("n",7) log("app up")\n-- ' + 'x'.repeat(3000);
ok('script larger than one packet is saved and runs', (await d.raw('/script/run?name=app&save=1', app)).s === 200 && await until(async () => (await d.req('GET', '/script/list')).j.some((s) => s.name === 'app' && s.state === 'running')));
ok('autorun flag set', (await d.req('POST', '/script/auto?name=app&on=1')).s === 200);
ok('terminal shows the log', await until(async () => (await d.req('GET', '/terminal/log')).j.text.includes('app up')));
ok('mqtt settings saved without echoing the password', (await d.json('/settings/save_mqtt', { en: false, host: 'h', port: 1883, user: 'u', pass: 'sekret' })).s === 200 &&
  (await d.req('GET', '/settings/get_mqtt').then((x) => x.j.hasPass && !x.t.includes('sekret'))));
await wait(5500);                                            // عينة واحدة للسجل
const backup = (await d.req('GET', '/settings/backup')).j;
ok('restart exits cleanly', (await d.req('POST', '/settings/restart')).s === 200 && await d.exited() && d.code === 42);
ok('storage and history flushed on restart', fs.readFileSync(D + '/fs_e/scripts/.data/app.json', 'utf8').includes('7') && fs.existsSync(D + '/fs_e/hist/app__t.bin'));

d = await boot(D);
ok('settings survive a restart', (await d.login('admin', 'admin123')).s === 200 && (await d.req('GET', '/settings/get_pin')).t.includes('3'));
ok('autorun starts and history is reloaded', await until(async () => (await d.req('GET', '/history')).j.some((s) => s.k === 'app__t' && s.n >= 1), 16000) && (await d.req('GET', '/history/data?k=app__t')).j.v.includes(21.5));

// ---------- النسخة الاحتياطية ----------
const before = fs.readFileSync(D + '/fs_d/settings.json', 'utf8');
ok('bad backup changes nothing', (await d.json('/settings/restore', { ...backup, em_key: 'x' })).s === 400 && fs.readFileSync(D + '/fs_d/settings.json', 'utf8') === before);
const D2 = disk(), e = await boot(D2); await e.login('admin', 'admin123');
ok('backup restores on a fresh device', (await e.json('/settings/restore', backup)).s === 200 && await e.exited() && JSON.parse(fs.readFileSync(D2 + '/fs_d/mqtt.json')).host === 'h');

// ---------- التحديث والرجوع التلقائي ----------
const up = (b, q = '') => { const f = new FormData(); f.append('f', new Blob([b]), 'x.bin'); return d.req('POST', '/api/ota' + q, f); };
ok('non-firmware file refused', (await up(Buffer.from('hello'))).s === 500);
const img = Buffer.alloc(5000, 7); img[0] = 0xE9;
ok('firmware upload switches slot and restarts', (await up(img)).s === 200 && await d.exited() && d.code === 42 && fs.readFileSync(D + '/slot', 'utf8') === '1' && fs.readFileSync(D + '/fw.bin').equals(img));
for (let i = 0; i < 4; i++) { d = await boot(D, { RESET: 'panic' }); await d.kill(); }
ok('four crashes keep the new version', fs.readFileSync(D + '/slot', 'utf8') === '1');
{ const PORT = await freePort(), p = spawn(bin, { env: { ...process.env, DISK: D, PORT, RESET: 'panic' } }); let c = null; p.on('exit', (x) => (c = x)); await until(() => c !== null, 5000);
  ok('fifth crash rolls back', c === 42 && fs.readFileSync(D + '/slot', 'utf8') === '0'); p.kill(); }
d = await boot(D); await d.login('admin', 'admin123');
ok('dashboard is told about the rollback', (await d.req('GET', '/hdusage')).j.RolledBack === true);

// ---------- النوم والواي فاي ----------
ok('bad sleep arguments refused', (await d.req('POST', '/settings/sleep?secs=5&pins=9')).s === 400 && (await d.req('POST', '/settings/sleep')).s === 400);
ok('deep sleep', (await d.req('POST', '/settings/sleep?secs=60')).s === 200 && await d.exited() && d.code === 43);
const D3 = disk(); fs.writeFileSync(D3 + '/air', 'home\nother\n');
d = await boot(D3); await d.login('admin', 'admin123');
ok('wifi settings connect to a visible network', (await d.json('/settings/save_wifi', { mode: 'STA', ap_ssid: 'dev', ap_pass: '12345678', nets: [{ ssid: 'gone', pass: 'aaaaaaaa' }, { ssid: 'home', pass: 'bbbbbbbb' }] })).s === 200 &&
  await until(async () => (await d.req('GET', '/settings/get_stat')).j?.ssid === 'home', 15000));
await d.kill();
console.log(`${count - bad}/${count} passed`);
process.exit(bad ? 1 : 0);
