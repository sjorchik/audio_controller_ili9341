#!/usr/bin/env python3
"""P14a: статична перевірка репозиторію перед релізом (без пристрою).

Запуск з будь-якої теки:  python tools/release_check.py
Лише стандартна бібліотека; потрібен git у PATH. Нічого в репозиторії не змінює.
Код виходу: 0 - усі перевірки PASS, 1 - є FAIL.

Релізні значення й шаблони застарілих рядків - у таблицях нижче: при наступній зміні
версії протоколу / NVS оновлюйте їх тут.
"""
import io
import os
import re
import shutil
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# (а) Налагоджувальні / тестові макроси: усе, що схоже за іменем, має бути 0.
DEBUG_NAME = re.compile(r"(_(DEBUG|TEST|TRACE|PERF|DIAG|DEMO|CORS|CROSSCHECK)(_|$))|(_LOG_LIBRARY$)")
# Числовий рівень логу Arduino (не прапорець 0/1): не перевіряється, лише повідомляється.
DEBUG_INFO_ONLY = ("CORE_DEBUG_LEVEL",)
# Ці макроси мають існувати (щоб перейменування не "сховало" прапорець від перевірки).
REQUIRED_MACROS = (
    "EQ_DEBUG", "WEB_TRACE", "WEB_SERVER_DEBUG", "XSMT_TRACE", "LINE_PATH_TEST", "LINE_PATH_DIAG",
    "WEATHER_TEST", "TIME_TEST", "MEDIA_LINK_TEST", "MEDIA_LINK_DEBUG", "PLAYER_DEBUG", "AMP_DEBUG",
)

# (б) Релізні константи: (файл, ім'я, очікуване значення).
CONSTANTS = (
    ("src/config/weather_config.h", "kRefreshMs", 15 * 60 * 1000),
    ("src/config/weather_config.h", "kUseHttps", False),
    ("src/config/media_link_config.h", "kProtoVer", 6),
)

GITIGNORE_REQUIRED = ("_dumps/", "node_modules/", "*.exe")

# (д) Чого не має бути серед відстежуваних файлів. tools/build_web.py - інструмент, а не артефакт.
TRACKED_ALLOWED = ("tools/build_web.py",)

# (е) Документи, які НЕ перевіряються: ведуться не цим репозиторієм-кроком або історичні.
DOCS_SKIP = ("docs/MASTER_SPEC.md", "docs/UART_CONTRACT.md", "docs/history")
# (шаблон, опис, шаблон рядка-винятку або None)
STALE = (
    (r"HELLO,\s*5", "HELLO,5", r"чужа версія"),
    (r"(proto(_ver)?|kProtoVer|протокол\w*( UART)?)\s*(=\s*)?v?5\b", "protocol 5 as current",
     r"P8a|P8f-b|було|на момент|стар|несумісн"),
    (r"TV Box", "old input 'TV Box'", None),
    (r"ST7789", "old display ST7789", r"kSt7789|історичн"),
    (r"NVS v10|формат[^.]{0,30}\bv10\b", "old settings format v10", None),
    (r"sjorchik/esp32s3-audio-controller", "old repository URL", r"стар"),
    (r"test_host_", "removed test_host_* folders", None),
    (r"сам відновлює", "module restores by itself (pre-P13a)", r"FEATURE_MODULE_SLEEP"),
    (r"AUTOSTART`? має власне", "pre-P13a AUTOSTART wording", None),
)

results = []
notes = []


def check(name, problems):
    results.append((name, problems))


def read(rel):
    with io.open(os.path.join(ROOT, rel), "r", encoding="utf-8", errors="replace") as f:
        return f.read()


def git(*args):
    return subprocess.check_output(("git",) + args, cwd=ROOT).decode("utf-8", "replace")


def check_macros():
    define = re.compile(r"^[ \t]*#[ \t]*define[ \t]+([A-Z][A-Z0-9_]*)(?:[ \t]+(.*))?$")
    seen, bad = {}, []
    for base, _, files in os.walk(os.path.join(ROOT, "src")):
        for fn in sorted(files):
            if not fn.endswith((".h", ".cpp")) or fn == "web_assets_gen.cpp":
                continue
            rel = os.path.relpath(os.path.join(base, fn), ROOT).replace(os.sep, "/")
            for num, line in enumerate(read(rel).splitlines(), 1):
                m = define.match(line)
                if not m or not DEBUG_NAME.search(m.group(1)):
                    continue
                value = re.sub(r"(//|/\*).*", "", m.group(2) or "").strip()
                seen[m.group(1)] = value
                if value != "0":
                    bad.append("%s:%d %s = %s" % (rel, num, m.group(1), value or "(empty)"))
    for m in re.finditer(r"-D\s*([A-Z][A-Z0-9_]*)(?:=(\S+))?", read("platformio.ini")):
        if m.group(1) in DEBUG_INFO_ONLY:
            notes.append("platformio.ini -D%s=%s (log level, not checked)" % (m.group(1), m.group(2)))
        elif DEBUG_NAME.search(m.group(1)) and m.group(2) != "0":
            bad.append("platformio.ini -D%s=%s" % (m.group(1), m.group(2) or "1"))
    bad += ["%s: macro not found" % n for n in REQUIRED_MACROS if n not in seen]
    check("(a) debug/test macros = 0 (%d found)" % len(seen), bad)


def check_constants():
    bad = []
    for rel, name, want in CONSTANTS:
        found = re.findall(r"(?m)^\s*constexpr\s+[\w:]+\s+%s\s*=\s*([^;]+);" % name, read(rel))
        if len(found) != 1:
            bad.append("%s: %s defined %d times" % (rel, name, len(found)))
            continue
        expr = found[0].strip()
        if expr in ("true", "false"):
            value = expr == "true"
        else:
            parts = [p.strip().rstrip("uUlL") for p in expr.split("*")]
            if not all(p.isdigit() for p in parts):
                bad.append("%s: cannot evaluate %s = %s" % (rel, name, expr))
                continue
            value = 1
            for p in parts:
                value *= int(p)
        if type(value) is not type(want) or value != want:
            bad.append("%s: %s = %s (release: %s)" % (rel, name, expr, want))
    check("(b) kRefreshMs / kUseHttps / kProtoVer", bad)


def check_web_assets():
    """build_web.py не має режиму --check, тому збираємо в тимчасовій копії й порівнюємо."""
    out = "src/net/web_assets_gen.cpp"
    with tempfile.TemporaryDirectory() as tmp:
        os.makedirs(os.path.join(tmp, "tools"))
        shutil.copy(os.path.join(ROOT, "tools", "build_web.py"), os.path.join(tmp, "tools"))
        shutil.copytree(os.path.join(ROOT, "webui"), os.path.join(tmp, "webui"))
        run = subprocess.run([sys.executable, os.path.join(tmp, "tools", "build_web.py")],
                             stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        if run.returncode != 0:
            bad = ["build_web.py failed: " + run.stdout.decode("utf-8", "replace")[-300:]]
        elif not os.path.isfile(os.path.join(ROOT, out)):
            bad = [out + " is missing (run: python tools/build_web.py)"]
        else:
            with open(os.path.join(tmp, out), "rb") as a, open(os.path.join(ROOT, out), "rb") as b:
                same = a.read().replace(b"\r\n", b"\n") == b.read().replace(b"\r\n", b"\n")
            bad = [] if same else [out + " differs from webui/ (run: python tools/build_web.py)"]
    check("(c) web_assets_gen.cpp matches webui/", bad)


def check_gitignore():
    lines = set(s.strip() for s in read(".gitignore").splitlines())
    check("(d) .gitignore entries", ["missing: " + p for p in GITIGNORE_REQUIRED if p not in lines])


def tracked_files():
    return [p for p in git("ls-files", "-z").split("\0") if p]


def check_tracked(files):
    bad = []
    for p in files:
        parts = p.split("/")
        if p in TRACKED_ALLOWED:
            continue
        if (p.lower().endswith((".exe", ".bak")) or any(s.startswith("build_") for s in parts)
                or "_dumps" in parts or "node_modules" in parts):
            bad.append(p)
    check("(e) no build artifacts in git", bad)


def check_docs(files):
    docs = [p for p in files
            if (p.startswith("docs/") or p == "README.md") and p.endswith(".md")
            and not p.startswith(DOCS_SKIP)]
    # Нові, ще не додані в git документи теж перевіряємо.
    for p in git("ls-files", "-z", "--others", "--exclude-standard", "--", "docs").split("\0"):
        if p.endswith(".md") and not p.startswith(DOCS_SKIP):
            docs.append(p)
    bad = []
    for rel in sorted(set(docs)):
        if not os.path.isfile(os.path.join(ROOT, rel)):
            continue
        for num, line in enumerate(read(rel).splitlines(), 1):
            for pattern, what, allow in STALE:
                m = re.search(pattern, line)
                if m and not (allow and re.search(allow, line)):
                    bad.append("%s:%d %s: ...%s..." % (rel, num, what, line[max(0, m.start() - 30):m.end() + 30]))
    check("(f) stale text in docs/README (%d files)" % len(set(docs)), bad)


def main():
    try:
        sys.stdout.reconfigure(errors="replace")
    except AttributeError:
        pass
    files = tracked_files()
    check_macros()
    check_constants()
    check_web_assets()
    check_gitignore()
    check_tracked(files)
    check_docs(files)

    print("%-52s %s" % ("check", "result"))
    print("-" * 60)
    for name, problems in results:
        print("%-52s %s" % (name, "FAIL" if problems else "PASS"))
        for p in problems:
            print("    " + p)
    failed = sum(1 for _, p in results if p)
    print("-" * 60)
    for n in notes:
        print("note: " + n)
    print("RESULT: %s (%d of %d checks failed)" % ("FAIL" if failed else "PASS", failed, len(results)))
    print("\ngit status --short (information only):")
    print(git("status", "--short").rstrip() or "    (clean)")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
