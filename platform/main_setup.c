#define _DEFAULT_SOURCE /* sync */
/* gridcore_setup DIR OUT [VIEWER [SETTINGS]]: the first start (install/in_setup.h). Looks for the player's
 * copy of the game in DIR, makes the port's files in OUT and shows how far it is; the
 * game's folder goes to OUT/game_dir.txt. VIEWER: the program that makes the weapons'
 * previews; SETTINGS: the player's settings.txt (the language). With nothing to do it ends
 * at once, without a screen.
 * GRIDCORE_COVER: a picture for the system's list of games, made from the player's
 * pictures when there is none under that name.
 * Ends with 0: all is there; 1: something is missing (the page says what); 3: the player
 * left with Menu (the next start goes on). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "gp.h"
#include "gp_shot.h"
#include "in_setup.h"
#include "pr_cover.h"
#include "pr_lang.h"
#include "pr_text.h"

enum { W = 320, H = 240, BACK = 0x0863, INK = 0xE71C, SOFT = 0x8C71, GOLD = 0xFE8C, LINE = 0x4A6B, COLS = 50 };

static uint16_t g_small[W * H], g_big[4 * W * H];
static GpKeyMap g_map;
static GpInput g_in;
static int g_shown = -1, g_step;
static uint64_t g_start;

static void show(void) /* the page is drawn at half the size: its letters have 10 x 14 pixels */
{
    for (int y = 0; y < 2 * H; y++)
        for (int x = 0; x < 2 * W; x++)
            g_big[y * 2 * W + x] = g_small[y / 2 * W + x / 2];
    static const PrFrame fb = { g_big, 2 * W, 2 * H }; /* the backend keeps its place */
    PrRect all = { 0, 0, 2 * W, 2 * H };
    gp_present(&fb, &all, 1);
}

static void centre(int y, const char *t, int n, uint16_t color)
{
    PrFrame s = { g_small, W, H };
    char line[COLS + 1];
    snprintf(line, sizeof line, "%.*s", n, t);
    pr_text(&s, (W - PR_CHAR_W * (int)strlen(line)) / 2, y, line, color, (PrRect){ 0, 0, W, H });
}

/* TEXT in lines of COLS letters at most ('\n' ends one); the next free y */
static int text(int y, const char *t, uint16_t color)
{
    while (*t) {
        int n = (int)strcspn(t, "\n");
        if (n > COLS) {
            for (n = COLS; n > 0 && t[n] != ' ';)
                n--;
            n = n ? n : COLS;
        }
        centre(y, t, n, color);
        y += 12;
        t += n;
        t += *t == ' ' || *t == '\n';
    }
    return y;
}

static void page(void)
{
    PrFrame s = { g_small, W, H };
    pr_fill(&s, (PrRect){ 0, 0, W, H }, BACK);
    text(40, "INTO THE BREACH", GOLD);
}

static int pressed(void) /* the button that went down (Menu: when it goes up), or -1 */
{
    int code, down, got = -1;
    GpEvent e;
    while (gp_poll_key(&code, &down))
        gp_input_key(&g_in, code, down, gp_now_us());
    while (gp_input_next(&g_in, &e))
        got = e.down ? e.button : got;
    return gp_quit_requested() ? GP_MENU : got;
}

static void progress(void *ctx, int step, int permille)
{
    static const char *const WHAT[IN_STEPS] = { "Reading the game's scripts", "Making the pictures", "Making the sounds and the music", "Making the letters of the languages",
                                                "Making the previews of the weapons", "Making the previews in your language" };
    (void)ctx;
    if (pressed() == GP_MENU) { /* each file is made under another name first: what is there is whole */
        in_setup_stop();
        gp_close();
        _exit(3);
    }
    if (permille / 5 == g_shown && step == g_step)
        return;
    if (step != g_step)
        printf("%s: from %.1f s\n", WHAT[step], (double)(gp_now_us() - g_start) / 1e6), fflush(stdout);
    g_shown = permille / 5, g_step = step;
    PrFrame s = { g_small, W, H };
    char t[16];
    page();
    text(74, step == IN_STEP_LANGUAGE ? "The pictures with words, in your language" : "First start: the port takes what it needs\nfrom your copy of the game.", INK);
    text(116, WHAT[step], INK);
    pr_fill(&s, (PrRect){ 40, 134, 240, 12 }, LINE);
    pr_fill(&s, (PrRect){ 41, 135, 238, 10 }, BACK);
    pr_fill(&s, (PrRect){ 42, 136, 236 * permille / 1000, 8 }, GOLD);
    snprintf(t, sizeof t, "%d %%", permille / 10);
    text(152, t, INK);
    text(188, "This is necessary only one time: about 6 minutes.\nYou can stop with Menu. The next start continues.", SOFT);
    show();
}

static int stop(const char *title, const char *why, const char *what)
{
    printf("%s\n%s\n", title, why);
    page();
    int y = text(74, title, INK);
    y = text(y + 8, why, GOLD);
    text(y + 8, what, INK);
    text(212, "Press a button", SOFT);
    show();
    while (pressed() >= 0) { }
    for (uint64_t end = gp_now_us() + 600000000u; gp_now_us() < end && pressed() < 0;)
        gp_wait_press(100000);
    gp_close();
    return 1;
}

/* the picture of the system's list of games; one that is there stays (it can be the player's own) */
static void cover(const char *out)
{
    static uint16_t px[PR_COVER_W * PR_COVER_H];
    const char *to = getenv("GRIDCORE_COVER");
    char path[1100];
    size_t size = 0;
    GdPack pack;
    if (!to || !to[0] || access(to, F_OK) == 0)
        return;
    snprintf(path, sizeof path, "%s/islands.pak", out);
    const uint8_t *data = gp_map_file(path, &size);
    const int made = data && gd_pack_parse(&pack, data, size) == GD_PACK_OK && pr_cover(&pack, px) == 0 && gp_shot_png(to, px, PR_COVER_W, PR_COVER_H) == 0;
    gp_unmap_file(data, size);
    printf("the picture for the list of games: %s\n", made ? "made" : "not made");
    sync();
}

static int setup(int argc, char **argv)
{
    char game[1024] = "", list[600], path[1100], key[32];
    int v, lang = 0;
    FILE *f = argc > 4 ? fopen(argv[4], "r") : NULL;
    while (f && fscanf(f, "%31s %d", key, &v) == 2)
        if (strcmp(key, "language") == 0 && v >= 0 && v < PR_LANGS)
            lang = v;
    if (f)
        fclose(f);
    snprintf(path, sizeof path, "%s/setup.txt", argv[2]);
    snprintf(list, sizeof list, "%s/islands.pak", argv[2]);
    if (access(path, R_OK) != 0 && access(list, R_OK) == 0)
        return 0; /* a pack that was made on a PC (tools/convert/make_pack.py) */
    snprintf(path, sizeof path, "%s/game_dir.txt", argv[2]);
    if ((f = fopen(path, "r")) != NULL) {
        if (fgets(game, sizeof game, f))
            game[strcspn(game, "\r\n")] = 0;
        fclose(f);
    }
    InSetup job = { game, argv[2], argv[2], argc > 3 ? argv[3] : NULL, pr_lang(lang)->id, progress, NULL };
    /* the art and the sounds may be deleted afterwards; the scripts are read at each start */
    snprintf(list, sizeof list, "%.500s/scripts/scripts.lua", game);
    const int there = game[0] && access(list, R_OK) == 0;
    if (there && in_setup_done(&job))
        return 0;
    InSetup first = job;
    first.language = NULL;
    const int made = there && in_setup_done(&first); /* only another language's previews */
    if (gp_open() != 0)
        return 2;
    gp_keymap_parse(&g_map, gp_default_keymap);
    gp_input_init(&g_in, &g_map);
    g_start = gp_now_us();
    g_step = -1;
    if (!made && in_setup_find(argv[1], game, sizeof game) != 0)
        return stop("The game is not on the memory card.", "Copy the folder of your own Into the Breach\n(the folder that has Breach.exe) into the folder", "Roms/PORTS/Games/gridcore\n \nThen start again.");
    int n = made ? 0 : in_setup_missing(game, list, sizeof list);
    if (n)
        return stop(n == 1 ? "A file of the game is missing:" : "Files of the game are missing:", list, "Copy the whole folder of the game again.");
    char why[300];
    if (in_setup_run(&job, why, sizeof why) != 0)
        return stop("The first start did not finish.", why, "The next start continues.");
    f = fopen(path, "wb");
    if (!f || fprintf(f, "%s\n", game) < 0 || fclose(f) != 0)
        return stop("The first start did not finish.", "The memory card cannot be written", "The next start continues.");
    sync();
    printf("all: %.1f s, %ld kB of memory\n", (double)(gp_now_us() - g_start) / 1e6, gp_resident_kb());
    gp_close();
    return 0;
}

int main(int argc, char **argv)
{
    if (argc < 3) {
        fprintf(stderr, "usage: %s DIR OUT [VIEWER [SETTINGS]]\n", argv[0]);
        return 2;
    }
    const int rc = setup(argc, argv);
    if (rc == 0) { /* in a process of its own: whatever happens to the picture, the game starts */
        fflush(stdout);
        const pid_t p = fork();
        if (p == 0) {
            cover(argv[2]);
            fflush(stdout);
            _exit(0);
        }
        if (p > 0)
            waitpid(p, NULL, 0);
    }
    return rc;
}
