/*
 * aq_test.h - Khung kiem thu toi gian (khong can thu vien ngoai).
 * Ma kiem thu chay tren laptop, nam ngoai pham vi MISRA (xem docs/MISRA_C.md).
 */
#ifndef AQ_TEST_H
#define AQ_TEST_H

#include <stdio.h>
#include <string.h>

static int g_pass = 0;
static int g_fail = 0;

#define CHECK(cond)                                                          \
    do {                                                                     \
        if (cond) {                                                          \
            g_pass++;                                                        \
        } else {                                                             \
            g_fail++;                                                        \
            printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);         \
        }                                                                    \
    } while (0)

#define CHECK_STR(a, b) CHECK(((a) != NULL) && (strcmp((a), (b)) == 0))

#define TEST(name) static void name(void)
#define RUN(name)                                                            \
    do {                                                                     \
        int before = g_fail;                                                 \
        name();                                                              \
        printf("%-44s %s\n", #name, (g_fail == before) ? "PASS" : "FAIL");   \
    } while (0)

#define TEST_SUMMARY()                                                       \
    (printf("---- %d kiem tra dat, %d that bai ----\n", g_pass, g_fail),     \
     (g_fail == 0) ? 0 : 1)

#endif
