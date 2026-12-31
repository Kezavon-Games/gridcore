/* G4 step 5: the G3 replay with the rows of mech
 * attacks and queued attacks from our script layer, not from the log.
 *
 * Same scripts and checks as test_core_replay (tests/core/replay_run.h). For
 * each 'in attack ID SKILL N X2 Y2 W1 W2' and 'in exec ID SKILL N X2 Y2'
 * input, the weapon's GetSkillEffect runs on the core's own state (Pawn = the
 * attacker, p1 = its tile in the core state); its effect rows (attack) or
 * q_effect rows (exec) replace the logged rows. The weapon: as
 * test_script_weapons. When the script layer cannot give the rows (a method
 * without a measurement, two equipped weapons with the same code, an input
 * line without the target), the logged rows stay, and the reason is counted.
 *
 * 'in effect N' with an 'env' line (recorder v34): the environment's
 * ApplyEffect runs from its logged fields (gc_env_rows); its rows replace the
 * logged rows. Without an env line (a mission script's AddEffect) the logged
 * rows stay.
 *
 * 'in plan' (recorder v34, v35 for the BlockSpawn calls): the environment's
 * Plan runs from its logged fields (gc_env_plan); its random choices are
 * searched. Equal: its BlockSpawn calls, result and fields after Plan are the
 * logged ones for some choices.
 *
 * Usage: test_script_replay --game DIR [--api FILE] [--resync] SCRIPT...
 */
#include <ctype.h>

#include "../core/replay_run.h"
#include "gs_play.h"
#include "gs_fresh.h"
#include "gs_engine.h"
#include "gs_internal.h"
#include "gs_script.h"
#include "lauxlib.h"

static GsScript *g_gs;

/* The rows of a weapon as a flat list, 16 numbers per row: x, y, the 8 FX
 * fields, then movement (1 or 0), MoveStart x, y, MoveEnd x, y, iCrack. */
static const char ROWS[] =
    "local F = { 'iDamage', 'iPush', 'iFire', 'iSmoke', 'iAcid', 'iFrozen', 'iShield', 'iTerrain' }\n"
    /* recorder v62: a second target (x3 >= 0): the weapon's GetFinalEffect */
    "function gc_fx(w, x1, y1, x2, y2, x3, y3)\n"
    "  if x3 and x3 >= 0 and w.GetFinalEffect then return w:GetFinalEffect(Point(x1, y1), Point(x2, y2), Point(x3, y3)) end\n"
    "  return w:GetSkillEffect(Point(x1, y1), Point(x2, y2))\n"
    "end\n"
    "function gc_rows(name, w1, w2, x1, y1, x2, y2, queued, ran, x3, y3)\n"
    "  local s = rawget(_G, name)\n"
    "  if type(s) ~= 'table' then error('weapon ' .. name .. ' not loaded') end\n"
    "  local r = ran and rawget(_G, ran)\n" /* recorder v28: the table that ran */
    "  if type(r) == 'table' and r.GetSkillEffect == s.GetSkillEffect then\n"
    "    local fx = gc_fx(r, x1, y1, x2, y2, x3, y3)\n"
    "    return gc_list_rows(queued and fx.q_effect or fx.effect)\n"
    "  end\n"
    "  local ws = {}\n"
    "  for _, n in ipairs({ w1, w2 }) do\n"
    "    local t = rawget(_G, n)\n"
    "    if type(t) == 'table' and t.GetSkillEffect == s.GetSkillEffect then ws[#ws + 1] = t end\n"
    "  end\n"
    "  if #ws == 0 then\n"
    "    local tt = rawget(_G, Pawn:GetType())\n"
    "    for _, n in ipairs(type(tt) == 'table' and type(tt.SkillList) == 'table' and tt.SkillList or {}) do\n"
    "      local t = rawget(_G, n)\n"
    "      if type(t) == 'table' and t.GetSkillEffect == s.GetSkillEffect then ws[#ws + 1] = t end\n"
    "    end\n"
    "  end\n"
    "  if #ws > 1 then error('two weapons share the code (ambiguous)') end\n"
    "  local w = ws[1] or s\n"
    "  local fx = gc_fx(w, x1, y1, x2, y2, x3, y3)\n"
    "  return gc_list_rows(queued and fx.q_effect or fx.effect)\n"
    "end\n"
    "function gc_list_rows(list)\n"
    "  local out = {}\n"
    "  gc_row_scripts_last = {}\n" /* each row's sScript (gs_row_scripts after the input) */
    "  gc_row_now_last = {}\n" /* D21: each row's GcDamage.now, as gc_effect_rows (gs_play.c) */
    "  local now, soon = false, rawget(_G, 'gc_rows_soon') and gc_rows_soon(list) or {}\n"
    "  for i = 1, list:size() do\n"
    "    local d = list:index(i)\n"
    "    gc_row_scripts_last[i] = type(d.sScript) == 'string' and d.sScript or ''\n"
    "    gc_row_now_last[i] = (now and 1 or 0) + 2 * (soon[i] or 0)\n"
    "    local mok, mv = pcall(function() return d:IsMovement() end)\n"
    "    now = (type(d.fDelay) ~= 'number' or d.fDelay == 0) and not (mok and mv)\n"
    "    out[#out + 1] = d.loc and d.loc.x or -1\n"
    "    out[#out + 1] = d.loc and d.loc.y or -1\n"
    "    for _, f in ipairs(F) do\n"
    "      local v = d[f]\n"
    "      out[#out + 1] = type(v) == 'number' and v or (v == true and 1 or 0)\n"
    "    end\n"
    "    local ok, mv = pcall(function() return d:IsMovement() end)\n"
    "    if ok and mv then\n"
    "      local a, b = d:MoveStart(), d:MoveEnd()\n"
    "      out[#out + 1], out[#out + 2], out[#out + 3], out[#out + 4], out[#out + 5] = 1, a.x, a.y, b.x, b.y\n"
    "    else\n"
    "      out[#out + 1], out[#out + 2], out[#out + 3], out[#out + 4], out[#out + 5] = 0, 0, 0, 0, 0\n"
    "    end\n"
    "    out[#out + 1] = type(d.iCrack) == 'number' and d.iCrack or 0\n"
    "  end\n"
    "  return out\n"
    "end\n"
    /* G4 step 6: the environment's ApplyEffect from its logged fields (recorder
     * v34). Board:AddEffect calls are collected (a proxy of Board); the K-th
     * gives the rows. Board:BlockSpawn calls are collected too (x, y, kind; the
     * engine keeps them outside the state) and compared with the logged calls. random_removal takes the logged attack tile (px, py) when
     * the list has it, else the first entry; then the row order is the game's
     * random order (second result true: compare the rows as a set). */
    "function gc_env_rows(class, k, px, py, text)\n"
    "  local base = rawget(_G, class)\n"
    "  if type(base) ~= 'table' then error('environment ' .. class .. ' not loaded') end\n"
    "  local fields = assert(loadstring('return ' .. text))()\n"
    "  local env = base:new(fields)\n"
    "  local real, rr, calls, unordered, blocks = Board, random_removal, {}, false, {}\n"
    "  Board = setmetatable({ AddEffect = function(_, fx) calls[#calls + 1] = fx end,\n"
    "      BlockSpawn = function(_, p, kind)\n"
    "        blocks[#blocks + 1], blocks[#blocks + 2], blocks[#blocks + 3] = p.x, p.y, kind end },\n"
    "    { __index = function(_, name) local f = real[name]\n"
    "        return function(_, ...) return f(real, ...) end end })\n"
    "  random_removal = function(list)\n"
    "    for i, p in ipairs(list) do\n"
    "      if p.x == px and p.y == py then return table.remove(list, i) end\n"
    "    end\n"
    "    unordered = true\n"
    "    return table.remove(list, 1)\n"
    "  end\n"
    "  local ok, err = pcall(env.ApplyEffect, env)\n"
    "  Board, random_removal = real, rr\n"
    "  if not ok then error(err, 0) end\n"
    "  if not calls[k] then error('the environment made fewer AddEffect calls than the game') end\n"
    "  return gc_list_rows(calls[k].effect), unordered, blocks\n"
    "end\n";

/* The environment's Plan from its logged fields. Its random choices
 * (random_removal, random_element, random_bool, random_int) are inputs:
 * a search tries them (first the choices with tiles of the logged
 * BlockSpawn calls, then with points of the logged fields after Plan), until the BlockSpawn calls, the result and the fields after
 * Plan (in the recorder's form: own fields, depth 3) equal the logged ones.
 * Returns the number of runs, or an error with the reason. */
static const char PLAN[] =
    "function gc_xy(v)\n"
    "  local t = type(v)\n"
    "  if t == 'userdata' or t == 'table' then\n"
    "    local ok, x, y = pcall(function() return v.x, v.y end)\n"
    "    if ok and type(x) == 'number' and type(y) == 'number' then return x, y end\n"
    "  end\n"
    "  if t == 'table' and #v == 2 and type(v[1]) == 'number' and type(v[2]) == 'number' and next(v, 2) == nil then\n"
    "    return v[1], v[2]\n"
    "  end\n"
    "end\n"
    "function gc_canon(v, depth)\n"
    "  local t = type(v)\n"
    "  if t == 'number' or t == 'boolean' then return tostring(v) end\n"
    "  if t == 'string' then return #v <= 60 and v or ('<string ' .. #v .. '>') end\n"
    "  local x, y = gc_xy(v)\n"
    "  if x then return 'P(' .. x .. ',' .. y .. ')' end\n"
    "  if t == 'table' and depth > 0 then\n"
    "    local keys = {}\n"
    "    for k, e in pairs(v) do\n"
    "      if type(e) ~= 'function' and (type(k) == 'string' or type(k) == 'number') then keys[#keys + 1] = k end\n"
    "    end\n"
    "    table.sort(keys, function(a, b) return tostring(a) < tostring(b) end)\n"
    "    local out = {}\n"
    "    for _, k in ipairs(keys) do out[#out + 1] = tostring(k) .. '=' .. gc_canon(v[k], depth - 1) end\n"
    "    return '{' .. table.concat(out, ',') .. '}'\n"
    "  end\n"
    "  if t == 'table' then return '<table>' end\n"
    "  return '<' .. t .. '>'\n"
    "end\n"
    "function gc_points(v, set, depth)\n"
    "  local x, y = gc_xy(v)\n"
    "  if x then set[x .. ',' .. y] = true return end\n"
    "  if type(v) == 'table' and depth > 0 then for _, e in pairs(v) do gc_points(e, set, depth - 1) end end\n"
    "end\n";
static const char PLAN2[] =
    /* G4 step 7: the mission-end effect. MissionEnd runs on the mission made
     * again from its logged fields (recorder v37); Board:GetEnemyCount gives
     * the logged count (its rule is not measured); random_element (the closing
     * text) takes the first entry. The first AddEffect call gives the rows. */
    "function gc_mission_rows(class, enemies, text)\n"
    "  local base = rawget(_G, class)\n"
    "  if type(base) ~= 'table' then error('mission ' .. class .. ' not loaded') end\n"
    "  local m = base:new(assert(loadstring('return ' .. text))())\n"
    "  local real, re, calls = Board, random_element, {}\n"
    "  Board = setmetatable({ AddEffect = function(_, fx) calls[#calls + 1] = fx end,\n"
    "      GetEnemyCount = function() return enemies end },\n"
    "    { __index = function(_, name) local f = real[name]\n"
    "        return function(_, ...) return f(real, ...) end end })\n"
    "  random_element = function(list) return list[1] end\n"
    "  local ok, err = pcall(m.MissionEnd, m)\n"
    "  Board, random_element = real, re\n"
    "  if not ok then error(err, 0) end\n"
    "  if not calls[1] then error('MissionEnd made no AddEffect call') end\n"
    "  return gc_list_rows(calls[1].effect)\n"
    "end\n"
    "function gc_env_plan(class, before, after, result, blocks)\n"
    "  local base = rawget(_G, class)\n"
    "  if type(base) ~= 'table' then error('environment ' .. class .. ' not loaded') end\n"
    "  local want = gc_canon(assert(loadstring('return ' .. after))(), 3)\n"
    "  local wanted, spawned = {}, {}\n"
    "  gc_points(assert(loadstring('return ' .. after))(), wanted, 4)\n"
    "  for x, y in (blocks or ''):gmatch('(%-?%d+) (%-?%d+) %-?%d+') do spawned[x .. ',' .. y] = true end\n"
    "  local real, rr, re, rb, ri = Board, random_removal, random_element, random_bool, random_int\n"
    "  local path, pos, first = {}, 0, nil\n"
    "  local function pick(list, n)\n"
    "    pos = pos + 1\n"
    /* a Plan that retries a random choice until it fits never ends when the
       search's choice cannot fit (Env_Final, mission 0601_085: 13.9 GB) */
    "    if pos > 20000 then error('more than 20000 random calls in one Plan run', 0) end\n"
    "    local s = path[pos]\n"
    "    if not s or s.n ~= n then\n"
    "      local tiers = { {}, {}, {} }\n"
    "      for i = 1, n do\n"
    "        local set, tier = {}, 3\n"
    "        if list then gc_points(list[i], set, 2) end\n"
    "        for key in pairs(set) do\n"
    "          if spawned[key] then tier = 1 elseif wanted[key] and tier > 2 then tier = 2 end\n"
    "        end\n"
    "        local t = tiers[tier]\n"
    "        t[#t + 1] = i\n"
    "      end\n"
    "      local first = tiers[1]\n"
    "      for _, i in ipairs(tiers[2]) do first[#first + 1] = i end\n"
    "      for _, i in ipairs(tiers[3]) do first[#first + 1] = i end\n"
    "      s = { n = n, order = first, at = 1 }\n"
    "      path[pos] = s\n"
    "      for j = pos + 1, #path do path[j] = nil end\n"
    "    end\n"
    "    return s.order[s.at]\n"
    "  end\n"
    "  random_removal = function(list) if #list == 0 then return nil end return table.remove(list, pick(list, #list)) end\n"
    "  random_element = function(list) if #list == 0 then return nil end return list[pick(list, #list)] end\n"
    "  random_bool = function() return pick(nil, 2) == 2 end\n"
    "  random_int = function(n) return pick(nil, math.max(n, 1)) - 1 end\n"
    "  local runs, err = 0, nil\n"
    "  while runs < 400 do\n"
    "    runs, pos = runs + 1, 0\n"
    "    local fields = assert(loadstring('return ' .. before))()\n"
    "    local env = base:new(fields)\n"
    "    local calls = {}\n"
    "    Board = setmetatable({ AddEffect = function() error('AddEffect in Plan') end,\n"
    "        BlockSpawn = function(_, p, kind) calls[#calls + 1] = p.x .. ' ' .. p.y .. ' ' .. kind end },\n"
    "      { __index = function(_, name) local f = real[name]\n"
    "          return function(_, ...) return f(real, ...) end end })\n"
    "    local ok, r = pcall(env.Plan, env)\n"
    "    Board = real\n"
    "    if not ok then err = r break end\n"
    "    if gc_canon(r, 1) == result and (blocks == nil or table.concat(calls, ';') == blocks) and gc_canon(env, 3) == want then\n"
    "      err = nil break\n"
    "    end\n"
    "    first = first or (gc_canon(r, 1) .. ' ' .. gc_canon(env, 3) .. ' blocks ' .. table.concat(calls, ';'))\n"
    "    err = 'no random choices give the logged plan'\n"
    "    while #path > 0 and path[#path].at >= path[#path].n do path[#path] = nil end\n"
    "    if #path == 0 then break end\n"
    "    path[#path].at = path[#path].at + 1\n"
    "  end\n"
    "  Board, random_removal, random_element, random_bool, random_int = real, rr, re, rb, ri\n"
    "  if err and first then gc_plan_first = first .. ' (' .. runs .. ' runs)' end\n"
    "  if err then error(err, 0) end\n"
    "  return runs\n"
    "end\n";

static const char GOALS[] =
    /* M1: the end objectives through the engine's gc_mission_goals, with the
       mission as the live one and the same stand-in Board as gc_mission_rows */
    "function gc_mission_goal_list(class, enemies, text)\n"
    "  local base = rawget(_G, class)\n"
    "  if type(base) ~= 'table' then error('mission ' .. class .. ' not loaded') end\n"
    "  local m = base:new(assert(loadstring('return ' .. text))())\n"
    "  gc_point_fields(m)\n"
    "  local real, re, live = Board, random_element, gc_live_mission\n"
    "  Board = setmetatable({ AddEffect = function() end, GetEnemyCount = function() return enemies end },\n"
    "    { __index = function(_, name) local f = real[name]\n"
    "        return function(_, ...) return f(real, ...) end end })\n"
    "  random_element = function(list) return list[1] end\n"
    "  gc_live_mission = m\n"
    "  local ok, goals, e = pcall(gc_mission_goals)\n"
    "  Board, random_element, gc_live_mission = real, re, live\n"
    "  if not ok then error(goals, 0) end\n"
    "  if e then error('MissionEnd: ' .. e, 0) end\n"
    "  return goals\n"
    "end\n";

static const char HOOK_SPAWNER[] = /* for gc_hook_rows (below) */
    "function gc_hook_spawner(m, sector, diff, game)\n"
    "  if type(rawget(m, 'Spawner')) ~= 'table' then return end\n"
    "  if sector < 0 then\n" /* no v42 line: an error only when the hook uses the spawner */
    "    local function stop() error('Mission:CreateSpawner needs Game:GetSector (recorder v42)', 0) end\n"
    "    m.Spawner = setmetatable({}, { __index = stop, __newindex = stop })\n"
    "    return\n"
    "  end\n"
    "  local class\n"
    "  for i = 1, 20 do\n"
    "    local name, v = debug.getupvalue(LoadGame, i)\n"
    "    if name == nil then break end\n"
    "    if name == 'GameObject' then class = v end\n"
    "  end\n"
    "  if not class then error('GameObject not found (LoadGame upvalue)', 0) end\n"
    "  GAME = class:new(assert(loadstring('return ' .. game))())\n"
    "  m:CreateSpawner(m.Spawner)\n"
    "end\n"
    /* Game:GetSector and GetDifficulty give the logged values (v42); the old
     * globals come back with gc_hook_leave. PrepareVoiceEvent does nothing
     * here: a voice pop-up adds no rows, and its engine constructor
     * VoiceEvent is not measured (Mission_Factory UpdateSpawning, log 0119). */
    "function gc_hook_enter(sector, diff)\n"
    "  local saved = { PAWN_FACTORY = rawget(_G, 'PAWN_FACTORY'), GAME = rawget(_G, 'GAME'), Game = Game,\n"
    "                  GetDifficulty = GetDifficulty, PrepareVoiceEvent = rawget(_G, 'PrepareVoiceEvent') }\n"
    "  if sector >= 0 then\n"
    "    local real = Game\n"
    "    Game = setmetatable({ GetSector = function() return sector end },\n"
    "      { __index = function(_, name) local f = real[name]\n"
    "          return function(_, ...) return f(real, ...) end end })\n"
    "    GetDifficulty = function() return diff end\n"
    "  end\n"
    "  PAWN_FACTORY = { CreatePawn = function(_, name) return name end }\n"
    "  PrepareVoiceEvent = function() end\n"
    "  return saved\n"
    "end\n"
    "function gc_hook_leave(saved)\n"
    "  PAWN_FACTORY, GAME, Game, GetDifficulty = saved.PAWN_FACTORY, saved.GAME, saved.Game, saved.GetDifficulty\n"
    "  PrepareVoiceEvent = saved.PrepareVoiceEvent\n"
    "end\n";

static const char HOOK[] =
    /* G4 step 7: the first AddEffect of a mission hook (recorder v40). The
     * hook runs on the mission made again from its fields before the call;
     * Board:GetEnemyCount gives the logged count. The random choices are
     * searched depth first until the rows equal the logged rows ('want': 16
     * numbers a row, ';' after each). random_int(n) tries first the entries of
     * the newest PointList of size n whose tile is in the logged rows (in
     * their order): Mission:FlyingSpawns picks zone:index(random_int(size) + 1).
     * Board:SpawnPawn(pawn) without a location: the engine picks the tile (no
     * Lua path); the runner marks the logged spawn tiles ('spawnmarks') before
     * the hook, and the call count must equal their count ('marks', -1: no
     * line). PROVISIONAL: all marks are set before the hook runs; the hooks
     * seen so far spawn their Vek first. PAWN_FACTORY:CreatePawn (engine,
     * unknown) gives the type name here: only Board:SpawnPawn reads it.
     * A Spawner field is a plain table in the log: it is made again with
     * Mission:CreateSpawner, as the game does when it loads a save; its class
     * comes from the logged sector and difficulty ('hooksector', v42). GAME
     * is made from the logged fields Island and Enemies with the game's class
     * GameObject (local in its script: the upvalue of LoadGame, which makes
     * GAME the same way when it loads a save). */
    "function gc_hook_rows(hook, class, enemies, text, want, marks, sector, diff, game)\n"
    "  local base = rawget(_G, class)\n"
    "  if type(base) ~= 'table' then error('mission ' .. class .. ' not loaded') end\n"
    "  if type(base[hook]) ~= 'function' then error(class .. ' has no ' .. hook) end\n"
    "  local wanted, i = {}, 0\n"
    "  for x, y in want:gmatch('(%-?%d+) (%-?%d+)[^;]*;') do\n"
    "    i = i + 1\n"
    "    if not wanted[x .. ',' .. y] then wanted[x .. ',' .. y] = i end\n"
    "  end\n"
    "  local real, ri, rb, re, rr, rpl = Board, random_int, random_bool, random_element, random_removal, PointList\n"
    "  local saved = gc_hook_enter(sector, diff)\n"
    "  local path, pos, lists = {}, 0, {}\n"
    "  local function pick(n, list)\n"
    "    pos = pos + 1\n"
    "    local s = path[pos]\n"
    "    if not s or s.n ~= n then\n"
    "      local ranked = {}\n"
    "      for j = 1, n do\n"
    "        local p = list and list:index(j)\n"
    "        ranked[j] = { j, p and wanted[p.x .. ',' .. p.y] or math.huge }\n"
    "      end\n"
    "      table.sort(ranked, function(a, b) if a[2] ~= b[2] then return a[2] < b[2] end return a[1] < b[1] end)\n"
    "      local order = {}\n"
    "      for j, e in ipairs(ranked) do order[j] = e[1] end\n"
    "      s = { n = n, order = order, at = 1 }\n"
    "      path[pos] = s\n"
    "      for j = pos + 1, #path do path[j] = nil end\n"
    "    end\n"
    "    return s.order[s.at]\n"
    "  end\n"
    "  random_int = function(n)\n"
    "    n = math.max(n, 1)\n"
    "    local list\n"
    "    for j = #lists, 1, -1 do if lists[j]:size() == n then list = lists[j] break end end\n"
    "    return pick(n, list) - 1\n"
    "  end\n"
    "  random_bool = function() return pick(2) == 2 end\n"
    "  random_element = function(l) if #l == 0 then return nil end return l[pick(#l)] end\n"
    "  random_removal = function(l) if #l == 0 then return nil end return table.remove(l, pick(#l)) end\n"
    "  PointList = function(...) local l = rpl(...) lists[#lists + 1] = l return l end\n"
    "  local runs, err, got, first = 0, nil, nil, nil\n"
    "  while runs < 2000 do\n"
    "    runs, pos, lists = runs + 1, 0, {}\n"
    "    local m = base:new(assert(loadstring('return ' .. text))())\n"
    "    gc_hook_spawner(m, sector, diff, game)\n"
    "    local calls, spawned = {}, 0\n"
    "    Board = setmetatable({ AddEffect = function(_, fx) calls[#calls + 1] = fx end,\n"
    "        GetEnemyCount = function() return enemies end,\n"
    "        SpawnPawn = function(_, pawn, loc)\n"
    "          if loc ~= nil or marks < 0 then return real:SpawnPawn(pawn, loc) end\n"
    "          spawned = spawned + 1\n"
    "          if spawned > marks then error('Board:SpawnPawn without a location: more calls than logged spawn marks', 0) end\n"
    "        end },\n"
    "      { __index = function(_, name) local f = real[name]\n"
    "          return function(_, ...) return f(real, ...) end end })\n"
    "    local ok, r = pcall(m[hook], m)\n"
    "    Board = real\n"
    "    if ok and marks >= 0 and spawned ~= marks then\n"
    "      ok, r = false, 'Board:SpawnPawn without a location: ' .. spawned .. ' calls, ' .. marks .. ' logged spawn marks'\n"
    "    end\n"
    "    if not calls[1] then err = ok and (hook .. ' made no AddEffect call') or r break end\n"
    "    local rows = gc_list_rows(calls[1].effect)\n"
    "    local parts = {}\n"
    "    for j = 1, #rows, 16 do parts[#parts + 1] = table.concat(rows, ' ', j, j + 15) .. ';' end\n"
    "    local text_rows = table.concat(parts)\n"
    "    got = got or rows\n"
    "    if text_rows == want then got, err = rows, nil break end\n"
    "    first = first or text_rows\n"
    "    err = 'no random choices give the logged rows'\n"
    "    while #path > 0 and path[#path].at >= path[#path].n do path[#path] = nil end\n"
    "    if #path == 0 then break end\n"
    "    path[#path].at = path[#path].at + 1\n"
    "  end\n"
    "  Board, random_int, random_bool, random_element, random_removal, PointList = real, ri, rb, re, rr, rpl\n"
    "  gc_hook_leave(saved)\n"
    "  if err and first then gc_hook_first = first:sub(1, 120) .. ' (' .. runs .. ' runs)' end\n"
    "  if err and not got then error(err, 0) end\n"
    "  return got, runs, err\n"
    "end\n";

static int g_script, g_same, g_other;

#define REASONS 64
typedef struct {
    char text[120];
    int n;
} Reason;
static Reason g_r[REASONS];
static int g_nr;

/* Count a fallback under its message without the "chunk:line: " prefix. */
/* The message without its "chunk:line: " prefix. */
static const char *strip_where(const char *e)
{
    for (const char *p = e; *p; p++) {
        if (*p != ':' || !isdigit((unsigned char)p[1]))
            continue;
        const char *q = p + 1;
        while (isdigit((unsigned char)*q))
            q++;
        if (q[0] == ':' && q[1] == ' ')
            return q + 2;
    }
    return e;
}

static void fallback(const char *e)
{
    const char *s = strip_where(e);
    char t[120];
    snprintf(t, sizeof t, "%s", s);
    char *tile = strstr(t, ": tile (");
    if (tile)
        snprintf(tile, sizeof t - (size_t)(tile - t), ": a tile outside the board");
    for (int i = 0; i < g_nr; i++)
        if (strcmp(g_r[i].text, t) == 0) {
            g_r[i].n++;
            return;
        }
    if (g_nr < REASONS) {
        snprintf(g_r[g_nr].text, sizeof g_r[g_nr].text, "%s", t);
        g_r[g_nr++].n = 1;
    }
}

static int row_cmp(const void *a, const void *b)
{
    return memcmp(a, b, sizeof(GcDamage));
}

/* Read the rows table at the top of the stack (16 numbers a row) into rows; pops it.
 * Returns the row count, or -1. */
static int take_rows(lua_State *L, GcDamage *rows)
{
    int len = (int)lua_objlen(L, -1);
    if (len % 16 != 0 || len / 16 > 256) {
        lua_pop(L, 1);
        return -1;
    }
    int v[16];
    for (int r = 0; r < len / 16; r++) {
        for (int k = 0; k < 16; k++) {
            lua_rawgeti(L, -1, r * 16 + k + 1);
            v[k] = (int)lua_tointeger(L, -1);
            lua_pop(L, 1);
        }
        GcDamage d = { (int8_t)v[0], (int8_t)v[1], (int16_t)v[2], (int8_t)v[3], (int8_t)v[4],
                       (int8_t)v[5], (int8_t)v[6], (int8_t)v[7], (int8_t)v[8], (int16_t)v[9],
                       (int8_t)v[10], { (int8_t)v[11], (int8_t)v[12] }, { (int8_t)v[13], (int8_t)v[14] }, 0, 0, (int8_t)v[15] };
        memset(&rows[r], 0, sizeof rows[r]); /* padding: rows are compared with memcmp */
        rows[r] = d;
    }
    lua_pop(L, 1);
    return len / 16;
}

static int g_env, g_env_same, g_env_other, g_block_same, g_block_other;

static int g_goal, g_goal_same, g_goal_other, g_goal_err;

/* M1: the mission-end objectives against the logged ones ('goal' lines). */
static void mission_goals(GcState *st, const char *cls, int enemies, const char *fields)
{
    if (!g_ngoals)
        return;
    lua_State *L = gs_lua(g_gs);
    gs_set_state(g_gs, st);
    lua_getglobal(L, "gc_mission_goal_list");
    lua_pushstring(L, cls);
    lua_pushinteger(L, enemies);
    lua_pushstring(L, fields);
    g_goal++;
    if (lua_pcall(L, 3, 1, 0) != 0) {
        const char *e = lua_tostring(L, -1);
        fprintf(stderr, "goals %s: %s\n", cls, e ? strip_where(e) : "?");
        g_goal_err++;
        lua_pop(L, 1);
        gs_set_state(g_gs, NULL);
        return;
    }
    int n = (int)lua_objlen(L, -1), same = n == g_ngoals;
    char ours[256] = "", logged[256] = "";
    for (int i = 1; i <= n; i++) {
        lua_rawgeti(L, -1, i);
        lua_rawgeti(L, -1, 1);
        lua_rawgeti(L, -2, 2);
        lua_rawgeti(L, -3, 3);
        const char *t = lua_tostring(L, -3);
        int rep = (int)lua_tointeger(L, -2), pot = (int)lua_tointeger(L, -1);
        size_t o = strlen(ours);
        snprintf(ours + o, sizeof ours - o, " %s %d/%d", t ? t : "?", rep, pot);
        if (i <= g_ngoals)
            same &= t && strcmp(t, g_goals[i - 1].text) == 0 && rep == g_goals[i - 1].rep && pot == g_goals[i - 1].potential;
        lua_pop(L, 4);
    }
    lua_pop(L, 1);
    gs_set_state(g_gs, NULL);
    if (same) {
        g_goal_same++;
        return;
    }
    g_goal_other++;
    for (int i = 0; i < g_ngoals; i++) {
        size_t o = strlen(logged);
        snprintf(logged + o, sizeof logged - o, " %s %d/%d", g_goals[i].text, g_goals[i].rep, g_goals[i].potential);
    }
    fprintf(stderr, "goals differ: %s: ours%s; logged%s\n", cls, ours, logged);
}

static int g_mend, g_mend_same, g_mend_other;

/* 'in effect N' with an 'mfields' line (recorder v37): the mission-end rows. */
static void mission_end_rows(GcState *st, Input *in)
{
    char cls[64];
    int enemies, used = 0;
    if (sscanf(in->mfields, "%63s %d %n", cls, &enemies, &used) != 2 || !used) {
        fallback("mfields line not read");
        return;
    }
    mission_goals(st, cls, enemies, in->mfields + used);
    lua_State *L = gs_lua(g_gs);
    gs_set_state(g_gs, st);
    lua_getglobal(L, "gc_mission_rows");
    lua_pushstring(L, cls);
    lua_pushinteger(L, enemies);
    lua_pushstring(L, in->mfields + used);
    if (lua_pcall(L, 3, 1, 0) != 0) {
        const char *e = lua_tostring(L, -1);
        char why[200];
        snprintf(why, sizeof why, "MissionEnd %s: %s", cls, e ? strip_where(e) : "?");
        fallback(why);
        lua_pop(L, 1);
        gs_set_state(g_gs, NULL);
        return;
    }
    static GcDamage rows[256];
    int n = take_rows(L, rows);
    gs_set_state(g_gs, NULL);
    if (n < 0) {
        fallback("more than 256 rows");
        return;
    }
    g_mend++;
    if (n == in->nrows && memcmp(rows, in->rows, sizeof rows[0] * (size_t)n) == 0) {
        g_mend_same++;
    } else {
        g_mend_other++;
        int k = 0;
        while (k < n && k < in->nrows && memcmp(&rows[k], &in->rows[k], sizeof rows[0]) == 0)
            k++;
        fprintf(stderr, "mission-end rows differ: %s: %d rows, logged %d; first difference at row %d: %d %d %d %d, "
                        "logged %d %d %d %d\n",
                cls, n, in->nrows, k, k < n ? rows[k].x : 0, k < n ? rows[k].y : 0, k < n ? rows[k].damage : 0,
                k < n ? rows[k].push : 0, k < in->nrows ? in->rows[k].x : 0, k < in->nrows ? in->rows[k].y : 0,
                k < in->nrows ? in->rows[k].damage : 0, k < in->nrows ? in->rows[k].push : 0);
    }
    memcpy(in->rows, rows, sizeof rows[0] * (size_t)n);
    in->nrows = n;
}

static int g_hook, g_hook_same, g_hook_other;

/* 'in effect N' with an 'mhook' line (recorder v40): the rows of a mission
 * hook's first AddEffect. The hook runs on a copy of the state (it may call
 * Board methods that change it). */
static void hook_rows(GcState *st, Input *in)
{
    char hook[32], cls[64];
    int enemies, used = 0;
    if (sscanf(in->mhook, "%31s %63s %d %n", hook, cls, &enemies, &used) != 3 || !used) {
        fallback("mhook line not read");
        return;
    }
    static char want[256 * 16 * 8];
    size_t w = 0;
    for (int r = 0; r < in->nrows; r++) {
        const GcDamage *d = &in->rows[r];
        w += (size_t)snprintf(want + w, sizeof want - w, "%d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d;", d->x, d->y,
                              d->damage, d->push, d->fire, d->smoke, d->acid, d->frozen, d->shield, d->terrain,
                              d->moves, d->from.x, d->from.y, d->to.x, d->to.y, d->crack);
    }
    static GcState copy;
    copy = *st;
    for (int i = 0; i < in->nmarks; i++) {
        GcTile *t = gc_tile(&copy, in->marks[i]);
        if (t)
            t->flags |= GC_TILE_SPAWNING;
    }
    lua_State *L = gs_lua(g_gs);
    gs_set_state(g_gs, &copy);
    gs_set_targeted(g_gs, in->ntargeted >= 0 ? in->targeted : NULL, in->ntargeted);
    lua_getglobal(L, "gc_hook_rows");
    lua_pushstring(L, hook);
    lua_pushstring(L, cls);
    lua_pushinteger(L, enemies);
    lua_pushstring(L, in->mhook + used);
    lua_pushstring(L, want);
    lua_pushinteger(L, in->nmarks);
    lua_pushinteger(L, in->sector);
    lua_pushinteger(L, in->difficulty);
    lua_pushstring(L, in->sector >= 0 ? in->game : "{}");
    if (lua_pcall(L, 9, 3, 0) != 0) {
        const char *e = lua_tostring(L, -1);
        char why[200];
        snprintf(why, sizeof why, "%s %s: %s", cls, hook, e ? strip_where(e) : "?");
        fallback(why);
        lua_pop(L, 1);
        gs_set_state(g_gs, NULL);
        gs_set_targeted(g_gs, NULL, 0);
        return;
    }
    gs_set_targeted(g_gs, NULL, 0);
    int found = lua_isnil(L, -1);
    lua_pop(L, 2); /* the error text and the run count */
    static GcDamage rows[256];
    int n = take_rows(L, rows);
    gs_set_state(g_gs, NULL);
    if (n < 0) {
        fallback("more than 256 rows");
        return;
    }
    g_hook++;
    if (found && n == in->nrows && memcmp(rows, in->rows, sizeof rows[0] * (size_t)n) == 0) {
        g_hook_same++;
    } else {
        g_hook_other++;
        lua_getglobal(L, "gc_hook_first");
        fprintf(stderr, "hook rows differ: %s %s: logged %d rows; first run: %s\n", cls, hook, in->nrows,
                lua_tostring(L, -1) ? lua_tostring(L, -1) : "?");
        lua_pop(L, 1);
    }
    memcpy(in->rows, rows, sizeof rows[0] * (size_t)n);
    in->nrows = n;
}

/* 'in effect N' with an 'env' line (recorder v34): the environment's rows. */
static void env_rows(GcState *st, Input *in)
{
    if (!in->env[0] && in->mhook[0]) {
        hook_rows(st, in);
        return;
    }
    if (!in->env[0] && in->mfields[0]) {
        mission_end_rows(st, in);
        return;
    }
    if (!in->env[0]) {
        fallback("AddEffect of a mission script (not an environment)");
        return;
    }
    char cls[64];
    int k, px, py, nb, used = 0;
    if (sscanf(in->env, "%63s %d %d %d %d %n", cls, &k, &px, &py, &nb, &used) != 5 || !used) {
        fallback("env line not read");
        return;
    }
    lua_State *L = gs_lua(g_gs);
    gs_set_state(g_gs, st);
    lua_getglobal(L, "gc_env_rows");
    lua_pushstring(L, cls);
    lua_pushinteger(L, k);
    lua_pushinteger(L, px);
    lua_pushinteger(L, py);
    lua_pushstring(L, in->env + used);
    if (lua_pcall(L, 5, 3, 0) != 0) {
        const char *e = lua_tostring(L, -1);
        char why[200];
        snprintf(why, sizeof why, "%s: %s", cls, e ? strip_where(e) : "?");
        fallback(why);
        lua_pop(L, 1);
        gs_set_state(g_gs, NULL);
        return;
    }
    if (k == 1 && nb >= 0) { /* recorder v35: the BlockSpawn calls of this ApplyEffect */
        int n3 = (int)lua_objlen(L, -1), same = nb <= in->nblocks && n3 == nb * 3;
        for (int i = 0; same && i < n3; i++) {
            lua_rawgeti(L, -1, i + 1);
            same = lua_tointeger(L, -1) == in->blocks[i / 3][i % 3];
            lua_pop(L, 1);
        }
        if (same)
            g_block_same++;
        else {
            g_block_other++;
            fprintf(stderr, "environment BlockSpawn calls differ: %s: %d calls, logged %d\n", cls, n3 / 3, nb);
        }
    }
    lua_pop(L, 1);
    int unordered = lua_toboolean(L, -1);
    lua_pop(L, 1);
    static GcDamage rows[256], a[256], b[256];
    int n = take_rows(L, rows);
    gs_set_state(g_gs, NULL);
    if (n < 0) {
        fallback("more than 256 rows");
        return;
    }
    g_env++;
    int same = n == in->nrows;
    if (same && unordered) { /* the game's random order: compare as a set, keep the logged order */
        memcpy(a, rows, sizeof rows[0] * (size_t)n);
        memcpy(b, in->rows, sizeof rows[0] * (size_t)n);
        qsort(a, (size_t)n, sizeof a[0], row_cmp);
        qsort(b, (size_t)n, sizeof b[0], row_cmp);
        same = memcmp(a, b, sizeof a[0] * (size_t)n) == 0;
    } else if (same) {
        same = memcmp(rows, in->rows, sizeof rows[0] * (size_t)n) == 0;
    }
    if (same) {
        g_env_same++;
        if (unordered)
            return;
    } else {
        g_env_other++;
        fprintf(stderr, "environment rows differ: %s K %d: %d rows, logged %d; first: %d %d %d %d, logged %d %d %d %d\n",
                cls, k, n, in->nrows, rows[0].x, rows[0].y, rows[0].damage, rows[0].terrain,
                in->nrows ? in->rows[0].x : 0, in->nrows ? in->rows[0].y : 0, in->nrows ? in->rows[0].damage : 0,
                in->nrows ? in->rows[0].terrain : 0);
    }
    memcpy(in->rows, rows, sizeof rows[0] * (size_t)n);
    in->nrows = n;
}

static int g_plan, g_plan_same, g_plan_other, g_plan_runs;

/* 'in plan' (recorder v34): one call of the environment's Plan. */
static void plan_check(GcState *st, Input *in)
{
    char cls[64], result[16], blocks[64 * 16] = "";
    int k, px, py, nb, used = 0, rused = 0;
    if (sscanf(in->env, "%63s %d %d %d %d %n", cls, &k, &px, &py, &nb, &used) != 5 || !used ||
        sscanf(in->after, "%15s %n", result, &rused) != 1 || !rused) {
        fallback("plan lines not read");
        return;
    }
    for (int i = 0; i < in->nblocks && i < nb; i++) {
        size_t l = strlen(blocks);
        snprintf(blocks + l, sizeof blocks - l, "%s%d %d %d", i ? ";" : "", in->blocks[i][0], in->blocks[i][1],
                 in->blocks[i][2]);
    }
    if (strcmp(result, "nil") == 0)
        snprintf(result, sizeof result, "<nil>");
    lua_State *L = gs_lua(g_gs);
    gs_set_state(g_gs, st);
    lua_getglobal(L, "gc_env_plan");
    lua_pushstring(L, cls);
    lua_pushstring(L, in->env + used);
    lua_pushstring(L, in->after + rused);
    lua_pushstring(L, result);
    if (nb < 0) /* recorder v34: no BlockSpawn log; compare the result and the fields */
        lua_pushnil(L);
    else
        lua_pushstring(L, blocks);
    int rc = lua_pcall(L, 5, 1, 0);
    gs_set_state(g_gs, NULL);
    g_plan++;
    if (rc != 0) {
        const char *e = lua_tostring(L, -1);
        char why[200];
        snprintf(why, sizeof why, "plan %s: %s", cls, e ? strip_where(e) : "?");
        lua_getglobal(L, "gc_plan_first");
        fprintf(stderr, "plan stop: %s\n  before %s\n  after %s\n  blocks %s\n  first run %s\n", why,
                in->env + used, in->after, blocks, lua_isstring(L, -1) ? lua_tostring(L, -1) : "-");
        lua_pop(L, 1);
        lua_pushnil(L);
        lua_setglobal(L, "gc_plan_first");
        if (e && strstr(e, "no random choices give the logged plan"))
            g_plan_other++; /* a difference, not a stop */
        else
            fallback(why);
    } else {
        g_plan_same++;
        g_plan_runs += (int)lua_tointeger(L, -1);
    }
    lua_pop(L, 1);
}

static int tyrant(const GcState *st) { return gs_tyrant_alive(g_gs, st); }

/* gs_set_squad from the mission's 'squad' line (none: IsPassiveSkill stays
 * not measured). */
static void set_squad(void)
{
    static char buf[512];
    const char *names[16];
    int k = 0;
    if (!g_squad_set) {
        gs_set_squad(g_gs, NULL, 0);
        g_replay_enemy_ff = 0;
        g_replay_smoke = 0;
        g_replay_leech = 1;
        g_replay_squad = 0;
        g_replay_void = 0;
        return;
    }
    snprintf(buf, sizeof buf, "%s", g_squad);
    for (char *t = strtok(buf, " "); t && k < 16; t = strtok(NULL, " "))
        names[k++] = t;
    gs_set_squad(g_gs, names, k);
    static GcState r;
    gs_squad_rules(g_gs, &r);
    g_replay_enemy_ff = r.enemy_ff;
    g_replay_smoke = r.smoke_damage;
    g_replay_leech = r.leech_heal;
    g_replay_squad = r.squad;
    g_replay_void = r.void_shock;
}

/* type properties that the logs do not hold: the new psions, Minor, IgnoreFire */
static void script_types(GcState *st)
{
    for (int i = 0; i < st->pawn_count; i++) {
        GcPawn t, *p = &st->pawns[i];
        if (gs_make_pawn(gs_lua(g_gs), p->type, p->id, &t) != 0)
            continue;
        p->psion = t.psion;
        p->flags |= t.flags & GC_PAWN_FIRE_IMMUNE;
    }
}

/* L1: the lava tiles of the mission's map */
static void script_lava(GcState *st, const char *map)
{
    static int ready;
    char err[300];
    if (!map[0] || (!ready && gs_fresh_init(g_gs, err, sizeof err) != 0))
        return;
    ready = 1;
    gs_fresh_lava(g_gs, map, st);
}

/* E4: the robot leader, hurt, takes its second skill (GetWeapon): its shield
   comes at once and has no line in the log */
static void script_done(GcState *st, int32_t id)
{
    char names[GS_WEAPONS_MAX][GS_NAME_LEN], err[200];
    static GcDamage rows[64];
    static GsRowFx fx[64];
    const GcPawn *p = gc_pawn_find(st, id);
    if (!p || p->team != GC_TEAM_ENEMY || (p->flags & (GC_PAWN_FROZEN | GC_PAWN_QUEUED)) || strncmp(p->type, "BotBoss", 7) != 0) /* the only type with its own GetWeapon; the bridge gives all others a default */
        return;
    if (gs_pawn_weapons(g_gs, st, id, names, err, sizeof err) < 1)
        return;
    int n = gs_rows_fx(g_gs, st, id, names[0], p->pos, 0, rows, fx, 64, err, sizeof err);
    if (n > 0)
        gc_apply_effect(st, rows, n);
}

/* What happens at a turn start with no input in the log (2026-12-22):
 * - Mission_Filler: the earth mover acts first (T4c); after turn 0 the first
 *   recorded state of the enemy turn has its work already. Its rows come from
 *   the game's script.
 * - Mission_Satellite's NextTurn powers rocket 1 at enemy turn 1, rocket 2 at
 *   enemy turn 3 (script/gs_board.c, SetPowered).
 * - Mission_Tanks' NextTurn: the tanks are not neutral from player turn 3 on. */
static void script_turn(GcState *st, int turn, int team)
{
    if (team == GC_TEAM_ENEMY && turn > 0)
        gs_temp_units_go(g_gs, st); /* T15 */
    int32_t rocket = -1;
    for (int i = 0; i < st->pawn_count; i++) {
        GcPawn *p = &st->pawns[i];
        int live = p->health > 0 && !(p->flags & (GC_PAWN_DEAD | GC_PAWN_FROZEN));
        if (strcmp(p->type, "SatelliteRocket") == 0 && team == GC_TEAM_ENEMY &&
            ((turn == 1 && (rocket < 0 || p->id < rocket)) || (turn == 3 && p->id > rocket)))
            rocket = p->id;
        if (strcmp(p->type, "Archive_Tank") == 0 && team == GC_TEAM_PLAYER && turn >= 3 && live)
            p->flags |= GC_PAWN_ACTIVE;
        if (strcmp(p->type, "Filler_Pawn") == 0 && team == GC_TEAM_ENEMY && turn > 0 && live) {
            static GcDamage rows[64];
            static GsRowFx fx[64];
            char err[200];
            int32_t id = p->id;
            int n = gs_rows_fx(g_gs, st, id, "Filler_Attack", p->pos, 0, rows, fx, 64, err, sizeof err);
            CHECK(n >= 0);
            if (n > 0)
                gc_apply_effect(st, rows, n);
            gc_pawn_done(st, id);
        }
    }
    GcPawn *r = gc_pawn_find(st, rocket);
    if (r && r->health > 0 && !(r->flags & GC_PAWN_DEAD))
        r->flags |= GC_PAWN_ACTIVE;
}

/* The weapon has second tiles for this target (gs_second_area) */
static int script_second(GcState *st, int32_t id, const char *weapon, GcPoint target)
{
    GcPoint area[64];
    char err[200];
    return gs_second_area(g_gs, st, id, weapon, target, area, 64, err, sizeof err) != 0;
}

static int script_blob(GcState *st, int32_t id, GcDamage *rows, int cap)
{
    static GsRowFx fx[64];
    char err[200];
    const GcPawn *p = gc_pawn_find(st, id);
    int n = gs_rows_fx(g_gs, st, id, strcmp(p->type, "Blob2") ? "BlobAtk1" : "BlobAtk2", p->pos, 1, rows, fx, cap < 64 ? cap : 64, err, sizeof err);
    if (n < 0)
        fprintf(stderr, "Blob: %s\n", err);
    return n;
}

/* gs_set_map from the mission's 'map' line (none: Board:GetZone stays not
 * measured); a map loads once per mission. */
static void set_map(void)
{
    static char loaded[64] = "";
    static int have;
    if (have && strcmp(loaded, g_map) == 0)
        return;
    char err[300];
    if (gs_set_map(g_gs, g_map[0] ? g_map : NULL, err, sizeof err) != 0) {
        fprintf(stderr, "map %s: %s\n", g_map, err);
        CHECK(0);
    }
    snprintf(loaded, sizeof loaded, "%s", g_map);
    have = 1;
}

static const Input *g_scripts_for; /* the input whose rows script_rows computed */
static char g_scripts_line[sizeof ((Input *)0)->line]; /* and its line */

static void script_rows(GcState *st, Input *in)
{
    g_scripts_for = NULL;
    set_squad();
    set_map();
    long id;
    char kind[8], skill[40], w1[40] = "-", w2[40] = "-", ran[40] = "-";
    int n, x2, y2, x3 = -1, y3 = -1;
    int f = sscanf(in->line, "in %7s %ld %39s %d %d %d %39s %39s %39s %d %d", kind, &id, skill, &n, &x2, &y2, w1, w2, ran, &x3,
                   &y3);
    if (strcmp(kind, "effect") == 0) {
        env_rows(st, in);
        return;
    }
    if (strcmp(kind, "plan") == 0) {
        plan_check(st, in);
        return;
    }
    int attack = strcmp(kind, "attack") == 0, queued = strcmp(kind, "exec") == 0;
    if (!attack && !queued)
        return;
    if (f < (attack ? 8 : 6)) {
        fallback("input line without the target or the weapons (old replay script)");
        return;
    }
    const GcPawn *p = gc_pawn_find(st, (int32_t)id);
    if (!p) {
        fallback("attacker not in the core state");
        return;
    }
    lua_State *L = gs_lua(g_gs);
    gs_set_state(g_gs, st);
    gs_push_pawn(g_gs, (int32_t)id);
    lua_setglobal(L, "Pawn");
    lua_getglobal(L, "gc_rows");
    lua_pushstring(L, skill);
    lua_pushstring(L, w1);
    lua_pushstring(L, w2);
    lua_pushinteger(L, p->pos.x);
    lua_pushinteger(L, p->pos.y);
    lua_pushinteger(L, x2);
    lua_pushinteger(L, y2);
    lua_pushboolean(L, queued);
    if (strcmp(ran, "-") != 0)
        lua_pushstring(L, ran);
    else
        lua_pushnil(L);
    lua_pushinteger(L, f >= 11 ? x3 : -1);
    lua_pushinteger(L, f >= 11 ? y3 : -1);
    if (lua_pcall(L, 11, 1, 0) != 0) {
        const char *e = lua_tostring(L, -1);
        fprintf(stderr, "script rows stop: '%s': %s\n", in->line, e ? strip_where(e) : "?");
        fallback(e ? e : "?");
        lua_pop(L, 1);
        lua_gc(L, LUA_GCCOLLECT, 0); /* a runaway loop's garbage (log 0763 Kick Back: the next call panicked) */
        gs_set_state(g_gs, NULL);
        return;
    }
    static GcDamage rows[256];
    int nr = take_rows(L, rows);
    gs_set_state(g_gs, NULL);
    if (nr < 0) {
        fallback("more than 256 rows");
        return;
    }
    int len = nr * 10; /* rows * 10, as before */
    g_script++;
    if (len / 10 == in->nrows && memcmp(rows, in->rows, sizeof rows[0] * (size_t)in->nrows) == 0)
        g_same++;
    else {
        g_other++;
        fprintf(stderr, "script rows differ: '%s': %d rows, logged %d; first: %d %d %d %d, logged %d %d %d %d\n",
                in->line, len / 10, in->nrows, rows[0].x, rows[0].y, rows[0].damage, rows[0].push,
                in->nrows ? in->rows[0].x : 0, in->nrows ? in->rows[0].y : 0, in->nrows ? in->rows[0].damage : 0,
                in->nrows ? in->rows[0].push : 0);
    }
    lua_getglobal(L, "gc_row_now_last"); /* not in the log: after the comparison */
    for (int i = 0; lua_istable(L, -1) && i < nr; i++) {
        lua_rawgeti(L, -1, i + 1);
        rows[i].now = (int8_t)(lua_tointeger(L, -1) & 1);
        rows[i].soon = (int8_t)(lua_tointeger(L, -1) >> 1);
        lua_pop(L, 1);
    }
    lua_pop(L, 1);
    memcpy(in->rows, rows, sizeof rows[0] * (size_t)(len / 10));
    in->nrows = len / 10;
    g_scripts_for = in;
    memcpy(g_scripts_line, in->line, sizeof g_scripts_line);
}

/* After an attack or exec input whose rows came from the scripts: the rows'
   scripts (gs_row_scripts: Pawn:FlyAway, the satellite rocket; log 0702 run
   051, log 0707 run 010) */
static void script_after(GcState *st, Input *in)
{
    /* Mission_AcidStorm's UpdateMission runs every frame: every unit has acid
       while the generator lives (logs 1454, 1494: a repair does not end it) */
    for (int i = 0; i < st->pawn_count; i++)
        if (strcmp(st->pawns[i].type, "Storm_Generator") == 0 && st->pawns[i].health > 0)
            for (int k = 0; k < st->pawn_count; k++)
                if (st->pawns[k].health > 0)
                    st->pawns[k].flags |= GC_PAWN_ACID;
    /* the death effects of the units this input killed (AcidVat: acid water;
       log 0702 runs 015, 055); the units a death effect makes come as the
       recording's own spawn inputs, so only the rows apply here */
    if (strncmp(in->line, "in attack ", 10) == 0 || strncmp(in->line, "in exec ", 8) == 0 ||
        strncmp(in->line, "in effect ", 10) == 0 || strncmp(in->line, "in end_turn", 11) == 0 /* died by fire; log 1393 */ ||
        strncmp(in->line, "in turn ", 8) == 0 /* a blocked emerging Vek (T10): Mission_Barrels, 4 of 4 */)
        gs_death_effects(g_gs, st, 0);
    st->death_count = 0;
    if (g_scripts_for != in || memcmp(g_scripts_line, in->line, sizeof g_scripts_line) != 0)
        return;
    g_scripts_for = NULL;
    lua_State *L = gs_lua(g_gs);
    lua_getglobal(L, "gc_row_scripts_last");
    if (!lua_istable(L, -1)) {
        lua_pop(L, 1);
        return;
    }
    static GsRowFx fx[256];
    int n = (int)lua_objlen(L, -1), any = 0;
    if (n > 256)
        n = 256;
    for (int i = 0; i < n; i++) {
        memset(&fx[i], 0, sizeof fx[i]);
        lua_rawgeti(L, -1, i + 1);
        snprintf(fx[i].script, sizeof fx[i].script, "%s", lua_isstring(L, -1) ? lua_tostring(L, -1) : "");
        any |= fx[i].script[0] != 0;
        lua_pop(L, 1);
    }
    lua_pop(L, 1);
    if (any)
        gs_row_scripts(st, fx, n);
}

#define GS_STUB_NAMES 512
static long stub_total(void)
{
    const GsStub *st;
    int n = gs_stubs(g_gs, &st);
    long t = 0;
    for (int i = 0; i < n; i++)
        t += st[i].calls;
    return t;
}

/* names of the stubs whose call count changed since the last call */
static const char *stub_names_changed(void)
{
    static char names[GS_STUB_NAMES][64];
    static long calls[GS_STUB_NAMES];
    static int nn = 0;
    static char out[512];
    const GsStub *st;
    int n = gs_stubs(g_gs, &st);
    size_t w = 0;
    out[0] = 0;
    for (int i = 0; i < n; i++) {
        int k = 0;
        while (k < nn && strcmp(names[k], st[i].name) != 0)
            k++;
        if (k == nn && nn < GS_STUB_NAMES) {
            snprintf(names[nn], sizeof names[nn], "%s", st[i].name);
            calls[nn++] = 0;
        }
        if (k < nn && st[i].calls != calls[k]) {
            if (w < sizeof out - 80)
                w += (size_t)snprintf(out + w, sizeof out - w, "%s%s %ld", w ? ", " : "", st[i].name, st[i].calls - calls[k]);
            calls[k] = st[i].calls;
        }
    }
    return out;
}

static long kept_total(void)
{
    long t = 0;
    for (int i = 0; i < g_nr; i++)
        t += g_r[i].n;
    return t;
}

static int script_item_kind(const char *mission) { return g_gs ? gs_mission_item_kind(g_gs, mission) : 0; }

int main(int argc, char **argv)
{
    test_current = "script_replay";
    const char *game = NULL, *api = NULL;
    int first = 1;
    while (first < argc && argv[first][0] == '-') {
        if (strcmp(argv[first], "--resync") == 0) {
            g_resync = 1;
            first++;
            continue;
        }
        if (first + 1 >= argc)
            break;
        if (strcmp(argv[first], "--game") == 0)
            game = argv[first + 1];
        else if (strcmp(argv[first], "--api") == 0)
            api = argv[first + 1];
        first += 2;
    }
    if (!game) {
        fprintf(stderr, "usage: test_script_replay --game DIR [--api FILE] [--resync] SCRIPT...\n");
        return 2;
    }
    char dir[512];
    snprintf(dir, sizeof dir, "%s/", game);
    g_gs = gs_open(dir);
    g_item_kind_hook = script_item_kind;
    g_lava_hook = script_lava;
    g_type_hook = script_types;
    gs_install_engine(g_gs, &gs_engine_measured);
    if (api) {
        size_t len = 0;
        char *text = read_all(api, &len), err[128];
        CHECK(text && gs_load_api(g_gs, text, len, err, sizeof err) >= 0);
        free(text);
    }
    static const char *const skip[] = { "scripts/modloader.lua" }; /* as the viewer: the recorder in the user's install is not game content */
    gs_set_skip(g_gs, skip, 1);
    gs_load_game(g_gs, NULL, NULL);
    CHECK(luaL_dostring(gs_lua(g_gs), ROWS) == 0);
    CHECK(luaL_dostring(gs_lua(g_gs), PLAN) == 0);
    CHECK(luaL_dostring(gs_lua(g_gs), PLAN2) == 0);
    CHECK(luaL_dostring(gs_lua(g_gs), HOOK_SPAWNER) == 0);
    CHECK(luaL_dostring(gs_lua(g_gs), HOOK) == 0);
    {
        char perr[200];
        CHECK(gs_play_init(g_gs, perr, sizeof perr) == 0); /* gc_mission_goals (M1) */
    }
    CHECK(luaL_dostring(gs_lua(g_gs), GOALS) == 0);
    replay_rows = script_rows;
    replay_after = script_after;
    replay_second = script_second;
    replay_turn = script_turn;
    replay_done = script_done;
    replay_blob = script_blob;
    replay_tyrant = tyrant;
    /* G4 exit: per mission, the calls of logging stubs (engine functions with
     * no implementation) and the row sets kept from the log (a stop) */
    int clean = 0, clean_exact = 0;
    (void)stub_names_changed(); /* the calls made while the scripts load */
    for (int i = first; i < argc; i++) {
        long s0 = stub_total(), k0 = kept_total();
        int e0 = g_exact;
        replay(argv[i]);
        long ds = stub_total() - s0, dk = kept_total() - k0;
        if (ds == 0 && dk == 0) {
            clean++;
            clean_exact += g_exact > e0;
            if (g_exact > e0)
                printf("%s: exact, no stub call, no logged rows kept\n", argv[i]);
        }
        if (ds > 0)
            printf("%s: stub calls %ld (%s)\n", argv[i], ds, stub_names_changed());
    }
    printf("missions with no stub call and no logged rows kept: %d (exact: %d)\n", clean, clean_exact);
    printf("missions: %d, exact: %d; checks: %d, match: %d\n", g_missions, g_exact, g_checks, g_match);
    for (int i = 0; i < KINDS && g_kind[i][0]; i++)
        printf("after %s: %d checks, %d match\n", g_kind[i], g_kind_n[i], g_kind_ok[i]);
    int fb = 0;
    for (int i = 0; i < g_nr; i++)
        fb += g_r[i].n;
    printf("rows from the script layer: %d (%d equal to the logged rows, %d not); logged rows kept: %d\n", g_script,
           g_same, g_other, fb);
    printf("environment rows: %d (%d equal to the logged rows, %d not); BlockSpawn call lists: %d equal, %d not\n",
           g_env, g_env_same, g_env_other, g_block_same, g_block_other);
    printf("mission-end effects: %d, %d equal to the logged rows, %d not\n", g_mend, g_mend_same, g_mend_other);
    printf("mission-end objectives: %d, %d equal to the logged ones, %d not, %d errors\n", g_goal, g_goal_same,
           g_goal_other, g_goal_err);
    printf("mission hook effects: %d, %d equal to the logged rows, %d not\n", g_hook, g_hook_same, g_hook_other);
    printf("environment Plan calls: %d, %d equal to the log (BlockSpawn calls, result, fields after; %d runs), "
           "%d not\n",
           g_plan, g_plan_same, g_plan_runs, g_plan_other);
    if (!g_resync) /* committed replays: the script layer gives the logged rows */
        CHECK(g_other == 0 && g_env_other == 0 && g_block_other == 0 && g_plan_other == 0 && g_plan == g_plan_same &&
              g_mend_other == 0 && g_hook_other == 0);
    for (int k = 0; k < g_nr; k++) {
        int best = k;
        for (int j = k + 1; j < g_nr; j++)
            if (g_r[j].n > g_r[best].n)
                best = j;
        Reason t = g_r[k];
        g_r[k] = g_r[best];
        g_r[best] = t;
        printf("  %5d  %s\n", g_r[k].n, g_r[k].text);
    }
    gs_close(g_gs);
    return test_report();
}
