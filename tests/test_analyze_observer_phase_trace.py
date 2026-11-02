#!/usr/bin/env python3
import importlib.util
from pathlib import Path
import sys

sys.dont_write_bytecode = True

root = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("phase", root / "scripts/analyze_observer_phase_trace.py")
phase = importlib.util.module_from_spec(spec)
spec.loader.exec_module(phase)

text = """Observer phase trace: session 1 events 8 overwritten 0 dropped 0 writers 0 skipped updates 0 outside events 0 stopped
  #0 frame 7 update 3 +0us thread 11 scene 100 collider 200 camera collider update begin bits 3f800000 40000000 40400000 flag 0
  #1 frame 7 update 3 +1us thread 11 scene 100 collider 200 camera collider input B bits 40400000 40800000 40a00000 flag 0
  #2 frame 7 search 8 +2us thread 11 scene 100 collision-user 210 sphere-bits 40000000 40400000 40800000 radius-bits 40000000
  #3 frame 7 search 8 +3us thread 11 scene 100 collision-user 210 candidates 128 capacity 128
  #4 frame 7 update 3 +4us thread 11 scene 100 collider 200 camera collider update end
  #5 frame 7 search 9 +5us thread 11 scene 100 collision-user 210 sphere-bits 00000000 00000000 00000000 radius-bits 3f800000
  #6 frame 7 search 9 +6us thread 11 scene 100 collision-user 210 candidates 4 capacity 128
  #7 frame 7 director 0 thread 11 scene 100 native movement end
"""
result = phase.analyze(text)
assert result["session"] == 1 and result["paired_searches"] == 2
assert result["complete_collider_updates"] == 1 and result["paired_with_unique_collider"] == 1
assert result["centers_compared"] == 1 and result["center_bit_mismatches"] == 0
assert result["radius_lower_bound_checks"] == 1 and result["radius_below_lower_bound"] == 0
short_radius = phase.analyze(text.replace("radius-bits 40000000", "radius-bits 3f800000"))
assert short_radius["radius_below_lower_bound"] == 1
assert result["candidate_min"] == 4 and result["candidate_max"] == 128 and result["capacity_reached"] == 1
assert result["search_us_min"] == 1 and result["search_us_max"] == 1
assert result["collider_update_us_min"] == 4 and result["collider_update_us_max"] == 4
assert phase.expected_center((0x7fc00000, 0, 0), (0, 0, 0)) is None
legacy = """Observer phase trace: session 2 events 7 overwritten 0 dropped 0 writers 0 skipped updates 0 outside events 0 stopped
 #10 frame 9 thread 11 scene 100 native movement begin
 #11 frame 9 thread 11 scene 100 camera execute begin
 #12 frame 9 thread 11 scene 100 camera execute end
 #13 frame 9 thread 11 scene 100 collision execute begin
 #14 frame 9 thread 11 scene 100 collision execute end
 #15 frame 9 thread 11 scene 100 native movement end
 #16 frame 9 thread 11 scene 100 collision-user 210 sphere-bits 00000000 00000000 00000000 radius-bits 3f800000
"""
old_result = phase.analyze(text + legacy)
assert old_result["session"] == 2 and old_result["legacy_sphere_entries_without_search_id"] == 1
assert old_result["complete_simple_phase_frames"] == 1 and old_result["camera_before_collision_frames"] == 1
tagged = """Observer phase trace: session 3 events 5 overwritten 0 dropped 0 writers 0 skipped updates 0 outside events 0 stopped
 #0 frame 10 +0us thread 11 scene 100 native movement begin tas_frame 42 tas_flags 5 tas_total 120
 #1 frame 10 +1us thread 11 scene 100 director 200 camera pose position bits 3f800000 00000000 00000000 main 1
 #2 frame 10 +2us thread 11 scene 100 director 200 camera pose target bits 00000000 3f800000 00000000 main 1
 #3 frame 10 +3us thread 11 scene 100 director 200 camera pose up bits 00000000 00000000 3f800000 main 1
 #4 frame 10 +4us thread 11 scene 100 director 200 camera projection bits 42c80000 47c35000 3fe38e39 41f00000 main 1
"""
tagged_result = phase.analyze(tagged)
assert tagged_result["tas_running_frames"] == 1 and tagged_result["tas_end_pending_frames"] == 1
assert tagged_result["main_camera_pose_complete_frames"] == 1
try:
    phase.analyze("no trace")
    raise AssertionError("missing header accepted")
except ValueError:
    pass
