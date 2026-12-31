/* The page Customize's keyboard (present/pr_custom.c), as recorded in the
   game 2026-12-24. */
#include "pr_custom.h"
#include "../test.h"

#include <string.h>

TEST(keys_and_letters)
{
    CHECK_EQ(pr_custom_key(0, 0), PR_KEY_CHAR);
    CHECK_EQ(pr_custom_key(2, 9), PR_KEY_DEL);
    CHECK_EQ(pr_custom_key(3, 9), PR_KEY_DEL);
    CHECK_EQ(pr_custom_key(3, 1), PR_KEY_SHIFT);
    CHECK_EQ(pr_custom_key(4, 1), PR_KEY_ALT);
    CHECK_EQ(pr_custom_key(4, 5), PR_KEY_SPACE);
    CHECK_EQ(pr_custom_key(4, 9), PR_KEY_ACCEPT);
    CHECK(strcmp(pr_custom_char(1, 2, 0, 0, 0), "e") == 0);
    CHECK(strcmp(pr_custom_char(1, 2, 1, 0, 0), "E") == 0);
    CHECK(strcmp(pr_custom_char(1, 2, 0, 0, 1), "\xC3\xA9") == 0);
    CHECK(strcmp(pr_custom_char(1, 5, 1, 0, 1), "\xC5\xB8") == 0);
    CHECK(strcmp(pr_custom_char(1, 5, 0, 1, 0), "\xE2\x82\xAC") == 0);
    CHECK(strcmp(pr_custom_char(1, 0, 0, 0, 1), "") == 0); /* q has no accent */
    CHECK(strcmp(pr_custom_char(3, 0, 0, 0, 0), "") == 0);
    for (int r = 0; r < 5; r++) /* every character key has its three characters */
        for (int c = 0; c < 10; c++)
            for (int k = 0; k < 3; k++)
                CHECK_EQ(pr_custom_char(r, c, k == 1, k == 2, 0)[0] != '\0', pr_custom_key(r, c) == PR_KEY_CHAR);
}

static void go(int *r, int *c, int dx, int dy, int wr, int wc)
{
    pr_custom_move(r, c, dx, dy);
    CHECK_EQ(*r, wr);
    CHECK_EQ(*c, wc);
}

TEST(cursor)
{
    int r = 1, c = 2;
    go(&r, &c, -1, 0, 1, 1);
    go(&r, &c, -1, 0, 1, 0);
    go(&r, &c, -1, 0, 1, 9); /* the row's ends are joined: p */
    go(&r, &c, 0, -1, 0, 9);
    go(&r, &c, 0, -1, 0, 9); /* the top is an end */
    go(&r, &c, 0, 1, 1, 9);
    go(&r, &c, 0, 1, 2, 9); /* Del */
    go(&r, &c, 0, 1, 4, 6); /* Accept */
    go(&r, &c, 0, 1, 4, 6);
    go(&r, &c, -1, 0, 4, 2); /* Space */
    go(&r, &c, -1, 0, 4, 0); /* Alt */
    go(&r, &c, -1, 0, 4, 6);
    go(&r, &c, 0, -1, 3, 6); /* b */
    go(&r, &c, 1, 0, 3, 7);
    go(&r, &c, 0, -1, 2, 7); /* k */
    r = 3, c = 9;
    go(&r, &c, 0, -1, 1, 9); /* Del is two rows high */
    r = 2, c = 1;
    go(&r, &c, 0, 1, 3, 0); /* Shift */
    go(&r, &c, 1, 0, 3, 2);
}

TEST(length_and_delete)
{
    char t[32] = "Mech\xC3\xA9\xE2\x82\xAC";
    CHECK_EQ(pr_custom_length(t), 6);
    pr_custom_back(t);
    CHECK(strcmp(t, "Mech\xC3\xA9") == 0);
    pr_custom_back(t);
    CHECK(strcmp(t, "Mech") == 0);
    for (int k = 0; k < 6; k++)
        pr_custom_back(t);
    CHECK_EQ(t[0], '\0');
}

int main(void)
{
    RUN(keys_and_letters);
    RUN(cursor);
    RUN(length_and_delete);
    return test_report();
}
