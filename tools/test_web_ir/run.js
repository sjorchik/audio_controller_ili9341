'use strict';
/* Тест чистої функції formatCode з webui/js/ir.js (P16d). Запуск: node run.js [шлях до ir.js]
   Функцію береться між маркерами P16D-PURE-BEGIN / P16D-PURE-END; DOM і jsdom не потрібні. */
const fs = require('fs');
const path = require('path');
const vm = require('vm');
const file = process.argv[2] || path.join(__dirname, '..', '..', 'webui', 'js', 'ir.js');
const src = fs.readFileSync(file, 'utf8');
const m = /\/\* P16D-PURE-BEGIN \*\/([\s\S]*?)\/\* P16D-PURE-END \*\//.exec(src);
if (!m) { console.error('FAIL: маркери P16D-PURE не знайдено'); process.exit(1); }
const ctx = {};
vm.createContext(ctx);
vm.runInContext(m[1] + '\nthis.formatCode = formatCode;', ctx);
const fmt = (a) => { const r = ctx.formatCode(a); return r.head + r.mono; };

let ok = 0, bad = 0;
const eq = (name, got, want) => {
  if (got === want) ok++; else { bad++; console.error('FAIL ' + name + '\n  got:  ' + JSON.stringify(got) + '\n  want: ' + JSON.stringify(want)); }
};
const noUndef = (name, s) => { if (/undefined|null|NaN|\[object/.test(s)) { bad++; console.error('FAIL ' + name + ': службове слово в «' + s + '»'); } else ok++; };

const P = { action: 'POWER', learned: true, proto: 'panasonic', code: '0xBD3D00802002' };
eq('panasonic', fmt(P), 'Panasonic 0xBD3D00802002');
eq('panasonic mono', ctx.formatCode(P).mono, '0xBD3D00802002');
eq('panasonic head', ctx.formatCode(P).head, 'Panasonic ');
eq('panasonic upper proto', fmt({ ...P, proto: 'Panasonic' }), 'Panasonic 0xBD3D00802002');
eq('panasonic no code', fmt({ ...P, code: undefined }), 'Panasonic —');
eq('panasonic empty code', fmt({ ...P, code: '' }), 'Panasonic —');
eq('panasonic code not string', fmt({ ...P, code: 5 }), 'Panasonic —');

eq('rc5 legacy (без proto)', fmt({ action: 'VOL_UP', learned: true, addr: 0, cmd: 16 }), 'адр. 0 · ком. 16');
eq('rc5 proto null', fmt({ action: 'VOL_UP', learned: true, proto: null, addr: 5, cmd: 7 }), 'адр. 5 · ком. 7');
eq('rc5 proto rc5', fmt({ action: 'VOL_UP', learned: true, proto: 'rc5', addr: 1, cmd: 2 }), 'адр. 1 · ком. 2');
eq('rc5 proto RC5', fmt({ action: 'VOL_UP', learned: true, proto: 'RC5', addr: 1, cmd: 2 }), 'адр. 1 · ком. 2');
eq('rc5 zero zero', fmt({ action: 'X', learned: true, addr: 0, cmd: 0 }), 'адр. 0 · ком. 0');
eq('rc5 без addr/cmd', fmt({ action: 'X', learned: true }), 'RC5 (код невідомий)');
eq('rc5 лише code', fmt({ action: 'X', learned: true, code: '0x1' }), 'RC5 0x1');

eq('unknown proto', fmt({ action: 'X', learned: true, proto: 'nec', code: '0x00FF00FF' }), 'nec 0x00FF00FF');
eq('unknown proto без code', fmt({ action: 'X', learned: true, proto: 'nec' }), 'nec —');
eq('proto число', fmt({ action: 'X', learned: true, proto: 7, code: '0x1' }), 'невідомий протокол 0x1');
eq('proto порожній рядок', fmt({ action: 'X', learned: true, proto: '', code: '0x1' }), 'невідомий протокол 0x1');
eq('proto обʼєкт', fmt({ action: 'X', learned: true, proto: {}, code: '0x1' }), 'невідомий протокол 0x1');

eq('не навчено', fmt({ action: 'X', learned: false }), 'не навчено');
eq('не навчено (є сміття)', fmt({ action: 'X', learned: false, proto: 'panasonic', code: '0x1' }), 'не навчено');
eq('null', fmt(null), 'не навчено');
eq('undefined', fmt(undefined), 'не навчено');

for (const [n, a] of Object.entries({
  p1: P, p2: { ...P, code: undefined }, r1: { learned: true }, r2: { learned: true, proto: 'rc5' },
  u1: { learned: true, proto: 'zzz' }, u2: { learned: true, proto: 7 }, u3: { learned: true, proto: null, code: null },
})) noUndef(n, fmt(a));

console.log(ok + ' ok, ' + bad + ' FAIL');
process.exit(bad ? 1 : 0);
