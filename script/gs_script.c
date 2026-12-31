/* gridcore script layer: see gs_script.h. */
#include "gs_script.h"

#define GS_PLAIN_PCALL
#include "gs_internal.h"

#include <stdint.h>
#include <stdio.h>
#ifdef GS_PANIC_BACKTRACE
#include <execinfo.h>
#endif
#include <stdlib.h>
#include <string.h>

#include "lauxlib.h"
#include "lua.h"
#include "lualib.h"

#define GS_MISSING_MAX 1024
#define GS_STUB_MAX 512

struct GsScript {
    lua_State *L;
    char game_dir[512];
    const char *const *skip; /* files of GetScripts() that gs_load_game does not run */
    int nskip;
    GsMissing missing[GS_MISSING_MAX];
    char *names[GS_MISSING_MAX];
    char *wheres[GS_MISSING_MAX];
    int missing_count;
    GsStub stubs[GS_STUB_MAX];
    GsStub stubs_sorted[GS_STUB_MAX];
    char *stub_names[GS_STUB_MAX];
    char *stub_wheres[GS_STUB_MAX];
    int stub_count;
    GsEngineConfig config;
    GcRng rng; /* random_int, random_bool */
    /* guards against a runaway script (2026-11-13: a replay's script call
       grew the viewer to 15 GB and took WSL down): Lua memory above
       GS_LUA_MEM_MAX fails as a Lua memory error, and one engine call (from
       one gs_set_state to the next) may run at most GS_LUA_STEPS_MAX VM
       instructions */
    size_t mem;
    long steps;
    char cache_dir[512]; /* gs_set_cache_dir; empty: no cache */
    int cache_hits, cache_writes;
    char sounds[GS_SOUNDS_MAX][64]; /* Game:TriggerSound since the last gs_take_sounds */
    int nsounds;
    /* the errors of the protected calls (gs_pcall) */
    GsError errors[GS_ERRORS_MAX];
    int nerrors, error_total;
    char error_where[160];
    int error_log; /* gs_errors_log */
    GsTipDesk tips; /* gs_tip_desk */
    long steps_top; /* the most VM instructions of one engine call */
};

GsTipDesk *gs_tip_desk(GsScript *gs)
{
    return &gs->tips;
}

int gs_errors(const GsScript *gs, const GsError **out)
{
    if (out)
        *out = gs->errors;
    return gs->nerrors;
}

void gs_errors_log(GsScript *gs, int on)
{
    gs->error_log = on;
}

int gs_error_total(const GsScript *gs)
{
    return gs->error_total;
}

void gs_errors_clear(GsScript *gs)
{
    gs->nerrors = gs->error_total = 0;
}

long gs_steps_top(const GsScript *gs)
{
    return gs->steps > gs->steps_top ? gs->steps : gs->steps_top;
}

/* gs_pcall's message handler: the Lua lines that led to the error, the
   innermost first. The message goes on as it is. */
static int note_where(lua_State *L)
{
    GsScript *gs = gs_of_L(L);
    if (!gs)
        return 1;
    size_t n = 0;
    gs->error_where[0] = '\0';
    lua_Debug ar;
    for (int i = 1, k = 0; k < 4 && lua_getstack(L, i, &ar); i++) {
        lua_getinfo(L, "Sl", &ar);
        if (ar.currentline <= 0)
            continue;
        const char *f = strrchr(ar.short_src, '/');
        int w = snprintf(gs->error_where + n, sizeof gs->error_where - n, "%s%s:%d", k++ ? " < " : "",
                         f ? f + 1 : ar.short_src, ar.currentline);
        if (w < 0 || (n += (size_t)w) >= sizeof gs->error_where)
            break;
    }
    return 1;
}

int gs_pcall(lua_State *L, int nargs, int nres, int errfunc)
{
    GsScript *gs = gs_of_L(L);
    int at = lua_gettop(L) - nargs;
    if (!gs)
        return lua_pcall(L, nargs, nres, errfunc);
    if (!errfunc) {
        lua_pushcfunction(L, note_where);
        lua_insert(L, at);
    }
    gs->error_where[0] = '\0';
    int r = lua_pcall(L, nargs, nres, errfunc ? errfunc : at);
    if (!errfunc)
        lua_remove(L, at);
    if (r == 0)
        return 0;
    const char *m = lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : "(no text)";
    gs->error_total++;
    int k = 0;
    while (k < gs->nerrors && (strncmp(gs->errors[k].text, m, sizeof gs->errors[k].text - 1) != 0 ||
                               strcmp(gs->errors[k].where, gs->error_where) != 0))
        k++;
    if (k == gs->nerrors) {
        if (k == GS_ERRORS_MAX)
            return r;
        snprintf(gs->errors[k].text, sizeof gs->errors[k].text, "%s", m);
        snprintf(gs->errors[k].where, sizeof gs->errors[k].where, "%s", gs->error_where);
        gs->errors[k].count = 0;
        gs->nerrors++;
        if (gs->error_log) {
            fprintf(stderr, "SCRIPT ERROR: %.239s [%s]\n", m, gs->error_where);
            fflush(stderr);
        }
    }
    gs->errors[k].count++;
    return r;
}

void gs_note_sound(GsScript *gs, const char *name)
{
    if (gs->nsounds < GS_SOUNDS_MAX)
        snprintf(gs->sounds[gs->nsounds++], sizeof gs->sounds[0], "%s", name);
}

int gs_take_sounds(GsScript *gs, char out[][64], int max)
{
    int n = gs->nsounds < max ? gs->nsounds : max;
    for (int i = 0; i < n; i++)
        memcpy(out[i], gs->sounds[i], sizeof gs->sounds[i]);
    gs->nsounds = 0;
    return n;
}

#define GS_LUA_MEM_MAX ((size_t)24 << 20) /* normal use: 3 to 4 MB (device log: 2957 KB) */
#ifndef GS_LUA_MEM_SOFT /* 0: a check that no text of Lua is used after its call (build with -DGS_LUA_MEM_SOFT=0) */
#define GS_LUA_MEM_SOFT (GS_LUA_MEM_MAX / 2)
#endif
/* the longest normal call: 1.93 million (gridcore_script_sweep, 2026-12-23) */
#define GS_LUA_STEPS_MAX 20000000L
#define GS_LUA_STEP_HOOK 10000

static void *guarded_alloc(void *ud, void *ptr, size_t osize, size_t nsize)
{
    GsScript *gs = ud;
    if (nsize == 0) {
        free(ptr);
        gs->mem -= osize;
        return NULL;
    }
    if (nsize > osize && gs->mem + (nsize - osize) > GS_LUA_MEM_MAX)
        return NULL; /* Lua raises "not enough memory" */
    void *q = realloc(ptr, nsize);
    if (q)
        gs->mem = gs->mem - osize + nsize;
    return q;
}

static void step_hook(lua_State *L, lua_Debug *ar)
{
    (void)ar;
    GsScript *gs;
    lua_getfield(L, LUA_REGISTRYINDEX, "gridcore.script");
    gs = lua_touserdata(L, -1);
    lua_pop(L, 1);
    if (gs && (gs->steps += GS_LUA_STEP_HOOK) > GS_LUA_STEPS_MAX) {
        gs->steps = 0; /* the error handler may run Lua code too */
        luaL_error(L, "script ran more than %d instructions in one engine call (runaway guard)", (int)GS_LUA_STEPS_MAX);
    }
}

/* Between two engine calls. Garbage over half of the limit is collected here:
   Lua 5.1 does not collect before an allocation fails, so a normal call that
   starts close to the limit failed at random (2026-12-22: about 1 of 400
   corpus runs; live data is 4.2 MB, garbage took it to 24 MB). */
void gs_budget_reset(GsScript *gs)
{
    if (gs->steps > gs->steps_top)
        gs->steps_top = gs->steps;
    gs->steps = 0;
    if (gs->mem > GS_LUA_MEM_SOFT)
        lua_gc(gs->L, LUA_GCCOLLECT, 0);
}

/* as luaL_newstate's panic function */
static int on_panic(lua_State *L)
{
    fprintf(stderr, "PANIC: unprotected error in call to Lua API (%s)\n", lua_tostring(L, -1));
    lua_Debug ar;
    for (int level = 0; level < 12 && lua_getstack(L, level, &ar); level++)
        if (lua_getinfo(L, "Sln", &ar))
            fprintf(stderr, "  at %s:%d %s\n", ar.short_src, ar.currentline, ar.name ? ar.name : "?");
#ifdef GS_PANIC_BACKTRACE
    void *frames[32];
    backtrace_symbols_fd(frames, backtrace(frames, 32), 2);
#endif
    return 0;
}

static GsScript *self_of(lua_State *L)
{
    lua_getfield(L, LUA_REGISTRYINDEX, "gridcore.script");
    GsScript *gs = lua_touserdata(L, -1);
    lua_pop(L, 1);
    return gs;
}

lua_State *gs_lua(GsScript *gs)
{
    return gs->L;
}

const char *gs_game_dir(lua_State *L)
{
    GsScript *gs = self_of(L);
    return gs ? gs->game_dir : "";
}

const GsEngineConfig *gs_config(lua_State *L)
{
    return &self_of(L)->config;
}

GsScript *gs_of_L(lua_State *L)
{
    return self_of(L);
}

GcRng *gs_rng(lua_State *L)
{
    return &self_of(L)->rng;
}

void gs_seed_random(GsScript *gs, uint32_t seed)
{
    gc_rng_seed(&gs->rng, seed);
}

void gs_set_config(GsScript *gs, const GsEngineConfig *cfg)
{
    gs->config = *cfg;
}

void gs_set_difficulty(GsScript *gs, int difficulty)
{
    if (difficulty >= 0 && difficulty <= 3)
        gs->config.difficulty = difficulty;
}

void gs_set_unlocked_island(GsScript *gs, int n)
{
    lua_pushinteger(gs->L, n);
    lua_setglobal(gs->L, "gc_unlocked_island");
}

int gs_difficulty(const GsScript *gs)
{
    return gs->config.difficulty;
}

void gs_set_content(GsScript *gs, int content)
{
    gs->config.content = content & GS_CONTENT_ALL;
}

int gs_content(const GsScript *gs)
{
    return gs->config.content;
}

static char *dup_str(const char *s)
{
    size_t n = strlen(s) + 1;
    char *d = malloc(n);
    if (d)
        memcpy(d, s, n);
    return d;
}

/* __index of _G: called only for globals that do not exist. Log, return nil. */
static int missing_global(lua_State *L)
{
    GsScript *gs = self_of(L);
    const char *name = lua_tostring(L, 2);
    if (gs && name) {
        int i;
        for (i = 0; i < gs->missing_count; i++)
            if (strcmp(gs->names[i], name) == 0)
                break;
        if (i == gs->missing_count && i < GS_MISSING_MAX) {
            lua_Debug ar;
            char where[256] = "?";
            if (lua_getstack(L, 1, &ar) && lua_getinfo(L, "Sl", &ar))
                snprintf(where, sizeof where, "%s:%d", ar.short_src, ar.currentline);
            gs->names[i] = dup_str(name);
            gs->wheres[i] = dup_str(where);
            gs->missing[i].name = gs->names[i];
            gs->missing[i].first_where = gs->wheres[i];
            gs->missing[i].reads = 0;
            gs->missing_count++;
        }
        if (i < gs->missing_count)
            gs->missing[i].reads++;
    }
    lua_pushnil(L);
    return 1;
}

/* string.gsub with a literal pattern and a literal replacement, in C (the
 * same results as Lua's own: the new string and the number of matches). The
 * game's dialog script cleans every cell of two CSV files with such calls at
 * load (the pattern matcher ran 12.7 million times); a search for the
 * pattern's first byte finds "no match" at once. Every other call goes to
 * Lua's string.gsub (upvalue 1). */
static int l_gsub_fast(lua_State *L)
{
    size_t sl = 0, pl = 0, rl = 0;
    if (lua_gettop(L) == 3 && lua_type(L, 1) == LUA_TSTRING && lua_type(L, 2) == LUA_TSTRING &&
        lua_type(L, 3) == LUA_TSTRING) {
        const char *str = lua_tolstring(L, 1, &sl), *pat = lua_tolstring(L, 2, &pl), *rep = lua_tolstring(L, 3, &rl);
        int plain = pl > 0 && memchr(rep, '%', rl) == NULL;
        for (size_t i = 0; i < pl && plain; i++)
            plain = strchr("^$*+?.([]%-", pat[i]) == NULL && pat[i] != '\0';
        if (plain) {
            const char *p = str, *end = str + sl;
            int count = 0;
            luaL_Buffer b;
            for (;;) {
                const char *hit = NULL, *q = p;
                while ((size_t)(end - q) >= pl) {
                    const char *h = memchr(q, pat[0], (size_t)(end - q) - pl + 1);
                    if (!h)
                        break;
                    if (memcmp(h, pat, pl) == 0) {
                        hit = h;
                        break;
                    }
                    q = h + 1;
                }
                if (!hit)
                    break;
                if (!count)
                    luaL_buffinit(L, &b);
                luaL_addlstring(&b, p, (size_t)(hit - p));
                luaL_addlstring(&b, rep, rl);
                p = hit + pl;
                count++;
            }
            if (count == 0) {
                lua_pushvalue(L, 1);
                lua_pushinteger(L, 0);
                return 2;
            }
            luaL_addlstring(&b, p, (size_t)(end - p));
            luaL_pushresult(&b);
            lua_pushinteger(L, count);
            return 2;
        }
    }
    int n = lua_gettop(L);
    lua_pushvalue(L, lua_upvalueindex(1));
    lua_insert(L, 1);
    lua_call(L, n, LUA_MULTRET);
    return lua_gettop(L);
}

/* string.find with a pattern "(.-)" + a literal character + more, when that
 * character is not in the rest of the subject: no match is possible, and
 * the answer is nil at once. Lua's matcher tries every start position and
 * expands the lazy capture to the end each time (quadratic in the text's
 * length). The game's dialog script splits every CSV cell with such a
 * pattern; its last search of each cell has no match (10 million matcher
 * calls at load, most of the script load time). Every other call goes to
 * Lua's string.find (upvalue 1): the results are the same. */
static int l_find_fast(lua_State *L)
{
    int n = lua_gettop(L);
    if (n >= 2 && n <= 3 && lua_type(L, 1) == LUA_TSTRING && lua_type(L, 2) == LUA_TSTRING &&
        (n == 2 || lua_type(L, 3) == LUA_TNUMBER)) {
        size_t sl = 0, pl = 0;
        const char *str = lua_tolstring(L, 1, &sl), *pat = lua_tolstring(L, 2, &pl);
        lua_Integer init = n == 3 ? lua_tointeger(L, 3) : 1;
        if (pl >= 5 && memcmp(pat, "(.-)", 4) == 0 && init >= 1) {
            /* the literal run after the capture: characters that must follow
               each other in every match (no pattern character, none made
               optional by a quantifier after it) */
            size_t ll = 0;
            while (4 + ll < pl && pat[4 + ll] != '\0' && strchr("^$*+?.([]%-", pat[4 + ll]) == NULL &&
                   (4 + ll + 1 == pl || strchr("*?-", pat[4 + ll + 1]) == NULL))
                ll++;
            if (ll > 0) {
                const char *p = (size_t)init <= sl ? str + init - 1 : str + sl, *end = str + sl;
                int found = 0;
                while (!found && (size_t)(end - p) >= ll) {
                    const char *h = memchr(p, pat[4], (size_t)(end - p) - ll + 1);
                    if (!h)
                        break;
                    found = memcmp(h, pat + 4, ll) == 0;
                    p = h + 1;
                }
                if (!found) {
                    lua_pushnil(L);
                    return 1;
                }
            }
        }
    }
    lua_pushvalue(L, lua_upvalueindex(1));
    lua_insert(L, 1);
    lua_call(L, n, LUA_MULTRET);
    return lua_gettop(L);
}

static GsScript *finish_open(GsScript *gs)
{
    lua_pushlightuserdata(gs->L, gs);
    lua_setfield(gs->L, LUA_REGISTRYINDEX, "gridcore.script");
    /* metatable on _G: log reads of undefined globals */
    lua_pushvalue(gs->L, LUA_GLOBALSINDEX);
    lua_newtable(gs->L);
    lua_pushcfunction(gs->L, missing_global);
    lua_setfield(gs->L, -2, "__index");
    lua_setmetatable(gs->L, -2);
    lua_pop(gs->L, 1);
    return gs;
}

GsScript *gs_open(const char *game_dir)
{
    GsScript *gs = calloc(1, sizeof *gs);
    if (gs)
        gs->tips.selected = gs->tips.armed = gs->tips.undo = gs->tips.busy = -1, gs->tips.mark = (GcPoint){ -1, -1 };
    if (!gs)
        return NULL;
    snprintf(gs->game_dir, sizeof gs->game_dir, "%s", game_dir);
    gc_rng_seed(&gs->rng, 0);
    gs->L = lua_newstate(guarded_alloc, gs);
    if (!gs->L) {
        free(gs);
        return NULL;
    }
    lua_atpanic(gs->L, on_panic);
    /* collect sooner and faster than Lua's 200 and 200: the largest peak of the
       corpus (the final mission's environment plan) 22.4 -> 16.9 MB, the median
       6.6 -> 5.4 MB, the time the same (2026-12-22) */
    lua_gc(gs->L, LUA_GCSETPAUSE, 150);
    lua_gc(gs->L, LUA_GCSETSTEPMUL, 400);
    lua_sethook(gs->L, step_hook, LUA_MASKCOUNT, GS_LUA_STEP_HOOK);
    luaL_openlibs(gs->L);
    /* GRIDCORE_PLAIN_STRINGS (a check): Lua's own string.gsub and string.find;
       the scripts' results must be the same with and without the fast paths */
    if (getenv("GRIDCORE_PLAIN_STRINGS"))
        return finish_open(gs);
    lua_getglobal(gs->L, "string");
    lua_getfield(gs->L, -1, "gsub");
    lua_pushcclosure(gs->L, l_gsub_fast, 1);
    lua_setfield(gs->L, -2, "gsub");
    lua_getfield(gs->L, -1, "find");
    lua_pushcclosure(gs->L, l_find_fast, 1);
    lua_setfield(gs->L, -2, "find");
    lua_pop(gs->L, 1);
    return finish_open(gs);
}

void gs_close(GsScript *gs)
{
    if (!gs)
        return;
    lua_close(gs->L);
    for (int i = 0; i < gs->stub_count; i++) {
        free(gs->stub_names[i]);
        free(gs->stub_wheres[i]);
    }
    for (int i = 0; i < gs->missing_count; i++) {
        free(gs->names[i]);
        free(gs->wheres[i]);
    }
    free(gs);
}

static int traceback(lua_State *L)
{
    const char *msg = lua_tostring(L, 1);
    luaL_where(L, 1);
    lua_pushstring(L, msg ? msg : "(error object is not a string)");
    lua_concat(L, 2);
    return 1;
}

/* Run one file relative to the game folder. Returns NULL or the error text (on the Lua stack top). */
/* ---- compiled-chunk cache (gs_set_cache_dir) ----
 * Compiling the game's scripts is most of the load time on the device
 * (2026-11-13: scripts 2973 ms of a 3445 ms load; budget 3 s). With a cache
 * folder, each script's compiled chunk (lua_dump, with its line numbers) is
 * kept in a file next to a check value of its source text. A file whose
 * source changed, or that does not load, is compiled again. The cache is
 * made on the machine that uses it (the chunk format is the program's own). */
/* 4 bytes a step (2026-12-24: byte by byte it was 13 % of a start) */
static uint32_t text_sum(const unsigned char *p, size_t n)
{
    uint32_t h = 2166136261u ^ (uint32_t)n, w;
    for (; n >= 4; n -= 4, p += 4) {
        memcpy(&w, p, 4);
        h = (h ^ w) * 16777619u;
        h ^= h >> 15; /* the high bytes reach the low bits */
    }
    for (; n > 0; n--)
        h = (h ^ *p++) * 16777619u;
    return h;
}

static char *read_all(const char *path, size_t *len)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return NULL;
    char *buf = NULL;
    long n = -1;
    if (fseek(f, 0, SEEK_END) == 0 && (n = ftell(f)) >= 0 && fseek(f, 0, SEEK_SET) == 0 && (buf = malloc((size_t)n + 1))) {
        if (fread(buf, 1, (size_t)n, f) != (size_t)n) {
            free(buf);
            buf = NULL;
        }
    }
    fclose(f);
    if (buf)
        *len = (size_t)n;
    return buf;
}

typedef struct {
    char *p;
    size_t n, cap;
} DumpOut;

static int dump_writer(lua_State *L, const void *p, size_t sz, void *ud)
{
    (void)L;
    DumpOut *o = ud;
    if (o->n + sz > o->cap) {
        size_t cap = (o->n + sz) * 2;
        char *q = realloc(o->p, cap);
        if (!q)
            return 1;
        o->p = q;
        o->cap = cap;
    }
    memcpy(o->p + o->n, p, sz);
    o->n += sz;
    return 0;
}

#define CACHE_MAGIC 0x32435347u /* "GSC2" (1: another check value) */

static void cache_path(const GsScript *gs, const char *rel, char *out, size_t cap)
{
    size_t n = (size_t)snprintf(out, cap, "%s/", gs->cache_dir);
    for (const char *c = rel; *c && n + 6 < cap; c++)
        out[n++] = (*c == '/' || *c == '\\' || *c == ':') ? '_' : *c;
    snprintf(out + (n < cap ? n : cap - 1), cap - (n < cap ? n : cap - 1), ".gsc");
}

/* the function on the stack top goes to the cache file (temporary file, then rename) */
static void cache_write(GsScript *gs, const char *file, uint32_t src_len, uint32_t src_sum)
{
    char tmp[1100];
    if (snprintf(tmp, sizeof tmp, "%s.tmp", file) >= (int)sizeof tmp)
        return;
    uint32_t head[4] = { CACHE_MAGIC, src_len, src_sum, 0 };
    DumpOut o = { NULL, 0, 0 };
    FILE *f = lua_dump(gs->L, dump_writer, &o) == 0 && o.n > 0 ? fopen(tmp, "wb") : NULL;
    if (!f) {
        free(o.p);
        return;
    }
    head[3] = text_sum((const unsigned char *)o.p, o.n);
    int bad = fwrite(head, sizeof head, 1, f) != 1 || fwrite(o.p, 1, o.n, f) != o.n;
    bad |= fclose(f) != 0;
    free(o.p);
    if (bad || rename(tmp, file) != 0)
        remove(tmp);
    else
        gs->cache_writes++;
}

/* Load the chunk of script path (rel: its name in the game folder) onto the
   stack: 0, or the luaL_loadfile error code with the message on the stack. */
static int load_script(GsScript *gs, const char *path, const char *rel)
{
    if (!gs->cache_dir[0])
        return luaL_loadfile(gs->L, path);
    size_t slen = 0;
    char *src = read_all(path, &slen);
    if (!src)
        return luaL_loadfile(gs->L, path); /* its error message */
    char file[1024], chunk[1030];
    cache_path(gs, rel, file, sizeof file);
    snprintf(chunk, sizeof chunk, "@%s", path);
    uint32_t sum = text_sum((const unsigned char *)src, slen);
    size_t clen = 0;
    char *c = read_all(file, &clen);
    if (c && clen > 16) {
        uint32_t head[4];
        memcpy(head, c, sizeof head);
        /* Lua 5.1 does not verify a compiled chunk: the check value of the
           chunk's bytes keeps a damaged file (a cut write on the SD card) out */
        int same = head[0] == CACHE_MAGIC && head[1] == (uint32_t)slen && head[2] == sum &&
                   head[3] == text_sum((const unsigned char *)c + 16, clen - 16);
        if (same && luaL_loadbuffer(gs->L, c + 16, clen - 16, chunk) == 0) {
            free(c);
            free(src);
            gs->cache_hits++;
            return 0;
        }
        if (same)
            lua_pop(gs->L, 1); /* the load error */
    }
    free(c);
    /* skip a first line that starts with '#', as luaL_loadfile does */
    const char *text = src;
    size_t tlen = slen;
    if (tlen > 0 && text[0] == '#') {
        while (tlen > 0 && *text != '\n') {
            text++;
            tlen--;
        }
    }
    int r = luaL_loadbuffer(gs->L, text, tlen, chunk);
    if (r == 0)
        cache_write(gs, file, (uint32_t)slen, sum);
    free(src);
    return r;
}

/* ---- parsed-CSV cache ----
 * The game's dialog script parses two CSV files with a CSV library written in
 * Lua when it loads: 98 of the 130 ms that all scripts take on PC, so about
 * three quarters of the device's script load. With a cache folder, the
 * library's parse(file, delimiter, options) keeps its results (tables of
 * strings) as a compiled chunk, with a check value of the CSV file's text and
 * of the arguments. Without a cache folder nothing changes. The wrapper is
 * put on the module that a dofile of a file named ftcsv.lua returns. */
static int l_text_sum(lua_State *L)
{
    size_t n = 0;
    const char *t = luaL_checklstring(L, 1, &n);
    lua_pushnumber(L, (lua_Number)text_sum((const unsigned char *)t, n));
    return 1;
}

static const char CSV_CACHE_LUA[] =
    "local real_dofile, sum = dofile, ...\n"
    "local function ser(v, out, depth)\n"
    "  local t = type(v)\n"
    "  if t == 'string' then out[#out + 1] = string.format('%q', v)\n"
    "  elseif t == 'number' then out[#out + 1] = string.format('%.17g', v)\n"
    "  elseif t == 'boolean' or t == 'nil' then out[#out + 1] = tostring(v)\n"
    "  elseif t == 'table' and depth < 6 and getmetatable(v) == nil then\n"
    "    out[#out + 1] = '{'\n"
    "    local n = #v\n"
    "    for i = 1, n do if not ser(v[i], out, depth + 1) then return false end out[#out + 1] = ',' end\n"
    "    for k, w in pairs(v) do\n"
    "      if not (type(k) == 'number' and k >= 1 and k <= n and k == math.floor(k)) then\n"
    "        if type(k) == 'string' then out[#out + 1] = string.format('[%q]=', k)\n"
    "        elseif type(k) == 'number' then out[#out + 1] = '[' .. string.format('%.17g', k) .. ']='\n"
    "        else return false end\n"
    "        if not ser(w, out, depth + 1) then return false end\n"
    "        out[#out + 1] = ','\n"
    "      end end\n"
    "    out[#out + 1] = '}'\n"
    "  else return false end\n"
    "  return true end\n"
    "local function read(path) local f = io.open(path, 'rb'); if not f then return nil end\n"
    "  local t = f:read('*a'); f:close(); return t end\n"
    "local function cached(parse, file, delim, opts)\n"
    "  local dir = rawget(_G, 'gc_cache_dir')\n"
    "  if type(dir) ~= 'string' or dir == '' or type(file) ~= 'string' then return parse(file, delim, opts) end\n"
    "  local text = read(file)\n"
    "  local key = {}\n"
    "  if not text or not ser({ delim, opts }, key, 0) then return parse(file, delim, opts) end\n"
    "  local check = string.format('%d %.0f %.0f', #text, sum(text), sum(table.concat(key)))\n"
    "  local name = dir .. '/csv_' .. file:gsub('^.*[/\\\\]', ''):gsub('[^%w_.-]', '_') .. '.gsc'\n"
    "  local c = read(name)\n"
    "  if c then local nl = c:find('\\n', 1, true)\n"
    "    if nl and c:sub(1, nl - 1) == check .. ' ' .. sum(c:sub(nl + 1)) then\n"
    "      local f = loadstring(c:sub(nl + 1), '=csv cache')\n"
    "      if f then local ok, r = pcall(f)\n"
    "        if ok and type(r) == 'table' then gc_csv_hits = (rawget(_G, 'gc_csv_hits') or 0) + 1; return unpack(r, 1, r.n) end end end end\n"
    "  local function pack(...) return { n = select('#', ...), ... } end\n"
    "  local r = pack(parse(file, delim, opts))\n"
    "  local out = { 'return ' }\n"
    "  if ser(r, out, 0) then\n"
    "    local f = loadstring(table.concat(out), '=csv cache')\n"
    "    if f then local body = string.dump(f)\n"
    "      local w = io.open(name .. '.tmp', 'wb')\n"
    "      if w then w:write(check, ' ', sum(body), '\\n', body); w:close()\n"
    "        os.remove(name); if not os.rename(name .. '.tmp', name) then os.remove(name .. '.tmp') end end end end\n"
    "  return unpack(r, 1, r.n) end\n"
    "function dofile(path, ...)\n"
    "  local m = real_dofile(path, ...)\n"
    "  if type(path) == 'string' and path:match('ftcsv%.lua$') and type(m) == 'table' and type(m.parse) == 'function' then\n"
    "    local parse = m.parse\n"
    "    m.parse = function(file, delim, opts) return cached(parse, file, delim, opts) end\n"
    "  end\n"
    "  return m end\n";

static void install_csv_cache(GsScript *gs)
{
    if (luaL_loadbuffer(gs->L, CSV_CACHE_LUA, sizeof CSV_CACHE_LUA - 1, "=csv cache") != 0) {
        fprintf(stderr, "csv cache: %s\n", lua_tostring(gs->L, -1));
        lua_pop(gs->L, 1);
        return;
    }
    lua_pushcfunction(gs->L, l_text_sum);
    if (gs_pcall(gs->L, 1, 0, 0) != 0) {
        fprintf(stderr, "csv cache: %s\n", lua_tostring(gs->L, -1));
        lua_pop(gs->L, 1);
    }
}

void gs_set_cache_dir(GsScript *gs, const char *dir)
{
    snprintf(gs->cache_dir, sizeof gs->cache_dir, "%s", dir ? dir : "");
    if (gs->cache_dir[0]) {
        lua_pushstring(gs->L, gs->cache_dir);
        lua_setglobal(gs->L, "gc_cache_dir");
        lua_getglobal(gs->L, "dofile");
        int wrapped = lua_isfunction(gs->L, -1) && !lua_iscfunction(gs->L, -1);
        lua_pop(gs->L, 1);
        if (!wrapped)
            install_csv_cache(gs);
    }
}

void gs_cache_counts(const GsScript *gs, int *hits, int *writes)
{
    *hits = gs->cache_hits;
    *writes = gs->cache_writes;
}

static const char *run_file(GsScript *gs, const char *rel)
{
    char path[1024];
    snprintf(path, sizeof path, "%s%s", gs->game_dir, rel);
    lua_pushcfunction(gs->L, traceback);
    if (load_script(gs, path, rel) != 0) {
        lua_remove(gs->L, -2);
        return lua_tostring(gs->L, -1);
    }
    if (gs_pcall(gs->L, 0, 0, -2) != 0) {
        lua_remove(gs->L, -2);
        return lua_tostring(gs->L, -1);
    }
    lua_pop(gs->L, 1);
    return NULL;
}

void gs_set_skip(GsScript *gs, const char *const *files, int n)
{
    gs->skip = files;
    gs->nskip = n;
}

static int load_files(GsScript *gs, void (*on_file)(const char *file, const char *error, void *ctx), void *ctx)
{
    int failed = 0;
    const char *err = run_file(gs, "scripts/scripts.lua");
    if (on_file)
        on_file("scripts/scripts.lua", err, ctx);
    if (err) {
        lua_pop(gs->L, 1);
        return 1;
    }
    lua_getglobal(gs->L, "GetScripts");
    if (gs_pcall(gs->L, 0, 1, 0) != 0 || !lua_istable(gs->L, -1)) {
        if (on_file)
            on_file("GetScripts()", lua_isstring(gs->L, -1) ? lua_tostring(gs->L, -1) : "did not return a table",
                    ctx);
        lua_pop(gs->L, 1);
        return 1;
    }
    int list = lua_gettop(gs->L);
    int n = (int)lua_objlen(gs->L, list);
    for (int i = 1; i <= n; i++) {
        lua_rawgeti(gs->L, list, i);
        const char *rel = lua_tostring(gs->L, -1);
        char file[512];
        snprintf(file, sizeof file, "%s", rel ? rel : "?");
        lua_pop(gs->L, 1);
        int skipped = 0;
        for (int k = 0; rel && k < gs->nskip; k++)
            skipped |= strcmp(file, gs->skip[k]) == 0;
        if (skipped)
            continue;
        err = rel ? run_file(gs, file) : "not a string";
        if (err)
            failed++;
        if (on_file)
            on_file(file, err, ctx);
        if (err && rel)
            lua_pop(gs->L, 1);
    }
    lua_pop(gs->L, 1);
    return failed;
}

int gs_load_game(GsScript *gs, void (*on_file)(const char *file, const char *error, void *ctx), void *ctx)
{
    /* no collection while the scripts load: nearly all they make stays
       (2026-12-24: a fifth of a start); the caller collects once after it.
       gs_budget_reset still collects over half of the memory limit */
    lua_gc(gs->L, LUA_GCSTOP, 0);
    int failed = load_files(gs, on_file, ctx);
    lua_gc(gs->L, LUA_GCRESTART, 0);
    return failed;
}

/* An engine function stub: count the call, remember the first caller, return nothing. */
static int stub_call(lua_State *L)
{
    GsScript *gs = self_of(L);
    int i = (int)lua_tointeger(L, lua_upvalueindex(1));
    if (gs && i >= 0 && i < gs->stub_count) {
        if (gs->stubs[i].calls++ == 0) {
            lua_Debug ar;
            char where[256] = "?";
            if (lua_getstack(L, 1, &ar) && lua_getinfo(L, "Sl", &ar))
                snprintf(where, sizeof where, "%s:%d", ar.short_src, ar.currentline);
            free(gs->stub_wheres[i]);
            gs->stub_wheres[i] = dup_str(where);
            gs->stubs[i].first_where = gs->stub_wheres[i];
        }
    }
    return 0;
}

static int api_error(char *err, size_t cap, int line, const char *msg)
{
    if (cap > 0)
        snprintf(err, cap, "line %d: %s", line, msg);
    return -1;
}

int gs_load_api(GsScript *gs, const char *text, size_t len, char *err, size_t errcap)
{
    lua_State *L = gs->L;
    int installed = 0, lineno = 0;
    size_t pos = 0;
    while (pos < len) {
        const char *s = text + pos;
        const char *e = memchr(s, '\n', len - pos);
        size_t n = e ? (size_t)(e - s) : len - pos;
        pos += n + 1;
        lineno++;
        char line[256], kind[16], name[128];
        if (n == 0 || s[0] == '#')
            continue;
        if (n >= sizeof line)
            return api_error(err, errcap, lineno, "line too long");
        memcpy(line, s, n);
        line[n] = '\0';
        if (sscanf(line, "%15s %127s", kind, name) != 2)
            return api_error(err, errcap, lineno, "expected KIND NAME");
        lua_pushstring(L, name);
        lua_rawget(L, LUA_GLOBALSINDEX);
        int defined = !lua_isnil(L, -1);
        lua_pop(L, 1);
        if (defined)
            continue;
        if (strcmp(kind, "function") == 0) {
            if (gs->stub_count >= GS_STUB_MAX)
                return api_error(err, errcap, lineno, "too many stubs");
            int i = gs->stub_count++;
            gs->stub_names[i] = dup_str(name);
            gs->stub_wheres[i] = dup_str("");
            gs->stubs[i].name = gs->stub_names[i];
            gs->stubs[i].first_where = gs->stub_wheres[i];
            gs->stubs[i].calls = 0;
            lua_pushstring(L, name);
            lua_pushinteger(L, i);
            lua_pushcclosure(L, stub_call, 1);
            lua_rawset(L, LUA_GLOBALSINDEX);
            installed++;
        } else if (strcmp(kind, "number") == 0) {
            double v;
            if (sscanf(line, "%*s %*s %lf", &v) != 1)
                return api_error(err, errcap, lineno, "bad number");
            lua_pushstring(L, name);
            lua_pushnumber(L, v);
            lua_rawset(L, LUA_GLOBALSINDEX);
            installed++;
        } else if (strcmp(kind, "boolean") == 0) {
            int v;
            if (sscanf(line, "%*s %*s %d", &v) != 1)
                return api_error(err, errcap, lineno, "bad boolean");
            lua_pushstring(L, name);
            lua_pushboolean(L, v != 0);
            lua_rawset(L, LUA_GLOBALSINDEX);
            installed++;
        } else if (strcmp(kind, "point") == 0) {
            int x, y;
            if (sscanf(line, "%*s %*s %d %d", &x, &y) != 2)
                return api_error(err, errcap, lineno, "bad point");
            lua_getglobal(L, "Point");
            if (!lua_isfunction(L, -1)) { /* no engine functions installed */
                lua_pop(L, 1);
                continue;
            }
            lua_pushstring(L, name);
            lua_insert(L, -2);
            lua_pushinteger(L, x);
            lua_pushinteger(L, y);
            lua_call(L, 2, 1); /* the engine's Point, so the constant has its type */
            lua_rawset(L, LUA_GLOBALSINDEX);
            installed++;
        } else {
            return api_error(err, errcap, lineno, "unknown kind");
        }
    }
    return installed;
}

static int by_calls(const void *a, const void *b)
{
    const GsStub *x = a, *y = b;
    if (x->calls != y->calls)
        return x->calls < y->calls ? 1 : -1;
    return strcmp(x->name, y->name);
}

int gs_stubs(GsScript *gs, const GsStub **out)
{
    /* sort a copy: stubs[] stays indexed as the closures expect */
    memcpy(gs->stubs_sorted, gs->stubs, (size_t)gs->stub_count * sizeof gs->stubs[0]);
    qsort(gs->stubs_sorted, (size_t)gs->stub_count, sizeof gs->stubs[0], by_calls);
    *out = gs->stubs_sorted;
    return gs->stub_count;
}

static int by_name(const void *a, const void *b)
{
    return strcmp(((const GsMissing *)a)->name, ((const GsMissing *)b)->name);
}

int gs_missing(GsScript *gs, const GsMissing **out)
{
    qsort(gs->missing, (size_t)gs->missing_count, sizeof gs->missing[0], by_name);
    /* names[] and wheres[] are owned through missing[] after sorting */
    for (int i = 0; i < gs->missing_count; i++) {
        gs->names[i] = (char *)gs->missing[i].name;
        gs->wheres[i] = (char *)gs->missing[i].first_where;
    }
    *out = gs->missing;
    return gs->missing_count;
}
