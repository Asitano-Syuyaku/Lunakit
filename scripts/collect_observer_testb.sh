#!/usr/bin/env bash
set -eu
cd "$(dirname "$0")/.."
exec python3 - "$@" <<'PY'
from pathlib import Path
import shutil
import time
import sys

root = Path(__import__('os').environ['YUZU_DATA_DIR'])
log = root / 'log/yuzu_log.txt'
if len(sys.argv) > 3:
    raise SystemExit('Usage: collect_observer_testb.sh [output-directory] [script-name]')
script = sys.argv[2] if len(sys.argv) == 3 else 'billding.stas'
replay = root / 'sdmc/smo/tas/replay' / script
output = Path(sys.argv[1]) if len(sys.argv) >= 2 else Path('build-hakkun/research/testb')
output.mkdir(parents=True, exist_ok=True)
if any(output.glob('run-*.replay')) or (output / 'yuzu_log.txt').exists():
    raise SystemExit(f'{output} already contains results; move them before starting another collection.')

def signature():
    try:
        stat = replay.stat()
        return stat.st_ino, stat.st_size, stat.st_mtime_ns, stat.st_ctime_ns
    except FileNotFoundError:
        return None

previous = signature()
pending = previous
changed = time.monotonic()
count = 0
print(f'Waiting for {script} recordings. Press Ctrl+C after all runs.', flush=True)
try:
    while True:
        time.sleep(.25)
        current = signature()
        if current != pending:
            pending, changed = current, time.monotonic()
        if current is None or current == previous or time.monotonic() - changed < 2:
            continue
        if not current[1] or current[1] % 104:
            continue
        try:
            data = replay.read_bytes()
            if signature() != current or len(data) != current[1]:
                continue
            with (output / f'run-{count + 1}.replay').open('xb') as file:
                file.write(data)
        except FileNotFoundError:
            continue
        count += 1
        previous = current
        print(f'Copied run {count}: {len(data) // 104} frames', flush=True)
except KeyboardInterrupt:
    print('\nStopping collection.', flush=True)
    try:
        shutil.copyfile(log, output / 'yuzu_log.txt')
        print(f'Copied Yuzu log to {output / "yuzu_log.txt"}', flush=True)
    except OSError as error:
        print(f'Could not copy Yuzu log: {error}', flush=True)
    print(f'Recordings copied: {count}', flush=True)
PY
