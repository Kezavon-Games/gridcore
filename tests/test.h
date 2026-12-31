/* Minimal header-only test framework for gridcore (no external dependency).
 *
 *   TEST(name) { CHECK(cond); CHECK_EQ(a, b); }
 *   int main(void) { RUN(name); return test_report(); }
 */
#ifndef GC_TEST_H
#define GC_TEST_H

#include <stdio.h>
#include <string.h>

static int test_failures;
static int test_checks;
static const char *test_current;

#define TEST(name) static void name(void)

#define CHECK(cond)                                                                                  \
    do {                                                                                             \
        test_checks++;                                                                               \
        if (!(cond)) {                                                                               \
            test_failures++;                                                                         \
            fprintf(stderr, "%s:%d: %s: CHECK failed: %s\n", __FILE__, __LINE__, test_current, #cond); \
        }                                                                                            \
    } while (0)

#define CHECK_EQ(a, b)                                                                                    \
    do {                                                                                                  \
        long long test_a_ = (long long)(a), test_b_ = (long long)(b);                                     \
        test_checks++;                                                                                    \
        if (test_a_ != test_b_) {                                                                         \
            test_failures++;                                                                              \
            fprintf(stderr, "%s:%d: %s: CHECK_EQ failed: %s == %s (%lld != %lld)\n", __FILE__, __LINE__, \
                    test_current, #a, #b, test_a_, test_b_);                                              \
        }                                                                                                 \
    } while (0)

#define CHECK_STR(a, b)                                                                                     \
    do {                                                                                                    \
        const char *test_a_ = (a), *test_b_ = (b);                                                          \
        test_checks++;                                                                                      \
        if (strcmp(test_a_, test_b_) != 0) {                                                                \
            test_failures++;                                                                                \
            fprintf(stderr, "%s:%d: %s: CHECK_STR failed: \"%s\" != \"%s\"\n", __FILE__, __LINE__, test_current, \
                    test_a_, test_b_);                                                                      \
        }                                                                                                   \
    } while (0)

#define RUN(name)            \
    do {                     \
        test_current = #name; \
        name();              \
    } while (0)

static int test_report(void)
{
    printf("%d checks, %d failures\n", test_checks, test_failures);
    return test_failures ? 1 : 0;
}

#endif
