/*
 * Append-guard test for litelog.h (format v2).
 *
 * If the log file already exists but does not hold a compatible v2
 * header (e.g. a legacy v1 file), saves must fail without losing
 * the buffered entries, instead of appending v2 records to a v1
 * file. After remove_log(), the retained entries must flush into a
 * fresh v2 file. tests/check_append_guard.py verifies the result.
 *
 * Build with: -DLOG_FILE_NAME='"test_guard.bin"'
 */
#include "litelog.h"

#include <stdio.h>

static int failures = 0;

#define CHECK(cond, msg)                                       \
    do                                                         \
    {                                                          \
        if (!(cond))                                           \
        {                                                      \
            fprintf(stderr, "FAIL: %s\n", msg);                \
            failures++;                                        \
        }                                                      \
    } while (0)

int main(void)
{
    /* Create a foreign (non-v2) file at the log path: 20 bytes that
       do not start with the "LLOG" magic, like a legacy v1 file. */
    remove_log();
    FILE *foreign = fopen(LOG_FILE_NAME, "wb");
    CHECK(foreign != NULL, "create foreign file");
    if (foreign != NULL)
    {
        const unsigned char junk[20] = {0};
        CHECK(fwrite(junk, 1U, sizeof(junk), foreign) == sizeof(junk),
              "write foreign file");
        CHECK(fclose(foreign) == 0, "close foreign file");
    }

    LOG_DATA_EXAMPLE1 entry = {
        .cpu_usage = 11,
        .mem_usage = 22,
        .thread_count = 33};

    /* The entry is buffered, but saving into the foreign file must
       be refused and the entry retained. */
    CHECK(!add_log(LOG_LEVEL_INFO, LOG_DATA_TYPE_EXAMPLE1, LOG_ACTION_SAVE_NOW,
                   &entry, LOG_DATA_TYPE_EXAMPLE1_SIZE),
          "save into a non-v2 file should fail");
    CHECK(!flush_log(), "flush should keep failing while the foreign file exists");

    /* Recovery: remove the foreign file, then the retained entry
       flushes into a fresh v2 file. */
    remove_log();
    CHECK(flush_log(), "flush should succeed after remove_log()");

    if (failures != 0)
    {
        fprintf(stderr, "test_append_guard: %d check(s) failed\n", failures);
        return 1;
    }
    printf("test_append_guard: PASS\n");
    return 0;
}
