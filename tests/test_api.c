/*
 * API tests for litelog.h.
 *
 * Build with a log path inside a directory that does not exist yet
 * and a small buffer, so the fopen-failure and buffer-full retry
 * paths can be exercised (see the Makefile test_api target):
 *   -DLOG_FILE_NAME='"test_recovery/log.bin"' -DMAX_LOG_ENTRIES=2U
 */
#include "litelog.h"

#include <stdio.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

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
    /* Make sure the recovery directory is absent. */
    remove("test_recovery/log.bin");
    rmdir("test_recovery");

    LOG_DATA_EXAMPLE1 example1 = {
        .cpu_usage = 45,
        .mem_usage = 30,
        .thread_count = 5};

    /* Parameter validation. */
    CHECK(flush_log(), "flush on empty buffer should succeed");
    CHECK(!add_log(LOG_LEVEL_INFO, LOG_DATA_TYPE_EXAMPLE1, LOG_ACTION_NONE, NULL, LOG_DATA_TYPE_EXAMPLE1_SIZE),
          "NULL data should be rejected");
    CHECK(!add_log(LOG_LEVEL_INFO, LOG_DATA_TYPE_EXAMPLE1, LOG_ACTION_NONE, &example1, 0U),
          "zero data_size should be rejected");
    CHECK(!add_log(LOG_LEVEL_INFO, LOG_DATA_TYPE_EXAMPLE1, LOG_ACTION_NONE, &example1, 1U),
          "wrong data_size for the type should be rejected");
    CHECK(!add_log(LOG_LEVEL_MAX, LOG_DATA_TYPE_EXAMPLE1, LOG_ACTION_NONE, &example1, LOG_DATA_TYPE_EXAMPLE1_SIZE),
          "invalid level should be rejected");
    CHECK(!add_log(LOG_LEVEL_INFO, LOG_DATA_TYPE_MAX, LOG_ACTION_NONE, &example1, LOG_DATA_TYPE_EXAMPLE1_SIZE),
          "invalid type should be rejected");
    CHECK(!add_log(LOG_LEVEL_INFO, LOG_DATA_TYPE_EXAMPLE1, LOG_ACTION_MAX, &example1, LOG_DATA_TYPE_EXAMPLE1_SIZE),
          "invalid action should be rejected");

    /* fopen failure: the directory does not exist, so saves fail but
       the buffered entries must be retained for a later retry. */
    CHECK(add_log(LOG_LEVEL_INFO, LOG_DATA_TYPE_EXAMPLE1, LOG_ACTION_NONE, &example1, LOG_DATA_TYPE_EXAMPLE1_SIZE),
          "first entry should be buffered");
    CHECK(!flush_log(), "flush should fail while the directory is missing");
    CHECK(!add_log(LOG_LEVEL_INFO, LOG_DATA_TYPE_EXAMPLE1, LOG_ACTION_NONE, &example1, LOG_DATA_TYPE_EXAMPLE1_SIZE),
          "filling the buffer should trigger a failing save");
    CHECK(!add_log(LOG_LEVEL_INFO, LOG_DATA_TYPE_EXAMPLE1, LOG_ACTION_NONE, &example1, LOG_DATA_TYPE_EXAMPLE1_SIZE),
          "full buffer should keep failing while the directory is missing");

    /* Recovery: once the directory exists, the retained entries are
       written and new entries are accepted again. */
    CHECK(mkdir("test_recovery", 0777) == 0, "create recovery directory");
    CHECK(add_log(LOG_LEVEL_INFO, LOG_DATA_TYPE_EXAMPLE1, LOG_ACTION_NONE, &example1, LOG_DATA_TYPE_EXAMPLE1_SIZE),
          "add should succeed after recovery");
    CHECK(flush_log(), "flush should succeed after recovery");

    /* Clean up. */
    remove("test_recovery/log.bin");
    rmdir("test_recovery");

    if (failures != 0)
    {
        fprintf(stderr, "test_api: %d check(s) failed\n", failures);
        return 1;
    }
    printf("test_api: PASS\n");
    return 0;
}
