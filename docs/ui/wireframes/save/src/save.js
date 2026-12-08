'use strict';
// Builders of the save design's wireframes (docs/ui/save-design.md). They use B-Side's wire.css and wire.js
// unchanged (docs/ui/wireframes/bside/src/) and draw, in the editor's coordinates: the top bar's program
// area, the Browser page as built (source/common/ui/pages/BrowserPage.cpp: strip 12,8; grid 12,88; panel
// 888,88 348 x 578, page origin 112,48), popup menus, the proposed Save window and numbered marks.
// Nothing here is product code.

// B-Side's factory bank of 64 (as in ../../bside/src/07-browser.html).
const P64 = [["A1","Init","Init"],["A2","Moving Pulse","Lead"],["A3","Synced Climb","Lead"],["A4","Glass Ring","Lead"],["A5","Closing Door","Bass"],["A6","Blip Bass","Bass"],["A7","Major Steps","Arpeggio"],["A8","Minor Steps","Arpeggio"],["B1","Short Kick","Percussion"],["B2","Dry Snare","Percussion"],["B3","Tick Hat","Percussion"],["B4","Slow Saw Pad","Pad"],["B5","Shared Chord Pad","Pad"],["B6","Band Sweep","Sound FX"],["B7","Pulse Over Pad","Dual"],["B8","Bass And Lead","Split"],["C1","Noise Edge Lead","Lead"],["C2","Warm Saw Lead","Lead"],["C3","Hollow Triangle","Lead"],["C4","Short Pluck","Lead"],["C5","Bright Filter Lead","Lead"],["C6","Mixed Wave Lead","Lead"],["C7","Ring Sync Lead","Lead"],["C8","Flicker Octave","Lead"],["D1","Ring Square Lead","Lead"],["D2","Narrow Band Lead","Lead"],["D3","Scoop Pulse","Lead"],["D4","Thump Bass","Bass"],["D5","Sweep Pulse Bass","Bass"],["D6","Rubber Bass","Bass"],["D7","Octave Hop Bass","Bass"],["D8","Round Saw Bass","Bass"],["E1","Sync Growl Bass","Bass"],["E2","Ring Bass","Bass"],["E3","Sub Triangle Bass","Bass"],["E4","Open Major Steps","Arpeggio"],["E5","Minor Seventh Steps","Arpeggio"],["E6","Filtered Chord","Arpeggio"],["E7","Fifth Stab","Arpeggio"],["E8","Shifting Chord","Arpeggio"],["F1","Suspended Steps","Arpeggio"],["F2","Major Seventh Steps","Arpeggio"],["F3","Square Kick","Percussion"],["F4","Falling Noise Snare","Percussion"],["F5","Body Snare","Percussion"],["F6","Key Tom","Percussion"],["F7","Open Hat","Percussion"],["F8","Rattle Snare","Percussion"],["G1","Swept Snare","Percussion"],["G2","Shimmer Cymbal","Percussion"],["G3","Rim Click","Percussion"],["G4","Slow Pulse Pad","Pad"],["G5","Filter Swell Pad","Pad"],["G6","Soft Triangle Pad","Pad"],["G7","Mixed Wave Pad","Pad"],["G8","Zap Down","Sound FX"],["H1","Siren Loop","Sound FX"],["H2","Wind Gust","Sound FX"],["H3","Data Chatter","Sound FX"],["H4","Low Blast","Sound FX"],["H5","Octave Stack","Dual"],["H6","Chord Shimmer","Dual"],["H7","Kick And Snare","Split"],["H8","Bass And Chords","Split"]];
const CATS = ['Init', 'Lead', 'Bass', 'Arpeggio', 'Percussion', 'Pad', 'Sound FX', 'Dual', 'Split'];
const CAT_COL = ['#E8615A', '#5B7CE6', '#F2A23A', '#C9C94A', '#D45BC9', '#5BC96B', '#E65B8C', '#E6855B', '#4BC0D9'];
const OK = '#8FD18A';
function slotIndex(name) { return P64.findIndex(p => p[0] === name); }

/** Replaces the top bar's slot, bank and program name (page() draws "Factory" and the program). */
function topProgram(slot, bank, name, modified) {
  add(`<div class="abs" style="${pos(496, 8, 324, 32)}background:#1C1F24;z-index:2"></div>`);
  txt(500, 17, slot, { size: 13, z: 3 });
  txt(526, 17, bank, { size: 13, z: 3 });
  add(`<div class="btn" style="${pos(584, 9, 232, 30)}justify-content:space-between;padding:0 10px;background:#1B1D22;z-index:3"><b style="font-size:15px">${esc(name)}${modified ? ' *' : ''}</b><span style="color:${C.sec}">v</span></div>`);
}

/** The help line with a message instead of a hover text (proposed confirmation, R13). */
function helpMessage(text) {
  add(`<div class="abs" style="${pos(0, 761, 1360, 23)}background:#16251A;z-index:2"></div>`);
  txt(12, 765, 'SAVED', { size: 11, bold: true, color: OK, z: 3 });
  txt(64, 764, text, { size: 12.5, z: 3 });
}

/** The Browser page. o: bankBtn, names {slot: name} (cell overrides), current (slot or null), dot (changed),
    selected (slot), proposed (bool: new labels and the Current program line), currentLine, note. */
function browser(o) {
  // strip
  add(`<div class="abs" style="${pos(124, 56, 1224, 68)}background:${C.panel};border-radius:6px"></div>`);
  btn(136, 74, 190, 32, esc(o.bankBtn) + ' &nbsp;<span style="color:#A9AFB8">v</span>');
  add(`<div class="abs" style="left:338px;top:74px;width:220px;height:32px;border:1px solid #3A3F48;border-radius:4px;background:#1B1D22;color:${C.sec};padding:8px 10px">Search name...</div>`);
  const chips = ['All'].concat(CATS);
  let cx = 570, cy = 62;
  chips.forEach((c, i) => {
    const w = 30 + c.length * 7.6;
    if (cx + w > 1340) { cx = 570; cy += 30; }
    const on = i === 0;
    add(`<div class="abs" style="left:${cx}px;top:${cy}px;width:${w}px;height:26px;border-radius:13px;border:1px solid #3A3F48;background:${on ? C.global : '#1B1D22'};color:${on ? C.onAccent : C.text};font-size:12px;font-weight:${on ? 700 : 400};display:flex;align-items:center;justify-content:center;gap:6px">${i ? `<span style="width:8px;height:8px;border-radius:4px;background:${CAT_COL[i - 1]}"></span>` : ''}${c}</div>`);
    cx += w + 6;
  });
  // grid: label column 28, header 22, cells 100 x 66, gap 4
  const gx = 152, gy = 158, cw = 104, rh = 70;
  for (let c = 0; c < 8; ++c) txt(gx + c * cw, 140, String(c + 1), { size: 12, w: 100, align: 'center', color: C.sec });
  for (let r = 0; r < 8; ++r) {
    txt(128, gy + r * rh + 24, 'ABCDEFGH'[r], { size: 12, color: C.sec });
    for (let c = 0; c < 8; ++c) {
      const [slot, name0, cat] = P64[r * 8 + c];
      const name = (o.names && o.names[slot]) || (o.blankRest ? 'Init' : name0);
      const changedName = o.flagged && o.flagged[slot];
      const cat2 = (o.cats && o.cats[slot]) || (o.blankRest ? 'Init' : cat);
      const cur = o.current === slot, sel = o.selected === slot;
      const border = cur ? `2px solid ${C.global}` : sel ? `2px dashed ${C.sec}` : '1px solid #2C3038';
      add(`<div class="abs" style="left:${gx + c * cw}px;top:${gy + r * rh}px;width:100px;height:66px;background:${changedName ? '#3A2A27' : '#23262C'};border-radius:4px;border:${border};border-left:4px solid ${CAT_COL[CATS.indexOf(cat2)]};padding:6px 8px;font-size:12px;line-height:1.25">${esc(name)}${cur && o.dot ? `<span style="position:absolute;right:6px;top:6px;width:8px;height:8px;border-radius:4px;background:${C.text}"></span>` : ''}<div style="position:absolute;right:6px;bottom:4px;font-size:10.5px;color:${C.sec}">${slot}</div></div>`);
    }
  }
  // selected program panel
  panel(1000, 136, 348, 578, 'Selected program');
  const s = P64[slotIndex(o.selected || 'A1')];
  const sname = (o.names && o.names[s[0]]) || (o.blankRest ? 'Init' : s[1]);
  const scat = (o.cats && o.cats[s[0]]) || (o.blankRest ? 'Init' : s[2]);
  txt(1012, 174, sname, { size: 18, bold: true });
  txt(1012, 204, s[0] + (o.author || '   by Exitium'), { size: 12.5, color: C.sec });
  add(`<div class="abs" style="left:1012px;top:226px;font-size:12.5px;display:flex;align-items:center;gap:6px"><span style="width:10px;height:10px;border-radius:5px;background:${CAT_COL[CATS.indexOf(scat)]}"></span>${scat}</div>`);
  btn(1012, 254, 324, 36, 'Load program', { bold: true });
  txt(1012, 302, 'Take only the sound of one part:', { size: 12, color: C.sec });
  seg(1012, 322, 324, 28, ['Lower tone', 'Upper tone'], 0, { size: 12.5 });
  btn(1012, 360, 156, 30, 'Load tone &gt; Lower', { size: 12 });
  btn(1180, 360, 156, 30, 'Load tone &gt; Upper', { size: 12 });
  const L = o.proposed
    ? ['Save the program', 'Save', 'Save as...', 'Init (blank)', 'One part\'s sound (tone file): Lower', 'Save tone file...', 'Load tone file...', 'Banks (64 programs)', 'Load bank file...', 'Save a copy...']
    : ['Your programs', 'Save', 'Save as...', 'Init (blank)', 'Tone files (the part you are editing)', 'Save tone...', 'Load tone file...', 'Banks', 'Import...', 'Export bank...'];
  txt(1012, 404, L[0], { size: 12, color: C.sec });
  btn(1012, 424, 156, 30, L[1], { size: 12.5, on: o.hiSave === 'save' });
  btn(1180, 424, 156, 30, L[2], { size: 12.5, on: o.hiSave === 'saveas' });
  btn(1012, 460, 156, 30, L[3], { size: 12.5 });
  txt(1012, 504, L[4], { size: 12, color: C.sec });
  btn(1012, 524, 156, 30, L[5], { size: 12.5 });
  btn(1180, 524, 156, 30, L[6], { size: 12.5 });
  txt(1012, 568, L[7], { size: 12, color: C.sec });
  btn(1012, 588, 156, 30, L[8], { size: 12.5 });
  btn(1180, 588, 156, 30, L[9], { size: 12.5, on: o.hiSave === 'export' });
  if (o.note) txt(1012, 634, o.note, { size: 11.5, color: o.noteColor || C.sec, w: 324, lh: 1.35, wrap: true });
  // the proposed Current program line, under the grid (page y 672..696)
  if (o.currentLine) {
    add(`<div class="abs" style="${pos(124, 722, 1224, 30)}background:#1B1D22;border:1px solid #3A3F48;border-radius:4px"></div>`);
    txt(136, 728, o.currentLine, { size: 13, raw: true });
  }
}

/** A popup menu. items: {t: text, r: right text, dis, tick, sep, sub, head (grey caption), hi (highlighted)}. */
function menu(x, y, w, items) {
  let h = '';
  for (const it of items) {
    if (it.sep) { h += '<div style="height:1px;background:#3A3F48;margin:4px 0"></div>'; continue; }
    const col = it.head ? C.sec : it.dis ? C.dis : C.text;
    h += `<div style="display:flex;align-items:center;height:26px;padding:0 10px 0 26px;position:relative;color:${col};font-size:${it.head ? 11.5 : 13}px;${it.hi ? `background:${C.global};color:${C.onAccent};` : ''}${it.head ? 'font-style:italic;' : ''}">` +
      (it.tick ? '<span style="position:absolute;left:9px">&#10003;</span>' : '') +
      `<span style="flex:1;white-space:nowrap">${it.t}</span>` +
      (it.r ? `<span style="color:${it.hi ? C.onAccent : C.sec};font-size:11.5px;white-space:nowrap;margin-left:16px">${it.r}</span>` : '') +
      (it.sub ? '<span style="margin-left:10px">&#9656;</span>' : '') + '</div>';
  }
  return add(`<div class="abs" style="${pos(x, y, w)}background:#2A2E35;border:1px solid #4A505A;border-radius:5px;padding:4px 0;box-shadow:0 6px 18px rgba(0,0,0,.6);z-index:30">${h}</div>`);
}

/** A numbered mark (today's pictures: where a user is misled). */
function mark(x, y, n, color) {
  add(`<div class="abs" style="${pos(x, y, 24, 24)}border-radius:12px;background:${color || C.warn};color:#16181C;font-weight:700;font-size:13px;display:flex;align-items:center;justify-content:center;z-index:40">${n}</div>`);
}
function ring(x, y, w, h, color) {
  add(`<div class="abs" style="${pos(x, y, w, h)}border:2px solid ${color || C.warn};border-radius:6px;z-index:39"></div>`);
}

/** Dims the editor behind a window. */
function dim() { add(`<div class="abs" style="${pos(0, 0, 1360, 784)}background:rgba(10,11,13,.62);z-index:20"></div>`); }

/** A radio row inside the Save window: (o) label, explanation, extra html on the right. */
function radio(x, y, on, label, expl, o = {}) {
  const col = o.dis ? C.dis : C.text;
  add(`<div class="abs" style="${pos(x, y, 18, 18)}border-radius:9px;border:2px solid ${o.dis ? C.dis : C.text};z-index:31">${on ? `<div style="margin:3px;width:8px;height:8px;border-radius:4px;background:${C.text}"></div>` : ''}</div>`);
  txt(x + 28, y, label, { size: 14, bold: on, color: col, z: 31 });
  if (expl) txt(x + (o.explX || 250), y + 1, expl, { size: 12.5, color: o.dis ? C.dis : C.sec, z: 31, raw: !!o.raw });
}

/** The proposed Save window. o: what ('program' | 'tone'), part, name, where (index of the chosen place), places
    [{label, expl, extra}], factoryLine, button, focusNote. Centered on the editor, 640 wide. */
function saveWindow(o) {
  dim();
  const x = 360, y = 112, w = 640, h = o.h || 540;
  add(`<div class="abs" style="${pos(x, y, w, h)}background:${C.panel};border:1px solid #4A505A;border-radius:8px;box-shadow:0 10px 30px rgba(0,0,0,.7);z-index:30"></div>`);
  add(`<div class="abs" style="${pos(x, y, w, 36)}background:${C.tintG};border-radius:8px 8px 0 0;z-index:30"></div>`);
  txt(x + 16, y + 10, o.title || 'SAVE', { size: 13, bold: true, ls: '.04em', z: 31 });
  txt(x + w - 30, y + 8, 'x', { size: 15, color: C.sec, z: 31 });
  let yy = y + 52;
  txt(x + 20, yy, 'What do you want to save?', { size: 12.5, color: C.sec, z: 31 });
  yy += 24;
  radio(x + 24, yy, o.what === 'program', 'The program', 'both parts\' sounds and all settings (what the top bar shows)', { explX: 150 });
  yy += 30;
  radio(x + 24, yy, o.what === 'tone', 'One tone', 'the sound of one part only', { explX: 150 });
  add(`<div class="abs" style="${pos(x + 470, yy - 4, 146, 26)}z-index:31"></div>`);
  const segEl = add(`<div class="segrow" style="${pos(x + 466, yy - 4, 150, 26)}z-index:31"><div class="seg" style="font-size:12px;${o.part === 'lower' ? `background:${C.lower};color:${C.onAccent};font-weight:700` : ''}${o.what !== 'tone' ? ';opacity:.45' : ''}">Lower</div><div class="seg" style="font-size:12px;${o.part === 'upper' ? `background:${C.upper};color:${C.onAccent};font-weight:700` : ''}${o.what !== 'tone' ? ';opacity:.45' : ''}">Upper</div></div>`);
  yy += 44;
  txt(x + 20, yy + 6, 'Name', { size: 13, color: C.sec, z: 31 });
  add(`<div class="abs" style="${pos(x + 80, yy, 340, 30)}border:1px solid ${C.focus || '#7FB0FF'};border-radius:4px;background:#1B1D22;padding:6px 10px;font-size:14px;z-index:31">${esc(o.name)}<span style="display:inline-block;width:1px;height:16px;background:${C.text};vertical-align:-3px;margin-left:1px"></span></div>`);
  if (o.nameNote) txt(x + 432, yy + 7, o.nameNote, { size: 11.5, color: C.sec, z: 31 });
  yy += 52;
  txt(x + 20, yy, 'Where should it go?', { size: 12.5, color: C.sec, z: 31 });
  yy += 24;
  o.places.forEach((p, i) => {
    radio(x + 24, yy, i === o.where, p.label, p.expl, { explX: p.explX || 300, dis: p.dis, raw: p.raw });
    if (p.extra) add(p.extra.replace(/\$Y/g, String(yy)).replace(/\$X/g, String(x)));
    yy += p.tall ? 52 : 32;
  });
  if (o.factoryLine) {
    yy += 6;
    add(`<div class="abs" style="${pos(x + 20, yy, w - 40, 30)}border:1px solid #3A3F48;border-radius:4px;background:#1B1D22;padding:6px 10px;font-size:12.5px;z-index:31">${o.factoryLine}</div>`);
  }
  btn(x + w - 252, y + h - 52, 110, 34, 'Cancel').style.zIndex = 31;
  const b = btn(x + w - 132, y + h - 52, 112, 34, o.button || 'Save...', { on: true, acc: C.global });
  b.style.zIndex = 31;
}

/** A slot chooser box for a Save window row. */
function slotBox(x, y, slot) {
  return `<div class="abs" style="left:${x}px;top:${y}px;width:62px;height:24px;border:1px solid #3A3F48;border-radius:4px;background:#1B1D22;font-size:12.5px;display:flex;align-items:center;justify-content:space-between;padding:0 8px;z-index:31"><b>${slot}</b><span style="color:${C.sec}">v</span></div>`;
}
