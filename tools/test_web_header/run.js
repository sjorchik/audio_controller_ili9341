'use strict';
/* P8d: мок-тест шапки (час, погода, standby на всіх сторінках webui/).
   Запуск: npm.cmd install && node run.js   (jsdom + фальшиві таймери; пристрою не потрібно).
   Сторінки беруться з ../../webui. Якщо скрипта сторінки (js/<page>.js) немає — тест сам викликає initShell(id). */
const fs = require('fs');
const path = require('path');
const { JSDOM } = require('jsdom');
const { TextEncoder, TextDecoder } = require('node:util');
const FakeTimers = require('@sinonjs/fake-timers');

const WEB = path.resolve(__dirname, '..', '..', 'webui');
const START = Date.UTC(2026, 11, 10, 12, 0, 0);          // «реальний» час браузера (не збігається з часом пристрою)
const DEV_START = Date.UTC(2026, 11, 10, 14, 35, 20);    // час на пристрої в момент старту: 14:35:20
const MINUS = '\u2212';

let failed = 0, passed = 0;
const warnings = [];
function ok(cond, name, extra) {
  if (cond) { passed++; console.log('  ok   ' + name); }
  else { failed++; console.log('  FAIL ' + name + (extra !== undefined ? '   -> ' + extra : '')); }
}
const eq = (a, b, name) => ok(a === b, name, 'отримано ' + JSON.stringify(a) + ', очікувалось ' + JSON.stringify(b));

/* ---------- мок пристрою ---------- */
function makeDevice() {
  const d = {
    latencyMs: 60, inflight: 0, maxInflight: 0, log: [],
    skewMs: 0, startNow: 0,
    timeValid: true, weatherFail: false, powerFail: false, statusFail: false,
    status: {
      mode: 'Radio', standby: false, input: 0, inputName: 'WiFi Radio', volume: 30, mute: false, streamStatus: 'Idle', track: '',
      uptimeMs: 100000, wifi: { connected: true, ssid: 'net', rssi: -50 },
      station: { index: 0, count: 0, name: 'A' },
      inputs: [{ index: 0, name: 'WiFi Radio', available: true }, { index: 1, name: 'Computer', available: true }],
    },
    weather: { configured: true, valid: true, city: 'Київ', tempC: -3, condition: 'cloudy', ageMs: 1000,
      windMs: 2.1, windDirDeg: 200, humidity: 80, pressureHpa: 1015 },
  };
  d.count = (m, p) => d.log.filter((x) => x.method === m && x.path === p).length;
  d.localTime = (win) => {
    const ms = DEV_START + d.skewMs + (win.Date.now() - d.startNow);
    const t = new Date(ms), p = (n) => String(n).padStart(2, '0');
    return { valid: d.timeValid, date: t.getUTCFullYear() + '-' + p(t.getUTCMonth() + 1) + '-' + p(t.getUTCDate()),
      local: p(t.getUTCHours()) + ':' + p(t.getUTCMinutes()) + ':' + p(t.getUTCSeconds()) };
  };
  return d;
}

function route(dev, win, method, p, body) {
  if (method === 'GET' && p === '/api/status') return dev.statusFail ? [500, { ok: false, error: 'busy' }] : [200, dev.status];
  if (method === 'GET' && p === '/api/time') return [200, dev.localTime(win)];
  if (method === 'GET' && p === '/api/weather') return dev.weatherFail ? [500, { ok: false, error: 'busy' }] : [200, dev.weather];
  if (method === 'GET' && p === '/api/stations') return [200, []];
  if (method === 'GET' && p === '/api/inputs') return [200, { inputs: dev.status.inputs.map((i) => Object.assign({ enabled: true, selectable: true }, i)) }];
  if (method === 'POST' && p === '/api/power') {
    if (dev.powerFail) return [409, { ok: false, error: 'ota_in_progress' }];
    dev.status.standby = !dev.status.standby;
    dev.status.mode = dev.status.standby ? 'Standby' : 'Radio';
    return [200, { ok: true, state: { mode: dev.status.mode, standby: dev.status.standby, input: 0, mute: false, volume: 30 } }];
  }
  return [200, { ok: true }];
}

/* ---------- завантаження сторінки ---------- */
function srcList(html) { return [...html.matchAll(/<script\s+src="([^"]+)"/g)].map((m) => m[1]); }

async function openPage(file, opts) {
  opts = opts || {};
  const dev = opts.dev || makeDevice();
  let html = fs.readFileSync(path.join(WEB, file), 'utf8');
  const srcs = srcList(html);
  html = html.replace(/<script\s+src="[^"]+"><\/script>/g, '');
  const dom = new JSDOM(html, { url: 'http://192.168.0.108/' + (file === 'index.html' ? '' : file), pretendToBeVisual: true, runScripts: 'dangerously' });
  const win = dom.window;
  Object.assign(win, { TextEncoder, TextDecoder });          // jsdom їх не має (settings.js)
  const clock = FakeTimers.withGlobal(win).install({ now: START, toFake: ['setTimeout', 'clearTimeout', 'setInterval', 'clearInterval', 'Date', 'requestAnimationFrame', 'cancelAnimationFrame'] });
  dev.startNow = win.Date.now();
  let hidden = false;
  Object.defineProperty(win.document, 'hidden', { configurable: true, get: () => hidden });
  const page = { dom, win, clock, dev, file, initCalls: [], errors: [], missing: [],
    setHidden(v) { hidden = v; win.document.dispatchEvent(new win.Event('visibilitychange')); },
    $: (s) => win.document.querySelector(s), $$: (s) => [...win.document.querySelectorAll(s)],
    run(code) { const s = win.document.createElement('script'); s.textContent = code; win.document.body.append(s); },
    async advance(ms) { await clock.tickAsync(ms); },
    close() { clock.uninstall(); win.close(); } };
  win.addEventListener('error', (e) => page.errors.push(String(e.message)));
  win.fetch = (url, init) => {
    const u = new win.URL(url, win.location.href);
    const method = (init && init.method) || 'GET';
    let body; try { body = init && init.body ? JSON.parse(init.body) : undefined; } catch (_) { body = init.body; }
    dev.log.push({ method, path: u.pathname, body, at: win.Date.now() });
    dev.inflight++; dev.maxInflight = Math.max(dev.maxInflight, dev.inflight);
    return new Promise((resolve, reject) => {
      win.setTimeout(() => {
        dev.inflight--;
        const [status, data] = route(dev, win, method, u.pathname, body);
        resolve({ ok: status < 400, status, json: async () => JSON.parse(JSON.stringify(data)) });
      }, dev.latencyMs);
    });
  };
  /* скрипти — як <script> у порядку розмітки (top-level const/function лишаються спільними між ними) */
  for (const src of srcs) {
    const f = path.join(WEB, src.replace(/^\//, ''));
    if (!fs.existsSync(f)) { page.missing.push(src); continue; }
    if (opts.bare && !/\/(common|nav)\.js$/.test(src)) continue;       // «голая» сторінка: лише спільний код
    page.run(fs.readFileSync(f, 'utf8'));
    if (/\/common\.js$/.test(src)) {                                    // шпигун на initShell (до скриптів сторінки)
      page.run('window.__orig = initShell; window.initShell = function (id) { (window.__calls = window.__calls || []).push(id); return window.__orig(id); };');
    }
  }
  page.initCalls = () => win.__calls || [];
  const pageJs = srcs.some((s) => !/\/(common|nav|player|filelist)\.js$/.test(s) && fs.existsSync(path.join(WEB, s.replace(/^\//, ''))));
  page.hasPageScript = pageJs && !opts.bare;
  if (!page.hasPageScript || opts.bare) {
    const id = opts.id || file.replace(/\.html$/, '').replace(/^index$/, 'home');
    page.run("initShell('" + id + "');");
  }
  return page;
}

const T = (page) => ({
  time: page.$('#hdr-time').textContent, temp: page.$('#hdr-temp').textContent,
  cond: page.$('#hdr-cond').textContent, city: page.$('#hdr-city').textContent,
});
const STATUS_POLLER = 'window.__p = createPoller(() => api.get("/api/status"), { intervalMs: 3000 }); window.__p.start();';

/* ---------- тести ---------- */
async function main() {
  const htmlFiles = fs.readdirSync(WEB).filter((f) => f.endsWith('.html')).sort();
  console.log('Сторінки: ' + htmlFiles.join(', '));

  console.log('\n[1] Шапка на КОЖНІЙ сторінці');
  for (const f of htmlFiles) {
    const pg = await openPage(f);
    const row = pg.$('.topbar-row');
    const ids = row ? [...row.children].map((c) => c.id) : [];
    eq(ids.join(','), 'brand,hdr-wx,wifi,btn-power', f + ': порядок brand, hdr-wx, wifi, btn-power');
    ok(!!pg.$('#hdr-time') && !!pg.$('#hdr-temp') && !!pg.$('#hdr-city'), f + ': є час, температура, місто');
    eq(pg.$$('#btn-power').length, 1, f + ': рівно одна кнопка живлення');
    ok(pg.$('#nav') && pg.$('#nav').children.length >= 7, f + ': вкладки на місці');
    const expectId = f === 'index.html' ? 'home' : f.replace('.html', '');
    ok(pg.initCalls().includes(expectId), f + ': initShell(' + expectId + ') викликано' + (pg.hasPageScript ? ' скриптом сторінки' : ' тестом (скрипта сторінки немає в цьому дереві)'));
    if (pg.missing.length) warnings.push(f + ': немає файлів ' + pg.missing.join(', '));
    pg.errors.forEach((e) => warnings.push(f + ': помилка скрипта сторінки: ' + e));
    pg.close();
  }

  console.log('\n[2] Один опитувач, час тікає без запитів, ресинк (голая сторінка без власного опитування)');
  {
    const pg = await openPage('wifi.html', { bare: true });
    const d = pg.dev;
    await pg.advance(1500);                                   // перша синхронізація при завантаженні (≈ 1 с)
    eq(d.count('GET', '/api/time'), 1, 'перший /api/time');
    eq(d.count('GET', '/api/weather'), 1, 'перший /api/weather');
    let v = T(pg);
    eq(v.time, '14:35', 'час із пристрою (14:35)');
    eq(v.temp, MINUS + '3°', 'температура зі справжнім мінусом');
    eq(v.cond, 'хмарно', 'стан погоди');
    eq(v.city, 'Київ', 'місто');
    await pg.advance(45000);                                  // 14:35:20 + ~46 с → 14:36
    eq(pg.$('#hdr-time').textContent, '14:36', 'час потік у браузері до 14:36');
    eq(d.count('GET', '/api/time'), 1, 'за 45 с без нових /api/time');
    eq(d.count('GET', '/api/weather'), 1, 'за 45 с без нових /api/weather');
    d.skewMs = 5 * 60000;                                     // пристрій «стрибнув» на +5 хв
    d.weather.tempC = 4;
    await pg.advance(20000);                                  // t ≈ 66 с: пройшла друга синхронізація (≈ 61 с)
    eq(d.count('GET', '/api/time'), 2, 'друга синхронізація часу ≈ через 60 с');
    eq(d.count('GET', '/api/weather'), 2, 'друга синхронізація погоди ≈ через 60 с');
    eq(pg.$('#hdr-time').textContent, '14:41', 'ресинк: час виправлено за пристроєм');
    eq(pg.$('#hdr-temp').textContent, '4°', 'температура оновилась');
    await pg.advance(60000);                                  // t ≈ 126 с → третя (≈ 121 с)
    eq(d.count('GET', '/api/weather'), 3, 'усього 3 запити погоди за ≈ 2 хв (не частіше ніж раз на період)');
    ok(d.maxInflight <= 1, 'не більше одного запиту в польоті', 'max=' + d.maxInflight);
    const statusN = d.count('GET', '/api/status');
    ok(statusN >= 1 && statusN <= 26, 'резервне читання статусу рідке (' + statusN + ' за ≈ 2 хв)');
    ok(!pg.$('#toasts') || pg.$('#toasts').children.length === 0, 'жодних тостів');
    pg.close();
  }

  console.log('\n[3] Помилки: «—» замість температури, час із локального таймера');
  {
    const pg = await openPage('wifi.html', { bare: true });
    const d = pg.dev;
    await pg.advance(1500);
    eq(pg.$('#hdr-temp').textContent, MINUS + '3°', 'спершу температура є');
    d.weatherFail = true;
    await pg.advance(62000);                                  // друга синхронізація ≈ 61 с
    eq(pg.$('#hdr-temp').textContent, '\u2014', 'збій запиту погоди → «—»');
    eq(pg.$('#hdr-cond').textContent, '', 'стану немає');
    ok(/^\d\d:\d\d$/.test(pg.$('#hdr-time').textContent), 'час далі іде');
    d.weatherFail = false;
    d.weather.valid = false; d.weather.error = 'net';
    await pg.advance(31000);                                  // повтор через clockRetryMs (30 с)
    eq(pg.$('#hdr-temp').textContent, '\u2014', 'пристрій каже valid:false (немає інтернету) → «—»');
    d.weather.valid = true; delete d.weather.error;
    await pg.advance(61000);
    eq(pg.$('#hdr-temp').textContent, MINUS + '3°', 'після відновлення знову температура');
    d.timeValid = false;
    await pg.advance(61000);
    ok(/^\d\d:\d\d$/.test(pg.$('#hdr-time').textContent), 'час став невалідним на пристрої → годинник іде від останньої валідної точки');
    ok(!pg.$('#toasts') || pg.$('#toasts').children.length === 0, 'жодних тостів під час усіх збоїв');
    pg.close();
    const dev2 = makeDevice(); dev2.timeValid = false;
    const pg2 = await openPage('wifi.html', { bare: true, dev: dev2 });
    await pg2.advance(3000);
    eq(pg2.$('#hdr-time').textContent, '--:--', 'час невалідний від початку → «--:--»');
    pg2.close();
  }

  console.log('\n[4] Прихована вкладка: пауза');
  {
    const pg = await openPage('wifi.html', { bare: true });
    const d = pg.dev;
    await pg.advance(1500);
    pg.setHidden(true);
    const n = d.log.length;
    await pg.advance(300000);
    eq(d.log.length, n, '5 хв у прихованій вкладці — жодного запиту');
    pg.setHidden(false);
    await pg.advance(1500);
    ok(d.count('GET', '/api/weather') >= 2, 'після повернення — негайна синхронізація (прострочена)');
    pg.close();
  }

  console.log('\n[5] Standby з будь-якої сторінки (stations.html + опитування статусу сторінки)');
  {
    const pg = await openPage('stations.html', { bare: true });
    const d = pg.dev;
    const b = pg.$('#btn-power');
    ok(b.disabled, 'кнопка вимкнена, доки немає статусу');
    pg.run(STATUS_POLLER);                                    // так сторінка опитує статус
    await pg.advance(1500);
    ok(!b.disabled, 'після першого статусу кнопка активна (стан з опитування сторінки)');
    eq(b.getAttribute('aria-pressed'), 'true', 'пристрій працює → aria-pressed=true');
    const statusBefore = d.count('GET', '/api/status');
    await pg.advance(20000);
    const perSec = (d.count('GET', '/api/status') - statusBefore);
    ok(perSec <= 8, 'шапка НЕ додає власного опитування статусу, коли сторінка опитує (' + perSec + ' за 20 с, період сторінки 3 с)');
    b.click();
    await pg.advance(300);
    eq(d.count('POST', '/api/power'), 1, 'клік → один POST /api/power');
    eq(JSON.stringify(d.log.filter((x) => x.path === '/api/power')[0].body), '{"state":"toggle"}', 'тіло {"state":"toggle"}');
    eq(b.getAttribute('aria-pressed'), 'false', 'standby відображається одразу з відповіді');
    eq(b.getAttribute('title'), 'Увімкнути', 'підказка «Увімкнути»');
    b.click(); await pg.advance(300);
    eq(b.getAttribute('aria-pressed'), 'true', 'другий клік повертає з standby');
    d.powerFail = true;
    b.click(); await pg.advance(300);
    ok(pg.$('#toasts') && pg.$('#toasts').children.length === 1, 'помилка команди → тост');
    ok(!b.disabled, 'після помилки кнопка знову активна');
    d.powerFail = false;
    d.status.mode = 'OtaUpdate';
    await pg.advance(3500);
    ok(b.disabled, 'під час OTA кнопка вимкнена');
    pg.close();
  }

  console.log('\n[6] Резервне читання статусу, якщо сторінка його не опитує; офлайн — тиша');
  {
    const pg = await openPage('ir.html', { bare: true });
    const d = pg.dev;
    await pg.advance(12500);
    ok(d.count('GET', '/api/status') >= 1, 'без опитування сторінки шапка сама читає статус (не раніше ≈ 10 с)');
    ok(!pg.$('#btn-power').disabled, 'кнопка стала активною');
    const first = d.log.filter((x) => x.path === '/api/status').map((x) => x.at);
    ok(first.length < 2 || first[1] - first[0] >= 5000 - 1, 'інтервал резервних читань ≥ 5 с');
    pg.run('setOffline(true);');
    const n = d.log.length;
    await pg.advance(120000);
    eq(d.log.length, n, 'офлайн: шапка запитів не шле');
    pg.close();
  }

  console.log('\n[7] textContent: спецсимволи в місті');
  {
    const dev = makeDevice();
    dev.weather.city = '<img src=x onerror=alert(1)>&amp;<b>Київ</b>';
    const pg = await openPage('settings.html', { bare: true, dev });
    await pg.advance(1500);
    const c = pg.$('#hdr-city');
    eq(c.children.length, 0, 'у місті немає елементів (не HTML)');
    eq(c.textContent, '<img src=x onerror=alert(1)>&amp;<b>Київ</b>', 'текст рівно як прийшов');
    ok(!pg.$('#hdr-wx img'), 'жодного <img> у шапці');
    dev.weather.configured = false; dev.weather.city = '';
    await pg.advance(61000);
    const a = pg.$('#hdr-city a');
    ok(!!a && a.textContent === 'Місто не задано' && /\/settings\.html#city$/.test(a.getAttribute('href')), '«Місто не задано» — посилання на /settings.html#city');
    pg.close();
  }

  console.log('\n[8] Зміна міста на «Налаштуваннях»: шапка підхоплює GET /api/weather сторінки без зайвого запиту');
  {
    const pg = await openPage('settings.html', { bare: true });
    const d = pg.dev;
    await pg.advance(1500);
    eq(pg.$('#hdr-city').textContent, 'Київ', 'спочатку Київ');
    d.weather.city = 'Львів'; d.weather.tempC = 1;
    const w0 = d.count('GET', '/api/weather');
    pg.run('api.get("/api/weather");');                       // так читає settings.js після вибору міста
    await pg.advance(300);
    eq(d.count('GET', '/api/weather') - w0, 1, 'лише запит самої сторінки (шапка свого не додала)');
    eq(pg.$('#hdr-city').textContent, 'Львів', 'шапка одразу показує нове місто');
    eq(pg.$('#hdr-temp').textContent, '1°', 'і нову температуру');
    pg.close();
  }

  console.log('\n[9] Головна: без картки погоди й без власного опитування погоди');
  {
    const html = fs.readFileSync(path.join(WEB, 'index.html'), 'utf8');
    const homeJs = fs.readFileSync(path.join(WEB, 'js', 'home.js'), 'utf8');
    ok(!/card-clock|wx-card|clk-time|wx-temp|wx-stats/.test(html), 'index.html без картки годинника й погоди');
    ok(!/\/api\/weather|\/api\/time|clockSync|syncClockWeather/.test(homeJs), 'home.js без запитів часу й погоди');
    ok(/open-meteo\.com/.test(html), 'index.html: атрибуція Open-Meteo на місці');
    ok(/open-meteo\.com/.test(fs.readFileSync(path.join(WEB, 'system.html'), 'utf8')), 'system.html: атрибуція Open-Meteo на місці');
    ok(/open-meteo\.com/.test(fs.readFileSync(path.join(WEB, 'settings.html'), 'utf8')), 'settings.html: атрибуція Open-Meteo лишилась у картці погоди');
    const pg = await openPage('index.html');
    const d = pg.dev;
    ok(!pg.$('#card-clock') && !pg.$('.wx-card'), 'у DOM Головної картки немає');
    ok(!!pg.$('#hdr-wx'), 'шапка Головної має блок часу й погоди');
    await pg.advance(125000);
    eq(d.count('GET', '/api/weather'), 3, 'Головна: 3 запити погоди за ≈ 2 хв (лише шапка)');
    eq(d.count('GET', '/api/time'), 3, 'Головна: 3 запити часу за ≈ 2 хв');
    ok(d.maxInflight <= 1, 'Головна: не більше одного запиту в польоті', 'max=' + d.maxInflight);
    ok(d.count('GET', '/api/status') >= 60, 'Головна далі опитує статус сама (' + d.count('GET', '/api/status') + ')');
    pg.$('#btn-power').click();
    await pg.advance(500);
    eq(d.count('POST', '/api/power'), 1, 'Головна: клік живлення — рівно один POST (без подвійного обробника)');
    pg.errors.forEach((e) => warnings.push('index.html: помилка скрипта: ' + e));
    pg.close();
  }

  console.log('\n' + passed + ' перевірок пройдено, ' + failed + ' не пройдено.');
  if (warnings.length) { console.log('\nПопередження (не помилки тесту):'); [...new Set(warnings)].forEach((w) => console.log('  - ' + w)); }
  process.exit(failed ? 1 : 0);
}

main().catch((e) => { console.error(e); process.exit(2); });
