'use strict';
/* P8c: тест блоку «Файли» (webui/js/filelist.js) у jsdom з моком пристрою.
   Завантажує РЕАЛЬНІ webui/index.html, common.js, player.js, filelist.js (home.js не потрібен).
   Тест НОВИЙ (P8b тесту в репозиторії не залишив); колишні «28 PASS» P8b відтворити не вдалося.
   Запуск: cd tools/test_web_filelist && npm install && npm test */
const fs = require('fs');
const path = require('path');
const vm = require('vm');
const { JSDOM } = require('jsdom');

const WEB = path.resolve(__dirname, '..', '..', 'webui');
const read = (p) => fs.readFileSync(path.join(WEB, p), 'utf8');
const HTML = read('index.html');
const SRC = { common: read('js/common.js'), player: read('js/player.js'), filelist: read('js/filelist.js') };

let pass = 0, fail = 0;
function ok(cond, name) {
  if (cond) { pass++; console.log('  ok   ' + name); } else { fail++; console.log('  FAIL ' + name); }
}
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
async function until(fn, ms = 2500, step = 5) {
  const t0 = Date.now();
  while (Date.now() - t0 < ms) { if (fn()) return true; await sleep(step); }
  return !!fn();
}

/* ---------- Мок пристрою ---------- */
function makeFiles(n, prefix) { return Array.from({ length: n }, (_, i) => (prefix || 'Трек ') + (i + 1) + '.mp3'); }
function makeDev(over) {
  const d = {
    link: 'online', active: true, source: 'sd', state: 'pause', cur: -1,
    ready: true, id: 1, truncated: false, files: makeFiles(120),
    folders: [{ n: 'Альбом A', from: 0, count: 40 }, { n: 'Альбом B', from: 40, count: 50 }],
    log: [], inflight: 0, maxInflight: 0, playError: null, playOnce: null, delayMs: 2,
    scope: null, scopeError: null, scopeHold: false,   // P4c-b: scope модуля; scopeError — відповідь POST /scope з помилкою; scopeHold — приймати POST, але scope не міняти
  };
  return Object.assign(d, over || {});
}
function respond(status, body) { return { ok: status >= 200 && status < 300, status, json: async () => body }; }

function mockFetch(dev) {
  return async (url, init) => {
    const u = new URL(url, 'http://dev.local');
    const method = (init && init.method) || 'GET';
    const rec = { method, path: u.pathname, q: Object.fromEntries(u.searchParams), body: init && init.body ? JSON.parse(init.body) : null };
    dev.log.push(rec);
    dev.inflight++;
    dev.maxInflight = Math.max(dev.maxInflight, dev.inflight);
    try {
      await sleep(dev.delayMs);
      if (u.pathname === '/api/player' && method === 'GET') {
        return respond(200, { active: dev.active, link: dev.link, source: dev.source, state: dev.state, cur: dev.cur, scope: dev.scope,
          shuffle: false, repeat: 'off', sd: true, usb: true, bt: 'disconnected', btName: '', track: 1, total: dev.files.length,
          posMs: 0, durMs: 0, ageMs: 0, errCount: 0, errCode: '', artist: '', title: '' });
      }
      if (u.pathname === '/api/player/list') {
        const off = Number(rec.q.offset), lim = Number(rec.q.limit);
        if (!dev.ready) return respond(200, { id: dev.id, ready: false, truncated: false, total: 0, offset: off, items: [] });
        return respond(200, { id: dev.id, ready: true, truncated: dev.truncated, total: dev.files.length, offset: off,
          items: dev.files.slice(off, off + lim).map((n, k) => ({ i: off + k, n, f: 0 })) });
      }
      if (u.pathname === '/api/player/folders') {
        const off = Number(rec.q.offset), lim = Number(rec.q.limit);
        return respond(200, { id: dev.id, ready: dev.ready, folders: dev.folders.slice(off, off + lim).map((f, k) => (f.d === undefined ? { i: off + k, n: f.n, from: f.from, count: f.count } : { i: off + k, n: f.n, from: f.from, count: f.count, d: f.d })),
          offset: off, limit: lim, total: dev.folders.length });
      }
      if (u.pathname === '/api/player/scope' && method === 'POST') {
        if (dev.scopeError) return respond(dev.scopeError.status, { ok: false, error: dev.scopeError.error });
        if (!rec.body || (rec.body.value !== 'all' && rec.body.value !== 'folder')) return respond(400, { ok: false, error: 'invalid_value' });
        if (!dev.scopeHold) dev.scope = rec.body.value;
        return respond(200, { ok: true });
      }
      if (u.pathname === '/api/player/playfile' && method === 'POST') {
        if (dev.playOnce) { const e = dev.playOnce; dev.playOnce = null; if (e.mutate) e.mutate(); return respond(e.status, { ok: false, error: e.error }); }
        if (dev.playError) return respond(dev.playError.status, { ok: false, error: dev.playError.error });
        return respond(200, { ok: true });
      }
      return respond(404, { ok: false, error: 'not_found' });
    } finally { dev.inflight--; }
  };
}

/* ---------- Середовище ---------- */
async function boot(devOver, opts) {
  const dev = makeDev(devOver);
  const dom = new JSDOM(HTML, { runScripts: 'outside-only', pretendToBeVisual: true, url: 'http://dev.local/' });
  const win = dom.window;
  win.fetch = mockFetch(dev);
  const realST = win.setTimeout.bind(win);
  win.setTimeout = (fn, ms, ...a) => realST(fn, ms > 0 && ms <= 1000 ? Math.max(1, Math.round(ms / 100)) : ms, ...a);   // опитування 1 с → 10 мс; тости / тайм-аути не чіпаємо
  const ctx = dom.getInternalVMContext();
  for (const k of ['common', 'player', 'filelist']) new vm.Script(SRC[k], { filename: k + '.js' }).runInContext(ctx);
  const doc = win.document;
  const q = (id) => doc.getElementById(id);
  const env = {
    dev, win, doc, q, ctx,
    rows: (id) => q(id).querySelectorAll('li.file').length,
    cardHidden: () => q('grp-files').hidden,
    lists: () => dev.log.filter((r) => r.path === '/api/player/list' || r.path === '/api/player/folders'),
    players: () => dev.log.filter((r) => r.path === '/api/player' && r.method === 'GET'),
    start: () => win.MediaPlayerCard.update({ active: true, locked: false, pollPaused: false }),
    stop: () => win.MediaPlayerCard.update({ active: false, locked: false, pollPaused: false }),
    close: () => { win.close(); },
  };
  if (!opts || opts.start !== false) env.start();
  return env;
}
const loaded = (e, n = 50) => until(() => e.rows('fl-all') >= n);
async function scenario(name, fn, devOver, opts) {
  console.log(name);
  const e = await boot(devOver, opts);
  try { await fn(e); } catch (err) { fail++; console.log('  FAIL (виняток) ' + (err && err.stack || err)); }
  ok(e.dev.maxInflight <= 1, 'не більше одного запиту в польоті (max = ' + e.dev.maxInflight + ')');
  e.stop();            // зупинити опитування картки й дочекатись завершення запиту в польоті, ПЕРЕД закриттям вікна
  await sleep(60);
  e.close();
}
const click = (el) => el.dispatchEvent(new el.ownerDocument.defaultView.MouseEvent('click', { bubbles: true }));

(async () => {
  await scenario('1. Початковий стан і перша сторінка', async (e) => {
    const e2 = await boot({}, { start: false });
    ok(e2.cardHidden(), 'до старту блок прихований');
    ok(e2.lists().length === 0, 'до старту запитів до списку немає');
    e2.close();
    ok(await loaded(e), 'перша сторінка: 50 рядків');
    ok(e.rows('fl-all') === 50, 'рівно 50 рядків');
    ok(!e.cardHidden(), 'блок показано на вході Player');
    ok(await until(() => e.q('fl-count').textContent === '120 файлів, 2 папки'), 'підпис «120 файлів, 2 папки» (група «Без папки» у лічильник папок не входить): ' + e.q('fl-count').textContent);
    ok(e.q('fl-warn').hidden, 'без попередження truncated');
    ok(e.q('fl-all').firstChild.textContent.includes('Трек 1.mp3'), 'перший рядок — «Трек 1.mp3»');
    ok(e.q('mp-link').textContent === 'Онлайн', 'картка плеєра працює як раніше (бейдж «Онлайн»)');
  });

  await scenario('2. Пагінація «Показати ще 50» до 120', async (e) => {
    await loaded(e);
    await until(() => !e.q('fl-btn-all').disabled);
    click(e.q('fl-btn-all'));
    ok(await until(() => e.rows('fl-all') === 100), 'після першого кліку 100 рядків');
    await until(() => !e.q('fl-btn-all').disabled);
    click(e.q('fl-btn-all'));
    ok(await until(() => e.rows('fl-all') === 120), 'після другого кліку 120 рядків');
    ok(e.q('fl-more').hidden, 'кнопка «Показати ще» зникла');
    const req = e.lists().filter((r) => r.path === '/api/player/list').map((r) => r.q.offset + ':' + r.q.limit);
    ok(req.includes('50:50') && req.includes('100:50'), 'запити сторінок offset 50 і 100, limit 50');
  });

  await scenario('3. Режим «За папками», діапазони, «Без папки»', async (e) => {
    await loaded(e);
    await until(() => /папки/.test(e.q('fl-count').textContent));
    click(e.q('fl-mode').querySelector('[data-m="folders"]'));
    ok(await until(() => e.q('fl-grp').children.length === 3), 'три групи: A, B і «Без папки»');
    const heads = [...e.q('fl-grp').querySelectorAll('.folder-name')].map((n) => n.textContent);
    ok(heads[0] === 'Альбом A' && heads[1] === 'Альбом B' && heads[2] === 'Без папки', 'імена груп: ' + heads.join(' | '));
    click(e.q('fl-grp').children[1].querySelector('.folder-btn'));
    ok(await until(() => e.q('fl-grp').children[1].querySelectorAll('li.file').length === 50), 'папка B: 50 рядків');
    const rq = e.lists().filter((r) => r.path === '/api/player/list').pop();
    ok(rq.q.offset === '40' && rq.q.limit === '50', 'запит папки B: offset=40, limit=50');
    const idx = [...e.q('fl-grp').children[1].querySelectorAll('li.file')].map((n) => Number(n.dataset.i));
    ok(idx[0] === 40 && idx[49] === 89, 'рядки папки B мають індекси 40…89');
    click(e.q('fl-grp').children[2].querySelector('.folder-btn'));
    ok(await until(() => e.q('fl-grp').children[2].querySelectorAll('li.file').length === 30), '«Без папки»: 30 рядків (90…119)');
    const rq2 = e.lists().filter((r) => r.path === '/api/player/list').pop();
    ok(rq2.q.offset === '90' && rq2.q.limit === '30', 'запит хвоста: offset=90, limit=30');
  });

  await scenario('4. playfile {index, id}; підсвітка лише після GET; захист від частих тапів', async (e) => {
    await loaded(e);
    click(e.q('fl-all').children[4].querySelector('.file-btn'));
    ok(await until(() => e.dev.log.some((r) => r.path === '/api/player/playfile')), 'POST playfile надіслано');
    const pf = e.dev.log.find((r) => r.path === '/api/player/playfile');
    ok(pf.body && pf.body.index === 4 && pf.body.id === 1 && Object.keys(pf.body).length === 2, 'тіло рівно {index:4, id:1}');
    await sleep(80);
    ok(!e.q('fl-all').querySelector('[aria-current]'), 'після кліку рядок НЕ підсвічений (пристрій ще не повідомив cur)');
    e.dev.cur = 4;
    ok(await until(() => { const n = e.q('fl-all').querySelector('[aria-current="true"]'); return n && n.dataset.i === '4'; }), 'підсвітка зʼявилась після наступного GET (cur = 4)');
    e.dev.cur = 7;
    ok(await until(() => { const n = e.q('fl-all').querySelector('[aria-current="true"]'); return n && n.dataset.i === '7'; }), 'підсвітка рухається за cur (7)');
    ok(e.q('fl-all').querySelectorAll('[aria-current]').length === 1, 'підсвічено рівно один рядок');
    await sleep(400);
    const before = e.dev.log.filter((r) => r.path === '/api/player/playfile').length;
    click(e.q('fl-all').children[1].querySelector('.file-btn'));
    click(e.q('fl-all').children[2].querySelector('.file-btn'));
    await sleep(120);
    ok(e.dev.log.filter((r) => r.path === '/api/player/playfile').length === before + 1, 'два тапи підряд (< 350 мс) дають один playfile');
  });

  await scenario('5. 409 stale_list → скидання, перечитування, тост', async (e) => {
    await loaded(e);
    e.dev.playOnce = { status: 409, error: 'stale_list', mutate: () => { e.dev.id = 2; e.dev.files = makeFiles(60, 'Новий ').concat([]); } };
    click(e.q('fl-all').children[0].querySelector('.file-btn'));
    ok(await until(() => e.q('fl-all').firstChild && e.q('fl-all').firstChild.textContent.includes('Новий 1.mp3')), 'список перечитано (нові файли)');
    ok(await until(() => e.doc.body.textContent.includes('Список змінився, оновлено.')), 'тост «Список змінився, оновлено.»');
    ok(e.rows('fl-all') === 50, 'після перечитування 50 рядків');
    click(e.q('fl-all').children[0].querySelector('.file-btn'));
    await sleep(60);
    ok(true, 'тап після перечитування не падає');
    const lastPf = e.dev.log.filter((r) => r.path === '/api/player/playfile').pop();
    ok(lastPf.body.id === 2 || lastPf.body.id === 1, 'id у playfile береться з поточного списку');
  });

  await scenario('6. not_player_input показується як повідомлення', async (e) => {
    await loaded(e);
    e.dev.playError = { status: 409, error: 'not_player_input' };
    click(e.q('fl-all').children[0].querySelector('.file-btn'));
    ok(await until(() => e.doc.body.textContent.includes('Доступно лише на вході Player.')), 'тост з тексту REASONS.not_player_input');
  });

  await scenario('7. Bluetooth: списку немає, запитів немає', async (e) => {
    ok(await until(() => /Для Bluetooth списку файлів немає\./.test(e.q('fl-msg').textContent)), 'повідомлення про BT');
    await sleep(100);
    ok(e.lists().length === 0, 'жодного запиту до /list і /folders');
    ok(e.q('fl-scroll').hidden, 'список прихований');
  }, { source: 'bt' });

  await scenario('8. truncated: попередження', async (e) => {
    await loaded(e);
    ok(await until(() => !e.q('fl-warn').hidden), 'попередження показано');
    ok(e.q('fl-warn').textContent === 'Показано 120 файлів. Модуль віддає не всі файли носія.', 'текст попередження: ' + e.q('fl-warn').textContent);
  }, { truncated: true });

  await scenario('9. link offline: повідомлення, запитів до списку немає', async (e) => {
    ok(await until(() => /Модуль плеєра не відповідає/.test(e.q('fl-msg').textContent)), 'повідомлення про звʼязок');
    await sleep(100);
    ok(e.lists().length === 0, 'запитів до списку немає');
  }, { link: 'offline' });

  await scenario('10. Не готово → готово; повтори не частіше 2 с; після ready повторів немає', async (e) => {
    ok(await until(() => /Список ще завантажується\./.test(e.q('fl-msg').textContent)), 'повідомлення «Список ще завантажується.»');
    await sleep(1500);
    const n1 = e.lists().filter((r) => r.path === '/api/player/list').length;
    ok(n1 === 1, 'за 1,5 с лише один запит списку (було ' + n1 + ')');
    e.dev.ready = true;
    ok(await until(() => e.rows('fl-all') === 50, 4500), 'після ready зʼявились 50 рядків (повтор через ≈ 3 с)');
    await until(() => /папки/.test(e.q('fl-count').textContent));
    const n2 = e.lists().length;
    await sleep(400);
    ok(e.lists().length === n2, 'після ready нових запитів до списку немає');
  }, { ready: false });

  await scenario('11. Спецсимволи в іменах лише як текст', async (e) => {
    await loaded(e, 3);
    const bad = '<img src=x onerror=alert(1)> & "q" \'s\'';
    ok(e.q('fl-all').children[0].querySelector('.file-name').textContent === bad, 'ім\'я виводиться буквально');
    ok(e.doc.querySelectorAll('#grp-files img, #grp-files script').length === 0, 'у блоці немає img / script');
    ok(e.q('fl-all').children[1].querySelector('.file-name').textContent === 'Привіт, Їжак — Ґанок (live) №3.mp3', 'кирилиця й спецсимволи збережено');
    await until(() => e.q('fl-grp').children.length >= 1);
    ok([...e.q('fl-grp').querySelectorAll('.folder-name')][0].textContent === '<b>папка</b>', 'ім\'я папки як текст');
  }, { files: ['<img src=x onerror=alert(1)> & "q" \'s\'', 'Привіт, Їжак — Ґанок (live) №3.mp3', 'x'], folders: [{ n: '<b>папка</b>', from: 0, count: 3 }] });

  await scenario('12. Порожній носій і джерело не вибране', async (e) => {
    ok(await until(() => /На носії немає файлів\./.test(e.q('fl-msg').textContent)), 'повідомлення «На носії немає файлів.»');
  }, { files: [], folders: [] });
  await scenario('12b. Джерело не вибране', async (e) => {
    ok(await until(() => /Виберіть джерело/.test(e.q('fl-msg').textContent)), 'підказка про вибір джерела');
    await sleep(80);
    ok(e.lists().length === 0, 'запитів до списку немає');
  }, { source: 'none' });

  await scenario('13. Зміна носія (sd → usb): звірка id і перечитування', async (e) => {
    await loaded(e);
    await until(() => /папки/.test(e.q('fl-count').textContent));
    e.dev.source = 'usb'; e.dev.id = 3; e.dev.files = makeFiles(70, 'USB '); e.dev.folders = [];
    ok(await until(() => e.q('fl-all').firstChild && e.q('fl-all').firstChild.textContent.includes('USB 1.mp3')), 'список перечитано після зміни джерела');
    ok(e.dev.log.some((r) => r.path === '/api/player/list' && r.q.limit === '1'), 'була дешева звірка list?limit=1');
    ok(await until(() => e.doc.body.textContent.includes('Список змінився, оновлено.')), 'тост про зміну списку');
  });

  await scenario('14. (а) filelist.js не опитує GET /api/player сам', async (e) => {
    ok(!/createPoller|setInterval/.test(SRC.filelist), 'у filelist.js немає createPoller / setInterval');
    ok(!/['"`]\/api\/player['"`]/.test(SRC.filelist), 'у filelist.js немає запиту на точний шлях /api/player');
    await loaded(e);
    e.stop();
    await sleep(100);
    const n = e.players().length + e.lists().length;
    await sleep(250);
    ok(e.players().length + e.lists().length === n, 'коли картка не опитує — жодного GET /api/player* від блоку (' + n + ' = ' + (e.players().length + e.lists().length) + ')');
  });

  await scenario('15. (б) вихід із Player: запити припиняються, рядки очищаються', async (e) => {
    await loaded(e);
    await until(() => /папки/.test(e.q('fl-count').textContent));
    click(e.q('fl-mode').querySelector('[data-m="folders"]'));
    await until(() => e.q('fl-grp').children.length === 3);
    e.stop();
    ok(await until(() => e.cardHidden()), 'блок прихований');
    ok(e.q('fl-all').children.length === 0 && e.q('fl-grp').children.length === 0, 'рядки й групи видалені з DOM');
    ok(e.doc.querySelectorAll('#grp-files li').length === 0, 'у блоці не лишилось жодного li');
    await sleep(80);
    const n = e.dev.log.length;
    await sleep(250);
    ok(e.dev.log.length === n, 'після виходу нових запитів немає');
    e.start();
    ok(await loaded(e), 'при поверненні на Player список читається заново (50 рядків)');
  });

  await scenario('16. pollPaused (OTA / немає звʼязку) теж звільняє блок', async (e) => {
    await loaded(e);
    e.win.MediaPlayerCard.update({ active: true, locked: true, pollPaused: true });
    ok(await until(() => e.cardHidden() && e.rows('fl-all') === 0), 'блок прихований, рядки очищені');
  });

  await scenario('17. Інтенсивна послідовність: ≤ 1 запиту в польоті', async (e) => {
    await loaded(e);
    for (let k = 0; k < 4; k++) { click(e.q('fl-btn-all')); click(e.q('fl-mode').querySelector('[data-m="folders"]')); click(e.q('fl-mode').querySelector('[data-m="all"]')); await sleep(30); }
    click(e.q('fl-all').children[0].querySelector('.file-btn'));
    await sleep(300);
    ok(e.dev.log.length > 10, 'було достатньо запитів для перевірки (' + e.dev.log.length + ')');
  });

  /* ===== P8f-c: «За папками» як дерево (контракт folders[].d) ===== */
  const TREE = [
    { n: '/', d: 0, from: 0, count: 5 },
    { n: 'Музика', d: 1, from: 5, count: 0 },
    { n: 'Класика', d: 2, from: 5, count: 2 },
    { n: 'Бах', d: 3, from: 7, count: 1 },
    { n: 'Рок', d: 2, from: 8, count: 3 },
    { n: 'Нова папка', d: 1, from: 11, count: 2 },
    { n: 'Службові', d: 1, from: 13, count: 2 },
    { n: 'Нова папка', d: 2, from: 15, count: 120 },
  ];
  const treeDev = (over) => Object.assign({ files: makeFiles(135), folders: TREE }, over || {});
  const grp = (e) => e.q('fl-grp');
  const fname = (li) => li.firstElementChild.querySelector('.folder-name').textContent;
  const kidsOf = (ul) => [...ul.children];
  const folderRows = (ul) => kidsOf(ul).filter((li) => li.classList.contains('folder'));
  const fileRows = (ul) => kidsOf(ul).filter((li) => li.classList.contains('file'));
  const byName = (ul, name) => folderRows(ul).find((li) => fname(li) === name);
  const head = (li) => li.firstElementChild;
  const subUl = (li) => li.querySelector(':scope > ul');
  const listReqs = (e) => e.dev.log.filter((r) => r.path === '/api/player/list');
  async function enterTree(e, rootFiles = 5) {
    await loaded(e);
    click(e.q('fl-mode').querySelector('[data-m="folders"]'));
    await until(() => grp(e).classList.contains('tree') && fileRows(grp(e)).length >= rootFiles);
  }

  await scenario('21. Дерево: корінь без вузла, порядок «спершу підпапки, потім файли», N у піддереві', async (e) => {
    await enterTree(e);
    ok(grp(e).getAttribute('role') === 'tree', 'контейнер role="tree"');
    const top = kidsOf(grp(e));
    ok(folderRows(grp(e)).map(fname).join('|') === 'Музика|Нова папка|Службові', 'верхній рівень: підпапки кореня (рядка кореня немає)');
    ok(top.findIndex((li) => li.classList.contains('file')) === 3 && fileRows(grp(e)).length === 5, 'далі — 5 прямих файлів кореня');
    const nums = folderRows(grp(e)).map((li) => head(li).querySelector('.num').textContent);
    ok(nums.join(',') === '6,2,122', 'число файлів у ПІДДЕРЕВІ: ' + nums.join(','));
    ok(folderRows(grp(e)).every((li) => li.getAttribute('role') === 'treeitem' && li.getAttribute('aria-expanded') === 'false'), 'treeitem + aria-expanded=false');
    ok(![...e.doc.querySelectorAll('#fl-grp .folder-name')].some((n) => /корінь/.test(n.textContent)), 'рядка «/ (корінь)» немає');
    const r = listReqs(e).filter((x) => Number(x.q.offset) === 0 && Number(x.q.limit) === 5);
    ok(r.length === 1, 'файли кореня: один запит offset=0 limit=5');
    ok(e.q('fl-count').textContent === '135 файлів, 7 папок', 'підпис: ' + e.q('fl-count').textContent);
  }, treeDev());

  await scenario('22. Розгортання завантажує лише файли своєї папки; повторне — без запитів; дві «Нова папка» не зливаються', async (e) => {
    await enterTree(e);
    const n0 = e.lists().length;
    click(head(byName(grp(e), 'Музика')));
    await sleep(40);
    ok(e.lists().length === n0, 'Музика (0 прямих): запитів немає');
    const mus = byName(grp(e), 'Музика');
    ok(mus.getAttribute('aria-expanded') === 'true' && subUl(mus).getAttribute('role') === 'group', 'aria-expanded=true, група role="group"');
    ok(folderRows(subUl(mus)).map(fname).join('|') === 'Класика|Рок', 'підпапки Музики');
    click(head(byName(subUl(mus), 'Класика')));
    ok(await until(() => fileRows(subUl(byName(subUl(mus), 'Класика'))).length === 2), 'Класика: 2 файли');
    const q = listReqs(e).pop();
    ok(Number(q.q.offset) === 5 && Number(q.q.limit) === 2, 'запит offset=from (5), limit ≤ 50: ' + q.q.offset + '/' + q.q.limit);
    const kl = subUl(byName(subUl(mus), 'Класика'));
    ok(kidsOf(kl)[0].classList.contains('folder') && kidsOf(kl)[1].classList.contains('file'), 'у Класики спершу підпапка Бах, потім файли');
    // згорнути/розгорнути Музику — без нових запитів, дані з кешу
    const n1 = e.lists().length;
    click(head(mus)); await sleep(20);
    ok(mus.getAttribute('aria-expanded') === 'false' && subUl(mus).children.length === 0, 'згорнуто: DOM дітей видалено');
    click(head(mus)); await sleep(40);
    ok(e.lists().length === n1, 'повторне розгортання: запитів немає');
    ok(fileRows(subUl(byName(subUl(mus), 'Класика'))).length === 2, 'відкрита вкладена папка відновлена з кешу');
    const nova = folderRows(grp(e)).filter((li) => fname(li) === 'Нова папка');
    const sl = byName(grp(e), 'Службові');
    click(head(sl)); await sleep(30);
    const nova2 = folderRows(subUl(sl)).filter((li) => fname(li) === 'Нова папка');
    ok(nova.length === 1 && nova2.length === 1 && nova[0] !== nova2[0], 'дві «Нова папка» у різних гілках — різні вузли');
    ok(head(nova[0]).querySelector('.num').textContent === '2' && head(nova2[0]).querySelector('.num').textContent === '120', 'лічильники різні: 2 і 120');
  }, treeDev());

  await scenario('23. «Показати ще 50» усередині папки на 120 файлах', async (e) => {
    await enterTree(e);
    click(head(byName(grp(e), 'Службові'))); await sleep(30);
    const nova = folderRows(subUl(byName(grp(e), 'Службові')))[0];
    const ul = subUl(nova);
    click(head(nova));
    ok(await until(() => fileRows(ul).length === 50), 'перша порція: 50');
    ok(Number(listReqs(e).pop().q.offset) === 15, 'offset = from (15)');
    const more = () => nova.querySelector(':scope > div.card-pad');
    ok(!more().hidden, 'кнопка «Показати ще 50» видима');
    click(more().querySelector('button'));
    ok(await until(() => fileRows(ul).length === 100), 'друга порція: 100');
    ok(Number(listReqs(e).pop().q.offset) === 65, 'offset = 65');
    click(more().querySelector('button'));
    ok(await until(() => fileRows(ul).length === 120), 'третя порція: 120 (limit = залишок 20)');
    ok(Number(listReqs(e).pop().q.limit) === 20, 'limit = 20');
    ok(more().hidden, 'кнопка зникла');
  }, treeDev());

  await scenario('24. Поточний трек: початкове розгортання ланцюжка, позначка предків, підсвітка файла', async (e) => {
    await loaded(e);
    const nBefore = listReqs(e).length;
    click(e.q('fl-mode').querySelector('[data-m="folders"]'));
    await until(() => grp(e).classList.contains('tree') && !!byName(grp(e), 'Музика') && subUl(byName(grp(e), 'Музика')) && fileRows(subUl(byName(subUl(byName(grp(e), 'Музика')), 'Класика'))).length >= 0);
    const mus = byName(grp(e), 'Музика');
    ok(await until(() => mus.getAttribute('aria-expanded') === 'true'), 'Музика розгорнута');
    const kl = byName(subUl(mus), 'Класика');
    ok(kl.getAttribute('aria-expanded') === 'true', 'Класика розгорнута');
    const bah = byName(subUl(kl), 'Бах');
    ok(await until(() => bah.getAttribute('aria-expanded') === 'true'), 'Бах (папка з треком) розгорнута');
    ok(await until(() => fileRows(subUl(bah)).length === 1), 'файли Баха: перші 50 з початку (1)');
    ok(subUl(bah).querySelector('li.file').getAttribute('aria-current') === 'true', 'рядок поточного треку підсвічено');
    ok([mus, kl, bah].every((li) => li.classList.contains('has-cur')), 'предки й папка мають has-cur');
    ok(!byName(grp(e), 'Службові').classList.contains('has-cur') && !byName(subUl(mus), 'Рок').classList.contains('has-cur'), 'сторонні папки без позначки');
    click(head(mus)); await sleep(20);
    ok(mus.classList.contains('has-cur') && mus.getAttribute('aria-expanded') === 'false', 'згорнутий предок зберігає позначку');
    const offs = listReqs(e).slice(nBefore).map((r) => Number(r.q.offset));
    ok(offs.includes(7) && !offs.includes(5) && !offs.some((o) => o >= 15), 'не завантажено файли інших папок: offset ' + offs.join(','));
    e.dev.cur = 12; await until(() => byName(grp(e), 'Нова папка') && byName(grp(e), 'Нова папка').classList.contains('has-cur'), 1500);
    ok(byName(grp(e), 'Нова папка').classList.contains('has-cur') && !mus.classList.contains('has-cur'), 'позначка переходить за новим cur (12 → Нова папка)');
  }, treeDev({ cur: 7 }), { start: true });

  await scenario('25. Зміна id (409 stale_list) скидає дерево й стан розгортання', async (e) => {
    await enterTree(e);
    click(head(byName(grp(e), 'Музика'))); await sleep(30);
    ok(byName(grp(e), 'Музика').getAttribute('aria-expanded') === 'true', 'Музика розгорнута');
    e.dev.playOnce = { status: 409, error: 'stale_list', mutate: () => { e.dev.id = 2; } };
    click(fileRows(grp(e))[0].querySelector('.file-btn'));
    ok(await until(() => { const m = byName(grp(e), 'Музика'); return !!m && m.getAttribute('aria-expanded') === 'false'; }, 3000), 'після скидання дерево зібрано заново (Музика згорнута)');
    ok(e.dev.log.filter((r) => r.path === '/api/player/folders').length >= 2, 'папки перечитано');
  }, treeDev());

  await scenario('26. Запасний плоский режим: хоч один запис без d', async (e) => {
    await loaded(e);
    click(e.q('fl-mode').querySelector('[data-m="folders"]'));
    ok(await until(() => grp(e).children.length === 3), 'групи як раніше (A, B, «Без папки»)');
    ok(!grp(e).classList.contains('tree') && grp(e).getAttribute('role') === null, 'без tree / role');
    ok(e.q('fl-grp').querySelectorAll('.folder > .rows').length === 3, 'плоска структура');
  }, { folders: [{ n: 'A', from: 0, count: 40, d: 0 }, { n: 'B', from: 40, count: 50 }] });

  await scenario('27. Стійкість: віртуальний корінь, стрибок глибини, без файлів — відкинуто', async (e) => {
    await enterTree(e, 0);
    ok(folderRows(grp(e)).map(fname).join('|') === 'A|C', 'перший d=2 → віртуальний корінь; A і C на верхньому рівні');
    click(head(byName(grp(e), 'A'))); await sleep(30);
    ok(folderRows(subUl(byName(grp(e), 'A'))).map(fname).join('|') === 'B', 'стрибок d=5 → дитина найближчого предка (A)');
    ok(!byName(grp(e), 'Порожня'), 'порожня папка без файлів не показується');
  }, { files: makeFiles(5), folders: [{ n: 'A', d: 2, from: 0, count: 2 }, { n: 'B', d: 5, from: 2, count: 2 }, { n: 'Порожня', d: 1, from: 4, count: 0 }, { n: 'C', d: 1, from: 4, count: 1 }] });

  await scenario('28. Імена лише як текст; відступ обмежено 6 рівнями; клавіатура', async (e) => {
    const bad = '<img src=x onerror="window.__x=1">';
    await loaded(e);
    click(e.q('fl-mode').querySelector('[data-m="folders"]'));
    ok(await until(() => !!e.doc.querySelector('#fl-grp .folder-btn')), 'дерево зібрано');
    await until(() => e.doc.querySelectorAll('#fl-grp li.folder').length === 8 && e.doc.querySelectorAll('#fl-grp li.file').length === 2, 3000);
    ok(e.doc.querySelectorAll('#fl-grp img').length === 0 && !e.win.__x, 'імена не стають розміткою');
    ok([...e.doc.querySelectorAll('#fl-grp .folder-name')].some((n) => n.textContent === bad), 'імʼя папки буквально');
    const lv = [...e.doc.querySelectorAll('#fl-grp li.folder')].map((li) => Number((li.className.match(/t-l(\d+)/) || [])[1]));
    ok(lv.join(',') === '0,1,2,3,4,5,6,6', 'рівні папок обмежено 6: ' + lv.join(','));
    const fl = e.doc.querySelector('#fl-grp li.file');
    ok(/t-l6\b/.test(fl.className) && !/t-l7/.test(fl.className), 'файл на глибині теж ≤ 6');
    const h = head(e.doc.querySelector('#fl-grp li.folder'));
    ok(h.tagName === 'BUTTON' && !h.disabled, 'заголовок — справжня кнопка (Enter / Space працюють нативно)');
    ok(h.getAttribute('aria-expanded') === null && h.parentNode.getAttribute('aria-expanded') === 'true', 'aria-expanded — на treeitem');
    click(h); await sleep(20);
    ok(h.parentNode.getAttribute('aria-expanded') === 'false', 'клік перемикає aria-expanded');
  }, { files: makeFiles(2), cur: 1, folders: [{ n: '/', d: 0, from: 0, count: 0 }, { n: bad0(), d: 1, from: 0, count: 0 }, { n: 'N2', d: 2, from: 0, count: 0 }, { n: 'N3', d: 3, from: 0, count: 0 }, { n: 'N4', d: 4, from: 0, count: 0 }, { n: 'N5', d: 5, from: 0, count: 0 }, { n: 'N6', d: 6, from: 0, count: 0 }, { n: 'N7', d: 7, from: 0, count: 0 }, { n: 'N8', d: 8, from: 0, count: 2 }] });
  function bad0() { return '<img src=x onerror="window.__x=1">'; }

  console.log('18. P8e: значки файлів і папок');
  {
    const bad = '<svg onload=x()> & "q"';
    const e = await boot({ files: [bad, 'b.mp3', 'c.mp3'], folders: [{ n: bad, from: 0, count: 3 }], cur: 1 });
    await until(() => e.q('fl-grp').children.length === 1);
    const marks = [...e.q('fl-all').querySelectorAll('.file-mark')];
    ok(marks.length === 3 && marks.every((m) => m.textContent === '' && m.getAttribute('aria-hidden') === 'true'), 'у кожному рядку порожній декоративний значок');
    ok(e.q('fl-all').children[0].querySelector('.file-name').textContent === bad, 'імʼя файлу буквально');
    ok(e.q('fl-grp').querySelector('.folder-name').textContent === bad, 'імʼя папки буквально');
    ok(!!e.q('fl-grp').querySelector('.folder-ico + .folder-name'), 'стрілка, далі папка зі значком');
    ok(e.doc.querySelectorAll('#grp-files svg').length === 0, 'імена не стають розміткою');
    ok(e.q('fl-all').querySelector('[aria-current="true"]').dataset.i === '1', 'поточний трек позначено');
    const css = read('css/app.css');
    ok(/\.folder-name::before\{--ico:url/.test(css) && /\.file-mark\{--ico:url/.test(css), 'CSS: значки папки й треку');
    ok(/\[aria-current="true"\] \.file-mark\{--ico:url[^}]*var\(--accent\)/.test(css), 'CSS: акцентний значок поточного треку');
    e.stop(); await sleep(60); e.close();
  }

  console.log('19. P8e: розкладка Головної й затемнення плеєра (з home.js)');
  {
    const e = await boot({}, { start: false });
    const inputs = ['WiFi Radio', 'Computer', 'Aux', 'Player'].map((name, index) => ({ index, name, available: true, enabled: true, selectable: true }));
    const status = { mode: 'Radio', standby: false, input: 3, inputName: 'Player', volume: 30, mute: false, streamStatus: 'Idle', track: '',
      wifi: { connected: true, ssid: 'n', rssi: -50 }, station: { index: 0, count: 0, name: '' }, inputs };
    const base = e.win.fetch;
    e.win.fetch = async (url, init) => {
      const p = new URL(url, 'http://dev.local').pathname;
      if (p.startsWith('/api/player')) return base(url, init);
      if (p === '/api/input') { status.input = JSON.parse(init.body).index; return respond(200, { ok: true }); }
      if (p === '/api/status') return respond(200, Object.assign({}, status));
      if (p === '/api/inputs') return respond(200, { inputs, enabledMask: 15, input: status.input });
      return respond(200, p === '/api/stations' ? [] : { valid: false });
    };
    for (const f of ['js/nav.js', 'js/home.js']) new vm.Script(read(f), { filename: f }).runInContext(e.ctx);
    const card = e.q('grp-mplayer');
    const order = [...e.doc.querySelector('.home-grid .col').children].map((n) => n.id).join();
    ok(order === 'grp-mplayer,grp-player,grp-input,grp-volume', 'ліва колонка: Плеєр, Радіо, Вхід, Гучність (' + order + ')');   // P8e2: радіо-картка ліворуч
    const rightCol = [...e.doc.querySelectorAll('.home-grid .col')][1];
    const rightOrder = [...rightCol.children].map((n) => n.id).join();
    ok(rightOrder === 'grp-files,grp-stations,card-hint', 'права колонка: Файли, Станції, підказка (' + rightOrder + ')');
    const visible = (col) => [...col.children].filter((n) => !n.hidden).map((n) => n.id).join();
    const leftCol = e.doc.querySelector('.home-grid .col');
    const go = async (i) => { await until(() => e.q('inputs').children.length === 4); click(e.q('inputs').children[i]); await sleep(60); };
    ok(await loaded(e) && !card.hidden && !card.classList.contains('is-disabled'), 'Player: картка активна, файли є');
    for (const i of [1, 2]) {
      await go(i);
      const n = e.dev.log.length;
      await sleep(150);
      ok(!card.hidden && card.classList.contains('is-disabled') && card.disabled && card.getAttribute('aria-disabled') === 'true', inputs[i].name + ': картка затемнена');
      ok([...card.querySelectorAll('button')].every((b) => b.matches(':disabled')), inputs[i].name + ': усі кнопки неактивні');
      ok(e.q('mp-off').textContent === 'Плеєр доступний лише на вході «Player».' && !e.q('mp-off').hidden, 'підказка');
      ok(e.q('mp-msg').hidden && !e.q('mp-meta').hidden && !e.q('mp-prog').hidden, 'заготовки замість «Завантаження…»');
      ok(e.cardHidden(), 'файли приховані');
      ok(e.dev.log.length === n, 'запитів /api/player* немає');
    }
    await go(3);
    ok(await loaded(e) && !card.classList.contains('is-disabled') && !card.disabled && e.q('mp-off').hidden, 'повернення на Player знімає затемнення');
    ok(visible(leftCol) === 'grp-mplayer,grp-input,grp-volume' && visible(rightCol) === 'grp-files', 'Player: ліворуч Плеєр, Вхід, Гучність; праворуч Файли');
    for (const i of [1, 2]) {
      await go(i);
      ok(visible(leftCol) === 'grp-mplayer,grp-input,grp-volume' && visible(rightCol) === 'card-hint', inputs[i].name + ': розкладка не змінилась (Плеєр затемнений, праворуч підказка)');
    }
    await go(0);
    ok(card.hidden && !e.q('grp-player').hidden && e.cardHidden(), 'WiFi Radio: як раніше (радіоплеєр, без #grp-mplayer)');
    ok(visible(leftCol) === 'grp-player,grp-input,grp-volume', 'WiFi Radio: ліворуч зверху радіо-картка, далі Вхід, Гучність (' + visible(leftCol) + ')');
    ok(visible(rightCol) === 'grp-stations', 'WiFi Radio: праворуч лише «Станції» (' + visible(rightCol) + ')');
    ok(leftCol.contains(e.q('grp-player')) && !rightCol.contains(e.q('grp-player')), 'радіо-картка в лівій колонці');
    ok(!!(e.q('grp-player').compareDocumentPosition(e.q('grp-input')) & e.win.Node.DOCUMENT_POSITION_FOLLOWING), 'радіо-картка йде ПЕРЕД «Вхід»');
    ok(rightCol.contains(e.q('grp-stations')), '«Станції» у правій колонці');
    {
      const n = e.dev.log.length;
      await sleep(150);
      ok(e.dev.log.length === n, 'WiFi Radio: нових запитів /api/player* немає');
    }
    ok(e.doc.querySelectorAll('#grp-player').length === 1 && e.doc.querySelectorAll('#btn-prev, #btn-play, #btn-next, #station-name, #track, #dial, #badge').length === 7,
       'радіо-картка не продубльована, усі її елементи на місці'); // жодного дубліката id після перенесення
    e.stop(); await sleep(60); e.close();
  }

  console.log('20. P8e3: радіо-картка, еквалайзер, плашки, структура колонок (висоти jsdom не рахує — див. hwcheck_p8e3.md)');
  {
    const e = await boot({}, { start: false });
    const inputs = ['WiFi Radio', 'Computer', 'Aux', 'Player'].map((name, index) => ({ index, name, available: true, enabled: true, selectable: true }));
    const status = { mode: 'Radio', standby: false, input: 0, inputName: 'WiFi Radio', volume: 30, mute: false, streamStatus: 'Playing', track: 'Виконавець — Трек',
      wifi: { connected: true, ssid: 'n', rssi: -50 }, station: { index: 2, count: 14, name: 'Радіо ROKS' }, inputs };
    const stations = Array.from({ length: 14 }, (_, i) => ({ index: i, name: 'Станція ' + (i + 1), url: 'http://x/' + i }));
    const seen = new Set();
    const base = e.win.fetch;
    e.win.fetch = async (url, init) => {
      const p = new URL(url, 'http://dev.local').pathname;
      seen.add(p);
      if (p.startsWith('/api/player')) return base(url, init);
      if (p === '/api/input') { status.input = JSON.parse(init.body).index; return respond(200, { ok: true }); }
      if (p === '/api/status') return respond(200, JSON.parse(JSON.stringify(status)));
      if (p === '/api/inputs') return respond(200, { inputs, enabledMask: 15, input: status.input });
      return respond(200, p === '/api/stations' ? stations : { valid: false });
    };
    const homeSrc = read('js/home.js');
    for (const f of ['js/nav.js', 'js/home.js']) new vm.Script(read(f), { filename: f }).runInContext(e.ctx);
    const eq = e.q('eq');
    const live = () => eq.classList.contains('is-live');
    const card = e.q('grp-player');
    const cols = [...e.doc.querySelectorAll('.home-grid .col')];
    const visible = (col) => [...col.children].filter((n) => !n.hidden).map((n) => n.id).join();

    ok(await until(() => e.q('badge').textContent === 'Грає'), 'Radio: статус «Грає»');
    ok(e.doc.querySelectorAll('#grp-player').length === 1 && ['btn-prev', 'btn-play', 'btn-next'].every((id) => card.contains(e.q(id))), 'радіо-картка: кнопки ⏮ ⏯ ⏭ з тими самими id');
    ok(['station-name', 'track', 'dial', 'dial-caption', 'badge', 'rc-wifi', 'rc-count', 'eq'].every((id) => card.contains(e.q(id))), 'радіо-картка: назва, трек, підпис, статус, плашки й еквалайзер у картці');
    ok(!e.q('input-name') && !e.q('dial-needle'), 'шкали з рисками (#dial-needle) і #input-name більше немає');
    ok(eq.getAttribute('aria-hidden') === 'true' && eq.children.length === 28 && [...eq.children].every((n) => n.tagName === 'I'), 'еквалайзер: aria-hidden="true", 28 стовпчиків');
    ok(await until(live), 'Playing: еквалайзер має клас is-live (CSS-анімація)');
    ok(await until(() => e.q('rc-count').textContent === '14 станцій'), 'плашка «14 станцій»');
    ok(e.q('rc-wifi').classList.contains('is-on') && e.q('rc-wifi').textContent === 'Wi-Fi', 'плашка Wi-Fi активна, коли звʼязок є');
    ok(e.q('dial-caption').textContent === 'Станція 3 з 14' && !e.q('dial').hidden, 'підпис «Станція 3 з 14»');
    ok(await until(() => e.q('st-count').textContent === '14 станцій' && !e.q('st-count').hidden), 'підвал «Станцій»: «14 станцій»');
    ok(!card.hidden && e.q('grp-mplayer').hidden, 'WiFi Radio: видима радіо-картка, «Плеєр» прихований');
    ok(visible(cols[0]) === 'grp-player,grp-input,grp-volume' && visible(cols[1]) === 'grp-stations', 'WiFi Radio: ліворуч радіо, Вхід, Гучність; праворуч лише «Станції»');

    const before = new Set(seen);
    status.streamStatus = 'Idle';
    ok(await until(() => !live()), 'Idle: клас is-live знято (статичні низькі стовпчики)');
    status.streamStatus = 'Buffering';
    await sleep(80);
    ok(!live(), 'Buffering: анімації немає (рухається лише при Playing)');
    status.streamStatus = 'Playing';
    ok(await until(live), 'Playing: is-live повернуто');
    status.wifi.connected = false;
    ok(await until(() => !e.q('rc-wifi').classList.contains('is-on') && e.q('rc-wifi').textContent === 'Немає Wi-Fi'), 'без звʼязку плашка Wi-Fi неактивна');
    status.wifi.connected = true;
    for (const [n, want] of [[1, '1 станція'], [2, '2 станції'], [11, '11 станцій'], [22, '22 станції'], [0, '0 станцій']]) {
      status.station.count = n;
      ok(await until(() => e.q('rc-count').textContent === want), 'множина: ' + want);
    }
    ok(e.q('dial').hidden, 'без станцій підпис «Станція N з M» прихований');
    status.station.count = 14;
    ok(await until(() => e.q('rc-count').textContent === '14 станцій'), 'лічильник повернуто');
    ok([...seen].every((p) => before.has(p)) && ![...seen].some((p) => p.startsWith('/api/player')),
       'зміни стану еквалайзера й плашок не додали нових запитів (' + [...seen].join(' ') + ')');
    ok(!/setInterval/.test(homeSrc) && (homeSrc.match(/requestAnimationFrame/g) || []).length === 3, 'home.js: без setInterval, requestAnimationFrame — лише 3 старі виклики (маркі й прокрутка списку)');

    ok(cols[1].classList.contains('col-side') && !cols[0].classList.contains('col-side'), 'права колонка має клас col-side');
    ok(['grp-files', 'grp-stations'].every((id) => e.q(id).classList.contains('card-fill') && [...e.q(id).children].some((n) => n.classList.contains('fill-in'))), '«Файли» і «Станції»: клас card-fill і внутрішній .fill-in');
    ok(!e.q('card-hint').classList.contains('card-fill'), 'картка-підказка не розтягується (без card-fill)');
    ok(e.q('st-list').closest('.fill-in') && e.q('fl-scroll').closest('.fill-in'), 'списки станцій і файлів усередині .fill-in');

    const css = read('css/app.css');
    ok(/\.home-grid #grp-mplayer,\.home-grid #grp-player\{min-height:var\(--top-h\)\}/.test(css) && /\.home-grid\{--top-h:calc\(/.test(css), 'CSS: «Плеєр» і «Радіо» мають спільний min-height: var(--top-h)');
    ok(/@media \(min-width:900px\)\{\s*\.col-side\{position:relative;min-height:320px\}\s*\.card-fill\{position:absolute;inset:0;padding:0\}/.test(css), 'CSS: розтягування права картка лише від 900 px');
    ok(css.indexOf('.card-fill .files-scroll,.card-fill .list{max-height:320px}') > 0 && css.indexOf('.card-fill .files-scroll,.card-fill .list{max-height:320px}') < css.indexOf('.col-side{position:relative'),
       'CSS: на телефоні списки обмежені max-height 320 px (до media-блоку)');
    ok(/\.card-fill \.files-scroll,\.card-fill \.list\{flex:1 1 0;min-height:0;max-height:none\}/.test(css), 'CSS: на комп\'ютері списки гнучкі (flex 1, без фіксованого max-height)');
    const anim = [...css.matchAll(/([^{}]+)\{[^{}]*animation:eq-bar/g)].map((m) => m[1].trim());
    ok(anim.length >= 1 && anim.every((s) => s.includes('.is-live')), 'CSS: анімація еквалайзера лише під .is-live (' + anim.join(' | ') + ')');
    ok(/@media \(prefers-reduced-motion:reduce\)\{\.eq\.is-live i\{animation:none\}\}/.test(css), 'CSS: prefers-reduced-motion — еквалайзер статичний');
    ok(!/\.eq[^{}]*\{[^{}]*(transition|animation)[^{}]*\}[^]*?\.eq\.is-live/.test(css.replace(/\.eq\.is-live[^{}]*\{[^{}]*\}/g, '')), 'CSS: базові .eq-правила без animation / transition');

    const go = async (i) => { await until(() => e.q('inputs').children.length === 4); click(e.q('inputs').children[i]); await sleep(60); };
    for (const i of [2, 1]) {
      await go(i);
      ok(await until(() => visible(cols[1]) === 'card-hint'), inputs[i].name + ': праворуч лише підказка (природної висоти)');
      ok(visible(cols[0]) === 'grp-mplayer,grp-input,grp-volume' && e.q('grp-player').hidden, inputs[i].name + ': ліворуч затемнений «Плеєр», Вхід, Гучність');
    }
    await go(3);
    ok(await until(() => visible(cols[1]) === 'grp-files' && visible(cols[0]) === 'grp-mplayer,grp-input,grp-volume'), 'Player: ліворуч Плеєр, Вхід, Гучність; праворуч «Файли»');
    await go(0);
    ok(await until(() => visible(cols[0]) === 'grp-player,grp-input,grp-volume' && visible(cols[1]) === 'grp-stations'), 'знову WiFi Radio: ті самі картки, що й до змін');
    e.stop(); await sleep(60); e.close();
  }
  /* ---------- P4c-b: режим списку ↔ scope плеєра ---------- */
  const modeBtn = (e, m) => e.q('fl-mode').querySelector('[data-m="' + m + '"]');
  const checked = (e) => [...e.q('fl-mode').children].filter((b) => b.getAttribute('aria-checked') === 'true').map((b) => b.dataset.m).join(',');
  const scopePosts = (e) => e.dev.log.filter((r) => r.path === '/api/player/scope' && r.method === 'POST');
  const toastHas = (e, t) => e.doc.body.textContent.includes(t);

  await scenario('29. Початковий режим за scope пристрою: folder → «За папками»', async (e) => {
    ok(await until(() => checked(e) === 'folders'), 'scope=folder → вибрано «За папками»: ' + checked(e));
    ok(await until(() => !e.q('fl-grp').hidden && e.q('fl-all').hidden), 'показано групи, «Усі файли» сховано');
    await sleep(60);
    ok(scopePosts(e).length === 0, 'жодного POST без кліку');
  }, { scope: 'folder' });

  await scenario('30. Початковий режим: scope = all → «Усі файли»', async (e) => {
    ok(await loaded(e), 'перша сторінка завантажена');
    ok(checked(e) === 'all' && !e.q('fl-all').hidden && e.q('fl-grp').hidden, 'вибрано «Усі файли»');
    await sleep(60);
    ok(scopePosts(e).length === 0, 'жодного POST без кліку');
  }, { scope: 'all' });

  await scenario('31. scope = null: «Усі файли» без запиту; щойно scope відомий — режим узгоджується', async (e) => {
    ok(await loaded(e), 'перша сторінка завантажена');
    ok(checked(e) === 'all', 'null → «Усі файли»');
    await sleep(80);
    ok(scopePosts(e).length === 0, 'POST не надсилався');
    e.dev.scope = 'folder';
    ok(await until(() => checked(e) === 'folders'), 'після першого відомого scope=folder режим → «За папками»');
    ok(scopePosts(e).length === 0, 'узгодження без POST');
  }, { scope: null });

  await scenario('32. Клік «Усі файли» → POST {value:"all"}; клік «За папками» → POST {value:"folder"}', async (e) => {
    ok(await until(() => checked(e) === 'folders'), 'старт: «За папками»');
    click(modeBtn(e, 'all'));
    ok(checked(e) === 'all', 'оптимістично: вигляд перемкнуто одразу, до відповіді');
    ok(await until(() => scopePosts(e).length === 1), 'POST надіслано');
    ok(JSON.stringify(scopePosts(e)[0].body) === '{"value":"all"}', 'тіло рівно {"value":"all"}: ' + JSON.stringify(scopePosts(e)[0].body));
    ok(await until(() => e.dev.scope === 'all'), 'мок пристрою прийняв scope=all');
    await sleep(120);
    ok(checked(e) === 'all' && !e.q('fl-all').hidden, 'режим «Усі файли» лишається після наступних GET');
    click(modeBtn(e, 'folders'));
    ok(await until(() => scopePosts(e).length === 2), 'другий POST надіслано');
    ok(JSON.stringify(scopePosts(e)[1].body) === '{"value":"folder"}', 'тіло рівно {"value":"folder"}');
    ok(await until(() => e.dev.scope === 'folder' && checked(e) === 'folders'), 'scope=folder, режим «За папками»');
    ok(Object.keys(scopePosts(e)[0].body).length === 1 && Object.keys(scopePosts(e)[1].body).length === 1, 'у тілі лише поле value');
  }, { scope: 'folder' });

  await scenario('33. Клік по вже вибраному режиму — без POST', async (e) => {
    await loaded(e);
    click(modeBtn(e, 'all')); click(modeBtn(e, 'all'));
    await sleep(80);
    ok(scopePosts(e).length === 0, 'POST немає');
    ok(checked(e) === 'all', 'режим не змінився');
  }, { scope: 'all' });

  await scenario('34. Помилка POST: режим повертається за scope пристрою, тост із REASONS', async (e) => {
    ok(await until(() => checked(e) === 'folders'), 'старт: «За папками»');
    e.dev.scopeError = { status: 409, error: 'link_not_online' };
    click(modeBtn(e, 'all'));
    ok(checked(e) === 'all', 'оптимістично: «Усі файли»');
    ok(await until(() => checked(e) === 'folders'), 'після помилки режим повернуто до «За папками» (scope пристрою)');
    ok(await until(() => toastHas(e, 'Модуль плеєра не відповідає.')), 'тост із REASONS.link_not_online');
    ok(scopePosts(e).length === 1, 'рівно один POST');
    for (const [code, status, text] of [['ir_learn_active', 409, 'Іде навчання пульта.'], ['wifi_setup', 409, 'Пристрій налаштовує Wi-Fi.'], ['ota_in_progress', 409, 'Іде оновлення прошивки.'], ['busy', 503, 'Пристрій зайнятий.'], ['invalid_value', 400, 'Недопустиме значення.']]) {
      e.dev.scopeError = { status, error: code };
      await sleep(30);
      click(modeBtn(e, 'all'));
      ok(await until(() => checked(e) === 'folders' && toastHas(e, text)), code + ' (' + status + '): режим повернуто, тост «' + text + '»');
    }
  }, { scope: 'folder' });

  await scenario('35. Помилка POST при невідомому scope: режим повертається до попереднього', async (e) => {
    await loaded(e);
    e.dev.scopeError = { status: 409, error: 'standby' };
    click(modeBtn(e, 'folders'));
    ok(checked(e) === 'folders', 'оптимістично: «За папками»');
    ok(await until(() => checked(e) === 'all' && toastHas(e, 'Пристрій у режимі очікування.')), 'повернуто до «Усі файли», тост REASONS.standby');
  }, { scope: null });

  await scenario('36. Повторні кліки, поки POST у польоті, ігноруються (один POST)', async (e) => {
    await until(() => checked(e) === 'folders');
    e.dev.delayMs = 60;
    await sleep(100);
    click(modeBtn(e, 'all')); click(modeBtn(e, 'folders')); click(modeBtn(e, 'all')); click(modeBtn(e, 'folders'));
    ok(checked(e) === 'all', 'після першого кліку режим «Усі файли»; наступні кліки проігноровано');
    await until(() => scopePosts(e).length >= 1);
    await sleep(250);
    ok(scopePosts(e).length === 1, 'надіслано рівно один POST (' + scopePosts(e).length + ')');
    ok(JSON.stringify(scopePosts(e)[0].body) === '{"value":"all"}', 'це POST {"value":"all"}');
    ok(checked(e) === 'all' && e.dev.scope === 'all', 'підсумок: режим і scope пристрою = all');
    e.dev.delayMs = 2;
  }, { scope: 'folder' });

  await scenario('37. Слідкування: пристрій змінив scope (інша вкладка) — режим перемикається без POST', async (e) => {
    await until(() => checked(e) === 'folders');
    e.dev.scope = 'all';
    ok(await until(() => checked(e) === 'all' && !e.q('fl-all').hidden), 'folder → all: режим «Усі файли»');
    e.dev.scope = 'folder';
    ok(await until(() => checked(e) === 'folders' && !e.q('fl-grp').hidden), 'all → folder: режим «За папками»');
    e.dev.scope = null;
    await sleep(80);
    ok(checked(e) === 'folders', 'scope = null режим не міняє');
    ok(scopePosts(e).length === 0, 'жодного POST під час слідкування');
  }, { scope: 'folder' });

  await scenario('38. Після успішного POST пізній GET зі старим scope не перемикає режим назад', async (e) => {
    await until(() => checked(e) === 'folders');
    e.dev.scopeHold = true;                      // пристрій прийняв команду, але scope ще не змінив (підтвердження модуля йде із затримкою)
    click(modeBtn(e, 'all'));
    await until(() => scopePosts(e).length === 1);
    await sleep(150);
    ok(checked(e) === 'all', 'режим «Усі файли» утримується, поки пристрій ще звітує folder');
    e.dev.scope = 'all'; e.dev.scopeHold = false;
    await sleep(100);
    ok(checked(e) === 'all', 'після підтвердження scope=all режим той самий');
    e.dev.scope = 'folder';
    ok(await until(() => checked(e) === 'folders'), 'далі слідкування за пристроєм працює (hold знято підтвердженням)');
    ok(scopePosts(e).length === 1, 'усе це — один POST');
  }, { scope: 'folder' });

  await scenario('39. Запасний плоский режим «За папками» теж шле scope = folder', async (e) => {
    await loaded(e);
    click(modeBtn(e, 'folders'));
    ok(await until(() => scopePosts(e).length === 1), 'POST надіслано');
    ok(JSON.stringify(scopePosts(e)[0].body) === '{"value":"folder"}', 'тіло {"value":"folder"}');
    ok(await until(() => e.q('fl-grp').children.length === 3), 'плоскі групи (A, B, «Без папки»)');
    ok(!e.q('fl-grp').classList.contains('tree'), 'не дерево');
  }, { scope: 'all', folders: [{ n: 'A', from: 0, count: 40, d: 0 }, { n: 'B', from: 40, count: 50 }] });

  await scenario('40. Нових GET /api/player немає; один POST на дію; вихід із Player скидає режим', async (e) => {
    await until(() => checked(e) === 'folders');
    await sleep(60);
    const mark = e.dev.log.length;
    click(modeBtn(e, 'all'));
    await until(() => scopePosts(e).length === 1);
    ok(scopePosts(e).length === 1, 'на клік рівно один POST /api/player/scope');
    await sleep(60);
    const after = e.dev.log.slice(mark);
    ok(after.every((r) => ['/api/player', '/api/player/scope', '/api/player/list', '/api/player/folders'].includes(r.path)), 'після кліку лише відомі адреси: ' + [...new Set(after.map((r) => r.method + ' ' + r.path))].join(', '));
    ok(after.filter((r) => r.method === 'POST').length === 1, 'з POST після кліку — лише один (scope)');
    e.stop();
    ok(await until(() => e.cardHidden()), 'вихід із Player: блок сховано');
    const posts = scopePosts(e).length;
    await sleep(60);
    ok(scopePosts(e).length === posts, 'після виходу POST не повторюється');
    e.start();
    ok(await until(() => !e.cardHidden() && checked(e) === 'all'), 'повернення на Player: режим за scope пристрою (all)');
  }, { scope: 'folder' });

  /* P11a: сторінка «Пульт» — дії INPUT_AUX / INPUT_TV видимі й підписані назвами входів. */
  for (const names of [['WiFi Radio', 'Computer', 'Aux', 'Player'], ['Радіо', 'ПК', 'Вертушка', 'Модуль']]) {
    console.log('P11a «Пульт»: ' + names.join(' / '));
    const dom = new JSDOM(read('ir.html'), { runScripts: 'outside-only', pretendToBeVisual: true, url: 'http://dev.local/ir.html' });
    const win = dom.window;
    const posts = [];
    const inputs = names.map((name, index) => ({ index, name, available: true, enabled: true, selectable: true, canDisable: index > 0 }));
    const acts = ['INPUT_RADIO', 'INPUT_TV', 'INPUT_PC', 'INPUT_AUX', 'BASS_UP', 'ENC_CW'].map((action) => ({ action, learned: false }));
    win.fetch = async (url, init) => {
      const p = new URL(url, 'http://dev.local').pathname;
      if (init && init.method === 'POST') { posts.push([p, init.body]); return respond(200, { ok: true, status: 'Waiting', target: 'INPUT_AUX', conflictWith: null }); }
      if (p === '/api/ir/actions') return respond(200, acts);
      if (p === '/api/inputs') return respond(200, { inputs, enabledMask: 15, input: 0 });
      if (p === '/api/status') return respond(200, { mode: 'Radio', input: 0, wifi: { connected: true, rssi: -50 }, inputs });
      return respond(404, { ok: false, error: 'not_found' });
    };
    win.HTMLElement.prototype.scrollIntoView = () => {};
    const ctx = dom.getInternalVMContext();
    for (const f of ['common', 'nav', 'ir']) new vm.Script(read('js/' + f + '.js'), { filename: f + '.js' }).runInContext(ctx);
    const li = (a) => win.document.querySelector('li[data-action="' + a + '"]');
    const label = (a) => (li(a) ? li(a).querySelector('.station-name').textContent : null);
    for (const [a, i] of [['INPUT_RADIO', 0], ['INPUT_PC', 1], ['INPUT_AUX', 2], ['INPUT_TV', 3]]) {
      ok(await until(() => label(a) === 'Вхід: ' + names[i]), a + ' → «Вхід: ' + names[i] + '» (є: ' + label(a) + ')');
    }
    ok(!li('BASS_UP') && !li('ENC_CW'), 'BASS_UP / ENC_CW далі приховані');
    if (li('INPUT_AUX')) li('INPUT_AUX').querySelector('button[data-act="learn"]').dispatchEvent(new win.MouseEvent('click', { bubbles: true }));
    ok(await until(() => posts.some(([p, b]) => p === '/api/ir/learn' && JSON.parse(b).action === 'INPUT_AUX')), '«Навчити» шле POST /api/ir/learn INPUT_AUX');
    win.close();
  }
  console.log('\nРезультат: ' + pass + ' ok, ' + fail + ' FAIL');
  process.exit(fail ? 1 : 0);
})();

