#define _GNU_SOURCE
#include "gp_share.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <unistd.h>

#define W 640
#define H 480

struct GpShareMem {
    _Atomic uint32_t sent, shown; /* pictures */
    _Atomic uint32_t quit;
    uint16_t px[W * H];
};

typedef struct {
    int32_t kind; /* PICTURE: a rectangles follow; SHOWN; KEY: a code, b down; QUIT */
    int32_t a, b;
    PrRect r[PR_SHOWN_RECTS];
} Msg;
enum { PICTURE = 1, SHOWN, KEY, QUIT };

static int tell(GpShare *s, const Msg *m)
{
    while (send(s->fd, m, sizeof *m, MSG_NOSIGNAL) < 0) {
        if (errno == EINTR)
            continue;
        s->gone |= errno == EPIPE || errno == ECONNRESET;
        return -1;
    }
    return 0;
}

/* the window's side never waits for a program that does not read */
static void tell_now(GpShare *s, int kind, int a, int b)
{
    Msg m = { 0 };
    m.kind = kind, m.a = a, m.b = b;
    (void)!send(s->fd, &m, sizeof m, MSG_NOSIGNAL | MSG_DONTWAIT);
}

/* 1: a message; 0: none within MS (or a signal came) */
static int hear(GpShare *s, Msg *m, int ms)
{
    struct pollfd p = { s->fd, POLLIN, 0 };
    if (poll(&p, 1, ms) <= 0)
        return 0;
    ssize_t n = recv(s->fd, m, sizeof *m, MSG_DONTWAIT);
    if (n == 0 || (n < 0 && errno == ECONNRESET))
        s->gone = 1;
    return n == (ssize_t)sizeof *m;
}

static GpShareMem *map(int fd)
{
    void *p = mmap(NULL, sizeof(GpShareMem), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    return p == MAP_FAILED ? NULL : p;
}

/* ---- the window's side ---- */

static int g_mem_fd = -1, g_far = -1; /* the programs' two, until the first one runs */

int gp_share_make(GpShare *s, char *env, int cap)
{
    memset(s, 0, sizeof *s);
    s->fd = -1;
    char a[] = "/dev/shm/gridcoreXXXXXX", b[] = "/tmp/gridcoreXXXXXX";
    char *name = a;
    int fd = mkstemp(a), two[2];
    if (fd < 0)
        name = b, fd = mkstemp(b);
    if (fd < 0)
        return -1;
    unlink(name);
    if (ftruncate(fd, sizeof(GpShareMem)) != 0 || !(s->mem = map(fd))) {
        close(fd);
        return -1;
    }
    if (socketpair(AF_UNIX, SOCK_SEQPACKET, 0, two) != 0) {
        close(fd);
        gp_share_close(s);
        return -1;
    }
    s->fd = two[0];
    fcntl(two[0], F_SETFD, FD_CLOEXEC); /* ours alone: the programs see its end when we end */
    g_mem_fd = fd, g_far = two[1];
    snprintf(env, (size_t)cap, "%d,%d", fd, two[1]);
    return 0;
}

void gp_share_started(GpShare *s)
{
    (void)s;
    if (g_mem_fd >= 0)
        close(g_mem_fd);
    if (g_far >= 0)
        close(g_far);
    g_mem_fd = g_far = -1;
}

int gp_share_take(GpShare *s, PrRect *out, int ms)
{
    Msg m;
    while (hear(s, &m, ms))
        if (m.kind == PICTURE) {
            int k = 0;
            for (int i = 0; i < m.a && i < PR_SHOWN_RECTS; i++) {
                PrRect r = m.r[i];
                if (r.x >= 0 && r.y >= 0 && r.w > 0 && r.h > 0 && r.w <= W - r.x && r.h <= H - r.y)
                    out[k++] = r;
            }
            if (k > 0)
                return k;
            gp_share_shown(s);
        }
    return 0;
}

const uint16_t *gp_share_pixels(const GpShare *s) { return s->mem->px; }

void gp_share_shown(GpShare *s)
{
    atomic_store(&s->mem->shown, atomic_load(&s->mem->sent));
    tell_now(s, SHOWN, 0, 0);
}

void gp_share_send_key(GpShare *s, int code, int down) { tell_now(s, KEY, code, down); }

void gp_share_send_quit(GpShare *s)
{
    atomic_store(&s->mem->quit, 1);
    tell_now(s, QUIT, 0, 0);
}

/* ---- a program's side ---- */

static void program_hears(GpShare *s, int ms)
{
    Msg m;
    for (; hear(s, &m, ms); ms = 0)
        if (m.kind == KEY && s->keys < (int)(sizeof s->key / sizeof s->key[0]))
            s->key[s->keys++] = m.a * 2 + (m.b != 0);
}

/* the picture before is on the screen; a window that does not answer (the
   device wakes up) does not hold the program for longer than half a second */
static void settle(GpShare *s)
{
    for (int i = 0; i < 25 && !s->gone && atomic_load(&s->mem->shown) != atomic_load(&s->mem->sent); i++)
        program_hears(s, 20);
}

int gp_share_join(GpShare *s, const char *env)
{
    int fd;
    memset(s, 0, sizeof *s);
    s->fd = -1;
    if (!env || sscanf(env, "%d,%d", &fd, &s->fd) != 2 || !(s->mem = map(fd)))
        return -1;
    program_hears(s, 0);
    s->keys = 0; /* pressed while no program was there */
    if (s->gone) {
        munmap(s->mem, sizeof *s->mem);
        s->mem = NULL;
        return -1;
    }
    return 0;
}

void gp_share_put(GpShare *s, const PrFrame *fb, const PrRect *rects, int n)
{
    static const PrRect all = { 0, 0, W, H };
    if (n > PR_SHOWN_RECTS)
        rects = &all, n = 1;
    settle(s);
    if (s->gone)
        return;
    Msg m = { 0 };
    m.kind = PICTURE;
    for (int k = 0; k < n; k++) {
        PrRect r = rects[k];
        if (r.x < 0) r.w += r.x, r.x = 0;
        if (r.y < 0) r.h += r.y, r.y = 0;
        if (r.w > W - r.x) r.w = W - r.x;
        if (r.h > H - r.y) r.h = H - r.y;
        if (r.w <= 0 || r.h <= 0)
            continue;
        for (int y = r.y; y < r.y + r.h; y++)
            memcpy(s->mem->px + (size_t)y * W + r.x, fb->pixels + (size_t)y * fb->width + r.x, (size_t)r.w * 2);
        m.r[m.a++] = r;
    }
    if (m.a == 0)
        return;
    atomic_fetch_add(&s->mem->sent, 1);
    tell(s, &m);
}

int gp_share_key(GpShare *s, int *code, int *down)
{
    program_hears(s, 0);
    if (s->keys == 0)
        return 0;
    *code = s->key[0] >> 1;
    *down = s->key[0] & 1;
    memmove(s->key, s->key + 1, (size_t)--s->keys * sizeof s->key[0]);
    return 1;
}

int gp_share_quit(const GpShare *s) { return s->gone || atomic_load(&s->mem->quit); }

void gp_share_close(GpShare *s)
{
    if (s->mem)
        munmap(s->mem, sizeof *s->mem);
    s->mem = NULL; /* the socket stays open: a program can open its display again */
}
