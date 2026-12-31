/* gridcore script layer: player actions with the game's own scripts. See gs_play.h. */
#include "gs_play.h"

#include <stdio.h>
#include <string.h>

#include "gc_move.h"
#include "gc_turn.h"
#include "gs_internal.h"
#include <stdlib.h>

#include "lauxlib.h"

static const char OBJECTIVES[] =
    /* the mission's objectives: its own BaseObjectives (UpdateObjectives and
       the bonus list) with a stand-in
       Game that keeps the AddObjective calls ({ text id, args... }) */
    /* the recorder writes Points as {x, y}: the fields that hold points or
       lists of points become Points again (AssetLoc, DamPos, Criticals,
       FreezeBldg's Buildings, ...) */
    "function gc_point_fields(m)\n"
    "  local function pt(v) if type(v) == 'table' and #v == 2 and type(v[1]) == 'number' and type(v[2]) == 'number' then return Point(v[1], v[2]) end return v end\n"
    "  for k, v in pairs(m) do if type(k) == 'string' and type(v) == 'table' then\n"
    "    if k:match('Loc$') or k:match('Pos$') then m[k] = pt(v)\n"
    "    elseif k == 'Criticals' or k == 'MineLocations' or k == 'SpawnTable' or k == 'Buildings' then for i, w in ipairs(v) do v[i] = pt(w) end end end end end\n"
    "function gc_objectives(class, fields)\n"
    /* class '@live': the live mission of play mode itself (its objectives
       follow the battle, and a recording without end fields still has them) */
    "  local live = class == '@live'\n"
    "  local M = live and rawget(_G, 'gc_live_mission') or rawget(_G, class)\n"
    "  if type(M) ~= 'table' or type(M.BaseObjectives) ~= 'function' then return {} end\n"
    "  local m = live and M or setmetatable({}, { __index = M })\n"
    "  if fields and fields ~= '' then local f = loadstring('return ' .. fields)\n"
    "    if f then local ok, t = pcall(f); if ok and type(t) == 'table' then for k, v in pairs(t) do m[k] = v end end end end\n"
    /* the recorder writes Points as {x, y}: the fields that hold points or
       lists of points become Points again (AssetLoc, DamPos, Criticals, ...) */
    "  if not live then gc_point_fields(m) end\n"
    "  local out, real = {}, Game\n"
    "  Game = setmetatable({ AddObjective = function(self, ...) out[#out + 1] = { ... } end },\n"
    "    { __index = function(t, k) local f = real and real[k]\n"
    "        if type(f) == 'function' then return function(self, ...) return f(real, ...) end end\n"
    "        return function() return 0 end end })\n"
    /* events that the mission's next BaseUpdate takes (the game: the next picture) */
    "  local c, b, k = live and rawget(_G, 'gc_event_counts') or {}, m.BlockedSpawns, m.KilledVek\n"
    "  if live then m.BlockedSpawns, m.KilledVek = (b or 0) + (c[16] or 0), (k or 0) + (c[2] or 0) end\n"
    "  local ok, e = pcall(m.BaseObjectives, m)\n"
    "  if live then m.BlockedSpawns, m.KilledVek = b, k end\n"
    "  Game = real\n"
    "  if not ok then error(e, 0) end\n"
    "  return out end\n";

static const char MISSION[] =
    /* M1: the live mission of play mode. An
       instance of the mission class with its recorded start fields; its
       spawner gets its class back (SectorSpawners[difficulty][sector]); GAME
       answers GetSpawnList with the island's enemy list (the recorded one,
       else the types seen in the recording: PROVISIONAL). */
    "function gc_get_spawn_list(self, island)\n"
    /* the final battles' own list (SetSpawnIsland(5)): the game's method has it
       (its class is known after a campaign start or load) */
    "  local O = rawget(_G, 'gc_GameObject')\n"
    "  O = type(O) == 'table' and (rawget(O, 'GetSpawnList') and O or O.__index)\n"
    "  if island == 5 and type(O) == 'table' and type(O.GetSpawnList) == 'function' then return O.GetSpawnList(self, 5) end\n"
    "  return gc_enemy_list or {} end\n"
    "function gc_mission_begin(class, fields, enemies, sector, env_class, env_fields, end_fields)\n"
    "  local M = rawget(_G, class)\n"
    "  if type(M) ~= 'table' then error('no mission class ' .. tostring(class), 0) end\n"
    "  local m = setmetatable({}, { __index = M })\n"
    "  if fields and fields ~= '' then local f = assert(loadstring('return ' .. fields))\n"
    "    for k, v in pairs(f()) do m[k] = v end end\n"
    /* fields the mission sets after its setup event (its StartMission: Tanks,
       AcidTiles, ...): from its recorded end fields, only where the start
       fields have none */
    "  if end_fields and end_fields ~= '' then local f = loadstring('return ' .. end_fields)\n"
    "    if f then local ok, t = pcall(f); if ok and type(t) == 'table' then\n"
    "      for k, v in pairs(t) do if rawget(m, k) == nil then m[k] = v end end end end end\n"
    "  gc_point_fields(m)\n"
    "  gc_sector = sector or 2\n"
    "  local S = SectorSpawners and SectorSpawners[GetDifficulty()] and SectorSpawners[GetDifficulty()][gc_sector]\n"
    "  if S and type(m.Spawner) == 'table' then m.Spawner = S:new(m.Spawner) end\n"
    "  local list = {}\n"
    /* only Vek kinds (a type NAME1 or NAME2 exists): the recording also has
       units such as Wall that attacks make */
    "  for name in string.gmatch(enemies or '', '[^,]+') do\n"
    "    if type(rawget(_G, name .. '1')) == 'table' or type(rawget(_G, name .. '2')) == 'table' then list[#list + 1] = name end end\n"
    "  if type(GAME) ~= 'table' then GAME = {} end\n"
    /* the list is a global and the method a named function, so that the\n       session save can hold both (gs_save.c) */
    "  gc_enemy_list = list\n"
    "  GAME.GetSpawnList = gc_get_spawn_list\n"
    /* the live environment: its class (the mission's Environment, or the
       recorded one) with its recorded fields at the play start */
    "  local E = rawget(_G, env_class ~= '' and env_class or (m.Environment or 'Env_Null')) or Env_Null\n"
    "  if type(E) == 'table' and E.new then m.LiveEnvironment = E:new()\n"
    "    if env_fields and env_fields ~= '' then local f = loadstring('return ' .. env_fields)\n"
    "      if f then local ok, t = pcall(f); if ok and type(t) == 'table' then for k, v in pairs(t) do m.LiveEnvironment[k] = v end end end end end\n"
    "  gc_live_mission = m\n"
    "  return true end\n"
    /* the live mission's method NAME: false when there is none; else true and its result */
    /* engine objects the mission scripts' voice lines use (PrepareVoiceEvent):
       VoiceEvent(name, pawn1, pawn2) with the fields the scripts read (id,
       pawn1, pawn2); AddVoicePopup keeps the popups for the pilot speech
       (not shown yet) */
    "do local ok, v = pcall(VoiceEvent or error, 'x')\n"
    "  if not ok or type(v) ~= 'table' then VoiceEvent = function(id, p1, p2) return { id = id, pawn1 = p1 or -1, pawn2 = p2 or -1 } end end end\n"
    "gc_voice_popups = {}\n"
    "AddVoicePopup = function(id, pawn) gc_voice_popups[#gc_voice_popups + 1] = { id, pawn } end\n"
    "function gc_mission_hook(name)\n"
    "  local m = gc_live_mission\n"
    "  if m == nil or type(m[name]) ~= 'function' then return false end\n"
    /* BaseUpdate (the game runs it every frame): its environment marking is
       a picture only and is left out here (play mode draws it itself) */
    "  if name == 'BaseUpdate' and type(m.LiveEnvironment) == 'table' then\n"
    "    local env = m.LiveEnvironment; local own = rawget(env, 'MarkBoard')\n"
    "    env.MarkBoard = function() end\n"
    "    local ok, r = pcall(m.BaseUpdate, m)\n"
    "    rawset(env, 'MarkBoard', own)\n"
    "    if not ok then error(r, 0) end\n"
    "    return true, r end\n"
    "  return true, m[name](m) end\n"
    /* the mission end: MissionEnd, then BaseCompletedObjectives (the order
       of recorder v21's goal_result); { {text, rep, potential}, ... } and
       MissionEnd's error or false */
    "function gc_mission_goals()\n"
    "  local m = gc_live_mission\n"
    "  if m == nil then return {}, 'no live mission' end\n"
    "  local ok, e = true, nil\n"
    "  if type(m.MissionEnd) == 'function' then ok, e = pcall(m.MissionEnd, m) end\n"
    "  local out = {}\n"
    "  for _, v in ipairs(m:BaseCompletedObjectives()) do\n"
    "    local okp, p1 = pcall(function() return v.param1 end)\n"
    "    out[#out + 1] = { type(v.text) == 'string' and v.text or '?', tonumber(v.rep) or -1, tonumber(v.potential) or -1,\n"
    "      tonumber(v.category) or 0, okp and p1 ~= nil and tostring(p1) or '' } end\n"
    "  return out, not ok and tostring(e) or false end\n";

static const char HELPERS[] =
    /* the environment's own MarkBoard on a stand-in Board that keeps the
       MarkSpaceImage calls (tile, image, colour); GL_Color as a plain table
       there, so the colour can be read */
    "function gc_env_marks(class, fields)\n"
    /* class '@live': the live mission's own environment (play mode) */
    "  local env\n"
    "  if class == '@live' then\n"
    "    local m = rawget(_G, 'gc_live_mission')\n"
    "    env = type(m) == 'table' and m.LiveEnvironment or nil\n"
    "    if type(env) ~= 'table' or type(env.MarkBoard) ~= 'function' then return {} end\n"
    "  else\n"
    "    local E = rawget(_G, class)\n"
    "    if type(E) ~= 'table' or type(E.MarkBoard) ~= 'function' then return {} end\n"
    "    env = E:new()\n"
    "    if fields and fields ~= '' then local f = loadstring('return ' .. fields)\n"
    "      if f then local ok, t = pcall(f); if ok and type(t) == 'table' then for k, v in pairs(t) do env[k] = v end end end end\n"
    "  end\n"
    "  local out, real, realGL, realD = {}, Board, GL_Color, EFFECT_DEADLY\n"
    "  GL_Color = function(r, g, b, a) return { r = r, g = g, b = b, a = a } end\n"
    "  if EFFECT_DEADLY == nil then EFFECT_DEADLY = 'gc_deadly' end\n"
    "  Board = setmetatable({\n"
    "    MarkSpaceImage = function(self, p, img, c) out[#out + 1] = { p.x, p.y, img, type(c) == 'table' and c or false } end,\n"
    "    MarkSpaceDesc = function(self, p, desc, deadly)\n"
    "      if deadly ~= nil and deadly ~= false then out[#out + 1] = { p.x, p.y, '@deadly', false } end end,\n"
    "    MarkSpaceSimpleColor = function() end, MarkFlashing = function() end },\n"
    "    { __index = function(t, k) local m = real[k]\n"
    "        if type(m) ~= 'function' then return m end\n"
    "        return function(self, ...) return m(real, ...) end end })\n"
    "  local ok, e = pcall(env.MarkBoard, env)\n"
    "  Board, GL_Color, EFFECT_DEADLY = real, realGL, realD\n"
    "  if not ok then error(e, 0) end\n"
    "  return out end\n"
    /* the scripts' text for the tile (x, y): title and text of a description
       alone, then title, text and picture of the environment's mark. The
       mission's BaseUpdate and MarkBoard run on stand-ins: a Board that only
       answers questions, a Game without events, a mission whose writes stay
       in a table that is dropped, no random numbers. Nothing changes. */
    "function gc_tile_desc(x, y)\n"
    "  local m = rawget(_G, 'gc_live_mission')\n"
    "  if type(m) ~= 'table' then return nil end\n"
    "  local real, realGL, realGame, realR = Board, GL_Color, Game, random_int\n"
    "  local id, img, tint\n"
    "  local function reads(o, own) return setmetatable(own, { __index = function(_, k) local f = o[k]\n"
    "    if type(f) ~= 'function' then return f end\n"
    "    if k:find('^Get') or k:find('^Is') then return function(_, ...) return f(o, ...) end end\n"
    "    return function() end end }) end\n"
    "  local function here(p) return p.x == x and p.y == y end\n"
    "  Board = reads(real, { MarkSpaceImage = function(_, p, i, c) if here(p) then img = i; tint = c end end,\n"
    "    MarkSpaceDesc = function(_, p, d) if here(p) then id = d end end })\n"
    "  Game = reads(realGame, { GetEventCount = function() return 0 end })\n"
    "  GL_Color = function(r, g, b) return (r or 0) * 65536 + (g or 0) * 256 + (b or 0) end\n"
    "  random_int = function() return 0 end\n"
    "  local env, e_id = m.LiveEnvironment\n"
    "  if type(env) == 'table' and type(env.MarkBoard) == 'function' then\n"
    "    pcall(env.MarkBoard, setmetatable({}, { __index = env })) end\n"
    "  if img then e_id, id = id, nil end\n"
    "  local e_img = img\n"
    "  if type(m.BaseUpdate) == 'function' then\n"
    "    pcall(m.BaseUpdate, setmetatable({ LiveEnvironment = { MarkBoard = function() end } }, { __index = m })) end\n"
    "  Board, GL_Color, Game, random_int = real, realGL, realGame, realR\n"
    "  local function tip(d) local t = d and GetTileTooltip and GetTileTooltip(d)\n"
    "    if type(t) == 'table' and t[2] == 'NOT FOUND' and d == 'ice_wind' then d = 'wind'; t = GetTileTooltip(d) end\n" /* the game shows the bare id: no text for it */
    "    if type(t) ~= 'table' or t[2] == 'NOT FOUND' then return '', '', '' end\n"
    "    return tostring(t[1]), tostring(t[2]), tostring(d) end\n"
    "  local a, b, ai = tip(id); local c, d, ci = tip(e_id)\n"
    "  return { a, b, c, d, e_img or '', type(tint) == 'number' and tint or 16777215, id == 'supervolcano' and 1 or 0, ai, ci } end\n"
    "local F = { 'iDamage', 'iPush', 'iFire', 'iSmoke', 'iAcid', 'iFrozen', 'iShield', 'iTerrain' }\n"
    "function gc_play_type() local t = rawget(_G, Pawn:GetType())\n"
    "  if type(t) ~= 'table' then error('pawn type ' .. tostring(Pawn:GetType()) .. ' not loaded') end\n"
    "  return t end\n"
    /* gc_move_bonus[id]: the campaign's move bonus of a mech (the pilot's
       Move skill: logs 0601 to 0712, every mech start with it moved at
       least 1 more than its type's MoveSpeed) */
    "function gc_play_move() local t = gc_play_type()\n"
    "  local b = type(rawget(_G, 'gc_move_bonus')) == 'table' and gc_move_bonus[Pawn:GetId()] or 0\n"
    /* the pilot skill Youth_Move: +3 in turn 1 (reach lists of Pilot_Youth's
       mechs: ArtiMech 6 or 7 in turn 1, 3 or 4 in turn 2, as every type) */
    "  if type(rawget(_G, 'gc_pilot_skill')) == 'table' and gc_pilot_skill[Pawn:GetId()] == 'Youth_Move'\n"
    "     and Game:GetTurnCount() == 1 then b = (b or 0) + 3 end\n"
    "  return (t.MoveSpeed or 0) + b, Pawn:GetPathProf() end\n"
    /* Limited weapons: the weapon table's Limited = uses per battle (the
       game's Skill_Limited text "Uses per battle: "); Passive_Ammo powered
       in the squad: +1 (its text: "+1 Use to all Limited Use Weapons").
       gc_weapon_uses[id][weapon]: uses spent this battle (the campaign clears
       it at the battle's start; saved with the session, so Reset Turn and a
       load restore it). nil: no limit. */
    "function gc_uses_left(id, name) local w = rawget(_G, name)\n"
    "  local lim = type(w) == 'table' and tonumber(w.Limited) or 0\n"
    "  if lim <= 0 then return nil end\n"
    "  lim = lim + (tonumber(rawget(_G, 'gc_ammo_bonus')) or 0)\n"
    /* the pilot skill Conservative (13): "+1 use" */
    "  local sk = type(rawget(_G, 'gc_skills')) == 'table' and gc_skills[id]\n"
    "  if type(sk) == 'table' and sk[13] then lim = lim + 1 end\n"
    "  local u = type(rawget(_G, 'gc_weapon_uses')) == 'table' and gc_weapon_uses[id] or nil\n"
    "  return lim - (type(u) == 'table' and (u[name] or 0) or 0) end\n"
    "function gc_use_weapon(id, name)\n"
    "  if gc_uses_left(id, name) == nil then return end\n"
    "  gc_weapon_uses = type(rawget(_G, 'gc_weapon_uses')) == 'table' and gc_weapon_uses or {}\n"
    "  gc_weapon_uses[id] = gc_weapon_uses[id] or {}\n"
    "  gc_weapon_uses[id][name] = (gc_weapon_uses[id][name] or 0) + 1 end\n"
    "function gc_play_weapons() local t, out = gc_play_type(), {}\n"
    "  for _, n in ipairs(type(t.SkillList) == 'table' and t.SkillList or {}) do out[#out + 1] = n end\n"
    "  return out end\n"
    /* the weapon the unit takes now, its place in SkillList (from 1): the type's
       GetWeapon (only the robot leader has one: hurt, it repairs itself) */
    "function gc_play_choice() local t = gc_play_type()\n"
    "  if type(t.GetWeapon) ~= 'function' then return 1 end\n"
    "  local ok, k = pcall(t.GetWeapon, t); return ok and type(k) == 'number' and k or 1 end\n"
    "function gc_play_weapon(name) local w = rawget(_G, name)\n"
    "  if type(w) ~= 'table' then error('weapon ' .. name .. ' not loaded') end\n"
    "  return w end\n"
    "function gc_play_area(name) local w, out = gc_play_weapon(name), {}\n"
    "  local pl = w:GetTargetArea(Pawn:GetSpace())\n"
    "  for i = 1, pl:size() do local p = pl:index(i); out[#out + 1] = p.x; out[#out + 1] = p.y end\n"
    "  return out end\n"
    /* a two-click weapon (the Advanced Edition's TwoClick, ae_global.lua):
       with a second target (x3 >= 0) its GetFinalEffect(p1, p2, p3) */
    "function gc_play_rows(name, x2, y2, queued, x3, y3) local w = gc_play_weapon(name)\n"
    "  if x3 and x3 >= 0 then return gc_effect_rows(w:GetFinalEffect(Pawn:GetSpace(), Point(x2, y2), Point(x3, y3)), queued, w.Explosion) end\n"
    "  return gc_effect_rows(w:GetSkillEffect(Pawn:GetSpace(), Point(x2, y2)), queued, w.Explosion) end\n"
    /* the second click's tiles: none unless TwoClick and not the weapon's
       IsTwoClickException(p1, p2) */
    "function gc_play_second(name, x2, y2) local w, out = gc_play_weapon(name), {}\n"
    "  local p1, p2 = Pawn:GetSpace(), Point(x2, y2)\n"
    "  if not (type(w.GetTwoClick) == 'function' and w:GetTwoClick()) then return out end\n"
    "  if type(w.IsTwoClickException) == 'function' and w:IsTwoClickException(p1, p2) then return out end\n"
    "  local pl = w:GetSecondTargetArea(p1, p2)\n"
    "  for i = 1, pl:size() do local p = pl:index(i); out[#out + 1] = p.x; out[#out + 1] = p.y end\n"
    "  return out end\n"
    /* the rows of a SkillEffect (its effect or q_effect list): 18 numbers and
       11 presentation values per row (Board:AddEffect uses it too, M1) */
    /* ex: the weapon's Explosion: the animation of each row on a tile that
       names none, with damage or not (preview recording 2026-12-21:
       Brute_Beetle's own damage, Ranged_Wide, Ranged_Ice; the Firefly's,
       Centipede's, Hornet's and Crab's attacks name theirs only there) */
    /* the item the row places (SpaceDamage.sItem: SnowmineAtk1's Freeze_Mine):
       GC_ITEM_DEATH 1, GC_ITEM_FREEZE 2, as gs_mission_item_kind */
    "function gc_item_kind(name) local it = type(name) == 'string' and name ~= '' and rawget(_G, name)\n"
    "  local d = type(it) == 'table' and it.Damage\n"
    "  if not d then return 0 end\n"
    "  return d.iDamage == DAMAGE_DEATH and 1 or d.iFrozen == 1 and 2 or 0 end\n"
    /* D15c: GcDamage.soon of each row: the time from the hit of the board row
       before, when both hit at once (no shot) or both are shells (one flight
       time for all) that nothing waits for */
    "function gc_rows_soon(list) local o, tm, k0 = {}, nil, nil\n"
    "  for i = 1, list:size() do local d = list:index(i) local k = gc_row_shot(d) local ok, mv = pcall(function() return d:IsMovement() end)\n"
    "    local w = type(d.fDelay) == 'number' and d.fDelay or 0\n"
    "    if ok and mv or w < 0 then tm = nil end\n"
    "    if not (ok and mv) and d.loc and d.loc.x >= 0 then\n"
    "      o[i] = tm and k == k0 and tm < 0.195 and 1 + math.floor(tm * 100 + 0.5) or 0\n"
    "      tm = (k == 0 or k == 3) and w >= 0 and 0 or nil k0 = k\n"
    "    else o[i] = 0 end\n"
    "    if tm and w > 0 then tm = tm + w end end\n"
    "  return o end\n"
    "function gc_effect_rows(fx, queued, ex) local out, pf, pm, now = {}, {}, nil, false\n"
    "  local w = ex ~= nil if type(ex) ~= 'string' then ex = '' end\n"
    "  local list = queued and fx.q_effect or fx.effect\n"
    /* a weapon preview of a Vek (platform --tip-board, tip_foe_round): the
       queued rows are the ones that play now (a weapon's; a death effect has no EX) */
    "  if w and rawget(_G, 'gc_tip_now') then list = queued and SkillEffect().effect or fx.q_effect end\n"
    "  local soon = gc_rows_soon(list)\n"
    "  for i = 1, list:size() do\n"
    "    local d = list:index(i)\n"
    "    out[#out + 1] = d.loc and d.loc.x or -1\n"
    "    out[#out + 1] = d.loc and d.loc.y or -1\n"
    "    for _, f in ipairs(F) do local v = d[f]\n"
    "      out[#out + 1] = type(v) == 'number' and v or (v == true and 1 or 0) end\n"
    "    local ok, mv = pcall(function() return d:IsMovement() end)\n"
    "    if ok and mv then local a, b = d:MoveStart(), d:MoveEnd()\n"
    "      out[#out + 1], out[#out + 2], out[#out + 3], out[#out + 4], out[#out + 5] = 1, a.x, a.y, b.x, b.y\n"
    "    else out[#out + 1], out[#out + 2], out[#out + 3], out[#out + 4], out[#out + 5] = 0, 0, 0, 0, 0 end\n"
    "    local kind, img, fx1, fy1 = gc_row_shot(d)\n"
    "    out[#out + 1] = type(d.iCrack) == 'number' and d.iCrack or 0\n"
    "    out[#out + 1] = gc_item_kind(d.sItem)\n"
    /* D21: at the same instant as the row before: that one has no delay and is no movement */
    "    out[#out + 1] = (now and 1 or 0) + 2 * soon[i]\n"
    "    now = (type(d.fDelay) ~= 'number' or d.fDelay == 0) and not (ok and mv)\n"
    /* AddLeap: the move row after its sImageMark row (gs_types.c) */
    "    if ok and mv and pm and pm:match('^advanced/combat/throw_%d%.png$') then kind = 5 end\n"
    /* AddTeleport: the move row before its two teleport marks (gs_types.c) */
    "    if ok and mv and i < list:size() and list:index(i + 1).sImageMark == 'advanced/combat/icons/icon_teleport_glow.png' then kind = 6 end\n"
    "    pm = d.sImageMark\n"
    "    local a = d.sAnimation\n"
    /* a row with no animation but a script (AddBounce, AddBoardShake, AddBurst
       are rows with an engine script): the script text after an '@' */
    "    if type(a) ~= 'string' or a == '' then local sc = d.sScript; a = type(sc) == 'string' and sc ~= '' and '@' .. sc or '' end\n"
    "    if a == '' and not (ok and mv) and d.loc and d.loc.x >= 0 then a = ex end\n"
    "    pf[#pf + 1] = a\n"
    "    pf[#pf + 1], pf[#pf + 2], pf[#pf + 3], pf[#pf + 4] = kind, img, fx1, fy1\n"
    "    pf[#pf + 1] = type(d.fDelay) == 'number' and d.fDelay or 0\n"
    /* the unit the row makes (SpaceDamage.sPawn: the Blobber's blob, the
       Spider's egg, walls) */
    "    pf[#pf + 1] = type(d.sPawn) == 'string' and d.sPawn or ''\n"
    /* the row's script text (SpaceDamage.sScript; gs_row_scripts) */
    "    pf[#pf + 1] = type(d.sScript) == 'string' and d.sScript or ''\n"
    /* the row's sound (SpaceDamage.sSound; SkillEffect:AddSound makes a row
       at (-1, -1) with it): M4, the sound effects */
    "    pf[#pf + 1] = type(d.sSound) == 'string' and d.sSound or ''\n"
    /* the aim's display: sImageMark, bHide + 2 bHideIcon + 4 bHidePath */
    "    pf[#pf + 1] = type(d.sImageMark) == 'string' and d.sImageMark or ''\n"
    "    pf[#pf + 1] = (d.bHide == true and 1 or 0) + (d.bHideIcon == true and 2 or 0) + (d.bHidePath == true and 4 or 0) + (d.bKO_Effect == true and 8 or 0)\n"
    "  end\n"
    "  return out, pf end\n"
    /* a dead unit's death effect (Pawn.IsDeathEffect, GetDeathEffect(point)
       on the type's table: AcidVat, BlobBoss) */
    /* and Explodes = true (Volatile Vek, Mission_Bomb's bomb, the Slug boss):
       "Explodes on death, dealing 1 damage to adjacent tiles" (the game's
       tooltip explode; as the Blast Psion's rule P2); its own tile too: a
       forest under it burns (P2d, corpus: 2 of 2). The picture: pr_anim.c death_fx */
    /* PN1, PN2: a live Smoldering Psion: a fire row on the dead Vek's tile (lab
       2026-12-23: road, sand, forest, rubble, smoke, acid burn, ice melts, water
       and a hole do not); a live Arachnid Psion: a SpiderlingEgg1 on it (road,
       ice, smoke; not on water or a hole) */
    "function gc_death_rows(t, x, y, blast, burn, egg) local c = rawget(_G, t)\n"
    "  if type(c) ~= 'table' then return nil end\n"
    "  local de = c.IsDeathEffect and type(c.GetDeathEffect) == 'function'\n"
    "  local ex = c.Explodes and not blast -- a unit that a live Blast Psion serves: the core exploded it (P2), once; a bomb: here (P2e)\n"
    "  if not de and not ex and not burn and not egg then return nil end\n"
    "  local p = Point(x, y)\n"
    "  local fx = de and c:GetDeathEffect(p) or SkillEffect()\n"
    "  if ex then for _, d in ipairs({ Point(0, -1), Point(1, 0), Point(0, 1), Point(-1, 0), Point(0, 0) }) do\n"
    "    local q = p + d; if Board:IsValid(q) then fx:AddDamage(SpaceDamage(q, 1)) end end end\n"
    "  if burn then local s = SpaceDamage(p, 0); s.iFire = EFFECT_CREATE; fx:AddDamage(s) end\n"
    "  local g = egg and Board:GetTerrain(p)\n"
    "  if g and g ~= TERRAIN_WATER and g ~= TERRAIN_HOLE and g ~= TERRAIN_LAVA then local s = SpaceDamage(p, 0); s.sPawn = 'SpiderlingEgg1'; fx:AddDamage(s) end\n"
    "  local rows, pf = gc_effect_rows(fx, false)\n"
    "  return rows, pf, (ex and not de) and true or false, ex and true or false end\n" /* the third: an explosion, no weapon damage (P2b); the fourth: it explodes (its picture) */
    "function gc_damage_space_rows(d, n) local fx = SkillEffect()\n"
    "  fx:AddDamage(type(n) == 'number' and SpaceDamage(d, n) or d); return gc_effect_rows(fx, false) end\n"
    "function gc_play_posscore(x, y) return ScorePositioning(Point(x, y), Pawn) end\n"
    /* M1: Board:GetDeployLocScore's temporary pawn: a melee, walking enemy
       with the base Pawn's ScoreDanger (-10) */
    "gc_deploy_pawn = { IsFlying = function() return false end, GetDangerScore = function() return -10 end,\n"
    "  IsFire = function() return false end, IsAvoidingMines = function() return false end,\n"
    "  GetCustomPositionScore = function() return 0 end, GetTeam = function() return TEAM_ENEMY end,\n"
    "  IsRanged = function() return false end }\n"
    /* the engine returns a whole number: 3.5 -> 4 (624 of 624 such tiles, log 0601) */
    "function gc_deploy_score(x, y) return math.floor(ScorePositioning(Point(x, y), gc_deploy_pawn) + 0.5) end\n"
    "function gc_play_tgtscore(name, x1, y1, x2, y2)\n"
    "  return gc_play_weapon(name):GetTargetScore(Point(x1, y1), Point(x2, y2)) end\n";

int gs_play_init(GsScript *gs, char *err, size_t cap)
{
    lua_State *L = gs_lua(gs);
    if (luaL_dostring(L, HELPERS) != 0 || luaL_dostring(L, OBJECTIVES) != 0 || luaL_dostring(L, MISSION) != 0) {
        snprintf(err, cap, "%s", lua_tostring(L, -1));
        lua_pop(L, 1);
        return -1;
    }
    return 0;
}

/* Set the state and Pawn, push the helper; returns the stack top before, or -1. */
static int begin(GsScript *gs, GcState *st, int32_t id, const char *fn, char *err, size_t cap)
{
    lua_State *L = gs_lua(gs);
    if (!gc_pawn_find(st, id)) {
        snprintf(err, cap, "no pawn %ld", (long)id);
        return -1;
    }
    int top = lua_gettop(L);
    gs_set_state(gs, st);
    gs_push_pawn(gs, id);
    lua_setglobal(L, "Pawn");
    lua_getglobal(L, fn);
    return top;
}

static int call(GsScript *gs, int top, int nargs, int nres, char *err, size_t cap)
{
    lua_State *L = gs_lua(gs);
    if (lua_pcall(L, nargs, nres, 0) != 0) {
        snprintf(err, cap, "%s", lua_tostring(L, -1) ? lua_tostring(L, -1) : "?");
        lua_settop(L, top);
        /* a runaway call that hit the memory guard leaves its garbage; Lua
           5.1 does not collect before it fails an allocation, so the next
           unprotected call would panic (2026-11-13) */
        lua_gc(L, LUA_GCCOLLECT, 0);
        gs_set_state(gs, NULL);
        return -1;
    }
    return 0;
}

static void end(GsScript *gs, int top)
{
    lua_settop(gs_lua(gs), top);
    gs_set_state(gs, NULL);
}

int gs_pawn_move(GsScript *gs, GcState *st, int32_t id, int *speed, int *profile, char *err, size_t cap)
{
    int top = begin(gs, st, id, "gc_play_move", err, cap);
    if (top < 0 || call(gs, top, 0, 2, err, cap) != 0)
        return -1;
    lua_State *L = gs_lua(gs);
    if (!lua_isnumber(L, -2) || !lua_isnumber(L, -1)) {
        snprintf(err, cap, "no MoveSpeed or path profile");
        end(gs, top);
        return -1;
    }
    *speed = (int)lua_tointeger(L, -2);
    *profile = (int)lua_tointeger(L, -1);
    end(gs, top);
    const GcPawn *p = gc_pawn_find(st, id);
    if (p)
        *speed += gs_skill_move(gs, st, p);
    GcPoint aim;
    int ordered = gs_pawn_orders(gs, id, &aim); /* Pawn:SetMoveSpeed */
    if (ordered >= 0)
        *speed = ordered;
    return 0;
}

/* the weapon in use, its place in SkillList from 0: the planned attack's, else
   what the type's GetWeapon says now (gc_play_choice) */
static int weapon_choice(GsScript *gs, GcState *st, int32_t id)
{
    const GcPawn *p = gc_pawn_find(st, id);
    char e2[200];
    if (!p || p->team != GC_TEAM_ENEMY)
        return 0;
    if (p->flags & GC_PAWN_QUEUED)
        return p->queue_skill;
    int top = begin(gs, st, id, "gc_play_choice", e2, sizeof e2);
    if (top < 0 || call(gs, top, 0, 1, e2, sizeof e2) != 0)
        return 0;
    int k = (int)lua_tointeger(gs_lua(gs), -1) - 1;
    end(gs, top);
    return k > 0 && k < GS_WEAPONS_MAX ? k : 0;
}

int gs_pawn_weapons(GsScript *gs, GcState *st, int32_t id, char names[GS_WEAPONS_MAX][GS_NAME_LEN], char *err,
                    size_t cap)
{
    int top = begin(gs, st, id, "gc_play_weapons", err, cap);
    if (top < 0 || call(gs, top, 0, 1, err, cap) != 0)
        return -1;
    lua_State *L = gs_lua(gs);
    int n = (int)lua_objlen(L, -1);
    if (n > GS_WEAPONS_MAX)
        n = GS_WEAPONS_MAX;
    for (int i = 0; i < n; i++) {
        lua_rawgeti(L, -1, i + 1);
        snprintf(names[i], GS_NAME_LEN, "%s", lua_tostring(L, -1) ? lua_tostring(L, -1) : "?");
        lua_pop(L, 1);
    }
    end(gs, top);
    /* the first one is the one in use: planned, or the one it takes now */
    const GcPawn *p = gc_pawn_find(st, id);
    int k = n > 1 ? weapon_choice(gs, st, id) : 0;
    if (p && k > 0 && k < n) {
        char nm[GS_NAME_LEN];
        memcpy(nm, names[k], sizeof nm);
        memmove(names[1], names[0], (size_t)k * sizeof names[0]);
        memcpy(names[0], nm, sizeof nm);
    }
    return n;
}

/* A target area (x, y, x, y, ...) at the top of the stack: its tiles on the
   board. Some scripts list 0 to the board's size (Support_TC_Bombline: 81
   points; its last column was cut off until 2026-12-25); a list that is still
   longer than max gives each tile once. */
static int take_area(lua_State *L, const GcState *st, GcPoint *out, int max)
{
    int len = (int)lua_objlen(L, -1) / 2, n = 0;
    for (int once = 0; once < 2; once++) {
        n = 0;
        int over = 0;
        for (int i = 0; i < len && !over; i++) {
            lua_rawgeti(L, -1, 2 * i + 1);
            lua_rawgeti(L, -2, 2 * i + 2);
            int x = (int)lua_tointeger(L, -2), y = (int)lua_tointeger(L, -1), had = 0;
            lua_pop(L, 2);
            if (x < 0 || y < 0 || x >= st->width || y >= st->height)
                continue;
            for (int k = 0; once && k < n && !had; k++)
                had = out[k].x == x && out[k].y == y;
            if (had)
                continue;
            if (n < max)
                out[n++] = (GcPoint){ (int8_t)x, (int8_t)y };
            else
                over = 1;
        }
        if (!over)
            break;
    }
    return n;
}

int gs_target_area(GsScript *gs, GcState *st, int32_t id, const char *weapon, GcPoint *out, int max, char *err,
                   size_t cap)
{
    int top = begin(gs, st, id, "gc_play_area", err, cap);
    if (top < 0)
        return -1;
    lua_pushstring(gs_lua(gs), weapon);
    if (call(gs, top, 1, 1, err, cap) != 0)
        return -1;
    lua_State *L = gs_lua(gs);
    int n = take_area(L, st, out, max);
    end(gs, top);
    return n;
}

/* The presentation fields of gc_effect_rows (the table at idx, 11 values a
   row) into fx; returns the row count. */
static int lua_fx(lua_State *L, int idx, GsRowFx *fx, int max)
{
    if (!lua_checkstack(L, 14))
        return 0;
    lua_pushvalue(L, idx);
    int nf = (int)lua_objlen(L, -1) / 11;
    for (int r = 0; r < nf && r < max; r++) {
        GsRowFx *f = &fx[r];
        memset(f, 0, sizeof *f);
        lua_rawgeti(L, -1, r * 11 + 1);
        snprintf(f->anim, sizeof f->anim, "%s", lua_isstring(L, -1) ? lua_tostring(L, -1) : "");
        if (f->anim[0] == '@') { /* a script row: the tile bounce is kept, the others are not shown yet */
            int bx, by, bn;
            if (sscanf(f->anim, "@Board:Bounce(Point( %d, %d ),%d)", &bx, &by, &bn) == 3) {
                f->bounce = (int8_t)(bn > 100 ? 100 : bn < -100 ? -100 : bn);
                f->bounce_at = (GcPoint){ (int8_t)bx, (int8_t)by };
            }
            f->anim[0] = '\0';
        }
        lua_rawgeti(L, -2, r * 11 + 2);
        f->kind = (int8_t)lua_tointeger(L, -1);
        lua_rawgeti(L, -3, r * 11 + 3);
        snprintf(f->image, sizeof f->image, "%s", lua_isstring(L, -1) ? lua_tostring(L, -1) : "");
        lua_rawgeti(L, -4, r * 11 + 4);
        lua_rawgeti(L, -5, r * 11 + 5);
        f->from = (GcPoint){ (int8_t)lua_tointeger(L, -2), (int8_t)lua_tointeger(L, -1) };
        lua_rawgeti(L, -6, r * 11 + 6);
        f->delay = (float)lua_tonumber(L, -1);
        lua_rawgeti(L, -7, r * 11 + 7);
        snprintf(f->spawn, sizeof f->spawn, "%s", lua_isstring(L, -1) ? lua_tostring(L, -1) : "");
        lua_rawgeti(L, -8, r * 11 + 8);
        snprintf(f->script, sizeof f->script, "%s", lua_isstring(L, -1) ? lua_tostring(L, -1) : "");
        lua_rawgeti(L, -9, r * 11 + 9);
        snprintf(f->sound, sizeof f->sound, "%s", lua_isstring(L, -1) ? lua_tostring(L, -1) : "");
        lua_rawgeti(L, -10, r * 11 + 10);
        snprintf(f->mark, sizeof f->mark, "%s", lua_isstring(L, -1) ? lua_tostring(L, -1) : "");
        lua_rawgeti(L, -11, r * 11 + 11);
        int hide = (int)lua_tointeger(L, -1);
        f->hide = (int8_t)(hide & 1);
        f->hide_icon = (int8_t)(hide >> 1 & 1);
        f->hide_path = (int8_t)(hide >> 2 & 1);
        f->ko = (int8_t)(hide >> 3 & 1);
        lua_pop(L, 11);
    }
    lua_pop(L, 1);
    return nf < max ? nf : max;
}

static const GcPoint NO_P3 = { -1, -1 };

static int rows_of(GsScript *gs, GcState *st, int32_t id, const char *weapon, GcPoint target, GcPoint target2,
                   int queued, GcDamage *rows, GsRowFx *fx, int max, char *err, size_t cap)
{
    int top = begin(gs, st, id, "gc_play_rows", err, cap);
    if (top < 0)
        return -1;
    lua_State *L = gs_lua(gs);
    lua_pushstring(L, weapon);
    lua_pushinteger(L, target.x);
    lua_pushinteger(L, target.y);
    lua_pushboolean(L, queued);
    lua_pushinteger(L, target2.x);
    lua_pushinteger(L, target2.y);
    if (call(gs, top, 6, 2, err, cap) != 0)
        return -1;
    /* the presentation fields: 8 values per row */
    if (fx)
        lua_fx(L, lua_gettop(L), fx, max);
    lua_pop(L, 1);
    int n = gs_lua_rows(L, -1, rows, max);
    if (n < 0) {
        snprintf(err, cap, "%d row values (more than %d rows?)", (int)lua_objlen(L, -1), max);
        end(gs, top);
        return -1;
    }
    end(gs, top);
    return n;
}

int gs_lua_rows(lua_State *L, int idx, GcDamage *rows, int max)
{
    int len = (int)lua_objlen(L, idx);
    enum { N = 18 };
    if (len % N != 0 || len / N > max)
        return -1;
    int v[N];
    for (int r = 0; r < len / N; r++) {
        for (int k = 0; k < N; k++) {
            lua_rawgeti(L, idx, r * N + k + 1);
            v[k] = (int)lua_tointeger(L, -1);
            lua_pop(L, 1);
        }
        GcDamage d = { (int8_t)v[0], (int8_t)v[1], (int16_t)v[2], (int8_t)v[3], (int8_t)v[4],
                       (int8_t)v[5], (int8_t)v[6], (int8_t)v[7], (int8_t)v[8], (int16_t)v[9],
                       (int8_t)v[10], { (int8_t)v[11], (int8_t)v[12] }, { (int8_t)v[13], (int8_t)v[14] }, 0, 0, (int8_t)v[15] };
        d.item = (int8_t)v[16];
        d.now = (int8_t)(v[17] & 1);
        d.soon = (int8_t)(v[17] >> 1);
        memset(&rows[r], 0, sizeof rows[r]);
        rows[r] = d;
    }
    return len / N;
}

int gs_skill_rows(GsScript *gs, GcState *st, int32_t id, const char *weapon, GcPoint target, GcDamage *rows, int max,
                  char *err, size_t cap)
{
    return rows_of(gs, st, id, weapon, target, NO_P3, 0, rows, NULL, max, err, cap);
}

int gs_queued_rows(GsScript *gs, GcState *st, int32_t id, const char *weapon, GcPoint target, GcDamage *rows, int max,
                   char *err, size_t cap)
{
    return rows_of(gs, st, id, weapon, target, NO_P3, 1, rows, NULL, max, err, cap);
}

int gs_rows_fx(GsScript *gs, GcState *st, int32_t id, const char *weapon, GcPoint target, int queued, GcDamage *rows,
               GsRowFx *fx, int max, char *err, size_t cap)
{
    return rows_of(gs, st, id, weapon, target, NO_P3, queued, rows, fx, max, err, cap);
}

int gs_rows_fx2(GsScript *gs, GcState *st, int32_t id, const char *weapon, GcPoint target, GcPoint target2,
                GcDamage *rows, GsRowFx *fx, int max, char *err, size_t cap)
{
    return rows_of(gs, st, id, weapon, target, target2, 0, rows, fx, max, err, cap);
}

int gs_second_area(GsScript *gs, GcState *st, int32_t id, const char *weapon, GcPoint target, GcPoint *out, int max,
                   char *err, size_t cap)
{
    int top = begin(gs, st, id, "gc_play_second", err, cap);
    if (top < 0)
        return -1;
    lua_State *L = gs_lua(gs);
    lua_pushstring(L, weapon);
    lua_pushinteger(L, target.x);
    lua_pushinteger(L, target.y);
    if (call(gs, top, 3, 1, err, cap) != 0)
        return -1;
    int n = take_area(L, st, out, max);
    end(gs, top);
    return n;
}

/* Move pawn id to tile at for one scoring call (G7 step 6a); returns its tile before. */
static GcPoint place(GcState *st, int32_t id, GcPoint at)
{
    GcPawn *pw = gc_pawn_find(st, id);
    GcPoint old = pw ? pw->pos : at;
    if (pw)
        pw->pos = at;
    return old;
}

static int number_result(GsScript *gs, int top, double *out, const char *what, char *err, size_t cap)
{
    lua_State *L = gs_lua(gs);
    if (!lua_isnumber(L, -1)) {
        snprintf(err, cap, "%s returned no number", what);
        end(gs, top);
        return -1;
    }
    *out = lua_tonumber(L, -1);
    end(gs, top);
    return 0;
}

int gs_position_score(GsScript *gs, GcState *st, int32_t id, GcPoint at, GcPoint p, double *out, char *err,
                      size_t cap)
{
    GcPoint old = place(st, id, at);
    int top = begin(gs, st, id, "gc_play_posscore", err, cap), r = -1;
    if (top >= 0) {
        lua_pushinteger(gs_lua(gs), p.x);
        lua_pushinteger(gs_lua(gs), p.y);
        if (call(gs, top, 2, 1, err, cap) == 0)
            r = number_result(gs, top, out, "ScorePositioning", err, cap);
    }
    place(st, id, old);
    return r;
}

int gs_target_score(GsScript *gs, GcState *st, int32_t id, const char *weapon, GcPoint at, GcPoint target,
                    double *out, char *err, size_t cap)
{
    GcPoint old = place(st, id, at);
    int top = begin(gs, st, id, "gc_play_tgtscore", err, cap), r = -1;
    if (top >= 0) {
        lua_State *L = gs_lua(gs);
        lua_pushstring(L, weapon);
        lua_pushinteger(L, at.x);
        lua_pushinteger(L, at.y);
        lua_pushinteger(L, target.x);
        lua_pushinteger(L, target.y);
        if (call(gs, top, 5, 1, err, cap) == 0)
            r = number_result(gs, top, out, "GetTargetScore", err, cap);
    }
    place(st, id, old);
    return r;
}

int gs_target_area_at(GsScript *gs, GcState *st, int32_t id, const char *weapon, GcPoint at, GcPoint *out, int max,
                      char *err, size_t cap)
{
    GcPoint old = place(st, id, at);
    int n = gs_target_area(gs, st, id, weapon, out, max, err, cap);
    place(st, id, old);
    return n;
}

static int add_tile(const GcState *st, GcPoint q, GcPoint *out, int n, int max)
{
    if (!gc_in_board(st, q))
        return n;
    for (int k = 0; k < n; k++)
        if (out[k].x == q.x && out[k].y == q.y)
            return n;
    if (n < max)
        out[n++] = q;
    return n;
}

/* The tiles after a up to b in a straight line. */
static int add_line(const GcState *st, GcPoint a, GcPoint b, GcPoint *out, int n, int max)
{
    int dx = (b.x > a.x) - (b.x < a.x), dy = (b.y > a.y) - (b.y < a.y);
    if ((dx != 0) == (dy != 0))
        return n;
    while (a.x != b.x || a.y != b.y) {
        a.x = (int8_t)(a.x + dx);
        a.y = (int8_t)(a.y + dy);
        n = add_tile(st, a, out, n, max);
    }
    return n;
}

static int queued_tiles(GsScript *gs, GcState *st, int paths, GcPoint *out, int max, int *skipped, char *err, size_t cap)
{
    int n = 0;
    *skipped = 0;
    char names[GS_WEAPONS_MAX][GS_NAME_LEN];
    for (int i = 0; i < st->pawn_count; i++) {
        GcPawn *p = &st->pawns[i];
        if (!(p->flags & GC_PAWN_QUEUED) || p->health <= 0 || p->pos.x < 0)
            continue;
        if (!(p->flags & GC_PAWN_HISTORY)) { /* queued without a known target (a replay) */
            (*skipped)++;
            continue;
        }
        GcPoint t;
        if (!gc_queued_aim(st, p, &t)) /* T6c */
            continue;
        if (gs_pawn_weapons(gs, st, p->id, names, err, cap) < 1)
            return -1;
        GcDamage rows[64];
        static GsRowFx fx[64];
        int nr = gs_rows_fx(gs, st, p->id, names[0], t, 1, rows, paths ? fx : NULL, 64, err, cap);
        if (nr < 0) {
            char e2[200];
            snprintf(e2, sizeof e2, "%s from (%d,%d) at (%d,%d): %s", names[0], p->pos.x, p->pos.y, t.x, t.y, err);
            snprintf(err, cap, "%s", e2);
            return -1;
        }
        for (int r = 0; r < nr; r++) {
            GcPoint q = { rows[r].x, rows[r].y };
            /* G5 result 15: the scoring also sees the whole path of a shot or a
               charge as targeted (log 0601: 14 of 14 path tiles) */
            if (paths && rows[r].moves)
                n = add_line(st, rows[r].from, rows[r].to, out, n, max);
            else if (paths && fx[r].kind == GS_FX_PROJECTILE)
                n = add_line(st, p->pos, q, out, n, max);
            if (rows[r].damage != 0 || rows[r].push != 4)
                n = add_tile(st, q, out, n, max);
        }
    }
    return n;
}

int gs_targeted_from_queue(GsScript *gs, GcState *st, GcPoint *out, int max, int *skipped, char *err, size_t cap)
{
    return queued_tiles(gs, st, 0, out, max, skipped, err, cap);
}

int gs_enemy_options(GsScript *gs, GcState *st, int32_t id, int edge_mode, GcAiOption *opts, int *skipped, char *err,
                     size_t cap)
{
    static GcPointSet reach;
    GcPawn *pw = gc_pawn_find(st, id);
    if (!pw || pw->pos.x < 0) {
        snprintf(err, cap, "no pawn %ld on the board", (long)id);
        return -1;
    }
    GcPoint start = pw->pos;
    int speed = 0, prof = 0;
    char names[GS_WEAPONS_MAX][GS_NAME_LEN];
    if (gs_pawn_move(gs, st, id, &speed, &prof, err, cap) != 0)
        return -1;
    GcPoint aim;
    int ordered = gs_pawn_orders(gs, id, &aim);
    if (gc_reachable(st, id, speed, prof, &reach) < 0) {
        snprintf(err, cap, "no reach for pawn %ld", (long)id);
        return -1;
    }
    if (ordered == 0)
        reach.count = 0; /* only the tile it stands on */
    int nw = gs_pawn_weapons(gs, st, id, names, err, cap);
    if (nw < 0)
        return -1;
    GcPoint tg[64];
    int ntg = queued_tiles(gs, st, 1, tg, 64, skipped, err, cap);
    if (ntg < 0)
        return -1;
    gs_set_targeted(gs, tg, ntg);
    int n = 0, good = 0;
    const GcPoint *hist = (pw->flags & GC_PAWN_HISTORY) ? &pw->last_target : NULL;
    for (int i = 1; i < reach.count; i++) { /* the engine's scan order: x, then y */
        GcPoint t = reach.tiles[i];
        int j = i;
        for (; j > 0 && (reach.tiles[j - 1].x > t.x || (reach.tiles[j - 1].x == t.x && reach.tiles[j - 1].y > t.y)); j--)
            reach.tiles[j] = reach.tiles[j - 1];
        reach.tiles[j] = t;
    }
    for (int i = 0; i <= reach.count; i++) {
        GcPoint t = i < reach.count ? reach.tiles[i] : start;
        /* G5 result 15: an edge tile is scored only while no inner tile has a
           total above 5 (tile probes, 6007 of 6026 edge tiles) */
        int edge = t.x == 0 || t.x == st->width - 1 || t.y == 0 || t.y == st->height - 1;
        if (edge_mode == GS_EDGES_SKIP && edge && good) /* the start tile too (log 0601: 43 of 43 Hornets) */
            continue;
        GcAiOption *o = &opts[n++];
        memset(o, 0, sizeof *o);
        o->tile = t;
        if (gs_position_score(gs, st, id, t, t, &o->pos, err, cap) != 0)
            return -1;
        GcPoint area[GC_AI_TARGETS];
        /* G5 result 15: no attack from smoke is scored */
        int smoke = (gc_tile_c(st, t)->flags & GC_TILE_SMOKE) && !gs_type_flag(gs, pw->type, "IgnoreSmoke");
        int na = nw < 1 || smoke ? 0 : gs_target_area_at(gs, st, id, names[0], t, area, GC_AI_TARGETS, err, cap);
        if (na < 0)
            return -1;
        gs_take_deploy_calls(gs);
        for (int k = 0; k < na; k++) {
            if (gs_target_score(gs, st, id, names[0], t, area[k], &o->scores[o->ntargets], err, cap) != 0)
                return -1;
            o->targets[o->ntargets++] = area[k];
        }
        o->pre = 3 * gs_take_deploy_calls(gs);
        good |= !edge && gc_ai_total(o, hist) > GC_AI_GOOD;
    }
    return n;
}

int gs_enemy_choose(GsScript *gs, GcState *st, int32_t id, uint32_t seed, int edge_mode, GcAiChoice *out, char *err,
                    size_t cap)
{
    static GcAiOption opts[GC_BOARD_MAX * GC_BOARD_MAX];
    int skipped = 0;
    int n = gs_enemy_options(gs, st, id, edge_mode, opts, &skipped, err, cap);
    if (n < 0)
        return -1;
    GcPawn *pw = gc_pawn_find(st, id);
    GcPoint start = pw->pos;
    const GcPoint *hist = (pw->flags & GC_PAWN_HISTORY) ? &pw->last_target : NULL;
    GcPoint h;
    if (hist) {
        h = *hist;
        hist = &h;
    }
    { /* the target its mission ordered (Pawn:SetPriorityTarget), while the weapon reaches it from where it stands */
        GcPoint aim;
        gs_pawn_orders(gs, id, &aim);
        int from = -1, at = -1;
        for (int i = 0; aim.x >= 0 && i < n; i++)
            if (opts[i].tile.x == start.x && opts[i].tile.y == start.y)
                for (int k = 0; k < opts[i].ntargets; k++)
                    if (opts[i].targets[k].x == aim.x && opts[i].targets[k].y == aim.y)
                        from = i, at = k;
        if (at >= 0) {
            opts[0] = opts[from];
            opts[0].targets[0] = aim;
            opts[0].scores[0] = opts[from].scores[at] > 0 ? opts[from].scores[at] : 1;
            opts[0].ntargets = 1;
            n = 1;
        }
    }
    if (gc_ai_choose(opts, n, start, hist, st->width, st->height, seed, out) != 0) {
        snprintf(err, cap, "no choice for pawn %ld (%s, %d options, history %d)", (long)id, pw->type, n,
                 hist != NULL);
        return -1;
    }
    if (skipped)
        out->flags |= GC_AI_PARTIAL_TARGETED;
    return 0;
}

int gs_env_marks(GsScript *gs, GcState *st, const char *cls, const char *fields, GsMark *out, int max, char *err,
                 size_t cap)
{
    lua_State *L = gs_lua(gs);
    int top = lua_gettop(L);
    gs_set_state(gs, st);
    lua_getglobal(L, "gc_env_marks");
    lua_pushstring(L, cls);
    lua_pushstring(L, fields ? fields : "");
    if (call(gs, top, 2, 1, err, cap) != 0)
        return -1;
    int n = 0, len = (int)lua_objlen(L, -1);
    for (int i = 1; i <= len && n < max; i++) {
        lua_rawgeti(L, -1, i);
        GsMark *m = &out[n];
        memset(m, 0, sizeof *m);
        lua_rawgeti(L, -1, 1);
        lua_rawgeti(L, -2, 2);
        lua_rawgeti(L, -3, 3);
        lua_rawgeti(L, -4, 4);
        if (lua_isnumber(L, -4) && lua_isnumber(L, -3) && lua_isstring(L, -2)) {
            m->x = (int8_t)lua_tointeger(L, -4);
            m->y = (int8_t)lua_tointeger(L, -3);
            snprintf(m->image, sizeof m->image, "%s", lua_tostring(L, -2));
            if (lua_istable(L, -1)) {
                static const char *const k[4] = { "r", "g", "b", "a" };
                int v[4] = { 255, 255, 255, 255 };
                for (int c = 0; c < 4; c++) {
                    lua_getfield(L, -1, k[c]);
                    if (lua_isnumber(L, -1))
                        v[c] = (int)(c == 3 && lua_tonumber(L, -1) <= 1.0 ? lua_tonumber(L, -1) * 255 : lua_tonumber(L, -1));
                    lua_pop(L, 1);
                }
                m->rgba = (uint32_t)v[0] << 24 | (uint32_t)v[1] << 16 | (uint32_t)v[2] << 8 | (uint32_t)v[3];
                m->has_color = 1;
            }
            n++;
        }
        lua_pop(L, 5);
    }
    end(gs, top);
    return n;
}

int gs_tile_desc(GsScript *gs, GcState *st, GcPoint c, GsTileDesc *out)
{
    lua_State *L = gs_lua(gs);
    int top = lua_gettop(L);
    char err[120];
    memset(out, 0, sizeof *out);
    gs_set_state(gs, st);
    lua_getglobal(L, "gc_tile_desc");
    lua_pushinteger(L, c.x);
    lua_pushinteger(L, c.y);
    if (call(gs, top, 2, 1, err, sizeof err) != 0)
        return -1;
    char *f[5] = { out->title, out->text, out->mark_title, out->mark_text, out->mark_image };
    for (int i = 0; i < 5 && lua_istable(L, top + 1); i++) {
        lua_rawgeti(L, top + 1, i + 1);
        snprintf(f[i], i == 1 || i == 3 ? sizeof out->text : sizeof out->title, "%s", lua_isstring(L, -1) ? lua_tostring(L, -1) : "");
        lua_pop(L, 1);
    }
    if (lua_istable(L, top + 1)) {
        lua_rawgeti(L, top + 1, 6);
        out->mark_rgb = (uint32_t)lua_tointeger(L, -1);
        lua_rawgeti(L, top + 1, 7);
        out->alone = (int)lua_tointeger(L, -1);
        lua_rawgeti(L, top + 1, 8);
        snprintf(out->id, sizeof out->id, "%s", lua_isstring(L, -1) ? lua_tostring(L, -1) : "");
        lua_rawgeti(L, top + 1, 9);
        snprintf(out->mark_id, sizeof out->mark_id, "%s", lua_isstring(L, -1) ? lua_tostring(L, -1) : "");
        lua_pop(L, 4);
    }
    end(gs, top);
    return out->title[0] || out->mark_title[0];
}

int gs_objectives(GsScript *gs, GcState *st, const char *cls, const char *fields, GsObjective *out, int max,
                  char *err, size_t cap)
{
    lua_State *L = gs_lua(gs);
    int top = lua_gettop(L);
    gs_set_state(gs, st);
    lua_getglobal(L, "gc_objectives");
    lua_pushstring(L, cls);
    lua_pushstring(L, fields ? fields : "");
    if (call(gs, top, 2, 1, err, cap) != 0)
        return -1;
    int n = 0, len = (int)lua_objlen(L, -1);
    for (int i = 1; i <= len && n < max; i++) {
        lua_rawgeti(L, -1, i);
        GsObjective *o = &out[n];
        memset(o, 0, sizeof *o);
        o->status = -1;
        int alen = lua_istable(L, -1) ? (int)lua_objlen(L, -1) : 0;
        for (int a = 1; a <= alen; a++) {
            lua_rawgeti(L, -1, a);
            if (a == 1 && lua_type(L, -1) == LUA_TSTRING)
                snprintf(o->id, sizeof o->id, "%s", lua_tostring(L, -1));
            else if (lua_type(L, -1) == LUA_TSTRING && o->nargs < GS_OBJ_ARGS)
                snprintf(o->args[o->nargs++], sizeof o->args[0], "%s", lua_tostring(L, -1));
            else if (lua_type(L, -1) == LUA_TNUMBER && o->status < 0)
                o->status = (int)lua_tointeger(L, -1); /* the first number: the status (OBJ_*) */
            else if (lua_type(L, -1) == LUA_TNUMBER && o->nnum < 3)
                o->num[o->nnum++] = (int)lua_tointeger(L, -1);
            lua_pop(L, 1);
        }
        if (o->id[0])
            n++;
        lua_pop(L, 1);
    }
    end(gs, top);
    return n;
}

int gs_mission_begin(GsScript *gs, GcState *st, const char *cls, const char *fields, const char *enemies, int sector,
                     const char *env_class, const char *env_fields, const char *end_fields, char *err, size_t cap)
{
    lua_State *L = gs_lua(gs);
    int top = lua_gettop(L);
    gs_set_state(gs, st);
    lua_getglobal(L, "gc_mission_begin");
    lua_pushstring(L, cls);
    lua_pushstring(L, fields ? fields : "");
    lua_pushstring(L, enemies ? enemies : "");
    lua_pushinteger(L, sector > 0 ? sector : 2);
    lua_pushstring(L, env_class ? env_class : "");
    lua_pushstring(L, env_fields ? env_fields : "");
    lua_pushstring(L, end_fields ? end_fields : "");
    if (call(gs, top, 7, 1, err, cap) != 0)
        return -1;
    end(gs, top);
    /* A mission played from its first turn has counted nothing yet: the
       recorded start fields lack BlockedSpawns in 69 of 136 replays and
       some hold a later value, and the end fields then gave the end count
. */
    if (st->turn <= 1)
        luaL_dostring(L, "local m = gc_live_mission; if m then m.BlockedSpawns = 0; m.KilledVek = 0 end; gc_event_counts = {}; gc_dead_counted = {}");
    return 0;
}

void gs_add_event(GsScript *gs, int event, int n)
{
    lua_State *L = gs_lua(gs);
    if (n <= 0)
        return;
    lua_getglobal(L, "gc_event_counts");
    if (!lua_istable(L, -1)) {
        lua_pop(L, 1);
        lua_newtable(L);
        lua_pushvalue(L, -1);
        lua_setglobal(L, "gc_event_counts");
    }
    lua_rawgeti(L, -1, event);
    int have = (int)lua_tointeger(L, -1);
    lua_pop(L, 1);
    lua_pushinteger(L, have + n);
    lua_rawseti(L, -2, event);
    lua_pop(L, 1);
}

/* VM 2026-12-25: the marks of 3 of 3 queued attacks went with the smoke or the
   ice and did not come back when the smoke was taken away, when the unit was
   pushed out, when a hit broke the ice; none attacked. Corpus: 103 enemies
   frozen and 25 smoked in a player turn, free again at End Turn: 0 attacked. A
   row that makes smoke and pushes the unit out of it leaves the attack (2 of
   2): the place after the effect counts. */
void gs_attacks_lost(GsScript *gs, GcState *st)
{
    for (int i = 0; i < st->pawn_count; i++) {
        GcPawn *p = &st->pawns[i];
        if (!(p->flags & GC_PAWN_QUEUED))
            continue;
        const GcTile *t = gc_tile_c(st, p->pos);
        if ((p->flags & GC_PAWN_FROZEN) || (t && (t->flags & GC_TILE_SMOKE) && !gs_type_flag(gs, p->type, "IgnoreSmoke")))
            p->flags &= ~(uint32_t)GC_PAWN_QUEUED;
    }
}

void gs_note_events(GsScript *gs, const GcState *before, const GcState *after)
{
    /* the engine's events (constants of engine_api.txt): EVENT_ENEMY_KILLED 2,
       EVENT_MOUNTAIN_DESTROYED 3 (lab probes events, events2 and killtypes,
       2026-12-25) */
    /* every enemy death counts, whatever killed it (tester 2026-12-03:
       indirect kills did not count), but not that of a Minor type (egg,
       Spiderling, blob, totem): KilledVek at the mission end equals the enemies
       gone without them in 421 of 422 missions of the corpus, with them in
       356; each once: gc_dead_counted holds the ids counted */
    lua_State *L = gs_lua(gs);
    lua_getglobal(L, "gc_dead_counted");
    if (!lua_istable(L, -1)) {
        lua_pop(L, 1);
        lua_newtable(L);
        lua_pushvalue(L, -1);
        lua_setglobal(L, "gc_dead_counted");
    }
    int killed = 0, mountains = 0, acid = 0, platforms = 0;
    for (int i = 0; i < before->pawn_count; i++) {
        const GcPawn *p = &before->pawns[i];
        if (p->team != GC_TEAM_ENEMY || p->health <= 0 || (p->flags & GC_PAWN_DEAD))
            continue;
        const GcPawn *q = NULL;
        for (int k = 0; k < after->pawn_count; k++)
            if (after->pawns[k].id == p->id)
                q = &after->pawns[k];
        if (!q || q->health <= 0 || (q->flags & GC_PAWN_DEAD)) {
            lua_rawgeti(L, -1, p->id);
            int counted = lua_toboolean(L, -1);
            lua_pop(L, 1);
            if (!counted) {
                killed += !gs_minor_type(L, p->type);
                /* EVENT_ACID_DESTROYED (18, the recorder's constants): an
                   enemy, also a Minor one (lab), that dies with acid on it (Mission_AcidTank's
                   AcidKills, log 0707: its 0 -> 1 rise at one acid Scorpion1's
                   death; tester 2026-12-10: "the killing Vek infected with
                   acid bonus objective doesn't seem to register kills") */
                acid += (p->flags & GC_PAWN_ACID) != 0;
                lua_pushboolean(L, 1);
                lua_rawseti(L, -2, p->id);
            }
        }
    }
    lua_pop(L, 1);
    /* a mountain that damage destroys leaves rubble; one that turns into
       another terrain does not count (lab). In the game a deadly row that also
       makes a chasm counts: no mission that asks this count (Mission_Force)
       has such a row */
    for (int i = 0; i < before->width * before->height; i++)
        mountains += before->tiles[i].terrain == 4 && after->tiles[i].terrain == 2;
    /* EVENT_REPAIR_PICKUP (72): a repair platform that a mech used (I4); a Vek
       or a hit gives none (lab) */
    for (int i = 0; before->item_kind == GC_ITEM_REPAIR && i < before->width * before->height; i++) {
        const GcPawn *q = (before->tiles[i].flags & GC_TILE_ITEM) && !(after->tiles[i].flags & GC_TILE_ITEM)
                              ? gc_pawn_at((GcState *)after, (GcPoint){ (int8_t)(i % before->width), (int8_t)(i / before->width) }) : NULL;
        platforms += q && (q->flags & GC_PAWN_MECH);
    }
    gs_add_event(gs, 2, killed);
    gs_add_event(gs, 3, mountains);
    gs_add_event(gs, 18, acid);
    gs_add_event(gs, 72, platforms);
}

int gs_mission_call(GsScript *gs, GcState *st, const char *name, int *result, char *err, size_t cap)
{
    lua_State *L = gs_lua(gs);
    int top = lua_gettop(L);
    gs_set_state(gs, st);
    lua_getglobal(L, "gc_mission_hook");
    lua_pushstring(L, name);
    if (call(gs, top, 1, 2, err, cap) != 0)
        return -1;
    int ran = lua_toboolean(L, -2);
    if (result)
        *result = lua_toboolean(L, -1);
    end(gs, top);
    return ran;
}

int gs_mission_ceo_closing(GsScript *gs, GcState *st, const char *ceo, char *out, size_t cap)
{
    lua_State *L = gs_lua(gs);
    int top = lua_gettop(L);
    char err[160];
    out[0] = '\0';
    gs_set_state(gs, st);
    if (luaL_loadstring(L, "local ceo = ...; local m = rawget(_G, 'gc_live_mission')\n"
                           "if type(m) ~= 'table' or type(m.GetCeoClosing) ~= 'function' then return '' end\n"
                           "local ok, k = pcall(m.GetCeoClosing, m, ceo); return ok and type(k) == 'string' and k or ''") != 0) {
        lua_settop(L, top);
        gs_set_state(gs, NULL);
        return -1;
    }
    lua_pushstring(L, ceo);
    if (call(gs, top, 1, 1, err, sizeof err) != 0)
        return -1;
    snprintf(out, cap, "%s", lua_isstring(L, -1) ? lua_tostring(L, -1) : "");
    end(gs, top);
    return out[0] ? 0 : -1;
}

/* the receiver of Board:AddEffect's steps (gs_effect_notify) */
typedef struct {
    int32_t id;
    const GcDamage *rows;
    const GsRowFx *fx;
    int n, told;
} OuterAttack;
typedef struct {
    GsEnemyStep step;
    void *ctx;
    OuterAttack *outer; /* the attack before the hook that runs now; its end is not told yet */
} EffectStep;
static void set_effect_step(lua_State *L, EffectStep *es);

/* MissionEnd's first effect (gs_mission_end_fall) */
#define END_ROWS 256
static struct {
    GcDamage rows[END_ROWS];
    GsRowFx fx[END_ROWS];
    int n;
} g_end_fx;

static void end_step(void *ctx, int kind, int32_t id, const GcState *st, const GcDamage *rows, const GsRowFx *fx, int n)
{
    (void)ctx, (void)id, (void)st;
    if (kind != GS_STEP_ATTACK_BEFORE || g_end_fx.n)
        return;
    g_end_fx.n = n < END_ROWS ? n : END_ROWS;
    memcpy(g_end_fx.rows, rows, sizeof *rows * (size_t)g_end_fx.n);
    memcpy(g_end_fx.fx, fx, sizeof *fx * (size_t)g_end_fx.n);
}

int gs_mission_end_fall(const GcDamage **rows, const GsRowFx **fx)
{
    int falls = 0;
    for (int i = 0; i < g_end_fx.n; i++)
        falls |= g_end_fx.fx[i].bounce >= GS_BOUNCE_FALL;
    *rows = g_end_fx.rows;
    *fx = g_end_fx.fx;
    return falls ? g_end_fx.n : 0;
}

int gs_mission_end_travel(const GcDamage **rows, const GsRowFx **fx)
{
    *rows = g_end_fx.rows;
    *fx = g_end_fx.fx;
    for (int i = 0; i < g_end_fx.n; i++)
        if (strstr(g_end_fx.fx[i].script, "StartMechTravel("))
            return i + 1;
    return 0;
}

int gs_mission_goals(GsScript *gs, GcState *st, GsGoal *out, int max, char *end_err, size_t end_cap, char *err,
                     size_t cap)
{
    lua_State *L = gs_lua(gs);
    int top = lua_gettop(L);
    EffectStep es = { end_step, NULL, NULL };
    g_end_fx.n = 0;
    if (end_cap)
        end_err[0] = '\0';
    gs_set_state(gs, st);
    lua_pushnil(L);
    lua_setfield(L, LUA_REGISTRYINDEX, "gc.voice");
    lua_getglobal(L, "gc_mission_goals");
    set_effect_step(L, &es);
    int bad = call(gs, top, 0, 2, err, cap) != 0;
    set_effect_step(L, NULL);
    if (bad)
        return -1;
    if (lua_type(L, -1) == LUA_TSTRING && end_cap)
        snprintf(end_err, end_cap, "%s", lua_tostring(L, -1));
    int n = 0, len = (int)lua_objlen(L, -2);
    for (int i = 1; i <= len && n < max; i++) {
        lua_rawgeti(L, -2, i);
        GsGoal *g = &out[n++];
        lua_rawgeti(L, -1, 1);
        snprintf(g->text, sizeof g->text, "%s", lua_tostring(L, -1) ? lua_tostring(L, -1) : "?");
        lua_rawgeti(L, -2, 2);
        g->rep = (int)lua_tointeger(L, -1);
        lua_rawgeti(L, -3, 3);
        g->potential = (int)lua_tointeger(L, -1);
        lua_rawgeti(L, -4, 4);
        g->category = (int)lua_tointeger(L, -1);
        lua_rawgeti(L, -5, 5);
        snprintf(g->arg, sizeof g->arg, "%s", lua_tostring(L, -1) ? lua_tostring(L, -1) : "");
        lua_pop(L, 6);
    }
    end(gs, top);
    return n;
}

void gs_mission_end_voice(GsScript *gs, char *out, size_t cap)
{
    lua_State *L = gs_lua(gs);
    lua_getfield(L, LUA_REGISTRYINDEX, "gc.voice");
    snprintf(out, cap, "%s", lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : "");
    lua_pop(L, 1);
}

int gs_mission_hook(GsScript *gs, GcState *st, const char *name, char *err, size_t cap)
{
    return gs_mission_call(gs, st, name, NULL, err, cap);
}

/* A mission method that the engine calls again while it returns true (the
 * environment's ApplyEnvironmentEffect and PlanEnvironment, log 0591: 4 to 5
 * calls per turn, the last one false); at most 16 calls. */
/* The tiles that the final battles' environment will turn to lava (its Mode 2,
   env_volcano.lua, env_final.lua): a bit a tile. Only for the check below. */
static uint64_t lava_marks(GsScript *gs)
{
    lua_State *L = gs_lua(gs);
    int top = lua_gettop(L);
    uint64_t m = 0;
    if (luaL_dostring(L, "local m = rawget(_G, 'gc_live_mission') local e = type(m) == 'table' and m.LiveEnvironment "
                         "if type(e) ~= 'table' or not e.LavaIcon or e.Mode ~= 2 or type(e.Locations) ~= 'table' then return nil end "
                         "local o = {} for _, p in ipairs(e.Locations) do o[#o + 1] = p.y * 8 + p.x end return o") == 0 &&
        lua_istable(L, -1))
        for (int i = 1; i <= (int)lua_objlen(L, top + 1); i++) {
            lua_rawgeti(L, top + 1, i);
            int k = (int)lua_tointeger(L, -1);
            if (k >= 0 && k < GC_BOARD_MAX * GC_BOARD_MAX)
                m |= 1ull << k;
            lua_settop(L, top + 1);
        }
    lua_settop(L, top);
    return m;
}

static void repeat_hook(GsScript *gs, GcState *st, const char *name, GsEnemyLog log, GsEnemyStep planned, void *ctx)
{
    char e2[200];
    /* tester 2026-12-23: "a tile that didn't turn into a lava tile"; not
       reproduced in 438 tiles of 100 battles: the log tells the next case */
    uint64_t lava = log && strcmp(name, "ApplyEnvironmentEffect") == 0 ? lava_marks(gs) : 0;
    static GcState was;
    if (lava)
        was = *st;
    for (int i = 0; i < 16; i++) {
        int more = 0;
        int ran = gs_mission_call(gs, st, name, &more, e2, sizeof e2);
        if (ran < 0 && log)
            log(ctx, -1, NULL, e2);
        if (ran > 0 && planned)
            planned(ctx, GS_STEP_ENV_PLAN, -1, st, NULL, NULL, more != 0);
        if (ran <= 0 || !more)
            break;
    }
    for (int k = 0; lava && k < GC_BOARD_MAX * GC_BOARD_MAX; k++) {
        GcPoint at = { (int8_t)(k % GC_BOARD_MAX), (int8_t)(k / GC_BOARD_MAX) };
        const GcTile *a = (lava >> k & 1u) ? gc_tile_c(&was, at) : NULL, *b = a ? gc_tile_c(st, at) : NULL;
        if (a && b && !gc_is_lava(st, at)) {
            const GcPawn *u = gc_pawn_at(&was, at);
            snprintf(e2, sizeof e2, "marked for lava, but not lava: (%d,%d) terrain %d flags %x health %d, now %d %x; unit %s", at.x, at.y, a->terrain,
                     a->flags, a->health, b->terrain, b->flags, u ? u->type : "none");
            log(ctx, -1, NULL, e2);
        }
    }
}

static int row_spawns_L(lua_State *L, GcState *st, const GcDamage *rows, const GsRowFx *fx, int n, int32_t owner);

int gs_effect_spawns_L(lua_State *L, GcState *st, const GcDamage *rows, int fx_idx, int n)
{
    static GsRowFx fx[256];
    int nf = lua_fx(L, fx_idx, fx, 256);
    /* P14: a unit that Board:AddEffect puts on a taken tile crushes the unit
       there (Mission_Final_Cave's bomb: 237 of 238 were gone, recordings to
       1330), whatever its team, its health or shield; a mech is destroyed and
       the new unit does not come (lab probes crush and crush_mech 2026-12-25).
       PROVISIONAL: no death effects (no crushed unit had one that shows) */
    for (int i = 0; i < nf && i < n; i++) {
        GcPawn *on = fx[i].spawn[0] ? gc_pawn_at(st, (GcPoint){ rows[i].x, rows[i].y }) : NULL;
        if (on && (on->flags & GC_PAWN_MECH)) {
            on->health = 0;
            on->flags = (on->flags | GC_PAWN_DEAD) & ~(uint32_t)(GC_PAWN_ACTIVE | GC_PAWN_SHIELD);
        } else if (on)
            gc_pawn_remove(st, on->id);
    }
    return row_spawns_L(L, st, rows, fx, nf < n ? nf : n, -1);
}

int gs_row_spawns(GsScript *gs, GcState *st, const GcDamage *rows, const GsRowFx *fx, int n)
{
    return row_spawns_L(gs_lua(gs), st, rows, fx, n, -1);
}

int gs_row_spawns_from(GsScript *gs, GcState *st, const GcDamage *rows, const GsRowFx *fx, int n, int32_t owner)
{
    return row_spawns_L(gs_lua(gs), st, rows, fx, n, owner);
}

/* tester J3 (2026-11-19): the Spiderling egg's hatch (SpiderlingHatch1) is a
   script row "Board:RemovePawn(<egg tile>)" and then a row that makes a
   Spiderling1 on that tile. Without the removal the egg stayed and the spawn
   was skipped (a live pawn on the tile): the egg never hatched. Recording
   (log 0601 run 015, Mission_SpiderBoss): the egg is gone and a Spiderling
   with a new id stands on its tile, in the enemy turn. The removals run
   before the spawns of the same effect (PROVISIONAL for other effects: the
   game's row order is script first in the hatch). */
static void row_removals(GcState *st, const GsRowFx *fx, int n)
{
    static const char key[] = "Board:RemovePawn(Point(";
    for (int i = 0; i < n && fx; i++) {
        for (const char *f = strstr(fx[i].script, key); f; f = strstr(f + 1, key)) {
            int x, y;
            if (sscanf(f + sizeof key - 1, " %d , %d )", &x, &y) != 2)
                continue;
            const GcPawn *p = gc_pawn_at(st, (GcPoint){ (int8_t)x, (int8_t)y });
            if (p)
                gc_pawn_remove(st, p->id);
        }
    }
}

static int row_spawns_L(lua_State *L, GcState *st, const GcDamage *rows, const GsRowFx *fx, int n, int32_t owner)
{
    int made = 0;
    row_removals(st, fx, n);
    for (int i = 0; i < n && fx; i++) {
        if (!fx[i].spawn[0])
            continue;
        GcPoint at = { rows[i].x, rows[i].y };
        const GcPawn *on = gc_pawn_at(st, at);
        /* tester K20 (2026-11-19): a unit's own effect that makes a unit on its
           own tile replaces it, as a spider egg hatching (WebeggHatch1: a
           queued row with sPawn on the egg's tile, no removal row; log 0601:
           24 of 24 Spiderlings that appeared on an egg replaced it, gc_spawn) */
        if (on && owner >= 0 && on->id == owner && on->health > 0) {
            gc_pawn_remove(st, owner);
            on = NULL;
        }
        /* nor on a wreck, a mountain or a building (lab probe crush_mech) */
        const GcTile *ground = gc_tile_c(st, at);
        if (!ground || on || ground->terrain == 4 || ((ground->flags & GC_TILE_BUILDING) && ground->health > 0))
            continue;
        int32_t id = gc_pawn_next_id(st, 1000); /* as Board:AddPawn */
        GcPawn p;
        if (gs_make_pawn(L, fx[i].spawn, id, &p) != 0)
            continue;
        p.pos = at;
        /* P1c: a unit a weapon makes while a health psion lives has no +1 */
        p.psion_free = (int8_t)gc_health_psion(st, p.team, p.id);
        /* T16: a unit the player's weapon makes acts in the same turn (corpus:
           Deploy_Tank, Deploy_AcidTank, DeployUnit_Bomby and _Aracnoid, 107
           of 107 active; neutral ones not) */
        if (p.team == GC_TEAM_PLAYER && st->team == GC_TEAM_PLAYER && p.health > 0 &&
            !(p.flags & (GC_PAWN_NEUTRAL | GC_PAWN_UNPOWERED | GC_PAWN_DEAD)))
            p.flags |= GC_PAWN_ACTIVE;
        if (gc_pawn_add(st, &p)) {
            made++;
            gc_new_on_tile(st, p.id); /* T7b, T7c */
            gc_arrive_item(st, p.id); /* a mine on its tile goes off */
            if (getenv("GRIDCORE_AI_DEBUG"))
                fprintf(stderr, "row spawn: %s %ld at (%d,%d)\n", fx[i].spawn, (long)id, at.x, at.y);
        }
    }
    return made;
}

/* presentation only: the last call's spawn shells (gs_death_shells) */
static GsDeathShell g_shells[8];
static int g_nshells;

int gs_death_shells(GsDeathShell *out, int max)
{
    int n = g_nshells < max ? g_nshells : max;
    memcpy(out, g_shells, sizeof(GsDeathShell) * (size_t)n);
    return n;
}

static GsDeathBlast g_blasts[4];

const GsDeathBlast *gs_death_blast(uint8_t n)
{
    const GsDeathBlast *b = &g_blasts[n % 4];
    return b->used && b->n == n ? b : NULL;
}

int gs_death_effects_L(lua_State *L, GcState *st, int spawns)
{
    int ran = 0;
    g_nshells = 0;
    st->shown_count = 0;
    for (int round = 0; round < 4 && st->death_count > 0; round++) {
        int nd = st->death_count, show0 = st->shown_count;
        for (int k = 0; k < nd && st->shown_count < 8; k++) { /* for the animation (GcState.shown) */
            st->shown[st->shown_count].id = st->deaths[k].id;
            st->shown[st->shown_count].blast = (int8_t)((st->deaths[k].psion & 4) != 0);
            st->shown[st->shown_count++].pos = st->deaths[k].pos;
        }
        GsDeathBlast *bl = &g_blasts[st->blast_n % 4];
        bl->used = 0;
        bl->before = *st;
        char types[8][GC_TYPE_LEN];
        int8_t psion[8];
        GcPoint at[8];
        for (int k = 0; k < nd; k++) {
            memcpy(types[k], st->deaths[k].type, GC_TYPE_LEN);
            at[k] = st->deaths[k].pos;
            psion[k] = gc_in_board(st, at[k]) ? st->deaths[k].psion : 0;
        }
        st->death_count = 0;
        for (int k = 0; k < nd; k++) {
            int top = lua_gettop(L);
            lua_getglobal(L, "gc_death_rows");
            lua_pushstring(L, types[k]);
            lua_pushinteger(L, at[k].x);
            lua_pushinteger(L, at[k].y);
            lua_pushboolean(L, psion[k] & 4);
            lua_pushboolean(L, psion[k] & 1);
            lua_pushboolean(L, psion[k] & 2);
            if (lua_pcall(L, 6, 4, 0) != 0) {
                if (getenv("GRIDCORE_AI_DEBUG"))
                    fprintf(stderr, "death effect %s: %s\n", types[k], lua_tostring(L, -1));
                lua_settop(L, top);
                lua_gc(L, LUA_GCCOLLECT, 0); /* as call(): a failed call's garbage before the next allocation */
                continue;
            }
            if (lua_toboolean(L, -1) && show0 + k < st->shown_count)
                st->shown[show0 + k].blast = 1;
            int explosion = lua_toboolean(L, -2);
            lua_pop(L, 2);
            if (!lua_istable(L, -2)) {
                lua_settop(L, top);
                continue;
            }
            static GcDamage rows[64];
            static GsRowFx fx[64];
            int n = gs_lua_rows(L, -2, rows, 64);
            if (n > 0) {
                int nf = lua_fx(L, lua_gettop(L), fx, 64);
                for (int i = nf; i < n; i++)
                    memset(&fx[i], 0, sizeof fx[i]);
                st->blast = (int8_t)explosion;
                gc_apply_effect(st, rows, n);
                st->blast = 0;
                if (spawns)
                    row_spawns_L(L, st, rows, fx, n, -1);
                gs_row_scripts(st, fx, n);
                for (int i = 0; i < n && g_nshells < 8; i++)
                    if (fx[i].kind == GS_FX_ARTILLERY && fx[i].spawn[0] && fx[i].image[0]) {
                        g_shells[g_nshells].from = at[k];
                        g_shells[g_nshells].to = (GcPoint){ rows[i].x, rows[i].y };
                        snprintf(g_shells[g_nshells++].image, sizeof g_shells[0].image, "%s", fx[i].image);
                    }
                ran++;
                if (getenv("GRIDCORE_AI_DEBUG"))
                    fprintf(stderr, "death effect %s at (%d,%d): %d rows\n", types[k], at[k].x, at[k].y, n);
            }
            lua_settop(L, top);
        }
        int any = 0;
        for (int k = show0; k < st->shown_count; k++)
            any |= st->shown[k].blast;
        if (any) {
            for (int k = 0; k < bl->before.shown_count; k++)
                bl->before.shown[k].blast = 0;
            bl->first = show0;
            bl->last = st->shown_count;
            bl->n = st->blast_n++;
            bl->after = *st;
            bl->used = 1;
        }
    }
    return ran;
}

int gs_death_effects(GsScript *gs, GcState *st, int spawns)
{
    gs_set_state(gs, st);
    int r = gs_death_effects_L(gs_lua(gs), st, spawns);
    gs_set_state(gs, NULL);
    return r;
}

int gs_row_scripts_at(GcState *st, const GcDamage *rows, const GsRowFx *fx, int n)
{
    /* tester K6: the webs of "hold" grapples (gs_types.c AddGrapple): from the
       row's tile to the marked tile */
    for (int i = 0; i < n && fx && rows; i++) {
        int x, y;
        const char *w = strstr(fx[i].script, "gc_web(Point(");
        if (w && sscanf(w, "gc_web(Point(%d,%d))", &x, &y) == 2)
            gc_web(st, (GcPoint){ rows[i].x, rows[i].y }, (GcPoint){ (int8_t)x, (int8_t)y });
    }
    return gs_row_scripts(st, fx, n);
}

int gs_row_scripts(GcState *st, const GsRowFx *fx, int n)
{
    /* Of the row scripts Game:ModifyPowerGrid and Pawn:FlyAway are modelled: the pawn leaves the
       board (Mission_Satellite's launch row, "Board:GetPawn(Point( x, y
       )):FlyAway()"; log 0702 run 051: the rocket is gone after its launch).
       The rest (animations, shakes, custom tiles) is presentation. */
    int gone = 0;
    for (int i = 0; i < n && fx; i++) {
        const char *s = fx[i].script;
        /* P13 (lab probe 2026-12-22): the grid power, 0 to 7 (6 + 5 = 7);
           the name SERIOUSLY_JUST_ONE adds 1 (its value is 3626) */
        const char *g7 = strstr(s, "Game:ModifyPowerGrid(");
        if (g7) {
            int add = 0;
            if (strncmp(g7 + 21, "SERIOUSLY_JUST_ONE", 18) == 0)
                add = 1;
            else
                sscanf(g7 + 21, "%d", &add);
            int v = st->power + add, full = st->power > 7 ? st->power : 7;
            if (add > 0 && v > full && st->grid_defense > 0) { /* G1: past a full grid: the defense */
                int was = st->overflow;
                st->overflow = (int8_t)gc_overflow_add(was, v - full);
                st->grid_defense = (int8_t)(st->grid_defense + st->overflow - was);
            }
            st->power = (int16_t)(v > 7 ? full : v < 0 ? 0 : v);
        }
        for (const char *f = strstr(s, "FlyAway()"); f; f = strstr(f + 1, "FlyAway()")) {
            /* the last "Board:GetPawn(Point(" before this call */
            const char *g = NULL;
            for (const char *q = strstr(s, "Board:GetPawn(Point("); q && q < f; q = strstr(q + 1, "Board:GetPawn(Point("))
                g = q;
            int x, y;
            if (!g || sscanf(g, "Board:GetPawn(Point( %d , %d ))", &x, &y) != 2)
                continue;
            const GcPawn *p = gc_pawn_at(st, (GcPoint){ (int8_t)x, (int8_t)y });
            if (p && getenv("GRIDCORE_AI_DEBUG"))
                fprintf(stderr, "row script: %s %ld flies away from (%d,%d)\n", p->type, (long)p->id, x, y);
            if (p && gc_pawn_remove(st, p->id) == 0)
                gone++;
        }
    }
    return gone;
}

int gs_row_custom_tiles(GsScript *gs, const GsRowFx *fx, int n)
{
    static const char key[] = "Board:SetCustomTile(Point(";
    lua_State *L = gs_lua(gs);
    int changed = 0;
    for (int i = 0; i < n && fx; i++) {
        for (const char *f = strstr(fx[i].script, key); f; f = strstr(f + 1, key)) {
            int x, y, used = 0;
            /* Point:GetString() is "Point( x, y )" (probe point_getstring) */
            if (sscanf(f + sizeof key - 1, " %d , %d )%n", &x, &y, &used) != 2 || used == 0)
                continue;
            const char *q = f + sizeof key - 1 + used;
            while (*q == ' ' || *q == ',')
                q++;
            if (*q != '"')
                continue;
            const char *e = strchr(q + 1, '"');
            if (!e)
                continue;
            char name[64];
            size_t len = (size_t)(e - q - 1) < sizeof name - 1 ? (size_t)(e - q - 1) : sizeof name - 1;
            memcpy(name, q + 1, len);
            name[len] = '\0';
            gs_board_custom_tile(L, x, y, name); /* as Board:SetCustomTile (noted for the session save) */
            changed++;
        }
    }
    return changed;
}

int gs_emerge(GsScript *gs, GcState *st)
{
    GcPoint pos[GC_SPAWN_MAX];
    int32_t ids[GC_SPAWN_MAX];
    char types[GC_SPAWN_MAX][GC_TYPE_LEN];
    int n = gc_spawn_resolve(st, pos, ids, types, GC_SPAWN_MAX), made = 0;
    lua_State *L = gs_lua(gs);
    for (int i = 0; i < n; i++) {
        GcPawn p;
        if (gs_make_pawn(L, types[i], ids[i], &p) != 0)
            continue;
        p.pos = pos[i];
        p.flags |= GC_PAWN_ACTIVE; /* it acts in the turn it emerges (log 0591) */
        /* P3b: a Vek that emerges while a health psion of its team lives has
           its +1 (corpus: 35 of 37 such spawns had the type's health + 1) */
        if (!(p.flags & GC_PAWN_LEADER_HEALTH) && !GC_IS_MINOR(&p) && gc_health_psion(st, p.team, p.id)) {
            p.health = (int16_t)(p.health + 1); /* the max stays the type's (T12b) */
        }
        if (gc_spawn(st, &p) == GC_TURN_OK) {
            made++;
            /* a Vek that emerges on a mine sets it off, as one that Board:AddPawn
               puts there (lab probe crush 2026-12-25: mine and freeze mine). Marks are not picked on mines (gc_spawn_pick);
               a mine comes under a mark only when a Snow Mine bot leaves one
               where it stood. The rule is the one measured for a pawn that
               lands on a mine (log 0601 run 007: a Blobber's Blob2 on the
               freeze mine at (1,6) came out frozen, the mine gone) */
            gc_arrive_item(st, p.id);
            /* from a mark (gc_spawn_resolve took the mark off): not P1c */
            GcPawn *np = gc_pawn_find(st, p.id);
            if (np)
                np->psion_free = 0;
        }
    }
    return made;
}

int gs_mission_turn_limit(GsScript *gs, const char *mission)
{
    lua_State *L = gs_lua(gs);
    lua_getglobal(L, mission);
    int limit = -1;
    if (lua_istable(L, -1)) {
        lua_getfield(L, -1, "TurnLimit"); /* inherited from Mission (4) */
        if (lua_isnumber(L, -1))
            limit = (int)lua_tointeger(L, -1);
        lua_pop(L, 1);
    }
    lua_pop(L, 1);
    return limit;
}

int gs_live_turn_limit(GsScript *gs, int limit)
{
    lua_State *L = gs_lua(gs);
    if (limit <= 0)
        return limit;
    lua_getglobal(L, "gc_live_mission");
    if (lua_istable(L, -1)) {
        lua_getfield(L, -1, "TurnLimit");
        if (lua_isnumber(L, -1))
            limit = (int)lua_tointeger(L, -1);
        lua_pop(L, 1);
    }
    lua_pop(L, 1);
    return limit;
}

static double num_field(lua_State *L, int t, const char *k, double def)
{
    lua_getfield(L, t, k); /* through __index: the class's inherited fields */
    double v = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : lua_isboolean(L, -1) ? lua_toboolean(L, -1) : def;
    lua_pop(L, 1);
    return v;
}

int gs_emitter(GsScript *gs, const char *name, GsEmitter *out)
{
    lua_State *L = gs_lua(gs);
    memset(out, 0, sizeof *out);
    lua_getglobal(L, name);
    int t = lua_gettop(L), r = -1;
    if (lua_istable(L, t)) {
        lua_getfield(L, t, "image");
        if (lua_type(L, -1) == LUA_TSTRING) {
            snprintf(out->image, sizeof out->image, "%s", lua_tostring(L, -1));
            r = 0;
        }
        lua_pop(L, 1);
        out->x = num_field(L, t, "x", 0);
        out->y = num_field(L, t, "y", 0);
        out->variance = num_field(L, t, "variance", 0);
        out->variance_x = num_field(L, t, "variance_x", 0);
        out->variance_y = num_field(L, t, "variance_y", 0);
        out->max_alpha = num_field(L, t, "max_alpha", 1);
        out->min_alpha = num_field(L, t, "min_alpha", 0);
        out->angle = num_field(L, t, "angle", 0);
        out->timer = num_field(L, t, "timer", -1);
        out->angle_variance = num_field(L, t, "angle_variance", 0);
        out->lifespan = num_field(L, t, "lifespan", 1);
        out->birth_rate = num_field(L, t, "birth_rate", 0);
        out->speed = num_field(L, t, "speed", 0);
        out->rot_speed = num_field(L, t, "rot_speed", 0);
        out->gravity = (int)num_field(L, t, "gravity", 0);
        out->burst_count = (int)num_field(L, t, "burst_count", 0);
        out->max_particles = (int)num_field(L, t, "max_particles", 32);
        out->image_count = (int)num_field(L, t, "image_count", 1);
        out->random_rot = (int)num_field(L, t, "random_rot", 0);
        out->seed = (int)num_field(L, t, "seed", 0);
    }
    lua_settop(L, t - 1);
    return r;
}

int gs_table_string(GsScript *gs, const char *name, const char *field, char *out, size_t cap)
{
    lua_State *L = gs_lua(gs);
    int r = -1;
    lua_getglobal(L, name);
    if (lua_istable(L, -1)) {
        lua_getfield(L, -1, field);
        if (lua_type(L, -1) == LUA_TSTRING) {
            snprintf(out, cap, "%s", lua_tostring(L, -1));
            r = 0;
        }
        lua_pop(L, 1);
    }
    lua_pop(L, 1);
    return r;
}

int gs_unit_sound(GsScript *gs, const char *type, const char *what, char *out, size_t cap)
{
    char dir[96];
    out[0] = 0;
    if (gs_table_string(gs, type, "SoundLocation", dir, sizeof dir) != 0 || !dir[0])
        return -1;
    snprintf(out, cap, "%s%s%s", dir, dir[strlen(dir) - 1] == '/' ? "" : "/", what);
    return 0;
}

int gs_unit_material(GsScript *gs, const char *type, char *out, size_t cap)
{
    static const char *const NAMES[] = { "METAL", "BLOB", "ROCK", "FLESH", "INSECT" };
    lua_State *L = gs_lua(gs);
    int top = lua_gettop(L), r = -1;
    out[0] = 0;
    lua_getglobal(L, type);
    if (lua_istable(L, -1)) {
        lua_getfield(L, -1, "ImpactMaterial");
        for (size_t i = 0; r != 0 && lua_type(L, top + 2) == LUA_TNUMBER && i < sizeof NAMES / sizeof NAMES[0]; i++) {
            char g[24];
            snprintf(g, sizeof g, "IMPACT_%s", NAMES[i]);
            lua_getglobal(L, g);
            if (lua_type(L, -1) == LUA_TNUMBER && lua_tonumber(L, -1) == lua_tonumber(L, top + 2)) {
                snprintf(out, cap, "%s", NAMES[i]);
                r = 0;
            }
            lua_settop(L, top + 2);
        }
    }
    lua_settop(L, top);
    return r;
}

const char *gs_unit_leader_icon(GsScript *gs, const char *type, int *boss)
{
    static const char *const LEADER[][2] = { { "LEADER_HEALTH", "hp" }, { "LEADER_ARMOR", "armor_leader" }, { "LEADER_REGEN", "regen" },
                                             { "LEADER_EXPLODE", "explode_leader" }, { "LEADER_TENTACLE", "tentacle" }, { "LEADER_BOSS", "psionboss" },
                                             /* the Advanced Edition's: images under advanced/ */
                                             { "LEADER_FIRE", "fire_psion" }, { "LEADER_SPIDER", "spider_psion" }, { "LEADER_BOOSTED", "boosted_psion" } };
    lua_State *L = gs_lua(gs);
    int top = lua_gettop(L);
    const char *icon = NULL;
    *boss = 0;
    lua_getglobal(L, type);
    if (lua_istable(L, -1)) {
        lua_getfield(L, top + 1, "Leader");
        lua_getfield(L, top + 1, "Tier");
        lua_getglobal(L, "TIER_BOSS");
        *boss = lua_isnumber(L, top + 3) && lua_isnumber(L, top + 4) && lua_tonumber(L, top + 3) == lua_tonumber(L, top + 4);
        for (size_t i = 0; i < sizeof LEADER / sizeof LEADER[0] && !icon && lua_isnumber(L, top + 2); i++) {
            lua_getglobal(L, LEADER[i][0]);
            if (lua_isnumber(L, -1) && lua_tonumber(L, -1) == lua_tonumber(L, top + 2))
                icon = LEADER[i][1];
            lua_settop(L, top + 4);
        }
    }
    lua_settop(L, top);
    return icon;
}

int gs_unit_weapon_sound(GsScript *gs, const char *type, const char *field, char *out, size_t cap)
{
    lua_State *L = gs_lua(gs);
    int top = lua_gettop(L), r = -1;
    out[0] = 0;
    lua_getglobal(L, type);
    if (lua_istable(L, -1)) {
        lua_getfield(L, -1, "SkillList");
        if (lua_istable(L, -1)) {
            lua_rawgeti(L, -1, 1);
            if (lua_type(L, -1) == LUA_TSTRING)
                r = gs_table_string(gs, lua_tostring(L, -1), field, out, cap);
        }
    }
    lua_settop(L, top);
    return r;
}

int gs_mission_item_kind(GsScript *gs, const char *mission)
{
    /* the mission's MineType (the mission scripts: Item_Mine, Freeze_Mine) and that
     * item's Damage (items.lua): DAMAGE_DEATH kills, iFrozen freezes */
    lua_State *L = gs_lua(gs);
    int kind = GC_ITEM_UNKNOWN;
    lua_getglobal(L, mission);
    if (lua_istable(L, -1)) {
        lua_getfield(L, -1, "MineType");
        if (lua_isstring(L, -1)) {
            lua_getglobal(L, lua_tostring(L, -1));
            if (lua_istable(L, -1)) {
                lua_getfield(L, -1, "Damage");
                if (lua_istable(L, -1) || lua_isuserdata(L, -1)) {
                    lua_getfield(L, -1, "iDamage");
                    lua_getglobal(L, "DAMAGE_DEATH");
                    int death = lua_isnumber(L, -2) && lua_isnumber(L, -1) && lua_tonumber(L, -2) == lua_tonumber(L, -1);
                    int heals = lua_isnumber(L, -2) && lua_tonumber(L, -2) < 0;
                    lua_pop(L, 2);
                    lua_getfield(L, -1, "iFrozen");
                    int frozen = lua_isnumber(L, -1) && lua_tonumber(L, -1) == 1; /* EFFECT_CREATE */
                    lua_pop(L, 1);
                    kind = death ? GC_ITEM_DEATH : frozen ? GC_ITEM_FREEZE : heals ? GC_ITEM_REPAIR : GC_ITEM_UNKNOWN;
                }
                lua_pop(L, 1);
            }
            lua_pop(L, 1);
        }
        lua_pop(L, 1);
    }
    lua_pop(L, 1);
    return kind;
}

/* The enemy phase's step callback for Board:AddEffect (gs_effect_notify):
   a pointer in the registry while gs_enemy_phase runs. */
static const char EFFECT_STEP_KEY = 0;

void gs_effect_notify(lua_State *L, int kind, const GcState *st, const GcDamage *rows, int fx_idx, int n)
{
    lua_pushlightuserdata(L, (void *)&EFFECT_STEP_KEY);
    lua_rawget(L, LUA_REGISTRYINDEX);
    const EffectStep *es = (const EffectStep *)lua_touserdata(L, -1);
    lua_pop(L, 1);
    if (!es || !es->step)
        return;
    if (kind == 0 && es->outer && !es->outer->told) { /* the attack's end first: the steps come one after the other */
        es->outer->told = 1;
        es->step(es->ctx, GS_STEP_ATTACK_AFTER, es->outer->id, st, es->outer->rows, es->outer->fx, es->outer->n);
    }
    static GsRowFx fx[256];
    int nf = lua_fx(L, fx_idx, fx, 256);
    for (int i = nf; i < n && i < 256; i++)
        memset(&fx[i], 0, sizeof fx[i]);
    int top = lua_gettop(L); /* the values of the calling script function: a step must leave them */
    es->step(es->ctx, kind ? GS_STEP_ATTACK_AFTER : GS_STEP_ATTACK_BEFORE, -1, st, rows, fx, n);
    if (lua_gettop(L) != top)
        luaL_error(L, "the step changed the Lua stack (%d, was %d)", lua_gettop(L), top);
}

/* The mission's BaseUpdate after an attack, then the attack's end for the
   pictures. An effect of the hook (Mission_Final_Cave: the new bomb after an
   attack that destroyed the old one) comes after the attack's end. */
static int update_after_attack(GsScript *gs, GcState *st, GsEnemyStep step, void *ctx, int32_t id, const GcDamage *rows,
                               const GsRowFx *fx, int n, char *err, size_t cap)
{
    lua_State *L = gs_lua(gs);
    OuterAttack o = { id, rows, fx, n, 0 };
    lua_pushlightuserdata(L, (void *)&EFFECT_STEP_KEY);
    lua_rawget(L, LUA_REGISTRYINDEX);
    EffectStep *es = (EffectStep *)lua_touserdata(L, -1);
    lua_pop(L, 1);
    if (es)
        es->outer = &o;
    int r = gs_mission_hook(gs, st, "BaseUpdate", err, cap);
    if (es)
        es->outer = NULL;
    if (step && !o.told)
        step(ctx, GS_STEP_ATTACK_AFTER, id, st, rows, fx, n);
    return r;
}

static void set_effect_step(lua_State *L, EffectStep *es)
{
    lua_pushlightuserdata(L, (void *)&EFFECT_STEP_KEY);
    if (es)
        lua_pushlightuserdata(L, es);
    else
        lua_pushnil(L);
    lua_rawset(L, LUA_REGISTRYINDEX);
}

static int enemy_phase(GsScript *gs, GcState *st, uint32_t *seed, int turn_limit, int *mission_over, GsEnemyLog log,
                       GsEnemyStep step, void *ctx, char *err, size_t cap);

int gs_mission_hook_steps(GsScript *gs, GcState *st, const char *name, GsEnemyStep step, void *ctx, char *err, size_t cap)
{
    EffectStep es = { step, ctx, NULL };
    set_effect_step(gs_lua(gs), step ? &es : NULL);
    int r = gs_mission_hook(gs, st, name, err, cap);
    set_effect_step(gs_lua(gs), NULL);
    return r;
}

/* A unit of another team that acts in the enemy turn (GC_PAWN_ENEMY_ACTIVE).
   first: only a skill with immediate rows and no queued ones acts; else the
   queued skills (the train: g4-plan.md), and the rest are done. */
static void other_actor(GsScript *gs, GcState *st, int32_t id, int first, GsEnemyStep step, GsEnemyLog log, void *ctx)
{
    char e2[256] = "";
    char names[GS_WEAPONS_MAX][GS_NAME_LEN];
    static GcPoint area[64];
    static GcDamage rows[64], queued[64];
    static GsRowFx fx[64];
    if (first && (gc_pawn_find(st, id)->flags & GC_PAWN_FROZEN)) { /* as F7: 0 of 109 acting robots was frozen */
        gc_pawn_done(st, id);
        return;
    }
    int nw = gs_pawn_weapons(gs, st, id, names, e2, sizeof e2);
    int na = nw > 0 ? gs_target_area(gs, st, id, names[0], area, 64, e2, sizeof e2) : -1;
    if (na > 64)
        na = 64;
    GcPawn *p = gc_pawn_find(st, id);
    if (!p)
        return;
    if (first) {
        /* one target: that tile. More (SnowmineAtk1: the tiles in 3 steps):
           each tile but its own and those with a mine, at equal chance
           (corpus 2026-12-22, 109 moves: none stayed, none onto a mine with
           11 expected; 25, 38, 46 at distance 1, 2, 3 with 27, 37, 45
           expected) */
        int nt = 0;
        for (int i = 0; i < na; i++) {
            const GcTile *t = gc_tile_c(st, area[i]);
            if (na == 1 || (t && !(t->flags & GC_TILE_ITEM) && (area[i].x != p->pos.x || area[i].y != p->pos.y)))
                area[nt++] = area[i];
        }
        if (nt <= 0)
            return;
        GcPoint at = area[0];
        int nr = gs_rows_fx(gs, st, id, names[0], at, 0, rows, fx, 64, e2, sizeof e2);
        if (nr <= 0 || gs_queued_rows(gs, st, id, names[0], at, queued, 64, e2, sizeof e2) != 0)
            return; /* it queues: the last pass */
        if (nt > 1) {
            at = area[gc_rng_below(&st->rng, (uint32_t)nt)];
            nr = gs_rows_fx(gs, st, id, names[0], at, 0, rows, fx, 64, e2, sizeof e2);
        }
        if (nr <= 0 || !gc_pawn_find(st, id))
            return;
        if (step)
            step(ctx, GS_STEP_ATTACK_BEFORE, id, st, rows, fx, nr);
        static GcState pre;
        pre = *st;
        st->death_count = 0;
        gc_mech_attack(st, id, rows, nr);
        gs_row_spawns(gs, st, rows, fx, nr);
        gs_row_scripts_at(st, rows, fx, nr);
        gs_death_effects(gs, st, 1);
        gs_attacks_lost(gs, st);
        gs_note_events(gs, &pre, st);
        if (step)
            step(ctx, GS_STEP_ATTACK_AFTER, id, st, rows, fx, nr);
        if (gs_mission_hook(gs, st, "BaseUpdate", e2, sizeof e2) < 0 && log)
            log(ctx, -1, NULL, e2);
    } else if (na == 1 && !(area[0].x == p->pos.x && area[0].y == p->pos.y &&
                            gs_queued_rows(gs, st, id, names[0], area[0], queued, 64, e2, sizeof e2) == 0)) {
        /* it has no choice to make: the tile is queued. PROVISIONAL: a queued
           skill with more target tiles is not queued (none in the game). Found
           by the tester 2026-11-16: "the train is not moving". */
        if (step)
            step(ctx, GS_STEP_ENEMY_BEFORE, id, st, NULL, NULL, 0);
        gc_queue_attack_at(st, id, area[0]);
        gc_pawn_done(st, id);
        if (step)
            step(ctx, GS_STEP_ENEMY_AFTER, id, st, NULL, NULL, 0);
        return;
    }
    if (gc_pawn_find(st, id))
        gc_pawn_done(st, id);
}

/* T15: a unit whose type has TempUnit = true (the walking bomb,
 * DeployUnit_Bomby) leaves the board in the enemy turn, after the queued
 * attacks and the environment, when the new Vek have emerged (VM video
 * 2026-12-23 03:18:10, log 1383). It explodes as a picture only: no damage. One
 * with acid leaves it on its tile (log 0771: 1 of 1), the others leave none
 * (17 of 17).
 * PROVISIONAL: one on a spawn mark blocks the Vek first (T10; not seen). */
int gs_temp_unit(GsScript *gs, const char *type)
{
    return gs_type_flag(gs, type, "TempUnit");
}

int gs_type_flag(GsScript *gs, const char *type, const char *field)
{
    lua_State *L = gs_lua(gs);
    int temp = 0;
    lua_getglobal(L, type);
    if (lua_istable(L, -1)) {
        lua_getfield(L, -1, field);
        temp = lua_toboolean(L, -1);
        lua_pop(L, 1);
    }
    lua_pop(L, 1);
    return temp;
}

void gs_temp_units_go(GsScript *gs, GcState *st)
{
    for (int i = st->pawn_count - 1; i >= 0; i--)
        if (gs_temp_unit(gs, st->pawns[i].type)) {
            GcPawn p = st->pawns[i];
            gc_pawn_remove(st, p.id);
            if ((p.flags & GC_PAWN_ACID) && gc_in_board(st, p.pos)) {
                GcDamage acid = { .x = p.pos.x, .y = p.pos.y, .push = 4, .acid = 1, .terrain = 10 };
                gc_apply_effect(st, &acid, 1);
            }
        }
}

int gs_enemy_phase(GsScript *gs, GcState *st, uint32_t *seed, int turn_limit, int *mission_over, GsEnemyLog log,
                   GsEnemyStep step, void *ctx, char *err, size_t cap)
{
    EffectStep es = { step, ctx, NULL };
    static GcState phase_start;
    phase_start = *st;
    set_effect_step(gs_lua(gs), step ? &es : NULL);
    int r = enemy_phase(gs, st, seed, turn_limit, mission_over, log, step, ctx, err, cap);
    set_effect_step(gs_lua(gs), NULL);
    /* the deaths no attack counted (fire, the environment): each enemy once */
    gs_note_events(gs, &phase_start, st);
    return r;
}

int gs_tyrant_alive(GsScript *gs, const GcState *st)
{
    lua_State *L = gs_lua(gs);
    int top = lua_gettop(L), on = 0;
    lua_getglobal(L, "LEADER_TENTACLE");
    for (int i = 0; lua_isnumber(L, top + 1) && !on && i < st->pawn_count; i++) {
        const GcPawn *p = &st->pawns[i];
        if (p->team != GC_TEAM_ENEMY || p->health <= 0 || (p->flags & GC_PAWN_DEAD) || p->pos.x < 0)
            continue;
        lua_getglobal(L, p->type);
        if (lua_istable(L, -1)) {
            lua_getfield(L, -1, "Leader");
            on = lua_isnumber(L, -1) && lua_tointeger(L, -1) == lua_tointeger(L, top + 1);
        }
        lua_settop(L, top + 1);
    }
    lua_settop(L, top);
    return on;
}

/* the units' health changed from *was to *st with no attack: the step for the screen */
static void hurt_step(GsEnemyStep step, void *ctx, int cause, const GcState *was, const GcState *st)
{
    int same = 1;
    for (int i = 0; i < was->pawn_count && i < st->pawn_count; i++)
        same &= was->pawns[i].health == st->pawns[i].health;
    if (!step || (same && was->pawn_count == st->pawn_count))
        return;
    step(ctx, GS_STEP_HURT_BEFORE, cause, was, NULL, NULL, 0);
    step(ctx, GS_STEP_HURT_AFTER, cause, st, NULL, NULL, 0);
}

static int enemy_phase(GsScript *gs, GcState *st, uint32_t *seed, int turn_limit, int *mission_over, GsEnemyLog log,
                       GsEnemyStep step, void *ctx, char *err, size_t cap)
{
    *mission_over = 0;
    char e2[200], names[GS_WEAPONS_MAX][GS_NAME_LEN];
    int turn = st->turn, decisions = 0;
    /* T9c: the fire damage, the Storm Generator (V2), the regeneration (T12) and
       the Tyrant (T13) all come before the environment (corpus 2026-12-23) */
    st->death_count = 0;
    gs_squad_rules(gs, st);
    static GcState was, burnt, stormed; /* for the screen's steps */
    was = burnt = *st;
    gc_burn(&burnt);
    stormed = burnt;
    gc_storm(&stormed);
    gc_end_player_turn(st);
    hurt_step(step, ctx, GS_HURT_FIRE, &was, &burnt);
    hurt_step(step, ctx, GS_HURT_STORM, &burnt, &stormed);
    hurt_step(step, ctx, GS_HURT_REGEN, &stormed, st);
    /* T13: the Tyrant must live after the fire damage (4 of 4 burning ones that
       died did nothing); it hits before the environment: one that the
       environment kills has hit (10 of 10) */
    if (gs_tyrant_alive(gs, st)) {
        was = *st;
        gc_tyrant_hit(st);
        hurt_step(step, ctx, GS_HURT_PSION, &was, st);
    }
    was = *st;
    gc_technicians(st); /* T12d: after the Tyrant */
    hurt_step(step, ctx, GS_HURT_REGEN, &was, st);
    gs_death_effects(gs, st, 1); /* units the turn's end killed */
    /* the mission's BaseUpdate first (every frame in the game; see the queued attacks) */
    if (gs_mission_hook(gs, st, "BaseUpdate", e2, sizeof e2) < 0 && log)
        log(ctx, -1, NULL, e2);
    /* M1 (log 0591): after End Turn the environment acts first, when it has an
       effect (the engine asks IsEnvironmentEffect first: callback counts, one
       per turn before the ApplyEnvironmentEffect calls; Env_Attack's
       ApplyEffect fails on an empty Locations list) */
    int has_effect = 0;
    if (gs_mission_call(gs, st, "IsEnvironmentEffect", &has_effect, e2, sizeof e2) < 0 && log)
        log(ctx, -1, NULL, e2);
    if (has_effect)
        repeat_hook(gs, st, "ApplyEnvironmentEffect", log, NULL, ctx);
    /* the queued attacks of the last enemy phase, in pawn id order (T6) */
    int32_t id;
    while ((id = gc_next_queued(st)) >= 0) {
        GcPawn *p = gc_pawn_find(st, id);
        /* tester J1 (2026-11-19): a Vek on a smoke tile loses its queued attack
           (replay corpus: 0 of 14574 queued attacks ran from smoke; the 2
           queued Vek seen on smoke, Scorpions in logs 0124 and 0131, lived and
           never attacked). T17 (gs_attacks_lost) has cancelled most of them
           already; this is for smoke that no effect made */
        const GcTile *smk = gc_tile_c(st, p->pos);
        if (smk && (smk->flags & GC_TILE_SMOKE) && !gs_type_flag(gs, p->type, "IgnoreSmoke")) { /* Z7b: the train attacked from smoke (corpus, 1 of 1) */
            if (log)
                log(ctx, id, NULL, "queued attack cancelled: in smoke");
            p->flags &= ~(uint32_t)GC_PAWN_QUEUED;
            continue;
        }
        /* T6c: no attack off the board (tester 2026-12-23: the Beetle Leader's
           fire path never ended there, 3.4 s and all of Lua's memory) */
        GcPoint t;
        if (!gc_queued_aim(st, p, &t)) {
            if (log)
                log(ctx, id, NULL, "queued attack cancelled: aims off the board");
            p->flags &= ~(uint32_t)GC_PAWN_QUEUED;
            continue;
        }
        static GcDamage rows[64];
        static GsRowFx fx[64];
        int nr = -1;
        if ((p->flags & GC_PAWN_HISTORY) && gs_pawn_weapons(gs, st, id, names, e2, sizeof e2) >= 1)
            nr = gs_rows_fx(gs, st, id, names[0], t, 1, rows, fx, 64, e2, sizeof e2);
        if (nr < 0) {
            if (log)
            {
                char m[300];
                snprintf(m, sizeof m, "queued attack not run (%s, history %d: %.200s)", p->type,
                         (p->flags & GC_PAWN_HISTORY) != 0, nr < 0 && (p->flags & GC_PAWN_HISTORY) ? e2 : "no target");
                log(ctx, id, NULL, m);
            }
            p->flags &= ~(uint32_t)GC_PAWN_QUEUED;
            continue;
        }
        /* BaseUpdate before the attack too (the game runs it every frame):
           Mission_Train keeps TrainLoc from the live train there; without it a
           train destroyed by the first attack left its wreck at (-1,-1)
 */
        if (gs_mission_hook(gs, st, "BaseUpdate", e2, sizeof e2) < 0 && log)
            log(ctx, -1, NULL, e2);
        p = gc_pawn_find(st, id);
        if (!p)
            continue;
        if (step) /* after the hook: its effects have steps of their own */
            step(ctx, GS_STEP_ATTACK_BEFORE, id, st, rows, fx, nr);
        static GcState pre;
        pre = *st;
        st->death_count = 0;
        gs_squad_rules(gs, st);
        if (gs_void_immune(gs, p->type))
            st->void_shock = 0;
        gc_queued_attack(st, id, rows, nr);
        gs_row_spawns_from(gs, st, rows, fx, nr, id); /* the Blobber's blob, the Spider's egg; an egg hatching (K20) */
        gs_row_scripts_at(st, rows, fx, nr);
        gs_row_custom_tiles(gs, fx, nr);
        gs_death_effects(gs, st, 1);
        gs_attacks_lost(gs, st);
        gs_note_events(gs, &pre, st);
        /* the mission's BaseUpdate after each attack (see gs_battle_attack) */
        if (update_after_attack(gs, st, step, ctx, id, rows, fx, nr, e2, sizeof e2) < 0 && log)
            log(ctx, -1, NULL, e2);
    }
    /* the last turn: after the queued attacks the mission ends (replays: the
       MissionEnd effect follows the execs of the turn-limit turn) */
    if (turn_limit > 0 && turn >= turn_limit) { /* the Tyrant's hit can take the bomb with no attack after it */
        if (gs_mission_hook(gs, st, "BaseUpdate", e2, sizeof e2) < 0 && log)
            log(ctx, -1, NULL, e2);
    }
    turn_limit = gs_live_turn_limit(gs, turn_limit); /* Mission_Final_Cave: a new bomb adds 2 turns */
    if (turn_limit > 0 && turn >= turn_limit) {
        *mission_over = 1;
        return 0;
    }
    {   /* EVENT_SPAWNBLOCKED (16): a live unit on a spawn mark at the enemy
           turn start (T10 damages it there) */
        int blocked = 0;
        for (int k = 0; k < st->spawn_count; k++) {
            const GcPawn *on = gc_pawn_at(st, st->spawns[k].pos);
            blocked += on && on->health > 0 && !(on->flags & GC_PAWN_DEAD);
        }
        gs_add_event(gs, 16, blocked);
    }
    st->death_count = 0;
    if (step && st->spawn_count > 0)
        step(ctx, GS_STEP_BLOCKS_BEFORE, -1, st, NULL, NULL, 0);
    gc_start_turn(st, turn, GC_TEAM_ENEMY);
    gs_death_effects(gs, st, 1); /* blockers the emerging Vek killed (T10) */
    if (gs_mission_hook(gs, st, "BaseNextTurn", e2, sizeof e2) < 0 && log)
        log(ctx, -1, NULL, e2);
    /* M1: the Vek of the marked tiles emerge (a tile with a unit loses its Vek) */
    if (step && st->spawn_count > 0) {
        step(ctx, GS_STEP_EMERGE_BEFORE, -1, st, NULL, NULL, 0);
        gs_emerge(gs, st);
        step(ctx, GS_STEP_EMERGE_AFTER, -1, st, NULL, NULL, 0);
    } else
        gs_emerge(gs, st);
    static GcState temps;
    temps = *st;
    gs_temp_units_go(gs, st); /* T15 */
    hurt_step(step, ctx, GS_HURT_TEMP, &temps, st);
    /* the environment plans its next targets (and blocks those spawn tiles) */
    gs_clear_blocks(gs);
    repeat_hook(gs, st, "PlanEnvironment", log, step, ctx);
    /* the enemies act in pawn id order (the engine's pawn order: 80 of 80
       turns; id order 79 of 80, docs/research/g7-plan.md) */
    int32_t ids[GC_PAWN_MAX];
    int n = 0;
    for (int i = 0; i < st->pawn_count; i++)
        ids[n++] = st->pawns[i].id;
    /* T4c, three passes: the other teams' units whose skill acts at once
       (Mission_Filler's earth mover, the robots that lay freeze mines), then
       the Vek, then the units whose skill queues (the train, the satellite
       rockets). Corpus 2026-12-22: 154 of 154 before the first Vek, 296 of 296
       after the last one. */
    for (int i = 0; i < 3 * n; i++) {
        int pass = i / n;
        GcPawn *p = gc_pawn_find(st, ids[i % n]);
        if (p && (pass != 1) != (p->team != GC_TEAM_ENEMY))
            continue;
        if (p && p->team != GC_TEAM_ENEMY) {
            if ((p->flags & GC_PAWN_ENEMY_ACTIVE) && (p->flags & GC_PAWN_ACTIVE) && p->health > 0 && p->pos.x >= 0)
                other_actor(gs, st, p->id, pass == 0, step, log, ctx);
            continue;
        }
        if (!p || p->team != GC_TEAM_ENEMY || !(p->flags & GC_PAWN_ACTIVE) || p->health <= 0 || p->pos.x < 0)
            continue;
        /* F7: a frozen enemy does not act: no move, no queued attack (tester
           2026-11-29: a frozen unit moved and showed its attack; corpus 0601 to
           0725: 2012 frozen enemy state pairs, 0 new queued attacks, 2 tile
           changes, pushes) */
        if (p->flags & GC_PAWN_FROZEN) {
            gc_pawn_done(st, p->id);
            continue;
        }
        GcAiChoice ch;
        if (gs_enemy_choose(gs, st, p->id, *seed, GS_EDGES_SKIP, &ch, e2, sizeof e2) != 0) {
            if (log)
                log(ctx, p->id, NULL, e2);
            gc_pawn_done(st, p->id);
            continue;
        }
        int skill = weapon_choice(gs, st, p->id); /* chosen before its walk */
        char wn[GS_WEAPONS_MAX][GS_NAME_LEN];
        int nwn = gs_pawn_weapons(gs, st, p->id, wn, e2, sizeof e2);
        if (step)
            step(ctx, GS_STEP_ENEMY_BEFORE, p->id, st, NULL, NULL, 0);
        if (ch.tile.x != p->pos.x || ch.tile.y != p->pos.y) {
            static int check = -1;
            if (check < 0)
                check = getenv("GRIDCORE_MOVECHECK") ? atoi(getenv("GRIDCORE_MOVECHECK")) : 0;
            if (check) { /* a debug aid: an enemy move longer than its speed */
                int sp = 0, pf = 0;
                char e3[64];
                gs_pawn_move(gs, st, p->id, &sp, &pf, e3, sizeof e3);
                int d = abs(ch.tile.x - p->pos.x) + abs(ch.tile.y - p->pos.y);
                if (d > sp || check > 1)
                    fprintf(stderr, "movecheck: pawn %d (%d,%d)->(%d,%d) distance %d speed %d profile %d flags %x\n",
                            (int)p->id, p->pos.x, p->pos.y, ch.tile.x, ch.tile.y, d, sp, pf, (unsigned)p->flags);
            }
            gc_move_end(st, p->id, ch.tile);
        }
        int walked = 0;
        /* the walk can kill it (a mine): the array moved up, p would be another unit (sweep 2026-12-23) */
        p = gc_pawn_find(st, ids[i % n]);
        if (p && ch.target.x >= 0) {
            /* A weapon with immediate rows (its effect list) fires now: the
               Blobber's blob, the Spider's egg (recordings: BlobberAtk1 is an
               action of the enemy turn, not a queued attack; tester 2026-11-17:
               "the Blobber throws projectiles that do not land"). A weapon
               with queued rows (q_effect) queues, as before. Both: PROVISIONAL
               order (the immediate rows first). */
            static GcDamage irows[64], qrows[64];
            static GsRowFx ifx[64];
            int ni = 0, nq = 1;
            if (nwn >= 1) {
                ni = gs_rows_fx(gs, st, p->id, wn[0], ch.target, 0, irows, ifx, 64, e2, sizeof e2);
                nq = gs_queued_rows(gs, st, p->id, wn[0], ch.target, qrows, 64, e2, sizeof e2);
            }
            p = gc_pawn_find(st, ids[i % n]);
            if (p && ni > 0) {
                if (step) { /* the walk first, then the attack */
                    step(ctx, GS_STEP_ENEMY_AFTER, p->id, st, NULL, NULL, 0);
                    walked = 1;
                    step(ctx, GS_STEP_ATTACK_BEFORE, p->id, st, irows, ifx, ni);
                }
                static GcState pre2;
                pre2 = *st;
                st->death_count = 0;
                gc_apply_effect(st, irows, ni);
                gs_row_spawns_from(gs, st, irows, ifx, ni, p->id);
                gs_row_scripts_at(st, irows, ifx, ni);
                gs_death_effects(gs, st, 1);
                gs_attacks_lost(gs, st);
                gs_note_events(gs, &pre2, st);
                if (step)
                    step(ctx, GS_STEP_ATTACK_AFTER, p->id, st, irows, ifx, ni);
                if (gs_mission_hook(gs, st, "BaseUpdate", e2, sizeof e2) < 0 && log)
                    log(ctx, -1, NULL, e2);
                p = gc_pawn_find(st, ids[i % n]);
            }
            if (p && (nq != 0 || ni <= 0) && gc_queue_attack_at(st, p->id, ch.target) == GC_TURN_OK)
                p->queue_skill = (int8_t)skill;
        }
        int32_t pid = ids[i % n];
        if (p)
            gc_pawn_done(st, pid);
        if (step && !walked)
            step(ctx, GS_STEP_ENEMY_AFTER, pid, st, NULL, NULL, 0);
        *seed = ch.next_seed; /* the seed chain goes on, also when the attack removed its attacker */
        decisions++;
        if (log)
            log(ctx, pid, &ch, NULL);
    }
    /* M1: after the last decision the engine calls the mission's
       UpdateSpawning (log 0591): new marks for the next turn */
    if (step)
        step(ctx, GS_STEP_MARKS_BEFORE, -1, st, NULL, NULL, 0);
    if (gs_mission_hook(gs, st, "UpdateSpawning", e2, sizeof e2) < 0 && log)
        log(ctx, -1, NULL, e2);
    if (step)
        step(ctx, GS_STEP_MARKS_AFTER, -1, st, NULL, NULL, 0);
    /* the last player turn: no Vek will emerge. The mission says which turn
       is its last (Mission:IsFinalTurn; Mission_Final_Cave overrides it and
       can add turns: log 0741, 21 spawn marks at its turn 4 and later that
       the fixed turn limit cleared); the turn limit only when the call fails.
       Asked in the enemy turn, where UpdateSpawning asks it: the turn count is
       still the ended turn's (final = TurnLimit - 1). Asked after the turn
       start it was true one turn early: no Vek came from "2 turns left" on
 */
    int fin = 0;
    {
        char e3[200];
        int ran = gs_mission_call(gs, st, "IsFinalTurn", &fin, e3, sizeof e3);
        if (ran <= 0)
            fin = turn_limit > 0 && turn + 1 >= turn_limit;
    }
    gc_start_turn(st, turn + 1, GC_TEAM_PLAYER);
    gs_skills_turn(gs, st, fin);
    if (fin)
        gc_clear_spawns(st);
    if (gs_mission_hook(gs, st, "BaseNextTurn", e2, sizeof e2) < 0 && log)
        log(ctx, -1, NULL, e2);
    gc_activate(st, GC_TEAM_PLAYER); /* units the hook turned on act this turn */
    (void)err;
    (void)cap;
    return decisions;
}
