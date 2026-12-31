/* gridcore_screen COMMAND ARGUMENTS...: holds the window while the command (the
 * launcher script, its menus and battles) runs: gp_share.h. Its exit code is the
 * command's; 125: no window, the command was not started.
 * Tests: GRIDCORE_SCREEN_TEST=FILE: each picture goes to the end of FILE, its time
 * in ms to FILE.ms; GRIDCORE_SCREEN_KEYS=FILE: lines "MS KEY down|up". */
#define _GNU_SOURCE
#include <SDL.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "gp_share.h"
#include "gp_window.h"
#include "gp.h"
#include "gp_keys_sdl.h"

static void child_ended(int sig) { (void)sig; } /* only ends the wait */

static void show(GpShare *s, const PrRect *r, int n, FILE *tf, FILE *tm)
{
    gp_window_update(gp_share_pixels(s), 640, r, n);
    if (tf)
        fwrite(gp_share_pixels(s), 2, 640 * 480, tf);
    if (tm)
        fprintf(tm, "%u\n", (unsigned)SDL_GetTicks());
    gp_share_shown(s);
}

int main(int argc, char **argv)
{
    char env[40];
    static GpShare s;
    if (argc < 2) {
        fprintf(stderr, "usage: gridcore_screen COMMAND ARGUMENTS...\n");
        return 125;
    }
    if (gp_window_open() != 0 || gp_share_make(&s, env, sizeof env) != 0)
        return 125;
    struct sigaction sa = { 0 };
    sa.sa_handler = child_ended;
    sigaction(SIGCHLD, &sa, NULL);
    pid_t pid = fork();
    if (pid == 0) {
        setenv(GP_SHARE_ENV, env, 1);
        execvp(argv[1], argv + 1);
        _exit(127);
    }
    if (pid < 0)
        return 125;
    gp_share_started(&s);
    const char *test = getenv("GRIDCORE_SCREEN_TEST");
    FILE *tf = test ? fopen(test, "wb") : NULL, *tm = NULL, *kf = NULL;
    if (tf) {
        char name[600];
        snprintf(name, sizeof name, "%s.ms", test);
        tm = fopen(name, "w");
    }
    if (getenv("GRIDCORE_SCREEN_KEYS"))
        kf = fopen(getenv("GRIDCORE_SCREEN_KEYS"), "r");
    long key_at = 0;
    char key[24] = "", dir[8] = "";
    /* the system's own events are few on a handheld (its buttons are read by the
       programs); a keyboard's keys come through here */
    int wait_ms = SDL_getenv("GRIDCORE_FULLSCREEN") && !kf ? 100 : 8, st = 0;
    long pictures = 0;
    pid_t ended;
    while ((ended = waitpid(pid, &st, WNOHANG)) == 0) {
        PrRect r[PR_SHOWN_RECTS];
        int n = gp_share_take(&s, r, s.gone ? 0 : wait_ms);
        if (n > 0) {
            show(&s, r, n, tf, tm);
            pictures++;
        } else if (s.gone) /* no program is left, the script still ends */
            SDL_Delay(10);
        while (kf && (key[0] || fscanf(kf, "%ld %23s %7s", &key_at, key, dir) == 3)) {
            if ((long)SDL_GetTicks() < key_at)
                break;
            gp_share_send_key(&s, gp_key_code(key), strcmp(dir, "down") == 0);
            key[0] = 0;
        }
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_QUIT)
                gp_share_send_quit(&s);
            else if ((ev.type == SDL_KEYDOWN || ev.type == SDL_KEYUP) && !ev.key.repeat)
                gp_share_send_key(&s, (int)ev.key.keysym.sym, ev.type == SDL_KEYDOWN);
            else if (ev.type == SDL_WINDOWEVENT &&
                     (ev.window.event == SDL_WINDOWEVENT_EXPOSED || ev.window.event == SDL_WINDOWEVENT_SIZE_CHANGED))
                gp_window_show();
        }
    }
    PrRect last[PR_SHOWN_RECTS]; /* sent just before the command ended */
    for (int n; (n = gp_share_take(&s, last, 0)) > 0; pictures++)
        show(&s, last, n, tf, tm);
    if (tf)
        fclose(tf);
    if (tm)
        fclose(tm);
    if (kf)
        fclose(kf);
    SDL_Log("window: %ld pictures", pictures);
    gp_window_close();
    SDL_Quit();
    return ended == pid && WIFEXITED(st) ? WEXITSTATUS(st) : 1;
}
