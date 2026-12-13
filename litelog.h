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

// actions
#define LOG_ACTION uint16_t
#define LOG_ACTION_NONE (0U)     // when entries are allocated, log will be auto saved
#define LOG_ACTION_SAVE_NOW (1U) // trigger save action
#define LOG_ACTION_MAX (2U)

#define ADD_LOG(level, type, action, data, data_size) \
    add_log(level, type, action, data, data_size)

#define FLUSH_LOG() flush_log()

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

/**
 *  @brief Free all buffered entries and reset the buffer index.
 */
static inline void litelog_clear_buffer(void)
{
    for (uint32_t i = 0; i < entry_index; i++)
    {
        free(log_entries[i].data);
        log_entries[i].data = NULL;
    }
    entry_index = 0U;
}

/**
 *  @brief Write all buffered entries to LOG_FILE_NAME (append mode).
 *  @return true if the buffer is empty or was written successfully,
 *          false on failure.
 *  @note Failure semantics:
 *        - If fopen() fails, the buffer is kept intact so the caller
 *          can retry later (e.g. with flush_log()); no entry is lost
 *          and later calls are not stuck.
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

    FILE *file = fopen(LOG_FILE_NAME, "ab");
    if (file == NULL)
    {
        return false; // keep the buffer so the save can be retried
    }

    bool ok = true;
    for (uint32_t i = 0; i < entry_index; i++)
    {
        LOG_ENTRY *entry = &log_entries[i];
        if (fwrite(&entry->timestamp, sizeof(entry->timestamp), 1, file) != 1U ||
            fwrite(&entry->level, sizeof(entry->level), 1, file) != 1U ||
            fwrite(&entry->type, sizeof(entry->type), 1, file) != 1U ||
            fwrite(&entry->data_size, sizeof(entry->data_size), 1, file) != 1U ||
            fwrite(entry->data, 1U, (size_t)entry->data_size, file) != (size_t)entry->data_size)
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

    // copy the data first so a malloc failure leaves the state untouched
    void *data_copy = malloc(data_size);
    if (data_copy == NULL)
    {
        return false;
    }
    memcpy(data_copy, data, data_size);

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
