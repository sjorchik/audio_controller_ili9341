#!/usr/bin/env python3
"""P8a: збирає й запускає тести клієнта списку файлів на ПК (g++ -std=c++17, ASan + UBSan).

  python tools/run_media_list_tests.py

Потрібні g++ і src/ репозиторію S3. Тести використовують src/proto/list_codec.h media_esp32 (лежить у
test/media_list_native/stubs/proto/ разом із заглушками його залежностей) як «модуль».
"""
import os, subprocess, sys

root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
t = os.path.join(root, 'test', 'media_list_native')
out = os.path.join(root, 'build_media_list_test')
src = [os.path.join(root, 'src', p) for p in (
    'core/media_list.cpp', 'core/media_link_core.cpp', 'core/media_protocol.cpp', 'net/media_list_json.cpp')]
base = ['g++', '-std=c++17', '-g', '-O1', '-Wall', '-Wextra',
        '-I', os.path.join(root, 'src'), '-I', os.path.join(t, 'stubs'),
        os.path.join(t, 'test_media_list.cpp')] + src + ['-o', out]
san = ['-fsanitize=address,undefined', '-fno-sanitize-recover=undefined']
cmd = base[:6] + san + base[6:]
print(' '.join(cmd))
if subprocess.call(cmd) != 0:
    # Деякі збірки g++ (наприклад w64devkit на Windows) не мають бібліотек санітайзерів: збираємо без них.
    print('\n[!] Збірка з ASan/UBSan не вдалась; повтор БЕЗ санітайзерів (перевірки логіки ті самі, виявлення помилок пам\'яті слабше).')
    if subprocess.call(base) != 0:
        sys.exit(2)
sys.exit(subprocess.call([out]))
