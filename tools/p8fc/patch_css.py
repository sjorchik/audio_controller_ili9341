# P8f-c: стилі дерева «За папками» у webui/css/app.css. Запуск з кореня репозиторію: python tools\p8fc\patch_css.py
import io
P = 'webui/css/app.css'
raw = io.open(P, encoding='utf-8', newline='').read()
crlf = '\r\n' in raw
t = raw.replace('\r\n', '\n')
old = ".folder .file-btn{padding-left:var(--sp-5)}\n"
assert t.count(old) == 1, t.count(old)
new = old + """/* --- P8f-c: дерево «За папками» (#fl-grp.tree). Відступ = --lv × 15px; клас .t-lN обмежено N ≤ 6 у filelist.js (CFG.maxIndent). --- */
.t-l0{--lv:0}.t-l1{--lv:1}.t-l2{--lv:2}.t-l3{--lv:3}.t-l4{--lv:4}.t-l5{--lv:5}.t-l6{--lv:6}
.tree li>.folder-btn,.tree li>.file-btn{padding-left:calc(var(--sp-4) + var(--lv,0) * 15px)}
.tree li.folder>.rows{border-top:0}
.tree .folder-btn .num{flex:none;font-size:var(--fs-s)}
.tree .folder.has-cur>.folder-btn .folder-name::before{background:var(--accent)}
.tree .folder.has-cur>.folder-btn .folder-ico{color:var(--accent)}
"""
t = t.replace(old, new)
io.open(P, 'w', encoding='utf-8', newline='').write(t.replace('\n', '\r\n') if crlf else t)
print('app.css: OK')
