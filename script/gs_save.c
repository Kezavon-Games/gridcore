/* gridcore script layer: the Lua side of a battle's state (gs_battle.h).
 *
 * The live mission of play mode (gc_live_mission: the mission object, its
 * spawner and its environment), GAME, the sector and the island's enemy list
 * are state that the core's GcState does not hold. Two forms:
 *   - a snapshot in memory (a deep copy kept in the Lua registry): Undo Move
 *     and Reset Turn;
 *   - Lua source text: the session save (power off, tests).
 * Tables and functions that the scripts reach from a global (classes, their
 * methods) are not copied: a copy refers to them, the text names them by
 * their path ("Mission_Survive", "SectorSpawners[1][2]"). Points are made
 * again with Point(x, y). What the text cannot hold (other userdata, a
 * function with no global path, a table that contains itself, another kind
 * of metatable) is counted as lossy, with the first such field's path.
 * Limit: a table that two fields share becomes two tables in the text.
 */
#include <stdio.h>
#include <string.h>

#include "lauxlib.h"
#include "lua.h"

#include "gs_battle.h"
#include "gs_internal.h"

static const char SAVE_LUA[] =
    "local SKIP = { GAME = true, gc_live_mission = true, _G = true, gc_voice_popups = true, gc_enemy_list = true,\n"
    "  package = true, Board = true, Game = true, Pawn = true,\n"
    /* the campaign (gs_campaign.c): state, never a class to name */
    "  GameData = true, RegionData = true, SquadData = true,\n"
    /* the battle's own counters: state too (they were written as their own
       names: a saved battle lost the spent uses) */
    "  gc_move_bonus = true, gc_pilot_skill = true, gc_weapon_uses = true, gc_skills = true, gc_vek_kills = true }\n"
    "local names\n"
    "local function keytext(k)\n"
    "  if type(k) == 'number' then return '[' .. string.format('%.17g', k) .. ']' end\n"
    "  if type(k) == 'string' then return string.format('[%q]', k) end end\n"
    /* breadth first, so that the shortest path names a table */
    "local function build()\n"
    "  names = {}\n"
    "  local queue, head = {}, 1\n"
    "  local top = {}\n"
    "  for k in next, _G do if type(k) == 'string' and k:match('^[%a_][%w_]*$') and not SKIP[k] then top[#top + 1] = k end end\n"
    "  table.sort(top)\n"
    "  for _, k in ipairs(top) do local v = rawget(_G, k)\n"
    "    if (type(v) == 'table' or type(v) == 'function') and names[v] == nil then\n"
    "      names[v] = k\n"
    "      if type(v) == 'table' then queue[#queue + 1] = { v, k, 1 } end end end\n"
    "  while queue[head] do local t, path, depth = queue[head][1], queue[head][2], queue[head][3]\n"
    "    head = head + 1\n"
    "    local keys = {}\n"
    "    for k in next, t do if type(k) == 'string' or type(k) == 'number' then keys[#keys + 1] = k end end\n"
    "    table.sort(keys, function(a, b) if type(a) ~= type(b) then return type(a) < type(b) end return a < b end)\n"
    "    for _, k in ipairs(keys) do local v = rawget(t, k)\n"
    "      if (type(v) == 'table' or type(v) == 'function') and names[v] == nil then\n"
    "        names[v] = path .. keytext(k)\n"
    "        if type(v) == 'table' and depth < 3 then queue[#queue + 1] = { v, names[v], depth + 1 } end end end end\n"
    "end\n"
    "local function copy(v, seen)\n"
    "  local tv = type(v)\n"
    "  if tv == 'table' then\n"
    "    if names[v] then return v end\n"
    "    local o = seen[v]\n"
    "    if o then return o end\n"
    "    o = {}\n"
    "    seen[v] = o\n"
    "    for k, w in next, v do rawset(o, copy(k, seen), copy(w, seen)) end\n"
    "    local mt = getmetatable(v)\n"
    "    if type(mt) == 'table' then pcall(setmetatable, o, mt) end\n"
    "    return o\n"
    "  elseif tv == 'userdata' then\n"
    "    local x, y = gc_point_xy(v)\n"
    "    if x then return Point(x, y) end\n"
    "  end\n"
    "  return v end\n";
static const char SAVE_LUA2[] =
    "function gc_snap_take()\n"
    "  if not names then build() end\n"
    "  local seen = {}\n"
    "  return { m = copy(rawget(_G, 'gc_live_mission'), seen), game = copy(rawget(_G, 'GAME'), seen),\n"
    "    sector = rawget(_G, 'gc_sector'), list = copy(rawget(_G, 'gc_enemy_list'), seen),\n"
    /* the battle's counters: a Limited weapon's uses came not back with Reset
       Turn, nor did Adrenaline's kills */
    "    uses = copy(rawget(_G, 'gc_weapon_uses'), seen), kills = copy(rawget(_G, 'gc_vek_kills'), seen),\n"
    "    last = rawget(_G, 'gc_last_turn') } end\n"
    "function gc_snap_restore(s)\n"
    "  local seen = {}\n"
    "  gc_live_mission, GAME, gc_sector, gc_enemy_list = copy(s.m, seen), copy(s.game, seen), s.sector, copy(s.list, seen)\n"
    "  gc_weapon_uses, gc_vek_kills, gc_last_turn = copy(s.uses, seen), copy(s.kills, seen), s.last end\n"
    "local plain = false\n"
    "local function dump(v, out, stack, lossy, where)\n"
    "  local tv = type(v)\n"
    "  if tv == 'number' then\n"
    "    if v ~= v or v == math.huge or v == -math.huge then lossy(where); out[#out + 1] = '0'\n"
    "    elseif v == math.floor(v) and math.abs(v) < 1e15 then out[#out + 1] = string.format('%d', v)\n"
    "    else out[#out + 1] = string.format('%.17g', v) end\n"
    "  elseif tv == 'boolean' or tv == 'nil' then out[#out + 1] = tostring(v)\n"
    "  elseif tv == 'string' then out[#out + 1] = string.format('%q', v)\n"
    "  elseif tv == 'userdata' then\n"
    "    local x, y = gc_point_xy(v)\n"
    "    if x then out[#out + 1] = 'Point(' .. x .. ',' .. y .. ')' else lossy(where); out[#out + 1] = 'nil' end\n"
    "  elseif tv == 'function' then\n"
    "    if names[v] then out[#out + 1] = names[v] else lossy(where); out[#out + 1] = 'nil' end\n"
    "  elseif tv == 'table' then\n"
    "    if names[v] then out[#out + 1] = names[v]; return end\n"
    "    if stack[v] then lossy(where .. ' (cycle)'); out[#out + 1] = 'nil'; return end\n"
    "    stack[v] = true\n"
    "    local mt, close = getmetatable(v), '}'\n"
    /* the game's reward objects (CreateEffect in its saves; gs_campaign.c):
       written back in the game's own form */
    "    if mt ~= nil and mt == rawget(_G, 'gc_Effect') then out[#out + 1] = 'CreateEffect('; close = '})'; mt = nil end\n"
    /* the campaign is written as the game writes it (save_table: plain tables;
       its LoadGame and ReloadMissions put the classes back) */
    "    if plain then mt = nil end\n"
    /* the game's GameObject (GAME's class) is a local of game.lua: kept as
       gc_GameObject (gs_campaign.c) so that a battle session keeps GAME's
       methods (GetSpawnList; tester 2026-11-21: no Vek spawned after a resume) */
    "    if mt ~= nil and mt == rawget(_G, 'gc_GameObject') then out[#out + 1] = 'setmetatable('; close = '},gc_GameObject)'; mt = nil end\n"
    "    if type(mt) == 'table' then\n"
    "      local ix = rawget(mt, '__index')\n"
    "      if names[mt] then out[#out + 1] = 'setmetatable('; close = '},' .. names[mt] .. ')'\n"
    "      elseif type(ix) == 'table' and names[ix] then out[#out + 1] = 'setmetatable('; close = '},{__index=' .. names[ix] .. '})'\n"
    "      else lossy(where .. ' (metatable)') end\n"
    "    elseif mt ~= nil then lossy(where .. ' (metatable)') end\n"
    "    out[#out + 1] = '{'\n"
    "    local keys = {}\n"
    "    for k in next, v do\n"
    "      if type(k) == 'string' or type(k) == 'number' then keys[#keys + 1] = k else lossy(where .. ' (key)') end end\n"
    "    table.sort(keys, function(a, b) if type(a) ~= type(b) then return type(a) < type(b) end return a < b end)\n"
    "    for _, k in ipairs(keys) do\n"
    "      out[#out + 1] = keytext(k) .. '='\n"
    "      dump(rawget(v, k), out, stack, lossy, where .. '.' .. tostring(k))\n"
    "      out[#out + 1] = ','\n"
    "    end\n"
    "    out[#out + 1] = close\n"
    "    stack[v] = nil\n"
    "  end end\n"
    "function gc_lua_save(list)\n"
    "  if not names then build() end\n"
    "  plain = list ~= nil\n"
    "  local out, count, first = {}, 0, ''\n"
    "  local function lossy(where) count = count + 1; if first == '' then first = where end end\n"
    "  for _, g in ipairs(list or { 'gc_live_mission', 'GAME', 'gc_sector', 'gc_enemy_list', 'gc_move_bonus', 'gc_pilot_skill', 'gc_weapon_uses', 'gc_ammo_bonus', 'gc_skills', 'gc_vek_kills', 'gc_last_turn' }) do\n"
    "    out[#out + 1] = g .. '='\n"
    "    dump(rawget(_G, g), out, {}, lossy, g)\n"
    "    out[#out + 1] = '\\n'\n"
    "  end\n"
    "  return table.concat(out), count, first end\n";

static int l_point_xy(lua_State *L)
{
    int x, y;
    if (!gs_to_point(L, 1, &x, &y))
        return 0;
    lua_pushinteger(L, x);
    lua_pushinteger(L, y);
    return 2;
}

/* load the helpers once per Lua state; 0 on success */
static int ensure(lua_State *L, char *err, size_t cap)
{
    lua_getglobal(L, "gc_snap_take");
    int have = lua_isfunction(L, -1);
    lua_pop(L, 1);
    if (have)
        return 0;
    lua_pushcfunction(L, l_point_xy);
    lua_setglobal(L, "gc_point_xy");
    /* one chunk (the parts share locals), from two C strings (C99 length limit) */
    luaL_Buffer buf;
    luaL_buffinit(L, &buf);
    luaL_addstring(&buf, SAVE_LUA);
    luaL_addstring(&buf, SAVE_LUA2);
    luaL_pushresult(&buf);
    size_t len = 0;
    const char *src = lua_tolstring(L, -1, &len);
    int bad = luaL_loadbuffer(L, src, len, "=gs_save") != 0 || lua_pcall(L, 0, 0, 0) != 0;
    if (bad) {
        lua_remove(L, -2); /* the source; the error stays */
        if (cap)
            snprintf(err, cap, "%s", lua_tostring(L, -1) ? lua_tostring(L, -1) : "?");
        lua_pop(L, 1);
        return -1;
    }
    lua_pop(L, 1); /* the source */
    return 0;
}

int gs_snap_take(GsScript *gs)
{
    lua_State *L = gs_lua(gs);
    char err[160];
    if (ensure(L, err, sizeof err) != 0) {
        fprintf(stderr, "snapshot: %s\n", err);
        return GS_SNAP_NONE;
    }
    gs_budget_reset(gs);
    lua_getglobal(L, "gc_snap_take");
    if (lua_pcall(L, 0, 1, 0) != 0) {
        fprintf(stderr, "snapshot: %s\n", lua_tostring(L, -1) ? lua_tostring(L, -1) : "?");
        lua_pop(L, 1);
        return GS_SNAP_NONE;
    }
    return luaL_ref(L, LUA_REGISTRYINDEX);
}

int gs_snap_restore(GsScript *gs, int snap)
{
    lua_State *L = gs_lua(gs);
    if (snap == GS_SNAP_NONE || ensure(L, NULL, 0) != 0)
        return -1;
    gs_budget_reset(gs);
    lua_getglobal(L, "gc_snap_restore");
    lua_rawgeti(L, LUA_REGISTRYINDEX, snap);
    if (lua_pcall(L, 1, 0, 0) != 0) {
        fprintf(stderr, "snapshot restore: %s\n", lua_tostring(L, -1) ? lua_tostring(L, -1) : "?");
        lua_pop(L, 1);
        return -1;
    }
    return 0;
}

void gs_snap_free(GsScript *gs, int snap)
{
    if (snap != GS_SNAP_NONE)
        luaL_unref(gs_lua(gs), LUA_REGISTRYINDEX, snap);
}

long gs_lua_save(GsScript *gs, char *buf, size_t cap, int *lossy, char *first, size_t fcap)
{
    return gs_lua_save_list(gs, NULL, 0, buf, cap, lossy, first, fcap);
}

long gs_lua_save_list(GsScript *gs, const char *const *globals, int n, char *buf, size_t cap, int *lossy, char *first,
                      size_t fcap)
{
    lua_State *L = gs_lua(gs);
    char err[160];
    if (cap)
        buf[0] = '\0';
    if (ensure(L, err, sizeof err) != 0)
        return -1;
    gs_budget_reset(gs);
    lua_getglobal(L, "gc_lua_save");
    if (globals) {
        lua_createtable(L, n, 0);
        for (int i = 0; i < n; i++) {
            lua_pushstring(L, globals[i]);
            lua_rawseti(L, -2, i + 1);
        }
    } else
        lua_pushnil(L);
    if (lua_pcall(L, 1, 3, 0) != 0) {
        fprintf(stderr, "lua save: %s\n", lua_tostring(L, -1) ? lua_tostring(L, -1) : "?");
        lua_pop(L, 1);
        return -1;
    }
    size_t len = 0;
    const char *s = lua_tolstring(L, -3, &len);
    if (s && cap) {
        size_t n = len < cap - 1 ? len : cap - 1;
        memcpy(buf, s, n);
        buf[n] = '\0';
    }
    if (lossy)
        *lossy = (int)lua_tointeger(L, -2);
    if (first && fcap)
        snprintf(first, fcap, "%s", lua_tostring(L, -1) ? lua_tostring(L, -1) : "");
    lua_pop(L, 3);
    return (long)len;
}

int gs_lua_load(GsScript *gs, const char *text, size_t len, char *err, size_t cap)
{
    lua_State *L = gs_lua(gs);
    gs_budget_reset(gs);
    if (luaL_loadbuffer(L, text, len, "=session") != 0 || lua_pcall(L, 0, 0, 0) != 0) {
        snprintf(err, cap, "%s", lua_tostring(L, -1) ? lua_tostring(L, -1) : "?");
        lua_pop(L, 1);
        return -1;
    }
    return 0;
}
