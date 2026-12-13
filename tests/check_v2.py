"""Validate a v2 log file's binary layout and its parsed JSON.

Usage: python3 tests/check_v2.py test_v2.bin test_v2.json
Exits 0 on success, 1 with a message on stderr on failure.

Checks, independently of parser.py:
- file header: magic, version, header_size, endianness marker,
  zero flags/reserved
- each record: CRC-32 recomputed over header[0:12] + payload
- record count and per-record level/type sequence
- JSON output values match what tests/test_format.c wrote
"""

import binascii
import json
import struct
import sys


def fail(message):
    print(f"FAIL: {message}", file=sys.stderr)
    return 1


# (level, type, data_size) for the 6 records written by test_format.c
EXPECTED_RECORDS = [
    (0, 1, 8),    # INFO EXAMPLE1
    (1, 2, 34),   # WARNING EXAMPLE2
    (2, 3, 34),   # ERROR EXAMPLE3
    (3, 0, 64),   # FATAL MSG
    (0, 1, 8),    # INFO EXAMPLE1
    (1, 0, 64),   # WARNING MSG (SAVE_NOW)
]

EXPECTED_JSON = [
    {"log_level": "INFO", "log_type": "EXAMPLE1",
     "cpu_usage": 10, "mem_usage": 20, "thread_count": 3},
    {"log_level": "WARNING", "log_type": "EXAMPLE2",
     "src_ip": "192.168.0.1", "dst_ip": "1.1.1.1", "port": 443},
    {"log_level": "ERROR", "log_type": "EXAMPLE3",
     "name": "Alice", "level": 7},
    {"log_level": "FATAL", "log_type": "MSG",
     "msg": "v2 round-trip test"},
    {"log_level": "INFO", "log_type": "EXAMPLE1",
     "cpu_usage": 99, "mem_usage": 1, "thread_count": 123456},
    {"log_level": "WARNING", "log_type": "MSG",
     "msg": "v2 round-trip test"},
]


def main():
    if len(sys.argv) != 3:
        print("Usage: check_v2.py <log.bin> <log.json>", file=sys.stderr)
        return 1

    try:
        with open(sys.argv[1], "rb") as f:
            raw = f.read()
    except OSError as e:
        return fail(f"cannot read {sys.argv[1]}: {e}")

    if len(raw) < 16:
        return fail(f"file too short for a v2 header: {len(raw)} bytes")
    magic, version, header_size, marker, flags, reserved = struct.unpack_from(
        "<4sHHHHI", raw, 0
    )
    if magic != b"LLOG":
        return fail(f"bad magic {magic!r}")
    if version != 2:
        return fail(f"expected format version 2, got {version}")
    if header_size != 16:
        return fail(f"expected header_size 16, got {header_size}")
    if marker != 0x0102:
        return fail(f"expected endianness marker 0x0102, got 0x{marker:04X}")
    if raw[8:10] != b"\x02\x01":
        return fail(f"marker bytes should be 02 01 (little-endian), got {raw[8:10].hex()}")
    if flags != 0 or reserved != 0:
        return fail(f"flags/reserved should be 0, got flags={flags} reserved={reserved}")

    offset = header_size
    records = []
    while offset < len(raw):
        if len(raw) - offset < 16:
            return fail(f"truncated record header at offset {offset}")
        timestamp, level, ltype, data_size, stored_crc = struct.unpack_from(
            "<IHHII", raw, offset
        )
        payload = raw[offset + 16:offset + 16 + data_size]
        if len(payload) != data_size:
            return fail(f"truncated payload at offset {offset}")
        computed_crc = binascii.crc32(raw[offset:offset + 12] + payload) & 0xFFFFFFFF
        if computed_crc != stored_crc:
            return fail(
                f"record {len(records) + 1}: CRC mismatch "
                f"(stored 0x{stored_crc:08X}, computed 0x{computed_crc:08X})"
            )
        if timestamp == 0:
            return fail(f"record {len(records) + 1}: timestamp is 0")
        records.append((level, ltype, data_size))
        offset += 16 + data_size

    if records != EXPECTED_RECORDS:
        return fail(f"record sequence mismatch: got {records}, expected {EXPECTED_RECORDS}")

    try:
        with open(sys.argv[2], "r", encoding="utf-8") as f:
            logs = json.load(f)
    except (OSError, json.JSONDecodeError) as e:
        return fail(f"cannot load {sys.argv[2]}: {e}")

    if len(logs) != len(EXPECTED_JSON):
        return fail(f"expected {len(EXPECTED_JSON)} JSON entries, got {len(logs)}")
    for i, (entry, want) in enumerate(zip(logs, EXPECTED_JSON), 1):
        for key, value in want.items():
            if entry.get(key) != value:
                return fail(
                    f"entry {i}: expected {key}={value!r}, got {entry.get(key)!r}"
                )

    print("check_v2: PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
