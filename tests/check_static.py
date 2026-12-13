"""Verify the static-buffer round-trip output.

Usage: python3 tests/check_static.py test_static.json
Exits 0 on success, 1 with a message on stderr on failure.

tests/test_static.c writes 40 EXAMPLE1 entries (thread_count 0..39)
with a WARNING MSG entry after entries 13, 26 and 39 (i = 12, 25,
38), for 43 records total, through a 256-byte static pool.
"""

import json
import sys


def fail(message):
    print(f"FAIL: {message}", file=sys.stderr)
    return 1


def main():
    if len(sys.argv) != 2:
        print("Usage: check_static.py <log.json>", file=sys.stderr)
        return 1

    try:
        with open(sys.argv[1], "r", encoding="utf-8") as f:
            logs = json.load(f)
    except (OSError, json.JSONDecodeError) as e:
        return fail(f"cannot load {sys.argv[1]}: {e}")

    if len(logs) != 43:
        return fail(f"expected 43 entries, got {len(logs)}")

    example1 = [e for e in logs if e.get("log_type") == "EXAMPLE1"]
    msgs = [e for e in logs if e.get("log_type") == "MSG"]
    if len(example1) != 40:
        return fail(f"expected 40 EXAMPLE1 entries, got {len(example1)}")
    if len(msgs) != 3:
        return fail(f"expected 3 MSG entries, got {len(msgs)}")

    for i, entry in enumerate(example1):
        if entry.get("thread_count") != i:
            return fail(
                f"EXAMPLE1 #{i}: expected thread_count={i}, "
                f"got {entry.get('thread_count')!r} (order or content lost)"
            )
        if entry.get("cpu_usage") != i % 100 or entry.get("mem_usage") != 100 - (i % 100):
            return fail(f"EXAMPLE1 #{i}: unexpected field values {entry!r}")
        if entry.get("log_level") != "INFO":
            return fail(f"EXAMPLE1 #{i}: unexpected level {entry.get('log_level')!r}")

    for i, entry in enumerate(msgs):
        if entry.get("msg") != "static pool entry":
            return fail(f"MSG #{i}: unexpected msg {entry.get('msg')!r}")
        if entry.get("log_level") != "WARNING":
            return fail(f"MSG #{i}: unexpected level {entry.get('log_level')!r}")

    # Interleaving: each MSG directly follows EXAMPLE1 #12, #25, #38.
    msg_positions = [idx for idx, e in enumerate(logs) if e.get("log_type") == "MSG"]
    if msg_positions != [13, 27, 41]:
        return fail(f"unexpected MSG positions {msg_positions}, expected [13, 27, 41]")

    print("check_static: PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
