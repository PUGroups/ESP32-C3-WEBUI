<script>
  // شاشة الإعداد الأول: تظهر ما دامت كلمة admin افتراضية، ولا تُفتح بقية الواجهة قبلها
  import { api, session } from '../api.js';
  import { t } from '../store.svelte.js';
  import PassInput from './PassInput.svelte';
  import Icon from './Icon.svelte';
  let { done, logout } = $props();

  let ap = $state(''); let up = $state(''); let em = $state('');
  let msg = $state(''); let busy = $state(false);

  async function save(e) {
    e.preventDefault();
    if (ap.length < 8 || up.length < 8 || em.length < 8) { msg = t('8 أحرف على الأقل لكل حقل'); return; }
    if (ap.length > 64 || up.length > 64 || em.length > 31) { msg = t('طويلة جدًا: 64 حرفًا لكلمات المرور و31 لمفتاح الطوارئ'); return; }
    if (ap === 'admin123' || up === 'user123') { msg = t('اختر كلمة مرور غير الافتراضية'); return; }
    if (ap === up || ap === em || up === em) { msg = t('استعمل قيمة مختلفة لكل حقل'); return; }
    busy = true; msg = '';
    try {
      const r = await api('/settings/save_pass', { ap, up, em });
      if (r?.token) session.set(r.token, session.role);
      done();
    } catch { msg = t('فشل الحفظ'); }
    busy = false;
  }
</script>

<form class="glass" style="max-width:400px;margin:6vh auto 0" onsubmit={save}>
  <h2><Icon name="key" size={17} /> {t('الإعداد الأول')}</h2>
  <p style="font-size:13px;color:var(--warning);margin-bottom:10px">{t('كلمات المرور الحالية افتراضية ومعروفة للجميع. غيّرها للمتابعة واحفظها في مكان آمن.')}</p>
  <label for="sa">{t('كلمة مرور admin')}</label>
  <PassInput id="sa" bind:value={ap} autocomplete="new-password" />
  <label for="su">{t('كلمة مرور user')}</label>
  <PassInput id="su" bind:value={up} autocomplete="new-password" />
  <label for="se">{t('كلمة مرور صفحة الطوارئ (/em)')}</label>
  <PassInput id="se" bind:value={em} autocomplete="new-password" />
  <div class="row" style="margin-top:14px;gap:8px">
    <button class="btn green" disabled={busy}>{t('حفظ ومتابعة')}</button>
    <button type="button" class="btn ghost" onclick={logout}>{t('خروج')}</button>
  </div>
  <div class="msg err">{msg}</div>
</form>
