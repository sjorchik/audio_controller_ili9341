# P8f-c: дерево «За папками» у webui/js/filelist.js. Запуск з кореня репозиторію: python tools\p8fc\patch_filelist.py
import io, sys
P = 'webui/js/filelist.js'
raw = io.open(P, encoding='utf-8', newline='').read()
crlf = '\r\n' in raw
t = raw.replace('\r\n', '\n')

def rep(old, new):
    global t
    assert t.count(old) == 1, ('не знайдено / неоднозначно: ' + old[:70], t.count(old))
    t = t.replace(old, new)

# --- 0. шапка-коментар
rep("""   Усе, що прийшло від пристрою (імена файлів і папок), вставляється ЛИШЕ через el() / textContent. */""",
"""   Усе, що прийшло від пристрою (імена файлів і папок), вставляється ЛИШЕ через el() / textContent.
   P8f-c: якщо КОЖЕН запис /folders має поле d (глибина, proto 6) — «За папками» стає ДЕРЕВОМ (будується на клієнті стеком за d);
   якщо хоч в одного запису d немає (proto 5) — запасний ПЛОСКИЙ режим без змін. */""")

rep("""    maxFolderPages: 40,
  };""", """    maxFolderPages: 40,
    maxIndent: 6,          // P8f-c: візуальний відступ дерева обмежено цим числом рівнів
    maxDepth: 15,          // межа поля d за контрактом
  };""")

# --- 1. стан
rep("""  let groups = [];           // групи режиму «За папками»
""", """  let groups = [];           // групи режиму «За папками» (у дереві — усі вузли разом із коренем)
  let T = null;              // P8f-c: дерево {root, nodes, folders, inited}; null = плоский режим
  const nodeOf = new Map();  // кнопка (заголовок / «ще 50») → вузол
""")

rep("""    gen++; L = null; F = null; groups = []; allNext = 0; allDone = false; shownCur = null; check = false; nextTry = 0;
    ui.all.replaceChildren(); ui.grp.replaceChildren();
  }""", """    gen++; L = null; F = null; groups = []; allNext = 0; allDone = false; shownCur = null; check = false; nextTry = 0;
    if (T && T.root.more) T.root.more.remove();
    T = null; nodeOf.clear();
    ui.grp.classList.remove('tree'); ui.grp.removeAttribute('role');
    ui.all.replaceChildren(); ui.grp.replaceChildren();
  }""")

# --- 2. завантаження папок: збираємо записи, далі дерево або плоский режим
rep("""    const list = [];
    let off = 0;""", """    const list = [];
    const raw = [];
    let off = 0;""")
rep("""      d.folders.forEach((f) => {
        if (f && Number.isInteger(f.from)""", """      d.folders.forEach((f) => {
        raw.push(f);
        if (f && Number.isInteger(f.from)""")
rep("""    let end = 0;
    list.forEach((f) => { end = Math.max(end, f.from + f.count); });
    F = { folders: list.length };""", """    const tr = buildTree(raw, L.total);
    if (tr) {
      T = tr; F = { folders: tr.folders };
      groups = tr.nodes;
      ui.grp.classList.add('tree'); ui.grp.setAttribute('role', 'tree');
      tr.root.ul = ui.grp;
      tr.root.more = el('div', { class: 'card-pad', hidden: true }, (tr.root.btn = el('button', { type: 'button', class: 'btn', 'data-more': true }, 'Показати ще 50')));
      nodeOf.set(tr.root.btn, tr.root);
      ui.grp.after(tr.root.more);
      fillNode(tr.root);
      markChain();
      render();
      return;
    }
    let end = 0;
    list.forEach((f) => { end = Math.max(end, f.from + f.count); });
    F = { folders: list.length };""")

# --- 3. рядки файлів (у дереві без номера, з рівнем відступу)
rep("""  function makeRow(it) {
    const li = el('li',""", """  const lvCls = (lv) => 't-l' + Math.max(0, Math.min(lv, CFG.maxIndent));
  function makeRow(it, lv) {
    if (lv !== undefined) {                                   // P8f-c: рядок файлу в дереві
      const tl = el('li', { class: 'station file ' + lvCls(lv), 'data-i': it.i, role: 'treeitem' },
        el('button', { type: 'button', class: 'file-btn', title: it.n },
          el('span', { class: 'file-mark', 'aria-hidden': 'true' }),
          el('span', { class: 'file-name' }, it.n)));
      if (P && it.i === P.cur) tl.setAttribute('aria-current', 'true');
      return tl;
    }
    const li = el('li',""")
rep("""  function addRows(ul, items) {
    const frag = document.createDocumentFragment();
    items.forEach((it) => { if (okItem(it)) frag.append(makeRow(it)); });
    ul.append(frag);
  }""", """  function addRows(ul, items, lv) {
    const frag = document.createDocumentFragment();
    items.forEach((it) => { if (okItem(it)) frag.append(makeRow(it, lv)); });
    ul.append(frag);
  }

  /* ---------- Дерево (P8f-c) ---------- */
  /* Плоский масив папок (pre-order) → дерево стеком за d. Повертає null, якщо запасний плоский режим (немає записів або в будь-кого немає d).
     Стійкість: стрибок глибини понад +1 → до найближчого предка; перший запис із d ≠ 0 → віртуальний корінь; другий d = 0 → дитина кореня;
     піддерева без файлів відкидаються; файли після останнього покритого діапазону — вузол «Без папки» в корені. */
  function buildTree(rawList, total) {
    if (!rawList.length || !rawList.every((f) => f && Number.isInteger(f.d) && f.d >= 0 && f.d <= CFG.maxDepth)) return null;
    const mk = (f, parent) => {
      const okRange = Number.isInteger(f.from) && f.from >= 0 && f.from < total && Number.isInteger(f.count) && f.count > 0;
      const from = Number.isInteger(f.from) && f.from >= 0 && f.from < total ? f.from : 0;
      const n = { name: f.n === '/' ? '/ (корінь)' : String(f.n || ''), from, count: okRange ? Math.min(f.count, total - from) : 0,
        parent, kids: [], lvl: parent ? parent.lvl + 1 : -1, tree: true, loaded: 0, open: false, items: [], total: 0 };
      n.done = n.count === 0;
      if (parent) parent.kids.push(n);
      return n;
    };
    let root = null;
    const stack = [];
    let real = 0;
    rawList.forEach((f) => {
      if (!root) {
        if (f.d === 0) { root = mk(f, null); stack.push(root); return; }
        root = mk({ n: '/', from: 0, count: 0 }, null); stack.push(root);     // віртуальний корінь
      }
      const dd = Math.max(1, Math.min(f.d, stack.length));
      while (stack.length > dd) stack.pop();
      stack.push(mk(f, stack[stack.length - 1]));
      real++;
    });
    const sum = (n) => { n.kids = n.kids.filter((k) => sum(k) > 0); n.total = n.count + n.kids.reduce((s, k) => s + k.total, 0); return n.total; };
    sum(root);
    const nodes = [];
    const walk = (n) => { nodes.push(n); n.kids.forEach(walk); };
    walk(root);
    let end = 0;
    nodes.forEach((n) => { if (n.count > 0) end = Math.max(end, n.from + n.count); });
    if (end < total) {
      const n = { name: 'Без папки', from: end, count: total - end, parent: root, kids: [], lvl: 0, tree: true, loaded: 0, open: false, items: [], total: total - end, done: false };
      root.kids.push(n); nodes.push(n);
    }
    root.open = true;
    return { root, nodes, folders: real, inited: false };
  }

  /* DOM вузла створюється лише коли він потрібен (розгортання батька). */
  function ensureDom(n) {
    if (n.li) return;
    n.ico = el('span', { class: 'folder-ico', 'aria-hidden': 'true' }, '\\u25b8');
    n.head = el('button', { type: 'button', class: 'folder-btn' },
      n.ico, el('span', { class: 'folder-name' }, n.name), el('span', { class: 'muted num' }, String(n.total)));
    n.ul = el('ul', { class: 'station-list rows', role: 'group', hidden: true });
    n.btn = el('button', { type: 'button', class: 'btn', 'data-more': true }, 'Показати ще 50');
    n.more = el('div', { class: 'card-pad', hidden: true }, n.btn);
    n.li = el('li', { class: 'folder ' + lvCls(n.lvl), role: 'treeitem', 'aria-expanded': 'false' }, n.head, n.ul, n.more);
    nodeOf.set(n.head, n); nodeOf.set(n.btn, n);
  }
  function syncHead(n) {
    setAttr(n.li, 'aria-expanded', n.open);
    setText(n.ico, n.open ? '\\u25be' : '\\u25b8');
    n.ul.hidden = !n.open;
  }
  /* Наповнити ul вузла: СПЕРШУ підпапки, ПОТІМ уже завантажені (кеш) прямі файли. Відкриті нащадки будуються рекурсивно. */
  function fillNode(n) {
    n.ul.replaceChildren();
    const frag = document.createDocumentFragment();
    n.kids.forEach((k) => { ensureDom(k); syncHead(k); frag.append(k.li); if (k.open) fillNode(k); });
    n.ul.append(frag);
    addRows(n.ul, n.items, n.lvl + 1);
  }
  const findNode = (cur) => {
    let best = null;
    if (T && cur >= 0) T.nodes.forEach((n) => { if (n.count > 0 && cur >= n.from && cur < n.from + n.count) best = n; });
    return best;
  };
  /* Предки папки з поточним треком (і сама папка) мають позначку навіть якщо згорнуті. */
  function markChain() {
    if (!T) return;
    const set = new Set();
    for (let x = findNode(P ? P.cur : -1); x; x = x.parent) set.add(x);
    T.nodes.forEach((n) => { if (n.li) n.li.classList.toggle('has-cur', set.has(n)); });
  }
  /* Перший вхід у «За папками»: розгорнути ланцюжок предків; файли — лише папки з треком (з її початку) і кореня. */
  async function initTree() {
    if (!T || T.inited || mode !== 'folders' || busy) return;
    const my = T;
    my.inited = true;
    const cn = findNode(P ? P.cur : -1);
    for (let x = cn; x; x = x.parent) x.open = true;
    fillNode(my.root);
    markChain(); render();
    if (cn && cn !== my.root) await moreGroup(cn);
    if (T === my && my.root.count > 0 && my.root.loaded === 0) await moreGroup(my.root);
  }""")

# --- 4. markCur / render
rep("""    shownCur = cur;
    ui.card.querySelectorAll""", """    shownCur = cur;
    markChain();
    ui.card.querySelectorAll""")
rep("""    groups.forEach((gr) => {
      gr.more.hidden = !(gr.open && !gr.done);
      gr.btn.disabled = busy;
    });""", """    groups.forEach((gr) => {
      if (!gr.more) return;                                   // дерево: DOM вузла ще не створено
      gr.more.hidden = !(gr.open && !gr.done) || (gr === (T && T.root) && !(show && mode === 'folders'));
      gr.btn.disabled = busy;
    });""")

# --- 5. moreGroup: кеш файлів і рівень відступу
rep("""        addRows(gr.ul, d.items.filter((it) => okItem(it) && it.i >= gr.from && it.i < gr.from + gr.count));
        gr.loaded += d.items.length;""", """        const rows = d.items.filter((it) => okItem(it) && it.i >= gr.from && it.i < gr.from + gr.count);
        if (gr.tree) gr.items.push(...rows);                  // кеш: при згортанні DOM видаляється, дані лишаються
        addRows(gr.ul, rows, gr.tree ? gr.lvl + 1 : undefined);
        gr.loaded += d.items.length;""")

# --- 6. toggle
rep("""  function toggle(gr) {
    if (!gr) return;
    gr.open""", """  function toggleNode(n) {
    n.open = !n.open;
    syncHead(n);
    if (n.open) { fillNode(n); if (n.loaded === 0 && !n.done) moreGroup(n); else render(); }
    else { n.ul.replaceChildren(); render(); }                // згорнули: вузли дітей видаляємо з DOM, дані (items, open) лишаються
  }
  function toggle(gr) {
    if (!gr) return;
    if (gr.tree) { toggleNode(gr); return; }
    gr.open""")

# --- 7. кліки й перемикач режиму
rep("""    if (h) { toggle(groups.find((x) => x.head === h)); return; }
    const m = t.closest('button[data-more]');
    if (m) { if (m === ui.btnAll) moreAll(); else moreGroup(groups.find((x) => x.btn === m)); }""",
"""    if (h) { toggle(nodeOf.get(h)); return; }
    const m = t.closest('button[data-more]');
    if (m) { if (m === ui.btnAll) moreAll(); else moreGroup(nodeOf.get(m)); }""")
rep("""    mode = b.dataset.m;
    render();
  });""", """    mode = b.dataset.m;
    render();
    initTree();
  });""")
rep("""    busy = false;
    markCur(); render();
  }""", """    busy = false;
    markCur(); render();
    initTree();
  }""")
# плоский mkGroup реєструє кнопки
rep("""    gr.li = el('li', { class: 'folder' }, gr.head, gr.ul, gr.more);
    return gr;""", """    gr.li = el('li', { class: 'folder' }, gr.head, gr.ul, gr.more);
    nodeOf.set(gr.head, gr); nodeOf.set(gr.btn, gr);
    return gr;""")

out = t.replace('\n', '\r\n') if crlf else t
io.open(P, 'w', encoding='utf-8', newline='').write(out)
print('filelist.js: OK')
