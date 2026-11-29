'use strict';
// Page builders shared by several wireframes (Oscillators: Lower and Upper; Table: its four states).

const WAVES = ['Off', 'Triangle', 'Saw', 'Pulse', 'Noise', 'Tri+Saw', 'Tri+Pulse', 'Saw+Pulse', 'Tri+Saw+Pulse'];
const WAVE_KIND = ['off', 'tri', 'saw', 'pulse', 'noise', 'tri+saw', 'tri+pulse', 'saw+pulse', 'all'];
const HAS_PULSE = [3, 6, 7, 8];
const HAS_TRI = [1, 5, 6, 8];
const ATTACK_MS = [2, 8, 16, 24, 38, 56, 68, 80, 100, 250, 500, 800, 1000, 3000, 5000, 8000];
function msText(ms) { return ms < 1000 ? ms + ' ms' : (ms / 1000).toFixed(1).replace(/\.0$/, '') + ' s'; }
function envText(stage, v) { return msText(ATTACK_MS[v] * (stage === 'a' ? 1 : 3)); }
function signed(v, unit) { return (v > 0 ? '+' : '') + v + unit; }

/** One oscillator strip of the Oscillators page. o: wave, coarse, fine, pw, sync, ring, a, d, s, r, route ('filter' | 'direct'),
    table {wave, env, pw, pitch}: what the table writes; envNote, pwNote: captions. */
function oscStrip(n, x, o) {
  const y = 60, w = 400, px = x + 12, iw = 376;
  const src = n === 1 ? 3 : n - 1;
  const off = o.wave === 0 && !(o.table && o.table.wave);
  panel(x, y, w, 688, 'Oscillator ' + n, { right: o.route === 'filter' ? 'goes through the filter' : 'goes direct (not filtered)' });
  // scope
  const kind = WAVE_KIND[o.wave];
  const scopeInner = wavePath(kind, iw, 104, 2, o.pw / 100, { ring: o.ring && HAS_TRI.includes(o.wave) ? 1.5 : 0, syncRatio: 0 }) +
    svgText(10, 16, o.wave === 0 ? 'Off: silent (its pitch can still drive sync or ring)' : WAVES[o.wave] + (HAS_PULSE.includes(o.wave) ? '  ' + o.pw + ' %' : ''), { size: 10.5 });
  gbox(px, y + 40, iw, 104, scopeInner);
  // waveform
  add(`<div class="lbl" style="left:${px}px;top:${y + 156}px">Waveform</div>`);
  if (o.table && o.table.wave) badge(px + 74, y + 157, 'SET BY TABLE');
  seg(px, y + 174, iw, 28, WAVES, o.wave, { rows: [5, 4], size: 12.5 });
  // pitch and width
  slider(px, y + 246, iw, 'Coarse tune (semitones)', signed(o.coarse, ' st'), (o.coarse + 24) / 48, { bi: true });
  slider(px, y + 290, iw, 'Fine tune', signed(o.fine, ' ct'), (o.fine + 100) / 200, { bi: true });
  const pwDis = !HAS_PULSE.includes(o.wave);
  slider(px, y + 334, iw, 'Pulse width' + (pwDis ? '  (Pulse waves only)' : ''), o.pw.toFixed(1) + ' %', o.pw / 100, { dis: pwDis });
  if (o.table && o.table.pw) { badge(px + 86, y + 335, 'SET BY TABLE'); if (o.pwNote) txt(px, y + 366, o.pwNote, { size: 10.5, color: C.sec }); }
  // sync and ring
  toggle(px, y + 386, 184, 28, 'Sync to Osc ' + src, o.sync, {});
  toggle(px + 192, y + 386, 184, 28, 'Ring by Osc ' + src, o.ring, { dis: !HAS_TRI.includes(o.wave) });
  if (!HAS_TRI.includes(o.wave)) txt(px + 192, y + 418, 'Ring: waves with Triangle only', { size: 10.5, color: C.dis });
  hline(px, y + 436, iw);
  // envelope
  txt(px, y + 444, 'LOUDNESS ENVELOPE', { size: 11, bold: true, color: off ? C.dis : C.sec, ls: '.04em' });
  if (o.table && o.table.env) badge(px + 146, y + 443, 'SET BY TABLE');
  if (off) txt(px + 146, y + 444, 'no effect while Off', { size: 11, color: C.dis });
  gbox(px, y + 464, iw, 104, envSvg(iw, 104, o.a, o.d, o.s, o.r, { dis: off }));
  if (o.envNote) txt(px + 8, y + 552, o.envNote, { size: 10.5, color: C.text, z: 5 });
  slider(px, y + 578, 184, 'Attack', envText('a', o.a), o.a / 15, { dis: off });
  slider(px + 192, y + 578, 184, 'Decay', envText('d', o.d), o.d / 15, { dis: off });
  slider(px, y + 626, 184, 'Sustain', String(o.s), o.s / 15, { dis: off });
  slider(px + 192, y + 626, 184, 'Release', envText('r', o.r), o.r / 15, { dis: off });
}

/** The Table page. o: program, mode ('frame' | 'tempo' | 'free'), clock (0 = 50, 1 = 60), sync index, mult, freeHz,
    readout, sentence, lines (table text), status {text, color}, errors [strings], err {line: true}, mark, timeline cfg,
    macros [pw, cutoff, depth], restart index, bubble/dashed, help, notes, count, modified. */
function tablePage(o) {
  // Step speed (F8)
  panel(124, 60, 400, 352, 'Step speed: how fast the table runs');
  const modeIdx = { frame: 0, free: 1, tempo: 2 }[o.mode];
  seg(136, 100, 376, 40, ['Fixed rate', 'Free rate', 'Follow tempo'], modeIdx, { size: 15 });
  txt(136, 148, o.sentence, { size: 12.5, w: 376, lh: 1.35, wrap: true });
  seg(136, 216, 376, 28, ['50 per second', '60 per second'], o.clock, { dis: o.mode !== 'frame', label: 'Fixed rate (chip clock, both parts)' });
  seg(136, 272, 376, 28, ['6', '12', '24', '48'], o.sync, { dis: o.mode !== 'tempo', label: 'Steps per beat' });
  slider(136, 310, 376, 'Free rate (steps per second)', o.freeHz.toFixed(1) + ' Hz', Math.log(o.freeHz / 10) / Math.log(40), { dis: o.mode !== 'free' });
  seg(136, 372, 376, 28, ['x1', 'x2', 'x3', 'x4', 'x5', 'x6', 'x7', 'x8'], o.mult - 1, { label: 'Speed multiplier (all three modes)' });
  // Shape the table (macros) and note start
  panel(124, 424, 400, 324, 'Shape the table (live, automatable)');
  slider(136, 464, 376, 'Pulse width offset', signed(o.macros[0].toFixed(1), ' %'), (o.macros[0] + 50) / 100, { bi: true });
  slider(136, 512, 376, 'Cutoff offset', signed(o.macros[1].toFixed(1), ' %'), (o.macros[1] + 100) / 200, { bi: true });
  slider(136, 560, 376, 'Sweep depth', o.macros[2].toFixed(1) + ' %', o.macros[2] / 200, {});
  hline(136, 610, 376);
  seg(136, 640, 376, 28, ['Clean', 'Precondition', 'Authentic'], o.restart, { label: 'How each note starts' });
  txt(136, 676, ['Clean: every note starts at once, the same way each time.', 'Precondition: as Clean, but a voice that is reused at once may start late, as on the chip.', 'Authentic: only what the table does, with the chip\'s own quirks.'][o.restart], { size: 11.5, w: 376, lh: 1.35, wrap: true, color: C.sec });

  // Timeline
  panel(536, 60, 812, 300, 'What the table plays (a held note, then the key released)', { right: o.timeRight || '' });
  timeline(548, 98, 788, 252, o.timeline);

  // Text editor
  panel(536, 372, 812, 376, 'Table text (' + (P.part === 'upper' ? 'Upper' : 'Lower') + ' part)');
  const st = o.status;
  add(`<div class="abs" style="left:548px;top:410px;height:26px;line-height:24px;padding:0 10px;border-radius:13px;border:1px solid ${st.color};color:${st.color};font-weight:700;font-size:12px">${esc(st.text)}</div>`);
  if (st.note) txt(548 + st.w + 12, 415, st.note, { size: 12, color: C.sec });
  btn(1080, 409, 86, 28, 'Apply', { on: !!o.canApply, dis: !o.canApply });
  btn(1172, 409, 78, 28, 'Revert', { dis: !o.edited });
  btn(1256, 409, 80, 28, 'Clear', {});
  const areaH = o.errors && o.errors.length ? 208 : 270;
  codeArea(548, 444, 788, areaH, o.lines, { err: o.err, mark: o.mark, cursorLine: o.cursorLine, border: o.errors && o.errors.length ? C.warn : null });
  if (o.errors && o.errors.length) {
    add(`<div class="abs" style="left:548px;top:660px;width:788px;height:52px;border:1px solid ${C.warn};border-radius:4px;background:rgba(255,107,87,.08);padding:6px 10px;font-size:12px;line-height:18px">${o.errors.map(e => `<div><span style="color:${C.warn};font-weight:700">x</span>&nbsp; ${esc(e)}</div>`).join('')}</div>`);
  }
  txt(548, 722, o.footer, { size: 11.5, color: C.sec });
}

/** Top of the Arp + Seq page (shared with Vintage Synth): mode, target, the mode's sentence and B-Side's pointer to
    the table's step speed. mode: 0 Off, 1 Arpeggiator, 2 Sequencer; target: 0 Lower, 1 Upper, 2 Both. */
function arpTop(mode, target, sentence) {
  panel(124, 60, 1224, 140, 'Arpeggiator and step sequencer (the keys you play)');
  seg(136, 98, 760, 46, ['Off', 'Arpeggiator', 'Sequencer'], mode, { size: 20 });
  seg(920, 108, 416, 34, ['Lower', 'Upper', 'Both'], target, { label: 'Plays through', colors: [C.lower, C.upper, null] });
  txt(136, 160, sentence, { size: 12.5, color: C.text });
  add(`<div class="abs" style="left:820px;top:156px;width:516px;height:24px;border:1px solid #3A3F48;border-radius:12px;background:#1B1D22;font-size:12px;display:flex;align-items:center;padding:0 12px;white-space:nowrap"><span style="color:${C.sec}">Arpeggios inside a sound (its table) are timed on the</span>&nbsp;<b>Table page &gt;</b></div>`);
}
