/**
 * ADF Lab web UI (served by the ESP32, embedded at build time).
 *
 * One WebSocket (/ws): JSON commands to the device ({"cmd":"set",...},
 * {"cmd":"locktest",...}), and back: "state" (settings + PLL solution) and
 * "status" (lock, MUX, live frequency, lock-test result) 4x a second.
 * Wi-Fi setup uses plain HTTP (/api/*), as in SigGen.
 */
'use strict';
const $ = id => document.getElementById(id);
const qsa = (s, el = document) => [...el.querySelectorAll(s)];
let ws, S = null, ST = null, dataSel = 0, portalDismissed = sessionStorage.getItem('portalDismissed') === '1';
const MODES = { carrier: 0, morse: 1, data: 2, hop: 3, sweep: 4 };

// ---------------------------------------------------------------- helpers
function fmtF(f) {
  if (!isFinite(f) || !f) return '—';
  if (f >= 1e9) return (f / 1e9).toFixed(9) + ' GHz';
  if (f >= 1e6) return (f / 1e6).toFixed(6) + ' MHz';
  if (f >= 1e3) return (f / 1e3).toFixed(3) + ' kHz';
  return f.toFixed(1) + ' Hz';
}
function fmtHz(f) { return Math.abs(f) >= 1e6 ? (f / 1e6).toFixed(3) + ' MHz' : Math.abs(f) >= 1e3 ? (f / 1e3).toFixed(3) + ' kHz' : f.toFixed(1) + ' Hz'; }
function setVal(id, v) { const e = $(id); if (e && document.activeElement !== e) e.value = v; }
function setChk(id, v) { const e = $(id); if (e) e.checked = !!v; }
function send(o) { if (ws && ws.readyState === 1) ws.send(JSON.stringify(o)); }
const setRf = o => send(Object.assign({ cmd: 'set' }, o));
const num = id => +$(id).value;

// ---------------------------------------------------------------- websocket
function connect() {
  ws = new WebSocket(`ws://${location.host}/ws`);
  ws.onopen = () => {
    $('conn').textContent = 'online'; $('conn').className = 'pill ok'; send({ cmd: 'get' });
    if (otaRebooting) { otaRebooting = false; otaState('', 'Upload', false); $('otaMsg').textContent = 'Back online with the new firmware'; }
  };
  ws.onclose = () => { $('conn').textContent = 'offline'; $('conn').className = 'pill bad'; setTimeout(connect, 1500); };
  ws.onmessage = ev => {
    const m = JSON.parse(ev.data);
    if (m.t === 'state') { S = m; renderState(); }
    else if (m.t === 'status') { ST = m; renderStatus(); }
  };
}

// ---------------------------------------------------------------- tabs
qsa('#tabs button').forEach(b => b.onclick = () => {
  qsa('#tabs button').forEach(x => x.classList.toggle('active', x === b));
  qsa('.tab').forEach(t => t.classList.toggle('active', t.id === 'tab-' + b.dataset.tab));
});

// ---------------------------------------------------------------- rendering
for (let i = 0; i < 16; i++) $('chargePump').insertAdjacentHTML('beforeend', `<option value="${i}">${(0.3125 * (i + 1)).toFixed(2)} mA</option>`);

function renderState() {
  const r = S.rf, p = S.pll;
  // carrier
  $('freqDisp').textContent = p.ok ? fmtF(p.fOut) : 'error';
  $('freqSub').textContent = p.ok
    ? `requested ${fmtF(r.freq)} · error ${(p.fOut - r.freq).toFixed(1)} Hz · step ${fmtHz(p.step)}`
    : p.err;
  setVal('fIn', +(r.freq / +$('fUnit').value).toFixed(9));
  qsa('#powerSeg button').forEach(b => b.classList.toggle('active', +b.dataset.p === r.power));
  $('rfBtn').textContent = r.rfOn ? 'RF ON' : 'RF OFF';
  $('rfBtn').classList.toggle('off', !r.rfOn);
  // morse
  setVal('morseText', r.morseText); setVal('wpm', r.wpm); setVal('morseGap', r.morseGap);
  // data
  dataSel = r.dataMod;
  qsa('#dataSeg button').forEach(b => b.classList.toggle('active', +b.dataset.m === r.dataMod));
  setVal('dataText', r.dataText); setVal('baud', r.baud); setVal('shift', r.shift);
  setVal('frameGap', r.frameGap); setChk('gapOff', r.gapOff);
  toneInfo();
  // hopping and sweep: both centred on the carrier frequency
  setVal('hopCentre', +(r.freq / 1e6).toFixed(6)); setVal('hopSpacing', r.hopSpacing / 1e3);
  setVal('hopChannels', r.hopChannels); setVal('hopDwell', r.hopDwell); setVal('hopSeed', r.hopSeed);
  hopBand();
  $('hopSeq').innerHTML = (S.hops || []).map(f => `<span data-f="${f}">${(f / 1e6).toFixed(3)}</span>`).join('');
  // sweep
  setVal('sweepCentre', +(r.freq / 1e6).toFixed(6)); setVal('sweepSpan', +((r.sweepStop - r.sweepStart) / 1e6).toFixed(6));
  setVal('sweepStart', +(r.sweepStart / 1e6).toFixed(6)); setVal('sweepStop', +(r.sweepStop / 1e6).toFixed(6));
  // lock test: carrier → carrier + 1 MHz until the user edits the fields
  if (!$('ltF1').dataset.touched) setVal('ltF1', +(r.freq / 1e6).toFixed(6));
  if (!$('ltF2').dataset.touched) setVal('ltF2', +(r.freq / 1e6 + 1).toFixed(6));
  setVal('sweepSteps', r.sweepSteps); setVal('sweepStepMs', r.sweepStepMs);
  setChk('sweepTriangle', r.sweepTriangle); setChk('sweepLog', r.sweepLog);
  sweepInfo();
  // PLL lab
  setVal('refSel', r.extRef ? 1 : 0); setVal('extRefHz', r.extRefHz / 1e6);
  setChk('refDoubler', r.refDoubler); setChk('refDiv2', r.refDiv2);
  setVal('rCounter', r.rCounter); setVal('mod', r.mod); setVal('chargePump', r.chargePump);
  setVal('muxout', r.muxout); setChk('intN', r.intN); setChk('lowSpur', r.lowSpur); setChk('mtld', r.mtld); setChk('fastBand', r.fastBand);
  renderPll();
  renderRunning();
}

// Each mode's Start button turns green (and says so) while that mode is on the air.
const START_BTNS = [['carrierBtn', MODES.carrier, 'Carrier on'], ['morseStart', MODES.morse, 'Beacon running'],
  ['dataStart', MODES.data, 'Sending'], ['hopStart_btn', MODES.hop, 'Hopping'], ['sweepStart_btn', MODES.sweep, 'Sweeping']];
function renderRunning() {
  if (!S) return;
  for (const [id, mode, onText] of START_BTNS) {
    const b = $(id);
    if (!b.dataset.label) b.dataset.label = b.textContent;
    const on = S.rf.rfOn && S.rf.mode === mode;
    b.classList.toggle('running', on);
    b.textContent = on ? '● ' + onText : b.dataset.label;
  }
}
// Optimistic local update so the buttons react at once (the device's state broadcast follows).
function setLocal(o) { if (S) { Object.assign(S.rf, o); renderRunning(); } setRf(o); }

function renderPll() {
  const r = S.rf, p = S.pll;
  const ref = r.extRef ? r.extRefHz : 25e6;
  if (!p.ok) { $('pllChain').textContent = 'Cannot make this frequency: ' + p.err; $('pllMeas').innerHTML = ''; return; }
  $('pllChain').textContent =
    `REF ${(ref / 1e6).toFixed(3)} MHz ${r.refDoubler ? '→ ×2 ' : ''}→ ÷R ${r.rCounter} ${r.refDiv2 ? '→ ÷2 ' : ''}→ PFD ${(p.fPfd / 1e6).toFixed(4)} MHz\n` +
    `VCO ${(p.fVco / 1e6).toFixed(6)} MHz = (INT ${p.int} + FRAC ${p.frac} / MOD ${p.mod}) × PFD\n` +
    `OUT ${(p.fOut / 1e6).toFixed(6)} MHz = VCO ÷ ${p.div}        step = PFD / MOD / ${p.div} = ${fmtHz(p.step)}`;
  const tiles = [
    ['PFD', (p.fPfd / 1e6).toFixed(4) + ' MHz'], ['VCO', (p.fVco / 1e6).toFixed(3) + ' MHz'],
    ['N', (p.int + p.frac / p.mod).toFixed(6)], ['Output ÷', p.div], ['Prescaler', p.prescaler],
    ['Step', fmtHz(p.step)], ['Error', (p.fOut - r.freq).toFixed(1) + ' Hz'],
    ['Power', p.dbm + ' dBm'], ['Charge pump', p.cpMa.toFixed(2) + ' mA'], ['Mode', r.intN ? 'integer-N' : 'fractional-N']
  ];
  $('pllMeas').innerHTML = tiles.map(([a, b]) => `<div><b>${a}</b>${b}</div>`).join('');
  const desc = ['INT / FRAC', 'prescaler / phase / MOD', 'MUXOUT / R / charge pump / LD', 'band select / ABP',
    'divider / band clock / power / enable', 'LD pin mode'];
  $('regTable').innerHTML = p.regs.map((h, i) => `<tr><td>R${i}</td><td>${h}</td><td class="muted">${desc[i]}</td></tr>`).join('');
}

function toneInfo() {
  if (!S) return;
  const p = S.pll, d = dataSel, sh = num('shift'), baud = num('baud');
  let txt = '';
  if (d === 0 || d === 1) {
    const n = Math.round(sh / p.step);
    txt = `PLL step ${fmtHz(p.step)} → actual tone spacing ≈ ${fmtHz(n * p.step)}`;
    if (sh < 2 * p.step) txt += '  ⚠ spacing below 2 PLL steps: tones may merge — raise it or lower the PFD';
    const bw = d === 0 ? sh + baud : 3 * sh + baud;
    txt += `\nApprox. occupied bandwidth ${fmtHz(bw)} at ${baud} baud`;
  } else if (d === 2) txt = `OOK at ${baud} baud: main lobe about ${fmtHz(2 * baud)} wide`;
  else txt = 'Four amplitude levels: −4, −1, +2, +5 dBm (one R4 write per symbol)';
  $('toneInfo').textContent = txt;
}

function renderStatus() {
  const n = ST.net;
  $('netInfo').textContent = n.state === 'sta' ? `Wi-Fi ${n.staSsid} · ${n.staIp} · ${n.host}` : `Hotspot ${n.apSsid}`;
  $('lockPill').textContent = ST.locked ? 'locked' : 'no lock';
  $('lockPill').className = 'pill ' + (ST.locked ? 'ok' : 'bad');
  $('rfPill').textContent = (S && !S.rf.rfOn) ? 'RF off' : (ST.rfLive ? 'RF on · ' : 'keyed off · ') + ST.mode;
  $('rfPill').className = 'pill ' + (ST.rfLive ? 'ok' : 'bad');
  if (S && S.rf.mode >= 3) {          // hopping / sweep: show the live frequency instead
    $('freqDisp').textContent = fmtF(ST.curF);
    $('freqSub').textContent = `${ST.mode}: live output frequency · carrier setting ${fmtF(S.rf.freq)} · step ${fmtHz(S.pll.step)}`;
  }
  qsa('#hopSeq span').forEach(s => s.classList.toggle('now', Math.abs(+s.dataset.f - ST.curF) < 1));
  $('muxInfo').textContent = `LD pin: ${ST.locked ? 'high (locked)' : 'low'} · MUX pin: ${ST.mux ? 'high' : 'low'}` +
    (ST.muxHz > 1 ? ` · MUX pulses ${fmtHz(ST.muxHz)}` : '');
  $('ltRun').disabled = ST.lockBusy;
  $('ltRun').textContent = ST.lockBusy ? 'Measuring…' : 'Measure';
  const t = ST.lockTest;
  if (t) $('ltResult').innerHTML = [
    ['Runs', t.runs], ['Lost lock', t.dropped], ['Fastest', t.minUs + ' µs'], ['Average', t.avgUs + ' µs'], ['Slowest', t.maxUs + ' µs'],
    ['Step', fmtHz(Math.abs(t.f2 - t.f1))]
  ].map(([a, b]) => `<div><b>${a}</b>${b}</div>`).join('') +
    (t.dropped === 0 ? '<div><b>Note</b>LD never dropped: step too small to lose lock</div>' : '');
  $('netDetail').innerHTML = [`Mode: ${n.state}`, n.staSsid ? `Wi-Fi: ${n.staSsid} ${n.staIp || ''} ${n.rssi ? n.rssi + ' dBm' : ''}` : '',
    `Hotspot: ${n.apSsid} (${n.apIp})`, `mDNS: http://${n.host}`, n.error ? `Last error: ${n.error}` : ''].filter(Boolean).join('<br>');
  $('sysInfo').textContent = `Uptime ${Math.floor(ST.up / 60)} min · free heap ${(ST.heap / 1024).toFixed(0)} kB · symbols sent ${ST.symbols}`;
  portalLogic(n);
}

// ---------------------------------------------------------------- carrier controls
function tuneTo(f) { if (f >= 35e6 && f <= 4.4e9) setRf({ freq: f }); }
$('fSet').onclick = () => tuneTo(num('fIn') * num('fUnit'));
$('fIn').onkeydown = e => { if (e.key === 'Enter') $('fSet').click(); };
const stepHz = () => $('fStep').value === 'pll' ? S.pll.step : +$('fStep').value;
$('fUp').onclick = () => S && tuneTo(S.rf.freq + stepHz());
$('fDown').onclick = () => S && tuneTo(S.rf.freq - stepHz());
$('freqDisp').addEventListener('wheel', e => { e.preventDefault(); if (S) tuneTo(S.rf.freq + (e.deltaY < 0 ? 1 : -1) * stepHz()); }, { passive: false });
qsa('#powerSeg button').forEach(b => b.onclick = () => setRf({ power: +b.dataset.p }));
$('rfBtn').onclick = () => S && setLocal({ rfOn: !S.rf.rfOn });
qsa('.stopBtn').forEach(b => b.onclick = () => setLocal({ rfOn: false }));   // Stop = no output
$('carrierBtn').onclick = () => setLocal({ mode: MODES.carrier, rfOn: true });

// ---------------------------------------------------------------- mode controls
$('morseStart').onclick = () => setLocal({ mode: MODES.morse, morseText: $('morseText').value.toUpperCase(), wpm: num('wpm'), morseGap: num('morseGap'), rfOn: true });
// Editing the text silences a running beacon (RF off, sent once per edit); Enter starts it
// again with the new text. The firmware restarts the sequence at the first character on
// every start.
$('morseText').addEventListener('input', () => {
  if (S && S.rf.mode === MODES.morse && S.rf.rfOn) setLocal({ rfOn: false });
});
$('morseText').addEventListener('keydown', e => {
  if (e.key === 'Enter') { e.preventDefault(); $('morseStart').click(); }
});
const DATA_DEFAULT = 'HELLO FROM ADF LAB';
const startData = () => setLocal({ mode: MODES.data, dataMod: dataSel, dataText: $('dataText').value, baud: num('baud'),
  shift: num('shift'), frameGap: num('frameGap'), gapOff: $('gapOff').checked, rfOn: true });
// Choosing a modulation sets the payload to "<type> HELLO FROM ADF LAB"; it restarts sending
// only if data was being sent (a start always begins a fresh frame)
qsa('#dataSeg button').forEach(b => b.onclick = () => {
  dataSel = +b.dataset.m;
  qsa('#dataSeg button').forEach(x => x.classList.toggle('active', x === b));
  $('dataText').value = `${b.textContent} ${DATA_DEFAULT}`;
  toneInfo();
  // sending data: restart with the new modulation; stopped (or another mode on air): only
  // store the choice, so it stays stopped
  if (S && S.rf.mode === MODES.data && S.rf.rfOn) startData();
  else setLocal({ dataMod: dataSel, dataText: $('dataText').value });
});
['shift', 'baud'].forEach(id => $(id).oninput = toneInfo);
$('dataStart').onclick = startData;
// Typing in the payload stops sending; Enter starts again from the beginning of a frame
$('dataText').addEventListener('input', () => {
  if (S && S.rf.mode === MODES.data && S.rf.rfOn) setLocal({ rfOn: false });
});
$('dataText').addEventListener('keydown', e => {
  if (e.key === 'Enter') { e.preventDefault(); startData(); }
});
// ---------------------------------------------------------------- hopping and sweep bands
// One frequency drives every mode: hop channels and the sweep are centred on the carrier.
// The firmware keeps that true; these helpers just show the band while the fields are edited.
const MHZ = v => (v / 1e6).toFixed(3);
function hopBand() {
  const c = num('hopCentre') * 1e6, sp = num('hopSpacing') * 1e3, n = Math.max(2, Math.min(64, Math.round(num('hopChannels')) || 2));
  const first = c - Math.floor(n / 2) * sp, last = first + (n - 1) * sp;
  $('hopBand').textContent = `Channels ${MHZ(first)} … ${MHZ(last)} MHz · the carrier is channel ${Math.floor(n / 2) + 1} of ${n}`;
}
['hopCentre', 'hopSpacing', 'hopChannels'].forEach(id => $(id).addEventListener('input', hopBand));
function sweepInfo() {
  const a = num('sweepStart') * 1e6, b = num('sweepStop') * 1e6, n = num('sweepSteps'), t = num('sweepStepMs');
  const step = n > 1 ? Math.abs(b - a) / (n - 1) : 0;
  const dir = $('sweepTriangle').checked ? 'Up and down' : a <= b ? 'Upwards' : 'Downwards';
  const per = (n * t / 1000) * ($('sweepTriangle').checked ? 2 : 1);
  $('sweepInfo').textContent = `${dir}${$('sweepLog').checked ? ', logarithmic' : ''} · ${$('sweepLog').checked ? 'average ' : ''}step ${fmtHz(step)} · ${per.toFixed(2)} s per sweep`;
}
// centre/span and start/stop are two views of the same band: editing one updates the other
const fix6 = v => +v.toFixed(6);
function fromCentreSpan() {
  const c = num('sweepCentre'), w = num('sweepSpan');
  $('sweepStart').value = fix6(c - w / 2); $('sweepStop').value = fix6(c + w / 2); sweepInfo();
}
function fromStartStop() {
  const a = num('sweepStart'), b = num('sweepStop');
  $('sweepCentre').value = fix6((a + b) / 2); $('sweepSpan').value = fix6(b - a); sweepInfo();
}
['sweepCentre', 'sweepSpan'].forEach(id => $(id).addEventListener('input', fromCentreSpan));
['sweepStart', 'sweepStop'].forEach(id => $(id).addEventListener('input', fromStartStop));
['sweepSteps', 'sweepStepMs', 'sweepTriangle', 'sweepLog'].forEach(id => $(id).addEventListener('input', sweepInfo));
['ltF1', 'ltF2'].forEach(id => $(id).addEventListener('input', () => { $(id).dataset.touched = '1'; }));

$('hopStart_btn').onclick = () => setLocal({ mode: MODES.hop, freq: num('hopCentre') * 1e6, hopSpacing: num('hopSpacing') * 1e3,
  hopChannels: num('hopChannels'), hopDwell: num('hopDwell'), hopSeed: num('hopSeed'), rfOn: true });
$('sweepStart_btn').onclick = () => setLocal({ mode: MODES.sweep, freq: num('sweepCentre') * 1e6,
  sweepStart: num('sweepStart') * 1e6, sweepStop: num('sweepStop') * 1e6,
  sweepSteps: num('sweepSteps'), sweepStepMs: num('sweepStepMs'), sweepTriangle: $('sweepTriangle').checked, sweepLog: $('sweepLog').checked, rfOn: true });

// ---------------------------------------------------------------- PLL lab
$('pllApply').onclick = () => setRf({
  extRef: $('refSel').value === '1', extRefHz: num('extRefHz') * 1e6, refDoubler: $('refDoubler').checked, refDiv2: $('refDiv2').checked,
  rCounter: num('rCounter'), mod: num('mod'), chargePump: num('chargePump'), muxout: num('muxout'),
  intN: $('intN').checked, lowSpur: $('lowSpur').checked, mtld: $('mtld').checked, fastBand: $('fastBand').checked
});
$('ltRun').onclick = () => send({ cmd: 'locktest', f1: num('ltF1') * 1e6, f2: num('ltF2') * 1e6, runs: num('ltRuns') });

// ---------------------------------------------------------------- hotspot portal & Wi-Fi setup
function showPortal(panel) {
  $('portal').classList.remove('hidden');
  $('portalChoice').classList.toggle('hidden', panel !== 'choice');
  $('wifiPanel').classList.toggle('hidden', panel !== 'wifi');
  if (panel === 'wifi') scan();
}
function hidePortal() { $('portal').classList.add('hidden'); }
let wifiWatch = false;
function portalLogic(n) {
  if (n.state === 'ap' && !portalDismissed && !wifiWatch && $('portal').classList.contains('hidden')) showPortal('choice');
  if (!wifiWatch) return;
  const m = $('wifiMsg');
  if (n.state === 'trying') { m.className = 'msg'; m.textContent = `Connecting to ${n.trying}…`; }
  else if (n.state === 'joined' || (n.state === 'sta' && n.staIp)) {
    m.className = 'msg ok';
    m.innerHTML = `Connected to <b>${n.staSsid}</b>.<br>ADF Lab's address on your network is
      <a href="http://${n.staIp}/">http://${n.staIp}</a> (or <a href="http://${n.host}/">http://${n.host}</a>).<br>
      The hotspot closes in about 30 s: switch this device back to your Wi-Fi, then open that address.`;
  } else if (n.state === 'ap' && n.error) { m.className = 'msg bad'; m.textContent = n.error; wifiWatch = false; }
}
async function scan() {
  $('netList').innerHTML = '<li class="muted">Scanning…</li>';
  try {
    let r = await (await fetch('/api/scan?start=1')).json();
    for (let i = 0; i < 20 && r.busy; i++) { await new Promise(s => setTimeout(s, 800)); r = await (await fetch('/api/scan')).json(); }
    const nets = r.nets.sort((a, b) => b.rssi - a.rssi);
    $('netList').innerHTML = nets.length ? nets.map(x => {
      const bars = x.rssi > -55 ? '▂▄▆█' : x.rssi > -67 ? '▂▄▆' : x.rssi > -78 ? '▂▄' : '▂';
      return `<li data-ssid="${encodeURIComponent(x.ssid)}"><span>${x.ssid.replace(/</g, '&lt;')}</span><span class="muted">${x.lock ? '🔒 ' : ''}${bars}</span></li>`;
    }).join('') : '<li class="muted">No networks found</li>';
    qsa('#netList li[data-ssid]').forEach(li => li.onclick = () => { $('wSsid').value = decodeURIComponent(li.dataset.ssid); $('wPass').focus(); });
  } catch (e) { $('netList').innerHTML = '<li class="muted">Scan failed - try again</li>'; }
}
$('btnStayAp').onclick = () => { portalDismissed = true; sessionStorage.setItem('portalDismissed', '1'); hidePortal(); };
$('btnJoinWifi').onclick = () => showPortal('wifi');
$('btnWifiBack').onclick = () => { if (ST && ST.net.state === 'ap') showPortal('choice'); else hidePortal(); };
$('btnRescan').onclick = scan;
$('wShow').onchange = () => $('wPass').type = $('wShow').checked ? 'text' : 'password';
$('btnConnect').onclick = async () => {
  const ssid = $('wSsid').value.trim();
  if (!ssid) return;
  const body = new URLSearchParams({ ssid, pass: $('wPass').value });
  $('wifiMsg').className = 'msg'; $('wifiMsg').textContent = `Connecting to ${ssid}…`;
  wifiWatch = true;
  try { await fetch('/api/connect', { method: 'POST', body }); } catch (e) { }
  // The WebSocket may drop briefly while the hotspot changes channel - also poll over HTTP
  const poll = setInterval(async () => {
    if (!wifiWatch) return clearInterval(poll);
    try { const n = await (await fetch('/api/net')).json(); portalLogic(n); if (n.state !== 'trying') clearInterval(poll); } catch (e) { }
  }, 1500);
};

$('btnChangeWifi').onclick = () => showPortal('wifi');
$('btnHotspot').onclick = () => fetch('/api/hotspot', { method: 'POST' });
$('btnForget').onclick = () => confirm('Forget the saved Wi-Fi network and restart into hotspot mode?') && fetch('/api/forget', { method: 'POST' });

// ---------------------------------------------------------------- OTA
// The button shows the upload's progress and ignores clicks until it is over: amber while
// sending/writing, green when the device accepted the image (it then reboots; the button is
// released when the WebSocket reconnects), red on failure.
let otaBusy = false;
function otaState(cls, text, busy) {
  otaBusy = busy;
  const b = $('otaBtn');
  b.classList.remove('busy', 'running', 'failed');
  if (cls) b.classList.add(cls);
  b.textContent = text;
  b.disabled = busy;
  $('otaFile').disabled = busy;
}
$('otaBtn').onclick = () => {
  if (otaBusy) return;
  const f = $('otaFile').files[0];
  if (!f) { $('otaMsg').className = 'msg bad'; $('otaMsg').textContent = 'Choose a .bin file first'; return; }
  const fd = new FormData(); fd.append('firmware', f, f.name);
  const x = new XMLHttpRequest();
  $('otaMsg').className = 'msg'; $('otaMsg').textContent = '';
  $('otaBar').style.width = '0';
  otaState('busy', 'Uploading… 0 %', true);
  x.upload.onprogress = e => {
    const pc = e.total ? e.loaded / e.total * 100 : 0;
    $('otaBar').style.width = pc + '%';
    otaState('busy', pc < 100 ? `Uploading… ${pc.toFixed(0)} %` : 'Writing flash…', true);
  };
  const fail = msg => {
    $('otaMsg').className = 'msg bad'; $('otaMsg').textContent = msg;
    otaState('failed', 'Upload failed: try again', false);
  };
  x.onload = () => {
    if (x.status === 200 && /OK/.test(x.responseText)) {
      $('otaMsg').className = 'msg ok'; $('otaMsg').textContent = x.responseText;
      otaState('running', '✓ Updated: rebooting…', true);
      otaRebooting = true;
    } else fail(x.responseText || `HTTP ${x.status}`);
  };
  x.onerror = () => fail('Upload failed (connection lost)');
  x.open('POST', '/update'); x.send(fd);
};
let otaRebooting = false;

connect();
