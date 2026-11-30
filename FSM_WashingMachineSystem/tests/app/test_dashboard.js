// Dashboard tests: the real page (web/dashboard.html) in headless Chromium,
// against a mock controller that answers /api/* like the firmware does.
// Usage (from the sketch folder): node tests/app/test_dashboard.js
// Needs Node.js and Playwright with Chromium (npm i playwright; npx playwright install chromium).
const http = require('http');
const fs = require('fs');
const path = require('path');
const { chromium } = require('playwright');

// The page as the firmware serves it: web/dashboard.html with the Spanish texts
// from web/es.json inserted (tools/build_dashboard.py does the same).
const ES = Object.fromEntries(Object.entries(JSON.parse(fs.readFileSync(path.join(__dirname, '..', '..', 'web', 'es.json'), 'utf8'))).filter(([k]) => !k.startsWith('_')));  // '_comment' is a note
const PAGE = fs.readFileSync(path.join(__dirname, '..', '..', 'web', 'dashboard.html'), 'utf8')
  .replace('/*ES-DICTIONARY*/{}', JSON.stringify(ES).replace(/<\//g, '<\\/'));

// ── mock controller ──
function baseStatus() {
  return {
    fw: '3.1.0', lang: 'en', state: 0, stateName: 'Ready', title: 'READY', message: 'Press START', tank: 'medium', wash: false,
    tapLpm: 0, drainLpm: 0, stepElapsedS: 0, drain2LeftS: 0, stuck: false, tankAgeH: 5, tankMaxAgeH: 48,
    allowRemoteStart: true, alerts: true, manualWash: false, manualWashLeftS: 0, manualWashMaxMin: 10, manualWashResult: '',
    cycle: { tap: 0, reused: 0, saved: 0 }, month: { key: 202610, tap: 10, reused: 20, saved: 30, cycles: 2 },
    total: { tap: 10, reused: 20, saved: 30, cycles: 2 }, prevMonth: { key: 0, tap: 0, reused: 0, saved: 0, cycles: 0 },
    last: { valid: true, agoS: 3600, durationS: 3000, tap: 5, reused: 10, saved: 15, completed: true },
    history: { source: 'Loaded from the controller', hasData: true }, fill: { litres: 0, complete: false, minLitres: 3 },
    sensors: { tapPulses: 0, drainPulses: 0, tapFlowing: false, drainFlowing: false, flowOnLpm: 1 },
    wifi: { rssi: -60, ip: '192.168.1.50' }, time: '2026-10-30 10:00', uptimeS: 600, outputs: 3, typicalS: [0, 0, 0],
    interrupted: { active: false, step: 0, epoch: 0, noSave: false, resume: false, resumeLeftS: 0 }, boot: 'Switched on or power cut', updatesAllowed: true,
    defaultPasswords: false, tankFault: false, screen: true, loop: { maxMs: 12, lastMinMaxMs: 8 },
    heap: { free: 180000, min: 150000 }, alert: { seq: 0, ok: false, code: 0 }, role: 'admin',
  };
}
let status = baseStatus();
let onStart = () => {};        // what the mock does when /api/start arrives
let lastStartBody = null;      // form body of the last /api/start
let onTestAlert = () => {};
let settings = { language: 'en', buzzerOn: false, minFillLitres: 3, saveMinLpm: 0.5, flowOnLpm: 1, washPeriodS: 10, washOpenS: 2,
    drain2Min: 20, edgeS: 4, pumpStartS: 3, stepAlertMin: 90, tankMaxAgeH: 48, manualWashMaxMin: 10, allowRemoteStart: true,
    ntfyServer: 'https://ntfy.hostux.net', ntfyTopic: 'x', screenFont: 0, screenFontCount: 4, timeZone: '<-05>5' };
let lastSettingsPost = null;
let resumeCalls = 0, dismissCalls = 0;
let signedIn = true, lastLoginBody = null, logoutBodies = [];   // sign-in (3.11)
// Connection faults (3.16): 'ok', 'hang' (never answers) or 'drop' (closes the connection).
let statusMode = 'ok', stopMode = 'ok', settingsPostMode = 'ok', statusCalls = 0, stopCalls = 0;
function resetFaults() { statusMode = stopMode = settingsPostMode = 'ok'; statusCalls = stopCalls = 0; }
const server = http.createServer((req, res) => {
  const json = (code, obj) => { res.writeHead(code, { 'Content-Type': 'application/json' }); res.end(JSON.stringify(obj)); };
  if (req.url === '/' ) { res.writeHead(200, { 'Content-Type': 'text/html' }); return res.end(PAGE); }
  if (req.url === '/api/login') {
    let body = ''; req.on('data', c => body += c);
    return req.on('end', () => { lastLoginBody = new URLSearchParams(body);
      if (lastLoginBody.get('user') === 'admin' && lastLoginBody.get('password') === 'right-pass') { signedIn = true; return json(200, { ok: true, role: 'admin' }); }
      json(401, { error: 'Wrong user name or password.' }); });
  }
  if (req.url === '/api/logout') {
    let body = ''; req.on('data', c => body += c);
    return req.on('end', () => { const b = new URLSearchParams(body); logoutBodies.push(b); if (b.get('all') !== '1') signedIn = false; json(200, { ok: true }); });
  }
  if (req.url.startsWith('/api/') && !signedIn) return json(401, { error: 'Sign in to continue.' });
  if (req.url === '/api/status') {
    statusCalls++;
    if (statusMode === 'drop') return req.socket.destroy();
    if (statusMode === 'hang') return;
    return json(200, status);
  }
  if (req.url === '/api/events') return json(200, []);
  if (req.url === '/api/settings' && req.method === 'POST' && settingsPostMode === 'drop') return req.socket.destroy();
  if (req.url === '/api/settings' && req.method === 'POST') {
    let body = ''; req.on('data', c => body += c);
    return req.on('end', () => { lastSettingsPost = new URLSearchParams(body);
      const l = lastSettingsPost.get('language'); if (l) { settings.language = l; status.lang = l; } json(200, settings); });
  }
  if (req.url === '/api/settings') return json(200, settings);
  if (req.url === '/api/history') return json(200, {});
  if (req.url === '/api/start') {
    let body = ''; req.on('data', c => body += c);
    return req.on('end', () => { lastStartBody = new URLSearchParams(body); onStart(); json(200, { ok: true }); });
  }
  if (req.url === '/api/test-alert') { onTestAlert(); return json(200, { ok: true }); }
  if (req.url === '/api/stop') { stopCalls++; if (stopMode === 'hang') return; return json(200, { ok: true }); }
  if (req.url === '/api/interrupted/resume') {
    resumeCalls++;
    if (!status.interrupted.resume) return json(409, { error: 'The cycle can no longer be resumed.' });
    status.interrupted = { active: false, step: 0, epoch: 0, noSave: false, resume: false, resumeLeftS: 0 };
    status.state = 2; status.stateName = 'Fill1'; return json(200, { ok: true });
  }
  if (req.url === '/api/interrupted/dismiss') {
    dismissCalls++; status.interrupted = { active: false, step: 0, epoch: 0, noSave: false, resume: false, resumeLeftS: 0 };
    return json(200, { ok: true });
  }
  json(404, { error: 'Not found.' });
});

// ── test runner ──
let passes = 0, failures = 0;
function check(cond, msg) { if (cond) passes++; else { failures++; console.log('  FAIL: ' + msg); } }
const toastText = (page) => page.locator('#toast').innerText();
// Advances the page's fake clock in 250 ms steps and lets real network replies arrive in between.
async function tick(page, ms) {
  for (let t = 0; t < ms; t += 250) { await page.clock.runFor(250); await new Promise(r => setTimeout(r, 15)); }
}

async function fresh(browser, base, ctxOpts) {
  const ctx = await browser.newContext(ctxOpts || {});
  const page = await ctx.newPage();
  await page.clock.install();
  await page.goto(base);
  await tick(page, 2500);
  return { ctx, page };
}

(async () => {
  await new Promise(r => server.listen(0, '127.0.0.1', r));
  const base = 'http://127.0.0.1:' + server.address().port + '/';
  const browser = await chromium.launch();

  // A1 Start is reported only after the controller's status shows the cycle running.
  {
    status = baseStatus(); onStart = () => {};
    const { ctx, page } = await fresh(browser, base);
    lastStartBody = null;
    await page.click('#btnStart'); await page.click('#dlgOk');
    await tick(page, 1500);
    check(lastStartBody && lastStartBody.get('mode') === '0', 'A1 the default mode did not send mode=0 (3.18.1)');
    check((await page.innerText('#btnStart')).includes('Starting'), 'A1 Start does not show Starting… while pending');
    check(!(await toastText(page)).includes('Cycle started'), 'A1 "Cycle started" shown before the controller confirmed');
    status.state = 1; status.stateName = 'Starting';
    await tick(page, 4500);
    check((await toastText(page)).includes('Cycle started'), 'A1 "Cycle started" not shown after the controller confirmed');
    await ctx.close();
  }
  // A2 A start the controller never confirms gives a clear error after 10 s and re-enables Start.
  {
    status = baseStatus(); onStart = () => {};
    const { ctx, page } = await fresh(browser, base);
    await page.click('#btnStart'); await page.click('#dlgOk');
    await tick(page, 12000);
    const t = await toastText(page);
    check(t.includes('has not confirmed the start'), 'A2 no error after an unconfirmed start: "' + t + '"');
    check((await page.getAttribute('#btnStart', 'aria-disabled')) === 'false', 'A2 Start still disabled after the timeout');
    check((await page.innerText('#btnStart')).includes('Start cycle'), 'A2 Start label not back to Start cycle after the timeout');
    check(!(await page.isDisabled('#modeOnly')), 'A2 mode control still locked after the timeout');
    await ctx.close();
  }
  // A3 Float-switch disagreement is shown on the Overview and the Service tab.
  {
    status = baseStatus(); status.tank = 'high'; status.tankFault = true;
    const { ctx, page } = await fresh(browser, base);
    check((await page.innerText('#tankLevel')).includes('Check float switches'), 'A3 tank panel does not ask to check the floats');
    check((await page.innerText('#readyText')).includes('level switches disagree'), 'A3 ready text does not explain the fault');
    check((await page.innerText('#lvLow')) === 'Dry' && (await page.innerText('#lvHigh')) === 'Wet', 'A3 Service tab shows wrong switch states');
    await ctx.close();
  }
  // A4 A failed test alert is reported as failed, with the reason.
  {
    status = baseStatus(); onTestAlert = () => setTimeout(() => { status.alert = { seq: 1, ok: false, code: -100 }; }, 0);
    const { ctx, page } = await fresh(browser, base);
    await page.click('#tab-settings'); await tick(page, 500);
    await page.click('#btnTest'); await tick(page, 500);
    { const t0 = await toastText(page); check(t0.includes('Waiting for the alert server'), 'A4 test alert claimed as sent before delivery: "' + t0 + '"'); }
    await tick(page, 4500);
    const t = await toastText(page);
    check(t.includes('Test alert failed') && t.includes('no Wi-Fi'), 'A4 failure not reported: "' + t + '"');
    await ctx.close();
  }
  // A5 A delivered test alert is reported as delivered.
  {
    status = baseStatus(); onTestAlert = () => setTimeout(() => { status.alert = { seq: 1, ok: true, code: 200 }; }, 0);
    const { ctx, page } = await fresh(browser, base);
    await page.click('#tab-settings'); await tick(page, 500);
    await page.click('#btnTest'); await tick(page, 2500);   // success messages fade after 4 s
    check((await toastText(page)).includes('Test alert delivered'), 'A5 delivery not reported');
    await ctx.close();
  }
  // A6 Service tab shows loop time, memory, screen and last alert.
  {
    status = baseStatus(); status.screen = false; status.loop = { maxMs: 2345, lastMinMaxMs: 40 };
    const { ctx, page } = await fresh(browser, base);
    check((await page.innerText('#dLoop')).startsWith('2345 ms'), 'A6 loop time missing');
    check((await page.innerText('#dScreen')).startsWith('Not found'), 'A6 missing screen not shown');
    check((await page.innerText('#dHeap')).includes('KB free'), 'A6 memory missing');
    await ctx.close();
  }

  // A8 Spanish (the factory default): the page follows the controller's language,
  // and no English text is left on any tab.
  {
    status = baseStatus(); status.lang = 'es'; settings.language = 'es';
    const { ctx, page } = await fresh(browser, base);
    check((await page.innerText('#headline')) === 'Listo para el próximo lavado', 'A8 headline not in Spanish');
    check((await page.innerText('#tab-settings')).trim() === 'Configuración', 'A8 Settings tab not in Spanish');
    check((await page.getAttribute('html', 'lang')) === 'es', 'A8 page language not set to es');
    const english = Object.keys(ES).filter(k => ES[k] !== k && !k.includes('{'));
    for (const tab of ['overview', 'water', 'service', 'settings']) {
      await page.click('#tab-' + tab); await tick(page, 600);
      const left = await page.evaluate(keys => {
        const set = new Set(keys), found = [];
        const view = document.getElementById('view-' + document.querySelector('[aria-selected=true]').id.replace('tab-', ''));
        for (const root of [view, document.querySelector('header')]) {
          const w = document.createTreeWalker(root, NodeFilter.SHOW_TEXT); let n;
          while ((n = w.nextNode())) { const v = n.nodeValue.trim(); if (v && set.has(v) && n.parentElement.offsetParent !== null) found.push(v); }
        }
        return found;
      }, english);
      check(left.length === 0, 'A8 English text left on the ' + tab + ' tab: ' + left.join(' | '));
    }
    await ctx.close();
  }
  // A9 Choosing English in Settings sends language=en and switches the page.
  {
    status = baseStatus(); status.lang = 'es'; settings.language = 'es'; lastSettingsPost = null;
    const { ctx, page } = await fresh(browser, base);
    await page.click('#tab-settings'); await tick(page, 500);
    await page.selectOption('#f-language', 'en');
    await page.click('#btnSave'); await tick(page, 1000);
    check(lastSettingsPost && lastSettingsPost.get('language') === 'en', 'A9 language not sent with the settings');
    { const tx = (await page.innerText('#tab-settings')).trim(); check(tx === 'Settings', 'A9 page did not switch to English: ' + tx); }
    await ctx.close();
    settings.language = 'en';
  }

  // A10 Viewer user: only Overview and Water use (3.5); from 3.15 with every Overview control, still no history restore.
  {
    status = baseStatus(); status.role = 'viewer';
    const { ctx, page } = await fresh(browser, base);
    check(!(await page.isVisible('#tab-service')) && !(await page.isVisible('#tab-settings')), 'A10 viewer sees the Service or Settings tab');
    check(await page.isVisible('#tab-overview') && await page.isVisible('#tab-water'), 'A10 viewer cannot see Overview and Water use');
    for (const id of ['#btnStart', '#modeCtl', '#btnStop', '#btnWash'])
      check(await page.isVisible(id), 'A10 viewer does not see ' + id + ' on Overview (3.15)');
    lastStartBody = null; onStart = () => {};             // the viewer can choose the mode and start (3.18.1)
    await page.click('label[for=modeAll]'); await page.click('#btnStart'); await page.click('#dlgOk'); await tick(page, 500);
    check(lastStartBody && lastStartBody.get('mode') === '2', 'A10 viewer could not start Reuse all');
    await tick(page, 11000);                              // the pending start times out
    check(await page.isVisible('#viewNote'), 'A10 viewer note not shown');
    await page.click('#tab-water'); await tick(page, 300);
    check(!(await page.isVisible('#btnUpload')), 'A10 viewer sees the history restore');
    await page.click('#tab-overview'); await tick(page, 300);
    await page.click('#tab-water'); await tick(page, 300);
    check(await page.isVisible('#view-water') && await page.isVisible('#btnDownload'), 'A10 Water use tab or history download missing');
    await page.focus('#tab-water'); await page.keyboard.press('ArrowRight'); await tick(page, 300);
    check(await page.isVisible('#view-overview') && !(await page.isVisible('#view-service')), 'A10 arrow keys reach a hidden tab');
    await ctx.close();
  }
  // A11 An admin who had the Settings tab open loses it if the same page signs in as viewer.
  {
    status = baseStatus();
    const { ctx, page } = await fresh(browser, base);
    await page.click('#tab-settings'); await tick(page, 500);
    check(await page.isVisible('#f-viewerOn') && await page.isVisible('#f-viewerPassword'), 'A11 viewer fields missing in Settings');
    status.role = 'viewer'; await tick(page, 2500);
    check(await page.isVisible('#view-overview') && !(await page.isVisible('#view-settings')), 'A11 Settings still shown to the viewer');
    status.role = 'admin'; await tick(page, 2500);
    check(await page.isVisible('#tab-settings') && await page.isVisible('#btnStart') && await page.isVisible('#modeCtl'), 'A11 admin controls not back');
    await ctx.close();
  }
  // A12 Turning the viewer on needs a password; the form sends viewerOn and the password.
  {
    status = baseStatus(); settings.viewerOn = false; lastSettingsPost = null;
    const { ctx, page } = await fresh(browser, base);
    await page.click('#tab-settings'); await tick(page, 500);
    await page.check('#f-viewerOn'); await page.click('#btnSave'); await tick(page, 500);
    check(lastSettingsPost === null && (await page.isVisible('#e-viewerPassword')), 'A12 viewer turned on without a password');
    await page.fill('#f-viewerPassword', 'family-view-1'); await page.click('#btnSave'); await tick(page, 1000);
    check(lastSettingsPost && lastSettingsPost.get('viewerOn') === '1' && lastSettingsPost.get('viewerPassword') === 'family-view-1',
      'A12 viewer settings not sent');
    await ctx.close();
  }

  // A13 One mode control and one Start (3.18.1, replaces the three buttons of 3.7/3.18): 3 radios in a
  // fieldset, Reuse and save by default; each mode has its own confirmation and sends mode=0/1/2;
  // while pending Start says Starting… and is disabled and the mode is locked. A Reuse only cycle
  // shows its note and names step 4 "Final drain".
  {
    status = baseStatus(); onStart = () => {}; lastStartBody = null;
    const { ctx, page } = await fresh(browser, base);
    check((await page.innerText('#modeCtl legend')).includes('Cycle mode'), 'A13 no "Cycle mode" legend');
    check((await page.$$('#modeCtl input[type=radio][name=cycleMode]')).length === 3, 'A13 the mode control does not have 3 radios');
    check(await page.isChecked('#modeSave'), 'A13 Reuse and save not selected by default');
    check((await page.innerText('#btnStart')).includes('Start cycle'), 'A13 Start not labelled Start cycle');
    check(!(await page.isVisible('#btnReuse')) && !(await page.isVisible('#btnReuseAll')), 'A13 the old start buttons are still there');
    const modes = [['modeSave', 'Reuse and save?', 'the rinse water goes to the tank'],
                   ['modeOnly', 'Reuse only, without saving?', 'to the drain, not to the tank'],
                   ['modeAll', 'Reuse all, using up the tank?', 'tank water for the wash and the rinse']];
    for (let m = 0; m < 3; m++) {
      const [id, title, says] = modes[m];
      await page.click('label[for=' + id + ']'); await tick(page, 250);
      check(await page.isChecked('#' + id), 'A13 ' + id + ' not selected after a tap');
      await page.click('#btnStart');
      check((await page.innerText('#dlgTitle')) === title, 'A13 ' + id + ': dialog title "' + (await page.innerText('#dlgTitle')) + '"');
      check((await page.innerText('#dlgBody')).includes(says), 'A13 ' + id + ': dialog text does not say "' + says + '"');
      await page.click('#dlgOk'); await tick(page, 500);
      check(lastStartBody && lastStartBody.get('mode') === String(m), 'A13 ' + id + ' did not send mode=' + m);
      check((await page.innerText('#btnStart')).includes('Starting') && (await page.getAttribute('#btnStart', 'aria-disabled')) === 'true',
        'A13 ' + id + ': Start not Starting… and disabled while pending');
      check(await page.isDisabled('#modeSave') && await page.isDisabled('#modeAll'), 'A13 ' + id + ': mode control not locked while pending');
      status.state = 1; status.stateName = 'Starting'; status.cycle = { tap: 0, reused: 0, saved: 0, noSave: m > 0, mode: m };
      await tick(page, 2500);                             // the controller confirms
      status = baseStatus(); await tick(page, 2500);      // and is Ready again
    }
    status = baseStatus(); status.state = 5; status.stateName = 'Drain2'; status.title = 'DRAIN 4 OF 4';
    status.message = 'Not saving|To the drain'; status.cycle = { tap: 30, reused: 20, saved: 0, noSave: true };
    await tick(page, 2500);
    check(await page.isVisible('#noSaveNote'), 'A13 Reuse only note not shown during the cycle');
    check((await page.innerText('#stepText')).includes('Final drain'), 'A13 step 4 not named Final drain in a Reuse only cycle');
    check(await page.isChecked('#modeOnly'), 'A13 an older status with only noSave does not show Reuse only');
    await ctx.close();
    status = baseStatus();
  }

  // A14 Resume after a power cut (3.10): the popup appears once, names the step and the mode,
  // Resume sends /api/interrupted/resume; Not now keeps the panel's Resume button; Don't resume
  // dismisses; a viewer or Start from the dashboard off gets no popup and no Resume button.
  {
    const intr = () => ({ active: true, step: 3, epoch: 1793000000, noSave: true, resume: true, resumeLeftS: 1500 });
    status = baseStatus(); status.interrupted = intr(); resumeCalls = 0; dismissCalls = 0;
    let { ctx, page } = await fresh(browser, base);
    check(await page.isVisible('#resumeDlg'), 'A14 no Resume popup after a power cut');
    const body = await page.innerText('#resumeBody');
    check(body.includes('step 3 of 4') && body.includes('Reuse only') && body.includes('25 more min'),
      'A14 popup does not name the step, the mode and the time left: ' + body);
    await page.click('#resumeLater'); await tick(page, 2500);
    check(!(await page.isVisible('#resumeDlg')), 'A14 popup shown again after Not now');
    check(await page.isVisible('#btnIntrResume'), 'A14 panel has no Resume button after Not now');
    await page.click('#btnIntrResume'); await tick(page, 500);
    check(resumeCalls === 1, 'A14 Resume did not call /api/interrupted/resume');
    check((await toastText(page)).includes('Cycle resumed') && !(await page.isVisible('#intrPanel')), 'A14 no confirmation, or the panel stayed');
    await ctx.close();

    status = baseStatus(); status.interrupted = intr();
    ({ ctx, page } = await fresh(browser, base));
    await page.click('#resumeYes'); await tick(page, 500);
    check(resumeCalls === 2 && !(await page.isVisible('#resumeDlg')), 'A14 Resume in the popup did not resume');
    await ctx.close();

    status = baseStatus(); status.interrupted = intr();
    ({ ctx, page } = await fresh(browser, base));
    await page.click('#resumeNo'); await tick(page, 500);
    check(dismissCalls === 1 && resumeCalls === 2 && !(await page.isVisible('#intrPanel')), "A14 Don't resume did not dismiss");
    await ctx.close();

    status = baseStatus(); status.interrupted = intr();       // the offer expires while the popup is open
    ({ ctx, page } = await fresh(browser, base));
    status.interrupted.resume = false; status.interrupted.resumeLeftS = 0; await tick(page, 2500);
    check(!(await page.isVisible('#resumeDlg')) && !(await page.isVisible('#btnIntrResume')) && await page.isVisible('#btnIntrOk'),
      'A14 Resume still offered after it expired');
    await ctx.close();

    // The viewer may resume too (3.15).
    status = baseStatus(); status.interrupted = intr(); status.role = 'viewer';
    ({ ctx, page } = await fresh(browser, base));
    check(await page.isVisible('#btnIntrResume') && await page.isVisible('#btnIntrOk'), 'A14 Resume and OK not offered to the viewer (3.15)');
    await ctx.close();
    for (const [what, set] of [['start from the dashboard off', s => { s.allowRemoteStart = false; }]]) {
      status = baseStatus(); status.interrupted = intr(); set(status);
      ({ ctx, page } = await fresh(browser, base));
      check(!(await page.isVisible('#resumeDlg')) && !(await page.isVisible('#btnIntrResume')), 'A14 Resume offered to ' + what);
      await ctx.close();
    }
    status = baseStatus(); status.lang = 'es'; status.interrupted = intr(); settings.language = 'es';
    ({ ctx, page } = await fresh(browser, base));
    check((await page.innerText('#resumeTitle')).includes('Reanudar') && (await page.innerText('#resumeBody')).includes('Solo reusar'),
      'A14 popup not in Spanish');
    await ctx.close();
    settings.language = 'en'; status = baseStatus();
  }

  // A15 Sign-in form (3.11): shown when the controller answers 401, nothing else visible;
  // a wrong password shows the error; the right one sends remember=1 and shows the app;
  // Sign out returns to the form; Sign out other devices sends all=1 and keeps the app.
  {
    status = baseStatus(); signedIn = false; lastLoginBody = null; logoutBodies = [];
    const { ctx, page } = await fresh(browser, base);
    check(await page.isVisible('#loginView') && !(await page.isVisible('#view-overview')) && !(await page.isVisible('#tab-overview')),
      'A15 sign-in form not shown, or the app visible, while signed out');
    check(await page.isChecked('#lgRemember') && (await page.inputValue('#lgUser')) === 'admin', 'A15 Remember not on by default, or user not admin');
    await page.fill('#lgPass', 'wrong'); await page.click('#lgBtn'); await tick(page, 500);
    // Before signing in the page has no status yet, so it is in the factory language (Spanish).
    check(/Wrong user name or password|Usuario o contraseña incorrectos/.test(await page.innerText('#lgErr')) && await page.isVisible('#loginView'), 'A15 wrong password not reported');
    await page.fill('#lgPass', 'right-pass'); await page.click('#lgBtn'); await tick(page, 2500);
    check(lastLoginBody && lastLoginBody.get('remember') === '1', 'A15 Remember this device not sent');
    check(!(await page.isVisible('#loginView')) && await page.isVisible('#view-overview'), 'A15 app not shown after signing in');
    await page.click('#tab-settings'); await tick(page, 500);
    await page.click('#btnSignOutAll'); await page.click('#dlgOk'); await tick(page, 500);
    check(logoutBodies.length === 1 && logoutBodies[0].get('all') === '1' && signedIn && !(await page.isVisible('#loginView')),
      'A15 Sign out other devices did not send all=1, or signed this device out');
    await page.click('#btnSignOut'); await tick(page, 500);
    check(!signedIn && await page.isVisible('#loginView') && !(await page.isVisible('#view-settings')), 'A15 Sign out did not return to the form');
    await tick(page, 5000);
    check((await page.innerText('#connText')).includes('Signed out'), 'A15 badge not Signed out (or polling marked it offline)');
    await ctx.close();
    signedIn = true; status = baseStatus();
  }

  // ── Connection (3.16) ──
  const conn = (page) => page.innerText('#connText');
  const running = () => { const s = baseStatus(); s.state = 2; s.stateName = 'Fill1'; s.title = 'WASH 1 OF 4'; s.message = 'Washing|Tank water'; s.stepElapsedS = 2258; return s; };
  const setHidden = (page, hidden) => page.evaluate(h => {
    Object.defineProperty(document, 'hidden', { configurable: true, get: () => h });
    Object.defineProperty(document, 'visibilityState', { configurable: true, get: () => h ? 'hidden' : 'visible' });
    document.dispatchEvent(new Event('visibilitychange'));
  }, hidden);

  // A16 Online -> Reconnecting -> Offline -> Online, with the last data kept, greyed out and dated,
  // and no toast at any point (until 3.15: "Offline" after 2 failures, toasts that stayed).
  {
    resetFaults(); status = running();
    const { ctx, page } = await fresh(browser, base);
    check((await conn(page)).startsWith('Online'), 'A16 not online at the start');
    statusMode = 'drop'; await tick(page, 2250);
    check((await conn(page)) === 'Reconnecting…', 'A16 badge not Reconnecting after one failure: ' + await conn(page));
    check(await page.isVisible('#connBanner') && (await page.innerText('#connBannerText')).includes('Showing data from'), 'A16 no reconnecting banner with the data age');
    check(await page.evaluate(() => document.body.classList.contains('stale')), 'A16 old data not marked stale');
    const note = await page.innerText('#staleNote');
    check(note.includes('Not live: last updated') && note.includes('press STOP on the controller'), 'A16 stale note missing or no STOP advice: ' + note);
    check((await page.innerText('#headline')) !== '' && (await page.innerText('#chip')) === 'Running', 'A16 last data removed instead of kept');
    await tick(page, 4000);
    check((await conn(page)) === 'Offline', 'A16 not Offline after three failures: ' + await conn(page));
    check(await page.evaluate(() => document.getElementById('connBanner').classList.contains('off')), 'A16 banner not in the offline style');
    check((await page.innerText('#toast')) === '', 'A16 a toast appeared for polling failures: ' + await page.innerText('#toast'));
    const before = statusCalls; await tick(page, 7750);
    check(statusCalls - before <= 2, 'A16 offline retries not backed off: ' + (statusCalls - before) + ' requests in 7.75 s');
    statusMode = 'ok'; await tick(page, 8250);
    check((await conn(page)).startsWith('Online'), 'A16 not Online after the controller answered again: ' + await conn(page));
    check(!(await page.isVisible('#connBanner')) && !(await page.isVisible('#staleNote')) &&
      !(await page.evaluate(() => document.body.classList.contains('stale'))), 'A16 stale marks left after reconnecting');
    check((await page.innerText('#toast')) === '', 'A16 toast after reconnecting');
    await ctx.close(); status = baseStatus(); resetFaults();
  }
  // A17 One status request at a time: Refresh while a request hangs starts no second one;
  // it times out after 4 s and only then is the next one sent.
  {
    resetFaults(); status = baseStatus();
    const { ctx, page } = await fresh(browser, base);
    statusMode = 'hang'; await tick(page, 2250);        // the next poll is now hanging
    const n = statusCalls;
    for (let i = 0; i < 3; i++) { await page.click('#btnRefresh'); await tick(page, 250); }
    check(statusCalls === n, 'A17 Refresh started extra requests while one was waiting: ' + (statusCalls - n));
    check((await page.getAttribute('#btnRefresh', 'aria-busy')) === 'true' && (await page.innerText('#refreshText')) === 'Refreshing…', 'A17 Refresh shows no progress');
    statusMode = 'ok'; await tick(page, 4500);         // times out, retried after 1 s
    check(statusCalls === n + 1 && (await conn(page)).startsWith('Online'), 'A17 not back online with exactly one retry: ' + (statusCalls - n));
    check((await page.getAttribute('#btnRefresh', 'aria-busy')) === 'false', 'A17 Refresh still busy');
    await ctx.close(); resetFaults();
  }
  // A18 A hidden page (phone locked) asks nothing; shown again, it asks at once.
  {
    resetFaults(); status = baseStatus();
    const { ctx, page } = await fresh(browser, base);
    await setHidden(page, true); const n = statusCalls;
    await tick(page, 20000);
    check(statusCalls === n, 'A18 polled while hidden: ' + (statusCalls - n));
    check((await page.innerText('#toast')) === '' && !(await conn(page)).includes('Offline'), 'A18 error or Offline while hidden');
    await setHidden(page, false); await tick(page, 250);
    check(statusCalls === n + 1 && (await conn(page)).startsWith('Online'), 'A18 no request at once when shown again');
    await ctx.close();
  }
  // A19 Messages never cover the Stop button or its help text (until 3.15 the toast floated over them),
  // and a "can't reach" error goes away by itself when the controller answers again.
  {
    resetFaults(); status = running();
    const { ctx, page } = await fresh(browser, base);
    await page.setViewportSize({ width: 390, height: 844 });   // iPhone
    await page.click('#tab-settings'); await tick(page, 500);
    settingsPostMode = 'drop'; await page.click('#btnSave'); await tick(page, 500);
    check((await page.innerText('#toast')).includes('Can’t reach the controller'), 'A19 no error for an unanswered save');
    await page.click('#tab-overview'); await tick(page, 250);
    const overlap = await page.evaluate(() => {
      const r = id => document.getElementById(id).getBoundingClientRect(), t = r('toast');
      const hit = o => !(t.right <= o.left || t.left >= o.right || t.bottom <= o.top || t.top >= o.bottom);
      return { fixed: getComputedStyle(document.getElementById('toast')).position === 'fixed', stop: hit(r('btnStop')), hint: hit(r('ctlHint')) };
    });
    check(!overlap.fixed && !overlap.stop && !overlap.hint, 'A19 message covers a control: ' + JSON.stringify(overlap));
    await tick(page, 2250);
    check((await page.innerText('#toast')) === '', 'A19 connection error not cleared after the controller answered');
    await ctx.close(); resetFaults(); status = baseStatus();
  }
  // A20 A Stop that gets no answer is sent once, never again; the status decides, and an
  // answer that times out after the status confirmed it shows no error.
  {
    resetFaults(); status = running();
    const { ctx, page } = await fresh(browser, base);
    stopMode = 'hang'; await page.click('#btnStop'); await tick(page, 8500);
    check(stopCalls === 1, 'A20 Stop sent ' + stopCalls + ' times');
    check((await page.innerText('#toast')).includes('Checking whether the cycle stopped'), 'A20 no "checking" message: ' + await page.innerText('#toast'));
    check((await page.innerText('#btnStop')).includes('Stopping'), 'A20 Stop button not waiting for the controller');
    status = baseStatus(); await tick(page, 2500);
    check((await page.innerText('#toast')).includes('Cycle stopped') && stopCalls === 1, 'A20 stop not confirmed from the status');
    // Second case: the status confirms first, the request times out afterwards.
    status = running(); await tick(page, 2500);
    await page.click('#btnStop'); await tick(page, 500);
    status = baseStatus(); await tick(page, 2500);
    check((await page.innerText('#toast')).includes('Cycle stopped'), 'A20 second stop not confirmed');
    await tick(page, 6000);                              // the hanging request gives up now
    check(!(await page.innerText('#toast')).includes('took too long'), 'A20 error shown after the stop was confirmed');
    check(stopCalls === 2, 'A20 stop requests: ' + stopCalls);
    await ctx.close(); resetFaults(); status = baseStatus();
  }

  // A7 Accessibility (axe-core, if installed): no violations on any tab, normal and fault states.
  let axePath = null;
  try { axePath = require.resolve('axe-core/axe.min.js'); } catch (e) { console.log('  (axe-core not installed: accessibility check skipped)'); }
  if (axePath) {
    for (const [fault, lang] of [[false, 'en'], [true, 'en'], [false, 'es'], [true, 'es']]) {
      status = baseStatus(); status.tankFault = fault; status.lang = lang; settings.language = lang; if (fault) status.tank = 'high';
      const { ctx, page } = await fresh(browser, base);
      await page.addScriptTag({ path: axePath });
      for (const tab of ['overview', 'water', 'service', 'settings']) {
        await page.click('#tab-' + tab); await tick(page, 500);
        const r = await page.evaluate(() => axe.run(document, { runOnly: ['wcag2a', 'wcag2aa'] }));
        check(r.violations.length === 0, 'A7 ' + tab + (fault ? ' (fault)' : '') + ' [' + lang + ']: ' +
          r.violations.map(v => v.id + ' x' + v.nodes.length).join(', '));
      }
      await ctx.close();
    }
    status = baseStatus(); status.role = 'viewer';
    { const { ctx, page } = await fresh(browser, base);
      await page.addScriptTag({ path: axePath });
      for (const tab of ['overview', 'water']) {
        await page.click('#tab-' + tab); await tick(page, 500);
        const r = await page.evaluate(() => axe.run(document, { runOnly: ['wcag2a', 'wcag2aa'] }));
        check(r.violations.length === 0, 'A7 viewer ' + tab + ': ' + r.violations.map(v => v.id + ' x' + v.nodes.length).join(', '));
      }
      await ctx.close(); }
    settings.language = 'en';
  }

  // A21 START on the panel switches the mode during steps 1-3 (3.17): the Reuse only note and the
  // name of step 4 follow cycle.noSave in the next status, without reloading the page.
  {
    const running = (noSave) => { const s = baseStatus(); s.state = 3; s.stateName = 'Drain1'; s.title = 'DRAIN 2 OF 4';
      s.message = 'Soapy water|To the drain'; s.cycle = { tap: 30, reused: 20, saved: 0, noSave }; return s; };
    status = running(false);
    const { ctx, page } = await fresh(browser, base);
    await tick(page, 500);
    const step4 = () => page.evaluate(() => document.getElementById('steps').children[3].firstChild.textContent);
    check(!(await page.isVisible('#noSaveNote')) && (await step4()) === 'Save', 'A21 Reuse and save cycle shows the Reuse only note or no Save step');
    status = running(true); await tick(page, 2500);
    check(await page.isVisible('#noSaveNote') && (await step4()) === 'Final drain', 'A21 switch to Reuse only not shown without a reload');
    status = running(false); await tick(page, 2500);
    check(!(await page.isVisible('#noSaveNote')) && (await step4()) === 'Save', 'A21 switch back to Reuse and save not shown without a reload');
    await ctx.close();
    status = baseStatus();
  }

  // A22 Reuse all (3.18): the status mode 2 shows the Reuse all note and names step 4 "Final drain";
  // in Spanish the button reads "Reusar todo" and the note is translated.
  {
    status = baseStatus();
    let { ctx, page } = await fresh(browser, base);
    check(await page.isVisible('label[for=modeAll]'), 'A22 Reuse all not offered at Ready');
    status.state = 4; status.stateName = 'Fill2'; status.title = 'RINSE 3 OF 4'; status.message = 'Reusing water';
    status.cycle = { tap: 20, reused: 30, saved: 0, noSave: true, mode: 2 };
    await tick(page, 2500);
    const note = await page.innerText('#noSaveNote');
    check(await page.isVisible('#noSaveNote') && note.includes('Reuse all') && note.includes('rinse'), 'A22 Reuse all note not shown: ' + note);
    check((await page.evaluate(() => document.getElementById('steps').children[3].firstChild.textContent)) === 'Final drain', 'A22 step 4 not named Final drain');
    status.cycle.mode = 1; await tick(page, 2500);
    check((await page.innerText('#noSaveNote')).includes('Reuse only'), 'A22 note does not change back to Reuse only with mode 1');
    await ctx.close();
    status = baseStatus(); status.lang = 'es'; settings.language = 'es';
    ({ ctx, page } = await fresh(browser, base));
    check((await page.innerText('label[for=modeAll]')).includes('Reusar todo'), 'A22 Spanish Reuse all is not "Reusar todo"');
    status.state = 4; status.cycle = { tap: 20, reused: 30, saved: 0, noSave: true, mode: 2 }; await tick(page, 2500);
    check((await page.innerText('#noSaveNote')).includes('Reusar todo'), 'A22 Spanish Reuse all note missing');
    await ctx.close();
    status = baseStatus(); settings.language = 'en';
  }

  // A23 Mode control by keyboard, and remembered on this phone (3.18.1).
  {
    status = baseStatus(); onStart = () => {};
    const { ctx, page } = await fresh(browser, base);
    await page.focus('#modeSave');
    await page.keyboard.press('ArrowRight'); await tick(page, 250);
    check(await page.isChecked('#modeOnly') && (await page.innerText('#modeDesc')).includes('rinse water to the drain'),
      'A23 Arrow Right did not select Reuse only, or the description did not follow');
    const ring = await page.evaluate(() => { const l = document.querySelector('label[for=modeOnly]'); const c = getComputedStyle(l);
      return c.outlineStyle !== 'none' && parseFloat(c.outlineWidth) >= 2; });
    check(ring, 'A23 no visible focus ring on the focused segment');
    await page.keyboard.press('ArrowRight'); await tick(page, 250);
    check(await page.isChecked('#modeAll') && (await page.innerText('#modeDesc')).includes('Tank water for the wash and the rinse'), 'A23 Arrow Right did not reach Reuse all');
    await page.keyboard.press('ArrowLeft'); await tick(page, 250);
    check(await page.isChecked('#modeOnly'), 'A23 Arrow Left did not go back to Reuse only');
    const described = await page.evaluate(() => (document.getElementById('btnStart').getAttribute('aria-describedby') || '').split(' ').includes('modeDesc') &&
      (document.getElementById('modeCtl').getAttribute('aria-describedby') || '') === 'modeDesc');
    check(described, 'A23 the description is not linked with aria-describedby');
    await page.reload(); await tick(page, 2500);
    check(await page.isChecked('#modeOnly'), 'A23 the choice was not remembered after a reload');
    for (const bad of ['7', 'x', '']) {
      await page.evaluate(v => localStorage.setItem('greywater-mode', v), bad);
      await page.reload(); await tick(page, 2500);
      check(await page.isChecked('#modeSave'), 'A23 stored value "' + bad + '" did not fall back to Reuse and save');
    }
    await ctx.close();
  }

  // A24 When the mode and Start can be used (3.18.1): not Ready, remote start off; during a cycle
  // the control shows cycle.mode (read-only) and follows a switch made with START on the controller.
  {
    status = baseStatus(); onStart = () => {};
    const { ctx, page } = await fresh(browser, base);
    await page.click('label[for=modeAll]'); await tick(page, 250);   // remembered choice: Reuse all
    status.allowRemoteStart = false; await tick(page, 2500);
    check((await page.getAttribute('#btnStart', 'aria-disabled')) === 'true', 'A24 Start enabled with Start from the dashboard off');
    check(!(await page.isDisabled('#modeOnly')), 'A24 mode control disabled at Ready with remote start off');
    check((await page.innerText('#ctlHint')).includes('turned off in Settings'), 'A24 remote-start-off hint not shown');
    status = baseStatus(); status.state = 2; status.stateName = 'Fill1'; status.title = 'WASH 1 OF 4';
    status.cycle = { tap: 0, reused: 5, saved: 0, noSave: false, mode: 0 }; await tick(page, 2500);
    check((await page.getAttribute('#btnStart', 'aria-disabled')) === 'true', 'A24 Start enabled during a cycle');
    check(await page.isDisabled('#modeSave') && await page.isDisabled('#modeAll'), 'A24 mode control enabled during a cycle');
    check(await page.isChecked('#modeSave'), 'A24 the running mode (Reuse and save) not shown');
    status.cycle.mode = 2; status.cycle.noSave = true; await tick(page, 2500);
    check(await page.isChecked('#modeAll') && (await page.innerText('#modeDesc')).includes('Tank water for the wash and the rinse'),
      'A24 a mode switched on the controller does not appear in the app');
    status.cycle.mode = 1; await tick(page, 2500);
    check(await page.isChecked('#modeOnly'), 'A24 a second switch mid-cycle does not appear');
    status = baseStatus(); await tick(page, 2500);
    check(await page.isChecked('#modeAll') && !(await page.isDisabled('#modeAll')), 'A24 the remembered choice did not come back after the cycle');
    check(await page.evaluate(() => localStorage.getItem('greywater-mode')) === '2', 'A24 the running mode overwrote the remembered choice');
    await page.click('label[for=modeSave]'); await tick(page, 2500);
    check(await page.isChecked('#modeSave'), 'A24 a status poll at Ready overrode the choice');
    await ctx.close();
  }

  // A25 Phone width 320 px, English and Spanish (3.18.1): the three segments on one row, nothing
  // overflows, touch targets of 44 px; every text of the control translated.
  for (const lang of ['en', 'es']) {
    status = baseStatus(); status.lang = lang; settings.language = lang;
    const { ctx, page } = await fresh(browser, base, { viewport: { width: 320, height: 800 } });
    const m = await page.evaluate(() => {
      const ls = [...document.querySelectorAll('#modeCtl label')].map(l => { const r = l.getBoundingClientRect();
        return { top: r.top, h: r.height, over: l.scrollWidth > l.clientWidth + 1, text: l.innerText }; });
      const f = document.getElementById('modeCtl'), b = document.getElementById('btnStart').getBoundingClientRect();
      return { ls, pageOver: document.documentElement.scrollWidth > 320, barOver: f.scrollWidth > f.clientWidth + 1, startH: b.height };
    });
    check(m.ls.length === 3 && Math.abs(m.ls[0].top - m.ls[2].top) < 2 && Math.abs(m.ls[1].top - m.ls[2].top) < 2, 'A25 ' + lang + ': segments not on one row');
    check(!m.pageOver && !m.barOver && m.ls.every(l => !l.over), 'A25 ' + lang + ': something overflows at 320 px ' + JSON.stringify(m.ls.map(l => l.over)));
    check(m.ls.every(l => l.h >= 44) && m.startH >= 44, 'A25 ' + lang + ': a touch target is under 44 px ' + JSON.stringify(m.ls.map(l => l.h)));
    if (lang === 'es') {
      check(m.ls.map(l => l.text.trim()).join('|') === 'Reusar y guardar|Solo reusar|Reusar todo', 'A25 Spanish segment labels: ' + m.ls.map(l => l.text).join('|'));
      check((await page.innerText('#modeCtl legend')).includes('Modo del ciclo') && (await page.innerText('#btnStart')).includes('Iniciar ciclo'),
        'A25 Spanish legend or Start label missing');
      check((await page.innerText('#modeDesc')).includes('Agua del tanque'), 'A25 Spanish mode description missing');
    }
    await ctx.close();
  }
  status = baseStatus(); settings.language = 'en';

  // A26 Pump start time (3.18.2): shows the controller's value, sends pumpStartS, refuses 1-10 s
  // outside the range on the page, falls back to 3 s with an older controller, Spanish label.
  {
    status = baseStatus(); settings.pumpStartS = 4; lastSettingsPost = null;
    const { ctx, page } = await fresh(browser, base);
    await page.click('#tab-settings'); await tick(page, 500);
    check((await page.inputValue('#f-pumpStartS')) === '4', 'A26 pump start time not filled from the settings');
    await page.fill('#f-pumpStartS', '12'); await page.click('#btnSave'); await tick(page, 500);
    check(lastSettingsPost === null && (await page.isVisible('#e-pumpStartS')), 'A26 12 s accepted on the page (1 to 10 s)');
    await page.fill('#f-pumpStartS', '4.5'); await page.click('#btnSave'); await tick(page, 1000);
    check(lastSettingsPost && lastSettingsPost.get('pumpStartS') === '4.5', 'A26 pump start time not sent: ' + (lastSettingsPost && lastSettingsPost.get('pumpStartS')));
    await ctx.close();
    delete settings.pumpStartS;                                   // a 3.18.1 controller has no such setting
    const b = await fresh(browser, base);
    await b.page.click('#tab-settings'); await tick(b.page, 500);
    check((await b.page.inputValue('#f-pumpStartS')) === '3', 'A26 older controller: field not at the 3 s default');
    await b.ctx.close();
    settings.pumpStartS = 3; status = baseStatus(); status.lang = 'es'; settings.language = 'es';
    const c = await fresh(browser, base);
    await c.page.click('#tab-settings'); await tick(c.page, 500);
    check((await c.page.innerText('label[for=f-pumpStartS]')).trim() === 'Tiempo de arranque de la bomba', 'A26 Spanish label missing');
    await c.ctx.close();
    status = baseStatus(); settings.language = 'en';
  }

  await browser.close(); server.close();
  console.log(passes + ' checks passed, ' + failures + ' failed');
  process.exit(failures ? 1 : 0);
})().catch(e => { console.error(e); process.exit(1); });
