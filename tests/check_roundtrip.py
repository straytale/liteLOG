"""Round-trip check: verify the JSON produced from example.c's log.bin.

Usage: python3 tests/check_roundtrip.py log.json
Exits 0 on success, 1 with a message on stderr on failure.
"""

import json
import sys


def fail(message):
    print(f"FAIL: {message}", file=sys.stderr)
    return 1


def main():
    if len(sys.argv) != 2:
        print("Usage: check_roundtrip.py <log.json>", file=sys.stderr)
        return 1

    try:
        with open(sys.argv[1], "r", encoding="utf-8") as f:
            logs = json.load(f)
    except (OSError, json.JSONDecodeError) as e:
        return fail(f"cannot load {sys.argv[1]}: {e}")

    if len(logs) != 4:
        return fail(f"expected 4 log entries, got {len(logs)}")

    for i, entry in enumerate(logs, 1):
        log_time = entry.get("log_time")
        if not isinstance(log_time, str) or not log_time:
            return fail(f"entry {i}: missing or invalid log_time")

    expected = [
        {
            "log_level": "WARNING",
            "log_type": "EXAMPLE1",
            "cpu_usage": 45,
            "mem_usage": 30,
            "thread_count": 5,
        },
        {
            "log_level": "ERROR",
            "log_type": "EXAMPLE2",
            "src_ip": "10.0.0.1",
            "dst_ip": "8.8.8.8",
            "port": 8080,
        },
        {
            "log_level": "FATAL",
            "log_type": "EXAMPLE3",
            "name": "TestUser",
            "level": 1,
        },
        {
            "log_level": "INFO",
            "log_type": "MSG",
        },
    ]

    for i, (entry, want) in enumerate(zip(logs, expected), 1):
        for key, value in want.items():
            if entry.get(key) != value:
                return fail(
                    f"entry {i}: expected {key}={value!r}, got {entry.get(key)!r}"
                )

    msg = logs[3].get("msg", "")
    if not msg.startswith("This is a test log message."):
        return fail(f"entry 4: unexpected msg {msg!r}")

    print("check_roundtrip: PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
