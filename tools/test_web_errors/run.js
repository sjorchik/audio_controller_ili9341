'use strict';
// P10b: статична перевірка єдиної мапи помилок. Без залежностей: node run.js  (з будь-якої теки)
const fs = require('fs'), path = require('path');
const root = path.resolve(__dirname, '..', '..', 'webui');
let ok = 0, bad = 0;
const check = (c, m) => { if (c) ok++; else { bad++; console.log('FAIL', m); } };
const jsDir = path.join(root, 'js');
const files = fs.readdirSync(jsDir).filter(f => f.endsWith('.js'));
const src = Object.fromEntries(files.map(f => [f, fs.readFileSync(path.join(jsDir, f), 'utf8')]));

// (а) словник кодів у літералі об'єкта — лише в common.js
const KEY = /(^|[\s,{])(stale_list|not_player_input|invalid_json|link_not_online)\s*:/m;
for (const f of files) if (f !== 'common.js') check(!KEY.test(src[f]), f + ': власний словник помилок');
check(KEY.test(src['common.js']), 'common.js: REASONS має ці ключі');
check(!/\bPL_ERR\b|\bHTTP_ERR_TEXT\b/.test(Object.values(src).join('\n')), 'PL_ERR / HTTP_ERR_TEXT видалено');

// (б) коди, що користуються settings.js / player.js / filelist.js, мають текст
const reasons = src['common.js'].match(/const REASONS = \{([\s\S]*?)\n\};/)[1];
const have = new Set([...reasons.matchAll(/^\s*([a-z_0-9]+):/gm)].map(m => m[1]));
for (const k of ['standby', 'not_player_input', 'link_not_online', 'busy', 'ota_in_progress', 'ir_learn_active', 'wifi_setup',
  'network', 'timeout', 'not_bt_source', 'bt_busy', 'stale_list', 'list_not_ready']) check(have.has(k), 'REASONS.' + k);
check(/not_player_input: 'Доступно лише на вході Player\.'/.test(reasons), 'текст not_player_input');
check(/function reasonText\(e, fallback\)/.test(src['common.js']), 'reasonText визначено');
check(/reasonText\(/.test(src['settings.js']) && /reasonText\(/.test(src['player.js']), 'settings.js і player.js викликають reasonText');
check(/P5B-PURE-BEGIN/.test(src['settings.js']) && /P5B-PURE-END/.test(src['settings.js']), 'маркери P5B-PURE на місці');

// CSS
const css = fs.readFileSync(path.join(root, 'css', 'app.css'), 'utf8');
check(!/\.param-actions\b/.test(css), '.param-actions видалено');
check(/\.toast-ok/.test(css) && /\.toast-error/.test(css), '.toast-ok / .toast-error збережено');
console.log(ok + ' ok, ' + bad + ' FAIL'); process.exit(bad ? 1 : 0);
