/*
 * Legacy v1 writer test for litelog.h.
 *
 * Built with -DLITELOG_FORMAT_V1, this writes a v1-format log file
 * (test_v1.bin: no file header, 12-byte records, no CRC).
 * tests/check_v1.py then verifies that the current parser still
 * reads it correctly (backward compatibility) and that forcing
 * --format v2 on it fails cleanly.
 *
 * Build with: -DLITELOG_FORMAT_V1 -DLOG_FILE_NAME='"test_v1.bin"'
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
    CHECK(LITELOG_FORMAT_VERSION == 1U,
          "this test must be built with LITELOG_FORMAT_V1");

    remove_log();

    LOG_DATA_EXAMPLE1 example1 = {
        .cpu_usage = 55,
        .mem_usage = 66,
        .thread_count = 77};
    LOG_DATA_EXAMPLE2 example2 = {
        .src_ip = "10.1.2.3",
        .dst_ip = "4.5.6.7",
        .port = 9000};
    LOG_DATA_MSG msg = {
        .msg = "legacy v1 entry"};

    CHECK(add_log(LOG_LEVEL_WARNING, LOG_DATA_TYPE_EXAMPLE1, LOG_ACTION_NONE,
                  &example1, LOG_DATA_TYPE_EXAMPLE1_SIZE),
          "add v1 EXAMPLE1");
    CHECK(add_log(LOG_LEVEL_ERROR, LOG_DATA_TYPE_EXAMPLE2, LOG_ACTION_NONE,
                  &example2, LOG_DATA_TYPE_EXAMPLE2_SIZE),
          "add v1 EXAMPLE2");
    CHECK(add_log(LOG_LEVEL_INFO, LOG_DATA_TYPE_MSG, LOG_ACTION_NONE,
                  &msg, LOG_DATA_TYPE_MSG_SIZE),
          "add v1 MSG");
    CHECK(flush_log(), "flush v1 log");

    if (failures != 0)
    {
        fprintf(stderr, "test_v1_writer: %d check(s) failed\n", failures);
        return 1;
    }
    printf("test_v1_writer: PASS\n");
    return 0;
}
