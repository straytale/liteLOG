import re
import struct
import sys
import time
import argparse
import json

# --- Binary log record header ---
# timestamp(uint32) + level(uint16) + type(uint16) + data_size(uint32),
# followed by data_size bytes of raw struct data.
# The format assumes a little-endian producer ("<"); see README
# "安全與限制" for the platform assumptions.
HEADER_FORMAT = "<IHHI"
HEADER_SIZE = struct.calcsize(HEADER_FORMAT)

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


def parse_log(filename, log_levels, log_types, log_schema):
    """
    Parse the binary log file into structured Python dictionaries.
    Returns (logs, ok); ok is False if corruption was detected.
    """
    logs = []
    ok = True
    with open(filename, "rb") as f:
        while True:
            header = f.read(HEADER_SIZE)
            if not header:
                break
            if len(header) < HEADER_SIZE:
                print("Error: corrupted header (too short)", file=sys.stderr)
                ok = False
                break

            timestamp, level, ltype, data_size = struct.unpack(HEADER_FORMAT, header)
            data = f.read(data_size)

            if len(data) != data_size:
                print(
                    f"Error: truncated record: expected {data_size} bytes, "
                    f"got {len(data)}",
                    file=sys.stderr,
                )
                ok = False
                break

            try:
                log_time = time.strftime(
                    "%Y-%m-%d %H:%M:%S", time.localtime(timestamp)
                )
            except (OverflowError, OSError, ValueError):
                print(
                    f"Warning: invalid timestamp {timestamp}", file=sys.stderr
                )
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
                if expected_size == data_size:
                    values = struct.unpack("<" + fmt, data)
                    for field, val in zip(fields, values):
                        if isinstance(val, (bytes, bytearray)):
                            val = val.split(b"\x00", 1)[0].decode(errors="ignore")
                        entry[field] = val
                else:
                    print(
                        f"Warning: size mismatch for {struct_name}: schema "
                        f"expects {expected_size} bytes, record has "
                        f"{data_size} (struct padding or layout differs?); "
                        f"showing raw hex",
                        file=sys.stderr,
                    )
                    entry["raw"] = data.hex()
            else:
                entry["raw"] = data.hex()

            logs.append(entry)
    return logs, ok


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
        logs, ok = parse_log(log_file_name, log_levels, log_types, log_schema)
    except OSError as e:
        print(f"Error: cannot read log file '{log_file_name}': {e}", file=sys.stderr)
        return 1

    # Print logs to console
    for i, log in enumerate(logs, 1):
        print(f"[{i}] {log}")

    # Save logs to JSON
    json_file_name = args.output or (log_file_name.rsplit(".", 1)[0] + ".json")
    try:
        with open(json_file_name, "w", encoding="utf-8") as f:
            json.dump(logs, f, indent=4, ensure_ascii=False)
    except OSError as e:
        print(f"Error: cannot write JSON file '{json_file_name}': {e}", file=sys.stderr)
        return 1

    print(f"\nSaved {len(logs)} logs to {json_file_name}")

    if not ok:
        print(
            "Warning: corruption was detected; the JSON output may be incomplete",
            file=sys.stderr,
        )
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
