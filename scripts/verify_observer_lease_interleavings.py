#!/usr/bin/env python3
"""Enumerate minimal G1b diagnostic-lease interleavings (not a Yuzu test).

Models each successful atomic CAS as one linearization point.
It demonstrates a counterexample allowed by the current diagnostic API,
not a claim that Super Mario Odyssey has executed the failing schedule.
"""
from dataclasses import dataclass
from itertools import permutations

@dataclass
class State:
    phase: str = "Active"
    readers: int = 0
    acquired: bool = False
    destruction_while_reading: bool = False
    successful_acquire_after_quiesce: bool = False

def run(events):
    state = State()
    trace = []
    for event in events:
        if event == "A":  # tryAcquire, same epoch
            success = state.phase == "Active" and state.readers < 2**30 - 1
            if success:
                state.readers += 1
                state.acquired = True
            state.successful_acquire_after_quiesce |= success and state.phase != "Active"
        elif event == "Q":  # tryQuiesce CAS, *independent of reader count*
            success = state.phase == "Active"
            if success:
                state.phase = "Quiescing"
        elif event == "D":  # native destructor does not wait on the lease
            success = True
            state.destruction_while_reading |= state.readers > 0
        elif event == "R":  # release after successful acquire
            success = state.acquired and state.readers > 0
            if success:
                state.readers -= 1
        else:
            raise AssertionError(event)
        trace.append((event, success, state.phase, state.readers))
    return state, trace

def main():
    valid = []
    for events in permutations("AQDR"):
        if events.index("A") > events.index("R"):
            continue
        if events.index("Q") > events.index("D"):
            continue
        state, trace = run(events)
        assert not state.successful_acquire_after_quiesce
        valid.append((events, state, trace))
    unsafe = [(events, trace) for events, state, trace in valid
              if state.destruction_while_reading]
    assert valid and unsafe
    for events, trace in unsafe:
        print("COUNTEREXAMPLE", "".join(events), trace)
    print(f"PASS: {len(valid)} valid schedules, {len(unsafe)} allow destruction while reading")
    print("Atomic Quiescing blocks future admission; it does NOT drain existing readers.")

if __name__ == "__main__":
    main()
