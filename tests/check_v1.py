"""Verify v1 backward compatibility of the parser.

Usage: python3 tests/check_v1.py test_v1.bin test_v1.json
Exits 0 on success, 1 with a message on stderr on failure.

Checks:
- the v1 file does not start with the v2 magic and its size matches
  the v1 layout (12-byte record headers, no file header)
- the JSON produced by auto-detection matches the written values
- --format v1 produces the same result
- --format v2 on the v1 file fails with a nonzero exit code
"""

import json
import os
import subprocess
import sys
import tempfile


def fail(message):
    print(f"FAIL: {message}", file=sys.stderr)
    return 1


EXPECTED_JSON = [
    {"log_level": "WARNING", "log_type": "EXAMPLE1",
     "cpu_usage": 55, "mem_usage": 66, "thread_count": 77},
    {"log_level": "ERROR", "log_type": "EXAMPLE2",
     "src_ip": "10.1.2.3", "dst_ip": "4.5.6.7", "port": 9000},
    {"log_level": "INFO", "log_type": "MSG",
     "msg": "legacy v1 entry"},
]


def check_json(logs, label):
    if len(logs) != len(EXPECTED_JSON):
        return fail(f"{label}: expected {len(EXPECTED_JSON)} entries, got {len(logs)}")
    for i, (entry, want) in enumerate(zip(logs, EXPECTED_JSON), 1):
        for key, value in want.items():
            if entry.get(key) != value:
                return fail(
                    f"{label} entry {i}: expected {key}={value!r}, "
                    f"got {entry.get(key)!r}"
                )
    return None


def main():
    if len(sys.argv) != 3:
        print("Usage: check_v1.py <log.bin> <log.json>", file=sys.stderr)
        return 1

    try:
        with open(sys.argv[1], "rb") as f:
            raw = f.read()
    except OSError as e:
        return fail(f"cannot read {sys.argv[1]}: {e}")

    if raw[:4] == b"LLOG":
        return fail("v1 file unexpectedly starts with the v2 magic")
    expected_size = (12 + 8) + (12 + 34) + (12 + 64)  # EXAMPLE1, EXAMPLE2, MSG
    if len(raw) != expected_size:
        return fail(f"expected v1 file size {expected_size}, got {len(raw)}")

    try:
        with open(sys.argv[2], "r", encoding="utf-8") as f:
            logs = json.load(f)
    except (OSError, json.JSONDecodeError) as e:
        return fail(f"cannot load {sys.argv[2]}: {e}")
    err = check_json(logs, "auto-detect")
    if err is not None:
        return err

    with tempfile.TemporaryDirectory() as tmp:
        forced_json = os.path.join(tmp, "forced_v1.json")
        result = subprocess.run(
            [sys.executable, "parser.py", "-f", sys.argv[1],
             "--header", "litelog.h", "--format", "v1", "-o", forced_json],
            capture_output=True, text=True,
        )
        if result.returncode != 0:
            return fail(f"--format v1 failed: {result.stderr!r}")
        try:
            with open(forced_json, "r", encoding="utf-8") as f:
                logs = json.load(f)
        except (OSError, json.JSONDecodeError) as e:
            return fail(f"cannot load forced-v1 JSON: {e}")
        err = check_json(logs, "--format v1")
        if err is not None:
            return err

        result = subprocess.run(
            [sys.executable, "parser.py", "-f", sys.argv[1],
             "--header", "litelog.h", "--format", "v2",
             "-o", os.path.join(tmp, "forced_v2.json")],
            capture_output=True, text=True,
        )
        if result.returncode == 0:
            return fail("--format v2 on a v1 file should fail, but exited 0")

    print("check_v1: PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
