'use strict';
// Drawing helpers of the B-Side wireframes. Each page file calls page({...}) and then places
// panels and controls in the editor's own coordinates (0,0 = top left of the 1360 x 784 editor;
// top bar 0-48, page rail 0-112, content 124-1348 x 60-748, help line 760-784).
// Nothing here is product code: it only draws pictures for the owner's review.

const C = {
  win: '#16181C', panel: '#23262C', track: '#3A3F48', text: '#E8EAED', sec: '#A9AFB8', dis: '#737985',
  warn: '#FF6B57', lower: '#F2A23A', upper: '#3FB8C9', global: '#C9D1DB', tintL: '#3A3024', tintU: '#1F3438',
  tintG: '#2C3038', onAccent: '#16181C', graph: '#1A1C21', grid: '#2B2F36'
};
const P = { acc: C.global, tint: C.tintG, part: null };

function esc(s) { return String(s).replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;'); }
function pos(x, y, w, h) {
  let s = `left:${x}px;top:${y}px;`;
  if (w != null) s += `width:${w}px;`;
  if (h != null) s += `height:${h}px;`;
  return s;
}
function add(html, parent) {
  const t = document.createElement('template');
  t.innerHTML = html.trim();
  const n = t.content.firstChild;
  (parent || document.getElementById('ed')).appendChild(n);
  return n;
}

// ---- Rail icons (24 x 24 strokes) ----
const ICON = {
  osc: '<path d="M2 16 L7 6 L12 16 L12 6 L17 16 L17 6 L22 6" fill="none" stroke="currentColor" stroke-width="2" stroke-linejoin="round"/>',
  filter: '<path d="M2 9 H13 Q17 9 19 13 L22 21" fill="none" stroke="currentColor" stroke-width="2"/><path d="M2 21 H22" stroke="currentColor" stroke-width="1" opacity=".5"/>',
  table: '<rect x="2" y="4" width="5" height="4" fill="currentColor"/><rect x="9" y="8" width="5" height="4" fill="currentColor"/><rect x="16" y="2" width="5" height="4" fill="currentColor"/><rect x="2" y="14" width="19" height="2" fill="currentColor" opacity=".6"/><rect x="2" y="19" width="12" height="2" fill="currentColor" opacity=".6"/>',
  play: '<rect x="2" y="3" width="4" height="18" fill="currentColor"/><rect x="7" y="3" width="4" height="18" fill="currentColor"/><rect x="12" y="3" width="4" height="18" fill="currentColor"/><rect x="17" y="3" width="4" height="18" fill="currentColor"/>',
  arp: '<circle cx="4" cy="19" r="2" fill="currentColor"/><circle cx="9" cy="15" r="2" fill="currentColor"/><circle cx="14" cy="11" r="2" fill="currentColor"/><circle cx="20" cy="6" r="2" fill="currentColor"/>',
  fx: '<circle cx="12" cy="12" r="10" fill="none" stroke="currentColor" stroke-width="2"/><circle cx="12" cy="12" r="6" fill="none" stroke="currentColor" stroke-width="2"/><circle cx="12" cy="12" r="2" fill="currentColor"/>',
  browser: '<g fill="currentColor"><rect x="2" y="2" width="6" height="6"/><rect x="9" y="2" width="6" height="6"/><rect x="16" y="2" width="6" height="6"/><rect x="2" y="9" width="6" height="6"/><rect x="9" y="9" width="6" height="6"/><rect x="16" y="9" width="6" height="6"/><rect x="2" y="16" width="6" height="6"/><rect x="9" y="16" width="6" height="6"/><rect x="16" y="16" width="6" height="6"/></g>'
};
const RAIL = [['osc', 'Oscillators'], ['filter', 'Filter + Chip'], ['table', 'Table'], ['play', 'Play'], ['arp', 'Arp + Seq'], ['fx', 'Effects'], ['browser', 'Browser']];

/** The whole picture: title, editor frame (top bar, rail, help line) and the notes column.
    cfg: title, part ('lower' | 'upper' | null), rail (index), program {slot, name, modified}, help [label, text],
    notes [paragraph strings], count (controls summary), size (top-right caption). */
function page(cfg) {
  P.part = cfg.part || null;
  P.acc = P.part === 'lower' ? C.lower : P.part === 'upper' ? C.upper : C.global;
  P.tint = P.part === 'lower' ? C.tintL : P.part === 'upper' ? C.tintU : C.tintG;
  const body = document.body;
  add(`<div class="title">${esc(cfg.title)}</div>`, body);
  add(`<div class="size" style="color:${P.part ? P.acc : C.text}">${esc(cfg.size || '1360 x 784 px at 100 % (712 content + 24 help line)')}</div>`, body);
  add(`<div id="ed" style="border-color:${P.part ? P.acc : C.track}"></div>`, body);
  // notes column
  let side = `<div class="side"><h4 style="color:${P.part ? P.acc : C.text}">WHAT YOU SEE FIRST</h4>`;
  for (const n of cfg.notes || []) side += `<p>${n}</p>`;
  side += `<div class="bottom"><h4 style="color:${P.part ? P.acc : C.text}">CONTROLS ON THIS PAGE</h4><p>${cfg.count || ''}</p></div></div>`;
  add(side, body);

  // top bar
  add(`<div class="abs" style="${pos(0, 0, 1360, 48)}background:#1C1F24;border-bottom:2px solid ${P.part ? P.acc : C.track}"></div>`);
  if (P.part) {
    const lo = P.part === 'lower';
    add(`<div class="abs" style="${pos(10, 7, 116, 34)}border:2px solid ${C.lower};border-radius:4px;background:${lo ? C.lower : 'transparent'};color:${lo ? C.onAccent : C.lower};font-weight:700;font-size:15px;display:flex;align-items:center;justify-content:center">LOWER</div>`);
    add(`<div class="abs" style="${pos(130, 7, 116, 34)}border:2px solid ${C.upper};border-radius:4px;background:${lo ? 'transparent' : C.upper};color:${lo ? C.upper : C.onAccent};font-weight:700;font-size:15px;display:flex;align-items:center;justify-content:center">UPPER</div>`);
    add(`<div class="txt" style="${pos(258, 13)}font-size:18px;font-weight:700;color:${P.acc}">Editing: ${lo ? 'LOWER' : 'UPPER'}</div>`);
  } else {
    add(`<div class="txt" style="${pos(12, 16)}font-weight:700;font-size:13px">Showing: whole instrument</div>`);
    add(`<div class="abs" style="${pos(232, 13, 66, 22)}border-radius:11px;background:${C.lower};color:${C.onAccent};font-size:11px;font-weight:700;display:flex;align-items:center;justify-content:center">LOWER</div>`);
    add(`<div class="abs" style="${pos(304, 13, 66, 22)}border-radius:11px;background:${C.upper};color:${C.onAccent};font-size:11px;font-weight:700;display:flex;align-items:center;justify-content:center">UPPER</div>`);
  }
  const pr = cfg.program || { slot: 'A1', name: 'Init' };
  btn(432, 9, 28, 30, '&lt;');
  btn(464, 9, 28, 30, '&gt;');
  txt(500, 17, pr.slot, { size: 13 });
  txt(526, 17, 'Factory', { size: 13 });
  add(`<div class="btn" style="${pos(584, 9, 232, 30)}justify-content:space-between;padding:0 10px;background:#1B1D22"><b style="font-size:15px">${esc(pr.name)}${pr.modified ? ' *' : ''}</b><span style="color:${C.sec}">v</span></div>`);
  btn(822, 9, 64, 30, 'Load...');
  btn(890, 9, 64, 30, 'Save...');
  txt(966, 4, 'OUT', { size: 10, color: C.sec });
  add(`<div class="abs" style="${pos(966, 18, 92, 8)}background:#2F333A;border-radius:2px"></div>`);
  add(`<div class="abs" style="${pos(966, 29, 92, 8)}background:#2F333A;border-radius:2px"></div>`);
  add(`<div class="abs" style="${pos(966, 18, 52, 8)}background:#8FD18A;border-radius:2px"></div>`);
  add(`<div class="abs" style="${pos(966, 29, 48, 8)}background:#8FD18A;border-radius:2px"></div>`);
  txt(1070, 4, 'Master', { size: 11, color: C.sec });
  txt(1140, 4, '-6.0 dB', { size: 11, bold: true, w: 52, align: 'right' });
  add(`<div class="track" style="${pos(1070, 26, 122, 4)}"></div>`);
  add(`<div class="fill" style="${pos(1070, 26, 92, 4)}background:${C.global}"></div>`);
  add(`<div class="thumb" style="${pos(1155, 18, 12, 18)}"></div>`);
  add(`<div class="abs" style="${pos(1202, 11, 62, 26)}border:2px solid ${C.text};border-radius:13px;font-size:11px;font-weight:700;display:flex;align-items:center;justify-content:center;gap:5px"><span style="width:8px;height:8px;border-radius:4px;background:${C.text};display:inline-block"></span>LIMIT</div>`);
  btn(1268, 11, 24, 26, 'v');
  btn(1298, 9, 52, 30, 'Size');

  // rail
  add(`<div class="abs" style="${pos(0, 48, 112, 712)}background:${C.win};border-right:1px solid #262A30"></div>`);
  RAIL.forEach(([icon, name], i) => {
    const on = i === cfg.rail;
    const bg = on ? (P.part ? P.acc : C.global) : C.panel;
    const fg = on ? C.onAccent : C.text;
    add(`<div class="rail-btn" style="top:${60 + i * 80}px;background:${bg};color:${fg}"><svg width="26" height="24" viewBox="0 0 24 24">${ICON[icon]}</svg>${name}</div>`);
  });
  txt(0, 664, 'EXITIUM', { size: 10, color: C.sec, w: 112, align: 'center', bold: true, ls: '.12em' });
  txt(0, 678, 'B-Side', { size: 16, bold: true, w: 112, align: 'center' });
  txt(0, 700, '0.10.0', { size: 10, color: C.sec, w: 112, align: 'center' });

  // help line
  add(`<div class="abs" style="${pos(0, 760, 1360, 24)}background:#121417;border-top:1px solid #262A30"></div>`);
  if (cfg.help) {
    txt(12, 765, 'HELP', { size: 11, bold: true, color: P.part ? P.acc : C.text });
    txt(58, 764, `<b>${esc(cfg.help[0])}:</b> ${esc(cfg.help[1])}`, { size: 12.5, raw: true });
  }
}

// ---- Primitives ----
function txt(x, y, s, o = {}) {
  const st = [`font-size:${o.size || 13}px`, `color:${o.color || C.text}`];
  if (o.bold) st.push('font-weight:700');
  if (o.w != null) st.push(`width:${o.w}px`);
  if (o.align) st.push(`text-align:${o.align}`);
  if (o.lh) st.push(`line-height:${o.lh}`);
  if (o.ls) st.push(`letter-spacing:${o.ls}`);
  if (o.italic) st.push('font-style:italic');
  if (o.wrap === false || o.w == null) st.push('white-space:nowrap');
  if (o.mono) st.push('font-family:Menlo,Monaco,monospace');
  if (o.z) st.push(`z-index:${o.z}`);
  return add(`<div class="txt" style="left:${x}px;top:${y}px;${st.join(';')}">${o.raw ? s : esc(s)}</div>`);
}
function btn(x, y, w, h, label, o = {}) {
  const st = [];
  if (o.on) st.push(`background:${o.acc || P.acc};color:${C.onAccent};font-weight:700;border-color:${o.acc || P.acc}`);
  if (o.dis) st.push(`color:${C.dis}`);
  if (o.size) st.push(`font-size:${o.size}px`);
  if (o.bold) st.push('font-weight:700');
  return add(`<div class="btn" style="${pos(x, y, w, h)}${st.join(';')}">${label}</div>`);
}

/** Panel with a header. o.right: html placed at the right end of the header; o.off: grey header (power off). */
function panel(x, y, w, h, title, o = {}) {
  const hdColor = P.part ? P.acc : C.text;
  const n = add(`<div class="panel" style="${pos(x, y, w, h)}"><div class="hd" style="background:${o.tint || P.tint};color:${o.color || hdColor}">${esc(title)}</div></div>`);
  if (o.right) add(`<div class="txt" style="right:12px;top:0;height:30px;line-height:30px;font-size:12px;color:${C.sec};white-space:nowrap">${o.right}</div>`, n);
  return n;
}

/** Horizontal slider: label left, value right, track below (40 px tall in all).
    o.bi: bipolar (fill from the centre); o.dis: inactive; o.acc: colour; o.auto: external-change marker. */
function slider(x, y, w, label, value, frac, o = {}) {
  const acc = o.acc || P.acc;
  const dis = !!o.dis;
  add(`<div class="lbl" style="${pos(x, y)}color:${dis ? C.dis : C.sec}">${esc(label)}</div>`);
  add(`<div class="val" style="${pos(x + w - 160, y, 160)}color:${dis ? C.dis : C.text}">${esc(value)}</div>`);
  add(`<div class="track" style="${pos(x, y + 22, w, 6)}${dis ? 'opacity:.5' : ''}"></div>`);
  const fc = dis ? '#4F545D' : acc;
  const from = o.bi ? 0.5 : 0;
  const a = Math.min(from, frac), b = Math.max(from, frac);
  add(`<div class="fill" style="${pos(x + a * w, y + 22, (b - a) * w, 6)}background:${fc}"></div>`);
  add(`<div class="thumb" style="${pos(x + frac * w - 7, y + 15)}background:${dis ? '#6B707A' : '#D9DCE1'};${o.auto ? `box-shadow:0 0 0 3px ${acc}` : ''}"></div>`);
}

/** Vertical slider (track from y to y+h). */
function vslider(x, y, h, label, value, frac, o = {}) {
  const acc = o.acc || P.acc;
  txt(x - 40, y - 22, value, { bold: true, w: 86, align: 'center' });
  add(`<div class="track" style="left:${x}px;top:${y}px;width:6px;height:${h}px"></div>`);
  add(`<div class="fill" style="left:${x}px;top:${y + (1 - frac) * h}px;width:6px;height:${frac * h}px;background:${acc}"></div>`);
  add(`<div class="thumb" style="left:${x - 7}px;top:${y + (1 - frac) * h - 7}px;width:20px;height:14px"></div>`);
  txt(x - 40, y + h + 8, label, { color: C.sec, w: 86, align: 'center' });
}

/** Segmented switch. labels: all captions in value order; sel: selected index (-1 none).
    o.rows: segments per row (e.g. [5, 4]); o.dis: inactive; o.size: font size; o.acc; o.label: caption above. */
function seg(x, y, w, h, labels, sel, o = {}) {
  const rows = o.rows || [labels.length];
  const acc = o.acc || P.acc;
  if (o.label) add(`<div class="lbl" style="${pos(x, y - 18)}color:${o.dis ? C.dis : C.sec}">${esc(o.label)}</div>`);
  let i = 0;
  rows.forEach((count, r) => {
    let inner = '';
    for (let k = 0; k < count; ++k, ++i) {
      const on = i === sel;
      const st = [`font-size:${o.size || 13}px`];
      if (on) st.push(`background:${o.dis ? '#5A5F68' : acc};color:${C.onAccent};font-weight:700`);
      else if (o.dis) st.push(`color:${C.dis}`);
      if (o.colors && o.colors[i]) st.push(`border-bottom:3px solid ${o.colors[i]}`);
      inner += `<div class="seg" style="${st.join(';')}">${labels[i]}</div>`;
    }
    add(`<div class="segrow" style="${pos(x, y + r * (h + 4), w, h)}">${inner}</div>`);
  });
}

function toggle(x, y, w, h, label, on, o = {}) {
  return btn(x, y, w, h, label, { on, dis: o.dis, acc: o.acc, size: o.size });
}
function badge(x, y, text, o = {}) {
  const c = o.color || P.acc;
  return add(`<div class="badge" style="${pos(x, y)}color:${o.fill ? C.onAccent : c};border-color:${c};background:${o.fill ? c : 'transparent'}">${esc(text)}</div>`);
}
function gbox(x, y, w, h, svgInner, o = {}) {
  return add(`<div class="gbox" style="${pos(x, y, w, h)}${o.bg ? `background:${o.bg}` : ''}"><svg width="${w}" height="${h}" viewBox="0 0 ${w} ${h}">${svgInner}</svg></div>`);
}
function bubble(x, y, w, text) { return add(`<div class="bubble" style="${pos(x, y, w)}">${text}</div>`); }
function dashed(x, y, w, h) { return add(`<div class="dashed" style="${pos(x, y, w, h)}"></div>`); }
function hline(x, y, w, color) { return add(`<div class="abs" style="${pos(x, y, w, 1)}background:${color || '#30343B'}"></div>`); }

// ---- SVG builders ----
function svgText(x, y, s, o = {}) {
  return `<text x="${x}" y="${y}" font-size="${o.size || 11}" fill="${o.color || C.sec}" font-family="Helvetica Neue,Arial" ${o.anchor ? `text-anchor="${o.anchor}"` : ''} ${o.bold ? 'font-weight="700"' : ''}>${esc(s)}</text>`;
}

/** One waveform over `cycles` cycles inside w x h (with margins). kind: tri, saw, pulse, noise, tri+saw, tri+pulse,
    saw+pulse, all, off. pw: 0..1. sync: restart ratio (source cycles per drawn cycle, 0 = none). ring: flip the triangle. */
function wavePath(kind, w, h, cycles, pw = 0.5, o = {}) {
  const m = 10, mt = 26, W = w - 2 * m, H = h - mt - m, n = 400;
  const pts = [];
  let seed = 7;
  const rnd = () => { seed = (seed * 1103515245 + 12345) & 0x7fffffff; return seed / 0x7fffffff; };
  let noiseV = 0;
  for (let i = 0; i <= n; ++i) {
    const t = (i / n) * cycles;
    let ph = t - Math.floor(t);
    if (o.syncRatio) { const tt = t * o.syncRatio; ph = (tt - Math.floor(tt)); }
    const tri = ph < 0.5 ? ph * 2 : 2 - ph * 2;
    const saw = ph;
    const pul = ph < pw ? 1 : 0;
    let v;
    switch (kind) {
      case 'tri': v = tri; if (o.ring) { const r = (t * o.ring) % 1 < 0.5; v = r ? tri : 1 - tri; } break;
      case 'saw': v = saw; break;
      case 'pulse': v = pul; break;
      case 'noise': if (i % 3 === 0) noiseV = rnd(); v = noiseV; break;
      case 'tri+saw': v = Math.min(tri, saw) * 0.75; break;
      case 'tri+pulse': v = pul ? tri * 0.8 : 0; break;
      case 'saw+pulse': v = pul ? saw * 0.85 : 0; break;
      case 'all': v = pul ? Math.min(tri, saw) * 0.6 : 0; break;
      default: v = 0.5;
    }
    pts.push([m + (i / n) * W, mt + (1 - v) * H]);
  }
  if (kind === 'off') return `<line x1="${m}" y1="${h / 2}" x2="${w - m}" y2="${h / 2}" stroke="${C.dis}" stroke-dasharray="4 4"/>`;
  return `<path d="M${pts.map(p => p[0].toFixed(1) + ' ' + p[1].toFixed(1)).join(' L')}" fill="none" stroke="${o.color || P.acc}" stroke-width="2" stroke-linejoin="round"/>`;
}

/** The chip envelope drawn on the sliders' scale (as Vintage's EnvelopeView): a, d, r are settings 0..15, s 0..15. */
function envSvg(w, h, a, d, s, r, o = {}) {
  const m = 10, W = w - 2 * m, H = h - 2 * m - 12, S = 0.8 * W / 3;
  const x0 = m, y0 = m + H;
  const xa = x0 + S * (0.1 + 0.9 * a / 15);
  const xd = xa + S * (0.1 + 0.9 * d / 15);
  const xs = xd + 0.2 * W;
  const xr = xs + S * (0.1 + 0.9 * r / 15);
  const ys = m + H * (1 - s / 15);
  const col = o.dis ? C.dis : P.acc;
  // decay and release fall in steps that slow down (exponential look)
  const dPath = `Q ${xa + (xd - xa) * 0.25} ${ys} ${xd} ${ys}`;
  const rPath = `Q ${xs + (xr - xs) * 0.2} ${y0} ${xr} ${y0}`;
  const d1 = `M${x0} ${y0} L${xa} ${m} ${dPath} L${xs} ${ys} ${rPath}`;
  let g = `<line x1="${xs}" y1="${m}" x2="${xs}" y2="${y0}" stroke="${C.sec}" stroke-dasharray="3 3" opacity=".7"/>`;
  g += svgText(xs + 4, m + 10, 'key released', { size: 10 });
  g += `<path d="${d1} L${xr} ${y0} Z" fill="${col}" opacity=".18"/>`;
  g += `<path d="${d1}" fill="none" stroke="${col}" stroke-width="2"/>`;
  for (const [hx, hy] of [[xa, m], [xd, ys], [xs, ys], [xr, y0]])
    g += `<circle cx="${hx}" cy="${hy}" r="6" fill="${C.text}" stroke="${col}" stroke-width="2"/>`;
  g += svgText(w - m, h - 6, 'time (slider scale) >', { size: 10, anchor: 'end' });
  return g;
}

/** Log frequency axis 20 Hz - 20 kHz to x. */
function fx(hz, x0, W) { return x0 + (Math.log10(hz) - Math.log10(20)) / 3 * W; }

/** A two-pole state-variable response for the picture only (the editor uses the chip filter's own response). */
function svfDb(hz, fc, q, mode) {
  const wv = hz / fc;
  const den = Math.sqrt((1 - wv * wv) ** 2 + (wv / q) ** 2);
  let num = 0;
  const lp = 1 / den, bp = (wv / q) / den, hp = wv * wv / den;
  if (mode.includes('L')) num += lp;
  if (mode.includes('B')) num += bp;
  if (mode.includes('H')) num += hp;
  return 20 * Math.log10(Math.max(num, 1e-6));
}
function filterSvg(w, h, fc, q, mode, o = {}) {
  const x0 = 46, W = w - 60, y0 = 14, H = h - 44;
  const dbTop = 24, dbBot = -48;
  const ydb = d => y0 + (dbTop - Math.max(dbBot, Math.min(dbTop, d))) / (dbTop - dbBot) * H;
  let g = '';
  for (const f of [20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000]) {
    const xx = fx(f, x0, W);
    g += `<line x1="${xx}" y1="${y0}" x2="${xx}" y2="${y0 + H}" stroke="${C.grid}"/>`;
    g += svgText(f === 20000 ? xx - 2 : xx, y0 + H + 16, f >= 1000 ? (f / 1000) + 'k' : String(f), { anchor: f === 20000 ? 'end' : 'middle' });
  }
  g += svgText(x0 - 14, y0 + H + 16, 'Hz', { anchor: 'end' });
  for (const d of [24, 12, 0, -12, -24, -36, -48]) {
    const yy = ydb(d);
    g += `<line x1="${x0}" y1="${yy}" x2="${x0 + W}" y2="${yy}" stroke="${C.grid}"/>`;
    g += svgText(x0 - 6, yy + 4, (d > 0 ? '+' : '') + d + ' dB', { anchor: 'end', size: 10 });
  }
  const curve = (f0, qq, md) => {
    const pts = [];
    for (let i = 0; i <= 240; ++i) { const hz = 20 * Math.pow(1000, i / 240); pts.push([fx(hz, x0, W), ydb(svfDb(hz, f0, qq, md))]); }
    return pts;
  };
  if (o.ghost) {
    const gp = curve(o.ghost.fc, o.ghost.q, mode);
    g += `<path d="M${gp.map(p => p.join(' ')).join(' L')}" fill="none" stroke="${C.sec}" stroke-width="1.5" stroke-dasharray="5 4"/>`;
  }
  const pts = curve(fc, q, mode);
  const col = o.dis ? C.dis : P.acc;
  g += `<path d="M${x0} ${y0 + H} L${pts.map(p => p.join(' ')).join(' L')} L${x0 + W} ${y0 + H} Z" fill="${col}" opacity=".16"/>`;
  g += `<path d="M${pts.map(p => p.join(' ')).join(' L')}" fill="none" stroke="${col}" stroke-width="2.5"/>`;
  const hx = fx(fc, x0, W), hy = ydb(svfDb(fc, fc, q, mode));
  g += `<line x1="${hx}" y1="${y0}" x2="${hx}" y2="${y0 + H}" stroke="${col}" stroke-dasharray="3 4" opacity=".6"/>`;
  g += `<circle cx="${hx}" cy="${hy}" r="8" fill="${C.text}" stroke="${col}" stroke-width="3"/>`;
  return g;
}

/** Keyboard strip, C1 to C7 (as Vintage's KeyboardStrip). split = MIDI note of the first Upper key (or null). */
function keyboard(x, y, w, h, mode, split, o = {}) {
  const first = 24, last = 96;
  const whites = [];
  for (let n = first; n <= last; ++n) if ([0, 2, 4, 5, 7, 9, 11].includes(n % 12)) whites.push(n);
  const kw = w / whites.length;
  let s = '';
  whites.forEach((n, i) => {
    const up = mode === 'split' ? n >= split : mode === 'dual';
    const lo = mode !== 'split' || n < split;
    let fill = '#E9E3D6';
    if (mode === 'split') fill = up ? '#9ED6DE' : '#F3C886';
    if (mode === 'whole') fill = '#F3C886';
    s += `<rect x="${i * kw}" y="0" width="${kw - 1.5}" height="${h}" rx="2" fill="${fill}"/>`;
    if (mode === 'dual') { s += `<rect x="${i * kw}" y="0" width="${kw - 1.5}" height="${h / 2}" fill="#F3C886"/><rect x="${i * kw}" y="${h / 2}" width="${kw - 1.5}" height="${h / 2}" fill="#9ED6DE"/>`; }
    if (n % 12 === 0) s += svgText(i * kw + 4, h - 6, 'C' + (n / 12 - 1), { color: '#333', size: 10 });
    if (o.held && o.held.includes(n)) s += `<rect x="${i * kw + 3}" y="${h - 30}" width="${kw - 8}" height="5" rx="2" fill="${n >= (split || 999) ? C.upper : C.lower}" stroke="${C.win}"/>`;
  });
  whites.forEach((n, i) => {
    if ([0, 2, 5, 7, 9].includes(n % 12) && n < last) s += `<rect x="${i * kw + kw * 0.62}" y="0" width="${kw * 0.62}" height="${h * 0.6}" rx="2" fill="#1E2024"/>`;
  });
  if (mode === 'split') {
    const idx = whites.indexOf(split);
    const sx = idx * kw;
    s += `<line x1="${sx - 1}" y1="0" x2="${sx - 1}" y2="${h}" stroke="#fff" stroke-width="2"/>`;
  }
  return add(`<svg class="abs" style="${pos(x, y, w, h)}" width="${w}" height="${h}">${s}</svg>`);
}

/** Text area with line numbers. lines: [text]; o.err: {line(1-based): true}; o.cursorLine. */
function codeArea(x, y, w, h, lines, o = {}) {
  let html = `<div class="abs mono" style="${pos(x, y, w, h)}background:#15171B;border:1px solid ${o.border || '#30343B'};border-radius:4px;overflow:hidden;font-size:12px;line-height:15.5px;padding:6px 0">`;
  lines.forEach((ln, i) => {
    const n = i + 1;
    const err = o.err && o.err[n];
    let body = esc(ln);
    const trimmed = ln.trim();
    if (/^\[.*\]$/.test(trimmed)) body = `<span style="color:${P.acc};font-weight:700">${body}</span>`;
    else if (/^[a-z][a-z0-9_]*:$/.test(trimmed)) body = `<span style="color:#C9D1DB;font-weight:700">${body}</span>`;
    else if (trimmed.startsWith('#')) body = `<span style="color:${C.dis}">${body}</span>`;
    else if (trimmed === 'bside-table 1') body = `<span style="color:${C.sec}">${body}</span>`;
    if (o.mark && o.mark[n]) body = body.replace(esc(o.mark[n]), `<span style="text-decoration:underline wavy ${C.warn};text-underline-offset:3px">${esc(o.mark[n])}</span>`);
    const bg = err ? 'background:rgba(255,107,87,.12);' : (o.cursorLine === n ? 'background:#1F2228;' : '');
    html += `<div style="display:flex;white-space:pre;${bg}"><span style="display:inline-block;width:38px;text-align:right;padding-right:10px;color:${err ? C.warn : '#5C626C'};${err ? 'font-weight:700' : ''}">${n}</span><span style="color:${C.text}">${body}</span></div>`;
  });
  if (lines.length * 15.5 + 12 > h) {
    const frac = (h - 12) / (lines.length * 15.5);
    html += `<div style="position:absolute;right:3px;top:4px;width:6px;height:${(h - 8) * frac}px;border-radius:3px;background:#4A4F58"></div>`;
  }
  html += '</div>';
  return add(html);
}

/** Table timeline: what the table plays, one block per step.
    cfg: steps, x0 (left label width), lanes [{name, h, kind:'pitch'|'line'|'none', values, labels, wave, note}],
    release (step index of the note-off), beats [step positions], beatLabel, timeLabels [[step, text]]. */
function timeline(x, y, w, h, cfg) {
  const L = 92, top = 26, W = w - L - 10;
  const sp = W / cfg.steps;
  let g = '';
  // step grid
  for (let i = 0; i <= cfg.steps; ++i) {
    const xx = L + i * sp;
    g += `<line x1="${xx}" y1="${top}" x2="${xx}" y2="${h - 22}" stroke="${C.grid}" stroke-width="${i % 10 === 0 ? 1 : 0.5}"/>`;
  }
  // beat lines and labels
  (cfg.beats || []).forEach((b, i) => {
    const xx = L + b * sp;
    if (xx > w - 10) return;
    g += `<line x1="${xx}" y1="${top - 6}" x2="${xx}" y2="${h - 22}" stroke="${C.global}" stroke-width="1.5" stroke-dasharray="${cfg.beatsAligned ? '0' : '4 3'}" opacity=".75"/>`;
    g += svgText(xx + 3, top - 10, 'beat ' + (i + 1), { size: 10, color: C.global });
  });
  if (cfg.beatLabel) g += svgText(w - 10, top - 10, cfg.beatLabel, { size: 10, anchor: 'end', color: C.global });
  // lanes
  let ly = top + 4;
  for (const lane of cfg.lanes) {
    g += `<line x1="0" y1="${ly + lane.h}" x2="${w}" y2="${ly + lane.h}" stroke="#30343B"/>`;
    g += svgText(8, ly + 15, lane.name, { size: 11.5, color: lane.kind === 'none' ? C.dis : C.text, bold: true });
    if (lane.sub) g += svgText(8, ly + 29, lane.sub, { size: 10, color: lane.kind === 'none' ? C.dis : C.sec });
    if (lane.kind === 'pitch') {
      const vals = lane.values, lo = Math.min(...vals.filter(v => v != null)), hi = Math.max(...vals.filter(v => v != null));
      const span = Math.max(hi - lo, 1);
      for (let i = 0; i < cfg.steps; ++i) {
        const v = vals[i % vals.length];
        if (v == null) continue;
        const after = cfg.release != null && i >= cfg.release;
        const gate = lane.gate ? lane.gate(i) : !after;
        const yy = ly + lane.h - 10 - (v - lo) / span * (lane.h - 30);
        g += `<rect x="${L + i * sp + 1}" y="${yy - 4}" width="${Math.max(sp - 2, 2)}" height="7" rx="1.5" fill="${gate ? P.acc : C.dis}" opacity="${gate ? 1 : 0.6}"/>`;
        if (lane.labels && i < (lane.labelSteps || 12) && (i === 0 || vals[i % vals.length] !== vals[(i - 1) % vals.length]))
          g += svgText(L + i * sp + sp / 2, yy - 8, (v > 0 ? '+' : '') + v, { size: 9.5, anchor: 'middle', color: C.text });
      }
      if (lane.wave) g += svgText(8, ly + 43, lane.wave, { size: 10, color: C.sec });
    } else if (lane.kind === 'line') {
      const pts = [];
      for (let i = 0; i <= cfg.steps; ++i) pts.push([L + i * sp, ly + lane.h - 6 - lane.values(i) * (lane.h - 14)]);
      g += `<path d="M${pts.map(p => p.join(' ')).join(' L')}" fill="none" stroke="${P.acc}" stroke-width="2"/>`;
      if (lane.wave) g += svgText(8, ly + 43, lane.wave, { size: 10, color: C.sec });
    } else {
      g += svgText(L + 8, ly + lane.h / 2 + 4, lane.note || 'not used by the table: follows the Oscillators page', { size: 10.5, color: C.dis });
    }
    ly += lane.h;
  }
  if (cfg.release != null) {
    const xx = L + cfg.release * sp;
    g += `<line x1="${xx}" y1="${top - 4}" x2="${xx}" y2="${h - 22}" stroke="${C.text}" stroke-width="1.5"/>`;
    g += svgText(xx + 4, h - 26, 'key released', { size: 10, color: C.text });
  }
  for (const [s, t] of cfg.timeLabels || []) g += svgText(L + s * sp, h - 7, t, { size: 10, anchor: s >= cfg.steps ? 'end' : 'middle' });
  g += svgText(8, h - 7, cfg.axisLabel || 'steps', { size: 10 });
  return gbox(x, y, w, h, g);
}
