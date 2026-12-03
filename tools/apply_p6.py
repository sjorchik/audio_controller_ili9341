#!/usr/bin/env python3
"""P6: вхід Player (3) іде через line_path так само, як Computer / Aux (прибрано гілку-заглушку в AppController).
Запуск з кореня проєкту:  python tools/apply_p6.py [src/core/app_controller.cpp]
Кожен якір має зустрічатися РІВНО один раз, інакше файл не змінюється."""
import sys, pathlib

p = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else "src/core/app_controller.cpp")
raw = p.read_bytes().decode("utf-8")
nl = "\r\n" if "\r\n" in raw else "\n"
text = raw.replace("\r\n", "\n")

edits = [
    # 1. #include-коментар
    ('#include "config/inputs_config.h"    // [D2a] inputs_cfg::usesLinePath(): 1 = Computer, 2 = Aux через line_path; 3 = Плеєр без проходу\n',
     '#include "config/inputs_config.h"    // [D2a] inputs_cfg::usesLinePath(); [P6] 1 = Computer, 2 = Aux, 3 = Плеєр — усі через line_path\n'),

    # 2. lineApplyEq: коментар
    ('// [D2a] радіо (0) і Плеєр (3) — не прохід\n',
     '// [P6] радіо (0) — не прохід; Плеєр (3) іде через прохід\n'),

    # 3. lineReleaseDone: коментар + захисна гілка (досяжна лише для недійсного s_input)
    ('    if (inputs_cfg::usesLinePath(s_input)) {  // [D2a] було s_input != 0: Плеєр (3) проходу не потребує\n',
     '    if (inputs_cfg::usesLinePath(s_input)) {  // [P6] входи 1..3 (Computer / Aux / Плеєр) — прохід\n'),
    ('    if (s_input != 0) {\n'
     '        return;  // [D2a] Плеєр (3): ресурси проходу звільнено, звук мовчить (радіо не стартуємо)\n'
     '    }\n',
     '    if (s_input != 0) {\n'
     '        return;  // [P6] недосяжно для 1..3 (їх веде гілка вище); захист від недійсного s_input: радіо не стартуємо\n'
     '    }\n'),

    # 4. routeInput: прибрати гілку-заглушку Плеєра (вхід 3 тепер іде загальним шляхом нижче)
    ('    if (!inputs_cfg::usesLinePath(s_input)) {\n'
     '        // [D2a] Плеєр (3): заглушка. Прохід не запускаємо, радіо не стартуємо, реле не чіпаємо: вихід у тиші.\n'
     '        // Якщо прохід був активним (Computer / Aux -> Плеєр) — звільняємо його; lineReleaseDone() далі нічого не стартує.\n'
     '        switch (s_lineState) {\n'
     '            case LineState::Off:\n'
     '            case LineState::Failed:\n'
     '                lineSetState(LineState::Off);\n'
     '                break;\n'
     '            case LineState::Releasing:\n'
     '                s_lineAfter = LineAfter::Auto;\n'
     '                break;\n'
     '            default:\n'
     '                s_lineAfter = LineAfter::Auto;\n'
     '                lineBeginRelease();  // мʼют -> returnToRadio() -> тиша (lineReleaseDone)\n'
     '                break;\n'
     '        }\n'
     '        return;\n'
     '    }\n',
     '    // [P6] Зовнішні входи 1..3 (Computer / Aux / Плеєр) — один шлях через прохід (реле: input_selector::select()).\n'),

    # 5. applyLineEq: коментар
    ('// [D2a] Плеєр (3) — не прохід\n',
     '// [P6] входи 1..3 (в т.ч. Плеєр) — прохід\n'),
]

for old, new in edits:
    assert text.count(old) == 1, f"anchor count != 1 ({text.count(old)}):\n{old[:120]!r}"
    text = text.replace(old, new)

p.write_bytes(text.replace("\n", nl).encode("utf-8"))
print(f"patched {p} ({len(edits)} edits)")
