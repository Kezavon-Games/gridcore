/* gridcore script layer: the campaign state (gs_campaign.h). */
#include <stdio.h>
#include <string.h>

#include "gc_state.h"
#include "gs_battle.h"
#include "gs_campaign.h"
#include "gs_internal.h"
#include "lauxlib.h"
#include "lua.h"

static const char *const GLOBALS[] = { "GameData", "RegionData", "SquadData", "GAME" };

/* GameData's Advanced Content switches, in the order of GS_CONTENT_* */
static const char *const CONTENT_KEYS[4] = { "new_enemies", "new_missions", "new_equip", "new_abilities" };

/* a new campaign keeps the switches in its GameData, as the game's saves do */
static int content_to_save(GsScript *gs, int rc)
{
    lua_State *L = gs_lua(gs);
    lua_getglobal(L, "GameData");
    if (rc >= 0 && lua_istable(L, -1))
        for (int i = 0; i < 4; i++) {
            lua_pushinteger(L, (gs_content(gs) >> i) & 1);
            lua_setfield(L, -2, CONTENT_KEYS[i]);
        }
    lua_pop(L, 1);
    return rc;
}

/* The game's reward objects: CreateEffect({...}) in its saves (pod rewards,
   CorpReward: weapon, pilot, skills; 4134 calls in 345 archived saves). The
   engine's own object is not reachable from the scripts; ours keeps the
   table and tags it, so that gs_save.c writes it back in the same form. */
static const char CAMPAIGN_LUA[] =
    "gc_Effect = gc_Effect or {}\n"
    /* the engine's Effect object (the game's CreateEffect, events.lua, makes one
       and sets only the fields it has). Its fields from the saves' CreateEffect
       tables (345 folders: money 1925, weapon 1490, stock 1289, power 757,
       cores 576, pilot 412, skill1 and skill2 373, grid 2); an unset field
       reads 0 or "" (PROVISIONAL: the engine object's defaults are not
       measured); only set fields are stored, so the save keeps its form */
    /* (the engine API list declares Effect: a stub that gives nothing) */
    "local okE, eff = pcall(function() return Effect() end)\n"
    "if not okE or (type(eff) ~= 'table' and type(eff) ~= 'userdata') then\n"
    "  local NUM = { money = 0, stock = 0, power = 0, cores = 0, grid = 0 }\n"
    "  local STR = { weapon = '', pilot = '', skill1 = '', skill2 = '' }\n"
    "  gc_Effect.__index = function(t, k) if NUM[k] then return 0 end if STR[k] then return '' end end\n"
    "  function Effect() return setmetatable({}, gc_Effect) end\n"
    "end\n"
    "if CreateEffect == nil then\n"
    "  function CreateEffect(t) if type(t) ~= 'table' then t = {} end return setmetatable(t, gc_Effect) end\n"
    "end\n"
    "function gc_campaign_offers()\n"
    "  local R, out = rawget(_G, 'RegionData'), {}\n"
    "  if type(R) ~= 'table' then return nil end\n"
    "  local M = type(GAME) == 'table' and GAME.Missions or {}\n"
    "  for i = 0, 7 do local r = R['region' .. i]\n"
    "    if type(r) == 'table' and r.state == 1 then\n"
    "      local key = type(r.mission) == 'string' and r.mission or ''\n"
    "      local k = tonumber(key:match('^Mission(%d+)$'))\n"
    "      local m = k and M[k]\n"
    "      out[#out + 1] = { i, key, type(m) == 'table' and type(m.ID) == 'string' and m.ID or '',\n"
    "        type(r.objectives) == 'table' and #r.objectives or 0 }\n"
    "    end end\n"
    "  return out end\n"
    /* the game's LoadGame (GAME becomes a GameObject, the missions get their
       classes back), then the empty LiveEnvironment and Spawner tables that
       its ReloadMissions gave to missions which had none are taken back: the
       saves have none on missions not started (botsave and 9 more of 20 picked
       saves; PROVISIONAL: why the game's own reload leaves them out is not
       known) */
    "function gc_campaign_after_load()\n"
    "  if type(LoadGame) ~= 'function' then return end\n"
    "  local had = {}\n"
    "  for k, m in pairs(GAME.Missions or {}) do\n"
    "    had[k] = { LiveEnvironment = rawget(m, 'LiveEnvironment') ~= nil, Spawner = rawget(m, 'Spawner') ~= nil } end\n"
    "  LoadGame()\n"
    "  if gc_campaign_fix_mods then gc_campaign_fix_mods() end\n"
    "  gc_GameObject = getmetatable(GAME)\n"
    "  for k, m in pairs(GAME.Missions or {}) do\n"
    "    for _, f in ipairs({ 'LiveEnvironment', 'Spawner' }) do\n"
    "      local v = rawget(m, f)\n"
    "      if had[k] and not had[k][f] and type(v) == 'table' and next(v) == nil then rawset(m, f, nil) end end end end\n"
    "function gc_campaign_new_island()\n"
    "  local R = rawget(_G, 'RegionData')\n"
    "  local isl = R and R.island\n"
    "  local corp = type(isl) == 'number' and R['island' .. isl] and R['island' .. isl].corporation\n"
    "  if type(corp) ~= 'string' then error('no corporation for the current island') end\n"
    "  createIncidents(corp, isl) end\n"
    "function gc_campaign_pay(region, earned)\n"
    /* the mission's pay (M2 reward step, docs/research/g6-campaign.md):
       each objective's earned value in its category's currency: 0 reputation
       (SquadData.money), 1 grid power (GameData.network, at most
       networkMax), 2 cores (SquadData.cores); 3 is the pod (paid when a mech
       takes it, not here). The region is done (state 2) with the earned
       values in its objectives (PROVISIONAL: value = earned, from done regions
       of the saves) */
    "  local R, G, S = rawget(_G, 'RegionData'), rawget(_G, 'GameData'), rawget(_G, 'SquadData')\n"
    "  local r = R and R['region' .. region]\n"
    "  if type(r) ~= 'table' or type(G) ~= 'table' or type(S) ~= 'table' then error('no region ' .. tostring(region)) end\n"
    "  local obj = type(r.objectives) == 'table' and r.objectives or {}\n"
    "  local base = obj[0] ~= nil and 0 or 1\n"
    "  for i, e in ipairs(earned) do local o = obj[base + i - 1]\n"
    "    if type(o) == 'table' then\n"
    "      local c = o.category\n"
    "      if c == 0 then S.money = (S.money or 0) + e\n"
    "      elseif c == 1 then gc_add_power(G, e)\n"
    "      elseif c == 2 then S.cores = (S.cores or 0) + e end\n"
    "      o.value = e end end\n"
    "  r.state = 2 end\n"
    /* power over the grid's maximum goes to GameData.overflow, which
       is the extra grid defense in percent: 2 a point under 10, then 1, at
       most 25 (gc_overflow_add's rule; 8579 End Turn saves and a lab run,
       2026-12-24: no odd value under 10, none over 25, the same on each
       difficulty). Grid defense = 15 + overflow + 3 per pilot with the Grid
       skill (216 of 221 HUD pictures, 2026-12-08) */
    /* On Unfair each gain counts twice: 31 of 31 gains in the bot's saves
       were 2 or more, with goals worth 1 (2026-12-24; the game's notes for
       1.2.71 say so too). PROVISIONAL: that a bought point counts twice */
    "function gc_add_power(G, e)\n"
    "  if e > 0 and tonumber(G.difficulty) == 3 then e = e * 2 end\n"
    "  local n, m = (G.network or 0) + e, G.networkMax or 7\n"
    "  if n > m then local o = tonumber(G.overflow) or 0\n"
    "    for _ = 1, n - m do o = o < 10 and o + 2 or o + 1 end\n"
    "    G.overflow = math.min(o, 25); n = m end\n"
    "  G.network = n end\n"
    "function gc_grid_defense()\n"
    "  local G, S, d = rawget(_G, 'GameData') or {}, rawget(_G, 'SquadData') or {}, 15\n"
    "  d = d + (tonumber(G.overflow) or 0)\n"
    "  for k = 0, 2 do local p = type(S['pawn' .. k]) == 'table' and S['pawn' .. k].pilot\n"
    "    if type(p) == 'table' then local lv = tonumber(p.level) or 0\n"
    "      if (lv >= 1 and tonumber(p.skill1) == 2) or (lv >= 2 and tonumber(p.skill2) == 2) then d = d + 3 end end end\n"
    "  return d end\n"
    "function gc_campaign_pay_goals(region, goals)\n"
    /* the mission's goals { text, rep, potential, category } (its script's
       own categories): the region's stored objectives take their goal by
       text id (each used once; the pod's stays 0 unless taken); a region with
       none gets the goals as its objectives (PROVISIONAL: the form of done
       regions in the saves: text, category, value, potential, param1, param2) */
    "  local R = rawget(_G, 'RegionData')\n"
    "  local r = R and R['region' .. region]\n"
    "  if type(r) ~= 'table' then error('no region ' .. tostring(region)) end\n"
    "  if type(r.objectives) ~= 'table' or (r.objectives[0] == nil and r.objectives[1] == nil) then\n"
    "    r.objectives = {}\n"
    "    for j, g in ipairs(goals) do r.objectives[j - 1] = { text = g[1], category = g[4], value = 0, potential = g[3],\n"
    "      param1 = '', param2 = '' } end end\n"
    "  local obj = r.objectives\n"
    "  local base = obj[0] ~= nil and 0 or 1\n"
    "  local used, out, i = {}, {}, base\n"
    "  while obj[i] ~= nil do local e = 0\n"
    "    for j, g in ipairs(goals) do if not used[j] and g[1] == obj[i].text then used[j] = true; e = math.max(g[2], 0); break end end\n"
    "    out[#out + 1] = e; i = i + 1 end\n"
    "  local unmatched = 0\n"
    "  for j = 1, #goals do if not used[j] then unmatched = unmatched + 1 end end\n"
    "  return out, unmatched end\n"
    /* RN: the regions next to each region, per island (0 to 3): the pairs that
       explain the open regions of 7224 saves */
    "function gc_region_neighbours(island)\n"
    "  local P = { [0] = { 0,2, 0,6, 1,2, 1,3, 2,3, 2,6, 3,4, 3,6, 4,5, 4,6, 4,7, 5,7 },\n"
    "    { 0,1, 0,6, 1,2, 1,3, 2,3, 2,4, 3,4, 3,5, 4,5, 4,7, 5,6, 5,7, 6,7 },\n"
    "    { 0,2, 0,3, 1,2, 2,3, 3,4, 3,5, 4,5, 4,6, 5,6, 6,7 },\n"
    "    { 0,1, 0,4, 1,2, 1,4, 1,5, 2,3, 2,5, 3,5, 3,6, 3,7, 4,5, 5,6, 6,7 } }\n"
    "  local t, p = {}, P[island or 0] or P[0]\n"
    "  for i = 0, 7 do t[i] = {} end\n"
    "  for i = 1, #p, 2 do t[p[i]][p[i + 1]] = true; t[p[i + 1]][p[i]] = true end\n"
    "  return t end\n"
    "function gc_campaign_next(done_region)\n"
    /* the island map after a mission (the engine's rule; no script sets
       region states). Measured in the bot's saves: an island has 8 regions
       and 7 missions plus its boss (Mission8); one region starts empty
       (state 2, the HQ); after each mission the regions next to a finished
       one open (state 0 to 1, RN); after the 4th mission the boss is offered
       in the HQ and every open region closes (state 3; 50 of 50 saves with
       the boss offered). Returns 'boss' when the boss is
       offered now, 'island' when the boss mission was the one done, else
       the number of new offers */
    "  local R = rawget(_G, 'RegionData')\n"
    "  if type(R) ~= 'table' then error('no RegionData') end\n"
    "  local was = R['region' .. done_region]\n"
    "  if type(was) == 'table' and was.gc_boss then return 'island' end\n"
    "  local done, zero, two = 0, {}, {}\n"
    "  for i = 0, 7 do local r = R['region' .. i]\n"
    "    if type(r) == 'table' then\n"
    "      if r.state == 2 then done = done + 1; if i ~= done_region then two[#two + 1] = i end end\n"
    "      if r.state == 0 then zero[#zero + 1] = i end end end\n"
    "  done = done - 1\n" /* the empty region */
    "  if done >= 4 and #two > 0 then\n"
    "    for i = 0, 7 do local r = R['region' .. i]\n"
    "      if type(r) == 'table' and (r.state == 0 or r.state == 1) then r.state = 3 end end\n"
    /* the boss goes to the island's first empty region (the bot's save
       copies, 2026-11-23: 66 of 66); a loaded island with no record of it:
       a state-2 region by random_int (CLOSE MODEL) */
    "    local e = tonumber(R.gc_empty_region)\n"
    "    local bi = e and R['region' .. e] and e or two[random_int(#two) + 1]\n"
    "    local b = R['region' .. bi]\n"
    "    b.state = 1; b.mission = 'Mission8'; b.gc_boss = true; b.objectives = nil\n"
    "    return 'boss' end\n"
    /* RN: every assigned region next to a finished one (or to the HQ) opens:
       7164 of 7224 saves; the other 60 are of the VM hunt, which steered the
       map (2026-12-24). No region opens that has no such neighbour */
    "  local nb, n = gc_region_neighbours(tonumber(R.island)), 0\n"
    "  local open = {}\n"
    "  for i = 0, 7 do local r = R['region' .. i]\n"
    "    if type(r) == 'table' and r.state == 2 then for j in pairs(nb[i]) do open[j] = true end end end\n"
    "  local offered = 0\n"
    "  for i = 0, 7 do local r = R['region' .. i]\n"
    "    if type(r) == 'table' then\n"
    "      if r.state == 0 and open[i] then r.state = 1; n = n + 1 end\n"
    "      if r.state == 1 then offered = offered + 1 end end end\n"
    /* an island with other regions than the game's: never without an offer */
    "  if offered == 0 and #zero > 0 then R['region' .. zero[1]].state = 1; n = 1 end\n"
    "  return n end\n"
    /* the island's shop and reward (SquadData.CorpStore, CorpReward; the
       engine's rules, no script sets them). Measured in 346 saves: a bought
       weapon's slot keeps its weapon at stock 0 (83 of 83) and the weapon
       goes to storage or a mech; each buy is a store_undo_N entry
       { Effect = the item } (store_undo_size). Stock -1 (core, power): no
       limit. Storage slots: storage_3 and up (the saves' indices 3 to 5;
       PROVISIONAL: why from 3 is not known). Power over networkMax goes
       to GameData.overflow (gc_add_power). */
    "local function gc_store_slot(S, value, key)\n"
    "  local i = 3\n"
    "  while S['storage_' .. i] ~= nil do i = i + 1 end\n"
    "  S['storage_' .. i] = { [key] = value }\n"
    "  return i end\n"
    "function gc_store_slot_pub(S, value, key) return gc_store_slot(S, value, key) end\n"
    "local function gc_apply(item, G, S)\n"
    "  local raw = rawget(item, 'money')\n"
    "  if rawget(item, 'cores') then S.cores = (S.cores or 0) + item.cores end\n"
    "  if rawget(item, 'power') then gc_add_power(G, item.power) end\n"
    "  if type(rawget(item, 'weapon')) == 'string' and item.weapon ~= '' then gc_store_slot(S, item.weapon, 'weapon') end\n"
    "  if type(rawget(item, 'pilot')) == 'string' and item.pilot ~= '' then\n"
    "    local k = gc_store_slot(S, item.pilot, 'id')\n"
    /* the reward's skills as words (Move, Health, Reactor, Grid); the saves'
       pilots as numbers (0 Health, 1 Move measured; 2 Grid, 3 Reactor by
       elimination, PROVISIONAL) */
    "    local num = { Health = 0, Move = 1, Grid = 2, Reactor = 3, Opener = 4, Closer = 5, Popular = 6, Thick = 7, Skilled = 8,\n"
    "      Invulnerable = 9, Adrenaline = 10, Pain = 11, Regen = 12, Conservative = 13 }\n"
    "    local function n(x) return num[x] or tonumber(x) end\n"
    "    S['storage_' .. k].pilot = true; S['storage_' .. k].skill1 = n(rawget(item, 'skill1')); S['storage_' .. k].skill2 = n(rawget(item, 'skill2'))\n"
    "    S['storage_' .. k].level = 0; S['storage_' .. k].exp = 0 end end\n"
    "function gc_campaign_buy(k)\n"
    "  local S, G = rawget(_G, 'SquadData'), rawget(_G, 'GameData')\n"
    "  local item = type(S) == 'table' and type(S.CorpStore) == 'table' and S.CorpStore[k]\n"
    "  if type(item) ~= 'table' then return 'no such item' end\n"
    "  local stock = rawget(item, 'stock')\n"
    "  if stock == 0 then return 'sold out' end\n"
    "  local cost = -(rawget(item, 'money') or 0)\n"
    "  if (S.money or 0) < cost then return 'not enough reputation' end\n"
    "  S.money = S.money - cost\n"
    "  gc_apply(item, G, S)\n"
    "  if stock ~= -1 then rawset(item, 'stock', 0) end\n"
    "  local n = S.store_undo_size or 0\n"
    "  local copy = {}\n"
    "  for f, x in pairs(item) do copy[f] = x end\n"
    "  S['store_undo_' .. n] = { Effect = CreateEffect(copy) }\n"
    "  S.store_undo_size = n + 1\n"
    "  return true end\n"
    "function gc_campaign_claim(k)\n"
    "  local S, G = rawget(_G, 'SquadData'), rawget(_G, 'GameData')\n"
    "  if S.RewardClaimed == true then return 'already claimed' end\n"
    "  local item = type(S.CorpReward) == 'table' and S.CorpReward[k]\n"
    "  if type(item) ~= 'table' then return 'no such reward' end\n"
    "  gc_apply(item, G, S)\n"
    "  S.RewardClaimed = true\n"
    "  return true end\n"
    /* the island won: secured, the island map closes (RegionData.island -1
       on the island choice; 25 saves), the sector counts it */
    "function gc_campaign_island_done()\n"
    "  local R = rawget(_G, 'RegionData')\n"
    "  local i = R['island' .. tostring(R.island)]\n"
    "  if type(i) ~= 'table' then error('no current island') end\n"
    "  i.secured = true; R.island = -1; R.sector = (R.sector or 0) + 1 end\n"
    /* a new island (the engine's start, measured in the saves):
       - its missions: the game's createIncidents (L2, gs_campaign_new_island);
       - the regions (measured 2026-12-01: 617 island starts in the bot's
         saves): the corporation's HQ (state 2, no mission) is one of 4 or 5
         fixed regions of each island, and the offered regions are exactly
         that HQ's neighbours (2 or 3; RN). The HQ pick: equal weights (1786
         starts: counts 85 83 82 66, 128 159 139 125 130, 19 23 26 22 23,
         141 139 134 147 115). The missions on the regions in an even random
         order (first offers by mission number: 633 to 697 of 4639);
       - the reward: a weapon and a pilot from the game's own getWeaponDrop /
         getPilotDrop, the pilot's two skills two different ones of Move,
         Health, Reactor, Grid (158 islands: 90 77 76 73, uniform fits), and
         grid power 2 (347 of 347 saves);
       - the shop: 4 slots at 2 (getWeaponDrop), sector + 2 of them filled
         (see below), a core at 3, grid power at 1 (no limit) */
    /* PD: which of the island's missions DONE + 1 to 4 have a pod (even) */
    "function gc_pod_plan(done)\n"
    "  local R, cand = RegionData, {}\n"
    "  R.gc_pod_at = { 0, 0, 0, 0 }\n"
    "  for k = done + 1, 4 do cand[#cand + 1] = k end\n"
    "  for _ = 1, #(R.podRewards or {}) do if #cand == 0 then break end\n"
    "    R.gc_pod_at[table.remove(cand, random_int(#cand) + 1)] = 1 end end\n"
    "function gc_campaign_start_island(island)\n"
    "  local R, S = rawget(_G, 'RegionData'), rawget(_G, 'SquadData')\n"
    "  local isl = R['island' .. island]\n"
    "  if type(isl) ~= 'table' then error('no island ' .. tostring(island)) end\n"
    "  if isl.secured then error('island ' .. island .. ' is secured') end\n"
    "  R.island = island\n"
    /* the reputation not spent is lost with the island: 292 of 292 first
       battles of a next island in the bot's saves start at 0 (2026-12-24) */
    "  if type(S) == 'table' then S.money = 0 end\n"
    "  createIncidents(isl.corporation, island)\n"
    "  local HQ = { [0] = { 0, 1, 5, 7 }, { 0, 1, 2, 6, 7 }, { 0, 2, 4, 5, 6 }, { 0, 2, 4, 6, 7 } }\n"
    "  local hqs = HQ[island]\n"
    "  local hq = hqs[random_int(#hqs) + 1]\n"
    "  local near = gc_region_neighbours(island)[hq]\n"
    "  local order = {}\n"
    "  for i = 0, 7 do if i ~= hq then table.insert(order, random_int(#order + 1) + 1, i) end end\n"
    "  table.insert(order, hq)\n"
    "  for j = 1, 8 do local r = R['region' .. order[j]]\n"
    "    if type(r) ~= 'table' then r = {}; R['region' .. order[j]] = r end\n"
    "    r.objectives = nil; r.player = nil; r.gc_boss = nil\n"
    "    if j <= 7 then r.mission = 'Mission' .. j; r.state = near[order[j]] and 1 or 0 else r.mission = nil; r.state = 2; R.gc_empty_region = order[j] end end\n"
    "  pcall(gc_campaign_name_regions, isl.corporation)\n"
    /* PD: the island's time pods: the game's getPodList(sector) with the
       sectors 0 to 3 (1, 1, 2, 2 pods; each a reward from GAME.PodDeck), kept
       as the saves' RegionData.podRewards. The pods belong to the island's
       first four missions, whatever their regions, never to the boss: 1 in 4
       a mission on the first two islands (1232 of 4908), 1 in 2 on the
       last two (742 of 1461); a pod is given when a battle starts (0 of 15061
       open regions had one) */
    "  local okp, pods = pcall(getPodList, tonumber(R.sector) or 0)\n"
    /* a copy: getPodList keeps its list in the global 'pods' (the save
       writer would write that name, nil when the file loads) */
    "  R.podRewards = {}\n"
    "  if okp and type(pods) == 'table' then for _, v in ipairs(pods) do local c = {}\n"
    "    if type(v) == 'table' then for f, x in pairs(v) do c[f] = x end end\n"
    "    R.podRewards[#R.podRewards + 1] = CreateEffect(c) end end\n"
    "  rawset(_G, 'pods', nil)\n"
    "  for i = 0, 7 do local r = R['region' .. i] if type(r) == 'table' then r.gc_pod = nil; r.gc_pod_got = nil; r.gc_pod_secret = nil end end\n"
    "  gc_pod_plan(0)\n"
    "  S.RewardClaimed = false\n"
    "  for k = 0, (S.store_undo_size or 0) - 1 do S['store_undo_' .. k] = nil end\n"
    "  S.store_undo_size = 0\n"
    /* the drops ask Game:IsMechClass(class) (rarer weapons of classes the
       squad has no mech of). Our engine's Game has no measured IsMechClass: a stand-in during the draws,
       true when a squad mech's pawn type (SquadData.pawnN.type) has that
       Class. PROVISIONAL: the engine function is not measured; the class
       rates of shop weapons in the saves would check it */
    "  local had = rawget(_G, 'Game')\n"
    "  do\n"
    "    Game = { GetSector = function(self) return (tonumber(R.sector) or 0) + 1 end, IsMechClass = function(self, c)\n"
    "      for k = 0, 2 do local p = S['pawn' .. k]\n"
    "        local t = type(p) == 'table' and rawget(_G, tostring(p.type))\n"
    "        if type(t) == 'table' and t.Class == c then return true end end\n"
    "      return false end } end\n"
    "  local skills = { 'Move', 'Health', 'Reactor', 'Grid' }\n"
    "  local a = random_int(4) + 1\n"
    "  local b = random_int(3) + 1; if b >= a then b = b + 1 end\n"
    "  pcall(gc_prune_pilot_deck)\n"
    /* the squad's own weapons (equipped and stored) are not offered: 7551
       bot saves, no shop weapon was one the squad had equipped (tester
       2026-12-19: "weapon I have equipped showed up in the shop") */
    "  pcall(function()\n"
    "    local function base(w) return (w:gsub('_AB$', ''):gsub('_A$', ''):gsub('_B$', '')) end\n"
    "    for k = 0, 2 do local p = S['pawn' .. k]\n"
    "      if type(p) == 'table' then for _, f in ipairs({ 'primary', 'secondary' }) do\n"
    "        if type(p[f]) == 'string' and p[f] ~= '' then removeWeapon(base(p[f])) end end end end\n"
    "    for k = 0, (tonumber(S.storage_size) or 3) - 1 do local it = S['storage_' .. k]\n"
    "      if type(it) == 'table' and type(it.weapon) == 'string' then removeWeapon(base(it.weapon)) end end\n"
    "  end)\n"
    "  S.CorpReward = { CreateEffect({ weapon = getWeaponDrop() }),\n"
    "    CreateEffect({ pilot = getPilotDrop(), skill1 = skills[a], skill2 = skills[b] }), CreateEffect({ power = 2 }) }\n"
    /* the new skills, or a pilot with a Blacklist: drawn for this pilot */
    "  do local e = S.CorpReward[2]; local t = type(e.pilot) == 'string' and rawget(_G, e.pilot) or nil\n"
    "    local bl = type(t) == 'table' and type(t.Blacklist) == 'table' and #t.Blacklist > 0\n"
    "    if bl or (type(GameData) == 'table' and tonumber(rawget(GameData, 'new_abilities')) == 1) then\n"
    "      local x, y, N = gc_roll_skills(e.pilot); e.skill1 = N[x]; e.skill2 = N[y] end end\n"
    "  S.CorpStore = {}\n"
    /* weapons for sale: sector + 2, at most 4 (the bot's save copies,
       stores with no buy: sector 0: 2 in 93 of 93, 1: 3 in 75 of 75, 2 and
       3: 4 in 47 of 47); the other slots sold out (stock 0), as the saves */
    "  local nw = math.min(4, (tonumber(R.sector) or 0) + 2)\n"
    "  for k = 1, 4 do if k <= nw then S.CorpStore[k] = CreateEffect({ weapon = getWeaponDrop(), money = -2 })\n"
    "    else S.CorpStore[k] = CreateEffect({ stock = 0 }) end end\n"
    "  S.CorpStore[5] = CreateEffect({ cores = 1, money = -3, stock = -1 })\n"
    "  S.CorpStore[6] = CreateEffect({ power = 1, money = -1, stock = -1 })\n"
    "  Game = had end\n"
    /* a new campaign (the hangar's start): GAME from the game's own
       startNewGame; the engine's tables with the values of the first-island
       saves (8 of 8 at sector 0: grid power 5 of 7, reputation 0, cores 0;
       islands 0 to 3: Corp_Grass, Corp_Desert, Corp_Snow, Corp_Factory);
       the island choice next (RegionData.island -1). Fields the saves have
       that the loop does not use yet (GameData.current, pilots, mechs) are
       left out */
    "function gc_campaign_new_game(seed, squad)\n"
    "  GAME = nil\n"
    "  startNewGame()\n"
    "  gc_GameObject = getmetatable(GAME)\n"
    "  GameData = { network = 5, networkMax = 7, seed = seed, difficulty = GetDifficulty(), save_version = 1 }\n"
    "  RegionData = { sector = 0, island = -1, iBattleRegion = 0 }\n"
    "  local corps = { 'Corp_Grass', 'Corp_Desert', 'Corp_Snow', 'Corp_Factory' }\n"
    "  for i = 0, 3 do RegionData['island' .. i] = { id = i, corporation = corps[i + 1], secured = false } end\n"
    "  for i = 0, 7 do RegionData['region' .. i] = { state = 2 } end\n"
    "  SquadData = { money = 0, cores = 0, RewardClaimed = false, store_undo_size = 0, CorpStore = {}, CorpReward = {} }\n"
    /* the default squad (the game's first squad: PunchMech, TankMech,
       ArtiMech), each with its pawn type's first skill as primary weapon */
    /* the squad: the game's getStartingSquad(choice) (its mech types at 3, 6, 9) */
    "  local types = { 'PunchMech', 'TankMech', 'ArtiMech' }\n"
    "  local ok, sq = pcall(getStartingSquad, squad or 0)\n"
    "  if ok and type(sq) == 'table' and type(sq[3]) == 'string' and type(sq[6]) == 'string' and type(sq[9]) == 'string' then\n"
    "    types = { sq[3], sq[6], sq[9] }; SquadData.gc_squad = sq[1] end\n"
    /* Random Squad and Custom Squad: the player's three
       mech types (gc_custom_types); no squad of its own (no squad
       achievements). CLOSE MODEL: the game's rules for both are in its
       program, not its scripts */
    "  local ct = rawget(_G, 'gc_custom_types')\n"
    "  if type(ct) == 'table' and #ct == 3 then types = { ct[1], ct[2], ct[3] }; SquadData.gc_squad = '' end\n"
    "  for k, t in ipairs(types) do\n"
    "    local def = rawget(_G, t)\n"
    "    local w = type(def) == 'table' and type(def.SkillList) == 'table' and def.SkillList[1] or nil\n"
    "    local m1, m2 = gc_new_mods(w)\n"
    /* the starting pilots (the fresh start's: Pilot_Original, Pilot_Soldier,
       Pilot_Archive) at level 0 with two different skills (PROVISIONAL:
       the game's starting skills are not measured) */
    /* the first pilot: Pilot_Original (the game's default pick); the other
       two: corporate recruits (the bot's first battles of 101 new games:
       Pilot_Archive, Pilot_Rust, Pilot_Pinnacle, Pilot_Detritus fill them;
       the drawing is random_int, PROVISIONAL) */
    "    if k == 1 then local r = { 'Pilot_Archive', 'Pilot_Rust', 'Pilot_Pinnacle', 'Pilot_Detritus' }\n"
    "      local a = table.remove(r, random_int(#r) + 1)\n"
    /* the first pilot: the player's choice (gc_first_pilot, the squad
       screen's Time Traveler; tester 2026-11-29), else Pilot_Original */
    "      local first = rawget(_G, 'gc_first_pilot') or 'Pilot_Original'\n"
    /* its mech: gc_first_mech (1 to 3, the squad screen's choice; tester
       2026-12-01), else the first. The draws as before */
    "      local ps = { a, table.remove(r, random_int(#r) + 1) }\n"
    "      local fm = tonumber(rawget(_G, 'gc_first_mech')) or 1\n"
    "      if fm < 1 or fm > 3 then fm = 1 end\n"
    "      table.insert(ps, fm, first); gc_start_pilots = ps end\n"
    "    local pilots = gc_start_pilots\n"
    /* the Secret Squad's Vek have pilots of their own (pilots.lua:
       Pilot_BeetleMech, Pilot_HornetMech, Pilot_ScarabMech) */
    "    if gc_vek_pilot('Pilot_' .. tostring(t)) then pilots[k] = 'Pilot_' .. t end\n"
    "    local a, b = gc_roll_skills(pilots[k])\n"
    "    local def_h = type(def) == 'table' and tonumber(def.Health) or nil\n"
    "    local w2 = type(def) == 'table' and type(def.SkillList) == 'table' and def.SkillList[2] or nil\n"
    "    local n1, n2 = gc_new_mods(w2)\n"
    "    SquadData['pawn' .. (k - 1)] = { type = t, mech = true, primary = w, primary_mod1 = m1, primary_mod2 = m2, max_health = def_h,\n"
    "      primary_power = gc_new_power(w, true, t), secondary_power = w2 and gc_new_power(w2, true, t) or nil,\n"
    "      primary_power_class = gc_class_penalty(w, t), secondary_power_class = w2 and gc_class_penalty(w2, t) or nil,\n"
    "      secondary = w2, secondary_mod1 = w2 and n1 or nil, secondary_mod2 = w2 and n2 or nil,\n"
    "      pilot = { id = pilots[k], level = 0, exp = 0, skill1 = a, skill2 = b } } end end\n"
    /* the squad's mechs (SquadData.pawn0 to pawn2: type, primary, secondary
       and their upgrade slots primary_mod1 / _mod2: one slot per point of
       the weapon's UpgradeCost, e.g. Prime_Punchmech {2, 3}: 2 and 3 slots in
       the saves). An upgrade is on when all its slots are powered (> 0); the
       battle uses the weapon's _A, _B or _AB table (the recordings' attack
       inputs name them: Prime_Punchmech_A 74, _AB 10). PROVISIONAL: the
       powered rule; the bot's per-battle save copies with the same battle's
       recorded weapons will check it. max_health: the save's, with the
       pilot's Health skill (+2) and health upgrades in it (logs 0601 to
       0712: Health skill +2 in 284 mech starts, without it +0 in 917, 1 case
       with the skill +0; the other +2 cases have a health upgrade) */
    /* a weapon that needs power (PowerCost: its _power slots) is not
       usable until all its slots are powered (the game greys it;
       ours: left out of the battle, CLOSE MODEL) */
    "local function gc_up_name(w, m1, m2, pw)\n"
    "  if type(w) ~= 'string' or w == '' then return '-' end\n"
    /* tester 2026-11-27 (A5 "match the game"): an unpowered weapon stays in
       its slot, greyed and not usable; '~' marks it */
    "  if type(pw) == 'table' then for _, x in ipairs(pw) do if (tonumber(x) or 0) <= 0 then return '~' .. w end end end\n"
    "  local function on(m) if type(m) ~= 'table' or #m == 0 then return false end\n"
    "    for _, x in ipairs(m) do if (tonumber(x) or 0) <= 0 then return false end end return true end\n"
    "  local a, b = on(m1), on(m2)\n"
    "  local n = a and b and w .. '_AB' or a and w .. '_A' or b and w .. '_B' or w\n"
    "  if rawget(_G, n) == nil then return w end\n"
    "  return n end\n"
    /* the level skill number N (GS_SKILL_* in gs_engine.h) of pilot PL */
    "function gc_vek_pilot(id) local t = type(id) == 'string' and rawget(_G, id)\n"
    "  return type(t) == 'table' and t.Skill == 'Survive_Death' end\n"
    "function gc_pilot_has(pl, n)\n"
    "  if type(pl) ~= 'table' then return false end\n"
    "  local lv = tonumber(pl.level) or 0\n"
    "  return (lv >= 1 and tonumber(pl.skill1) == n) or (lv >= 2 and tonumber(pl.skill2) == n) end\n"
    /* the battle's skills: gc_skills[mech][number] */
    "function gc_battle_skills()\n"
    "  gc_skills = {}; gc_vek_kills = {}; gc_last_turn = nil\n"
    "  for k = 0, 2 do local p = SquadData['pawn' .. k]\n"
    "    if type(p) == 'table' then for n = 0, 13 do if gc_pilot_has(p.pilot, n) then\n"
    "      gc_skills[k] = gc_skills[k] or {}; gc_skills[k][n] = true end end end end end\n"
    /* two different skills for a new pilot: every one of the four with the
       same chance (the bot's saves, 1230 pilots); with the Advanced Content's
       Pilot Abilities all 14 (PROVISIONAL: the same chance for each); never
       one of the pilot's Blacklist (pilots.lua; Zoltan without Health 8 of 8) */
    "function gc_roll_skills(id)\n"
    "  local N = { [0] = 'Health', 'Move', 'Grid', 'Reactor', 'Opener', 'Closer', 'Popular', 'Thick', 'Skilled', 'Invulnerable',\n"
    "    'Adrenaline', 'Pain', 'Regen', 'Conservative' }\n"
    "  local ab = type(GameData) == 'table' and tonumber(rawget(GameData, 'new_abilities')) == 1\n"
    "  local t = type(id) == 'string' and rawget(_G, id) or nil\n"
    "  local no, l = {}, {}\n"
    "  for _, w in ipairs(type(t) == 'table' and type(t.Blacklist) == 'table' and t.Blacklist or {}) do no[w] = true end\n"
    "  for n = 0, ab and 13 or 3 do if not no[N[n]] then l[#l + 1] = n end end\n"
    "  local a = random_int(#l); local b = random_int(#l - 1); if b >= a then b = b + 1 end\n"
    "  return l[a + 1], l[b + 1], N end\n"
    /* the pilot's Move skill (index 1; skill1 from level 1, skill2 from
       level 2): +1 move (logs 0601 to 0712: with it every mech start moved
       1 or more over the type's MoveSpeed; index 3 also showed +1 through
       the bot spending its Reactor power on move, not modelled) */
    "function gc_pilot_move(pl)\n"
    "  return (gc_pilot_has(pl, 1) and 1 or 0) + (gc_pilot_has(pl, 8) and 1 or 0) end\n"
    /* the pilot's ability needs reactor power (pilots.lua PowerCost: Gana,
       Archimedes, Prospero 1, Silica 2; every other pilot 0): the saves'
       pilot.power, one slot a point. VM 2026-12-22: without it
       Pawn:IsAbility is false and the ability does nothing (569 pilot
       entries of the bot's saves: never powered) */
    "function gc_pilot_cost(pl)\n"
    "  local t = type(pl) == 'table' and type(pl.id) == 'string' and rawget(_G, pl.id)\n"
    "  return type(t) == 'table' and tonumber(t.PowerCost) or 0 end\n"
    "function gc_pilot_power(pl)\n"
    "  local n = gc_pilot_cost(pl)\n"
    "  if n < 1 then return {} end\n"
    "  if type(pl.power) ~= 'table' then pl.power = {} end\n"
    "  for i = 1, n do pl.power[i] = tonumber(pl.power[i]) or 0 end\n"
    "  return pl.power end\n"
    "function gc_pilot_skill_of(k)\n"
    "  local p = type(SquadData) == 'table' and SquadData['pawn' .. k]\n"
    "  local pl = type(p) == 'table' and p.pilot\n"
    "  local t = type(pl) == 'table' and type(pl.id) == 'string' and rawget(_G, pl.id)\n"
    "  if type(t) ~= 'table' or type(t.Skill) ~= 'string' then return '' end\n"
    "  for _, x in ipairs(gc_pilot_power(pl)) do if x <= 0 then return '' end end\n"
    "  return t.Skill end\n"
    /* the mech's max health with its pilot: Zoltan's mech has 1 (the saves'
       max_health 1 in 4 of 4), Rock's 3 more (VM: UnstableTank 3 to 6) */
    /* PV8: Networked Armor: +1 to every mech, its upgrade +2 (VM 2026-12-22:
       max 3 to 4, 4 to 5) */
    "function gc_squad_armor()\n"
    "  local S, n = rawget(_G, 'SquadData'), 0\n"
    "  for k = 0, 2 do local p = type(S) == 'table' and S['pawn' .. k]\n"
    "    if type(p) == 'table' then for _, s in ipairs({ 'primary', 'secondary' }) do\n"
    "      local w = gc_up_name(p[s], p[s .. '_mod1'], p[s .. '_mod2'], p[s .. '_power'])\n"
    "      if w == 'Passive_Defenses' then n = math.max(n, 1) elseif w == 'Passive_Defenses_A' then n = 2 end end end end\n"
    "  return n end\n"
    "function gc_mech_health(p)\n"
    "  local h = tonumber(p.max_health) or 0\n"
    "  if h > 0 then h = h + gc_squad_armor() end\n"
    "  local t = type(p.pilot) == 'table' and type(p.pilot.id) == 'string' and rawget(_G, p.pilot.id)\n"
    "  local sk = type(t) == 'table' and t.Skill or ''\n"
    "  if h > 0 and sk == 'Zoltan_Skill' then return 1 end\n"
    "  if h > 0 and sk == 'Rock_Skill' then return h + 3 end\n"
    "  return h end\n"
    "function gc_campaign_squad()\n"
    "  local S, out = rawget(_G, 'SquadData'), {}\n"
    "  for k = 0, 2 do local p = type(S) == 'table' and S['pawn' .. k]\n"
    "    if type(p) == 'table' and type(p.type) == 'string' then\n"
    "      out[#out + 1] = { p.type, gc_up_name(p.primary, p.primary_mod1, p.primary_mod2, p.primary_power),\n"
    "        gc_up_name(p.secondary, p.secondary_mod1, p.secondary_mod2, p.secondary_power), gc_mech_health(p),\n"
    "        gc_pilot_move(p.pilot) + ((type(p.movePower) == 'table' and (tonumber(p.movePower[1]) or 0) > 0) and 1 or 0) } end end\n"
    "  return out end\n"
    "function gc_new_mods(w)\n"
    "  local t = type(w) == 'string' and rawget(_G, w)\n"
    "  local c = type(t) == 'table' and type(t.UpgradeCost) == 'table' and t.Upgrades ~= 0 and t.UpgradeCost or {}\n" /* Upgrades 0: none, though it has costs (the A.C.I.D. Projector, 19546 of 19546 recorded; tester 2026-12-23) */
    "  local m1, m2 = {}, {}\n"
    "  for i = 1, tonumber(c[1]) or 0 do m1[i] = 0 end\n"
    "  for i = 1, tonumber(c[2]) or 0 do m2[i] = 0 end\n"
    "  return m1, m2 end\n"
    /* a weapon's own power slots (the saves' primary_power, secondary_power:
       one per point of its PowerCost; {} none needed). The bot's 349 saves:
       289 weapons with an unpowered slot, none of them with a powered
       upgrade (20 powered weapons have upgrades): an upgrade needs the
       weapon powered */
    /* the class penalty (tester 2026-11-28 "check on weapon compatibility
       types with mechs"; TipText_MechClass: "Weapons not in the same class
       will cost 1 extra Reactor Power"): a weapon whose Class is not Any
       (or empty) and not the mech type's Class gets one more slot, and the
       save's _power_class is true. The bot's saves: 1306 of 1306 equipped
       weapons (98 more of unknown tables not checked) */
    "function gc_class_penalty(w, mt)\n"
    "  local t, m = type(w) == 'string' and rawget(_G, w), type(mt) == 'string' and rawget(_G, mt)\n"
    "  local wc = type(t) == 'table' and t.Class or nil\n"
    "  local mc = type(m) == 'table' and m.Class or nil\n"
    /* a Cyborg: any weapon or passive that is not a Cyborg's own
       (TipText_Cyborg; no save has one: not checked) */
    "  if mc == 'TechnoVek' then return type(wc) == 'string' and wc ~= mc end\n"
    "  return type(wc) == 'string' and wc ~= '' and wc ~= 'Any' and type(mc) == 'string' and wc ~= mc end\n"
    "function gc_new_power(w, on, mt)\n"
    "  local t = type(w) == 'string' and rawget(_G, w)\n"
    "  local out = {}\n"
    "  local n = (type(t) == 'table' and tonumber(t.PowerCost) or 0) + (gc_class_penalty(w, mt) and 1 or 0)\n"
    "  for i = 1, n do out[i] = on and 1 or 0 end\n"
    "  return out end\n"
    "function gc_powered(m)\n"
    "  if type(m) ~= 'table' then return true end\n"
    "  for _, x in ipairs(m) do if (tonumber(x) or 0) <= 0 then return false end end\n"
    "  return true end\n"
    /* power upgrade u (1 A, 2 B) of mech k's primary weapon: one core per
       empty slot */
    "function gc_campaign_upgrade(k, u)\n"
    "  local S = rawget(_G, 'SquadData')\n"
    "  local p = type(S) == 'table' and S['pawn' .. k]\n"
    "  if type(p) ~= 'table' then return 'no mech ' .. k end\n"
    "  if not gc_powered(p.primary_power) then return 'power the weapon first' end\n"
    "  local m = p['primary_mod' .. u]\n"
    "  if type(m) ~= 'table' or #m == 0 then return 'no such upgrade' end\n"
    "  local need = 0\n"
    "  for _, x in ipairs(m) do if (tonumber(x) or 0) <= 0 then need = need + 1 end end\n"
    "  if need == 0 then return 'already on' end\n"
    "  if not gc_take(S, p, need) then return 'not enough cores' end\n"
    "  for i = 1, #m do if (tonumber(m[i]) or 0) <= 0 then m[i] = 1 end end\n"
    "  return true end\n"
    /* the island end with no player choices (the run tool and the
       device's campaign mode until the M3 screens): the reward's grid power,
       grid power to networkMax and cores in the shop, the cores into the
       primary weapons' upgrades (the cheapest first), the island secured.
       A tool's policy, not the game's rule */
    "function gc_campaign_spend_cores()\n"
    "  local S, n = SquadData, 0\n"
    "  while true do local best, bk, bu = 999, nil, nil\n"
    "    for k = 0, 2 do local p = S['pawn' .. k]\n"
    "      for u = 1, 2 do local m = type(p) == 'table' and p['primary_mod' .. u]\n"
    "        if type(m) == 'table' and #m > 0 then local need = 0\n"
    "          for _, x in ipairs(m) do if (tonumber(x) or 0) <= 0 then need = need + 1 end end\n"
    "          if need > 0 and need <= (S.cores or 0) and need < best then best, bk, bu = need, k, u end end end end\n"
    "    if bk == nil or gc_campaign_upgrade(bk, bu) ~= true then return n end\n"
    "    n = n + 1 end end\n"
    "function gc_campaign_island_end_auto()\n"
    "  local S, G = SquadData, GameData\n"
    "  gc_campaign_claim(3)\n"
    "  local power, cores = 0, 0\n"
    "  while (G.network or 0) < (G.networkMax or 7) and gc_campaign_buy(6) == true do power = power + 1 end\n"
    "  while gc_campaign_buy(5) == true do cores = cores + 1 end\n"
    "  local ups = gc_campaign_spend_cores()\n"
    "  gc_campaign_island_done()\n"
    "  local R = RegionData\n"
    "  for i = 0, 3 do if not R['island' .. i].secured then\n"
    "    gc_campaign_start_island(i)\n"
    "    return i, power, cores, ups end end\n"
    "  return 4, power, cores, ups end\n"
    /* the island map's offers for a screen: the region's name, the mission,
       its objectives (the region's stored ones, else the mission's main
       objective <ID>_Obj and its bonus objectives from the mission's own
       GetBonusObjective), each with its reward kind */
    "function gc_campaign_offer_info(state)\n"
    "  local R, out = RegionData, {}\n"
    "  for i = 0, 7 do local r = R['region' .. i]\n"
    "    if type(r) == 'table' and r.state == state and tostring(r.mission) ~= '' then\n"
    "      local k = tonumber(tostring(r.mission):match('^Mission(%d+)$'))\n"
    "      local m = k and GAME.Missions[k]\n"
    "      local objs = {}\n"
    "      local st = r.objectives\n"
    "      if type(st) == 'table' and (st[0] or st[1]) then\n"
    "        local j = st[0] and 0 or 1\n"
    "        while st[j] do objs[#objs + 1] = { tostring(st[j].text), tostring(st[j].param1 or ''), tonumber(st[j].category) or 0, tonumber(st[j].potential) or 1, tonumber(st[j].value) or 0 }; j = j + 1 end\n"
    "      elseif type(m) == 'table' then\n"
    /* the mission's own list (Mission:GetObjectiveList: the main objectives
       and the bonus list; what GetRewardCount counts) */
    "        local ok, list = pcall(m.GetObjectiveList, m)\n"
    "        for _, o in ipairs(ok and type(list) == 'table' and list or {}) do\n"
    "          local okp, p1 = pcall(function() return o.param1 end)\n"
    "          if not okp or p1 == nil then p1 = '' end\n"
    "          if p1 == '' and o.text == 'Bonus_Simple_Asset' and m.AssetId and m.AssetId ~= '' then p1 = m.AssetId .. '_Name' end\n"
    "          local okw, w = pcall(function() return o.potential end)\n"
    "          objs[#objs + 1] = { tostring(o.text), tostring(p1), tonumber(o.category) or 0, okw and tonumber(w) or 1 } end end\n"
    /* an open region shows no pod: the game gives it at the battle's start (PD) */
    "      if state == 2 and r.gc_pod_got ~= nil then local has = false\n"
    "        for _, o in ipairs(objs) do if o[3] == 3 then has = true end end\n"
    "        if not has then objs[#objs + 1] = { r.gc_pod_secret and 'Secret_Objective' or 'Pod_Objective', '', 3, 1, tonumber(r.gc_pod_got) or 0 } end end\n"
    "      out[#out + 1] = { i, tostring(r.mission), type(m) == 'table' and tostring(m.ID) or '', tostring(r.name or ''), objs } end end\n"
    "  return out end\n"
    /* region names for a new island: the corporation CEO's Region_Names list
       (the game's personalities/missions.csv; an even
       draw, none twice on an island: 1786 island starts) */
    "function gc_campaign_name_regions(corp)\n"
    "  local ceo = ({ Corp_Grass = 'CEO_Grass', Corp_Desert = 'CEO_Sand', Corp_Snow = 'CEO_Snow', Corp_Factory = 'CEO_Acid' })[corp]\n"
    "  local p = ceo and type(rawget(_G, 'Personality')) == 'table' and Personality[ceo]\n"
    "  local list = {}\n"
    "  local raw = type(p) == 'table' and p.Region_Names\n"
    "  if type(raw) == 'table' then raw = raw[1] end\n"
    "  for n in string.gmatch(type(raw) == 'string' and raw or '', '[^,]+') do list[#list + 1] = n:gsub('^%s+', ''):gsub('%s+$', '') end\n"
    "  for i = 0, 7 do local r = RegionData['region' .. i]\n"
    "    if type(r) == 'table' then\n"
    "      if #list > 0 then r.name = table.remove(list, random_int(#list) + 1) else r.name = 'Region ' .. (i + 1) end end end end\n"
    /* the hangar (M3): storage (SquadData.storage_N, N from 3: weapons and
       pilots), equipping a stored weapon into a mech's slot or a stored
       pilot into a mech (the old one goes to the stored one's place). An
       unequipped weapon's powered upgrade slots give their cores back
       (PROVISIONAL: the game's rule for powered slots on a removed weapon is
       not measured); the new weapon's slots start empty */
    "function gc_campaign_storage()\n"
    "  local S, out = SquadData, {}\n"
    "  for i = 3, 40 do local e = S['storage_' .. i]\n"
    "    if type(e) == 'table' then\n"
    "      if type(e.weapon) == 'string' then out[#out + 1] = { i, 'weapon', e.weapon, '', '' }\n"
    "      elseif e.pilot or e.id then out[#out + 1] = { i, 'pilot', tostring(e.id or ''), tostring(e.skill1 or ''), tostring(e.skill2 or '') } end end end\n"
    "  return out end\n"
    /* a mech's reactor (the game's saves: reactor.iNormalPower, the
       installed power not in use). The game's help (TipText_UpgradeReactor)
       and the saves: an installed core stays in its mech; power taken from a
       weapon goes back to that mech's reactor, not to the squad's cores.
       PROVISIONAL: the per-run save check is open */
    "function gc_reactor(p)\n"
    "  local r = p.reactor\n"
    "  if type(r) ~= 'table' then r = {}; p.reactor = r end\n"
    "  r.iNormalPower = tonumber(r.iNormalPower) or 0\n"
    "  r.iBonusPower = tonumber(r.iBonusPower) or 0; r.iUsedBonus = tonumber(r.iUsedBonus) or 0\n"
    "  return r end\n"
    /* the pilot's Reactor skill (3): +1 bonus power in the mech's reactor
       (iBonusPower, iUsedBonus when in use). Measured: the bot's saves,
       1500 files: a level-1 pilot with skill1 3, or level 2 with skill2 3,
       has iBonusPower + iUsedBonus = 1 in 576 of 577 mechs; every other
       pilot 0. Skill 3 is Reactor (Pilot_ReactorShort "+1 Mech Reactor") */
    "function gc_pilot_bonus(pl) if type(pl) ~= 'table' then return 0 end local lv = tonumber(pl.level) or 0\n"
    "  if (lv >= 1 and tonumber(pl.skill1) == 3) or (lv >= 2 and tonumber(pl.skill2) == 3) then return 1 end return 0 end\n"
    /* the bonus leaves with its pilot: free bonus first; in use: the
       mech's free power pays for it (PROVISIONAL: the game's hangar not
       recorded taking a used bonus away) */
    "function gc_bonus_remove(p, n)\n"
    "  local r = gc_reactor(p)\n"
    "  for i = 1, n do if r.iBonusPower > 0 then r.iBonusPower = r.iBonusPower - 1\n"
    "    elseif r.iUsedBonus > 0 then r.iUsedBonus = r.iUsedBonus - 1; if r.iNormalPower > 0 then r.iNormalPower = r.iNormalPower - 1 end end end end\n"
    "local function gc_refund(p, m)\n"
    "  if type(m) ~= 'table' then return end\n"
    "  local r = gc_reactor(p)\n"
    "  for _, x in ipairs(m) do if (tonumber(x) or 0) > 0 then\n"
    "    if r.iUsedBonus > 0 then r.iUsedBonus = r.iUsedBonus - 1; r.iBonusPower = r.iBonusPower + 1 else r.iNormalPower = r.iNormalPower + 1 end end end end\n"
    /* a save of an older build: upgrade slots of a weapon that has none, their power back */
    "function gc_campaign_fix_mods()\n"
    "  local S = rawget(_G, 'SquadData')\n"
    "  for k = 0, 2 do local p = type(S) == 'table' and S['pawn' .. k]\n"
    "    for _, f in ipairs({ 'primary', 'secondary' }) do local t = type(p) == 'table' and type(p[f]) == 'string' and rawget(_G, p[f])\n"
    "      if type(t) == 'table' and t.Upgrades == 0 then gc_refund(p, p[f .. '_mod1']); gc_refund(p, p[f .. '_mod2'])\n"
    "        p[f .. '_mod1'], p[f .. '_mod2'] = {}, {} end end end end\n"
    /* the power for NEED slots: the mech's reactor first, then the squad's
       cores (installed at once: the callers without the install step) */
    "function gc_take(S, p, need)\n"
    "  local r = gc_reactor(p)\n"
    "  if r.iNormalPower + r.iBonusPower + (S.cores or 0) < need then return false end\n"
    "  local a = math.min(r.iNormalPower, need)\n"
    "  r.iNormalPower = r.iNormalPower - a; need = need - a\n"
    "  local b = math.min(r.iBonusPower, need)\n"
    "  r.iBonusPower = r.iBonusPower - b; r.iUsedBonus = r.iUsedBonus + b; S.cores = (S.cores or 0) - (need - b)\n"
    "  return true end\n"
    /* INSTALL: a squad core into mech k's reactor; and back (UNDO) */
    "function gc_campaign_install_core(k)\n"
    "  local S = SquadData\n"
    "  local p = type(S) == 'table' and S['pawn' .. k]\n"
    "  if type(p) ~= 'table' then return 'no mech ' .. k end\n"
    "  if (S.cores or 0) < 1 then return 'not enough cores' end\n"
    "  local r = gc_reactor(p); S.cores = S.cores - 1; r.iNormalPower = r.iNormalPower + 1\n"
    "  return true end\n"
    "function gc_campaign_uninstall_core(k)\n"
    "  local S = SquadData\n"
    "  local p = type(S) == 'table' and S['pawn' .. k]\n"
    "  if type(p) ~= 'table' then return 'no mech ' .. k end\n"
    "  local r = gc_reactor(p)\n"
    "  if r.iNormalPower < 1 then return 'no free power' end\n"
    "  r.iNormalPower = r.iNormalPower - 1; S.cores = (S.cores or 0) + 1\n"
    "  return true end\n"
    "function gc_campaign_equip(k, slot, idx)\n"
    "  local S = SquadData\n"
    "  local p = S['pawn' .. k]\n"
    "  if type(p) ~= 'table' then return 'no mech ' .. k end\n"
    "  local e = idx and idx >= 0 and S['storage_' .. idx] or nil\n"
    "  if idx and idx >= 0 and type(e) ~= 'table' then return 'no stored item ' .. idx end\n"
    "  if slot == 2 then\n"
    "    if e and not (e.pilot or e.id) then return 'not a pilot' end\n"
    "    local old = p.pilot\n"
    /* "Normal Pilots cannot be equipped" (Pilot_Survive_Death_Text) */
    "    if type(old) == 'table' and gc_vek_pilot(old.id) then return 'a Vek takes no other pilot' end\n"
    "    if type(old) == 'table' then gc_refund(p, old.power) end\n"
    /* an imported save's max_health 1 is Zoltan's: the mech's own health again */
    "    if type(old) == 'table' and old.id == 'Pilot_Zoltan' and tonumber(p.max_health) == 1 then local d = rawget(_G, p.type)\n"
    "      p.max_health = (type(d) == 'table' and tonumber(d.Health) or 1) + ((type(p.healthPower) == 'table' and (tonumber(p.healthPower[1]) or 0) > 0) and 2 or 0)\n"
    "      if gc_pilot_has(old, 0) then p.max_health = p.max_health + 2 end end\n"
    /* the mech's max health without the old pilot's Health skill, with the new one's */
    "    local function hb(pl) return (gc_pilot_has(pl, 0) and 2 or 0) + (gc_pilot_has(pl, 8) and 2 or 0) end\n"
    /* no pilot: the A.I. Unit takes the seat; the A.I. Unit itself never
       goes to storage (tester 2026-12-03: "you can unequip the AI pilot";
       the bot's saves: no Pilot_Artificial in any storage slot) */
    "    p.pilot = e and { id = e.id, level = tonumber(e.level) or 0, exp = tonumber(e.exp) or 0, skill1 = e.skill1, skill2 = e.skill2 } or { id = 'Pilot_Artificial', level = 0, exp = 0 }\n"
    "    if type(old) == 'table' and old.id == 'Pilot_Artificial' then old = nil end\n"
    "    if tonumber(p.max_health) then p.max_health = p.max_health - hb(old) + hb(p.pilot) end\n"
    "    gc_bonus_remove(p, gc_pilot_bonus(old)); local r = gc_reactor(p); r.iBonusPower = r.iBonusPower + gc_pilot_bonus(p.pilot)\n"
    "    if e then S['storage_' .. idx] = nil end\n"
    "    if type(old) == 'table' and old.id then local t = { pilot = true, id = old.id, level = old.level, exp = old.exp, skill1 = old.skill1, skill2 = old.skill2 }\n"
    "      if e then S['storage_' .. idx] = t else local i = 3 while S['storage_' .. i] ~= nil do i = i + 1 end S['storage_' .. i] = t end end\n"
    "    return true end\n"
    "  if e and type(e.weapon) ~= 'string' then return 'not a weapon' end\n"
    "  local f = slot == 0 and 'primary' or 'secondary'\n"
    "  local old = p[f]\n"
    "  gc_refund(p, p[f .. '_mod1']); gc_refund(p, p[f .. '_mod2']); gc_refund(p, p[f .. '_power'])\n"
    "  p[f] = e and e.weapon or nil\n"
    "  local m1, m2 = gc_new_mods(p[f])\n"
    "  p[f .. '_mod1'], p[f .. '_mod2'] = m1, m2\n"
    "  p[f .. '_power'] = gc_new_power(p[f], false, p.type)\n"
    "  p[f .. '_power_class'] = gc_class_penalty(p[f], p.type)\n"
    "  if e then S['storage_' .. idx] = nil end\n"
    "  if type(old) == 'string' and old ~= '' then\n"
    "    if e then S['storage_' .. idx] = { weapon = old } else local i = 3 while S['storage_' .. i] ~= nil do i = i + 1 end S['storage_' .. i] = { weapon = old } end end\n"
    "  return true end\n"
    /* DONATE: a stored item (idx >= 0), else mech k's
       equipped weapon (slot 0, 1) or pilot (slot 2), for reputation
       (SquadData.money). The value is 1 a item (the game's shop picture
       act_73706: every weapon and the pilot show 1 star; the tester's play,
       2026-12-02: every donated weapon or pilot gives 1). An equipped item leaves its mech (as Equip with
       nothing: its powered slots back to the mech's reactor) */
    /* the pilot skill Popular Hero (6): 4 */
    "function gc_donate_value(k, slot, idx)\n"
    "  local S, pl = SquadData, nil\n"
    "  if idx and idx >= 0 then pl = S['storage_' .. idx] elseif slot == 2 then pl = (S['pawn' .. k] or {}).pilot end\n"
    "  return type(pl) == 'table' and pl.id and gc_pilot_has(pl, 6) and 4 or 1 end\n"
    "function gc_campaign_donate(k, slot, idx)\n"
    "  local S = SquadData\n"
    "  local pay = gc_donate_value(k, slot, idx)\n"
    "  if idx and idx >= 0 then\n"
    "    if type(S['storage_' .. idx]) ~= 'table' then return 'no stored item ' .. idx end\n"
    "    S['storage_' .. idx] = nil\n"
    "  else\n"
    "    local before = {}\n"
    "    for i = 3, 60 do before[i] = S['storage_' .. i] ~= nil end\n"
    "    local r = gc_campaign_equip(k, slot, -1)\n"
    "    if r ~= true then return r end\n"
    "    local found = false\n"
    "    for i = 3, 60 do if S['storage_' .. i] ~= nil and not before[i] then S['storage_' .. i] = nil; found = true end end\n"
    "    if not found then return 'nothing equipped' end\n"
    "  end\n"
    "  S.money = (tonumber(S.money) or 0) + pay\n"
    "  return true end\n"
    /* upgrade u (1 A, 2 B) of mech k's weapon in slot 0 (primary) or 1 */
    /* slot 3: the pilot's ability (pilot.power) */
    /* slot 2: the mech's own reactor upgrades, as the saves' healthPower and
       movePower (one slot each, a core each: the bot's save pairs, move +1
       for 1 core 43 times, health 11; on (> 0): +2 max health in every
       saved mech (TankMech 3 to 5, ArtiMech 2 to 4); move +1 PROVISIONAL
       (logs 0601 to 0712: a Reactor skill pilot moved +1)) */
    "function gc_campaign_upgrade_slot(k, slot, u)\n"
    "  local S = SquadData\n"
    "  local p = type(S) == 'table' and S['pawn' .. k]\n"
    "  if type(p) ~= 'table' then return 'no mech ' .. k end\n"
    "  if slot == 2 then local f = u == 1 and 'healthPower' or 'movePower'\n"
    "    if type(p[f]) == 'table' and (tonumber(p[f][1]) or 0) > 0 then return 'already on' end\n"
    "    if not gc_take(S, p, 1) then return 'not enough cores' end\n"
    "    p[f] = { 1 }\n"
    "    if u == 1 then p.max_health = (tonumber(p.max_health) or 0) + 2 end\n"
    "    return true end\n"
    "  local m, f\n"
    "  if slot == 3 then m = gc_pilot_power(p.pilot) else\n"
    "  f = slot == 0 and 'primary' or 'secondary'\n"
    "  if u ~= 0 and not gc_powered(p[f .. '_power']) then return 'power the weapon first' end\n"
    "  m = u == 0 and p[f .. '_power'] or p[f .. '_mod' .. u] end\n"
    "  if type(m) ~= 'table' or #m == 0 then return u == 0 and 'needs no power' or 'no such upgrade' end\n"
    "  local need = 0\n"
    "  for _, x in ipairs(m) do if (tonumber(x) or 0) <= 0 then need = need + 1 end end\n"
    "  if need == 0 then return 'already on' end\n"
    "  if not gc_take(S, p, need) then return 'not enough cores' end\n"
    "  for i = 1, #m do if (tonumber(m[i]) or 0) <= 0 then m[i] = 1 end end\n"
    "  return true end\n"
    /* take the cores back from a powered slot (tester 2026-11-26: "it's
       important to be able to reassign cores"): u 0 the weapon's own power
       (its upgrades too: they need it), 1 or 2 an upgrade; slot 2 the
       mech's Health (u 1, max health -2) or Move (u 2). PROVISIONAL: the
       game's hangar is not recorded removing cores */
    "local function gc_unpower(p, m)\n"
    "  if type(m) ~= 'table' then return 0 end\n"
    "  local n = 0\n"
    "  for i = 1, #m do if (tonumber(m[i]) or 0) > 0 then m[i] = 0; n = n + 1 end end\n"
    "  local r = gc_reactor(p)\n"
    "  for i = 1, n do if r.iUsedBonus > 0 then r.iUsedBonus = r.iUsedBonus - 1; r.iBonusPower = r.iBonusPower + 1 else r.iNormalPower = r.iNormalPower + 1 end end\n"
    "  return n end\n"
    "function gc_campaign_unpower_slot(k, slot, u)\n"
    "  local S = SquadData\n"
    "  local p = type(S) == 'table' and S['pawn' .. k]\n"
    "  if type(p) ~= 'table' then return 'no mech ' .. k end\n"
    "  if slot == 2 then local f = u == 1 and 'healthPower' or 'movePower'\n"
    "    if gc_unpower(p, p[f]) == 0 then return 'not on' end\n"
    "    if u == 1 then p.max_health = (tonumber(p.max_health) or 2) - 2 end\n"
    "    return true end\n"
    "  if slot == 3 then return gc_unpower(p, gc_pilot_power(p.pilot)) > 0 or 'not on' end\n"
    "  local f = slot == 0 and 'primary' or 'secondary'\n"
    "  local n = 0\n"
    "  if u == 0 then n = gc_unpower(p, p[f .. '_power']) + gc_unpower(p, p[f .. '_mod1']) + gc_unpower(p, p[f .. '_mod2'])\n"
    "  else n = gc_unpower(p, p[f .. '_mod' .. u]) end\n"
    "  if n == 0 then return 'not on' end\n"
    "  return true end\n"
    /* a pilot's XP (mech k): +XP, then the level-ups (measured, logs 0601
       to 0712 economy events: level 1 at 25, level 2 at 50, the XP over the
       threshold kept, 50 at most at level 2). The XP given (the viewer): 2
       per kill of the pilot's mech and 1 per mission (PROVISIONAL fit on the
       bot's battle saves: squad gain = 1.73 x kills + 3.88). A level whose
       skill is Health (0) adds 2 max health at once (rule T11) */
    "function gc_campaign_pilot_xp(k, xp)\n"
    "  local p = SquadData['pawn' .. k]\n"
    "  local pl = type(p) == 'table' and p.pilot\n"
    /* the A.I. Unit gains none (the bot's saves: 196 Pilot_Artificial
       entries, all exp 0 and level 0; tester 2026-12-03) */
    "  if type(pl) ~= 'table' or (xp or 0) <= 0 or pl.id == 'Pilot_Artificial' then return '' end\n"
    "  pl.level = tonumber(pl.level) or 0; pl.exp = (tonumber(pl.exp) or 0) + xp\n"
    "  local note = ''\n"
    "  while true do\n"
    "    local need = pl.level == 0 and 25 or pl.level == 1 and 50 or nil\n"
    "    if not need or pl.exp < need then break end\n"
    "    pl.exp = pl.exp - need; pl.level = pl.level + 1\n"
    "    local sk = tonumber(pl.level == 1 and pl.skill1 or pl.skill2)\n"
    "    if (sk == 0 or sk == 8) and tonumber(p.max_health) then p.max_health = p.max_health + 2 end\n"
    "    if sk == 3 then local r = gc_reactor(p); r.iBonusPower = r.iBonusPower + 1 end\n"
    "    note = tostring(pl.id) .. ' reached level ' .. pl.level end\n"
    "  if pl.level >= 2 and pl.exp > 50 then pl.exp = 50 end\n"
    "  return note end\n"
    /* the Time Traveler: the pilot kept at the last timeline's end starts
       with its level, experience and skills (the game's Gameover_Instructions
       "Select one pilot to continue the fight in your next timeline"); the
       skills' effects as at a promotion */
    "function gc_campaign_traveler(id, level, exp, s1, s2, name)\n"
    "  for k = 0, 2 do local p = SquadData['pawn' .. k]\n"
    "    local pl = type(p) == 'table' and p.pilot\n"
    "    if type(pl) == 'table' and pl.id == id then\n"
    "      pl.level = level; pl.exp = exp; pl.skill1 = s1; pl.skill2 = s2\n"
    "      if name ~= '' then pl.name = name end\n"
    "      for j = 1, level do local sk = j == 1 and s1 or s2\n"
    "        if (sk == 0 or sk == 8) and tonumber(p.max_health) then p.max_health = p.max_health + 2 end\n"
    "        if sk == 3 then local r = gc_reactor(p); r.iBonusPower = r.iBonusPower + 1 end end\n"
    "      return true end end\n"
    "  return false end\n"
    "function gc_campaign_new_game_ok(seed, squad) gc_campaign_new_game(seed, squad) return true end\n"
    /* the base game's squads for the choice screen: { index, name id, type1, type2, type3 } */
    "function gc_campaign_squads()\n"
    "  local out = {}\n"
    "  for i = 0, 15 do local ok, sq = pcall(getStartingSquad, i)\n" /* 8, 9: Random and Custom Squad, no entry */
    "    if ok and type(sq) == 'table' and type(sq[3]) == 'string' then out[#out + 1] = { i, tostring(sq[1]), sq[3], sq[6], sq[9] } end end\n"
    "  return out end\n"
    /* the battle's pod at its end: taken (1): the first of the island's
       podRewards is paid (cores, a weapon or a pilot to storage); destroyed
       (0): it is lost. The region's pod is gone either way */
    /* fn with the campaign's stand-in Game when no battle's Game exists
       (IsMechClass: a squad mech's type has that Class; PROVISIONAL as the
       island start's) */
    /* the pilots in the squad and in storage leave GAME.PilotDeck before a
       draw (the bot's saves: 1281 of 1281 squad pilots not in the deck;
       tester 2026-12-09: a Perfect Island reward offered a pilot in use) */
    "function gc_prune_pilot_deck()\n"
    "  local G, S = rawget(_G, 'GAME'), rawget(_G, 'SquadData') or {}\n"
    "  if type(G) ~= 'table' or type(G.PilotDeck) ~= 'table' then return end\n"
    "  local used = {}\n"
    "  for k = 0, 2 do local p = type(S['pawn' .. k]) == 'table' and S['pawn' .. k].pilot\n"
    "    if type(p) == 'table' and type(p.id) == 'string' then used[p.id] = true end end\n"
    "  for k, v in pairs(S) do if type(k) == 'string' and k:match('^storage_') and type(v) == 'table' and v.pilot and type(v.id) == 'string' then used[v.id] = true end end\n"
    "  for i = #G.PilotDeck, 1, -1 do if used[G.PilotDeck[i]] then table.remove(G.PilotDeck, i) end end end\n"
    "function gc_with_game(fn)\n"
    "  local had = rawget(_G, 'Game')\n"
    "  if had == nil then local S, R = SquadData or {}, RegionData or {}\n"
    "    Game = { GetSector = function(self) return (tonumber(R.sector) or 0) + 1 end, IsMechClass = function(self, c)\n"
    "      for k = 0, 2 do local p = S['pawn' .. k]\n"
    "        local t = type(p) == 'table' and rawget(_G, tostring(p.type))\n"
    "        if type(t) == 'table' and t.Class == c then return true end end\n"
    "      return false end } end\n"
    "  local ok, r = pcall(fn)\n"
    "  Game = had\n"
    "  return ok, r end\n"
    /* SO: the next pod may be a Strange Object: after the first island, once
       a game (the bot's saves: 0 of 812 on the first island; 0 repeats) */
    "function gc_campaign_secret_due()\n"
    /* a mission with BlockSecret (Mission_Crack, Mission_Cataclysm) has none */
    "  local m = rawget(_G, 'gc_live_mission')\n"
    "  if type(m) == 'table' and m.BlockSecret then return false end\n"
    "  return (tonumber(RegionData.sector) or 0) >= 1 and GameData.gc_secret ~= true end\n"
    /* secret: GcState.secret at the battle's end (0: a time pod). The object
       used up the region's pod; its strange pod holds one of the three alien
       pilots (even odds: 50, 44, 42 in 136 saves) and a core */
    "function gc_campaign_pod_end(region, taken, secret)\n"
    "  local R, S, G = RegionData, SquadData, GameData\n"
    "  local r = R['region' .. region]\n"
    "  if type(r) == 'table' then r.gc_pod = nil; r.gc_pod_got = taken == 1 and 1 or 0 end\n"
    "  local list = type(R.podRewards) == 'table' and R.podRewards or {}\n"
    "  local item = table.remove(list, 1)\n"
    "  if (secret or 0) > 0 then GameData.gc_secret = true\n"
    "    if secret ~= 3 then if type(r) == 'table' then r.gc_pod_got = nil end return '' end\n"
    "    if type(r) == 'table' then r.gc_pod_secret = true end\n"
    "    local al = { 'Pilot_Zoltan', 'Pilot_Mantis', 'Pilot_Rock' }\n"
    "    if taken == 1 then item = CreateEffect({ pilot = al[random_int(3) + 1], cores = 1 }) end end\n"
    "  if taken ~= 1 or item == nil then return '' end\n"
    "  local okc, c = pcall(function() return item.cores end)\n"
    "  local okw, w = pcall(function() return item.weapon end)\n"
    "  local okp, p = pcall(function() return item.pilot end)\n"
    /* every part of the pod (the pod deck: cores, and a 'random' pilot or
       weapon drawn with the game's getPilotDrop / getWeaponDrop(true)) */
    "  local note = {}\n"
    "  if okc and tonumber(c) and c > 0 then S.cores = (S.cores or 0) + c; note[#note + 1] = 'reactor core +' .. c end\n"
    "  if okw and type(w) == 'string' and w ~= '' then\n"
    /* getWeaponDrop asks Game:IsMechClass: no Game on the campaign's
       screens (2026-12-09: every weapon pod paid only its core) */
    "    if w == 'random' then local okd, d = gc_with_game(function() return getWeaponDrop(true) end); w = okd and d or nil end\n"
    "    if w then gc_store_slot_pub(S, w, 'weapon'); note[#note + 1] = 'weapon ' .. w end end\n"
    "  if okp and type(p) == 'string' and p ~= '' then\n"
    "    if p == 'random' then pcall(gc_prune_pilot_deck); local okd, d = pcall(getPilotDrop); p = okd and d or nil end\n"
    "    if p then local k = gc_store_slot_pub(S, p, 'id'); local e = S['storage_' .. k]\n"
    "      e.pilot = true; e.level = 0; e.exp = 0; local a, b = gc_roll_skills(p)\n"
    "      e.skill1 = a; e.skill2 = b; note[#note + 1] = 'pilot ' .. p end end\n"
    "  if #note == 0 then S.cores = (S.cores or 0) + 1; note[1] = 'reactor core +1' end\n"
    "  return table.concat(note, ', ') end\n"
    "function gc_campaign_has_pod(region)\n"
    "  local R, done = RegionData, -1\n" /* the HQ */
    "  local r = R['region' .. region]\n"
    "  if type(r) ~= 'table' or r.gc_boss then return false end\n"
    "  for i = 0, 7 do local v = R['region' .. i] if i ~= region and type(v) == 'table' and v.state == 2 then done = done + 1 end end\n"
    "  if type(R.gc_pod_at) ~= 'table' then gc_pod_plan(done) end\n" /* an island of an older save */
    "  r.gc_pod = R.gc_pod_at[done + 1] == 1\n"
    "  return r.gc_pod end\n"
    "function gc_campaign_missions()\n"
    "  local out = {}\n"
    "  for k = 1, 8 do local m = GAME.Missions[k]\n"
    "    out[#out + 1] = type(m) == 'table' and type(m.ID) == 'string' and m.ID or '' end\n"
    "  return out end\n";

static int prepare(lua_State *L, char *err, size_t cap)
{
    if (luaL_loadbuffer(L, CAMPAIGN_LUA, sizeof CAMPAIGN_LUA - 1, "=gs_campaign") != 0 || lua_pcall(L, 0, 0, 0) != 0) {
        if (cap)
            snprintf(err, cap, "%s", lua_tostring(L, -1) ? lua_tostring(L, -1) : "?");
        lua_pop(L, 1);
        return -1;
    }
    return 0;
}

/* The script's generator (random_int: the islands' missions, the shop, the
   rewards) across the program's runs (tester 2026-12-03: "every new game
   start it is the same volatile Vek scenario"; "the randomization is not
   working for the shop"): a new game seeds it from its seed; the save keeps
   its state in GameData.gc_rng (four numbers); a load puts it back (an
   older save: seeded from GameData.seed). Before this each run started it
   at 0, so every new game drew the same numbers. */
static void rng_from_save(GsScript *gs)
{
    lua_State *L = gs_lua(gs);
    GcRng *r = gs_rng(L);
    lua_getglobal(L, "GameData");
    if (!lua_istable(L, -1)) {
        lua_pop(L, 1);
        return;
    }
    lua_getfield(L, -1, "gc_rng");
    int ok = lua_istable(L, -1);
    if (ok)
        for (int i = 0; i < 4; i++) {
            lua_rawgeti(L, -1, i + 1);
            ok &= lua_isnumber(L, -1);
            if (ok)
                r->s[i] = (uint32_t)lua_tonumber(L, -1);
            lua_pop(L, 1);
        }
    lua_pop(L, 1);
    if (!ok || (r->s[0] | r->s[1] | r->s[2] | r->s[3]) == 0) {
        lua_getfield(L, -1, "seed");
        gc_rng_seed(r, (uint32_t)(lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 1) * 2654435761u + 7u);
        lua_pop(L, 1);
    }
    lua_pop(L, 1);
}

static void rng_to_save(GsScript *gs)
{
    lua_State *L = gs_lua(gs);
    const GcRng *r = gs_rng(L);
    lua_getglobal(L, "GameData");
    if (!lua_istable(L, -1)) {
        lua_pop(L, 1);
        return;
    }
    lua_newtable(L);
    for (int i = 0; i < 4; i++) {
        lua_pushnumber(L, (lua_Number)r->s[i]);
        lua_rawseti(L, -2, i + 1);
    }
    lua_setfield(L, -2, "gc_rng");
    lua_pop(L, 1);
}

int gs_campaign_load(GsScript *gs, const char *text, size_t len, char *err, size_t cap)
{
    lua_State *L = gs_lua(gs);
    gs_budget_reset(gs);
    if (prepare(L, err, cap) != 0)
        return -1;
    if (luaL_loadbuffer(L, text, len, "=campaign save") != 0 || lua_pcall(L, 0, 0, 0) != 0) {
        snprintf(err, cap, "%s", lua_tostring(L, -1) ? lua_tostring(L, -1) : "?");
        lua_pop(L, 1);
        return -1;
    }
    /* as the game after its load: GAME becomes a GameObject and the missions
       get their classes back (game.lua LoadGame; not in the test scripts) */
    lua_getglobal(L, "gc_campaign_after_load");
    if (lua_pcall(L, 0, 0, 0) != 0) {
        snprintf(err, cap, "LoadGame: %s", lua_tostring(L, -1) ? lua_tostring(L, -1) : "?");
        lua_pop(L, 1);
        return -1;
    }
    /* GetDifficulty from the save's GameData.difficulty (a save without it
       keeps the current value) */
    lua_getglobal(L, "GameData");
    if (lua_istable(L, -1)) {
        lua_getfield(L, -1, "difficulty");
        if (lua_isnumber(L, -1))
            gs_set_difficulty(gs, (int)lua_tointeger(L, -1));
        lua_pop(L, 1);
        /* the Advanced Content switches; a save without them: off */
        int content = 0;
        for (int i = 0; i < 4; i++) {
            lua_getfield(L, -1, CONTENT_KEYS[i]);
            if (lua_isnumber(L, -1) && lua_tointeger(L, -1) != 0)
                content |= 1 << i;
            lua_pop(L, 1);
        }
        gs_set_content(gs, content);
    }
    lua_pop(L, 1);
    for (int i = 0; i < (int)(sizeof GLOBALS / sizeof GLOBALS[0]); i++) {
        lua_getglobal(L, GLOBALS[i]);
        int ok = lua_istable(L, -1);
        lua_pop(L, 1);
        if (!ok) {
            snprintf(err, cap, "the save sets no table %s", GLOBALS[i]);
            return -1;
        }
    }
    rng_from_save(gs);
    return 0;
}

long gs_campaign_save(GsScript *gs, char *buf, size_t cap, int *lossy, char *first, size_t fcap)
{
    char err[160];
    if (prepare(gs_lua(gs), err, sizeof err) != 0)
        return -1;
    rng_to_save(gs);
    return gs_lua_save_list(gs, GLOBALS, (int)(sizeof GLOBALS / sizeof GLOBALS[0]), buf, cap, lossy, first, fcap);
}

int gs_campaign_offers(GsScript *gs, GsOffer *out, int max)
{
    lua_State *L = gs_lua(gs);
    char err[160];
    if (prepare(L, err, sizeof err) != 0)
        return -1;
    gs_budget_reset(gs);
    lua_getglobal(L, "gc_campaign_offers");
    if (lua_pcall(L, 0, 1, 0) != 0 || !lua_istable(L, -1)) {
        lua_pop(L, 1);
        return -1;
    }
    int n = (int)lua_objlen(L, -1), k = 0;
    for (int i = 1; i <= n && k < max; i++) {
        lua_rawgeti(L, -1, i);
        GsOffer *o = &out[k++];
        memset(o, 0, sizeof *o);
        lua_rawgeti(L, -1, 1);
        o->region = (int)lua_tointeger(L, -1);
        lua_rawgeti(L, -2, 2);
        snprintf(o->key, sizeof o->key, "%s", lua_tostring(L, -1) ? lua_tostring(L, -1) : "");
        lua_rawgeti(L, -3, 3);
        snprintf(o->mission, sizeof o->mission, "%s", lua_tostring(L, -1) ? lua_tostring(L, -1) : "");
        lua_rawgeti(L, -4, 4);
        o->objectives = (int)lua_tointeger(L, -1);
        lua_pop(L, 5);
    }
    lua_pop(L, 1);
    return k;
}

int gs_campaign_new_island(GsScript *gs, char *err, size_t cap)
{
    lua_State *L = gs_lua(gs);
    if (prepare(L, err, cap) != 0)
        return -1;
    gs_budget_reset(gs);
    lua_getglobal(L, "gc_campaign_new_island");
    if (lua_pcall(L, 0, 0, 0) != 0) {
        snprintf(err, cap, "%s", lua_tostring(L, -1) ? lua_tostring(L, -1) : "?");
        lua_pop(L, 1);
        return -1;
    }
    return 0;
}

int gs_campaign_missions(GsScript *gs, char (*ids)[48], int max)
{
    lua_State *L = gs_lua(gs);
    char err[160];
    if (prepare(L, err, sizeof err) != 0)
        return -1;
    gs_budget_reset(gs);
    lua_getglobal(L, "gc_campaign_missions");
    if (lua_pcall(L, 0, 1, 0) != 0 || !lua_istable(L, -1)) {
        lua_pop(L, 1);
        return -1;
    }
    int n = (int)lua_objlen(L, -1), k = 0;
    for (int i = 1; i <= n && k < max; i++, k++) {
        lua_rawgeti(L, -1, i);
        snprintf(ids[k], 48, "%s", lua_tostring(L, -1) ? lua_tostring(L, -1) : "");
        lua_pop(L, 1);
    }
    lua_pop(L, 1);
    return k;
}

int gs_campaign_pay(GsScript *gs, int region, const int *earned, int n, char *err, size_t cap)
{
    lua_State *L = gs_lua(gs);
    if (prepare(L, err, cap) != 0)
        return -1;
    gs_budget_reset(gs);
    lua_getglobal(L, "gc_campaign_pay");
    lua_pushinteger(L, region);
    lua_createtable(L, n, 0);
    for (int i = 0; i < n; i++) {
        lua_pushinteger(L, earned[i]);
        lua_rawseti(L, -2, i + 1);
    }
    if (lua_pcall(L, 2, 0, 0) != 0) {
        snprintf(err, cap, "%s", lua_tostring(L, -1) ? lua_tostring(L, -1) : "?");
        lua_pop(L, 1);
        return -1;
    }
    return 0;
}

int gs_campaign_pay_goals(GsScript *gs, int region, const GsGoal *goals, int n, int power, int *unmatched, char *err,
                          size_t cap)
{
    lua_State *L = gs_lua(gs);
    if (prepare(L, err, cap) != 0)
        return -1;
    gs_budget_reset(gs);
    /* the grid power the battle ended with is the campaign's (the pay adds to it) */
    lua_getglobal(L, "GameData");
    if (lua_istable(L, -1)) {
        lua_pushinteger(L, power);
        lua_setfield(L, -2, "network");
    }
    lua_pop(L, 1);
    lua_getglobal(L, "gc_campaign_pay_goals");
    lua_pushinteger(L, region);
    lua_createtable(L, n, 0);
    for (int i = 0; i < n; i++) {
        lua_createtable(L, 4, 0);
        lua_pushstring(L, goals[i].text);
        lua_rawseti(L, -2, 1);
        lua_pushinteger(L, goals[i].rep);
        lua_rawseti(L, -2, 2);
        lua_pushinteger(L, goals[i].potential);
        lua_rawseti(L, -2, 3);
        lua_pushinteger(L, goals[i].category);
        lua_rawseti(L, -2, 4);
        lua_rawseti(L, -2, i + 1);
    }
    if (lua_pcall(L, 2, 2, 0) != 0) {
        snprintf(err, cap, "%s", lua_tostring(L, -1) ? lua_tostring(L, -1) : "?");
        lua_pop(L, 1);
        return -1;
    }
    if (unmatched)
        *unmatched = (int)lua_tointeger(L, -1);
    int earned[16], ne = 0, m = (int)lua_objlen(L, -2);
    for (int i = 1; i <= m && ne < 16; i++) {
        lua_rawgeti(L, -2, i);
        earned[ne++] = (int)lua_tointeger(L, -1);
        lua_pop(L, 1);
    }
    lua_pop(L, 2);
    return gs_campaign_pay(gs, region, earned, ne, err, cap);
}

int gs_campaign_next(GsScript *gs, int done_region, char *err, size_t cap)
{
    lua_State *L = gs_lua(gs);
    if (prepare(L, err, cap) != 0)
        return -1;
    gs_budget_reset(gs);
    lua_getglobal(L, "gc_campaign_next");
    lua_pushinteger(L, done_region);
    if (lua_pcall(L, 1, 1, 0) != 0) {
        snprintf(err, cap, "%s", lua_tostring(L, -1) ? lua_tostring(L, -1) : "?");
        lua_pop(L, 1);
        return -1;
    }
    int r = lua_isnumber(L, -1) ? (int)lua_tointeger(L, -1)
            : lua_tostring(L, -1) && strcmp(lua_tostring(L, -1), "boss") == 0 ? GS_CAMPAIGN_BOSS
                                                                             : GS_CAMPAIGN_ISLAND_DONE;
    lua_pop(L, 1);
    return r;
}

/* gc_campaign_buy / gc_campaign_claim: 0, or -1 with the reason in err */
static int shop_call(GsScript *gs, const char *fn, int k, char *err, size_t cap)
{
    lua_State *L = gs_lua(gs);
    if (prepare(L, err, cap) != 0)
        return -1;
    gs_budget_reset(gs);
    lua_getglobal(L, fn);
    lua_pushinteger(L, k);
    if (lua_pcall(L, 1, 1, 0) != 0) {
        snprintf(err, cap, "%s", lua_tostring(L, -1) ? lua_tostring(L, -1) : "?");
        lua_pop(L, 1);
        return -1;
    }
    int ok = lua_toboolean(L, -1) && lua_type(L, -1) == LUA_TBOOLEAN;
    if (!ok)
        snprintf(err, cap, "%s", lua_tostring(L, -1) ? lua_tostring(L, -1) : "?");
    lua_pop(L, 1);
    return ok ? 0 : -1;
}

int gs_campaign_buy(GsScript *gs, int item, char *err, size_t cap) { return shop_call(gs, "gc_campaign_buy", item, err, cap); }

int gs_campaign_claim(GsScript *gs, int choice, char *err, size_t cap)
{
    return shop_call(gs, "gc_campaign_claim", choice, err, cap);
}

static int call_lua(GsScript *gs, const char *fn, int arg, int has_arg, char *err, size_t cap)
{
    lua_State *L = gs_lua(gs);
    if (prepare(L, err, cap) != 0)
        return -1;
    gs_budget_reset(gs);
    lua_getglobal(L, fn);
    if (has_arg)
        lua_pushinteger(L, arg);
    if (lua_pcall(L, has_arg, 0, 0) != 0) {
        snprintf(err, cap, "%s", lua_tostring(L, -1) ? lua_tostring(L, -1) : "?");
        lua_pop(L, 1);
        return -1;
    }
    return 0;
}

int gs_campaign_island_done(GsScript *gs, char *err, size_t cap) { return call_lua(gs, "gc_campaign_island_done", 0, 0, err, cap); }

int gs_campaign_start_island(GsScript *gs, int island, char *err, size_t cap)
{
    return call_lua(gs, "gc_campaign_start_island", island, 1, err, cap);
}

static int call_ok(GsScript *gs, const char *fn, int a, int b, int c, int nargs, char *err, size_t cap);

int gs_campaign_new_game_squad(GsScript *gs, int seed, int squad, char *err, size_t cap)
{
    static GcState st;
    gc_state_init(&st, 8, 8, 5);
    gs_set_state(gs, &st);
    gc_rng_seed(gs_rng(gs_lua(gs)), (uint32_t)seed * 2654435761u + 7u); /* this game's draws */
    return content_to_save(gs, call_ok(gs, "gc_campaign_new_game_ok", seed, squad, 0, 2, err, cap));
}

int gs_campaign_new_game(GsScript *gs, int seed, char *err, size_t cap)
{
    /* the game's startNewGame asks Game (Game:IsIslandUnlocked): Game exists
       while a state is set, as in the fresh start */
    static GcState st;
    gc_state_init(&st, 8, 8, 5);
    gs_set_state(gs, &st);
    gc_rng_seed(gs_rng(gs_lua(gs)), (uint32_t)seed * 2654435761u + 7u); /* this game's draws */
    return content_to_save(gs, call_lua(gs, "gc_campaign_new_game", seed, 1, err, cap));
}

int gs_campaign_squad(GsScript *gs, GsSquadMech *out, int max)
{
    lua_State *L = gs_lua(gs);
    char err[160];
    if (prepare(L, err, sizeof err) != 0)
        return -1;
    gs_budget_reset(gs);
    lua_getglobal(L, "gc_campaign_squad");
    if (lua_pcall(L, 0, 1, 0) != 0 || !lua_istable(L, -1)) {
        lua_pop(L, 1);
        return -1;
    }
    int n = (int)lua_objlen(L, -1), k = 0;
    for (int i = 1; i <= n && k < max; i++, k++) {
        lua_rawgeti(L, -1, i);
        for (int f = 0; f < 3; f++) {
            lua_rawgeti(L, -1, f + 1);
            char *dst = f == 0 ? out[k].type : out[k].weapon[f - 1];
            snprintf(dst, 48, "%s", lua_tostring(L, -1) ? lua_tostring(L, -1) : "-");
            lua_pop(L, 1);
        }
        lua_rawgeti(L, -1, 4);
        out[k].max_health = (int)lua_tointeger(L, -1);
        lua_rawgeti(L, -2, 5);
        out[k].move_bonus = (int)lua_tointeger(L, -1);
        lua_pop(L, 2);
        lua_pop(L, 1);
    }
    lua_pop(L, 1);
    return k;
}

int gs_campaign_powered(const GsSquadMech *m, int n, const char **out, int max)
{
    int k = 0;
    for (int i = 0; i < n; i++)
        for (int s = 0; s < 2; s++) {
            const char *w = m[i].weapon[s];
            if (w[0] && w[0] != '~' && strcmp(w, "-") != 0 && k < max) /* '~': not powered */
                out[k++] = w;
        }
    return k;
}

int gs_campaign_upgrade(GsScript *gs, int mech, int which, char *err, size_t cap)
{
    lua_State *L = gs_lua(gs);
    if (prepare(L, err, cap) != 0)
        return -1;
    gs_budget_reset(gs);
    lua_getglobal(L, "gc_campaign_upgrade");
    lua_pushinteger(L, mech);
    lua_pushinteger(L, which);
    if (lua_pcall(L, 2, 1, 0) != 0) {
        snprintf(err, cap, "%s", lua_tostring(L, -1) ? lua_tostring(L, -1) : "?");
        lua_pop(L, 1);
        return -1;
    }
    int ok = lua_type(L, -1) == LUA_TBOOLEAN && lua_toboolean(L, -1);
    if (!ok)
        snprintf(err, cap, "%s", lua_tostring(L, -1) ? lua_tostring(L, -1) : "?");
    lua_pop(L, 1);
    return ok ? 0 : -1;
}

int gs_campaign_island_end_auto(GsScript *gs, char *note, size_t ncap, char *err, size_t cap)
{
    lua_State *L = gs_lua(gs);
    if (prepare(L, err, cap) != 0)
        return -1;
    gs_budget_reset(gs);
    static GcState st;
    gc_state_init(&st, 8, 8, 5);
    gs_set_state(gs, &st); /* the next island's drops ask Game (gs_campaign_new_game) */
    lua_getglobal(L, "gc_campaign_island_end_auto");
    if (lua_pcall(L, 0, 4, 0) != 0) {
        snprintf(err, cap, "%s", lua_tostring(L, -1) ? lua_tostring(L, -1) : "?");
        lua_pop(L, 1);
        return -1;
    }
    int next = (int)lua_tointeger(L, -4);
    if (note && ncap)
        snprintf(note, ncap, "reward grid power, %d grid power and %d cores bought, %d upgrades", (int)lua_tointeger(L, -3),
                 (int)lua_tointeger(L, -2), (int)lua_tointeger(L, -1));
    lua_pop(L, 4);
    return next;
}

int gs_campaign_offer_info(GsScript *gs, int state, GsOfferInfo *out, int max)
{
    lua_State *L = gs_lua(gs);
    char err[160];
    if (prepare(L, err, sizeof err) != 0)
        return -1;
    gs_budget_reset(gs);
    lua_getglobal(L, "gc_campaign_offer_info");
    lua_pushinteger(L, state);
    if (lua_pcall(L, 1, 1, 0) != 0 || !lua_istable(L, -1)) {
        lua_pop(L, 1);
        return -1;
    }
    int n = (int)lua_objlen(L, -1), k = 0;
    for (int i = 1; i <= n && k < max; i++, k++) {
        GsOfferInfo *o = &out[k];
        memset(o, 0, sizeof *o);
        lua_rawgeti(L, -1, i);
        lua_rawgeti(L, -1, 1);
        o->region = (int)lua_tointeger(L, -1);
        lua_rawgeti(L, -2, 2);
        snprintf(o->key, sizeof o->key, "%s", lua_tostring(L, -1) ? lua_tostring(L, -1) : "");
        lua_rawgeti(L, -3, 3);
        snprintf(o->mission, sizeof o->mission, "%s", lua_tostring(L, -1) ? lua_tostring(L, -1) : "");
        lua_rawgeti(L, -4, 4);
        snprintf(o->name, sizeof o->name, "%s", lua_tostring(L, -1) ? lua_tostring(L, -1) : "");
        lua_pop(L, 4);
        lua_rawgeti(L, -1, 5);
        int no = (int)lua_objlen(L, -1);
        for (int j = 1; j <= no && o->nobj < GS_OFFER_OBJS; j++) {
            lua_rawgeti(L, -1, j);
            lua_rawgeti(L, -1, 1);
            snprintf(o->obj[o->nobj].text, sizeof o->obj[0].text, "%s", lua_tostring(L, -1) ? lua_tostring(L, -1) : "");
            lua_rawgeti(L, -2, 2);
            snprintf(o->obj[o->nobj].arg, sizeof o->obj[0].arg, "%s", lua_tostring(L, -1) ? lua_tostring(L, -1) : "");
            lua_rawgeti(L, -3, 3);
            o->obj[o->nobj].category = (int)lua_tointeger(L, -1);
            lua_rawgeti(L, -4, 4);
            int worth = (int)lua_tointeger(L, -1);
            o->obj[o->nobj].worth = worth < 1 ? 1 : worth > 3 ? 3 : worth;
            lua_rawgeti(L, -5, 5);
            int got = (int)lua_tointeger(L, -1);
            o->obj[o->nobj].value = got < 0 ? 0 : got;
            lua_pop(L, 6);
            o->nobj++;
        }
        lua_pop(L, 2);
    }
    lua_pop(L, 1);
    return k;
}

int gs_campaign_storage(GsScript *gs, GsStored *out, int max)
{
    lua_State *L = gs_lua(gs);
    char err[160];
    if (prepare(L, err, sizeof err) != 0)
        return -1;
    gs_budget_reset(gs);
    lua_getglobal(L, "gc_campaign_storage");
    if (lua_pcall(L, 0, 1, 0) != 0 || !lua_istable(L, -1)) {
        lua_pop(L, 1);
        return -1;
    }
    int n = (int)lua_objlen(L, -1), k = 0;
    for (int i = 1; i <= n && k < max; i++, k++) {
        lua_rawgeti(L, -1, i);
        lua_rawgeti(L, -1, 1);
        out[k].index = (int)lua_tointeger(L, -1);
        lua_rawgeti(L, -2, 2);
        out[k].pilot = lua_tostring(L, -1) && strcmp(lua_tostring(L, -1), "pilot") == 0;
        lua_rawgeti(L, -3, 3);
        snprintf(out[k].name, sizeof out[k].name, "%s", lua_tostring(L, -1) ? lua_tostring(L, -1) : "");
        lua_rawgeti(L, -4, 4);
        snprintf(out[k].skill[0], sizeof out[k].skill[0], "%s", lua_tostring(L, -1) ? lua_tostring(L, -1) : "");
        lua_rawgeti(L, -5, 5);
        snprintf(out[k].skill[1], sizeof out[k].skill[1], "%s", lua_tostring(L, -1) ? lua_tostring(L, -1) : "");
        lua_pop(L, 6);
    }
    lua_pop(L, 1);
    return k;
}

static int call_ok(GsScript *gs, const char *fn, int a, int b, int c, int nargs, char *err, size_t cap)
{
    lua_State *L = gs_lua(gs);
    if (prepare(L, err, cap) != 0)
        return -1;
    gs_budget_reset(gs);
    lua_getglobal(L, fn);
    int args[3] = { a, b, c };
    for (int i = 0; i < nargs; i++)
        lua_pushinteger(L, args[i]);
    if (lua_pcall(L, nargs, 1, 0) != 0) {
        snprintf(err, cap, "%s", lua_tostring(L, -1) ? lua_tostring(L, -1) : "?");
        lua_pop(L, 1);
        return -1;
    }
    int ok = lua_type(L, -1) == LUA_TBOOLEAN && lua_toboolean(L, -1);
    if (!ok)
        snprintf(err, cap, "%s", lua_tostring(L, -1) ? lua_tostring(L, -1) : "?");
    lua_pop(L, 1);
    return ok ? 0 : -1;
}

int gs_campaign_equip(GsScript *gs, int mech, int slot, int stored, char *err, size_t cap)
{
    return call_ok(gs, "gc_campaign_equip", mech, slot, stored, 3, err, cap);
}

int gs_campaign_upgrade_slot(GsScript *gs, int mech, int slot, int which, char *err, size_t cap)
{
    return call_ok(gs, "gc_campaign_upgrade_slot", mech, slot, which, 3, err, cap);
}

int gs_campaign_unpower_slot(GsScript *gs, int mech, int slot, int which, char *err, size_t cap)
{
    return call_ok(gs, "gc_campaign_unpower_slot", mech, slot, which, 3, err, cap);
}

int gs_campaign_donate(GsScript *gs, int mech, int slot, int stored, char *err, size_t cap)
{
    return call_ok(gs, "gc_campaign_donate", mech, slot, stored, 3, err, cap);
}

int gs_campaign_install_core(GsScript *gs, int mech, int back, char *err, size_t cap)
{
    return call_ok(gs, back ? "gc_campaign_uninstall_core" : "gc_campaign_install_core", mech, 0, 0, 1, err, cap);
}

/* SquadData.pawnMECH on the stack (1 pushed), or 0 with the stack as it was */
static int push_mech(lua_State *L, int mech)
{
    char key[16];
    lua_pushstring(L, "SquadData");
    lua_rawget(L, LUA_GLOBALSINDEX);
    if (mech >= 0 && mech < 3 && lua_istable(L, -1)) {
        snprintf(key, sizeof key, "pawn%d", mech);
        lua_getfield(L, -1, key);
        lua_remove(L, -2);
        if (lua_istable(L, -1))
            return 1;
    }
    lua_pop(L, 1);
    return 0;
}

int gs_campaign_look(GsScript *gs, int mech, GsMechLook *out)
{
    lua_State *L = gs_lua(gs);
    memset(out, 0, sizeof *out);
    if (!push_mech(L, mech))
        return -1;
    lua_getfield(L, -1, "type");
    snprintf(out->type, sizeof out->type, "%s", lua_isstring(L, -1) ? lua_tostring(L, -1) : "");
    lua_getfield(L, -2, "name");
    snprintf(out->name, sizeof out->name, "%s", lua_isstring(L, -1) ? lua_tostring(L, -1) : "");
    lua_getfield(L, LUA_GLOBALSINDEX, out->type);
    if (lua_istable(L, -1)) {
        lua_getfield(L, -1, "ImageOffset");
        out->own = lua_isnumber(L, -1) ? (int)lua_tointeger(L, -1) : 0;
        lua_pop(L, 1);
    }
    lua_getfield(L, -4, "offset");
    out->color = lua_isnumber(L, -1) ? (int)lua_tointeger(L, -1) : out->own;
    lua_pop(L, 5);
    return 0;
}

int gs_campaign_set_look(GsScript *gs, int mech, const char *name, int color)
{
    lua_State *L = gs_lua(gs);
    if (!push_mech(L, mech))
        return -1;
    if (name) {
        lua_pushstring(L, name);
        lua_setfield(L, -2, "name");
    }
    if (color >= 0) {
        lua_pushinteger(L, color);
        lua_setfield(L, -2, "offset");
    }
    lua_pop(L, 1);
    return 0;
}

int gs_campaign_squads(GsScript *gs, GsSquadChoice *out, int max)
{
    lua_State *L = gs_lua(gs);
    char err[160];
    if (prepare(L, err, sizeof err) != 0)
        return -1;
    gs_budget_reset(gs);
    lua_getglobal(L, "gc_campaign_squads");
    if (lua_pcall(L, 0, 1, 0) != 0 || !lua_istable(L, -1)) {
        lua_pop(L, 1);
        return -1;
    }
    int n = (int)lua_objlen(L, -1), k = 0;
    for (int i = 1; i <= n && k < max; i++, k++) {
        lua_rawgeti(L, -1, i);
        lua_rawgeti(L, -1, 1);
        out[k].index = (int)lua_tointeger(L, -1);
        lua_pop(L, 1);
        for (int f = 0; f < 4; f++) {
            lua_rawgeti(L, -1, f + 2);
            snprintf(f == 0 ? out[k].name : out[k].type[f - 1], 48, "%s", lua_tostring(L, -1) ? lua_tostring(L, -1) : "");
            lua_pop(L, 1);
        }
        lua_pop(L, 1);
    }
    lua_pop(L, 1);
    return k;
}

int gs_campaign_roll(GsScript *gs, const char (*pool)[48], int n, int balanced, uint32_t seed, int out[3])
{
    enum { MAX = 48 };
    char cls[MAX][24];
    int guns[MAX];
    if (n < 1 || !gs)
        return -1;
    if (n > MAX)
        n = MAX;
    GcRng rng;
    gc_rng_seed(&rng, seed);
    if (!balanced || n < 3) {
        for (int m = 0; m < 3; m++)
            out[m] = (int)gc_rng_below(&rng, (uint32_t)n);
        return 0;
    }
    lua_State *L = gs_lua(gs);
    for (int i = 0; i < n; i++) {
        cls[i][0] = '\0';
        guns[i] = 0;
        gs_table_string(gs, pool[i], "Class", cls[i], sizeof cls[i]);
        lua_getglobal(L, pool[i]);
        if (lua_istable(L, -1)) {
            lua_getfield(L, -1, "SkillList");
            if (lua_istable(L, -1))
                guns[i] = (int)lua_objlen(L, -1);
            lua_pop(L, 1);
        }
        lua_pop(L, 1);
    }
    for (int strict = 1; strict >= 0; strict--) {
        uint32_t count = 0, want = 0;
        for (int pass = 0; pass < 2; pass++) { /* count the squads, then take one */
            uint32_t k = 0;
            for (int a = 0; a < n; a++)
                for (int b = 0; b < n; b++)
                    for (int c = 0; c < n; c++) {
                        if (a == b || a == c || b == c)
                            continue;
                        if (strict && (strcmp(cls[a], cls[b]) == 0 || strcmp(cls[a], cls[c]) == 0 || strcmp(cls[b], cls[c]) == 0 ||
                                       guns[a] + guns[b] + guns[c] > 4))
                            continue;
                        if (pass && k == want) {
                            out[0] = a, out[1] = b, out[2] = c;
                            return 0;
                        }
                        k++;
                    }
            count = k;
            if (!count)
                break;
            want = pass ? want : gc_rng_below(&rng, count);
        }
    }
    return -1;
}
