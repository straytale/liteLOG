"""CRC corruption-detection test.

Usage: python3 tests/check_crc_corruption.py test_v2.bin
Exits 0 on success, 1 with a message on stderr on failure.

Two tampering scenarios on copies of the v2 log file:
1. Flip one payload byte of record 2. The parser must exit nonzero,
   report record 2's CRC mismatch on stderr, exclude record 2 from
   the JSON, and keep the other records intact.
2. Flip one header byte (the level field) of record 1. The parser
   must likewise report record 1 (the CRC covers the header too).
"""

import json
import os
import struct
import subprocess
import sys
import tempfile


def fail(message):
    print(f"FAIL: {message}", file=sys.stderr)
    return 1


def record_offsets(raw):
    """Return [(header_offset, data_size), ...] for a v2 file."""
    header_size = struct.unpack_from("<H", raw, 6)[0]
    offsets = []
    offset = header_size
    while offset < len(raw):
        data_size = struct.unpack_from("<I", raw, offset + 8)[0]
        offsets.append((offset, data_size))
        offset += 16 + data_size
    return offsets


def run_parser(bin_path, json_path):
    return subprocess.run(
        [sys.executable, "parser.py", "-f", bin_path,
         "--header", "litelog.h", "-o", json_path],
        capture_output=True, text=True,
    )


def main():
    if len(sys.argv) != 2:
        print("Usage: check_crc_corruption.py <v2 log.bin>", file=sys.stderr)
        return 1

    try:
        with open(sys.argv[1], "rb") as f:
            raw = bytearray(f.read())
    except OSError as e:
        return fail(f"cannot read {sys.argv[1]}: {e}")

    offsets = record_offsets(bytes(raw))
    if len(offsets) < 3:
        return fail(f"need at least 3 records, got {len(offsets)}")
    total = len(offsets)

    with tempfile.TemporaryDirectory() as tmp:
        # Scenario 1: flip a payload byte of record 2.
        tampered = bytearray(raw)
        rec2_header, _ = offsets[1]
        tampered[rec2_header + 16] ^= 0xFF  # first payload byte
        bin_path = os.path.join(tmp, "corrupt_payload.bin")
        json_path = os.path.join(tmp, "corrupt_payload.json")
        with open(bin_path, "wb") as f:
            f.write(tampered)

        result = run_parser(bin_path, json_path)
        if result.returncode == 0:
            return fail("parser exited 0 on a payload-corrupted file")
        if "record 2" not in result.stderr or "CRC" not in result.stderr:
            return fail(
                f"parser did not report record 2 CRC mismatch; stderr: {result.stderr!r}"
            )
        try:
            with open(json_path, "r", encoding="utf-8") as f:
                logs = json.load(f)
        except (OSError, json.JSONDecodeError) as e:
            return fail(f"cannot load parser JSON output: {e}")
        if len(logs) != total - 1:
            return fail(
                f"expected {total - 1} entries after skipping record 2, got {len(logs)}"
            )
        # Record 1 (EXAMPLE1 cpu=10) and record 3 (EXAMPLE3 Alice)
        # must survive intact around the skipped record.
        if logs[0].get("cpu_usage") != 10:
            return fail(f"record 1 damaged in output: {logs[0]!r}")
        if logs[1].get("name") != "Alice":
            return fail(f"record 3 damaged in output: {logs[1]!r}")

        # Scenario 2: flip a header byte (level) of record 1.
        tampered = bytearray(raw)
        rec1_header, _ = offsets[0]
        tampered[rec1_header + 4] ^= 0xFF  # level low byte
        bin_path = os.path.join(tmp, "corrupt_header.bin")
        json_path = os.path.join(tmp, "corrupt_header.json")
        with open(bin_path, "wb") as f:
            f.write(tampered)

        result = run_parser(bin_path, json_path)
        if result.returncode == 0:
            return fail("parser exited 0 on a header-corrupted file")
        if "record 1" not in result.stderr or "CRC" not in result.stderr:
            return fail(
                f"parser did not report record 1 CRC mismatch; stderr: {result.stderr!r}"
            )
        try:
            with open(json_path, "r", encoding="utf-8") as f:
                logs = json.load(f)
        except (OSError, json.JSONDecodeError) as e:
            return fail(f"cannot load parser JSON output: {e}")
        if len(logs) != total - 1:
            return fail(
                f"expected {total - 1} entries after skipping record 1, got {len(logs)}"
            )
        if logs[0].get("src_ip") != "192.168.0.1":
            return fail(f"record 2 damaged in output: {logs[0]!r}")

    print("check_crc_corruption: PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
