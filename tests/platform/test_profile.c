/* Tests for platform/gp_profile.c: the players' profiles, in a folder of its
 * own under the working folder. */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../test.h"
#include "gp_profile.h"

static char g_dir[] = "profile_test_XXXXXX";

static const char *at(const char *name)
{
    static char p[200];
    snprintf(p, sizeof p, "%s/%s", g_dir, name);
    return p;
}
static void put(const char *name, const char *text)
{
    FILE *f = fopen(at(name), "wb");
    CHECK(f != NULL);
    if (f) {
        fputs(text, f);
        fclose(f);
    }
}
static int there(const char *name)
{
    return access(at(name), F_OK) == 0;
}
static const char *text_of(const char *name)
{
    static char t[300];
    FILE *f = fopen(at(name), "rb");
    size_t n = f ? fread(t, 1, sizeof t - 1, f) : 0;
    if (f)
        fclose(f);
    t[n] = '\0';
    return t;
}

TEST(root_of_a_file)
{
    char r[100];
    CHECK_EQ(gp_profile_root("saves/campaign.lua", r, sizeof r), 1);
    CHECK(strcmp(r, "saves") == 0);
    CHECK_EQ(gp_profile_root("saves/p2/campaign.lua", r, sizeof r), 2);
    CHECK(strcmp(r, "saves") == 0);
    CHECK_EQ(gp_profile_root("saves/p7/campaign.lua", r, sizeof r), 1); /* no profile's folder */
    CHECK(strcmp(r, "saves/p7") == 0);
    CHECK_EQ(gp_profile_root("saves/jump/map.lua", r, sizeof r), 1); /* a test start has its own files */
    CHECK(strcmp(r, "saves/jump") == 0);
    CHECK_EQ(gp_profile_root("campaign.lua", r, sizeof r), 1);
    CHECK(strcmp(r, ".") == 0);
}

TEST(add_use_rename_delete)
{
    static GpProfiles s;
    /* a player from before there were profiles, and files that are not a profile's */
    static const char *const old[] = { "campaign.lua", "campaign.lua.prev3", "battle.session", "achievements.txt", "stats.txt",
                                       "pilots.txt", "hangar.txt", "settings.txt", "mission_index", "notes.txt" };
    for (size_t i = 0; i < sizeof old / sizeof *old; i++)
        put(old[i], old[i]);
    gp_profiles_load(&s, at("campaign.lua"));
    CHECK_EQ(s.n, 1);
    CHECK_EQ(s.p[0].id, 1);
    CHECK(strcmp(s.p[0].name, "Player 1") == 0);
    CHECK_EQ(gp_profile_rename(&s, 0, "  Someone the Great  "), 0);
    CHECK(strcmp(s.p[0].name, "Someone the") == 0); /* 12 letters, no space at an end */
    int b = gp_profile_add(&s, "Guest");
    CHECK_EQ(b, 1);
    CHECK_EQ(s.p[1].id, 2);
    CHECK(there("p2"));
    CHECK_EQ(gp_profile_use(&s, b), 0);
    CHECK(strcmp(text_of("profile.txt"), "p2\n") == 0);
    /* the next start, in p2 */
    put("p2/campaign.lua", "2");
    put("p2/campaign.lua.time", "2");
    put("p2/stats.txt", "2");
    gp_profiles_load(&s, at("p2/campaign.lua"));
    CHECK_EQ(s.n, 2);
    CHECK_EQ(s.cur, 1);
    CHECK(strcmp(s.p[1].name, "Guest") == 0);
    /* from p2 the first one is deleted: its saves only, the shared files and the other profile stay */
    CHECK_EQ(gp_profile_delete(&s, 0), 0);
    CHECK_EQ(s.n, 1);
    CHECK_EQ(s.cur, 0);
    for (size_t i = 0; i < 7; i++)
        CHECK(!there(old[i]));
    for (size_t i = 7; i < sizeof old / sizeof *old; i++)
        CHECK(there(old[i]));
    CHECK(there("p2/campaign.lua") && there("p2/stats.txt"));
    /* a new one takes the free place; then p2 goes, with its folder */
    CHECK_EQ(gp_profile_add(&s, ""), 1);
    CHECK_EQ(s.p[1].id, 1);
    CHECK(strcmp(s.p[1].name, "Player 1") == 0);
    CHECK_EQ(gp_profile_use(&s, 1), 0);
    CHECK(strcmp(text_of("profile.txt"), ".\n") == 0);
    gp_profiles_load(&s, at("campaign.lua"));
    CHECK_EQ(s.cur, 1);
    CHECK_EQ(gp_profile_delete(&s, 0), 0);
    CHECK(!there("p2"));
    CHECK_EQ(s.n, 1);
    CHECK_EQ(s.cur, 0);
    /* not more than there are places */
    for (int i = 1; i < GP_PROFILES; i++)
        CHECK_EQ(gp_profile_add(&s, "X"), i);
    CHECK_EQ(gp_profile_add(&s, "X"), -1);
    CHECK_EQ(gp_profile_use(&s, GP_PROFILES), -1);
}

/* the one in use goes too: another one is used next */
TEST(delete_the_one_in_use)
{
    static GpProfiles s;
    remove(at("profiles.txt"));
    put("campaign.lua", "1");
    gp_profiles_load(&s, at("campaign.lua"));
    CHECK_EQ(gp_profile_add(&s, "B"), 1);
    CHECK_EQ(gp_profile_add(&s, "C"), 2);
    put("p2/campaign.lua", "2");
    put("p3/stats.txt", "3");
    gp_profiles_load(&s, at("p2/campaign.lua"));
    CHECK_EQ(gp_profile_delete(&s, 1), 0);
    CHECK_EQ(s.n, 2);
    CHECK(strcmp(s.p[s.cur].name, "C") == 0);
    CHECK(strcmp(text_of("profile.txt"), "p3\n") == 0);
    CHECK(!there("p2") && there("p3/stats.txt") && there("campaign.lua"));
    /* the last of the list: the one before it */
    gp_profiles_load(&s, at("p3/campaign.lua"));
    CHECK_EQ(gp_profile_delete(&s, 1), 0);
    CHECK_EQ(s.n, 1);
    CHECK_EQ(s.cur, 0);
    CHECK(strcmp(text_of("profile.txt"), ".\n") == 0);
    CHECK(!there("p3") && there("campaign.lua"));
    /* the only one: an empty one in its place, the shared settings stay */
    CHECK_EQ(gp_profile_rename(&s, 0, "Me"), 0);
    put("settings.txt", "s");
    CHECK_EQ(gp_profile_delete(&s, 0), 0);
    CHECK_EQ(s.n, 1);
    CHECK_EQ(s.p[0].id, 1);
    CHECK(strcmp(s.p[0].name, "Player 1") == 0);
    CHECK(!there("campaign.lua") && there("settings.txt"));
    /* the only one is not the first: the first folder is used next */
    put("profiles.txt", "4 Four\n");
    mkdir(at("p4"), 0777); /* there already, when the test before made it */
    put("p4/campaign.lua", "4");
    gp_profiles_load(&s, at("p4/campaign.lua"));
    CHECK_EQ(s.n, 1);
    CHECK_EQ(gp_profile_delete(&s, 0), 0);
    CHECK(strcmp(text_of("profile.txt"), ".\n") == 0);
    CHECK(strcmp(text_of("profiles.txt"), "1 Player 1\n") == 0);
    CHECK(!there("p4"));
}

TEST(damaged_list)
{
    static GpProfiles s;
    put("profiles.txt", "9 Nine\nrubbish\n3 Three\r\n3 Again\n\n");
    gp_profiles_load(&s, at("campaign.lua"));
    CHECK_EQ(s.n, 2);
    CHECK_EQ(s.p[0].id, 3);
    CHECK(strcmp(s.p[0].name, "Three") == 0);
    CHECK_EQ(s.p[1].id, 1); /* the one in use is always in the list */
    CHECK_EQ(s.cur, 1);
}

int main(void)
{
    if (!mkdtemp(g_dir))
        return 1;
    RUN(root_of_a_file);
    RUN(add_use_rename_delete);
    RUN(delete_the_one_in_use);
    RUN(damaged_list);
    static const char *const left[] = { "profiles.txt", "profile.txt", "settings.txt", "mission_index", "notes.txt", "p2", "p3", "p4", "p5", "p6" };
    for (size_t i = 0; i < sizeof left / sizeof *left; i++)
        remove(at(left[i]));
    rmdir(g_dir);
    return test_report();
}
