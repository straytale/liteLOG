"""Verify the append-guard recovery output.

Usage: python3 tests/check_append_guard.py test_guard.bin test_guard.json
Exits 0 on success, 1 with a message on stderr on failure.

After tests/test_append_guard.c recovers from a foreign file, the
log must be a fresh v2 file holding exactly the one retained entry.
"""

import json
import sys


def fail(message):
    print(f"FAIL: {message}", file=sys.stderr)
    return 1


def main():
    if len(sys.argv) != 3:
        print("Usage: check_append_guard.py <log.bin> <log.json>", file=sys.stderr)
        return 1

    try:
        with open(sys.argv[1], "rb") as f:
            raw = f.read()
    except OSError as e:
        return fail(f"cannot read {sys.argv[1]}: {e}")
    if raw[:4] != b"LLOG":
        return fail("recovered file does not start with the v2 magic")

    try:
        with open(sys.argv[2], "r", encoding="utf-8") as f:
            logs = json.load(f)
    except (OSError, json.JSONDecodeError) as e:
        return fail(f"cannot load {sys.argv[2]}: {e}")

    if len(logs) != 1:
        return fail(f"expected exactly 1 retained entry, got {len(logs)}")
    entry = logs[0]
    expected = {"log_level": "INFO", "log_type": "EXAMPLE1",
                "cpu_usage": 11, "mem_usage": 22, "thread_count": 33}
    for key, value in expected.items():
        if entry.get(key) != value:
            return fail(f"expected {key}={value!r}, got {entry.get(key)!r}")

    print("check_append_guard: PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
