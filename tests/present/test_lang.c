/* Tests for present/pr_lang.c, pr_texts.c, pr_words.c and the line breaks of
 * pr_font.c. The texts here are our own, not the game's. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../test.h"
#include "pr_font.h"
#include "pr_lang.h"
#include "pr_texts.h"
#include "pr_words.h"

static int same(const char *a, const char *b)
{
    if (strcmp(a, b) == 0)
        return 1;
    fprintf(stderr, "'%s' is not '%s'\n", a, b);
    return 0;
}

TEST(characters)
{
    const char *p = "aé中\xF0\x9F\x98\x80\xFFz";
    CHECK_EQ(pr_utf8(&p), 'a');
    CHECK_EQ(pr_utf8(&p), 0xE9);
    CHECK_EQ(pr_utf8(&p), 0x4E2D);
    CHECK_EQ(pr_utf8(&p), 0x1F600);
    pr_utf8(&p); /* a broken byte: one step, no more */
    CHECK_EQ(pr_utf8(&p), 'z');
    CHECK_EQ(*p, 0);
    char t[16] = "ab中文";
    pr_lang_cut(t, 8); /* 7 bytes: not a part of the second sign */
    CHECK(same(t, "ab中"));
    char u[96] = "straße éñżşč привет ёж";
    pr_lang_upper(u);
    CHECK(strstr(u, "ÉÑŻŞČ") && strstr(u, "ПРИВЕТ ЁЖ"));
}

TEST(line_breaks)
{
    CHECK_EQ(pr_lang_word("two words"), 3);
    CHECK_EQ(pr_lang_word("中文"), 3); /* between two signs */
    CHECK_EQ(pr_lang_word("中。文"), 6); /* a full stop does not start a line */
    CHECK_EQ(pr_lang_word("ダメージ"), 3); /* the game's achievement texts (VM 2026-12-26): */
    CHECK_EQ(pr_lang_word("メージ"), 6);   /* a long sign, */
    CHECK_EQ(pr_lang_word("ショット"), 9); /* small kana, */
    CHECK_EQ(pr_lang_word("（任何长"), 6); /* brackets */
    CHECK_EQ(pr_lang_word("度）"), 6);
    CHECK_EQ(pr_lang_word("ก็ข"), 6); /* a Thai letter keeps its mark */
    CHECK_EQ(pr_lang_word("한국 말"), 6); /* Korean: at the spaces */
}

TEST(right_to_left)
{
    CHECK(same(pr_lang_visual("abc 12"), "abc 12"));
    /* beh, alef: the joined forms, turned */
    CHECK(same(pr_lang_visual("با"), "\xEF\xBA\x8E\xEF\xBA\x91"));
    const char *v = pr_lang_visual("با 12"); /* a number stays from left to right, at the left */
    CHECK(strncmp(v, "12 ", 3) == 0);
    v = pr_lang_visual("(با)"); /* the brackets turn with the text */
    CHECK_EQ(v[0], '(');
    CHECK_EQ(v[strlen(v) - 1], ')');
}

TEST(names)
{
    static const char *const n[][2] = { { "Ann Lee", "Ann" }, { "アン・リー", "アン" }, { "安·李", "安" }, { "\"با تا\"", "با" }, { "Ann", "Ann" }, { "", "" } };
    for (size_t i = 0; i < sizeof n / sizeof n[0]; i++) {
        char t[64];
        snprintf(t, sizeof t, "%s", n[i][0]);
        pr_lang_first(t);
        CHECK(same(t, n[i][1]));
    }
}

TEST(texts)
{
    static const char a[] = "\xEF\xBB\xBFID,English,Notes,French\r\n"
                            "K1,one,,un\r\n"
                            "K2,\"two, \"\"2\"\"\",x,\"deux,\n2\"\r\n"
                            "K1,again,,encore\r\n"
                            "K3,three,,\r\n";
    pr_texts_clear();
    CHECK(pr_texts_add(a, sizeof a - 1, "French") >= 2);
    CHECK_EQ(pr_texts_add(a, sizeof a - 1, "Klingon"), -1);
    CHECK(same(pr_texts_get("K1"), "un")); /* the first line wins */
    CHECK(same(pr_texts_get("K2"), "deux,\n2"));
    pr_texts_add(a, sizeof a - 1, "English");
    CHECK(same(pr_texts_get("K1"), "un"));
    CHECK(same(pr_texts_get("K3"), "three")); /* no French text: the English one */
    CHECK(pr_texts_get("K4") == NULL);
    CHECK(pr_texts_bytes() > 0);
    pr_texts_clear();
    CHECK(pr_texts_get("K1") == NULL);
    pr_texts_add(a, sizeof a - 1, NULL); /* a language's own file: the second column */
    CHECK(same(pr_texts_get("K2"), "two, \"2\""));
    pr_texts_clear();
    /* all in quotation marks: without them; marks inside stay */
    static const char q[] = "id,a\nN1,\"\"\"Ralph K\"\"\"\nN2,\"Guard \"\"Z\"\"\"\nN3,\"\"\"A\"\", \"\"B\"\"\"\n";
    pr_texts_add(q, sizeof q - 1, NULL);
    CHECK(same(pr_texts_get("N1"), "Ralph K"));
    CHECK(same(pr_texts_get("N2"), "Guard \"Z\""));
    CHECK(same(pr_texts_get("N3"), "\"A\", \"B\""));
    pr_texts_clear();
}

TEST(words)
{
    pr_texts_clear();
    pr_lang_set(PR_LANG_EN, NULL, 0, NULL, 0);
    CHECK(same(pr_word("Rename"), "Rename"));
    char t[160];
    for (int l = 1; l < PR_LANGS; l++) { /* a word of ours in each language, and its place for a name */
        pr_lang_set(l, NULL, 0, NULL, 0);
        CHECK(strcmp(pr_word("Its own campaign, pilots,"), "Its own campaign, pilots,") != 0);
        pr_word_arg(t, sizeof t, "Delete $1?", "Zed");
        CHECK(strstr(t, "Zed") && !strstr(t, "$1"));
        pr_word_arg(t, sizeof t, "Unlock this squad for $1 coins?", "77");
        CHECK(strstr(t, "77") && !strstr(t, "$1"));
        CHECK(same(pr_word("no such word"), "no such word"));
    }
    pr_lang_set(PR_LANG_DE, NULL, 0, NULL, 0);
    static const char csv[] = "ID,German\nGamepad_Info,Auskunft\nSkill_ClassTechnoVek,Kyb\n";
    pr_texts_add(csv, sizeof csv - 1, "German");
    CHECK(same(pr_word("Info"), "Auskunft")); /* by the game's id */
    CHECK(same(pr_class_word("TechnoVek"), "Kyb"));
    CHECK(same(pr_class_word("Prime"), "Prime"));
    pr_time_text(t, sizeof t, 1, 2, 3);
    CHECK(strstr(t, "1") && !strstr(t, "h"));
    pr_lang_set(PR_LANG_EN, NULL, 0, NULL, 0);
    pr_time_text(t, sizeof t, 1, 2, 3);
    CHECK(same(t, "1h 02m 03s"));
    pr_texts_clear();
}

static void put32(uint8_t *p, uint32_t v)
{
    for (int i = 0; i < 4; i++)
        p[i] = (uint8_t)(v >> 8 * i);
}

/* a glyph file with one glyph (code 0xE9) in the font "text" */
static size_t glyph_file(uint8_t *f, uint8_t adv)
{
    memset(f, 0, 64);
    memcpy(f, "GLF1", 4);
    put32(f + 4, 1);
    memcpy(f + 8, "text", 4);
    put32(f + 16, 24);
    put32(f + 20, 1);
    put32(f + 24, 0xE9);
    put32(f + 28, 40);
    f[32] = adv, f[33] = 1, f[34] = (uint8_t)-2, f[35] = 3, f[36] = 2;
    f[40] = 0xF0, f[41] = 0xF0, f[42] = 0x0F, f[43] = 0;
    return 44;
}

TEST(glyph_files)
{
    uint8_t a[64], b[64];
    size_t n = glyph_file(a, 5), m = glyph_file(b, 9);
    int font = pr_lang_font("text");
    PrGlyph g;
    CHECK(font >= 0);
    CHECK_EQ(pr_lang_font("nofont"), -1);
    pr_lang_set(PR_LANG_FR, a, n, NULL, 0);
    CHECK_EQ(pr_lang_glyph(font, 0xE9, 0, &g), 0);
    CHECK(g.adv == 5 && g.x == 1 && g.y == -2 && g.w == 3 && g.h == 2 && g.bits[0] == 0xF0);
    CHECK_EQ(pr_lang_glyph(font, 0xE9, 1, &g), -1);
    CHECK_EQ(pr_lang_glyph(font, 0xEA, 0, &g), -1);
    pr_lang_set(PR_LANG_RU, a, n, b, m);
    CHECK_EQ(pr_lang_glyph(font, 0xE9, 1, &g), 0);
    CHECK_EQ(g.adv, 9);
    for (size_t cut = 0; cut < n; cut++) { /* a short file: never a read past its end */
        uint8_t *h = malloc(cut ? cut : 1);
        memcpy(h, a, cut);
        pr_lang_set(PR_LANG_FR, h, cut, NULL, 0);
        if (pr_lang_glyph(font, 0xE9, 0, &g) == 0)
            CHECK(g.bits + (g.w + 1) / 2 * g.h <= h + cut);
        free(h);
        pr_lang_set(PR_LANG_EN, NULL, 0, NULL, 0);
    }
}

int main(void)
{
    RUN(characters);
    RUN(line_breaks);
    RUN(right_to_left);
    RUN(names);
    RUN(texts);
    RUN(words);
    RUN(glyph_files);
    return test_report();
}
