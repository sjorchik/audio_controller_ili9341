'use strict';
/* Сторінка «Файли» (P8b; web_api.md §18.1, §20). Залежить від common.js і nav.js.
   Правила: не більше ОДНОГО запиту до /api/player* у польоті (api.* — одна черга + послідовна логіка тут);
   поточний файл `cur` — лише з GET /api/player (раз на pollMs), локально не вгадується.
   Усе, що прийшло від пристрою (імена файлів і папок), вставляється ЛИШЕ через el() / textContent. */
(() => {
  const CFG = {
    pollMs: 3000,          // GET /api/player (і повтор списку, поки не ready); не частіше 3 с
    playerTimeoutMs: 2500,
    pageSize: 50,          // limit списку (максимум за контрактом)
    timeoutMs: 6000,       // GET list / folders
    playTimeoutMs: 4000,
    afterPlayMs: 400,      // пауза перед позачерговим GET /api/player після playfile
    playGapMs: 350,        // playfile частіше ніж раз на ≈300 мс дає 503 busy
    maxFolderPages: 40,
  };
  const LINK_MSG = {
    offline: 'Модуль плеєра не відповідає. Перевірте живлення й кабель UART.',
    handshake: 'Модуль плеєра не відповідає. Перевірте живлення й кабель UART.',
    incompatible: 'Версія модуля плеєра несумісна з пристроєм.',
  };
  const FILES = ['файл', 'файли', 'файлів'];
  const FOLDERS = ['папка', 'папки', 'папок'];
  const noun = (n, w) => n + ' ' + (n % 100 > 10 && n % 100 < 20 ? w[2] : n % 10 === 1 ? w[0] : n % 10 > 1 && n % 10 < 5 ? w[1] : w[2]);

  const g = (id) => document.getElementById(id);
  const ui = {
    card: g('card'), src: g('src'), srcHint: g('src-hint'), warn: g('warn'), bar: g('bar'), mode: g('mode'),
    count: g('count'), msg: g('msg'), all: g('all'), moreAll: g('more-all'), btnAll: g('btn-all'), grp: g('grp'),
  };

  let P = null;              // GET /api/player (нормалізований)
  let L = null;              // {id, truncated, total}; null = список не завантажено
  let F = null;              // {folders, tail}; null = папки не завантажено
  let groups = [];           // групи режиму «За папками»
  let mode = 'all';
  let gen = 0;               // «покоління» списку: запізнілі відповіді відкидаємо
  let allNext = 0, allDone = false;
  let busy = false, playing = false, lastPlay = 0;
  let check = false;         // треба звірити id списку (змінилось джерело / скан / зв'язок)
  let note = false;          // після перезавантаження показати «Список змінився, оновлено.»
  let shownCur = null;

  /* ---------- Дані ---------- */
  function norm(d) {
    if (!d || typeof d !== 'object' || typeof d.link !== 'string') return null;
    return {
      link: d.link, active: d.active === true,
      source: typeof d.source === 'string' ? d.source : 'none',
      state: typeof d.state === 'string' ? d.state : 'idle',
      cur: Number.isInteger(d.cur) ? d.cur : -1,
    };
  }
  const okItem = (it) => !!it && Number.isInteger(it.i) && it.i >= 0 && typeof it.n === 'string';

  function reset() {
    gen++; L = null; F = null; groups = []; allNext = 0; allDone = false; shownCur = null; check = false;
    ui.all.replaceChildren(); ui.grp.replaceChildren();
  }
  function changed() { note = true; reset(); render(); }

  async function fetchList(offset, limit) {
    const my = gen;
    const d = await api.get('/api/player/list?offset=' + offset + '&limit=' + limit, CFG.timeoutMs);
    if (my !== gen) return null;
    if (!d || typeof d.id !== 'number' || !Array.isArray(d.items)) throw new ApiError(200, null, 'bad_response');
    if (L && (!d.ready || d.id !== L.id)) { changed(); return null; }
    return d;
  }

  async function loadFirst() {
    const my = gen;
    const d = await fetchList(0, CFG.pageSize);
    if (!d || !d.ready) return;                       // ще не готово: повтор на наступному тіку
    L = { id: d.id, truncated: d.truncated === true, total: Number.isInteger(d.total) ? d.total : 0 };
    addRows(ui.all, d.items);
    allNext = d.items.length;
    allDone = allNext === 0 || allNext >= L.total;
    if (note) { note = false; toast('Список змінився, оновлено.', 'info'); }
    render();
    await loadFolders(my);
  }

  async function loadFolders(my) {
    const list = [];
    let off = 0;
    for (let p = 0; p < CFG.maxFolderPages; p++) {
      const d = await api.get('/api/player/folders?offset=' + off + '&limit=' + CFG.pageSize, CFG.timeoutMs);
      if (my !== gen) return;
      if (!d || !Array.isArray(d.folders)) throw new ApiError(200, null, 'bad_response');
      if (!d.ready || d.id !== L.id) { changed(); return; }
      d.folders.forEach((f) => {
        if (f && Number.isInteger(f.from) && Number.isInteger(f.count) && f.from >= 0 && f.from < L.total && f.count > 0) {
          list.push({ name: f.n === '/' ? '/ (корінь)' : String(f.n || ''), from: f.from, count: Math.min(f.count, L.total - f.from) });
        }
      });
      off += d.folders.length;
      if (!d.folders.length || off >= d.total) break;
    }
    let end = 0;
    list.forEach((f) => { end = Math.max(end, f.from + f.count); });
    F = { folders: list.length };
    if (end < L.total) list.push({ name: 'Без папки', from: end, count: L.total - end });   // хвіст без папки
    groups = list.map(mkGroup);
    ui.grp.replaceChildren(...groups.map((x) => x.li));
    render();
  }

  /* Звірка id списку (дешевий запит limit=1) після зміни джерела / сканування / повернення зв'язку. */
  async function recheck() {
    check = false;
    const my = gen;
    const d = await api.get('/api/player/list?offset=0&limit=1', CFG.timeoutMs);
    if (my !== gen) return;
    if (!d || typeof d.id !== 'number') throw new ApiError(200, null, 'bad_response');
    if (!d.ready || d.id !== L.id) { changed(); if (d.ready) await loadFirst(); }
  }

  /* ---------- Рендер ---------- */
  function makeRow(it) {
    const li = el('li', { class: 'station file', 'data-i': it.i },
      el('button', { type: 'button', class: 'file-btn', title: it.n },
        el('span', { class: 'idx num' }, it.i + 1),
        el('span', { class: 'file-mark', 'aria-hidden': 'true' }, '\u25b6'),
        el('span', { class: 'file-name' }, it.n)));
    if (P && it.i === P.cur) li.setAttribute('aria-current', 'true');
    return li;
  }
  function addRows(ul, items) {
    const frag = document.createDocumentFragment();
    items.forEach((it) => { if (okItem(it)) frag.append(makeRow(it)); });
    ul.append(frag);
  }

  function mkGroup(o) {
    const gr = Object.assign({ loaded: 0, open: false, done: false }, o);
    gr.ico = el('span', { class: 'folder-ico', 'aria-hidden': 'true' }, '\u25b8');
    gr.head = el('button', { type: 'button', class: 'folder-btn', 'aria-expanded': 'false' },
      gr.ico, el('span', { class: 'folder-name' }, o.name), el('span', { class: 'muted num' }, noun(o.count, FILES)));
    gr.ul = el('ul', { class: 'station-list rows', hidden: true });
    gr.btn = el('button', { type: 'button', class: 'btn', 'data-more': true }, 'Показати ще 50');
    gr.more = el('div', { class: 'card-pad', hidden: true }, gr.btn);
    gr.li = el('li', { class: 'folder' }, gr.head, gr.ul, gr.more);
    return gr;
  }

  function markCur() {
    const cur = P ? P.cur : -1;
    if (cur === shownCur) return;
    shownCur = cur;
    ui.card.querySelectorAll('li.file[aria-current]').forEach((n) => n.removeAttribute('aria-current'));
    if (cur >= 0) ui.card.querySelectorAll('li.file[data-i="' + cur + '"]').forEach((n) => n.setAttribute('aria-current', 'true'));
  }

  function render() {
    const online = !!P && P.link === 'online';
    const live = online && P.active;
    const srcNow = live ? P.source : 'none';
    [...ui.src.children].forEach((b) => setAttr(b, 'aria-checked', b.dataset.s === srcNow));
    ui.srcHint.hidden = !(online && !P.active);

    let msg = '';
    if (!P) msg = 'Завантаження…';
    else if (!online) msg = LINK_MSG[P.link] || LINK_MSG.offline;
    else if (live && P.source === 'bt') msg = 'Для Bluetooth списку файлів немає.';
    else if (!L) msg = 'Список ще завантажується.';
    else if (L.total === 0) msg = 'На носії немає файлів.';
    const show = msg === '';
    const wait = show && mode === 'folders' && !F;
    const text = msg || (wait ? 'Завантаження папок…' : '');
    ui.msg.hidden = !text;
    setText(ui.msg, text);

    ui.warn.hidden = !(show && L.truncated);
    if (show && L.truncated) setText(ui.warn, 'Показано ' + L.total + ' файлів. Модуль віддає не всі файли носія.');
    ui.bar.hidden = !show;
    if (show) setText(ui.count, noun(L.total, FILES) + (F ? ', ' + noun(F.folders, FOLDERS) : ''));
    [...ui.mode.children].forEach((b) => setAttr(b, 'aria-checked', b.dataset.m === mode));

    ui.all.hidden = !show || mode !== 'all';
    ui.moreAll.hidden = ui.all.hidden || allDone;
    ui.btnAll.disabled = busy;
    ui.grp.hidden = !show || mode !== 'folders' || !F;
    groups.forEach((gr) => {
      gr.more.hidden = !(gr.open && !gr.done);
      gr.btn.disabled = busy;
    });
  }

  /* ---------- Дії ---------- */
  async function moreAll() {
    if (busy || !L || allDone) return;
    busy = true; render();
    try {
      const d = await fetchList(allNext, CFG.pageSize);
      if (d) {
        addRows(ui.all, d.items);
        allNext += d.items.length;
        if (!d.items.length || allNext >= L.total) allDone = true;
      }
    } catch (e) { toast(errorText(e), 'error'); }
    busy = false; render();
  }

  async function moreGroup(gr) {
    if (busy || !L || !gr || gr.done) return;
    busy = true; render();
    try {
      const d = await fetchList(gr.from + gr.loaded, Math.min(CFG.pageSize, gr.count - gr.loaded));
      if (d) {
        addRows(gr.ul, d.items.filter((it) => okItem(it) && it.i >= gr.from && it.i < gr.from + gr.count));
        gr.loaded += d.items.length;
        if (!d.items.length || gr.loaded >= gr.count) gr.done = true;
      }
    } catch (e) { toast(errorText(e), 'error'); }
    busy = false; render();
  }

  function toggle(gr) {
    if (!gr) return;
    gr.open = !gr.open;
    setAttr(gr.head, 'aria-expanded', gr.open);
    setText(gr.ico, gr.open ? '\u25be' : '\u25b8');
    gr.ul.hidden = !gr.open;
    if (gr.open && gr.loaded === 0) moreGroup(gr); else render();
  }

  async function play(i) {
    const now = Date.now();
    if (playing || !L || now - lastPlay < CFG.playGapMs) return;
    playing = true; lastPlay = now;
    try {
      await api.post('/api/player/playfile', { index: i, id: L.id }, CFG.playTimeoutMs);
      setTimeout(() => poller.now(), CFG.afterPlayMs);        // cur покаже наступний GET /api/player
    } catch (e) {
      if (e instanceof ApiError && (e.code === 'stale_list' || e.reason === 'stale_list')) { changed(); poller.now(); }
      else {
        toast(errorText(e), 'error');
        if (e instanceof ApiError && e.code === 'list_not_ready') check = true;
      }
    }
    playing = false;
  }

  ui.card.addEventListener('click', (ev) => {
    const t = ev.target;
    const f = t.closest('.file-btn');
    if (f) { play(Number(f.parentNode.dataset.i)); return; }
    const h = t.closest('.folder-btn');
    if (h) { toggle(groups.find((x) => x.head === h)); return; }
    const m = t.closest('button[data-more]');
    if (m) { if (m === ui.btnAll) moreAll(); else moreGroup(groups.find((x) => x.btn === m)); }
  });
  ui.mode.addEventListener('click', (ev) => {
    const b = ev.target.closest('button[data-m]');
    if (!b) return;
    mode = b.dataset.m;
    render();
  });
  ui.src.replaceChildren(...[['sd', 'SD'], ['usb', 'USB'], ['bt', 'BT']].map(([s, text]) =>
    el('button', { type: 'button', role: 'radio', 'data-s': s, 'aria-checked': 'false', tabindex: '-1' }, text)));

  /* ---------- Опитування ---------- */
  async function tick() {
    const d = norm(await api.get('/api/player', CFG.playerTimeoutMs));
    if (!d) throw new Error('bad_response');
    const prev = P;
    P = d;
    if (prev && L && (prev.source !== d.source || prev.link !== d.link || (prev.state === 'scan' && d.state !== 'scan'))) check = true;
    markCur(); render();
    if (d.link !== 'online' || (d.active && d.source === 'bt')) return;
    try {
      if (!L) await loadFirst();
      else if (check) await recheck();
      else if (!F) await loadFolders(gen);
    } catch (e) {
      if (e instanceof ApiError && (e.code === 'network' || e.code === 'timeout')) throw e;     // збій звʼязку — у пулер; решту повторимо на наступному тіку
    }
    markCur(); render();
  }
  const poller = createPoller(tick, { intervalMs: CFG.pollMs });

  initShell('files');
  render();
  poller.start();
})();
