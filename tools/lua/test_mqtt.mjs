// اختبار MQTT طرفًا لطرف مع وسيط aedes حقيقي: node test_mqtt.mjs <البرنامج> <مجلد node_modules>
import { spawn } from 'node:child_process';
import { createRequire } from 'node:module';
import net from 'node:net';
const [bin, mods] = process.argv.slice(2);
const req = createRequire(mods + '/x.js');
const A = req('aedes');
const broker = A.Aedes?.createBroker ? await A.Aedes.createBroker() : A.createBroker ? A.createBroker() : A();
const ret = new Map(), seen = [], subs = new Set();
broker.authenticate = (c, u, p, cb) => cb(null, u === 'u' && String(p) === 'good');
broker.on('publish', (p, c) => { if (!c) return; const v = p.payload.toString(); seen.push([p.topic, v]); if (p.retain) v ? ret.set(p.topic, v) : ret.delete(p.topic); });
broker.on('subscribe', (s) => s.forEach((x) => subs.add(x.topic)));
broker.on('unsubscribe', (s) => s.forEach((x) => subs.delete(x)));
let bad = 0, count = 0;
const socks = new Set();
const srv = net.createServer((s) => { socks.add(s); s.on('close', () => socks.delete(s)); broker.handle(s); });
await new Promise((r) => srv.listen(0, '127.0.0.1', r));
const port = srv.address().port, B = 'esp32c3/a1b2c3', D = 'esp32c3_a1b2c3';
const until = async (f, ms = 9000) => { for (let i = 0; i < ms; i += 50) { if (await f()) return true; await new Promise((r) => setTimeout(r, 50)); } return false; };
const ok = (n, v) => { count++; if (!v) bad++; console.log((v ? 'OK    ' : 'FAIL  ') + n); };
const send = (topic, payload, retain = false) => new Promise((r) => broker.publish({ cmd: 'publish', topic, payload: Buffer.from(payload), qos: 0, retain }, r));
const cfg = (c, k, o) => { const s = ret.get(`homeassistant/${c}/${D}/${o}/config`); return s ? JSON.parse(s) : null; };
function start(pass, ctl = 'true') {
  const p = spawn(bin, [port, pass, ctl]); let out = '';
  p.stdout.on('data', (d) => (out += d)); p.stderr.pipe(process.stderr);
  return { p, cmd: (s) => p.stdin.write(s + '\n'), out: () => out,
    log: async () => { out = ''; p.stdin.write('log\n'); await until(() => out.includes('END')); return out; } };
}
const wait = (ms) => new Promise((r) => setTimeout(r, ms));

// كلمة مرور خاطئة
let d = start('wrong'); await wait(1500);
ok('wrong password is reported', (await d.log()).includes('state=bad_login')); d.p.kill();

// أمر قديم محفوظ لا يعيد التشغيل
await send(B + '/cmd/restart', 'PRESS', true);
d = start('good');
ok('goes online', await until(() => ret.get(B + '/status') === 'online'));
ok('device sensors discovered', await until(() => cfg('sensor', 0, 'temp')?.unit_of_meas === '°C' && cfg('button', 0, 'restart')));
ok('telemetry published', await until(() => JSON.parse(ret.get(B + '/state') || '{}').temp === 40.5));
await wait(1500);
d.cmd(`run lamp local p=ui.panel("Lamp") p:switch("sw","مصباح غرفة الجلوس",function(v) log("sw",v) end,false) p:slider("lv","Level",0,10,function(v) log("lv",v) end,3) p:button("go","Go",function() log("go!") end) p:input("nm","Name",function(v) log("nm",v) end,"") p:label("st","ready") p:progress("pg","P",40) mqtt.sensor("lux",{name="Light",unit="lx",class="illuminance"}) mqtt.set("lux",12.5) mqtt.subscribe("home/+/x",function(v,t) log("in",t,v) mqtt.publish("~/echo",{a=v}) end)`);
ok('switch discovered', await until(() => { const c = cfg('switch', 0, 'lamp__sw'); return c && c.cmd_t === '~/ui/lamp/sw/set' && c['~'] === B && c.uniq_id === D + '_lamp__sw'; }));
ok('Arabic label stays valid UTF-8', !/\uFFFD/.test(cfg('switch', 0, 'lamp__sw').name) && cfg('switch', 0, 'lamp__sw').name.startsWith('مصباح'));
ok('slider, button, text, label, progress, sensor discovered', await until(() => cfg('number', 0, 'lamp__lv')?.max === 10 && cfg('button', 0, 'lamp__go') && cfg('text', 0, 'lamp__nm') && cfg('sensor', 0, 'lamp__st') && cfg('sensor', 0, 'lamp__pg') && cfg('sensor', 0, 'lamp__lux')?.dev_cla === 'illuminance'));
ok('states published as plain values', await until(() => ret.get(B + '/ui/lamp/sw/state') === 'false' && ret.get(B + '/ui/lamp/st/state') === 'ready' && ret.get(B + '/ui/lamp/lux/state') === '12.5' && ret.get(B + '/ui/lamp/avail') === 'online'));
ok('retained restart command ignored', (await d.log()).includes('restart=0'));
await send(B + '/ui/lamp/sw/set', 'true');
ok('switch command reaches Lua and state returns', await until(() => ret.get(B + '/ui/lamp/sw/state') === 'true') && (await d.log()).includes('sw\ttrue'));
await send(B + '/ui/lamp/lv/set', '99'); await send(B + '/ui/lamp/go/set', 'true'); await send(B + '/ui/lamp/nm/set', 'a "q" ب');
ok('number clamped', await until(() => ret.get(B + '/ui/lamp/lv/state') === '10'));
ok('text round trip with quotes', await until(() => ret.get(B + '/ui/lamp/nm/state') === 'a "q" ب'));
ok('button pressed', (await d.log()).includes('go!'));
await send(B + '/ui/lamp/lv/set', 'abc'); await send(B + '/ui/lamp/none/set', '1'); await send(B + '/ui/lamp/nm/set', 'x'.repeat(400));
ok('Lua subscription active', await until(() => subs.has('home/+/x')));
await send('home/a/x', '7');
ok('Lua receives and publishes', await until(() => seen.some(([t, v]) => t === B + '/echo' && v === '{"a":"7"}')));
ok('bad commands ignored', ret.get(B + '/ui/lamp/lv/state') === '10' && !(await d.log()).includes('ERROR'));
for (const s of socks) s.destroy();
seen.length = 0;
ok('reconnects and republishes', await until(() => seen.some(([t]) => t === B + '/ui/lamp/sw/state') && seen.some(([t, v]) => t === B + '/status' && v === 'online')));
d.cmd('stop lamp');
ok('stopped script becomes unavailable', await until(() => ret.get(B + '/ui/lamp/avail') === 'offline'));
ok('its entities are kept', !!cfg('switch', 0, 'lamp__sw'));
ok('its subscription is removed', await until(() => !subs.has('home/+/x')));
d.cmd('run lamp2 local p=ui.panel("x") p:label("z","1")');
await until(() => cfg('sensor', 0, 'lamp2__z'));
d.cmd('del lamp');
ok('deleted script entities removed', await until(() => ![...ret.keys()].some((k) => k.includes('/lamp__') || k.includes('/ui/lamp/'))));
ok('other scripts untouched', !!cfg('sensor', 0, 'lamp2__z'));
await wait(3500);
await send(B + '/cmd/restart', 'PRESS');
ok('live restart command works', await until(async () => (await d.log()).includes('restart=1')));
d.cmd('run bat mqtt.publish("~/last","42",true)'); await wait(100); d.cmd('sleep');
ok('sleep flushes and stays online', await until(() => d.out().includes('SLEPT')) && ret.get(B + '/last') === '42' && ret.get(B + '/status') === 'online');
d.p.kill();
d = start('good', 'false'); await wait(2500);
d.cmd('run ro local p=ui.panel("x") p:switch("s","S",function(v) log("changed") end,false)');
ok('read-only mode: binary_sensor, no restart button', await until(() => cfg('binary_sensor', 0, 'ro__s') && !cfg('button', 0, 'restart')));
await send(B + '/ui/ro/s/set', 'true'); await wait(500);
ok('read-only mode ignores commands', !(await d.log()).includes('changed'));
d.p.kill(); d = start('good'); await wait(2500);
d.cmd('run ro local p=ui.panel("x") p:switch("s","S",function(v) log("changed") end,false)');
ok('switching control back on replaces the entity', await until(() => cfg('switch', 0, 'ro__s') && !cfg('binary_sensor', 0, 'ro__s')));
d.cmd('reboot'); ok('reboot announces offline', await until(() => ret.get(B + '/status') === 'offline'));
d.p.kill();

// تطبيقات الحساسات في المتجر: قيمها تصل إلى Home Assistant
d = start('good'); await wait(2500);
const apps = new URL('../../drivers/apps/', import.meta.url).pathname;
const APPS = { sht_monitor: { t: '21.5', h: '40.25' }, aht_dash: { t: '21.5', h: '40.25' }, bme_monitor: { t: '21.5', p: '1013.25', h: '40.25' }, light_meter: { l: '123.4' },
  weather_station: { t: '21.5', h: '40.25', l: '123.4' }, tilt_level: { pitch: '0.0', roll: '45.0' }, power_meter: { v: '12', i: '500', w: '6' } };
for (const [n, want] of Object.entries(APPS)) {
  d.cmd(`file ${n} ${apps}${n}.lua`);
  ok('app ' + n, await until(() => Object.entries(want).every(([k, v]) => Number(ret.get(`${B}/ui/${n}/${k}/state`)) === Number(v) && cfg('sensor', 0, `${n}__${k}`)), 14000));
  if (n !== 'power_meter') d.cmd('stop ' + n);
}
ok('energy is a cumulative counter', cfg('sensor', 0, 'power_meter__e')?.stat_cla === 'total_increasing' && Number(ret.get(B + '/ui/power_meter/e/state')) > 0);
d.cmd('simfail');
ok('failed reading becomes unknown', await until(() => ret.get(B + '/ui/power_meter/v/state') === 'None', 14000) && !(await d.log()).includes('ERROR'));
d.p.kill();
console.log(`${count - bad}/${count} passed`);
process.exit(bad ? 1 : 0);
