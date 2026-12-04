#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""apply_p3c.py - дельта до apply_p3.py: після виймання SD / USB (або відключення BT) екран Player не показує
стару назву, виконавця, «n / N» і прогрес. SD / USB без носія: «Немає носія» на місці виконавця.
Запуск з кореня репозиторію: python tools/apply_p3c.py [--check]. Потрібен застосований apply_p3.py.
"""
import os, sys
CHECK = "--check" in sys.argv
REL = "src/ui/screens.cpp"

E1_OLD = "// Екран Player закрито (або модуль не Online): наступний показ починається з чистого стану (без старої помилки).\n"
E1_NEW = '''// P3C_APPLIED: стан носія. 0 = усе гаразд; 1 = SD / USB без носія (мірор модуля тримає стару META / TRACK / TIME);
// 2 = BT без підключеного телефона (так само лишаються старі метадані). У цих станах назва / виконавець / «n / N» /
// прогрес не показуються, стан — «стоп»; для 1 на місці виконавця — «Немає носія».
uint8_t playerMediaState(const PlayerInfo& p, player_view::Src src) {
    if (src == player_view::Src::Sd && !p.sdMounted) return 1;
    if (src == player_view::Src::Usb && !p.usbPresent) return 1;
    if (src == player_view::Src::Bt && p.bt != media_proto::BtStatus::Connected) return 2;
    return 0;
}

''' + E1_OLD

E2_OLD = '''    const player_view::Phase ph  = pvPhase(p);

    // Назва треку; порожня -> прочерк.
    if (player_view::sanitizeText(p.title, s_pvScratch, sizeof(s_pvScratch)) == 0) {
'''
E2_NEW = '''    const uint8_t media = playerMediaState(p, src);   // P3C_APPLIED
    const player_view::Phase ph = (media != 0) ? player_view::Phase::Idle : pvPhase(p);

    // Назва треку; порожня (або носія немає) -> прочерк.
    if (media != 0 || player_view::sanitizeText(p.title, s_pvScratch, sizeof(s_pvScratch)) == 0) {
'''

E3_OLD = '''    if (banner) strlcpy(s_pvScratch, player_view::errText(p.errCode), sizeof(s_pvScratch));
    else        player_view::sanitizeText(p.artist, s_pvScratch, sizeof(s_pvScratch));
    if (marqueeUpdate(s_track, s_pvScratch, FontSize::Small, now) || banner != s_pv.bannerShown) {
        dirty |= kPvDirtyArtist;
    }
    s_pv.bannerShown = banner;
'''
E3_NEW = '''    const bool notice = banner || (media == 1);   // бурштиновий рядок: помилка або «Немає носія»
    if (banner)          strlcpy(s_pvScratch, player_view::errText(p.errCode), sizeof(s_pvScratch));
    else if (media == 1) strlcpy(s_pvScratch, player_view::errText("no_media"), sizeof(s_pvScratch));
    else if (media == 2) s_pvScratch[0] = '\\0';
    else                 player_view::sanitizeText(p.artist, s_pvScratch, sizeof(s_pvScratch));
    if (marqueeUpdate(s_track, s_pvScratch, FontSize::Small, now) || notice != s_pv.bannerShown) {
        dirty |= kPvDirtyArtist;
    }
    s_pv.bannerShown = notice;
'''

E4_OLD = '''    const player_view::Phase ph = pvPhase(p);

    // Піктограми праворуч'''
E4_NEW = '''    const uint8_t media = playerMediaState(p, pvSrc(p));   // P3C_APPLIED
    const player_view::Phase ph = (media != 0) ? player_view::Phase::Idle : pvPhase(p);

    // Піктограми праворуч'''

E5_OLD = "    if (player_view::formatTrackCount(p.trackNo, p.trackTotal, s_pvCount, sizeof(s_pvCount)) > 0) {\n"
E5_NEW = "    if (media == 0 && player_view::formatTrackCount(p.trackNo, p.trackTotal, s_pvCount, sizeof(s_pvCount)) > 0) {\n"

EDITS = [(E1_OLD, E1_NEW), (E2_OLD, E2_NEW), (E3_OLD, E3_NEW), (E4_OLD, E4_NEW), (E5_OLD, E5_NEW)]

def main():
    path = os.path.join(os.getcwd(), REL)
    with open(path, "r", encoding="utf-8", newline="") as f:
        text = f.read()
    if "P3C_APPLIED" in text:
        print("SKIP  %s (already patched)" % REL); return
    nl = "\r\n" if "\r\n" in text else "\n"
    conv = lambda s: s.replace("\r\n", "\n").replace("\n", nl)
    new = text
    for i, (o, n) in enumerate(EDITS, 1):
        o, n = conv(o), conv(n)
        c = new.count(o)
        if c != 1:
            print("ERROR edit #%d: anchor found %d times (need 1). Is apply_p3.py applied?" % (i, c)); sys.exit(1)
        new = new.replace(o, n, 1)
    if CHECK:
        print("OK    %s (%d edits, anchors unique, newline=%s)" % (REL, len(EDITS), "CRLF" if nl == "\r\n" else "LF")); return
    with open(path + ".bak_p3c", "w", encoding="utf-8", newline="") as f: f.write(text)
    tmp = path + ".tmp_p3c"
    with open(tmp, "w", encoding="utf-8", newline="") as f: f.write(new)
    os.replace(tmp, path)
    print("PATCH %s (%d edits)" % (REL, len(EDITS)))
main()
