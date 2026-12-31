/* gridcore script layer: a fresh mission start (see gs_fresh.h). */
#include "gs_fresh.h"

#include <dirent.h>
#include <stdio.h>
#include <string.h>

#include "gc_turn.h"
#include "gs_engine.h"
#include "gs_internal.h"
#include "lauxlib.h"
#include "lua.h"

static const char FRESH[] =
    /* a map file is a Lua chunk that sets the global NAME: run it in its own
       environment (as gs_set_map) and give the table */
    "function gc_fresh_map(dir, name)\n"
    "  local f, e = loadfile(dir .. 'maps/' .. name .. '.map')\n"
    "  if not f then error(e, 0) end\n"
    "  local env = setmetatable({}, { __index = _G })\n"
    "  setfenv(f, env); f()\n"
    "  local m = rawget(env, name)\n"
    "  if type(m) ~= 'table' then error('map file ' .. name .. ' does not set ' .. name, 0) end\n"
    "  return m end\n"
    /* the maps with tag TAG, in name order; the tags of all maps are read once */
    "function gc_fresh_tagged(dir, names, tag, island)\n"
    "  if not rawget(_G, 'gc_map_tags') then gc_map_tags = {}\n"
    /* the tags of all maps: from the cache folder when it has them for this
       number of map files (376 small files are slow to open on an SD card);
       else from the map files, and written to the cache */
    "    local cdir = rawget(_G, 'gc_cache_dir')\n"
    "    local f = cdir and io.open(cdir .. '/map_tags.txt', 'r')\n"
    "    if f and f:read('*l') == 'maps ' .. #names then\n"
    "      for line in f:lines() do local n, rest = line:match('^(%S+)(.*)$')\n"
    "        if n then local t = {}; for v in rest:gmatch('%S+') do t[#t + 1] = v end; gc_map_tags[n] = t end end\n"
    "      f:close()\n"
    "    else if f then f:close() end\n"
    "      for _, n in ipairs(names) do local ok, m = pcall(gc_fresh_map, dir, n)\n"
    "        if ok and type(m.tags) == 'table' then gc_map_tags[n] = m.tags end end\n"
    "      local w = cdir and io.open(cdir .. '/map_tags.txt', 'w')\n"
    "      if w then w:write('maps ', #names, '\\n')\n"
    "        for _, n in ipairs(names) do if gc_map_tags[n] then local t = {}\n"
    "          for _, v in ipairs(gc_map_tags[n]) do if type(v) == 'string' and v:match('^%S+$') then t[#t + 1] = v end end\n"
    "          w:write(n, ' ', table.concat(t, ' '), '\\n') end end\n"
    "        w:close() end end end\n"
    "  local out = {}\n"
    /* 'lava' names only the cave's pictures: its maps have the volcano's tag */
    "  if island == 'lava' then island = 'volcano' end\n"
    "  for _, n in ipairs(names) do local t = gc_map_tags[n]\n"
    "    if t then local has, fits = false, island == ''\n"
    "      for _, v in ipairs(t) do has = has or v == tag; fits = fits or v == island or v == 'any_sector' end\n"
    "      if has and fits then out[#out + 1] = n end end end\n"
    "  return out end\n"
    /* the mission object: the scripts' own CreateMission (Initialize); the
       island's enemy list and the sector as gc_mission_begin sets them.
       Returns the map of the mission's MapList (GetMap) or '', its map tag,
       its turn limit. */
    "function gc_fresh_create(class, enemies, sector, key)\n"
    /* M2: a campaign region's mission: the loaded campaign's own mission
       object GAME.Missions[K] (made by createIncidents, with its BonusObjs,
       AssetId, PowerStart), the island's enemy list GAME.Enemies[island + 1]
       (346 saves: entry N has .island = N) and GAME's own GetSpawnList */
    "  if (key or '') ~= '' then\n"
    "    local k = tonumber(string.match(key, '^Mission(%d+)$'))\n"
    "    local m = k and type(GAME) == 'table' and type(GAME.Missions) == 'table' and GAME.Missions[k]\n"
    "    if type(m) ~= 'table' then error('no campaign mission ' .. tostring(key), 0) end\n"
    "    gc_sector = sector or 1\n"
    "    local R = rawget(_G, 'RegionData')\n"
    "    local E = type(R) == 'table' and GAME.Enemies and GAME.Enemies[(tonumber(R.island) or 0) + 1]\n"
    "    local list = {}\n"
    "    if type(E) == 'table' then for _, v in ipairs(E) do if type(v) == 'string' then list[#list + 1] = v end end end\n"
    "    gc_enemy_list = list\n"
    "    gc_fresh_enemies = table.concat(list, ',')\n"
    "    if type(GAME.GetSpawnList) ~= 'function' then GAME.GetSpawnList = gc_get_spawn_list end\n"
    "    gc_live_mission = m\n"
    "    local map = ''\n"
    "    if type(m.MapList) == 'table' and #m.MapList > 0 then map = m:GetMap() end\n"
    "    local tag = m:GetMapTag()\n"
    "    return map, type(tag) == 'string' and tag or '', tonumber(m.TurnLimit) or 4, m.ID end\n"
    "  if type(rawget(_G, class)) ~= 'table' then error('no mission class ' .. tostring(class), 0) end\n"
    "  gc_sector = sector or 2\n"
    "  local list = {}\n"
    /* no list given: the game's own campaign start (startNewGame: the four
       islands' enemy lists from the game's tables and our generator); the
       list of the island (1 to 4) */
    "  if (enemies or '') == '' and type(rawget(_G, 'startNewGame')) == 'function' then\n"
    "    local ok = pcall(startNewGame)\n"
    "    local isl = rawget(_G, 'gc_fresh_island') or 1\n"
    "    if ok and type(GAME) == 'table' and type(GAME.Enemies) == 'table' and type(GAME.Enemies[isl]) == 'table' then\n"
    "      local t = {}\n"
    "      for _, v in pairs(GAME.Enemies[isl]) do if type(v) == 'string' then t[#t + 1] = v end end\n"
    "      table.sort(t); enemies = table.concat(t, ',') end end\n"
    "  gc_fresh_enemies = enemies or ''\n"
    "  for name in string.gmatch(enemies or '', '[^,]+') do\n"
    "    if type(rawget(_G, name .. '1')) == 'table' or type(rawget(_G, name .. '2')) == 'table' then list[#list + 1] = name end end\n"
    "  if type(rawget(_G, 'GAME')) ~= 'table' then GAME = {} end\n"
    "  gc_enemy_list = list\n"
    "  GAME.GetSpawnList = gc_get_spawn_list\n"
    "  local m = CreateMission(class)\n"
    "  gc_live_mission = m\n"
    "  local map = ''\n"
    "  if type(m.MapList) == 'table' and #m.MapList > 0 then map = m:GetMap() end\n"
    "  local tag = m:GetMapTag()\n"
    "  return map, type(tag) == 'string' and tag or '', tonumber(m.TurnLimit) or 4, class end\n"
    /* the map's tiles as a flat list: x, y, terrain, populated, poison, lava,
       custom image ('' none); then the deployment zone as x, y pairs */
    "function gc_fresh_tiles(dir, name)\n"
    "  local m = gc_fresh_map(dir, name)\n"
    "  local out, dep = {}, {}\n"
    "  for _, e in ipairs(m.map or {}) do\n"
    "    out[#out + 1] = e.loc.x; out[#out + 1] = e.loc.y; out[#out + 1] = tonumber(e.terrain) or 0\n"
    "    out[#out + 1] = (e.populated == 1 or e.populated == true) and 1 or 0\n"
    "    out[#out + 1] = (e.poison == 1 or e.poison == true) and 1 or 0\n"
    "    out[#out + 1] = e.lava and 1 or 0\n"
    "    out[#out + 1] = type(e.custom) == 'string' and e.custom or '' end\n"
    "  local z = type(m.zones) == 'table' and m.zones.deployment\n"
    "  if type(z) == 'table' then for _, p in ipairs(z) do dep[#dep + 1] = p.x; dep[#dep + 1] = p.y end end\n"
    "  local d = m.dimensions\n"
    "  return out, dep, d and d.x or 8, d and d.y or 8 end\n"
    /* MG: the chances in percent for the ground of tile set ISLAND, from the
       game's own functions (getEnvironmentChance, getCrackChance): forest,
       sand, ice, acid, cracks. One call a board: the acid level and the
       cracked boards are drawn there. Zeros without those functions. */
    "function gc_ground_chances(island)\n"
    "  local f, c, m = rawget(_G, 'getEnvironmentChance'), rawget(_G, 'getCrackChance'), rawget(_G, 'gc_live_mission')\n"
    "  if type(f) ~= 'function' then return 0, 0, 0, 0, 0 end\n"
    "  local crack = type(c) == 'function' and c(island) or 0\n"
    "  if type(m) == 'table' and type(m.IsCracksAllowed) == 'function' and not m:IsCracksAllowed() then crack = 0 end\n"
    "  return f(island, TERRAIN_FOREST), f(island, TERRAIN_SAND), f(island, TERRAIN_ICE), f(island, TERRAIN_ACID), crack end\n"
    /* the maps of LIST that the mission does not refuse (MapVetoes:
       Mission_FreezeBldg, any10: 0 of its 48 starts in the bot's saves) */
    "function gc_fresh_allowed(list)\n"
    "  local m, out = rawget(_G, 'gc_live_mission'), {}\n"
    "  local veto = type(m) == 'table' and type(m.MapVetoes) == 'table' and m.MapVetoes or {}\n"
    "  for _, n in ipairs(list) do local bad = false\n"
    "    for _, v in ipairs(veto) do bad = bad or v == n end\n"
    "    if not bad then out[#out + 1] = n end end\n"
    "  if #out == 0 then out = list end\n"
    /* MT: no map twice on an island: 0 repeats in 8539 saves where an even
       draw gives 123; a later island can have it again (16 seen, 27 by
       chance). The mission object keeps its map's name; createIncidents
       makes new mission objects for each island */
    "  local used, new = {}, {}\n"
    "  if type(GAME) == 'table' and type(GAME.Missions) == 'table' then\n"
    "    for _, v in pairs(GAME.Missions) do\n"
    "      if type(v) == 'table' and v ~= m and rawget(v, 'gc_map') then used[v.gc_map] = true end end end\n"
    "  for _, n in ipairs(out) do if not used[n] then new[#new + 1] = n end end\n"
    "  return #new > 0 and new or out end\n"
    "function gc_fresh_map_is(name)\n"
    "  local m = rawget(_G, 'gc_live_mission')\n"
    "  if type(m) == 'table' then m.gc_map = name end end\n";

int gs_fresh_init(GsScript *gs, char *err, size_t cap)
{
    lua_State *L = gs_lua(gs);
    if (luaL_dostring(L, FRESH) != 0) {
        snprintf(err, cap, "%s", lua_tostring(L, -1));
        lua_pop(L, 1);
        return -1;
    }
    return 0;
}

/* L1: the lava tiles of map NAME into st->lava (the replays: the recorded
   states read lava as water). 0, or -1 without such a map. */
int gs_fresh_lava(GsScript *gs, const char *name, GcState *st)
{
    lua_State *L = gs_lua(gs);
    int top = lua_gettop(L);
    lua_getglobal(L, "gc_fresh_tiles");
    lua_pushstring(L, gs_game_dir(L));
    lua_pushstring(L, name);
    if (lua_pcall(L, 2, 4, 0) != 0) {
        lua_settop(L, top);
        return -1;
    }
    for (int i = 1; i <= (int)lua_objlen(L, top + 1); i += 7) {
        lua_rawgeti(L, top + 1, i);
        lua_rawgeti(L, top + 1, i + 1);
        lua_rawgeti(L, top + 1, i + 5);
        if (lua_tointeger(L, -1))
            gc_set_lava(st, (GcPoint){ (int8_t)lua_tointeger(L, -3), (int8_t)lua_tointeger(L, -2) }, 1);
        lua_pop(L, 3);
    }
    lua_settop(L, top);
    return 0;
}

/* The names of the map files (maps/NAME.map) as a Lua list in name order on the stack. */
static int push_map_names(lua_State *L)
{
    char path[700];
    snprintf(path, sizeof path, "%smaps", gs_game_dir(L));
    lua_newtable(L);
    DIR *d = opendir(path);
    if (!d)
        return 0;
    int n = 0;
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        size_t l = strlen(e->d_name);
        if (l > 4 && strcmp(e->d_name + l - 4, ".map") == 0) {
            lua_pushlstring(L, e->d_name, l - 4);
            lua_rawseti(L, -2, ++n);
        }
    }
    closedir(d);
    lua_getglobal(L, "table");
    lua_getfield(L, -1, "sort");
    lua_pushvalue(L, -3);
    lua_call(L, 1, 0);
    lua_pop(L, 1);
    return n;
}

static int fail(lua_State *L, int top, char *err, size_t cap)
{
    snprintf(err, cap, "%s", lua_tostring(L, -1));
    lua_settop(L, top);
    return -1;
}

/* MG: the game changes the map's ground when it makes the board: each plain
   ground tile (no picture of its own) becomes forest or sand, or gets an acid
   pool or a crack, and each water tile becomes ice, with the chances of the
   game's scripts. Measured on 6884 first boards of the bot's saves
   (2026-12-24): forest 9.8 % on Easy, 16 % from Normal on, snow 10 %; sand
   10.0 / 15.7 %; ice 76 % of the water; acid 7.9 % (half of the boards none);
   cracks on 17 % of the desert boards, only on plain ground. Tiles with their
   own picture: 0 of 5516; the same in every row and column. */
static int ground(GsScript *gs, const char *tileset, GcState *st, uint64_t own, char *err, size_t cap)
{
    lua_State *L = gs_lua(gs);
    int top = lua_gettop(L);
    if (!tileset || !tileset[0])
        return 0;
    lua_getglobal(L, "gc_ground_chances");
    lua_pushstring(L, tileset);
    if (lua_pcall(L, 1, 5, 0) != 0)
        return fail(L, top, err, cap);
    uint32_t pc[5];
    for (int i = 0; i < 5; i++)
        pc[i] = (uint32_t)lua_tointeger(L, top + 1 + i);
    lua_settop(L, top);
    for (int y = 0; y < st->height; y++)
        for (int x = 0; x < st->width; x++) {
            GcPoint p = { (int8_t)x, (int8_t)y };
            GcTile *t = gc_tile(st, p);
            if ((own >> (y * GC_BOARD_MAX + x)) & 1 || (t->flags & ~GC_TILE_ACID))
                continue;
            if (t->terrain == 3 && !gc_is_lava(st, p) && gc_rng_below(&st->rng, 100) < pc[2]) {
                t->terrain = 5;
                t->health = 2;
            } else if (t->terrain == 0 && !t->flags) {
                if (gc_rng_below(&st->rng, 100) < pc[0])
                    t->terrain = 6;
                else if (gc_rng_below(&st->rng, 100) < pc[1])
                    t->terrain = 7;
                else if (gc_rng_below(&st->rng, 100) < pc[3])
                    t->flags |= GC_TILE_ACID;
                else if (gc_rng_below(&st->rng, 100) < pc[4])
                    t->flags |= GC_TILE_CRACKED;
            }
        }
    return 0;
}

/* The board of map NAME in st (tiles only) and the deployment zone. */
static int map_state(GsScript *gs, const char *name, const char *tileset, GcState *st, GsFreshInfo *info, GcPoint *dep,
                     int *ndep, char *err, size_t cap)
{
    lua_State *L = gs_lua(gs);
    int top = lua_gettop(L);
    lua_getglobal(L, "gc_fresh_tiles");
    lua_pushstring(L, gs_game_dir(L));
    lua_pushstring(L, name);
    if (lua_pcall(L, 2, 4, 0) != 0)
        return fail(L, top, err, cap);
    int w = (int)lua_tointeger(L, -2), h = (int)lua_tointeger(L, -1);
    GcRng rng = st->rng;
    int16_t power = st->power;
    if (gc_state_init(st, w, h, 1) != 0) {
        snprintf(err, cap, "map %s: size %d x %d", name, w, h);
        lua_settop(L, top);
        return -1;
    }
    st->rng = rng;
    st->power = power;
    int tiles = top + 1, zone = top + 2;
    int nbuilt = 0;
    uint64_t own = 0; /* the tiles with their own picture */
    for (int i = 1;; i += 7) {
        lua_rawgeti(L, tiles, i);
        if (lua_isnil(L, -1)) {
            lua_pop(L, 1);
            break;
        }
        int x = (int)lua_tointeger(L, -1);
        lua_rawgeti(L, tiles, i + 1);
        lua_rawgeti(L, tiles, i + 2);
        lua_rawgeti(L, tiles, i + 3);
        lua_rawgeti(L, tiles, i + 4);
        lua_rawgeti(L, tiles, i + 6);
        lua_rawgeti(L, tiles, i + 5);
        int lava = (int)lua_tointeger(L, -1);
        lua_pop(L, 1);
        int y = (int)lua_tointeger(L, -5), terrain = (int)lua_tointeger(L, -4);
        int populated = (int)lua_tointeger(L, -3), poison = (int)lua_tointeger(L, -2);
        const char *custom = lua_tostring(L, -1);
        GcTile *t = gc_tile(st, (GcPoint){ (int8_t)x, (int8_t)y });
        if (t) {
            /* corpus 0601, 97 maps against the first recorded board: terrain 4
               (mountain) and 5 (ice) have health 2 (829 of 831); poison is the
               acid flag (61 of 61); a populated terrain 1 is a building */
            t->terrain = (int8_t)terrain;
            t->health = terrain == 4 || terrain == 5 ? 2 : 0;
            if (poison)
                t->flags |= GC_TILE_ACID;
            if (lava)
                gc_set_lava(st, (GcPoint){ (int8_t)x, (int8_t)y }, 1);
            if (terrain == 1 && populated) {
                t->flags |= GC_TILE_BUILDING;
                t->health = 1;
                nbuilt++;
            }
            if (custom && custom[0]) {
                gs_set_custom_tile(L, x, y, custom);
                own |= (uint64_t)1 << (y * GC_BOARD_MAX + x);
            }
            if (custom && custom[0] && info && info->ncustom < GS_FRESH_CUSTOM) {
                info->custom[info->ncustom].at = (GcPoint){ (int8_t)x, (int8_t)y };
                snprintf(info->custom[info->ncustom].image, sizeof info->custom[0].image, "%s", custom);
                info->ncustom++;
            }
        }
        lua_pop(L, 6);
    }
    /* BH (2026-12-24): of the N buildings in the order x, then y, the last
       floor(N / 2) have health 2, the others 1 (3718 first boards: 23216 of
       23269; a special building always 1, Board:AddUniqueBuilding) */
    for (int x = 0, k = 0; x < st->width; x++)
        for (int y = 0; y < st->height; y++) {
            GcTile *t = gc_tile(st, (GcPoint){ (int8_t)x, (int8_t)y });
            if ((t->flags & GC_TILE_BUILDING) && k++ >= nbuilt - nbuilt / 2)
                t->health = 2;
        }
    *ndep = 0;
    for (int i = 1;; i += 2) {
        lua_rawgeti(L, zone, i);
        lua_rawgeti(L, zone, i + 1);
        int ok = lua_isnumber(L, -2);
        GcPoint p = { (int8_t)lua_tointeger(L, -2), (int8_t)lua_tointeger(L, -1) };
        lua_pop(L, 2);
        if (!ok)
            break;
        if (gc_in_board(st, p))
            dep[(*ndep)++] = p;
    }
    /* The default deployment zone: x 1 to 3, y 1 to 6. The bot's deployment
       clicks of logs 0600 to 0665: 4080 clicks, every accepted one in that
       block (one on a map with its own zone), none accepted outside it. */
    if (*ndep == 0)
        for (int x = 1; x <= 3; x++)
            for (int y = 1; y <= 6; y++)
                if (gc_in_board(st, (GcPoint){ (int8_t)x, (int8_t)y }))
                    dep[(*ndep)++] = (GcPoint){ (int8_t)x, (int8_t)y };
    lua_settop(L, top);
    /* the training battle's board is the map as it is (VM 2026-12-24, log 1539:
       no forest, no ice on 13 water tiles) */
    return strcmp(name, "tutorial") == 0 ? 0 : ground(gs, tileset, st, own, err, cap);
}

int gs_fresh_deploy_ok(const GcState *st, GcPoint p)
{
    const GcTile *t = gc_tile_c(st, p);
    if (t && t->terrain == 5) /* TERRAIN_ICE */
        return gs_fresh_any_ok(st, p) && !(t->flags & (GC_TILE_FIRE | GC_TILE_SPAWNING));
    return gs_free_ground(st, p);
}

static const GcPawn *unit_at(const GcState *st, GcPoint p)
{
    for (int i = 0; i < st->pawn_count; i++)
        if (st->pawns[i].pos.x == p.x && st->pawns[i].pos.y == p.y &&
            (st->pawns[i].health > 0 || (st->pawns[i].flags & GC_PAWN_CORPSE)))
            return &st->pawns[i];
    return NULL;
}

/* PT: free ground, not frozen (0 seen, 16 by chance), without a picture of its
   own (belts, the terraformer's grass: 0 seen, 520 by chance) */
static int pod_tile(GsScript *gs, const GcState *st, GcPoint p)
{
    char img[64];
    return gs_free_ground(st, p) && !(gc_tile_c(st, p)->flags & GC_TILE_FROZEN) &&
           !(gs && gs_custom_tile(gs, p.x, p.y, img, sizeof img) > 0);
}

int gs_fresh_pod(GsScript *gs, GcState *st, int may_secret, GcPoint *at)
{
    GcPoint c[GC_BOARD_MAX * GC_BOARD_MAX];
    int n = 0;
    /* SO: 136 of 1079 such missions (12.6 % +- 1.0) had the object in place of
       their pod; none of 167 without a mountain or ice tile; the tile evenly
       (10 of 21 on ice, 11.2 expected) (the bot's saves, 2026-12-24) */
    if (may_secret) {
        for (int y = 0; y < st->height; y++)
            for (int x = 0; x < st->width; x++)
                if (st->tiles[y * st->width + x].terrain == 4 || st->tiles[y * st->width + x].terrain == 5)
                    c[n++] = (GcPoint){ (int8_t)x, (int8_t)y };
        if (n > 0 && gc_rng_below(&st->rng, 8) == 0) {
            *at = c[gc_rng_below(&st->rng, (uint32_t)n)];
            gc_place_secret(st, *at);
            return 2;
        }
        n = 0;
    }
    /* PT: an even draw among the free tiles of columns 4 and 5, rows 1 to 6
       (7468 of 7514 battles of the saves, 2026-12-24); none free there: column
       6, rows 1 to 6 (35 of the other 46), else any free tile */
    for (int step = 0; step < 3 && n == 0; step++)
        for (int y = step == 2 ? 0 : 1; y <= (step == 2 ? st->height - 1 : 6) && y < st->height; y++)
            for (int x = step == 0 ? 4 : step == 1 ? 6 : 0; x <= (step == 0 ? 5 : step == 1 ? 6 : st->width - 1) && x < st->width; x++)
                if (pod_tile(gs, st, (GcPoint){ (int8_t)x, (int8_t)y }))
                    c[n++] = (GcPoint){ (int8_t)x, (int8_t)y };
    if (n == 0)
        return 0;
    *at = c[gc_rng_below(&st->rng, (uint32_t)n)];
    gc_place_pod(st, *at);
    return 1;
}

int gs_fresh_any_ok(const GcState *st, GcPoint p)
{
    const GcTile *t = gc_tile_c(st, p);
    if (!t || unit_at(st, p) || (t->flags & (GC_TILE_POD | GC_TILE_ITEM | GC_TILE_BUILDING)))
        return 0;
    return t->terrain == 0 || t->terrain == 2 || t->terrain == 3 || t->terrain == 5 || t->terrain == 6 || t->terrain == 7;
}

int gs_fresh_landing_rows(const GcState *st, GcPoint at, GcDamage *rows)
{
    static const int8_t D[4][2] = { { 0, -1 }, { 1, 0 }, { 0, 1 }, { -1, 0 } };
    int n = 0;
    for (int d = 0; d < 4; d++) {
        GcPoint p = { (int8_t)(at.x + D[d][0]), (int8_t)(at.y + D[d][1]) };
        const GcTile *t = gc_in_board(st, p) ? gc_tile_c(st, p) : NULL;
        const GcPawn *u = t ? unit_at(st, p) : NULL;
        if (!t || (t->flags & GC_TILE_BUILDING) || (u && u->team == GC_TEAM_PLAYER))
            continue;
        memset(&rows[n], 0, sizeof rows[n]);
        rows[n].x = p.x;
        rows[n].y = p.y;
        rows[n].damage = 1;
        rows[n].push = 4;
        rows[n++].terrain = 10;
    }
    return n;
}

/* the effect of the mission's start that drops the mechs (gs_fresh_opening) */
#define OPEN_ROWS 256
static struct {
    GcState before;
    GcDamage rows[OPEN_ROWS];
    GsRowFx fx[OPEN_ROWS];
    int n;
} g_open;

static void open_step(void *ctx, int kind, int32_t id, const GcState *st, const GcDamage *rows, const GsRowFx *fx, int n)
{
    GsFreshInfo *info = ctx;
    (void)id;
    if (kind != GS_STEP_ATTACK_BEFORE || g_open.n)
        return;
    for (int i = 0; i < n; i++) {
        int k, x, y;
        const char *p = strstr(fx[i].script, "Board:GetPawn(");
        if (!p || sscanf(p, "Board:GetPawn(%d):SetSpace(Point( %d , %d ))", &k, &x, &y) != 3 || k != info->nmech_at || k >= GS_FRESH_MECHS)
            continue;
        info->mech_at[info->nmech_at++] = (GcPoint){ (int8_t)x, (int8_t)y };
    }
    if (info->nmech_at == 0)
        return;
    g_open.before = *st;
    g_open.n = n < OPEN_ROWS ? n : OPEN_ROWS;
    memcpy(g_open.rows, rows, sizeof *rows * (size_t)g_open.n);
    memcpy(g_open.fx, fx, sizeof *fx * (size_t)g_open.n);
}

int gs_fresh_opening(const GsFreshInfo *info, const GcState *fin, GcState *before, const GcDamage **rows, const GsRowFx **fx)
{
    if (info->nmech_at == 0 || g_open.n == 0)
        return 0;
    const GcState *was = &g_open.before;
    *before = *fin;
    before->power = was->power;
    for (int k = 0; k < info->nmech_at; k++)
        gc_pawn_remove(before, k);
    for (int i = 0; i < g_open.n; i++) {
        GcPoint at = { g_open.rows[i].x, g_open.rows[i].y };
        if (!gc_in_board(before, at))
            continue;
        const GcPawn *made = g_open.fx[i].spawn[0] ? gc_pawn_at(before, at) : NULL;
        if (made && strcmp(made->type, g_open.fx[i].spawn) == 0)
            gc_pawn_remove(before, made->id);
        *gc_tile(before, at) = *gc_tile_c(was, at);
    }
    for (int i = 0; i < was->pawn_count; i++) { /* the units the rows kill */
        const GcPawn *p = &was->pawns[i], *q = gc_pawn_find((GcState *)fin, p->id);
        if (p->health <= 0 || (q && q->health > 0 && strcmp(q->type, p->type) == 0))
            continue;
        GcPawn dying = *p;
        if (q && strcmp(q->type, p->type) != 0) /* the bomb has the number of the Vek under it (the only unit then): another one for the picture */
            for (dying.id = 1; gc_pawn_find((GcState *)fin, dying.id) || gc_pawn_find(before, dying.id); dying.id++)
                ;
        else
            gc_pawn_remove(before, p->id);
        gc_pawn_add(before, &dying);
    }
    *rows = g_open.rows;
    *fx = g_open.fx;
    return g_open.n;
}

int gs_fresh_prepare(GsScript *gs, const GsFreshSetup *s, GsFreshInfo *info, GcState *out, GcPoint *zone, int *nzone,
                     char *err, size_t cap)
{
    static GcState st; /* scratch */
    lua_State *L = gs_lua(gs);
    int top = lua_gettop(L);
    memset(info, 0, sizeof *info);
    memset(&st, 0, sizeof st);
    gc_rng_seed(&st.rng, s->seed);
    gc_rng_seed(gs_rng(L), s->seed * 2654435761u + 1u);
    st.power = (int16_t)(s->power > 0 ? s->power : 7);
    gs_set_map(gs, NULL, err, cap);
    gs_clear_custom_tiles(L);
    gs_reset_board_marks(gs);

    /* the island of the tile set (grass 1, sand 2, snow 3, acid 4: the
       corporations' islands in game order; others: 1) */
    {
        int isl = 1;
        if (s->tileset && strcmp(s->tileset, "sand") == 0)
            isl = 2;
        else if (s->tileset && strcmp(s->tileset, "snow") == 0)
            isl = 3;
        else if (s->tileset && strcmp(s->tileset, "acid") == 0)
            isl = 4;
        lua_pushinteger(L, isl);
        lua_setglobal(L, "gc_fresh_island");
    }
    gs_set_state(gs, &st); /* Game exists for startNewGame (Game:IsIslandUnlocked) */
    /* the mission object */
    lua_getglobal(L, "gc_fresh_create");
    lua_pushstring(L, s->mission);
    lua_pushstring(L, s->enemies ? s->enemies : "");
    lua_pushinteger(L, s->sector > 0 ? s->sector : 1);
    lua_pushstring(L, s->mission_key ? s->mission_key : "");
    if (lua_pcall(L, 4, 4, 0) != 0)
        return fail(L, top, err, cap);
    const char *own = lua_tostring(L, -4), *tag = lua_tostring(L, -3);
    info->turn_limit = (int)lua_tointeger(L, -2);
    snprintf(info->mission, sizeof info->mission, "%s", lua_tostring(L, -1) ? lua_tostring(L, -1) : s->mission);
    if (s->map && s->map[0])
        snprintf(info->map, sizeof info->map, "%s", s->map);
    else if (own && own[0])
        snprintf(info->map, sizeof info->map, "%s", own);
    else {
        /* The map for the mission's tag. Measured: the map has the tag of
           the island's tile set ("grass", "sand", "snow", "acid", "volcano")
           or the tag "any_sector" (140 of 149 recorded missions; the other
           9 have an unreliable island label: final caves, 3 acid maps).
           A uniform draw among those maps that the island has not had. */
        char tagc[64];
        snprintf(tagc, sizeof tagc, "%s", tag ? tag : "");
        lua_getglobal(L, "gc_fresh_tagged");
        lua_pushstring(L, gs_game_dir(L));
        push_map_names(L);
        lua_pushstring(L, tagc);
        lua_pushstring(L, s->tileset ? s->tileset : "");
        if (lua_pcall(L, 4, 1, 0) != 0)
            return fail(L, top, err, cap);
        lua_getglobal(L, "gc_fresh_allowed");
        lua_insert(L, -2);
        if (lua_pcall(L, 1, 1, 0) != 0)
            return fail(L, top, err, cap);
        int n = (int)lua_objlen(L, -1);
        if (n == 0) {
            snprintf(err, cap, "no map with the tag '%s' for %s on tile set '%s'", tagc, info->mission, s->tileset ? s->tileset : "");
            lua_settop(L, top);
            return -1;
        }
        lua_rawgeti(L, -1, 1 + (int)gc_rng_below(&st.rng, (uint32_t)n));
        snprintf(info->map, sizeof info->map, "%s", lua_tostring(L, -1));
    }
    lua_getglobal(L, "gc_fresh_map_is");
    lua_pushstring(L, info->map);
    if (lua_pcall(L, 1, 0, 0) != 0)
        return fail(L, top, err, cap);
    lua_settop(L, top);

    /* the board */
    GcPoint dep[GC_BOARD_MAX * GC_BOARD_MAX];
    int ndep = 0;
    if (map_state(gs, info->map, s->tileset, &st, info, dep, &ndep, err, cap) != 0)
        return -1;
    if (gs_set_map(gs, info->map, err, cap) != 0)
        return -1;
    st.turn = 0;
    st.team = GC_TEAM_PLAYER;
    st.grid_defense = 15; /* as play mode (G1) */
    st.item_kind = (int8_t)gs_mission_item_kind(gs, info->mission);
    luaL_dostring(L, "gc_structures, gc_custom_tiles = nil, nil");

    /* the mission's own start: its asset building, environment, StartMission,
       the start enemies (Board:SpawnPawn marks them; they emerge at once) */
    g_open.n = 0;
    if (gs_mission_hook_steps(gs, &st, "BaseStart", open_step, info, err, cap) < 0)
        return -1;
    gs_emerge(gs, &st);

    /* what the mission's start set for the picture: its asset buildings, and
       custom tiles on top of the map's (an empty image takes one away) */
    for (int pass = 0; pass < 2; pass++) {
        lua_pushstring(L, pass ? "gc_custom_tiles" : "gc_structures");
        lua_rawget(L, LUA_GLOBALSINDEX);
        for (int i = 1; lua_istable(L, -1); i++) {
            lua_rawgeti(L, -1, i);
            if (!lua_istable(L, -1)) {
                lua_pop(L, 1);
                break;
            }
            lua_rawgeti(L, -1, 1);
            lua_rawgeti(L, -2, 2);
            lua_rawgeti(L, -3, 3);
            GcPoint at = { (int8_t)lua_tointeger(L, -3), (int8_t)lua_tointeger(L, -2) };
            const char *text = lua_tostring(L, -1);
            if (!pass && info->nstructure < 8) {
                info->structure[info->nstructure].at = at;
                snprintf(info->structure[info->nstructure].image, sizeof info->structure[0].image, "%s", text ? text : "");
                info->nstructure++;
            } else if (pass) {
                int k = 0;
                while (k < info->ncustom && (info->custom[k].at.x != at.x || info->custom[k].at.y != at.y))
                    k++;
                if (k < GS_FRESH_CUSTOM) {
                    info->custom[k].at = at;
                    snprintf(info->custom[k].image, sizeof info->custom[0].image, "%s", text ? text : "");
                    if (k == info->ncustom)
                        info->ncustom++;
                }
            }
            lua_pop(L, 4);
        }
        lua_pop(L, 1);
    }

    *out = st;
    *nzone = ndep;
    memcpy(zone, dep, sizeof dep[0] * (size_t)ndep);
    return 0;
}

int gs_fresh_place(GsScript *gs, GcState *st, const GsFreshSetup *s, int k, GcPoint at, char *err, size_t cap)
{
    GcPawn p;
    if (k < 0 || k >= GS_FRESH_MECHS || !s->mechs[k] || gs_make_pawn(gs_lua(gs), s->mechs[k], k, &p) != 0) {
        snprintf(err, cap, "no mech type for place %d", k);
        return -1;
    }
    if (!(s->anywhere[k] ? gs_fresh_any_ok(st, at) : gs_fresh_deploy_ok(st, at))) {
        snprintf(err, cap, "tile (%d, %d) takes no mech", at.x, at.y);
        return -1;
    }
    p.pos = at;
    p.team = GC_TEAM_PLAYER;
    p.flags |= GC_PAWN_MECH | s->mech_flags[k];
    if (!gc_pawn_add(st, &p)) {
        snprintf(err, cap, "the mech %s cannot be added", s->mechs[k]);
        return -1;
    }
    return 0;
}

int gs_fresh_finish(GsScript *gs, GsBattle *b, const GsFreshSetup *s, const GsFreshInfo *info, const GcState *start,
                    const GcPoint *zone, int nzone, const GcPoint *mech_pos, char *err, size_t cap)
{
    static GcState st; /* scratch */
    memset(b, 0, sizeof *b); /* a failed start leaves a battle that gs_battle_close can take */
    b->turn_snap = b->undo_snap = GS_SNAP_NONE;
    st = *start;
    /* The mechs: where the player put them (mech_pos), or, with none,
       PROVISIONAL ours: the zone's free tiles nearest the enemy side first
       (highest x), a uniform draw among equals. */
    for (int k = 0; k < GS_FRESH_MECHS && s->mechs[k] && s->mechs[k][0]; k++) {
        if (gc_pawn_find(&st, k))
            continue; /* placed already (gs_fresh_place on the caller's state) */
        if (mech_pos) {
            if (gs_fresh_place(gs, &st, s, k, mech_pos[k], err, cap) != 0)
                return -1;
            continue;
        }
        if (k < info->nmech_at && gs_fresh_deploy_ok(&st, info->mech_at[k])) { /* the mission's own drop */
            if (gs_fresh_place(gs, &st, s, k, info->mech_at[k], err, cap) != 0)
                return -1;
            continue;
        }
        int best = -1, nbest = 0, at = -1;
        for (int i = 0; i < nzone; i++) {
            if (!gs_fresh_deploy_ok(&st, zone[i]))
                continue;
            if (zone[i].x > best) {
                best = zone[i].x;
                nbest = 0;
            }
            if (zone[i].x == best && gc_rng_below(&st.rng, (uint32_t)++nbest) == 0)
                at = i;
        }
        GcPoint where = at >= 0 ? zone[at] : (GcPoint){ -1, -1 };
        /* no free tile in the zone (a mine mission on a snow map: the
           mission's mines take the zone's few road tiles before the
           deployment; mechs never started on a mine location, 32 of 32
           recorded mine missions): free ground in x 1 to 4, then anywhere,
           the lowest x first. PROVISIONAL: the game's zone in that case is
           not recorded (our zone x 1 to 3 is where 792 of 792 mechs went) */
        for (int lim = 4; where.x < 0 && lim <= st.width; lim = lim == 4 ? st.width : st.width + 1)
            for (int x = 1; x < lim && x < st.width && where.x < 0; x++)
                for (int y = 1; y < st.height - 1 && where.x < 0; y++)
                    if (gs_fresh_deploy_ok(&st, (GcPoint){ (int8_t)x, (int8_t)y }))
                        where = (GcPoint){ (int8_t)x, (int8_t)y };
        if (where.x < 0) {
            snprintf(err, cap, "no free deployment tile on map %s", info->map);
            return -1;
        }
        if (gs_fresh_place(gs, &st, s, k, where, err, cap) != 0)
            return -1;
    }
    /* Deploy_Anywhere: the landing hurts what stands next to it, before the
       enemy turn 0 */
    for (int k = 0; k < GS_FRESH_MECHS; k++) {
        const GcPawn *m = s->anywhere[k] ? gc_pawn_find(&st, k) : NULL;
        GcDamage rows[4];
        if (m)
            gc_apply_effect(&st, rows, gs_fresh_landing_rows(&st, m->pos, rows));
    }
    if (gs_mission_hook(gs, &st, "BaseDeployment", err, cap) < 0)
        return -1;

    /* the enemy turn 0: the start enemies move and queue their attacks, the
       mission plans the first spawns; then player turn 1 starts */
    gs_battle_init(b, gs, &st);
    b->turn_limit = info->turn_limit;
    snprintf(b->mission, sizeof b->mission, "%s", info->mission);
    b->ai_seed = (long)(gc_rng_next(&b->st.rng) & 0x7fffu);
    gs_battle_people_share(b);
    if (s->no_turn0)
        return 0; /* the caller runs the enemy turn 0 (gs_battle_enemy_phase) */
    if (gs_battle_enemy_phase(b, NULL, NULL, NULL, err, cap) < 0)
        return -1;
    return 0;
}

int gs_fresh_start(GsScript *gs, GsBattle *b, const GsFreshSetup *s, GsFreshInfo *info, char *err, size_t cap)
{
    static GcState st;
    GcPoint zone[GC_BOARD_MAX * GC_BOARD_MAX];
    int nzone = 0;
    memset(b, 0, sizeof *b);
    b->turn_snap = b->undo_snap = GS_SNAP_NONE;
    if (gs_fresh_prepare(gs, s, info, &st, zone, &nzone, err, cap) != 0)
        return -1;
    return gs_fresh_finish(gs, b, s, info, &st, zone, nzone, NULL, err, cap);
}

int gs_fresh_map_set(GsScript *gs, const char *mission_key, const char *tileset, const char *name, int *has, char *err,
                     size_t cap)
{
    lua_State *L = gs_lua(gs);
    int top = lua_gettop(L);
    *has = 0;
    lua_getglobal(L, "gc_fresh_create");
    lua_pushnil(L);
    lua_pushstring(L, "");
    lua_pushinteger(L, 1);
    lua_pushstring(L, mission_key);
    if (lua_pcall(L, 4, 4, 0) != 0)
        return fail(L, top, err, cap);
    const char *tag = lua_tostring(L, -3);
    char tagc[64];
    snprintf(tagc, sizeof tagc, "%s", tag ? tag : "");
    /* a mission with its own map list: that list */
    if (luaL_dostring(L, "local m = gc_live_mission; return type(m.MapList) == 'table' and #m.MapList > 0 and m.MapList or nil") != 0)
        return fail(L, top, err, cap);
    if (!lua_istable(L, -1)) {
        lua_pop(L, 1);
        lua_getglobal(L, "gc_fresh_tagged");
        lua_pushstring(L, gs_game_dir(L));
        push_map_names(L);
        lua_pushstring(L, tagc);
        lua_pushstring(L, tileset ? tileset : "");
        if (lua_pcall(L, 4, 1, 0) != 0)
            return fail(L, top, err, cap);
    }
    int n = (int)lua_objlen(L, -1);
    for (int i = 1; i <= n; i++) {
        lua_rawgeti(L, -1, i);
        if (lua_tostring(L, -1) && strcmp(lua_tostring(L, -1), name) == 0)
            *has = 1;
        lua_pop(L, 1);
    }
    lua_settop(L, top);
    return n;
}
