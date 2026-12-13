/*
 * Static-buffer test for litelog.h (LITELOG_STATIC_BUFFER).
 *
 * Built with a small pool (256 bytes) so that writing 40 EXAMPLE1
 * entries (8 bytes each = 320 bytes) plus 3 MSG entries (64 bytes
 * each) forces the pool-full flush path. All 43 entries must reach
 * the file (flush-first semantics: no drops while the file is
 * writable). tests/check_static.py verifies the parsed output.
 * The Makefile also checks that this translation unit references
 * neither malloc nor free.
 *
 * Build with: -DLITELOG_STATIC_BUFFER -DLITELOG_STATIC_POOL_SIZE=256U
 *             -DLOG_FILE_NAME='"test_static.bin"'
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

    for (uint32_t i = 0; i < 40U; i++)
    {
        LOG_DATA_EXAMPLE1 entry = {
            .cpu_usage = (uint16_t)(i % 100U),
            .mem_usage = (uint16_t)(100U - (i % 100U)),
            .thread_count = i};
        if (!add_log(LOG_LEVEL_INFO, LOG_DATA_TYPE_EXAMPLE1, LOG_ACTION_NONE,
                     &entry, LOG_DATA_TYPE_EXAMPLE1_SIZE))
        {
            fprintf(stderr, "FAIL: add EXAMPLE1 #%u\n", (unsigned)i);
            failures++;
            break;
        }
        if (i % 13U == 12U)
        {
            LOG_DATA_MSG msg = {.msg = "static pool entry"};
            CHECK(add_log(LOG_LEVEL_WARNING, LOG_DATA_TYPE_MSG, LOG_ACTION_NONE,
                          &msg, LOG_DATA_TYPE_MSG_SIZE),
                  "add MSG");
        }
    }

    CHECK(flush_log(), "flush static log");
    CHECK(litelog_dropped_count() == 0U,
          "pool-full flushes should not drop entries while the file is writable");

    if (failures != 0)
    {
        fprintf(stderr, "test_static: %d check(s) failed\n", failures);
        return 1;
    }
    printf("test_static: PASS\n");
    return 0;
}
