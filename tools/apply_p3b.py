#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""apply_p3b.py - дельта до apply_p3.py: смуга прогресу малюється завжди (порожня доріжка + "--:--").
Запуск з кореня репозиторію: python tools/apply_p3b.py [--check]. Потрібен уже застосований apply_p3.py
(на свіжій установці apply_p3.py вже містить цю правку, тоді скрипт пише SKIP)."""
import os, sys
CHECK = "--check" in sys.argv
REL = "src/ui/screens.cpp"
OLD = '// Смуга прогресу й часи на місці VU (дані — s_pv.prog, обчислені playerViewUpdate).\nvoid drawPlayerProgress() {\n    const player_view::ProgressView& v = s_pv.prog;\n    if (v.scanning) {\n        D::drawText(ua_text::kScanning, pc::kProgX, pc::kScanTextY, FontSize::Small, pc::kColorScan);\n        return;\n    }\n    if (!v.hasTimes) return;\n    const uint16_t cTxt = v.dim ? pc::kColorTimeDim : pc::kColorTime;\n    player_view::formatTime(v.posSec, s_pvTime, sizeof(s_pvTime));\n    D::drawText(s_pvTime, pc::kProgX, pc::kProgTimeY, FontSize::Small, cTxt);\n    if (!v.hasBar) return;   // тривалість невідома: лише позиція\n    D::fillRect(pc::kProgX, pc::kProgBarY, pc::kProgW, pc::kProgBarH, pc::kColorBarTrack);\n    const int32_t fillW = player_view::progressFillPx(v.permille, pc::kProgW);\n    if (fillW > 0) {\n        D::fillRect(pc::kProgX, pc::kProgBarY, static_cast<int16_t>(fillW), pc::kProgBarH,\n                    v.dim ? pc::kColorBarFillDim : pc::kColorBarFill);\n    }\n    player_view::formatTime(v.durSec, s_pvTime, sizeof(s_pvTime));\n    const int32_t tw = UiFonts::textWidth(s_pvTime, FontSize::Small);\n    D::drawText(s_pvTime, static_cast<int16_t>(pc::kProgRight - tw), pc::kProgTimeY, FontSize::Small, cTxt);\n}\n\n'
NEW = '// Смуга прогресу й часи на місці VU (дані — s_pv.prog, обчислені playerViewUpdate). P3B_APPLIED: доріжка смуги\n// малюється ЗАВЖДИ (порожня, поки даних про час немає: BT після підключення, TIME ще не було, Stop / Idle);\n// замість невідомого часу — приглушене «--:--».\nvoid drawPlayerProgress() {\n    const player_view::ProgressView& v = s_pv.prog;\n    if (v.scanning) {\n        D::drawText(ua_text::kScanning, pc::kProgX, pc::kScanTextY, FontSize::Small, pc::kColorScan);\n        return;\n    }\n    D::fillRect(pc::kProgX, pc::kProgBarY, pc::kProgW, pc::kProgBarH, pc::kColorBarTrack);\n    if (v.hasBar) {\n        const int32_t fillW = player_view::progressFillPx(v.permille, pc::kProgW);\n        if (fillW > 0) {\n            D::fillRect(pc::kProgX, pc::kProgBarY, static_cast<int16_t>(fillW), pc::kProgBarH,\n                        v.dim ? pc::kColorBarFillDim : pc::kColorBarFill);\n        }\n    }\n    const uint16_t cTxt = (v.hasTimes && !v.dim) ? pc::kColorTime : pc::kColorTimeDim;\n    if (v.hasTimes) player_view::formatTime(v.posSec, s_pvTime, sizeof(s_pvTime));\n    else            strlcpy(s_pvTime, pc::kTimeUnknown, sizeof(s_pvTime));\n    D::drawText(s_pvTime, pc::kProgX, pc::kProgTimeY, FontSize::Small, cTxt);\n    if (v.hasBar) player_view::formatTime(v.durSec, s_pvTime, sizeof(s_pvTime));\n    else          strlcpy(s_pvTime, pc::kTimeUnknown, sizeof(s_pvTime));\n    const int32_t tw = UiFonts::textWidth(s_pvTime, FontSize::Small);\n    D::drawText(s_pvTime, static_cast<int16_t>(pc::kProgRight - tw), pc::kProgTimeY, FontSize::Small, cTxt);\n}\n\n'
def main():
    path = os.path.join(os.getcwd(), REL)
    with open(path, "r", encoding="utf-8", newline="") as f:
        text = f.read()
    nl = "\r\n" if "\r\n" in text else "\n"
    conv = lambda s: s.replace("\r\n", "\n").replace("\n", nl)
    if "P3B_APPLIED" in text:
        print("SKIP  %s (already patched)" % REL); return
    o = conv(OLD)
    if text.count(o) != 1:
        print("ERROR: anchor found %d times (need 1). Is apply_p3.py applied?" % text.count(o)); sys.exit(1)
    if CHECK:
        print("OK    %s (anchor unique, newline=%s)" % (REL, "CRLF" if nl == "\r\n" else "LF")); return
    with open(path + ".bak_p3b", "w", encoding="utf-8", newline="") as f: f.write(text)
    tmp = path + ".tmp_p3b"
    with open(tmp, "w", encoding="utf-8", newline="") as f: f.write(text.replace(o, conv(NEW), 1))
    os.replace(tmp, path)
    print("PATCH %s" % REL)
main()
