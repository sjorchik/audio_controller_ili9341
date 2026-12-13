'use strict';
/* P8f-c / P4c-b: ручний mock пристрою для перевірки блоку «Файли» (дерево «За папками», режим ↔ scope) у браузері.
   Без залежностей. Запуск: node tools/mock_device/server.js [порт=8080] [--scope=all|folder|null] [--fail-scope=<код>]   →  http://localhost:8080/
   Змінні середовища: FLAT=1 — віддавати /folders БЕЗ поля d (запасний плоский режим, proto 5); DELAY=80 — затримка відповіді, мс.
   --scope=…       початковий scope у GET /api/player (за замовчуванням folder; null — модуль ще не звітував).
   --fail-scope=…  POST /api/player/scope завжди відповідає цим кодом (напр. link_not_online → 409, busy → 503, invalid_value → 400). */
const http = require('http'), fs = require('fs'), path = require('path');
const ROOT = path.join(__dirname, '..', '..', 'webui');
const ARGS = process.argv.slice(2);
const FLAGS = Object.fromEntries(ARGS.filter((a) => a.startsWith('--')).map((a) => { const k = a.indexOf('='); return k < 0 ? [a.slice(2), '1'] : [a.slice(2, k), a.slice(k + 1)]; }));
const PORT = Number(ARGS.find((a) => /^\d+$/.test(a))) || 8080;
const FLAT = process.env.FLAT === '1', DELAY = Number(process.env.DELAY || 30);
const TYPES = { '.html': 'text/html; charset=utf-8', '.js': 'text/javascript; charset=utf-8', '.css': 'text/css; charset=utf-8', '.svg': 'image/svg+xml', '.png': 'image/png', '.webmanifest': 'application/manifest+json' };

/* Дерево: [назва, глибина d, кількість власних файлів]. Pre-order, як віддає модуль. */
const SPEC = [
  ['/', 0, 4], ['Музика', 1, 0], ['Класика', 2, 6], ['Бах', 3, 5], ['Моцарт', 3, 3], ['Рок', 2, 130], ['Нова папка', 1, 3],
  ['Подкасти', 1, 0], ['2024', 2, 0], ['Січень', 3, 0], ['Тиждень 1', 4, 0], ['День 1', 5, 0], ['Ранок', 6, 0], ['Дуже глибока', 7, 2], ['Ще глибша', 8, 2],
  ['Службові', 1, 2], ['Нова папка', 2, 60],
  ['<b>XSS</b> & "лапки"', 1, 2],
  ['Дуже-дуже-дуже довга назва папки для перевірки переносу тексту в рядку', 1, 2],
];
const files = [], folders = [];
SPEC.forEach(([n, d, c], i) => {
  folders.push({ i, n, from: files.length, count: c, d });
  for (let k = 0; k < c; k++) files.push(n === '<b>XSS</b> & "лапки"' ? `<i>${k}</i>.mp3` : `${n.slice(0, 12)} ${String(k + 1).padStart(3, '0')} — трек з довгою назвою.mp3`);
});
let cur = 8, state = 'play', id = 1;
let scope = FLAGS.scope === 'all' ? 'all' : FLAGS.scope === 'null' ? null : 'folder';   // P4c-b
const FAIL_SCOPE = FLAGS['fail-scope'] || '';
const STATUS_OF = { standby: 409, ota_in_progress: 409, ir_learn_active: 409, wifi_setup: 409, not_player_input: 409, link_not_online: 409, busy: 503, body_too_large: 413 };
/* «N / M»: all — по всьому носію; folder — у папці з поточним файлом (діапазони власних файлів не перетинаються) */
function counter() {
  if (scope !== 'folder') return { track: cur + 1, total: files.length };
  const f = folders.find((x) => cur >= x.from && cur < x.from + x.count);
  return f ? { track: cur - f.from + 1, total: f.count } : { track: 0, total: 0 };
}

const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
const send = (res, code, body) => { res.writeHead(code, { 'Content-Type': 'application/json; charset=utf-8', 'Cache-Control': 'no-store' }); res.end(JSON.stringify(body)); };
const inputs = ['WiFi Radio', 'Computer', 'Aux', 'Player'].map((name, index) => ({ index, name, available: true, enabled: true, selectable: true }));
const status = { mode: 'Radio', standby: false, input: 3, inputName: 'Player', volume: 30, mute: false, streamStatus: 'Idle', track: '',
  wifi: { connected: true, ssid: 'mock', rssi: -50 }, station: { index: 0, count: 0, name: '' }, inputs };

http.createServer(async (req, res) => {
  const u = new URL(req.url, 'http://x'); const p = u.pathname;
  if (!p.startsWith('/api/')) {
    const f = path.join(ROOT, p === '/' ? 'index.html' : p);
    if (!f.startsWith(ROOT) || !fs.existsSync(f) || fs.statSync(f).isDirectory()) { res.writeHead(404); return res.end('not found'); }
    res.writeHead(200, { 'Content-Type': TYPES[path.extname(f)] || 'application/octet-stream', 'Cache-Control': 'no-store' });
    return fs.createReadStream(f).pipe(res);
  }
  let body = ''; for await (const c of req) body += c;
  await sleep(DELAY);
  const off = Number(u.searchParams.get('offset') || 0), lim = Math.min(Number(u.searchParams.get('limit') || 50), 50);
  console.log(req.method, req.url);
  if (p === '/api/player' && req.method === 'GET') return send(res, 200, { active: true, link: 'online', source: 'sd', state, cur, scope, shuffle: false, repeat: 'off', sd: true, usb: true, bt: 'disconnected', btName: '',
    track: counter().track, total: counter().total, posMs: 0, durMs: 0, ageMs: 0, errCount: 0, errCode: '', artist: '', title: files[cur] || '' });
  if (p === '/api/player/scope' && req.method === 'POST') {          // P4c-b: ті самі перевірки й коди, що в прошивці (web_api.md §18.2, §18.3)
    const bad = (code, field) => send(res, STATUS_OF[code] || 400, field ? { ok: false, error: code, field } : { ok: false, error: code });
    if (FAIL_SCOPE) return bad(FAIL_SCOPE);
    if (status.standby) return bad('standby');
    if (status.input !== 3) return bad('not_player_input');
    if (!body) return bad('no_body');
    let b; try { b = JSON.parse(body); } catch (_) { return bad('invalid_json'); }
    if (!b || typeof b !== 'object' || Array.isArray(b)) return bad('invalid_json');
    if (Object.keys(b).some((k) => k !== 'value')) return bad('unknown_field', 'value');
    if (!('value' in b)) return bad('missing_field', 'value');
    if (b.value !== 'all' && b.value !== 'folder') return bad('invalid_value', 'value');
    scope = b.value;                                                  // зміна scope перераховує «N / M» (counter()); cur — індекс у повному списку, не змінюється
    return send(res, 200, { ok: true });
  }
  if (p === '/api/player/list') return send(res, 200, { id, ready: true, truncated: false, total: files.length, offset: off, items: files.slice(off, off + lim).map((n, k) => ({ i: off + k, n })) });
  if (p === '/api/player/folders') return send(res, 200, { id, ready: true, total: folders.length, offset: off, limit: lim,
    folders: folders.slice(off, off + lim).map((f) => (FLAT ? { i: f.i, n: f.n, from: f.from, count: f.count } : f)) });
  if (p === '/api/player/playfile' && req.method === 'POST') {
    const b = JSON.parse(body || '{}');
    if (b.id !== id) return send(res, 409, { ok: false, error: 'stale_list' });
    if (!Number.isInteger(b.index) || b.index < 0 || b.index >= files.length) return send(res, 400, { ok: false, error: 'bad_index' });
    cur = b.index; state = 'play'; return send(res, 200, { ok: true });
  }
  if (p === '/api/mock/bump') { id++; return send(res, 200, { ok: true, id }); }   // імітація зміни списку: /api/mock/bump → наступний playfile дасть 409
  if (p === '/api/status') return send(res, 200, status);
  if (p === '/api/inputs') return send(res, 200, { inputs, enabledMask: 15, input: status.input });
  if (p === '/api/stations') return send(res, 200, []);
  send(res, 200, {});
}).listen(PORT, () => console.log(`mock: http://localhost:${PORT}/  (FLAT=${FLAT ? 1 : 0}, scope=${scope}, fail-scope=${FAIL_SCOPE || '-'}, файлів ${files.length}, папок ${folders.length})`));
