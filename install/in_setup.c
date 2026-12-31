#define _DEFAULT_SOURCE /* sync, statvfs, kill */
/* See in_setup.h. */
#include "in_setup.h"

#include <dirent.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/wait.h>
#include <unistd.h>

#include "gs_dump.h"
#include "gs_engine.h"
#include "gs_script.h"
#include "in_lang.h"
#include "in_pack.h"
#include "in_sound.h"

enum { PATH = 1024, PICTURES = 5650 /* about; for the bar only */ };

/* The step's name in setup.txt: with a new number it is made again (its files changed) */
static const char *const MARK[IN_STEPS] = { NULL, "pictures 1", "sounds 1", "letters 1", "previews 1", NULL /* previews 1 LANGUAGE */ };
/* its part of the whole time, in 1/1000 (Miyoo Mini 2026-12-30: 3, 20, 63, 6 and 255 s) */
static const int SHARE[IN_STEPS] = { 9, 57, 182, 18, 734, 0 };
/* the space on the card that it needs, in MB */
static const int ROOM[IN_STEPS] = { 0, 95, 220, 12, 130, 7 };

static int is_file(const char *dir, const char *name)
{
    char p[PATH];
    struct stat s;
    return snprintf(p, sizeof p, "%s/%s", dir, name) < (int)sizeof p && stat(p, &s) == 0 && S_ISREG(s.st_mode) && s.st_size > 0;
}

static int find(const char *dir, int deep, int both, char *out, size_t cap)
{
    int art = is_file(dir, "resources/resource.dat"), lua = is_file(dir, "scripts/scripts.lua");
    if (both ? art && lua : art || lua)
        return snprintf(out, cap, "%s", dir) < (int)cap ? 0 : -1;
    DIR *d = deep > 0 ? opendir(dir) : NULL;
    int rc = -1;
    for (struct dirent *e; d && rc && (e = readdir(d)) != NULL;) {
        char p[PATH];
        struct stat s;
        if (e->d_name[0] != '.' && snprintf(p, sizeof p, "%s/%s", dir, e->d_name) < (int)sizeof p && stat(p, &s) == 0 && S_ISDIR(s.st_mode))
            rc = find(p, deep - 1, both, out, cap);
    }
    if (d)
        closedir(d);
    return rc;
}

int in_setup_find(const char *dir, char *out, size_t cap) /* a whole copy first, then one with a part missing */
{
    return find(dir, 4, 1, out, cap) == 0 ? 0 : find(dir, 4, 0, out, cap);
}

int in_setup_missing(const char *game, char *out, size_t cap)
{
    static const char *const NEED[] = { "resources/resource.dat", "resources/Master Bank.bank", "resources/Master Bank.strings.bank",
                                        "resources/sfx.bank", "resources/ambience.bank", "resources/music.bank", "scripts/scripts.lua",
                                        "scripts/localization/Global.csv" };
    int n = 0;
    out[0] = 0;
    for (size_t i = 0; i < sizeof NEED / sizeof *NEED; i++)
        if (!is_file(game, NEED[i])) {
            size_t at = strlen(out);
            snprintf(out + at, cap - at, "%s%s", n++ ? "\n" : "", NEED[i]);
        }
    return n;
}

static char *read_text(const char *dir, const char *name)
{
    char p[PATH];
    snprintf(p, sizeof p, "%s/%s", dir, name);
    FILE *f = fopen(p, "rb");
    if (!f)
        return NULL;
    size_t n = 0, cap = 1 << 18;
    char *t = malloc(cap);
    if (t)
        t[n = fread(t, 1, cap - 1, f)] = 0;
    fclose(f);
    return t;
}

static int has_line(const char *text, const char *line)
{
    size_t n = strlen(line);
    for (const char *p = text; p; p = strchr(p, '\n') ? strchr(p, '\n') + 1 : NULL)
        if (strncmp(p, line, n) == 0 && (p[n] == '\n' || p[n] == '\r' || !p[n]))
            return 1;
    return 0;
}

static const char *mark_of(const InSetup *job, int step, char *line, size_t cap)
{
    if (step != IN_STEP_LANGUAGE)
        return MARK[step];
    snprintf(line, cap, "%s %s", MARK[IN_STEP_PREVIEWS], job->language);
    return line;
}

static int step_done(const InSetup *job, int step)
{
    static const char *const FILES[IN_STEPS][2] = { { NULL }, { "islands.pak", "islands.pak" }, { "sfx.pak", "music/index.txt" }, { "lang/latin.glf", "lang/ar.glf" },
                                                   { "tips/Page_Weapons.gct", "tips/words.txt" }, { "tips/words.txt", "tips/words.txt" } };
    char line[80];
    const char *out = job->out;
    if (step >= IN_STEP_PREVIEWS && !job->viewer)
        return 1;
    if (step == IN_STEP_LANGUAGE && (!job->language || strcmp(job->language, "English") == 0))
        return 1;
    char *t = read_text(out, "setup.txt");
    int yes = t && has_line(t, mark_of(job, step, line, sizeof line)) && is_file(out, FILES[step][0]) && is_file(out, FILES[step][1]);
    free(t);
    return yes;
}

int in_setup_done(const InSetup *job)
{
    for (int s = 1; s < IN_STEPS; s++)
        if (!step_done(job, s))
            return 0;
    return 1;
}

static int mark(const InSetup *job, int step) /* step -1: the first start has begun */
{
    char p[PATH], line[80];
    sync(); /* first its files, then the line that says so */
    snprintf(p, sizeof p, "%s/setup.txt", job->out);
    FILE *f = fopen(p, "ab");
    if (!f)
        return -1;
    fprintf(f, "%s\n", step < 0 ? "started" : mark_of(job, step, line, sizeof line));
    int rc = fclose(f);
    sync();
    return rc;
}

typedef struct {
    const InSetup *job;
    int step, before;
} At;

static void part(void *ctx, int done, int all)
{
    const At *a = ctx;
    if (a->job->progress)
        a->job->progress(a->job->ctx, a->step, a->before + (int)((long long)SHARE[a->step] * (done < all ? done : all) / (all > 0 ? all : 1)));
}
static void pictures(void *ctx, int n) { part(ctx, n, PICTURES); }

typedef struct {
    At *at;
    int files;
} Loaded;
static void script_file(const char *file, const char *error, void *ctx)
{
    (void)file, (void)error;
    Loaded *l = ctx;
    part(l->at, ++l->files, 140);
}

static pid_t g_viewer;
void in_setup_stop(void)
{
    if (g_viewer > 0)
        kill(-g_viewer, SIGTERM); /* it and its children */
}

/* The viewer writes "preview N of ALL" for each; the ones that are there already stay */
static int previews(const InSetup *job, int step, At *at)
{
    char dir[PATH], pack[PATH], api[PATH], line[256];
    int io[2];
    snprintf(dir, sizeof dir, "%s/tips", job->out);
    mkdir(dir, 0777);
    if (step == IN_STEP_LANGUAGE) {
        snprintf(dir, sizeof dir, "%s/tips/%s", job->out, job->language);
        mkdir(dir, 0777);
    }
    snprintf(pack, sizeof pack, "%s/islands.pak", job->out);
    snprintf(api, sizeof api, "%s/engine_api.txt", job->share);
    if (pipe(io) != 0)
        return -1;
    fflush(NULL);
    g_viewer = fork();
    if (g_viewer == 0) {
        setpgid(0, 0);
        dup2(io[1], 1);
        close(io[0]), close(io[1]);
        setenv("GRIDCORE_LANGUAGE", step == IN_STEP_LANGUAGE ? job->language : "English", 1);
        execl(job->viewer, job->viewer, pack, "-", "grass", "--game", job->game, "--api", api, "--fresh", "Mission_Survive", "--fresh-seed", "1",
              "--fresh-auto", "--no-banner", "--tip-list", dir, (char *)NULL);
        _exit(127);
    }
    close(io[1]);
    FILE *f = g_viewer > 0 ? fdopen(io[0], "r") : NULL;
    int n, all, st = -1;
    part(at, 0, 1);
    while (f && fgets(line, sizeof line, f))
        if (sscanf(line, "preview %d of %d", &n, &all) == 2)
            part(at, n, all);
        else if (strncmp(line, "failed", 6) == 0 || strncmp(line, "previews", 8) == 0)
            fputs(line, stdout);
    if (f)
        fclose(f);
    else
        close(io[0]);
    if (g_viewer > 0)
        waitpid(g_viewer, &st, 0);
    g_viewer = 0;
    return WIFEXITED(st) && WEXITSTATUS(st) == 0 ? 0 : -1;
}

int in_setup_run(const InSetup *job, char *error, size_t cap)
{
    At at = { job, 0, 0 };
    int rc = 0;
    error[0] = 0;
    mkdir(job->out, 0777);
    long long need = 5;
    for (int s = 1; s < IN_STEPS; s++)
        need += step_done(job, s) ? 0 : ROOM[s];
    struct statvfs v;
    if (statvfs(job->out, &v) == 0 && (long long)v.f_bavail * (long long)v.f_frsize / 1000000 < need) {
        snprintf(error, cap, "The memory card needs %lld MB of free space", need);
        return -1;
    }
    if (!is_file(job->out, "setup.txt") && mark(job, -1) != 0) { /* a pack without this file is one from a PC (main_setup.c) */
        snprintf(error, cap, "The memory card cannot be written");
        return -1;
    }
    for (int s = 1; s < IN_STEPS && !rc; s++) {
        at.step = s, at.before = 0;
        for (int k = 0; k < s; k++)
            at.before += SHARE[k];
        if (step_done(job, s))
            continue;
        if (s == IN_STEP_PICTURES) {
            /* the scripts name the pictures' places and the animations; then their memory is free again */
            at.step = IN_STEP_SCRIPTS, at.before = 0;
            part(&at, 0, 1);
            char dir[PATH], bad[200] = "", *text[3] = { NULL };
            snprintf(dir, sizeof dir, "%s/", job->game);
            GsScript *gs = gs_open(dir);
            char *api = read_text(job->share, "engine_api.txt");
            if (gs && api) {
                gs_install_engine(gs, &gs_engine_measured);
                static const char *const skip[] = { "scripts/modloader.lua" }; /* the community mod loader, as main_viewer.c */
                gs_set_skip(gs, skip, 1);
                Loaded seen = { &at, 0 };
                if (gs_load_api(gs, api, strlen(api), bad, sizeof bad) >= 0)
                    gs_load_game(gs, script_file, &seen);
                for (int k = 0, n = 0; k < 3; k++) {
                    text[k] = gs_dump(gs, k, &n);
                    if (n < 100)
                        rc = -1;
                }
            }
            if (gs)
                gs_close(gs);
            free(api);
            if (!text[0] || !text[1] || !text[2])
                rc = -1;
            if (rc)
                snprintf(error, cap, "The game's scripts cannot be read%s%s", bad[0] ? ": " : "", bad);
            else {
                at.step = s, at.before = SHARE[0];
                InPack p = { job->game, job->out, text[0], text[1], text[2], 32, 24, pictures, &at };
                InPackReport r;
                if ((rc = in_pack_make(&p, &r)) != 0)
                    snprintf(error, cap, "%s", r.error);
            }
            for (int k = 0; k < 3; k++)
                free(text[k]);
        } else if (s == IN_STEP_SOUNDS) {
            char *m = read_text(job->share, "sound_measured.txt");
            InSound p = { job->game, job->out, m, part, &at };
            InSoundReport r;
            if ((rc = in_sound_make(&p, &r)) != 0)
                snprintf(error, cap, "%s", r.error);
            free(m);
        } else if (s >= IN_STEP_PREVIEWS) {
            if ((rc = previews(job, s, &at)) != 0)
                snprintf(error, cap, "The previews of the weapons were not made");
        } else {
            char *w = read_text(job->share, "own_words.txt");
            InLang p = { job->game, job->out, w, part, &at };
            InLangReport r;
            if ((rc = in_lang_make(&p, NULL, &r)) != 0)
                snprintf(error, cap, "%s", r.error);
            free(w);
        }
        if (!rc && mark(job, s) != 0) {
            snprintf(error, cap, "The memory card cannot be written");
            rc = -1;
        }
    }
    if (!rc && job->progress)
        job->progress(job->ctx, at.step, 1000);
    return rc;
}
