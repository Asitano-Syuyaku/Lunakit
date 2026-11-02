#!/usr/bin/env python3
import importlib.util
from pathlib import Path
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
root = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(root / "scripts"))
spec = importlib.util.spec_from_file_location("compare", root / "scripts/compare_observer_tas_camera.py")
compare = importlib.util.module_from_spec(spec)
spec.loader.exec_module(compare)


def sample(session, x="3f800000", flags=1, extra=""):
    return f"""Observer phase trace: session {session} events 5 overwritten 10 dropped 0 writers 0 skipped updates 0 outside events 0 stopped
 #0 frame 7 +0us thread 11 scene 100 native movement begin tas_frame 42 tas_flags {flags} tas_total 120
 #1 frame 7 +1us thread 11 scene 100 director 200 camera pose position bits {x} 00000000 00000000 main 1
 #2 frame 7 +2us thread 11 scene 100 director 200 camera pose target bits 00000000 3f800000 00000000 main 1
 #3 frame 7 +3us thread 11 scene 100 director 200 camera pose up bits 00000000 00000000 3f800000 main 1
 #4 frame 7 +4us thread 11 scene 100 director 200 camera projection bits 42c80000 47c35000 3fe38e39 41f00000 main 1
{extra}"""


left = compare.snapshots(sample(1), -1)
right = compare.snapshots(sample(2), -1)
assert compare.compare(left, right)["compared"] == 1
assert compare.compare(left, right)["differences"] == []
legacy = sample(1).replace(" tas_total 120", "")
assert compare.snapshots(legacy, -1)["omitted"] == 1
legacy_snapshot = compare.snapshots(legacy, -1, allow_missing_total=True)
legacy_result = compare.compare(legacy_snapshot, right)
assert legacy_result["compared"] == 1 and legacy_result["missing_total"] == 1 and not legacy_result["differences"]
different_total = compare.snapshots(sample(2).replace("tas_total 120", "tas_total 121"), -1)
assert compare.compare(left, different_total)["differences"] == [(42, False)]
changed = compare.snapshots(sample(2, "40000000"), -1)
assert compare.compare(left, changed)["differences"] == [(42, False)]
projection_changed = compare.snapshots(sample(2).replace("41f00000", "420c0000"), -1)
assert compare.compare(left, projection_changed)["differences"] == [(42, False)]
pending = compare.snapshots(sample(2, flags=5), -1)
assert (42, True) in pending["frames"]
try:
    compare.snapshots(sample(1).replace("dropped 0", "dropped 1"), -1)
    raise AssertionError("dropped trace accepted")
except ValueError:
    pass
duplicate = """ #5 frame 8 +5us thread 11 scene 100 native movement begin tas_frame 42 tas_flags 1 tas_total 120
 #6 frame 8 +6us thread 11 scene 100 director 200 camera pose position bits 3f800000 00000000 00000000 main 1
 #7 frame 8 +7us thread 11 scene 100 director 200 camera pose target bits 00000000 3f800000 00000000 main 1
 #8 frame 8 +8us thread 11 scene 100 director 200 camera pose up bits 00000000 00000000 3f800000 main 1
 #9 frame 8 +9us thread 11 scene 100 director 200 camera projection bits 42c80000 47c35000 3fe38e39 41f00000 main 1
"""
try:
    compare.snapshots(sample(1, extra=duplicate), -1)
    raise AssertionError("duplicate TAS frame accepted")
except ValueError:
    pass
with tempfile.TemporaryDirectory() as tmp:
    path = Path(tmp) / "log.txt"
    path.write_text(sample(1))
    result = subprocess.run([sys.executable, str(root / "scripts/compare_observer_tas_camera.py"), str(path), str(path),
                             "--baseline-index", "0", "--candidate-index", "-1"], capture_output=True)
    assert result.returncode == 2 and b"same trace" in result.stderr
    path.write_text(legacy + "\n" + sample(2))
    result = subprocess.run([sys.executable, str(root / "scripts/compare_observer_tas_camera.py"), str(path), str(path),
                             "--baseline-index", "-2", "--allow-missing-total"], capture_output=True)
    assert result.returncode == 2 and b"unknown script length: 1" in result.stdout
