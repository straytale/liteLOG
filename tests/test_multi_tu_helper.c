/*
 * Multi-translation-unit test (helper side).
 *
 * Including litelog.h here as well must not clash with the copy in
 * test_multi_tu_main.c at link time.
 */
#include "litelog.h"

int litelog_test_helper(void)
{
    /* This translation unit has its own (empty) buffer. */
    return flush_log() ? 0 : 1;
}
