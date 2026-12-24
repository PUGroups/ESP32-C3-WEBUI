<script>
  import { api } from '../api.js';
  import { t } from '../store.svelte.js';
  import PassInput from './PassInput.svelte';
  import Icon from './Icon.svelte';

  let c = $state({ en: false, host: '', port: 1883, user: '', disc: true, ctl: true });
  let pass = $state(''); let hasPass = $state(false);
  let st = $state(''); let base = $state('');
  let msg = $state(''); let ok = $state(true);

  const ST = { off: 'معطّل', no_wifi: 'لا يوجد اتصال واي فاي', connecting: 'يتصل...', connected: 'متصل', bad_login: 'اسم المستخدم أو كلمة المرور خاطئة', unreachable: 'تعذّر الوصول إلى الوسيط', error: 'رفض الوسيط الاتصال' };
  async function load(all) {
    try {
      const r = await api('/settings/get_mqtt');
      st = r.state; base = r.base; hasPass = r.hasPass;
      if (all) c = { en: r.en, host: r.host, port: r.port, user: r.user, disc: r.disc, ctl: r.ctl };
    } catch {}
  }
  $effect(() => { load(true); const i = setInterval(() => load(false), 3000); return () => clearInterval(i); });

  async function save(e) {
    e.preventDefault();
    const host = c.host.trim(), port = Number(c.port);
    if (c.en && !host) { ok = false; msg = t('أدخل عنوان الوسيط'); return; }
    if (/[\s/]/.test(host) || !Number.isInteger(port) || port < 1 || port > 65535) { ok = false; msg = t('العنوان بلا مسافات أو //، والمنفذ من 1 إلى 65535'); return; }
    const body = { ...c, host, port, user: c.user.trim() };
    if (pass) body.pass = pass;                       // فارغة = أبقِ المحفوظة
    try { await api('/settings/save_mqtt', body); ok = true; msg = t('تم الحفظ'); pass = ''; setTimeout(() => load(false), 1200); }
    catch { ok = false; msg = t('فشل الحفظ'); }
  }
</script>

<form class="glass" onsubmit={save}>
  <h2><Icon name="share" size={17} /> MQTT / Home Assistant</h2>
  <p style="font-size:13px;margin-bottom:10px">{t('الحالة')}: <b style={st === 'connected' ? 'color:var(--success)' : st === 'off' ? '' : 'color:var(--warning)'}>{t(ST[st] || '-')}</b></p>
  <label class="row" style="gap:8px;flex-wrap:nowrap;cursor:pointer;color:var(--text)"><input type="checkbox" style="flex:none" bind:checked={c.en} /> {t('تفعيل MQTT')}</label>
  <label for="mh">{t('عنوان الوسيط (Broker)')}</label>
  <input id="mh" bind:value={c.host} maxlength="64" placeholder="192.168.1.10" style="direction:ltr" autocapitalize="none" spellcheck="false" />
  <label for="mp">{t('المنفذ')}</label>
  <input id="mp" type="number" min="1" max="65535" bind:value={c.port} style="direction:ltr" />
  <label for="mu">{t('المستخدم')}</label>
  <input id="mu" bind:value={c.user} maxlength="64" style="direction:ltr" autocapitalize="none" autocomplete="off" spellcheck="false" />
  <label for="mw">{t('كلمة المرور')}</label>
  <PassInput id="mw" bind:value={pass} placeholder={hasPass ? t('محفوظة (اتركها فارغة للإبقاء)') : ''} autocomplete="new-password" />
  <label class="row" style="gap:8px;flex-wrap:nowrap;cursor:pointer;color:var(--text);margin-top:14px"><input type="checkbox" style="flex:none" bind:checked={c.disc} /> {t('الظهور تلقائيًا في Home Assistant')}</label>
  <label class="row" style="gap:8px;flex-wrap:nowrap;cursor:pointer;color:var(--text)"><input type="checkbox" style="flex:none" bind:checked={c.ctl} /> {t('السماح بالتحكم عبر MQTT (المفاتيح والأزرار وإعادة التشغيل)')}</label>
  <div style="margin-top:14px"><button class="btn green">{t('حفظ')}</button></div>
  <div class="msg" class:ok class:err={!ok}>{msg}</div>
  <p style="font-size:12px;color:var(--muted);margin-top:10px">{t('كل أدوات لوحات السكريبتات العاملة تظهر في Home Assistant تلقائيًا. الاتصال غير مشفّر، فاستعمله داخل شبكتك المحلية فقط.')}{#if base} <span style="direction:ltr;unicode-bidi:isolate">{base}</span>{/if}</p>
</form>
