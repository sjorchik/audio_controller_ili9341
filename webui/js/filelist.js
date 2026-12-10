'use strict';
/* Блок «Файли» на «Головній» (P8c; web_api.md §18.1, §20). Підключається ПІСЛЯ player.js (і common.js), перед home.js.
   Логіка списку перенесена зі сторінки P8b (files.js). Власного опитування GET /api/player тут НЕМАЄ:
   стан (link, active, source, state, cur) приходить від картки плеєра через MediaPlayerCard.onState(fn);
   fn(null) = вхід Player неактивний / опитування зупинене → запити припиняються, рядки з DOM прибираються, блок ховається.
   Список (/list, /folders) періодично НЕ опитується: перша сторінка перечитується лише поки ready = false (не частіше retryMs).
   Не більше ОДНОГО запиту до /api/player* у польоті: одна черга api.* + послідовні await; нові запити не стартують, поки йде попередній.
   Усе, що прийшло від пристрою (імена файлів і папок), вставляється ЛИШЕ через el() / textContent. */
(() => {
  const CFG = {
    pageSize: 50,          // limit списку (максимум за контрактом)
    timeoutMs: 6000,       // GET list / folders
    playTimeoutMs: 4000,
    retryMs: 3000,         // не частіше за це повторюємо перше завантаження (ready = false, помилка)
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
    card: g('grp-files'), mode: g('fl-mode'), warn: g('fl-warn'), msg: g('fl-msg'), scroll: g('fl-scroll'),
    all: g('fl-all'), moreAll: g('fl-more'), btnAll: g('fl-btn-all'), grp: g('fl-grp'), count: g('fl-count'),
  };
  if (!ui.card) return;                           // сторінка без блоку — нічого не робимо
  const MPC = window.MediaPlayerCard;
  if (!MPC || typeof MPC.onState !== 'function') return;

  let P = null;              // останній стан від картки плеєра; null = Player неактивний
  let L = null;              // {id, truncated, total}; null = список не завантажено
  let F = null;              // {folders}; null = папки не завантажено
  let groups = [];           // групи режиму «За папками»
  let mode = 'all';
  let gen = 0;               // «покоління» списку: запізнілі відповіді відкидаємо
  let allNext = 0, allDone = false;
  let busy = false, playing = false, lastPlay = 0;
  let check = false;         // треба звірити id списку (змінилось джерело / скан / зв'язок)
  let note = false;          // після перезавантаження показати «Список змінився, оновлено.»
  let nextTry = 0;           // не раніше цього моменту повторювати перше завантаження
  let shownCur = null;

  /* ---------- Дані ---------- */
  const okItem = (it) => !!it && Number.isInteger(it.i) && it.i >= 0 && typeof it.n === 'string';

  function reset() {
    gen++; L = null; F = null; groups = []; allNext = 0; allDone = false; shownCur = null; check = false; nextTry = 0;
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
    if (!d || !d.ready) { if (my === gen) nextTry = Date.now() + CFG.retryMs; return; }   // ще не готово: повтор не раніше retryMs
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
        el('span', { class: 'file-mark', 'aria-hidden': 'true' }),          // P8e: значок малює CSS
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
    ui.card.hidden = !P;
    if (!P) return;
    const online = P.link === 'online';
    let msg = '';
    if (!online) msg = LINK_MSG[P.link] || LINK_MSG.offline;
    else if (P.source === 'bt') msg = 'Для Bluetooth списку файлів немає.';
    else if (P.source === 'none') msg = 'Виберіть джерело: SD, USB або BT.';
    else if (!L) msg = 'Список ще завантажується.';
    else if (L.total === 0) msg = 'На носії немає файлів.';
    const show = msg === '';
    const wait = show && mode === 'folders' && !F;
    const text = msg || (wait ? 'Завантаження папок…' : '');
    ui.msg.hidden = !text;
    setText(ui.msg, text);

    ui.warn.hidden = !(show && L.truncated);
    if (show && L.truncated) setText(ui.warn, 'Показано ' + L.total + ' файлів. Модуль віддає не всі файли носія.');
    ui.count.hidden = !show;
    if (show) setText(ui.count, noun(L.total, FILES) + (F ? ', ' + noun(F.folders, FOLDERS) : ''));
    [...ui.mode.children].forEach((b) => setAttr(b, 'aria-checked', b.dataset.m === mode));
    ui.mode.hidden = !show;

    ui.scroll.hidden = !show;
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
      MPC.refresh();                                          // cur покаже наступний GET /api/player (його робить картка плеєра)
    } catch (e) {
      if (e instanceof ApiError && (e.code === 'stale_list' || e.reason === 'stale_list')) { changed(); MPC.refresh(); }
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

  /* ---------- Стан від картки плеєра ---------- */
  /* Один крок завантаження за виклик (виклики приходять від опитування картки; свого таймера немає). */
  async function step() {
    if (busy || !P || P.link !== 'online' || P.source === 'bt' || P.source === 'none') return;
    if (!L && Date.now() < nextTry) return;
    busy = true;
    const my = gen;
    try {
      if (!L) await loadFirst();
      else if (check) await recheck();
      else if (!F) await loadFolders(gen);
    } catch (e) {
      if (my === gen) nextTry = Date.now() + CFG.retryMs;      // збій: повтор не раніше retryMs; помилка без тосту (фонове завантаження)
    }
    busy = false;
    markCur(); render();
  }

  /* Вихід із Player / зупинка опитування: запити припиняються (запізнілі відповіді відкидає gen), рядки з DOM прибираються. */
  function release() {
    P = null; note = false; mode = 'all';
    reset();
    render();
  }

  function onPlayerState(p) {
    if (!p) { release(); return; }
    const prev = P;
    P = { link: p.link, active: p.active === true, source: p.source, state: p.state, cur: Number.isInteger(p.cur) ? p.cur : -1 };
    if (prev && L && (prev.source !== P.source || prev.link !== P.link || (prev.state === 'scan' && P.state !== 'scan'))) check = true;
    markCur(); render();
    step();
  }

  MPC.onState(onPlayerState);
  render();
})();
