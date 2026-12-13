/*
 * Format v2 tests for litelog.h.
 *
 * Verifies the CRC-32 implementation against known check values and
 * writes a v2 log file (test_v2.bin) with several record types and
 * levels. tests/check_v2.py then validates the file header layout,
 * every record CRC, and the parser's JSON output.
 *
 * Build with: -DLOG_FILE_NAME='"test_v2.bin"'
 */
#include "litelog.h"

#include <stdio.h>
#include <string.h>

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
    /* CRC-32 known-answer checks (IEEE 802.3 / ISO-HDLC). */
    CHECK(litelog_crc32((const uint8_t *)"", 0U) == 0x00000000U,
          "CRC32 of empty input should be 0");
    CHECK(litelog_crc32((const uint8_t *)"123456789", 9U) == 0xCBF43926U,
          "CRC32 check value for \"123456789\" should be 0xCBF43926");
    CHECK(litelog_crc32((const uint8_t *)"a", 1U) == 0xE8B7BE43U,
          "CRC32 of \"a\" should be 0xE8B7BE43");

    /* Chunked update must match the one-shot result (the record CRC
       is computed over header bytes then payload bytes). */
    uint32_t crc = litelog_crc32_update(0xFFFFFFFFU, (const uint8_t *)"1234", 4U);
    crc = litelog_crc32_update(crc, (const uint8_t *)"56789", 5U);
    CHECK((crc ^ 0xFFFFFFFFU) == 0xCBF43926U,
          "chunked CRC32 should match the one-shot result");

    /* The default build must write format v2. */
    CHECK(LITELOG_FORMAT_VERSION == 2U, "default format version should be 2");

    remove_log();

    LOG_DATA_EXAMPLE1 example1a = {
        .cpu_usage = 10,
        .mem_usage = 20,
        .thread_count = 3};
    LOG_DATA_EXAMPLE1 example1b = {
        .cpu_usage = 99,
        .mem_usage = 1,
        .thread_count = 123456};
    LOG_DATA_EXAMPLE2 example2 = {
        .src_ip = "192.168.0.1",
        .dst_ip = "1.1.1.1",
        .port = 443};
    LOG_DATA_EXAMPLE3 example3 = {
        .name = "Alice",
        .level = 7};
    LOG_DATA_MSG msg = {
        .msg = "v2 round-trip test"};

    CHECK(add_log(LOG_LEVEL_INFO, LOG_DATA_TYPE_EXAMPLE1, LOG_ACTION_NONE, &example1a, LOG_DATA_TYPE_EXAMPLE1_SIZE),
          "add EXAMPLE1 #1");
    CHECK(add_log(LOG_LEVEL_WARNING, LOG_DATA_TYPE_EXAMPLE2, LOG_ACTION_NONE, &example2, LOG_DATA_TYPE_EXAMPLE2_SIZE),
          "add EXAMPLE2");
    CHECK(add_log(LOG_LEVEL_ERROR, LOG_DATA_TYPE_EXAMPLE3, LOG_ACTION_NONE, &example3, LOG_DATA_TYPE_EXAMPLE3_SIZE),
          "add EXAMPLE3");
    CHECK(add_log(LOG_LEVEL_FATAL, LOG_DATA_TYPE_MSG, LOG_ACTION_NONE, &msg, LOG_DATA_TYPE_MSG_SIZE),
          "add MSG");
    CHECK(add_log(LOG_LEVEL_INFO, LOG_DATA_TYPE_EXAMPLE1, LOG_ACTION_NONE, &example1b, LOG_DATA_TYPE_EXAMPLE1_SIZE),
          "add EXAMPLE1 #2");
    /* SAVE_NOW exercises a second save into the same v2 file
       (append path: the existing header must be validated, not
       rewritten). */
    CHECK(add_log(LOG_LEVEL_WARNING, LOG_DATA_TYPE_MSG, LOG_ACTION_SAVE_NOW, &msg, LOG_DATA_TYPE_MSG_SIZE),
          "add MSG with SAVE_NOW");

    CHECK(flush_log(), "flush v2 log");
    CHECK(litelog_dropped_count() == 0U, "no entries should be dropped");

    if (failures != 0)
    {
        fprintf(stderr, "test_format: %d check(s) failed\n", failures);
        return 1;
    }
    printf("test_format: PASS\n");
    return 0;
}
