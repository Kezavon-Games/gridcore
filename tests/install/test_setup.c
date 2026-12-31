/* install/in_setup and script/gs_dump with a made-up game: where the game's folder is found, what
 * is missing, that a step which is done is not made again, and the sentences for the page. */
#define _POSIX_C_SOURCE 200809L
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

#include "gs_dump.h"
#include "gs_engine.h"
#include "gs_script.h"
#include "in_setup.h"
#include "test.h"

static char g_dir[400];

static const char *at(const char *name)
{
    static char p[4][700];
    static int k;
    k = (k + 1) & 3;
    snprintf(p[k], sizeof p[k], "%s/%s", g_dir, name);
    return p[k];
}

static void put(const char *name, const char *text) /* with its folders */
{
    char p[700];
    snprintf(p, sizeof p, "%s", at(name));
    for (char *s = p + strlen(g_dir) + 1; (s = strchr(s, '/')) != NULL; s++) {
        *s = 0;
        mkdir(p, 0755);
        *s = '/';
    }
    FILE *f = fopen(p, "wb");
    CHECK(f != NULL);
    if (f) {
        fputs(text, f);
        fclose(f);
    }
}

TEST(folder)
{
    char g[700], list[600];
    CHECK_EQ(in_setup_find(at("none"), g, sizeof g), -1);
    put("port/pack/game/scripts/scripts.lua", "x"); /* a part of a copy: only when there is no whole one */
    CHECK_EQ(in_setup_find(at("port"), g, sizeof g), 0);
    CHECK_STR(g, at("port/pack/game"));
    put("port/Some Folder/Into the Breach/scripts/scripts.lua", "x");
    put("port/Some Folder/Into the Breach/resources/resource.dat", "x");
    CHECK_EQ(in_setup_find(at("port"), g, sizeof g), 0);
    CHECK_STR(g, at("port/Some Folder/Into the Breach"));
    CHECK_EQ(in_setup_missing(g, list, sizeof list), 6);
    CHECK(strstr(list, "resources/sfx.bank\n") != NULL && strstr(list, "resource.dat") == NULL);
}

static int g_calls, g_last;
static void seen(void *ctx, int step, int permille)
{
    (void)ctx, (void)step;
    CHECK(permille >= g_last && permille <= 1000); /* the bar never goes back */
    g_last = permille;
    g_calls++;
}

TEST(steps)
{
    char why[300];
    InSetup j = { at("port/Some Folder/Into the Breach"), at("out"), at("out"), NULL, "English", seen, NULL };
    char game[700], out[700];
    snprintf(game, sizeof game, "%s", j.game), snprintf(out, sizeof out, "%s", j.out);
    j.game = game, j.out = j.share = out;
    CHECK_EQ(in_setup_done(&j), 0);
    CHECK_EQ(in_setup_run(&j, why, sizeof why), -1); /* no engine_api.txt, no scripts */
    CHECK(strstr(why, "scripts cannot be read") != NULL);
    CHECK_EQ(access(at("out/setup.txt"), R_OK), 0); /* before the first file: a pack without it is one from a PC */
    /* the community mod loader of the player's copy does not run here */
    char lua[900];
    snprintf(lua, sizeof lua, "local f = io.open('%s', 'w') f:write('x') f:close()\n", at("mod_ran.txt"));
    put("port/Some Folder/Into the Breach/scripts/modloader.lua", lua);
    put("port/Some Folder/Into the Breach/scripts/scripts.lua", "function GetScripts() return { 'scripts/modloader.lua' } end\n");
    put("out/engine_api.txt", "number ONE 1\n");
    g_last = 0;
    CHECK_EQ(in_setup_run(&j, why, sizeof why), -1); /* too few pictures' places */
    CHECK(access(at("mod_ran.txt"), R_OK) != 0);
    static const char *const MADE[] = { "out/islands.pak", "out/sfx.pak", "out/music/index.txt", "out/lang/latin.glf", "out/lang/ar.glf" };
    for (int i = 0; i < 5; i++)
        put(MADE[i], "x");
    CHECK_EQ(in_setup_done(&j), 0); /* files alone do not count: the power can go off in the middle */
    put("out/setup.txt", "pictures 1\nsounds 1\r\nletters 1\n");
    CHECK_EQ(in_setup_done(&j), 1);
    g_calls = g_last = 0;
    CHECK_EQ(in_setup_run(&j, why, sizeof why), 0); /* nothing is made again (the game's files are not even whole) */
    CHECK_EQ(g_last, 1000);
    g_last = 0;
    j.viewer = "/bin/false"; /* it makes no previews */
    CHECK_EQ(in_setup_done(&j), 0);
    CHECK_EQ(in_setup_run(&j, why, sizeof why), -1);
    CHECK(strstr(why, "previews") != NULL);
    CHECK_EQ(in_setup_done(&j), 0);
    /* a viewer that makes them; then the ones of a second language */
    put("viewer.sh", "#!/bin/sh\nfor d; do :; done\necho noise\necho preview 1 of 2\necho x > \"$d/Page_Weapons.gct\"\n"
        "echo \"$GRIDCORE_LANGUAGE\" >> \"$d/words.txt\"\necho preview 2 of 2\n");
    chmod(at("viewer.sh"), 0755);
    char viewer[700];
    snprintf(viewer, sizeof viewer, "%s", at("viewer.sh"));
    j.viewer = viewer;
    g_calls = g_last = 0;
    CHECK_EQ(in_setup_run(&j, why, sizeof why), 0);
    CHECK(g_calls >= 3);
    CHECK_EQ(in_setup_done(&j), 1);
    j.language = "German";
    CHECK_EQ(in_setup_done(&j), 0);
    g_last = 0;
    CHECK_EQ(in_setup_run(&j, why, sizeof why), 0);
    CHECK_EQ(in_setup_done(&j), 1);
    CHECK_EQ(access(at("out/tips/German/words.txt"), R_OK), 0);
    remove(at("out/sfx.pak")); /* a file is gone: that step again */
    CHECK_EQ(in_setup_done(&j), 0);
}

TEST(lists)
{
    put("g/scripts/scripts.lua", "function GetScripts() return { 'scripts/a.lua' } end\n");
    put("g/scripts/a.lua", "Location = { ['b.png'] = Point(1,-2), ['a.png'] = Point(3,4), no = 5 }\n"
        "local base = { PosX = 7, Loop = true } base.__index = base\n"
        "ANIMS = { Two = setmetatable({ Image = 'x/two.png', Time = 0.5 }, base), None = {}, Space = { Image = 'a b' } }\n"
        "Unit = { Image = 'Two', Health = 2, ImageOffset = 3 } Other = { Image = 'zz', Health = 1 }\n");
    char dir[700];
    snprintf(dir, sizeof dir, "%s/", at("g"));
    GsScript *gs = gs_open(dir);
    CHECK(gs != NULL);
    if (!gs)
        return;
    gs_install_engine(gs, &gs_engine_measured);
    CHECK_EQ(gs_load_game(gs, NULL, NULL), 0);
    static const char *const WANT[] = { "LOC a.png 3 4\nLOC b.png 1 -2\n", "ANIM Two x/two.png 7 -1 -1 -1 0.5 1\n", "PAWN Unit Two 3\n" };
    for (int k = 0; k < 3; k++) {
        int n = 0;
        char *t = gs_dump(gs, k, &n);
        CHECK(t != NULL);
        CHECK_STR(t ? t : "", WANT[k]);
        CHECK_EQ(n, k ? 1 : 2);
        free(t);
    }
    gs_close(gs);
}

int main(int argc, char **argv)
{
    if (argc < 2)
        return 2;
    snprintf(g_dir, sizeof g_dir, "%s", argv[1]);
    mkdir(g_dir, 0755);
    static const char *const OLD[] = { "out/setup.txt", "out/tips/words.txt", "out/tips/Page_Weapons.gct", "port/Some Folder/Into the Breach/scripts/scripts.lua",
                                       "port/Some Folder/Into the Breach/resources/resource.dat" };
    for (int i = 0; i < 5; i++)
        remove(at(OLD[i])); /* of the last run */
    RUN(folder);
    RUN(steps);
    RUN(lists);
    return test_report();
}
