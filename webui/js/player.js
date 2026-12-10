'use strict';
/* Картка «Плеєр» media-модуля на «Головній» (P4b; web_api.md §18). Підключається ПЕРЕД home.js, після common.js і nav.js.
   Залежить від common.js: api, el, setText, setAttr, setIcon, toast, ApiError.
   home.js лише повідомляє, коли картка потрібна: MediaPlayerCard.update({ active, locked, pollPaused }); усе інше — тут.
   Опитування GET /api/player — власне (не createPoller), бо потрібні: не більше ОДНОГО запиту в польоті, відкладення 3 → 5 → 10 с
   при помилці, зупинка на прихованій вкладці й на не-Player входах, один позачерговий запит після команди.
   Усе, що прийшло від пристрою (теги треку, імʼя BT), вставляється ЛИШЕ через textContent (setText / el). */
(() => {
  const MEDIA_CFG = {
    inputIndex: 3,                      // вхід Player (inputs_cfg::kPlayer)
    pollMs: 1000,                       // період GET /api/player
    backoffMs: [3000, 5000, 10000],     // відкладення після помилок поспіль (остання — стеля)
    timeoutMs: 2500,                    // тайм-аут GET (менший за період відкладення, більший за типову відповідь)
    cmdTimeoutMs: 4000,                 // тайм-аут POST-команд
    afterCmdMs: 300,                    // пауза перед позачерговим GET після команди (модуль не підтверджує команди, §18.2)
    staleMs: 10000,                     // скільки без відповіді екстраполювати позицію, далі позиція стоїть
    errShowMs: 3000,                    // скільки показувати рядок помилки модуля
  };

  /* ---------- Тексти й мапи (ОДНЕ місце) ---------- */
  const LINK_UI = {                     // link -> [підпис, клас бейджа]
    online: ['Онлайн', 'badge-ok'],
    offline: ['Немає звʼязку', 'badge-warn'],
    handshake: ['Немає звʼязку', 'badge-warn'],
    incompatible: ['Несумісна версія модуля', 'badge-warn'],
  };
  const LINK_TEXT = {                   // повідомлення в тілі картки, коли link ≠ online
    offline: 'Модуль плеєра не відповідає. Перевірте живлення й кабель UART.',
    handshake: 'Модуль плеєра не відповідає. Перевірте живлення й кабель UART.',
    incompatible: 'Версія модуля несумісна з пристроєм.',
  };
  const SOURCES = [['sd', 'SD'], ['usb', 'USB'], ['bt', 'BT']];
  /* Режими повтору (web_api.md §18.1): off — вимкнено, all — увесь список, one — поточний трек (UART REP 0 / 2 / 1).
     Відповідність слів числам REP робить прошивка (P4a); на слух не перевірена — якщо поведінка інша, міняти ЛИШЕ тут. */
  const REPEAT_NEXT = { off: 'all', all: 'one', one: 'off' };
  const REPEAT_LABEL = { off: '\u21bb Repeat', all: '\u21bb Repeat \u00b7 всі', one: '\u21bb Repeat \u00b7 трек' };
  const REPEAT_ARIA = { off: 'Повтор: вимкнено', all: 'Повтор: усі треки', one: 'Повтор: поточний трек' };
  const SHUFFLE_ARIA = { true: 'Випадковий порядок: увімкнено', false: 'Випадковий порядок: вимкнено' };
  const ERR_CODE_TEXT = {               // errCode модуля (UART_CONTRACT.md розд. 5) -> текст
    unknown_cmd: 'Модуль не розпізнав команду',
    bad_arg: 'Некоректний параметр команди',
    bad_state: 'Команда зараз недоступна',
    no_media: 'Немає носія',
    read_fail: 'Помилка читання носія',
    decode_fail: 'Помилка декодування треку',
    too_many_files: 'Забагато файлів на носії',
    not_implemented: 'Модуль цього не підтримує',
    bt_fail: 'Помилка Bluetooth',
  };
  const ERR_CODE_FALLBACK = 'Помилка модуля';
  const HTTP_ERR_TEXT = {               // error у відповіді API (web_api.md §1.2, §18.2) -> текст
    standby: 'Пристрій у режимі очікування',
    not_player_input: 'Активний інший вхід',
    link_not_online: 'Модуль плеєра не відповідає',
    busy: 'Пристрій зайнятий, спробуйте ще раз',
    ota_in_progress: 'Триває оновлення прошивки',
    ir_learn_active: 'Триває навчання пульта',
    wifi_setup: 'Пристрій налаштовує Wi-Fi',
    network: 'Немає звʼязку з пристроєм',
    timeout: 'Пристрій не відповів',
  };
  const HTTP_ERR_FALLBACK = 'Помилка';
  const TXT = {
    loading: 'Завантаження…',
    pickSource: 'Виберіть джерело: SD, USB або BT.',
    scan: 'Сканування носія…',
    noMedia: 'Немає носія',
    btIdle: 'Телефон не підключено',
    btPairing: 'Очікування парування…',
    none: '\u2014',
    timeUnknown: '--:--',
  };

  const has = (o, k) => Object.prototype.hasOwnProperty.call(o, k);
  const g = (id) => document.getElementById(id);
  const ui = {
    card: g('grp-mplayer'), link: g('mp-link'), src: g('mp-src'), meta: g('mp-meta'), title: g('mp-title'), artist: g('mp-artist'),
    count: g('mp-count'), prog: g('mp-prog'), bar: g('mp-bar'), fill: g('mp-fill'), pos: g('mp-pos'), dur: g('mp-dur'),
    msg: g('mp-msg'), err: g('mp-err'), off: g('mp-off'),
    prev: g('mp-prev'), play: g('mp-play'), next: g('mp-next'), shuf: g('mp-shuf'), rep: g('mp-rep'),
  };
  if (!ui.card) return;                 // сторінка без картки (інша сторінка підключила файл) — нічого не робимо

  /* ---------- Стан ---------- */
  const S = {
    active: false,        // вхід Player активний і сторінка його показує
    locked: false,        // OTA / навчання IR / Wi-Fi setup: команди вимкнено
    idle: false,          // P8e: інший зовнішній вхід — картка видима, але затемнена
    data: null,           // остання нормалізована відповідь GET /api/player
    rxAt: 0,              // Date.now() моменту її отримання
    cmdBusy: false,       // триває POST-команда
    errBase: null,        // errCount, від якого рахуємо «зміну»; null = перезняти на наступній онлайн-відповіді
    errTimer: null,
  };
  const P = { on: false, timer: null, busy: false, again: false, fails: 0, tick: null };

  /* P8c: слухачі стану для блоку «Файли» (js/filelist.js). fn(стан) після КОЖНОЇ прийнятої відповіді GET /api/player;
     fn(null) — опитування зупинене (вихід із Player, standby, OTA, немає звʼязку). Нових запитів і таймерів немає. */
  const listeners = [];
  const pub = (d) => ({ link: d.link, active: d.active, source: d.source, state: d.state, cur: d.cur });
  function emit(p) {
    listeners.forEach((fn) => { try { fn(p); } catch (_) { /* помилка слухача не ламає картку */ } });
  }

  /* ---------- Дані ---------- */
  /* Відповідь -> звичайний обʼєкт із типами, що не ламають рендер. Повертає null, якщо форма не та. */
  function norm(d) {
    if (!d || typeof d !== 'object' || typeof d.link !== 'string') return null;
    const s = (v) => (typeof v === 'string' ? v : '');
    const n = (v) => (typeof v === 'number' && isFinite(v) && v > 0 ? v : 0);
    return {
      active: d.active === true, link: d.link, source: s(d.source) || 'none', state: s(d.state) || 'idle',
      shuffle: d.shuffle === true, repeat: has(REPEAT_NEXT, d.repeat) ? d.repeat : 'off',
      sd: d.sd === true, usb: d.usb === true, bt: s(d.bt), btName: s(d.btName),
      cur: Number.isInteger(d.cur) ? d.cur : -1,
      track: n(d.track), total: n(d.total), posMs: n(d.posMs), durMs: n(d.durMs), ageMs: n(d.ageMs),
      errCount: n(d.errCount), errCode: s(d.errCode), artist: s(d.artist), title: s(d.title),
    };
  }

  /* Позиція зараз (мс): posMs + час з моменту прийому + ageMs, лише при state = play (на паузі ageMs росте без обмеження — не додаємо);
     після staleMs без відповіді позиція не росте далі; зверху — durMs, якщо він відомий. */
  function posNow() {
    const d = S.data;
    if (!d) return 0;
    let p = d.posMs;
    if (d.state === 'play') p += Math.min(Date.now() - S.rxAt, MEDIA_CFG.staleMs) + d.ageMs;
    if (d.durMs > 0) p = Math.min(p, d.durMs);
    return Math.max(0, p);
  }
  /* «мм:сс» (хвилини без обмеження зверху, як на екрані пристрою). */
  function fmtTime(ms) {
    const t = Math.floor(ms / 1000), m = Math.floor(t / 60), s = t % 60;
    return String(m).padStart(2, '0') + ':' + String(s).padStart(2, '0');
  }

  /* ---------- Помилка модуля (за ЗМІНОЮ errCount) ---------- */
  function showErr(text) {
    setText(ui.err, text);
    ui.err.hidden = false;
    clearTimeout(S.errTimer);
    S.errTimer = setTimeout(() => { ui.err.hidden = true; S.errTimer = null; }, MEDIA_CFG.errShowMs);
  }
  function clearErr() {
    clearTimeout(S.errTimer);
    S.errTimer = null;
    ui.err.hidden = true;
  }
  function checkModuleError(d) {
    if (d.link !== 'online' || !d.active) { S.errBase = null; return; }   // поза онлайном модуль звітує нулями: наступну онлайн-відповідь беремо за базу
    if (S.errBase === null) { S.errBase = d.errCount; return; }
    if (d.errCount > S.errBase) showErr(has(ERR_CODE_TEXT, d.errCode) ? ERR_CODE_TEXT[d.errCode] : ERR_CODE_FALLBACK);
    S.errBase = d.errCount;                                               // зменшення (перезапуск модуля) теж перебазовує
  }

  /* ---------- Рендер ---------- */
  const canControl = () => !!S.data && S.data.link === 'online' && S.data.active && !S.locked;

  function renderProgress() {
    const d = S.data;
    if (!d || ui.prog.hidden) return;
    const pos = posNow();
    setText(ui.pos, fmtTime(pos));
    const hasDur = d.durMs > 0;
    if (hasDur) {
      setText(ui.dur, fmtTime(d.durMs));
      const pct = Math.min(100, (pos / d.durMs) * 100).toFixed(1) + '%';
      if (ui.fill.style.width !== pct) ui.fill.style.width = pct;
      setAttr(ui.bar, 'aria-valuemax', Math.floor(d.durMs / 1000));
      setAttr(ui.bar, 'aria-valuenow', Math.floor(pos / 1000));
    }
  }

  function setMsg(text, warn) {
    ui.msg.hidden = !text;
    setText(ui.msg, text || '');
    const c = 'mp-msg ' + (warn ? 'is-warn' : 'hint');
    if (ui.msg.className !== c) ui.msg.className = c;
  }

  function render() {
    const d = S.data;
    const online = !!d && d.link === 'online';
    const live = online && d.active;
    const ctl = canControl();

    // --- Статус лінку ---
    let label = '…', cls = 'badge badge-muted';
    if (d) {
      const u = LINK_UI[d.link];
      label = u ? u[0] : 'Невідомий стан';
      cls = 'badge ' + (u ? u[1] : 'badge-warn');
    }
    setText(ui.link, label);
    if (ui.link.className !== cls) ui.link.className = cls;

    // --- Джерело ---
    const sourceNow = live ? d.source : 'none';
    [...ui.src.children].forEach((b) => {
      const s = b.dataset.s;
      setAttr(b, 'aria-checked', s === sourceNow);
      const media = s === 'sd' ? !!d && d.sd : s === 'usb' ? !!d && d.usb : true;      // BT клікабельний завжди
      b.disabled = !ctl || !media;
      if (s === 'bt') {
        const name = live && d.bt === 'connected' && d.btName ? ' \u00b7 ' + d.btName : '';
        setText(b, 'BT' + name);
      }
    });

    // --- Тіло: метадані, прогрес, повідомлення ---
    const noMedia = live && ((d.source === 'sd' && !d.sd) || (d.source === 'usb' && !d.usb));
    const btIdle = live && d.source === 'bt' && d.bt !== 'connected';
    const showMeta = live;
    const showProg = live && d.source !== 'none' && !noMedia && !btIdle;
    ui.meta.hidden = !showMeta && !!d;
    ui.prog.hidden = !showProg && !!d;
    if (!d) {                          // P8e: порожні заготовки (затемнена картка / завантаження) — висота не стрибає
      setText(ui.title, TXT.none); setText(ui.artist, ''); ui.count.hidden = true;
      setText(ui.pos, TXT.timeUnknown); setText(ui.dur, TXT.timeUnknown);
      ui.dur.hidden = false; ui.bar.hidden = false; ui.fill.style.width = '0';
      setAttr(ui.bar, 'aria-valuenow', 0);
      ui.prog.classList.remove('is-paused');
    }

    if (showMeta) {
      const empty = d.source === 'none' || noMedia || btIdle;
      setText(ui.title, !empty && d.title ? d.title : TXT.none);
      setText(ui.artist, noMedia ? TXT.noMedia : btIdle ? (d.bt === 'pairing' ? TXT.btPairing : TXT.btIdle) : empty ? '' : d.artist);
      const showCount = !empty && d.total > 0;
      ui.count.hidden = !showCount;
      if (showCount) setText(ui.count, d.track + ' / ' + d.total);
    }
    if (showProg) {
      ui.dur.hidden = !(d.durMs > 0);
      ui.bar.hidden = !(d.durMs > 0);
      ui.prog.classList.toggle('is-paused', d.state !== 'play');
      if (!(d.durMs > 0)) { setText(ui.dur, TXT.timeUnknown); }
    }

    ui.link.hidden = S.idle;
    if (S.idle) setMsg('', false);
    else if (!d) setMsg(TXT.loading, false);
    else if (d.link !== 'online') setMsg(LINK_TEXT[d.link] || LINK_TEXT.offline, true);
    else if (!d.active) setMsg('', false);
    else if (d.source === 'none') setMsg(TXT.pickSource, false);
    else if (d.state === 'scan') setMsg(TXT.scan, false);
    else setMsg('', false);

    // --- Керування ---
    const playing = live && d.state === 'play';
    setIcon(ui.play, playing ? 'pause' : 'play');
    setAttr(ui.play, 'aria-label', playing ? 'Пауза' : 'Грати');
    [ui.prev, ui.play, ui.next, ui.shuf, ui.rep].forEach((b) => { b.disabled = !ctl; });
    const shuf = live && d.shuffle;
    setAttr(ui.shuf, 'aria-pressed', shuf);
    setAttr(ui.shuf, 'aria-label', SHUFFLE_ARIA[shuf]);
    const rep = live ? d.repeat : 'off';
    setText(ui.rep, REPEAT_LABEL[rep]);
    setAttr(ui.rep, 'aria-pressed', rep !== 'off');
    setAttr(ui.rep, 'aria-label', REPEAT_ARIA[rep]);

    renderProgress();
  }

  /* ---------- Опитування ---------- */
  function schedule(ms) {
    clearTimeout(P.timer);
    P.timer = setTimeout(tick, ms);
  }
  async function tick() {
    P.timer = null;
    if (!P.on || document.hidden || P.busy) return;
    P.busy = true;
    let ok = false;
    try {
      const d = norm(await api.get('/api/player', MEDIA_CFG.timeoutMs));
      if (!d) throw new Error('bad_response');
      if (P.on) {                                  // відповідь, що прийшла вже після виходу з Player, відкидаємо
        S.data = d;
        S.rxAt = Date.now();
        checkModuleError(d);
        render();
        emit(pub(d));
      }
      ok = true;
    } catch (e) {
      ok = false;
    }
    P.busy = false;
    P.fails = ok ? 0 : P.fails + 1;
    if (!P.on || document.hidden) return;          // продовжить visibilitychange / setPolling
    if (P.again) { P.again = false; schedule(MEDIA_CFG.afterCmdMs); return; }
    schedule(ok ? MEDIA_CFG.pollMs : MEDIA_CFG.backoffMs[Math.min(P.fails - 1, MEDIA_CFG.backoffMs.length - 1)]);
  }
  /* Позачерговий запит після команди: замінює черговий таймер (без подвоєння); якщо запит уже в польоті — ще один після нього. */
  function pollSoon(ms) {
    if (!P.on || document.hidden) return;
    if (P.busy) { P.again = true; return; }
    schedule(ms);
  }
  function setPolling(on) {
    if (on === P.on) return;
    P.on = on;
    clearTimeout(P.timer);
    P.timer = null;
    P.again = false;
    P.fails = 0;
    clearInterval(P.tick);
    P.tick = null;
    if (!on) return;
    P.tick = setInterval(() => { if (!document.hidden) renderProgress(); }, 1000);
    if (!document.hidden) schedule(0);
  }
  document.addEventListener('visibilitychange', () => {
    if (!P.on) return;
    if (document.hidden) { clearTimeout(P.timer); P.timer = null; } else if (!P.busy) { schedule(0); }
  });

  /* ---------- Команди ---------- */
  function cmdErrorText(e) {
    if (e instanceof ApiError) {
      const k = e.code || e.reason;
      if (typeof k === 'string' && has(HTTP_ERR_TEXT, k)) return HTTP_ERR_TEXT[k];
    }
    return HTTP_ERR_FALLBACK;
  }
  async function send(path, body) {
    if (S.cmdBusy || !canControl()) return;
    S.cmdBusy = true;
    try {
      await api.post(path, body, MEDIA_CFG.cmdTimeoutMs);
      pollSoon(MEDIA_CFG.afterCmdMs);              // «ok» = команду прийнято в чергу модуля; результат — у наступному GET
    } catch (e) {
      toast(cmdErrorText(e), 'error');
      pollSoon(0);                                 // стан міг змінитися (standby, інший вхід, зник модуль)
    }
    S.cmdBusy = false;
  }

  ui.prev.addEventListener('click', () => send('/api/player/cmd', { cmd: 'prev' }));
  ui.play.addEventListener('click', () => send('/api/player/cmd', { cmd: 'toggle' }));
  ui.next.addEventListener('click', () => send('/api/player/cmd', { cmd: 'next' }));
  ui.shuf.addEventListener('click', () => { if (S.data) send('/api/player/shuffle', { value: !S.data.shuffle }); });
  ui.rep.addEventListener('click', () => { if (S.data) send('/api/player/repeat', { value: REPEAT_NEXT[S.data.repeat] }); });

  ui.src.replaceChildren(...SOURCES.map(([s, text]) => el('button', { type: 'button', role: 'radio', 'data-s': s, 'aria-checked': 'false' }, text)));
  ui.src.addEventListener('click', (ev) => {
    const b = ev.target.closest('button[data-s]');
    if (!b || b.disabled || !S.data || S.data.source === b.dataset.s) return;     // повторний вибір поточного джерела нічого не робить
    send('/api/player/source', { source: b.dataset.s });
  });

  /* ---------- Звʼязок із home.js ---------- */
  /* P8e: o.idle + o.idleText — показати затемнену неактивну картку з підказкою (без опитування).
     o.active — вхід Player активний і пристрій не в standby; o.locked — керування заблоковане (OTA / IR / Wi-Fi setup / немає звʼязку);
     o.pollPaused — не опитувати (OTA, немає звʼязку з пристроєм). */
  function update(o) {
    const active = !!(o && o.active);
    S.locked = !!(o && o.locked);
    if (active !== S.active) {
      S.active = active;
      if (!active) {                               // вихід із Player: усе забуваємо, щоб при поверненні не блимали старі дані
        S.data = null; S.errBase = null; S.cmdBusy = false;
        clearErr();
      }
    }
    S.idle = !active && !!(o && o.idle);
    ui.card.hidden = !(active || S.idle);
    ui.card.classList.toggle('is-disabled', S.idle);
    if (S.idle) ui.card.setAttribute('aria-disabled', 'true'); else ui.card.removeAttribute('aria-disabled');
    ui.off.hidden = !S.idle;
    if (S.idle) setText(ui.off, o.idleText || '');
    ui.card.disabled = S.locked || S.idle;      // disabled fieldset: без кліків і фокусу
    const wasOn = P.on;
    setPolling(active && !(o && o.pollPaused));
    if (wasOn && !P.on) emit(null);
    render();
  }

  /* onState(fn): підписка (повтор останнього стану, якщо він уже є); refresh(): позачерговий GET /api/player
     через наявне опитування (той самий механізм, що й після команди) — другого опитування немає. */
  function onState(fn) {
    if (typeof fn !== 'function') return;
    listeners.push(fn);
    if (P.on && S.data) { try { fn(pub(S.data)); } catch (_) { /* ігноруємо */ } }
  }
  function refresh() { pollSoon(MEDIA_CFG.afterCmdMs); }

  window.MediaPlayerCard = { inputIndex: MEDIA_CFG.inputIndex, update, onState, refresh };
  render();
})();
