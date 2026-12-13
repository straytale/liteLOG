#ifndef LITELOG_H
#define LITELOG_H

/*
 * LiteLog - header-only structured binary logger.
 *
 * All globals and functions in this header have internal linkage
 * (static / static inline), so the header can be included by more
 * than one .c file in the same program without multiple-definition
 * link errors.
 *
 * Note: because the state is static per translation unit, each .c
 * file that includes this header gets its own log buffer. Call the
 * logging API from a single .c file (or a single module) so that
 * buffered entries and flush_log() operate on the same buffer.
 * This library is not thread-safe; serialize calls externally if
 * multiple threads log concurrently.
 *
 * File format (v2, the default):
 *   - 16-byte file header: magic "LLOG", format version (uint16),
 *     header size (uint16), endianness marker, flags, reserved.
 *     All multi-byte integers are serialized little-endian byte by
 *     byte; the layout does not depend on struct padding/alignment.
 *   - Each record: 16-byte header (timestamp, level, type,
 *     data_size, crc32) followed by data_size payload bytes.
 *     The CRC-32 (IEEE 802.3, reflected polynomial 0xEDB88320,
 *     initial value 0xFFFFFFFF, final XOR 0xFFFFFFFF) covers the
 *     first 12 header bytes plus the payload.
 *   - The payload is the raw memory image of the user struct (see
 *     README "檔案格式" for the exact layout table and the payload
 *     layout assumptions).
 *   Build with -DLITELOG_FORMAT_V1 to write the legacy v1 format
 *   (no file header, 12-byte records without CRC) instead.
 *   parser.py reads both formats.
 *
 * Buffer allocation:
 *   By default each entry's payload copy is allocated with malloc().
 *   Build with -DLITELOG_STATIC_BUFFER to use a fixed-size static
 *   byte pool instead (no malloc/free in the logging path); the
 *   pool capacity is LITELOG_STATIC_POOL_SIZE bytes. When the pool
 *   cannot hold a new entry, the buffered entries are flushed to
 *   the file first; an entry larger than the whole pool is rejected
 *   and counted by litelog_dropped_count().
 */

#include <stddef.h>
#include <time.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// user-define configurations (may be overridden with -D or before including)
#ifndef MAX_LOG_ENTRIES
#define MAX_LOG_ENTRIES (1024U) // when entries exceed this, auto save will be triggered
#endif
#ifndef LOG_FILE_NAME
#define LOG_FILE_NAME "log.bin"
#endif

// file format selection: v2 by default, legacy v1 with LITELOG_FORMAT_V1
#ifdef LITELOG_FORMAT_V1
#define LITELOG_FORMAT_VERSION (1U)
#define LITELOG_RECORD_HEADER_SIZE (12U)
#else
#define LITELOG_FORMAT_VERSION (2U)
#define LITELOG_FILE_HEADER_SIZE (16U)
#define LITELOG_RECORD_HEADER_SIZE (16U)
#endif

// static buffer configuration (only used with LITELOG_STATIC_BUFFER)
#ifdef LITELOG_STATIC_BUFFER
#ifndef LITELOG_STATIC_POOL_SIZE
#define LITELOG_STATIC_POOL_SIZE (65536U) // static payload pool capacity in bytes
#endif
_Static_assert(LITELOG_STATIC_POOL_SIZE > 0U, "LITELOG_STATIC_POOL_SIZE must be positive");
#endif

// user-defined log levels
#define LOG_LEVEL uint16_t
#define LOG_LEVEL_INFO (0U)
#define LOG_LEVEL_WARNING (1U)
#define LOG_LEVEL_ERROR (2U)
#define LOG_LEVEL_FATAL (3U)
#define LOG_LEVEL_MAX (4U)

// user-defined log data types
// The parser pairs LOG_DATA_TYPE_<NAME> with the struct LOG_DATA_<NAME>
// by name, so the suffixes must match.
#define LOG_DATA_TYPE uint16_t
#define LOG_DATA_TYPE_MSG (0U)
#define LOG_DATA_TYPE_EXAMPLE1 (1U)
#define LOG_DATA_TYPE_EXAMPLE2 (2U)
#define LOG_DATA_TYPE_EXAMPLE3 (3U)
#define LOG_DATA_TYPE_MAX (4U)

// user-defined data structure
typedef struct
{
    char msg[64];
} LOG_DATA_MSG, *LOG_DATA_MSG_PTR;
#define LOG_DATA_TYPE_MSG_SIZE (sizeof(LOG_DATA_MSG))

typedef struct
{
    uint16_t cpu_usage; // MAX to 0x64
    uint16_t mem_usage; // MAX to 0x64
    uint32_t thread_count;
} LOG_DATA_EXAMPLE1, *LOG_DATA_EXAMPLE1_PTR;
#define LOG_DATA_TYPE_EXAMPLE1_SIZE (sizeof(LOG_DATA_EXAMPLE1))

typedef struct
{
    char src_ip[16];
    char dst_ip[16];
    uint16_t port;
} LOG_DATA_EXAMPLE2, *LOG_DATA_EXAMPLE2_PTR;
#define LOG_DATA_TYPE_EXAMPLE2_SIZE (sizeof(LOG_DATA_EXAMPLE2))

typedef struct
{
    char name[32];
    uint16_t level;
} LOG_DATA_EXAMPLE3, *LOG_DATA_EXAMPLE3_PTR;
#define LOG_DATA_TYPE_EXAMPLE3_SIZE (sizeof(LOG_DATA_EXAMPLE3))

// ----------------------------------------------------------------

// log entry structure
typedef struct
{
    uint32_t timestamp;
    uint16_t level;
    uint16_t type;
    uint32_t data_size;
    void *data; // 4B
} LOG_ENTRY, *LOG_ENTRY_PTR;

static LOG_ENTRY log_entries[MAX_LOG_ENTRIES];
static uint32_t entry_index = 0U; // current log entry index
static uint32_t litelog_dropped = 0U; // entries rejected due to allocation failure

#ifdef LITELOG_STATIC_BUFFER
static uint8_t litelog_pool[LITELOG_STATIC_POOL_SIZE];
static uint32_t litelog_pool_used = 0U; // bytes of the pool currently in use
#endif

// actions
#define LOG_ACTION uint16_t
#define LOG_ACTION_NONE (0U)     // when entries are allocated, log will be auto saved
#define LOG_ACTION_SAVE_NOW (1U) // trigger save action
#define LOG_ACTION_MAX (2U)

#define ADD_LOG(level, type, action, data, data_size) \
    add_log(level, type, action, data, data_size)

#define FLUSH_LOG() flush_log()

/**
 *  @brief Number of entries rejected because their payload could
 *         not be allocated (malloc failure, an entry larger than
 *         the static pool, or a full static pool whose flush
 *         failed). Rejections caused by invalid parameters or by
 *         a full entry buffer whose save failed are not counted;
 *         those entries can simply be retried.
 *  @return The dropped-entry count for this translation unit.
 */
static inline uint32_t litelog_dropped_count(void)
{
    return litelog_dropped;
}

/**
 *  @brief Expected data size for a log data type.
 *  @param type Log data type (user-defined)
 *  @return Expected struct size in bytes, or 0 for an unknown type.
 *  @note Extend this function when adding a new LOG_DATA_TYPE_*.
 */
static inline uint32_t litelog_expected_data_size(LOG_DATA_TYPE type)
{
    switch (type)
    {
    case LOG_DATA_TYPE_MSG:
        return (uint32_t)LOG_DATA_TYPE_MSG_SIZE;
    case LOG_DATA_TYPE_EXAMPLE1:
        return (uint32_t)LOG_DATA_TYPE_EXAMPLE1_SIZE;
    case LOG_DATA_TYPE_EXAMPLE2:
        return (uint32_t)LOG_DATA_TYPE_EXAMPLE2_SIZE;
    case LOG_DATA_TYPE_EXAMPLE3:
        return (uint32_t)LOG_DATA_TYPE_EXAMPLE3_SIZE;
    default:
        return 0U;
    }
}

// ----------------------------------------------------------------
// Little-endian serialization helpers. Multi-byte integers in the
// file are always written byte by byte in little-endian order, so
// the file layout never depends on the host endianness, struct
// padding, or alignment.

static inline void litelog_put_u16le(uint8_t *dst, uint16_t value)
{
    dst[0] = (uint8_t)(value & 0xFFU);
    dst[1] = (uint8_t)((value >> 8) & 0xFFU);
}

static inline void litelog_put_u32le(uint8_t *dst, uint32_t value)
{
    dst[0] = (uint8_t)(value & 0xFFU);
    dst[1] = (uint8_t)((value >> 8) & 0xFFU);
    dst[2] = (uint8_t)((value >> 16) & 0xFFU);
    dst[3] = (uint8_t)((value >> 24) & 0xFFU);
}

#ifndef LITELOG_FORMAT_V1
static inline uint16_t litelog_get_u16le(const uint8_t *src)
{
    return (uint16_t)((uint16_t)src[0] | (uint16_t)((uint16_t)src[1] << 8));
}
#endif

// ----------------------------------------------------------------
// CRC-32 (IEEE 802.3 / ISO-HDLC): reflected polynomial 0xEDB88320,
// initial value 0xFFFFFFFF, final XOR 0xFFFFFFFF. This is the same
// CRC as zlib's crc32(); the check value for "123456789" is
// 0xCBF43926. Implemented bitwise so the header stays self-contained
// without a lookup table.

/**
 *  @brief Feed bytes into a running CRC-32.
 *  @param crc Running CRC value (start with 0xFFFFFFFF).
 *  @param data Bytes to process.
 *  @param len Number of bytes.
 *  @return Updated running CRC value (apply ^ 0xFFFFFFFF at the end).
 */
static inline uint32_t litelog_crc32_update(uint32_t crc, const uint8_t *data, size_t len)
{
    for (size_t i = 0; i < len; i++)
    {
        crc ^= (uint32_t)data[i];
        for (int bit = 0; bit < 8; bit++)
        {
            crc = (crc & 1U) ? ((crc >> 1) ^ 0xEDB88320U) : (crc >> 1);
        }
    }
    return crc;
}

/**
 *  @brief CRC-32 of a single byte buffer.
 *  @param data Bytes to process.
 *  @param len Number of bytes.
 *  @return The CRC-32 value (initial/final XOR already applied).
 */
static inline uint32_t litelog_crc32(const uint8_t *data, size_t len)
{
    return litelog_crc32_update(0xFFFFFFFFU, data, len) ^ 0xFFFFFFFFU;
}

// ----------------------------------------------------------------

/**
 *  @brief Free all buffered entries and reset the buffer index.
 *  @note In static-buffer mode this resets the pool offset; the
 *        payload bytes themselves are simply abandoned.
 */
static inline void litelog_clear_buffer(void)
{
    for (uint32_t i = 0; i < entry_index; i++)
    {
#ifndef LITELOG_STATIC_BUFFER
        free(log_entries[i].data);
#endif
        log_entries[i].data = NULL;
    }
    entry_index = 0U;
#ifdef LITELOG_STATIC_BUFFER
    litelog_pool_used = 0U;
#endif
}

static inline bool litelog_write_all(FILE *file, const void *buffer, size_t len)
{
    return fwrite(buffer, 1U, len, file) == len;
}

#ifndef LITELOG_FORMAT_V1
/**
 *  @brief Make sure an opened log file starts with a v2 file header.
 *  @param file File opened in "a+b" mode.
 *  @return true if the file is empty (header written) or already
 *          holds a valid v2 header; false if the existing content
 *          is not a compatible v2 file (e.g. a legacy v1 file, a
 *          truncated header, or an unsupported format version) or
 *          an I/O error occurred.
 *  @note On false the caller keeps the buffer; remove the file with
 *        remove_log() and retry with flush_log() to start a fresh
 *        v2 file.
 */
static inline bool litelog_ensure_file_header(FILE *file)
{
    if (fseek(file, 0L, SEEK_END) != 0)
    {
        return false;
    }
    long size = ftell(file);
    if (size < 0L)
    {
        return false;
    }

    if (size == 0L)
    {
        uint8_t header[LITELOG_FILE_HEADER_SIZE] = {0};
        memcpy(header, "LLOG", 4U);
        litelog_put_u16le(header + 4, (uint16_t)LITELOG_FORMAT_VERSION);
        litelog_put_u16le(header + 6, (uint16_t)LITELOG_FILE_HEADER_SIZE);
        litelog_put_u16le(header + 8, 0x0102U); // endianness marker
        // bytes 10-11 (flags) and 12-15 (reserved) stay zero
        return litelog_write_all(file, header, sizeof(header));
    }

    if (size < (long)LITELOG_FILE_HEADER_SIZE)
    {
        return false; // truncated or foreign content
    }

    uint8_t header[LITELOG_FILE_HEADER_SIZE];
    if (fseek(file, 0L, SEEK_SET) != 0 ||
        fread(header, 1U, sizeof(header), file) != sizeof(header))
    {
        return false;
    }
    if (memcmp(header, "LLOG", 4U) != 0 ||
        litelog_get_u16le(header + 4) != (uint16_t)LITELOG_FORMAT_VERSION ||
        litelog_get_u16le(header + 6) < (uint16_t)LITELOG_FILE_HEADER_SIZE ||
        (long)litelog_get_u16le(header + 6) > size ||
        litelog_get_u16le(header + 8) != 0x0102U)
    {
        return false; // not a compatible v2 file
    }

    return fseek(file, 0L, SEEK_END) == 0;
}
#endif

/**
 *  @brief Write all buffered entries to LOG_FILE_NAME (append mode).
 *  @return true if the buffer is empty or was written successfully,
 *          false on failure.
 *  @note Failure semantics:
 *        - If fopen() fails, or (in v2 mode) the existing file does
 *          not hold a compatible v2 header, the buffer is kept
 *          intact so the caller can retry later (e.g. after fixing
 *          the path, or after remove_log() for an incompatible
 *          file); no entry is lost and later calls are not stuck.
 *        - If a write or fclose() fails, the file may already hold a
 *          partial record, so the buffer is discarded (freed and
 *          reset) to avoid writing duplicate entries on retry. The
 *          false return tells the caller the save did not complete.
 */
static inline bool litelog_save_buffer(void)
{
    if (entry_index == 0U)
    {
        return true; // nothing to write
    }

    FILE *file = fopen(LOG_FILE_NAME, "a+b");
    if (file == NULL)
    {
        return false; // keep the buffer so the save can be retried
    }

#ifndef LITELOG_FORMAT_V1
    if (!litelog_ensure_file_header(file))
    {
        (void)fclose(file);
        return false; // keep the buffer; see litelog_ensure_file_header()
    }
#endif

    bool ok = true;
    for (uint32_t i = 0; i < entry_index; i++)
    {
        LOG_ENTRY *entry = &log_entries[i];
        uint8_t record_header[LITELOG_RECORD_HEADER_SIZE];
        litelog_put_u32le(record_header + 0, entry->timestamp);
        litelog_put_u16le(record_header + 4, entry->level);
        litelog_put_u16le(record_header + 6, entry->type);
        litelog_put_u32le(record_header + 8, entry->data_size);
#ifndef LITELOG_FORMAT_V1
        uint32_t crc = litelog_crc32_update(0xFFFFFFFFU, record_header, 12U);
        crc = litelog_crc32_update(crc, (const uint8_t *)entry->data, (size_t)entry->data_size);
        litelog_put_u32le(record_header + 12, crc ^ 0xFFFFFFFFU);
#endif
        if (!litelog_write_all(file, record_header, sizeof(record_header)) ||
            !litelog_write_all(file, entry->data, (size_t)entry->data_size))
        {
            ok = false;
            break;
        }
    }

    if (fclose(file) != 0)
    {
        ok = false;
    }

    litelog_clear_buffer();
    return ok;
}

/**
 *  @brief Flush buffered log entries to the log file immediately.
 *  @return true if there was nothing to write or the write succeeded,
 *          false if the save failed (see litelog_save_buffer() for
 *          the buffer-retention semantics on failure).
 *  @note Call this before program exit (or whenever durability
 *        matters) so entries buffered below MAX_LOG_ENTRIES are not
 *        lost.
 */
static inline bool flush_log(void)
{
    return litelog_save_buffer();
}

/**
 *  @brief Add a log entry
 *  @param level Log level (user-defined)
 *  @param type Log data type (user-defined)
 *  @param action Log action (none or save_now)
 *  @param data Pointer to log data (must not be NULL)
 *  @param data_size Size of log data (must match the struct size
 *         expected for @p type)
 *  @return true if log entry is added successfully, false otherwise.
 *  @note If the entry is buffered but the triggered save fails
 *        because the file cannot be opened, false is returned while
 *        the entry stays in the buffer; retry with flush_log()
 *        instead of adding the same entry again.
 *  @note In static-buffer mode (LITELOG_STATIC_BUFFER), if the pool
 *        cannot hold the new entry the buffered entries are flushed
 *        first. An entry larger than the whole pool, or a pool-full
 *        flush that fails, rejects the entry and increments
 *        litelog_dropped_count().
 */
static inline bool add_log(LOG_LEVEL level, LOG_DATA_TYPE type, LOG_ACTION action, const void *data, uint32_t data_size)
{
    // check parameters
    if (level >= LOG_LEVEL_MAX || type >= LOG_DATA_TYPE_MAX || action >= LOG_ACTION_MAX)
    {
        return false;
    }

    if (data == NULL || data_size == 0U)
    {
        return false;
    }

    if (data_size != litelog_expected_data_size(type))
    {
        return false; // size does not match the struct for this type
    }

    // if the buffer is full, try to save it before rejecting the entry
    if (entry_index >= MAX_LOG_ENTRIES)
    {
        if (!litelog_save_buffer())
        {
            return false; // buffer retained (or discarded after a write error); caller may retry
        }
    }

    // copy the data first so an allocation failure leaves the state untouched
#ifdef LITELOG_STATIC_BUFFER
    if (data_size > LITELOG_STATIC_POOL_SIZE)
    {
        litelog_dropped++;
        return false; // can never fit in the pool
    }
    if (data_size > LITELOG_STATIC_POOL_SIZE - litelog_pool_used)
    {
        // pool full: flush the buffered entries to make room
        if (!litelog_save_buffer())
        {
            litelog_dropped++;
            return false;
        }
    }
    if (data_size > LITELOG_STATIC_POOL_SIZE - litelog_pool_used)
    {
        // Still does not fit after flushing (defensive: a successful
        // flush resets the pool, so this is unreachable in practice).
        litelog_dropped++;
        return false;
    }
    void *data_copy = (void *)(litelog_pool + litelog_pool_used);
    memcpy(data_copy, data, data_size);
    litelog_pool_used += data_size;
#else
    void *data_copy = malloc(data_size);
    if (data_copy == NULL)
    {
        litelog_dropped++;
        return false;
    }
    memcpy(data_copy, data, data_size);
#endif

    // create log entry
    LOG_ENTRY_PTR entry_ptr = &log_entries[entry_index];
    entry_ptr->timestamp = (uint32_t)time(NULL);
    entry_ptr->level = level;
    entry_ptr->type = type;
    entry_ptr->data_size = data_size;
    entry_ptr->data = data_copy;

    entry_index++;

    // save log entries to file if needed
    if (entry_index == MAX_LOG_ENTRIES || action == LOG_ACTION_SAVE_NOW)
    {
        return litelog_save_buffer();
    }

    return true;
}

/**
 *  @brief Remove the log file.
 *  @note This only deletes the file; entries still buffered in
 *        memory are kept and will recreate the file on the next
 *        save. Call it before adding any log entry for a clean start.
 */
static inline void remove_log(void)
{
    remove(LOG_FILE_NAME);
}

#endif
