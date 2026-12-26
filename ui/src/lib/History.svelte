<script>
  // سجل حساسات mqtt.sensor: رسم لكل حساس (وحدات مختلفة، فلا محور مشترك) مع مؤشر لمس وجدول
  import { api } from '../api.js';
  import { t } from '../store.svelte.js';
  import Icon from './Icon.svelte';

  const W = 340, H = 130, L = 44, R = 8, T = 10, B = 20;
  let list = $state(null); let data = $state({}); let hours = $state(24); let hover = $state(null);

  async function load() {
    try {
      const l = await api('/history');
      for (const s of l) { try { const d = await api('/history/data?k=' + encodeURIComponent(s.k)); data[s.k] = { ...d, at: Date.now() }; } catch {} }
      list = l;
    } catch { list ??= []; }
  }
  $effect(() => { load(); const i = setInterval(load, 60000); return () => clearInterval(i); });

  const fmt = (v) => (Math.abs(v) >= 1000 ? v.toFixed(0) : Math.abs(v) >= 100 ? v.toFixed(1) : v.toFixed(2)).replace(/(\.\d*?)0+$/, '$1').replace(/\.$/, '');
  const clock = (ms) => new Date(ms).toLocaleTimeString('en-GB', { hour: '2-digit', minute: '2-digit' });
  // خطوات محور نظيفة: 1 أو 2 أو 5 × 10ⁿ
  function nice(lo, hi) {
    if (hi - lo < 1e-6) { const p = Math.abs(hi) * 0.05 || 1; lo -= p; hi += p; }
    const raw = (hi - lo) / 3, m = 10 ** Math.floor(Math.log10(raw)), st = [1, 2, 5, 10].find((k) => k * m >= raw) * m;
    const a = Math.floor(lo / st) * st, z = Math.ceil(hi / st) * st, out = [];
    for (let v = a; v <= z + st / 2; v += st) out.push(+v.toPrecision(10));
    return out;
  }
  function view(d, hrs) {
    if (!d) return null;
    const end = d.at - d.age * 1000, step = d.step * 1000, now = d.at, from = now - hrs * 3600e3;
    const pts = d.v.map((v, i) => ({ v, x: end - (d.v.length - 1 - i) * step })).filter((p) => p.x >= from);
    const real = pts.filter((p) => p.v !== null);
    if (!real.length) return null;
    const vs = real.map((p) => p.v), min = Math.min(...vs), max = Math.max(...vs);
    const ticks = nice(min, max), y0 = ticks[0], y1 = ticks[ticks.length - 1];
    const px = (x) => L + ((x - from) / (now - from)) * (W - L - R), py = (v) => T + (1 - (v - y0) / (y1 - y0)) * (H - T - B);
    let path = '', pen = false; const lone = [];
    pts.forEach((p, i) => {
      if (p.v === null) { pen = false; return; }
      path += (pen ? 'L' : 'M') + px(p.x).toFixed(1) + ' ' + py(p.v).toFixed(1);
      if (!pen && (i + 1 >= pts.length || pts[i + 1].v === null)) lone.push(p);   // نقطة وحيدة بين فراغين لا يرسمها الخط
      pen = true;
    });
    return { real, min, max, avg: vs.reduce((a, b) => a + b, 0) / vs.length, last: real[real.length - 1], ticks, px, py, path, lone, xt: [from, (from + now) / 2, now] };
  }
  function move(e, k, c) {
    const r = e.currentTarget.getBoundingClientRect(), x = ((e.clientX - r.left) / r.width) * W;
    let best = c.real[0];
    for (const p of c.real) if (Math.abs(c.px(p.x) - x) < Math.abs(c.px(best.x) - x)) best = p;
    hover = { k, p: best };
  }
  function key(e, k, c) {
    const d = e.key === 'ArrowLeft' ? -1 : e.key === 'ArrowRight' ? 1 : 0; if (!d) return;
    e.preventDefault();
    const i = hover?.k === k ? c.real.findIndex((p) => p.x === hover.p.x) : c.real.length - 1;
    hover = { k, p: c.real[Math.max(0, Math.min(c.real.length - 1, i + d))] };
  }
</script>

<div class="glass">
  <h2 style="margin:0"><Icon name="wave" size={17} /> {t('السجل')}</h2>
  <p style="color:var(--muted);font-size:13px;margin:6px 0 10px">{t('قراءات الحساسات لآخر 24 ساعة، بمتوسط كل 5 دقائق.')}</p>
  <div class="row" style="gap:6px">
    {#each [1, 6, 24] as h}
      <button class="btn tab-btn" class:active={hours === h} aria-pressed={hours === h} style="flex:1" onclick={() => { hours = h; hover = null; }}>{t('{n} س').replace('{n}', h)}</button>
    {/each}
  </div>
</div>

{#if list && !list.length}
  <div class="glass" style="text-align:center;color:var(--muted);font-size:13px">{t('لا قراءات بعد. شغّل تطبيق حساس من المتجر، أو استعمل mqtt.sensor في سكريبتك، ثم انتظر 5 دقائق.')}</div>
{/if}

{#each list || [] as s (s.k)}
  {@const c = view(data[s.k], hours)}
  <div class="glass">
    <div class="row" style="justify-content:space-between;align-items:baseline">
      <span><b>{s.label}</b> <span style="color:var(--muted);font-size:12px">{s.script}{s.live ? '' : ' · ' + t('متوقف')}</span></span>
      {#if c}<b style="font-size:20px;direction:ltr">{fmt(c.last.v)} <span style="font-size:13px;color:var(--muted)">{s.unit}</span></b>{/if}
    </div>
    {#if c}
      {@const h = hover?.k === s.k ? hover.p : null}
      <div style="direction:ltr;position:relative">
        <!-- svelte-ignore a11y_no_noninteractive_tabindex, a11y_no_noninteractive_element_interactions -->
        <svg viewBox="0 0 {W} {H}" class="hist" role="img" tabindex="0" aria-label="{s.label}: {fmt(c.min)} - {fmt(c.max)} {s.unit}"
          onpointermove={(e) => move(e, s.k, c)} onpointerdown={(e) => move(e, s.k, c)} onpointerleave={() => (hover = null)} onblur={() => (hover = null)} onkeydown={(e) => key(e, s.k, c)}>
          {#each c.ticks as v}
            <line x1={L} x2={W - R} y1={c.py(v)} y2={c.py(v)} class="grid" />
            <text x={L - 6} y={c.py(v) + 3.5} text-anchor="end">{fmt(v)}</text>
          {/each}
          {#each c.xt as x, i}<text x={c.px(x)} y={H - 5} text-anchor={['start', 'middle', 'end'][i]}>{clock(x)}</text>{/each}
          <path d={c.path} class="ln" />
          {#each c.lone as p}<circle cx={c.px(p.x)} cy={c.py(p.v)} r="2" class="dot" />{/each}
          {#if h}<line x1={c.px(h.x)} x2={c.px(h.x)} y1={T} y2={H - B} class="cross" /><circle cx={c.px(h.x)} cy={c.py(h.v)} r="4.5" class="dot ring" />{/if}
        </svg>
        {#if h}<div class="tip" style={c.px(h.x) < W / 2 ? `left:${(c.px(h.x) / W) * 100 + 3}%` : `right:${100 - (c.px(h.x) / W) * 100 + 3}%`}><b>{fmt(h.v)} {s.unit}</b><br />{clock(h.x)}</div>{/if}
      </div>
      <div class="row" style="gap:16px;font-size:12px;color:var(--muted);margin-top:4px">
        <span>{t('الأدنى')} <bdi style="color:var(--text)">{fmt(c.min)}</bdi></span><span>{t('المتوسط')} <bdi style="color:var(--text)">{fmt(c.avg)}</bdi></span><span>{t('الأعلى')} <bdi style="color:var(--text)">{fmt(c.max)}</bdi></span>
      </div>
      <details style="margin-top:8px;font-size:13px"><summary style="cursor:pointer;color:var(--muted)">{t('جدول')}</summary>
        <div style="max-height:200px;overflow:auto"><table style="width:100%;direction:ltr"><thead><tr><th style="text-align:left">{t('الوقت')}</th><th style="text-align:right">{s.unit || t('القيمة')}</th></tr></thead>
          <tbody>{#each [...c.real].reverse() as p}<tr><td>{clock(p.x)}</td><td style="text-align:right">{fmt(p.v)}</td></tr>{/each}</tbody></table></div>
      </details>
    {:else}<p style="color:var(--muted);font-size:13px;margin:8px 0 0">{t('لا نقاط في هذه الفترة بعد')}</p>{/if}
  </div>
{/each}

<style>
  .hist { width: 100%; display: block; touch-action: pan-y; --s: #338ced; }
  :global([data-theme='light']) .hist { --s: #257de0; }
  .hist text { font-size: 10px; fill: var(--muted); }
  .grid { stroke: var(--border); stroke-width: 1; }
  .ln { fill: none; stroke: var(--s); stroke-width: 2; stroke-linejoin: round; stroke-linecap: round; }
  .dot { fill: var(--s); }
  .ring { stroke: var(--panel); stroke-width: 2; }
  .cross { stroke: var(--muted); stroke-width: 1; }
  .tip { position: absolute; top: 6px; background: var(--input); border: 1px solid var(--border); border-radius: 8px; padding: 4px 8px; font-size: 12px; pointer-events: none; color: var(--text); }
</style>
