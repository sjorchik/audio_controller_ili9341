#!/usr/bin/env python3
"""[P1] Збирає й запускає тести лінка з media-модулем на ПК (потрібен g++ / clang++ з C++17).
Запуск з кореня проєкту:  python tools/run_media_link_tests.py
Якщо компілятор підтримує -fsanitize (Linux / MinGW-w64 з libasan), тести йдуть із ASan+UBSan."""
import os, shutil, subprocess, sys, tempfile

root = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
srcs = [os.path.join(root, p) for p in (
    "test/media_link_native/test_media_link.cpp", "src/core/media_protocol.cpp", "src/core/media_link_core.cpp",
    "src/core/media_list.cpp")]
cxx = next((c for c in ("g++", "clang++", "c++") if shutil.which(c)), None)
if not cxx:
    sys.exit("Не знайдено g++ / clang++ (на Windows: MSYS2 MinGW-w64 або WSL)")
exe = os.path.join(tempfile.gettempdir(), "media_link_tests" + (".exe" if os.name == "nt" else ""))
base = [cxx, "-std=c++17", "-Wall", "-Wextra", "-g", "-I" + os.path.join(root, "src")] + srcs + ["-o", exe]
r = subprocess.run(base + ["-fsanitize=address,undefined"], capture_output=True, text=True)
if r.returncode != 0:
    print("(без санітайзерів)")
    r = subprocess.run(base, capture_output=True, text=True)
if r.returncode != 0:
    sys.exit(r.stderr)
sys.exit(subprocess.run([exe]).returncode)
