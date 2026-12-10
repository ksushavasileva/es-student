#!/usr/bin/env python3
"""Copy the ORIGINAL es-book 4.3.2 checker into the current project and run it.

Usage from 431-display directory:
    python scripts/prepare-and-check-4-3-2.py
    python scripts/prepare-and-check-4-3-2.py --port COM5

Requires pyserial and a properly flashed USB-connected Pico.
"""
from pathlib import Path
import shutil
import subprocess
import sys


def main():
    script_dir = Path(__file__).resolve().parent
    book_dir = Path.home() / 'Downloads' / 'es-book-new'
    if not book_dir.is_dir():
        sys.exit(f'Не найдена папка es-book: {book_dir}')

    for filename in ('check-4-3-2.py', 'display_link.py'):
        candidates = sorted(book_dir.rglob(filename))
        candidates = [p for p in candidates if 'Занятие 4.3' in str(p) and 'Практика' in str(p)]
        if not candidates:
            sys.exit(f'Не найден официальный {filename} в {book_dir}')
        source = candidates[0]
        dest = script_dir / filename
        if source.resolve() != dest.resolve():
            shutil.copy2(source, dest)
        print(f'Официальный файл: {dest}', flush=True)

    print('Запускаю ОФИЦИАЛЬНУЮ проверку 4.3.2 из es-book...', flush=True)
    cmd = [sys.executable, str(script_dir / 'check-4-3-2.py'), *sys.argv[1:]]
    result = subprocess.run(cmd, cwd=script_dir.parent, check=False)
    log = script_dir / 'device-4-3-2.log'
    print(f'Путь к настоящему журналу: {log}', flush=True)
    if result.returncode:
        print('Проверка НЕ прошла. Не исправляйте журнал вручную: исправьте прошивку и повторите.', file=sys.stderr)
    return result.returncode


if __name__ == '__main__':
    raise SystemExit(main())
