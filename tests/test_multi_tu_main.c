/*
 * Multi-translation-unit test (main side).
 *
 * This file and test_multi_tu_helper.c both include litelog.h.
 * Linking them together must not produce multiple-definition errors:
 * the header's globals and functions have internal linkage.
 */
#include "litelog.h"

#include <stdio.h>

int litelog_test_helper(void);

int main(void)
{
    if (litelog_test_helper() != 0)
    {
        fprintf(stderr, "FAIL: helper translation unit reported an error\n");
        return 1;
    }
    printf("test_multi_tu: PASS\n");
    return 0;
}
