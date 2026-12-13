import re
import struct
import sys
import time
import argparse
import binascii
import json

# --- Binary log formats ---
# v2 (default): 16-byte file header (magic "LLOG", version uint16,
# header_size uint16, endianness marker uint16, flags uint16,
# reserved uint32; all little-endian), then records of a 16-byte
# header (timestamp uint32, level uint16, type uint16,
# data_size uint32, crc32 uint32) followed by data_size payload
# bytes. The CRC-32 (IEEE 802.3, reflected polynomial 0xEDB88320,
# initial value 0xFFFFFFFF, final XOR 0xFFFFFFFF -- the same as
# binascii.crc32) covers the first 12 header bytes plus the payload.
# v1 (legacy): no file header; records of a 12-byte header
# (timestamp, level, type, data_size) followed by the payload.
# All multi-byte integers are little-endian ("<"). Payloads are raw
# struct images interpreted with the packed little-endian schema
# derived from litelog.h; see README "檔案格式" for the full layout.
FILE_MAGIC = b"LLOG"
V2_FILE_HEADER_FORMAT = "<4sHHHHI"
V2_FILE_HEADER_SIZE = struct.calcsize(V2_FILE_HEADER_FORMAT)  # 16
V2_ENDIAN_MARKER = 0x0102
V2_RECORD_HEADER_FORMAT = "<IHHII"
V2_RECORD_HEADER_SIZE = struct.calcsize(V2_RECORD_HEADER_FORMAT)  # 16
V1_RECORD_HEADER_FORMAT = "<IHHI"
V1_RECORD_HEADER_SIZE = struct.calcsize(V1_RECORD_HEADER_FORMAT)  # 12

# --- C type to Python struct format mapping ---
CTYPE_TO_STRUCT = {
    "uint8_t": "B",
    "int8_t": "b",
    "uint16_t": "H",
    "uint32_t": "I",
    "int16_t": "h",
    "int32_t": "i",
    "uint64_t": "Q",
    "int64_t": "q",
    "float": "f",
    "double": "d",
    "char": "s",  # arrays handled separately
}


def parse_defines(code: str, prefix: str):
    """
    Extract #define constants with a given prefix.
    Returns {int_value: name}.
    Skips *_MAX and *_ALL.
    """
    defines = {}
    for line in code.splitlines():
        m = re.match(rf"#define\s+{prefix}([A-Za-z0-9_]+)\s*\((\d+)[Uu]?\)", line)
        if m:
            name, val = m.groups()
            if name.upper() in ("MAX", "ALL"):
                continue
            value = int(val)
            if value in defines:
                print(
                    f"Warning: duplicate value {value} for {prefix}{name} "
                    f"(already {prefix}{defines[value]}); keeping the first",
                    file=sys.stderr,
                )
                continue
            defines[value] = name
    return defines


def parse_structs(code: str, log_types):
    """
    Parse typedef struct definitions and build the schema.

    Structs are paired with log data types by name: the struct
    LOG_DATA_<NAME> belongs to LOG_DATA_TYPE_<NAME>. Structs that are
    not named LOG_DATA_* (e.g. the internal LOG_ENTRY) are ignored.
    Returns {type_value: (format, [field names], struct name)}.
    """
    schema = {}
    name_to_value = {name: value for value, name in log_types.items()}

    # Strip block comments so they cannot confuse field parsing.
    code_no_block_comments = re.sub(r"/\*.*?\*/", "", code, flags=re.DOTALL)
    struct_blocks = re.findall(
        r"typedef\s+struct\s*{([^}]*)}\s*([A-Za-z0-9_]+)",
        code_no_block_comments,
        re.MULTILINE | re.DOTALL,
    )

    for block, name in struct_blocks:
        if not name.startswith("LOG_DATA_"):
            continue  # internal struct, not log data

        suffix = name[len("LOG_DATA_"):]
        if suffix not in name_to_value:
            print(
                f"Warning: struct {name} has no matching "
                f"LOG_DATA_TYPE_{suffix} define; skipped",
                file=sys.stderr,
            )
            continue

        value = name_to_value[suffix]
        if value in schema:
            print(
                f"Warning: duplicate struct for type {suffix}; "
                f"keeping {schema[value][2]}, skipping {name}",
                file=sys.stderr,
            )
            continue

        fields = []
        fmt = ""
        supported = True
        for raw_line in block.splitlines():
            line = raw_line.split("//", 1)[0].strip().rstrip(";").strip()
            if not line:
                continue

            m = re.match(r"(\w+)\s+([A-Za-z0-9_]+)(\[(\d+)\])?\s*$", line)
            if not m:
                print(
                    f"Warning: unsupported field line in {name}: "
                    f"{raw_line.strip()!r}; struct skipped",
                    file=sys.stderr,
                )
                supported = False
                break
            ctype, field, _, arrlen = m.groups()

            if ctype == "char":
                fmt += f"{arrlen}s" if arrlen else "s"
            elif arrlen:
                print(
                    f"Warning: array field '{field}' of type {ctype} in "
                    f"{name} is not supported; struct skipped",
                    file=sys.stderr,
                )
                supported = False
                break
            elif ctype in CTYPE_TO_STRUCT:
                fmt += CTYPE_TO_STRUCT[ctype]
            else:
                print(
                    f"Warning: unsupported field type '{ctype}' for "
                    f"field '{field}' in {name}; struct skipped",
                    file=sys.stderr,
                )
                supported = False
                break

            fields.append(field)

        if not supported:
            continue
        if not fmt:
            print(f"Warning: struct {name} has no fields; skipped", file=sys.stderr)
            continue
        schema[value] = (fmt, fields, name)

    for value, type_name in sorted(log_types.items()):
        if value not in schema:
            print(
                f"Warning: no struct schema for log type {type_name}; "
                f"its entries will be shown as raw hex",
                file=sys.stderr,
            )

    return schema


def decode_entry(timestamp, level, ltype, data, log_levels, log_types, log_schema):
    """
    Decode one record into a dictionary.
    Returns (entry, ok); ok is False if the timestamp is invalid.
    """
    ok = True
    try:
        log_time = time.strftime(
            "%Y-%m-%d %H:%M:%S", time.localtime(timestamp)
        )
    except (OverflowError, OSError, ValueError):
        print(f"Warning: invalid timestamp {timestamp}", file=sys.stderr)
        log_time = f"INVALID({timestamp})"
        ok = False

    entry = {
        "log_time": log_time,
        "log_level": log_levels.get(level, f"UNKNOWN({level})"),
        "log_type": log_types.get(ltype, f"UNKNOWN({ltype})"),
    }

    if ltype in log_schema:
        fmt, fields, struct_name = log_schema[ltype]
        expected_size = struct.calcsize("<" + fmt)
        if expected_size == len(data):
            values = struct.unpack("<" + fmt, data)
            for field, val in zip(fields, values):
                if isinstance(val, (bytes, bytearray)):
                    val = val.split(b"\x00", 1)[0].decode(errors="ignore")
                entry[field] = val
        else:
            print(
                f"Warning: size mismatch for {struct_name}: schema "
                f"expects {expected_size} bytes, record has "
                f"{len(data)} (struct padding or layout differs?); "
                f"showing raw hex",
                file=sys.stderr,
            )
            entry["raw"] = data.hex()
    else:
        entry["raw"] = data.hex()

    return entry, ok


def parse_v1_records(raw, log_levels, log_types, log_schema):
    """Parse legacy v1 records (no file header, no CRC)."""
    logs = []
    ok = True
    offset = 0
    record_index = 0
    while offset < len(raw):
        record_index += 1
        if len(raw) - offset < V1_RECORD_HEADER_SIZE:
            print(
                f"Error: corrupted header at record {record_index} (too short)",
                file=sys.stderr,
            )
            ok = False
            break

        timestamp, level, ltype, data_size = struct.unpack_from(
            V1_RECORD_HEADER_FORMAT, raw, offset
        )
        offset += V1_RECORD_HEADER_SIZE
        data = raw[offset:offset + data_size]
        if len(data) != data_size:
            print(
                f"Error: truncated record {record_index}: expected "
                f"{data_size} bytes, got {len(data)}",
                file=sys.stderr,
            )
            ok = False
            break
        offset += data_size

        entry, entry_ok = decode_entry(
            timestamp, level, ltype, data, log_levels, log_types, log_schema
        )
        ok = ok and entry_ok
        logs.append(entry)
    return logs, ok, []


def parse_v2_records(raw, log_levels, log_types, log_schema):
    """
    Parse v2 records: validate the file header, then verify each
    record's CRC-32. Records that fail CRC validation are reported
    by index on stderr, excluded from the output, and parsing
    continues with the next record (using the record's data_size to
    advance). A truncated header or payload stops parsing, because
    the next record boundary is unknown. Returns
    (logs, ok, corrupt_record_indices); ok is False on any
    corruption or format error. Raises ValueError for an invalid
    file header.
    """
    if len(raw) < V2_FILE_HEADER_SIZE:
        raise ValueError(
            f"file is {len(raw)} bytes, shorter than the "
            f"{V2_FILE_HEADER_SIZE}-byte v2 file header"
        )

    magic, version, header_size, marker, _flags, _reserved = struct.unpack_from(
        V2_FILE_HEADER_FORMAT, raw, 0
    )
    if magic != FILE_MAGIC:
        raise ValueError(f"bad magic {magic!r}, expected {FILE_MAGIC!r}")
    if version != 2:
        raise ValueError(f"unsupported format version {version} (expected 2)")
    if header_size < V2_FILE_HEADER_SIZE or header_size > len(raw):
        raise ValueError(f"invalid header_size {header_size}")
    if marker != V2_ENDIAN_MARKER:
        raise ValueError(
            f"endianness marker mismatch: got 0x{marker:04X}, "
            f"expected 0x{V2_ENDIAN_MARKER:04X} (little-endian)"
        )

    logs = []
    ok = True
    corrupt = []
    offset = header_size
    record_index = 0
    while offset < len(raw):
        record_index += 1
        if len(raw) - offset < V2_RECORD_HEADER_SIZE:
            print(
                f"Error: truncated record header at record {record_index}: "
                f"{len(raw) - offset} byte(s) remain",
                file=sys.stderr,
            )
            ok = False
            break

        timestamp, level, ltype, data_size, stored_crc = struct.unpack_from(
            V2_RECORD_HEADER_FORMAT, raw, offset
        )
        payload_start = offset + V2_RECORD_HEADER_SIZE
        payload_end = payload_start + data_size
        if payload_end > len(raw):
            print(
                f"Error: truncated record {record_index}: expected "
                f"{data_size} payload bytes, got {len(raw) - payload_start}",
                file=sys.stderr,
            )
            ok = False
            break

        payload = raw[payload_start:payload_end]
        computed_crc = binascii.crc32(raw[offset:offset + 12] + payload) & 0xFFFFFFFF
        offset = payload_end

        if computed_crc != stored_crc:
            print(
                f"Error: record {record_index}: CRC mismatch "
                f"(stored 0x{stored_crc:08X}, computed 0x{computed_crc:08X}); "
                f"record skipped",
                file=sys.stderr,
            )
            corrupt.append(record_index)
            ok = False
            continue

        entry, entry_ok = decode_entry(
            timestamp, level, ltype, payload, log_levels, log_types, log_schema
        )
        ok = ok and entry_ok
        logs.append(entry)

    return logs, ok, corrupt


def parse_log(filename, log_levels, log_types, log_schema, fmt="auto"):
    """
    Parse the binary log file into structured Python dictionaries.
    fmt is "auto" (detect by the "LLOG" magic; no magic means v1),
    "v1", or "v2". Returns (logs, ok, detected_format,
    corrupt_record_indices). Raises OSError for read failures and
    ValueError for an invalid v2 file header.
    """
    with open(filename, "rb") as f:
        raw = f.read()

    if fmt == "auto":
        fmt = "v2" if raw[:4] == FILE_MAGIC else "v1"

    if fmt == "v2":
        logs, ok, corrupt = parse_v2_records(
            raw, log_levels, log_types, log_schema
        )
    else:
        logs, ok, corrupt = parse_v1_records(
            raw, log_levels, log_types, log_schema
        )
    return logs, ok, fmt, corrupt


def main():
    parser = argparse.ArgumentParser(description="LiteLog parser")
    parser.add_argument(
        "-f", "--file", required=True, help="Log file to parse (e.g., log.bin)"
    )
    parser.add_argument(
        "--header",
        default="litelog.h",
        help="Path to litelog.h used to derive the schema (default: litelog.h)",
    )
    parser.add_argument(
        "--format",
        choices=["auto", "v1", "v2"],
        default="auto",
        help="Log file format (default: auto-detect by magic)",
    )
    parser.add_argument(
        "-o",
        "--output",
        default=None,
        help="Output JSON path (default: log file name with .json extension)",
    )
    args = parser.parse_args()
    log_file_name = args.file
    print(f"Parsing log file: {log_file_name}")

    # Load header
    try:
        with open(args.header, "r", encoding="utf-8") as f:
            code = f.read()
    except OSError as e:
        print(f"Error: cannot read header file '{args.header}': {e}", file=sys.stderr)
        return 1

    # Parse levels, types, and structs
    log_levels = parse_defines(code, "LOG_LEVEL_")
    log_types = parse_defines(code, "LOG_DATA_TYPE_")
    log_schema = parse_structs(code, log_types)

    print("Detected log levels:", log_levels)
    print("Detected log types:", log_types)
    print("Detected schema:")
    for idx, (fmt, fields, name) in sorted(log_schema.items()):
        print(f"  {idx}: {name} -> format='{fmt}', fields={fields}")

    # Parse log file
    try:
        logs, ok, detected_format, corrupt = parse_log(
            log_file_name, log_levels, log_types, log_schema, args.format
        )
    except OSError as e:
        print(f"Error: cannot read log file '{log_file_name}': {e}", file=sys.stderr)
        return 1
    except ValueError as e:
        print(f"Error: invalid log file '{log_file_name}': {e}", file=sys.stderr)
        return 1

    print(f"Detected format: {detected_format}")

    # Print logs to console
    for i, log in enumerate(logs, 1):
        print(f"[{i}] {log}")

    # Save logs to JSON (CRC-corrupt records are excluded)
    json_file_name = args.output or (log_file_name.rsplit(".", 1)[0] + ".json")
    try:
        with open(json_file_name, "w", encoding="utf-8") as f:
            json.dump(logs, f, indent=4, ensure_ascii=False)
    except OSError as e:
        print(f"Error: cannot write JSON file '{json_file_name}': {e}", file=sys.stderr)
        return 1

    print(f"\nSaved {len(logs)} logs to {json_file_name}")

    if corrupt:
        print(
            f"Error: {len(corrupt)} record(s) failed CRC validation "
            f"and were skipped: {corrupt}",
            file=sys.stderr,
        )
    if not ok:
        print(
            "Warning: corruption was detected; the JSON output may be incomplete",
            file=sys.stderr,
        )
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
