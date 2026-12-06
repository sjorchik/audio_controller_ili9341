'use strict';
/* Сторінка «Налаштування» (Prompt 23). Залежить від common.js і nav.js.
   Лише конфігурація пристрою (звук — на «Аудіо»). Назви входів — масив рівно з CONFIG.inputCount (4) елементів; яскравість і
   displayFlipped — окремі POST /api/settings (P51a: тип процесора й тембр прибрано).
   Блок «Входи» (V3): у кожному рядку — галочка активації входу (POST /api/inputs) і повзунок чутливості VU
   (GET / POST /api/vu, web_api.md §15). Блок Wi-Fi — короткий підсумок поточної мережі; керування мережами —
   сторінка «Wi-Fi» (Prompt 29b).
   Картка «Погода й місто» (W3; web_api.md §17): стан GET /api/weather читається один раз (при відкритті, після вибору / видалення,
   за кнопкою «Оновити»), пошук міста — POST /api/weather/search + опитування GET /api/weather/search лише під час пошуку. */
/* Картка «Плеєр» (P5b; web_api.md §18–19) — блок P5B-BEGIN … P5B-END. */
(() => {
  const g = (id) => document.getElementById(id);
  const ui = {
    wifi: g('wifi'), grp: g('grp'), names: g('names'), btnNames: g('btn-names'),
    bright: g('bright'), brightOut: g('bright-out'), flip: g('flip'), wifiRows: g('wifi-rows'),
    inputsList: g('inputs-list'), inputsLoad: g('inputs-load'),
    wxGrp: g('wx-grp'),
  };
  const CTRL = /[\u0000-\u001f\u007f]/;
  const MODES = { OtaUpdate: 'Іде оновлення прошивки', IrLearn: 'Іде навчання пульта', WifiSetup: 'Пристрій налаштовує Wi-Fi' };
  const isNum = (n) => typeof n === 'number' && isFinite(n);
  const PLAYER_INPUT = 3;     // P4b: вхід Player (inputs_cfg::kPlayer); VU на екрані плеєра немає, тож повзунок чутливості для нього приховано
  const WX_LOW_MEM_TEXT = 'Недостатньо памʼяті на цьому вході \u2014 спробуйте ще раз або перемкніть пристрій на інший вхід (на радіо вільної памʼяті найменше).';

  let st = null;              // /api/status
  let cfg = null;             // /api/settings (збережені значення)
  let busy = false;           // триває збереження назв
  let flipBusy = false;       // триває запит перемикача: опитування його не чіпає
  let loadingCfg = false;
  let cfgFailed = false;
  let vu = null;              // {minDb, maxDb, stepDb, vals[CONFIG.inputCount]} з GET /api/vu; null = ще не прочитано
  let vuLoading = false;
  let vuFailed = false;
  const hideTimers = {};

  /* ---------- Дрібні помічники ---------- */
  function saved(key) {                                  // короткий «Збережено» біля поля
    const n = document.querySelector('[data-saved="' + key + '"]');
    if (!n) return;
    n.hidden = false;
    clearTimeout(hideTimers[key]);
    hideTimers[key] = setTimeout(() => { n.hidden = true; }, CONFIG.savedMs);
  }
  function setErr(f, t) {
    f.err.hidden = !t;
    setText(f.err, t);
    setAttr(f.input, 'aria-invalid', t ? 'true' : 'false');
  }
  function updCount(f) {
    const n = byteLength(f.input.value.trim());
    setText(f.cnt, n + ' / ' + CONFIG.inputNameMaxBytes + ' байт');
    f.cnt.className = (n > CONFIG.inputNameMaxBytes ? 'field-error' : 'hint') + ' num';
  }
  async function run(fn) {
    if (busy) return;
    busy = true; render();
    try { await fn(); } catch (e) { toast(errorText(e), 'error'); }
    busy = false; render();
  }

  /* ---------- Назви входів ---------- */
  const INPUT_LABELS = ['Вхід 0 · інтернет-радіо', 'Вхід 1', 'Вхід 2', 'Вхід 3'];
  const fields = Array.from({ length: CONFIG.inputCount }, (_, i) => {
    const input = el('input', { class: 'input', type: 'text', id: 'in-' + i, autocomplete: 'off', spellcheck: 'false',
      placeholder: CONFIG.inputDefaultNames[i] || '' });
    const cnt = el('small', { class: 'hint num' });
    const err = el('div', { class: 'field-error', role: 'alert', hidden: true });
    const wrap = el('div', { class: 'field' },
      el('label', { for: 'in-' + i }, INPUT_LABELS[i] || 'Вхід ' + i), input, cnt, err);
    const f = { input, cnt, err, wrap, stored: '' };
    input.addEventListener('input', () => { updCount(f); setErr(f, ''); });
    ui.names.append(wrap);
    return f;
  });

  /* Дзеркало серверної валідації: байти UTF-8, не порожньо, без керівних символів. */
  function validateName(v) {
    if (!v) return 'Введіть назву.';
    if (CTRL.test(v)) return 'Назва містить керівні символи.';
    if (byteLength(v) > CONFIG.inputNameMaxBytes) {
      return 'Назва задовга: максимум ' + CONFIG.inputNameMaxBytes + ' байт (кирилична літера = 2 байти).';
    }
    return '';
  }

  function showNameErrors(e) {
    let shown = false;
    const list = e instanceof ApiError && Array.isArray(e.data.errors) ? e.data.errors : [];
    list.forEach((x) => {
      if (x.field === 'inputNames' && typeof x.index === 'number' && fields[x.index]) {
        setErr(fields[x.index], errorText(new ApiError(400, x, x.code)) + ' Максимум ' + (x.maxBytes || CONFIG.inputNameMaxBytes) + ' байт.');
        shown = true;
      }
    });
    if (!shown) toast(errorText(e), 'error');
  }

  async function saveNames() {
    if (busy || !cfg) return;
    const arr = new Array(CONFIG.inputCount).fill(null);  // рівно CONFIG.inputCount елементів; null = не змінювати (web_api.md §3.2)
    let any = false, bad = false;
    fields.forEach((f, i) => {
      setErr(f, '');
      const v = f.input.value.trim();
      const e = validateName(v);
      if (e) { setErr(f, e); if (!bad) f.input.focus(); bad = true; return; }
      f.input.value = v; updCount(f);
      if (v !== f.stored) { arr[i] = v; any = true; }
    });
    if (bad) return;
    if (!any) { toast('Назви не змінилися.'); return; }
    await run(async () => {
      try {
        await api.post('/api/settings', { inputNames: arr }, CONFIG.stationsWriteTimeoutMs);
        saved('names');
      } catch (e) { showNameErrors(e); }
      await loadSettings();
      loadInputs().catch(() => {});                       // назви в блоці «Входи» теж оновити
    });
  }
  ui.btnNames.addEventListener('click', saveNames);

  /* ---------- Входи + чутливість VU (V3; web_api.md §12, §15) ---------- */
  let inputsBusy = false;     // триває POST /api/inputs: галочки заблоковані, checked не перезаписується
  const fmtVu = (v) => fmtSigned(v) + ' дБ';
  // Чутливість активного входу недоступна в standby (409 standby з POST /api/vu).
  const sensLocked = (i) => !!st && i === st.input && (st.standby === true || st.mode === 'Standby');

  const inRows = Array.from({ length: CONFIG.inputCount }, (_, i) => {
    const box = el('input', { type: 'checkbox', id: 'inen-' + i });
    const name = el('span');
    const note = el('p', { class: 'hint', hidden: true });
    const out = el('output', { class: 'param-val num' }, fmtVu(0));
    const input = el('input', { class: 'slider slider-c', type: 'range', min: CONFIG.vuSensMinDb, max: CONFIG.vuSensMaxDb,
      step: CONFIG.vuSensStepDb, value: 0, 'aria-label': 'Чутливість VU: вхід ' + (i + 1) });
    const zero = el('button', { class: 'btn btn-zero', type: 'button', 'aria-label': 'Скинути чутливість VU' }, '0');
    const r = { box, name, note, input, out, zero, wrap: null, ctl: null, set: null };
    r.ctl = createSlider(input, {
      send: async (v) => applyVu(await api.setVu(v, i), i),
      onInput: (v) => setText(out, fmtVu(v)),
      onFail: () => renderInputsCard(),
    });
    r.set = (v) => {
      v = clamp(v, Number(input.min), Number(input.max));
      input.value = v; setText(out, fmtVu(v));
      r.ctl.send(v);
    };
    zero.addEventListener('click', () => r.set(0));
    box.addEventListener('change', () => toggleInput(i, box.checked));
    r.sens = el('div', { class: 'param-row' }, input, out, zero);   // P4b: блок повзунка VU (для Player приховується)
    r.wrap = el('div', { class: 'param in-row', hidden: true },
      el('label', { class: 'switch' }, box, name),
      r.sens,
      note);
    ui.inputsList.append(r.wrap);
    return r;
  });

  function renderInputsCard() {
    const d = getInputs();
    ui.inputsLoad.hidden = !!d;
    inRows.forEach((r, i) => {
      const x = d && d.inputs.find((v) => v.index === i);
      r.wrap.hidden = !x;
      if (!x) return;
      const radio = i === 0;
      const active = !!st && st.input === i;
      const avail = x.available !== false;

      // Галочка активації (як раніше)
      setText(r.name, x.name || CONFIG.inputDefaultNames[i] || 'Вхід ' + i);
      if (!inputsBusy) r.box.checked = radio ? true : x.enabled !== false;
      r.box.disabled = radio || x.canDisable === false || !avail || inputsBusy;

      // Повзунок чутливості VU
      if (vu) {
        setAttr(r.input, 'min', vu.minDb);             // min / max / step — ПЕРЕД value
        setAttr(r.input, 'max', vu.maxDb);
        setAttr(r.input, 'step', vu.stepDb);
        if (!r.ctl.held()) { r.input.value = vu.vals[i]; setText(r.out, fmtVu(vu.vals[i])); }
      }
      const player = i === PLAYER_INPUT;                // P4b: профіль і NVS не чіпаємо, повзунок лише не показуємо
      r.sens.hidden = player;
      const off = !vu || sensLocked(i);
      r.input.disabled = off;
      r.zero.disabled = off;

      // Пояснення: лише там, де воно справді потрібне
      const notes = [];
      if (radio) notes.push('Радіо завжди доступне.');
      else if (!avail) notes.push('Вхід апаратно недоступний.');
      if (player) notes.push('Для плеєра VU не показується, тож чутливість не налаштовується.');
      if (vu && !active && !player) notes.push('Не активний вхід: чутливість діє після перемикання на нього.');
      if (sensLocked(i) && !player) notes.push('У режимі очікування чутливість активного входу не змінюється.');
      setText(r.note, notes.join(' '));
      r.note.hidden = !notes.length;
    });
    if (d) followHash();                                  // W3: доскрол до #city, коли список входів уже займає своє місце
  }

  function applyVu(d, i) {
    if (vu && d && isNum(d.sensitivityDb) && (!isNum(d.input) || d.input === i)) vu.vals[i] = d.sensitivityDb;
    renderInputsCard();
  }

  function applyVuState(d) {
    if (!d || !Array.isArray(d.inputs)) throw new ApiError(200, null, 'bad_response');
    const vals = new Array(CONFIG.inputCount).fill(0);
    d.inputs.forEach((x) => {
      if (x && isNum(x.index) && x.index >= 0 && x.index < CONFIG.inputCount && isNum(x.sensitivityDb)) {
        vals[x.index] = x.sensitivityDb;
      }
    });
    vu = {
      minDb: isNum(d.minDb) ? d.minDb : CONFIG.vuSensMinDb,
      maxDb: isNum(d.maxDb) ? d.maxDb : CONFIG.vuSensMaxDb,
      stepDb: isNum(d.stepDb) && d.stepDb > 0 ? d.stepDb : CONFIG.vuSensStepDb,
      vals,
    };
  }

  async function loadVu() {
    if (vuLoading) return;
    vuLoading = true;
    try {
      applyVuState(await api.get('/api/vu'));
      vuFailed = false;
    } catch (e) {
      if (!vuFailed) toast('Чутливість VU: ' + errorText(e), 'error');
      vuFailed = true;
    }
    vuLoading = false;
    renderInputsCard();
  }

  async function toggleInput(i, want) {
    if (inputsBusy) return;
    const wasActive = !want && !!st && st.input === i;
    inputsBusy = true; renderInputsCard();
    try {
      await setInputEnabled(i, want);
      saved('inputs');
      if (wasActive) toast('Активний вхід вимкнено: пристрій перемкнувся на радіо.', 'ok');
    } catch (e) {
      toast(errorText(e), 'error');                       // 409 / 400 / 503: галочка повернеться зі збереженого стану
    }
    inputsBusy = false;
    renderInputsCard();
    poller.now();
  }

  /* ---------- Дисплей ---------- */
  const brightCtl = createSlider(ui.bright, {
    send: async (v) => { await api.post('/api/settings', { brightness: v }); if (st) st.brightness = v; saved('bright'); },
    onInput: (v) => setText(ui.brightOut, v + '%'),
    onFail: () => render(),
  });
  ui.flip.addEventListener('change', async () => {
    const want = ui.flip.checked;
    flipBusy = true;
    try {
      await api.post('/api/settings', { displayFlipped: want });
      if (st) st.displayFlipped = want;
      saved('flip');
    } catch (e) {
      toast(errorText(e), 'error');
      ui.flip.checked = !want;
    }
    flipBusy = false;
    poller.now();
  });

  /* ---------- Wi-Fi (підсумок; керування — /wifi.html) ---------- */
  const wrows = [['Стан', 'state'], ['Мережа', 'ssid']].map(([label, key]) => {
    const td = el('td');
    ui.wifiRows.append(el('tr', null, el('td', { class: 'muted' }, label), td));
    return [key, td];
  });
  function renderWifiRows() {
    const w = st && st.wifi;
    const v = {
      state: !w ? '—' : w.connected ? 'Підключено' : w.apMode ? 'Точка доступу' : 'Не підключено',
      ssid: (w && w.ssid) || '—',
    };
    wrows.forEach(([k, td]) => setText(td, v[k]));
  }

  /* ---------- Погода й місто (W3; web_api.md §17) ---------- */
  /* Усе, що надійшло від пристрою (місто, область, країна), вставляється лише через textContent / el(). */
  const wx = {
    city: g('wx-city'), coords: g('wx-coords'), stat: g('wx-stat'), refresh: g('wx-refresh'),
    form: g('wx-form'), q: g('wx-q'), cnt: g('wx-q-cnt'), err: g('wx-q-err'), find: g('wx-find'), busy: g('wx-busy'),
    msg: g('wx-msg'), pick: g('wx-pick'), list: g('wx-list'), del: g('wx-del'),
  };
  const wxField = { input: wx.q, err: wx.err };   // для setErr()
  wx.q.maxLength = CONFIG.weatherQueryMaxBytes;   // символів ≤ байтів; точна перевірка в БАЙТАХ — validateQuery()

  let wxData = null;          // остання відповідь GET /api/weather
  let wxLoadErr = '';         // текст помилки читання стану ('' = немає)
  let wxLoading = false;      // триває GET /api/weather
  let wxSearching = false;    // триває пошук (POST + опитування)
  let wxPicking = false;      // триває вибір або видалення міста
  let wxCands = [];           // кандидати останнього успішного пошуку (до 5)
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

  /* Перехід за посиланням `/settings.html#city`: список входів приходить з пристрою вже ПІСЛЯ завантаження сторінки й зсуває картку вниз,
     тож браузер лишає її не там. Після першої появи рядків входів один раз доскролюємо до картки. */
  let hashPending = location.hash === '#city';
  function followHash() {
    if (!hashPending) return;
    hashPending = false;
    const n = document.getElementById('city');
    if (n) n.scrollIntoView();
  }

  /* «щойно», «5 хв тому», «2 год 10 хв тому». */
  function fmtAgo(ms) {
    if (!isNum(ms) || ms < 0) return '';
    const m = Math.floor(ms / 60000);
    if (m < 1) return 'щойно';
    if (m < 60) return m + ' хв тому';
    const h = Math.floor(m / 60), r = m % 60;
    if (h >= 24) return 'понад добу тому';
    return h + ' год' + (r ? ' ' + r + ' хв' : '') + ' тому';
  }
  /* Координата з комою й справжнім мінусом: 50,455 / −0,128. */
  function fmtDeg(v) {
    return (v < 0 ? '\u2212' : '') + Math.abs(v).toFixed(3).replace('.', ',');
  }

  /* Дзеркало серверної валідації запиту: 1…64 байти UTF-8 (після обрізання пробілів), без керівних символів. */
  function validateQuery(v) {
    if (!v) return 'Введіть назву міста.';
    if (CTRL.test(v)) return 'Запит містить керівні символи.';
    if (byteLength(v) > CONFIG.weatherQueryMaxBytes) {
      return 'Запит задовгий: максимум ' + CONFIG.weatherQueryMaxBytes + ' байт (кирилична літера = 2 байти).';
    }
    return '';
  }
  function updQueryCount() {
    const n = byteLength(wx.q.value.trim());
    setText(wx.cnt, n + ' / ' + CONFIG.weatherQueryMaxBytes + ' байт');
    wx.cnt.className = (n > CONFIG.weatherQueryMaxBytes ? 'field-error' : 'hint') + ' num';
  }

  /* Помилки POST /api/weather/search, POST / DELETE /api/weather/location. Коди 409 busy / no_results і 503 busy у загальному REASONS
     звучать інакше (там `busy` = «Пристрій зайнятий»), тому тексти тут свої; решта — через errorText. */
  function wxApiError(e) {
    if (e instanceof ApiError) {
      const d = e.data || {};
      if (e.status === 409 && e.code === 'busy') return 'Пошук уже триває. Дочекайтесь результату й спробуйте ще раз.';
      if (e.status === 409 && e.code === 'no_results') return 'Немає результатів для вибору. Виконайте пошук ще раз.';
      if (e.status >= 500) return WX_LOW_MEM_TEXT;      // P4b: 5xx (зокрема 503 busy) у пошуку міста = майже завжди нестача памʼяті
      if (e.code === 'out_of_range' && d.field === 'index') return 'Список міст застарів. Виконайте пошук ще раз.';
      if (e.code === 'out_of_range' && d.field === 'query') {
        return 'Запит має бути від ' + (isNum(d.min) ? d.min : 1) + ' до ' + (isNum(d.max) ? d.max : CONFIG.weatherQueryMaxBytes) + ' байт.';
      }
      if (e.code === 'invalid_value' && d.field === 'query') return 'Некоректний запит: порожній або містить недопустимі символи.';
    }
    return errorText(e);
  }

  function setWxMsg(text, isErr) {
    wx.msg.hidden = !text;
    setText(wx.msg, text || '');
    wx.msg.className = (isErr ? 'field-error' : 'hint') + ' wx-msg';
  }

  function renderCands() {
    wx.pick.hidden = wx.list.hidden = !wxCands.length;
    wx.list.replaceChildren(...wxCands.map((c) => {
      const sub = [c.admin1, c.country].filter((x) => typeof x === 'string' && x).join(', ');
      return el('li', { class: 'station' },
        el('div', { class: 'station-main' },
          el('div', { class: 'station-text' },
            el('div', { class: 'station-name' }, String(c.name)),
            sub ? el('div', { class: 'hint' }, sub) : null),
          el('button', { class: 'btn btn-primary', type: 'button', disabled: wxPicking, onclick: () => pickCity(c) }, 'Вибрати')));
    }));
  }

  function renderWx() {
    const d = wxData;
    let city, stat = '', bad = false;
    if (!d) {
      city = wxLoading ? 'Завантаження…' : 'Стан невідомий';
    } else if (!d.configured) {
      city = 'Місто не задано';
      stat = 'Знайдіть місто нижче: на «Головній» зʼявиться погода.';
    } else {
      city = 'Місто: ' + (d.city || '—');
      const err = weatherErrorUk(d.error);
      if (d.valid && isNum(d.tempC)) {
        stat = 'Температура: ' + fmtTempC(d.tempC) + (isNum(d.ageMs) ? ' · оновлено ' + fmtAgo(d.ageMs) : '');
      } else if (!err) {
        stat = 'Очікуємо першого оновлення погоди…';
      }
      if (err) { stat += (stat ? '. ' : '') + 'Помилка оновлення: ' + err; bad = true; }
    }
    if (wxLoadErr) { stat = 'Не вдалося прочитати стан погоди: ' + wxLoadErr; bad = true; }

    const hasXY = !!d && d.configured === true && isNum(d.lat) && isNum(d.lon);
    setText(wx.city, city);
    wx.coords.hidden = !hasXY;
    if (hasXY) setText(wx.coords, 'lat ' + fmtDeg(d.lat) + ' · lon ' + fmtDeg(d.lon));
    setText(wx.stat, stat);
    wx.stat.className = 'wx-set-stat' + (bad ? ' is-err' : '');

    wx.refresh.disabled = wxLoading;
    wx.find.disabled = wxSearching || wxPicking;
    wx.busy.hidden = !wxSearching;
    wx.del.hidden = !(d && d.configured === true);
    wx.del.disabled = wxSearching || wxPicking;
    renderCands();
  }

  async function loadWeather() {
    if (wxLoading) return;
    wxLoading = true; renderWx();
    try {
      const d = await api.get('/api/weather');
      if (!d || typeof d.configured !== 'boolean') throw new ApiError(200, null, 'bad_response');
      wxData = d;
      wxLoadErr = '';
    } catch (e) {
      wxLoadErr = errorText(e);
    }
    wxLoading = false; renderWx();
  }

  async function findCity() {
    if (wxSearching || wxPicking) return;
    const v = wx.q.value.trim();
    const bad = validateQuery(v);
    setErr(wxField, bad);
    if (bad) { wx.q.focus(); return; }
    wx.q.value = v; updQueryCount();
    wxSearching = true; wxCands = []; setWxMsg('');
    renderWx();
    try {
      await api.post('/api/weather/search', { query: v });
      const t0 = Date.now();
      for (;;) {
        await sleep(CONFIG.weatherSearchPollMs);
        const r = await api.get('/api/weather/search');
        if (r.state === 'done' || r.state === 'not_found') {
          const list = r.state === 'done' && Array.isArray(r.results)
            ? r.results.filter((x) => x && isNum(x.index) && typeof x.name === 'string' && x.name).slice(0, 5) : [];
          if (list.length) wxCands = list; else setWxMsg('Нічого не знайдено.');
          break;
        }
        if (r.state === 'error') {
          setWxMsg(r.error === 'low_memory' ? WX_LOW_MEM_TEXT : 'Пошук не вдався: ' + (weatherErrorUk(r.error) || 'невідома помилка.'), true);
          break;
        }
        if (Date.now() - t0 >= CONFIG.weatherSearchTimeoutMs) { setWxMsg('Пошук триває надто довго. Спробуйте ще раз.', true); break; }
      }
    } catch (e) {
      setWxMsg(wxApiError(e), true);
    }
    wxSearching = false; renderWx();
  }

  /* W4c: після УСПІШНОГО вибору міста погода приходить не одразу (запит до Open-Meteo іде у фоні на пристрої), тож стан перечитується
     РАЗОВО приблизно через 6 с і, якщо дані так і не прийшли (valid=false і немає error), ще раз приблизно через 15 с від вибору.
     Це не опитування: максимум два GET /api/weather. Таймери скасовуються при повторному виборі, видаленні, прихованій вкладці й виході зі сторінки. */
  const WX_RETRY1_MS = 6000;    // перше перечитування від моменту вибору
  const WX_RETRY2_MS = 15000;   // друге (від моменту вибору), лише якщо дані так і не прийшли
  const wxRetry = { ids: [] };
  function wxRetryCancel() {
    wxRetry.ids.forEach(clearTimeout);
    wxRetry.ids = [];
  }
  function wxRetryNeeded() {   // дані ще не прийшли й помилки немає
    return !!(wxData && wxData.configured === true && wxData.valid !== true && !wxData.error);
  }
  function wxRetryStep(delayMs, isLast) {
    wxRetry.ids.push(setTimeout(async () => {
      if (document.hidden || wxPicking || wxSearching) { wxRetryCancel(); return; }
      await loadWeather();
      if (!isLast && wxRetryNeeded()) wxRetryStep(WX_RETRY2_MS - WX_RETRY1_MS, true);
    }, delayMs));
  }
  function wxRetrySchedule() {
    wxRetryCancel();
    if (wxData && wxData.valid === true) return;   // дані вже є — перечитувати нічого
    wxRetryStep(WX_RETRY1_MS, false);
  }

  async function pickCity(c) {
    if (wxPicking || wxSearching) return;
    wxRetryCancel();
    wxPicking = true; renderWx();
    try {
      await api.post('/api/weather/location', { index: c.index }, CONFIG.stationsWriteTimeoutMs);
      wxCands = []; setWxMsg('');
      toast('Збережено', 'ok');
      await loadWeather();
      wxRetrySchedule();
    } catch (e) {
      setWxMsg(wxApiError(e), true);
      if (e instanceof ApiError && ((e.status === 409 && e.code === 'no_results') || e.code === 'out_of_range')) wxCands = [];
    }
    wxPicking = false; renderWx();
  }

  async function deleteCity() {
    if (wxPicking || wxSearching || !wxData || !wxData.configured) return;
    const ok = await confirmDialog('Видалити місто «' + (wxData.city || '') + '»? Погоду на «Головній» буде вимкнено, доки ви не оберете нове місто.',
      { okText: 'Видалити', danger: true });
    if (!ok) return;
    wxRetryCancel();
    wxPicking = true; renderWx();
    try {
      await api.del('/api/weather/location', CONFIG.stationsWriteTimeoutMs);
      toast('Місто видалено', 'ok');
      await loadWeather();
    } catch (e) {
      toast(wxApiError(e), 'error');
    }
    wxPicking = false; renderWx();
  }

  wx.q.addEventListener('input', () => { updQueryCount(); setErr(wxField, ''); });
  wx.form.addEventListener('submit', (ev) => { ev.preventDefault(); findCity(); });
  wx.refresh.addEventListener('click', loadWeather);
  wx.del.addEventListener('click', deleteCity);
  document.addEventListener('visibilitychange', () => { if (document.hidden) wxRetryCancel(); });   // W4c
  window.addEventListener('pagehide', wxRetryCancel);
  onConnectionChange((offline) => { if (!offline && !wxData) loadWeather(); });   // після відновлення звʼязку — лише якщо стан так і не прочитано
  updQueryCount();

  /* ---------- Плеєр: автостарт, LVL, Bluetooth (P5b; web_api.md §18–19). Картка будується тут і вставляється перед погодою. ---------- */
  /* P5B-BEGIN */
  /* P5B-PURE-BEGIN */
  const PL = { lvlMin: -40, lvlMax: 0, warnAboveDb: -20, autoDef: true, debounceMs: 300, timeoutMs: 4000, btPollMs: 2000, btPollMaxMs: 30000 };
  const PL_SLOTS = [['sd', 'SD'], ['usb', 'USB'], ['bt', 'BT']];
  const PL_ERR = {
    link_not_online: 'Модуль плеєра не відповідає',
    not_bt_source: 'Спершу виберіть джерело BT на Головній',
    bt_busy: 'Телефон уже підключений або BT зайнятий',
    busy: 'Пристрій зайнятий, спробуйте ще раз',
    ota_in_progress: 'Триває оновлення прошивки',
    ir_learn_active: 'Триває навчання пульта',
    network: 'Немає звʼязку з пристроєм',
    timeout: 'Пристрій не відповів',
  };
  const PL_OFF = 'Модуль не відповідає \u2014 значення збережено й буде відправлено при зʼєднанні';
  const PL_INCOMPAT = 'Версія модуля несумісна з пристроєм.';
  const plLinkNote = (p) => (!p || p.link === 'online' ? '' : p.link === 'incompatible' ? PL_INCOMPAT : PL_OFF);
  const plInt = (v) => typeof v === 'number' && Number.isInteger(v);
  const plFmtLvl = (v) => (v === null ? 'не задано' : (v < 0 ? '\u2212' + (-v) : String(v)) + ' дБ');
  const plWarn = (v) => plInt(v) && v > PL.warnAboveDb;
  function plErrText(e) {
    const t = PL_ERR[e && (e.code || e.reason)];
    return typeof t === 'string' ? t : 'Помилка';
  }
  function plNormSettings(d) {
    const l = d && d.lvl;
    if (!l || (d.autostart !== null && typeof d.autostart !== 'boolean') || PL_SLOTS.some(([k]) => l[k] !== null && !plInt(l[k]))) return null;
    const ok = plInt(d.lvlMin) && plInt(d.lvlMax) && d.lvlMin < d.lvlMax;
    return { autostart: d.autostart, lvl: { sd: l.sd, usb: l.usb, bt: l.bt }, min: ok ? d.lvlMin : PL.lvlMin, max: ok ? d.lvlMax : PL.lvlMax };
  }
  const plNormPlayer = (d) => (d && typeof d.link === 'string'
    ? { link: d.link, active: d.active === true, bt: d.bt, btName: typeof d.btName === 'string' ? d.btName : '' } : null);
  function plBtView(p) {
    if (!p || p.link !== 'online') return { text: 'Стан модуля невідомий', ok: false };
    if (!p.active) return { text: 'Стан Bluetooth видно лише на вході Player.', ok: true };
    if (p.bt === 'connected') return { text: 'Підключено' + (p.btName ? ': ' + p.btName : ''), ok: true };
    return p.bt === 'pairing' ? { text: 'Парування…', ok: true, pairing: true } : { text: 'Не підключено', ok: true };
  }
  function plWatchStep(mode, seen, bt) {
    if (mode === 'forget') return { seen, done: bt !== 'connected' };
    if (bt === 'connected') return { seen, done: true };
    return bt === 'pairing' ? { seen: true, done: false } : { seen, done: seen };
  }
  const plLvlBody = (p) => (Object.keys(p).length ? { lvl: Object.assign({}, p) } : null);
  function plDebouncer(fn, ms) {
    let t = null;
    return { call() { clearTimeout(t); t = setTimeout(() => { t = null; fn(); }, ms); } };
  }
  /* P5B-PURE-END */

  const PS = { data: null, player: null, bad: false, btBusy: false, confirm: false, autoBusy: 0, ver: { sd: 0, usb: 0, bt: 0 }, dirty: {}, pending: {} };
  let plChain = Promise.resolve();
  function plSerial(fn) {
    const p = plChain.then(fn);
    plChain = p.then(() => {}, () => {});
    return p;
  }

  const plUi = (() => {
    const btn = (text, cls) => el('button', { class: 'btn ' + cls, type: 'button' }, text);
    const sec = (title, ...kids) => el('div', { class: 'pl-sec' }, el('div', { class: 'pl-sec-title' }, title), ...kids);
    const rows = PL_SLOTS.map(([k, label]) => {
      const out = el('output', { class: 'param-val num' }, plFmtLvl(null));
      const input = el('input', { class: 'slider', type: 'range', min: PL.lvlMin, max: PL.lvlMax, step: 1, value: PL.lvlMax, 'aria-label': 'Рівень ' + label });
      const reset = el('button', { class: 'btn btn-zero', type: 'button' }, 'Скинути');
      const wrap = el('div', { class: 'param' }, el('div', { class: 'param-head' }, el('span', null, label), out), el('div', { class: 'param-row' }, input, reset));
      return { k, out, input, reset, wrap };
    });
    const note = el('p', { class: 'pl-link is-warn', hidden: true });
    const box = el('input', { type: 'checkbox', id: 'pl-auto' });
    const autoLbl = el('span');
    const autoBtn = btn('Задати', 'pl-small');
    const auto = sec('Автостарт', el('label', { class: 'switch' }, box, autoLbl), el('div', { class: 'pl-actions' }, autoBtn),
      el('p', { class: 'hint' }, 'Після завантаження модуль сам відновлює останнє джерело (SD, USB або BT) і трек. Вимкнено — стартує без джерела.'));
    const lvl = sec('Рівень (LVL)', ...rows.map((r) => r.wrap),
      el('p', { class: 'hint' }, 'Рівень модуля плеєра перед аналоговим входом. Значення вище \u221220 дБ можуть перевантажити вхід АЦП (дільника немає) \u2014 піднімайте поступово й слухайте на спотворення.'));
    const btState = el('p', { class: 'pl-bt-state' });
    const pair = btn('Парувати', ''), forget = btn('Забути пристрій', '');
    const acts = el('div', { class: 'pl-actions' }, pair, forget);
    const yes = btn('Так', 'btn-danger'), no = btn('Ні', '');
    const conf = el('div', { class: 'pl-actions', hidden: true }, el('span', { class: 'pl-ask' }, 'Забути пристрій?'), yes, no);
    const card = el('fieldset', { class: 'card group', id: 'pl-grp' },
      el('div', { class: 'card-head' }, el('h2', { class: 'card-title' }, 'Плеєр')), note, auto, lvl, sec('Bluetooth', btState, acts, conf));
    return { card, rows, note, box, auto, autoLbl, autoBtn, btState, pair, forget, acts, conf, yes, no };
  })();

  function plRender() {
    const d = PS.data, p = PS.player;
    plUi.card.disabled = connection.offline;
    const nt = PS.bad ? 'Не вдалося прочитати налаштування плеєра.' : plLinkNote(p);
    plUi.note.hidden = !nt;
    setText(plUi.note, nt);

    const a = d ? d.autostart : null;
    if (!PS.autoBusy) plUi.box.checked = a === null ? PL.autoDef : a;
    plUi.box.disabled = plUi.autoBtn.disabled = !d;
    plUi.auto.classList.toggle('pl-unset', !!d && a === null);
    setText(plUi.autoLbl, a === null && d ? 'Автостарт: не задано (за замовчуванням модуля)' : 'Автостарт');
    setText(plUi.autoBtn, a === null ? 'Задати' : 'Скинути');

    plUi.rows.forEach((r) => {
      const v = d ? d.lvl[r.k] : null, dirty = !!PS.dirty[r.k];
      if (d) { setAttr(r.input, 'min', d.min); setAttr(r.input, 'max', d.max); }
      r.input.disabled = !d;
      if (d && !dirty) r.input.value = v === null ? d.max : v;
      const shown = dirty ? Number(r.input.value) : v;
      setText(r.out, plFmtLvl(shown));
      r.out.classList.toggle('pl-warn', plWarn(shown));
      r.wrap.classList.toggle('pl-unset', !!d && v === null && !dirty);
      r.reset.style.visibility = !d || (v === null && !dirty) ? 'hidden' : '';   // місце займає завжди: інакше повзунок скаче
    });

    const bv = plBtView(p), lock = !bv.ok || PS.btBusy;
    if (lock) PS.confirm = false;
    setText(plUi.btState, bv.text);
    plUi.pair.disabled = lock || !!bv.pairing;
    plUi.forget.disabled = lock;
    plUi.acts.hidden = PS.confirm;
    plUi.conf.hidden = !PS.confirm;
  }

  const plGet = (path, norm) => plSerial(async () => {
    const d = norm(await api.get(path, PL.timeoutMs));
    if (!d) throw new ApiError(200, null, 'bad_response');
    return d;
  });
  async function plLoadSettings() { PS.data = await plGet('/api/player/settings', plNormSettings); PS.bad = false; }
  async function plLoadPlayer() { PS.player = await plGet('/api/player', plNormPlayer); }

  async function plPostSettings(body, keys, auto) {
    const vs = keys.map((k) => PS.ver[k]);
    if (auto) PS.autoBusy++;
    try { await plSerial(() => api.post('/api/player/settings', body, PL.timeoutMs)); } catch (e) { toast(plErrText(e), 'error'); }
    try { await plLoadSettings(); } catch (e) { PS.bad = true; }
    keys.forEach((k, i) => { if (PS.ver[k] === vs[i] && !(k in PS.pending)) PS.dirty[k] = false; });
    if (auto) PS.autoBusy--;
    plRender();
  }
  const plFlush = plDebouncer(() => {
    const body = plLvlBody(PS.pending);
    if (!body) return;
    PS.pending = {};
    plPostSettings(body, Object.keys(body.lvl), false);
  }, PL.debounceMs);
  function plReset(k) {
    delete PS.pending[k];
    PS.ver[k]++;
    PS.dirty[k] = false;
    plPostSettings({ lvl: { [k]: null } }, [k], false);
  }

  const W = { t: null, mode: '', seen: false, t0: 0 };
  function plWatchStop() { clearTimeout(W.t); W.t = null; W.mode = ''; }
  function plWatchStart(mode) {
    plWatchStop();
    Object.assign(W, { mode, seen: false, t0: Date.now(), t: setTimeout(plWatchTick, PL.btPollMs) });
  }
  async function plWatchTick() {
    W.t = null;
    if (!W.mode || document.hidden) { plWatchStop(); return; }
    try { await plLoadPlayer(); } catch (e) { plWatchStop(); return; }
    plRender();
    const p = PS.player, s = plWatchStep(W.mode, W.seen, p.bt);
    W.seen = s.seen;
    if (!W.mode || p.link !== 'online' || !p.active || s.done || Date.now() - W.t0 >= PL.btPollMaxMs) plWatchStop();
    else W.t = setTimeout(plWatchTick, PL.btPollMs);
  }
  async function plBt(action) {
    if (PS.btBusy) return;
    PS.btBusy = true; PS.confirm = false; plRender();
    try {
      await plSerial(() => api.post('/api/player/bt', { action }, PL.timeoutMs));
      toast('Команду надіслано модулю', 'ok');
      if (PS.player && PS.player.active) plWatchStart(action);
    } catch (e) {
      toast(plErrText(e), 'error');
      await plLoadPlayer().catch(() => {});
    }
    PS.btBusy = false; plRender();
  }

  plUi.rows.forEach((r) => {
    r.input.addEventListener('input', () => { PS.ver[r.k]++; PS.dirty[r.k] = true; plRender(); });
    r.input.addEventListener('change', () => { PS.dirty[r.k] = true; PS.pending[r.k] = Number(r.input.value); plFlush.call(); });
    r.reset.addEventListener('click', () => plReset(r.k));
  });
  plUi.box.addEventListener('change', () => plPostSettings({ autostart: plUi.box.checked }, [], true));
  plUi.autoBtn.addEventListener('click', () => {
    if (PS.data) plPostSettings({ autostart: PS.data.autostart === null ? PL.autoDef : null }, [], true);
  });
  plUi.pair.addEventListener('click', () => plBt('pair'));
  plUi.forget.addEventListener('click', () => { PS.confirm = true; plRender(); });
  plUi.no.addEventListener('click', () => { PS.confirm = false; plRender(); });
  plUi.yes.addEventListener('click', () => plBt('forget'));

  async function plBoot() {
    try { await plLoadSettings(); } catch (e) { PS.bad = true; toast('Плеєр: ' + errorText(e), 'error'); }
    plRender();
    await plLoadPlayer().catch(() => {});
    plRender();
  }
  function plInit() {
    ui.wxGrp.before(plUi.card);
    document.addEventListener('visibilitychange', () => { if (document.hidden) plWatchStop(); });
    window.addEventListener('pagehide', plWatchStop);
    onConnectionChange((offline) => { if (!offline && !PS.data) plBoot(); });
    plRender();
    plBoot();
  }
  /* P5B-END */

  /* ---------- Дані ---------- */
  async function loadSettings() {
    if (loadingCfg) return;
    loadingCfg = true;
    try {
      const c = await api.get('/api/settings');
      const first = !cfg;
      cfg = c;
      cfgFailed = false;
      fields.forEach((f, i) => {
        const s = String((c.inputNames && c.inputNames[i]) || '');
        if (first || f.input.value === f.stored) f.input.value = s;     // не затираємо незбережену правку
        f.stored = s;
        updCount(f);
      });
    } catch (e) {
      if (!cfgFailed) toast('Налаштування: ' + errorText(e), 'error');
      cfgFailed = true;
    }
    loadingCfg = false;
    render();
  }

  async function refreshStatus() {
    st = await api.get('/api/status');
    syncInputs(st.input);
    if (!cfg) loadSettings();
    if (!vu) loadVu();                                    // чутливість читаємо, доки не отримали; далі — з відповідей POST
    render();
  }
  const poller = createPoller(refreshStatus, { intervalMs: CONFIG.settingsPollMs });

  /* ---------- Рендер ---------- */
  function render() {
    const m = st && MODES[st.mode];
    setBanner('busy', m ? m + '. Деякі зміни пристрій може відхилити.' : null, 'warn');
    if (st) renderWifi(ui.wifi, st.wifi);
    ui.grp.disabled = !st || !cfg || connection.offline;
    ui.wxGrp.disabled = !st || connection.offline;       // погода не залежить від GET /api/settings
    plRender();                                          // P5b
    ui.btnNames.disabled = busy;
    if (st) {
      if (!brightCtl.held()) { ui.bright.value = st.brightness; setText(ui.brightOut, st.brightness + '%'); }
      if (!flipBusy) ui.flip.checked = !!st.displayFlipped;
    }
    renderWifiRows();
    renderInputsCard();
  }

  initShell('settings');
  onConnectionChange(render);
  onInputsChange(renderInputsCard);
  render();
  renderWx();
  loadSettings();
  loadVu();
  loadWeather();
  plInit();
  poller.start();
})();
