/*
 * Static-buffer oversize test for litelog.h.
 *
 * Built with a 32-byte pool: a MSG entry (64 bytes) can never fit
 * and must be rejected (counted as dropped), while EXAMPLE1 entries
 * (8 bytes) still work and flush normally.
 *
 * Build with: -DLITELOG_STATIC_BUFFER -DLITELOG_STATIC_POOL_SIZE=32U
 *             -DLOG_FILE_NAME='"test_static_small.bin"'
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
    remove_log();

    LOG_DATA_MSG msg = {.msg = "too large for a 32-byte pool"};
    LOG_DATA_EXAMPLE1 entry = {
        .cpu_usage = 42,
        .mem_usage = 24,
        .thread_count = 7};

    CHECK(!add_log(LOG_LEVEL_INFO, LOG_DATA_TYPE_MSG, LOG_ACTION_NONE,
                   &msg, LOG_DATA_TYPE_MSG_SIZE),
          "oversize MSG entry should be rejected");
    CHECK(litelog_dropped_count() == 1U,
          "oversize rejection should increment the dropped count");

    CHECK(add_log(LOG_LEVEL_INFO, LOG_DATA_TYPE_EXAMPLE1, LOG_ACTION_NONE,
                  &entry, LOG_DATA_TYPE_EXAMPLE1_SIZE),
          "EXAMPLE1 entry should fit in the pool");
    CHECK(add_log(LOG_LEVEL_ERROR, LOG_DATA_TYPE_EXAMPLE1, LOG_ACTION_NONE,
                  &entry, LOG_DATA_TYPE_EXAMPLE1_SIZE),
          "second EXAMPLE1 entry should fit in the pool");
    CHECK(flush_log(), "flush small static log");
    CHECK(litelog_dropped_count() == 1U,
          "no further entries should be dropped");

    if (failures != 0)
    {
        fprintf(stderr, "test_static_small: %d check(s) failed\n", failures);
        return 1;
    }
    printf("test_static_small: PASS\n");
    return 0;
}
