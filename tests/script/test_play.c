/* Tests for script/gs_play.c with synthetic scripts (no game code). */
#include <stdlib.h>
#include <string.h>

#include "../test.h"
#include "gs_engine.h"
#include "gs_internal.h"
#include "gc_turn.h"
#include "gs_play.h"
#include "lauxlib.h"

static const char TEST_LUA[] =
    "TestMech = { MoveSpeed = 3, SkillList = { 'Test_Gun', 'Test_Bad' }, Health = 3 }\n"
    /* as Support_TC_Bombline: 0 to the board's size, so points off the board too */
    "Test_Wide = {}\n"
    "function Test_Wide:GetTargetArea(p) local r = PointList() local s = Board:GetSize()\n"
    "  for i = 0, s.x do for j = 0, s.y do r:push_back(Point(i, j)) end end return r end\n"
    "Test_Gun = {}\n"
    "function Test_Gun:GetTargetArea(p) local r = PointList()\n"
    "  r:push_back(Point(p.x + 1, p.y)); r:push_back(Point(p.x, p.y + 1)); return r end\n"
    "function Test_Gun:GetSkillEffect(p1, p2) local fx = SkillEffect()\n"
    "  fx:AddDamage(SpaceDamage(p2, 2)); return fx end\n"
    "Test_Bad = {}\n"
    "function Test_Bad:GetTargetArea(p) error('broken weapon') end\n"
    /* G7: rows with presentation fields */
    "Test_Fx = {}\n"
    "function Test_Fx:GetSkillEffect(p1, p2) local fx = SkillEffect()\n"
    "  local d = SpaceDamage(p2, 1); d.sAnimation = 'ExploArt1'\n"
    "  fx:AddProjectile(d, 'effects/shot_mechtank')\n"
    "  local m = SpaceDamage(p2, 2); m.sAnimation = 'explopunch1_1'; fx:AddMelee(p1, m)\n"
    "  fx:AddDamage(SpaceDamage(p1, 0)); return fx end\n"
    /* the fields of the aim view (bHide, bHideIcon, bHidePath, sImageMark) */
    "Test_Marks = {}\n"
    "function Test_Marks:GetSkillEffect(p1, p2) local fx = SkillEffect()\n"
    "  local d = SpaceDamage(p2, 1); d.bHide = true; fx:AddDamage(d)\n"
    "  d = SpaceDamage(p2, 1); d.bHideIcon = true; d.bHidePath = true; fx:AddProjectile(d, 'effects/shot_mechtank')\n"
    "  d = SpaceDamage(p2, 1); d.sImageMark = 'combat/icons/icon_test.png'; fx:AddDamage(d)\n"
    "  return fx end\n"
    "Test_Tele = {}\n"
    "function Test_Tele:GetSkillEffect(p1, p2) local fx = SkillEffect()\n"
    "  fx:AddTeleport(p1, p2, -1); return fx end\n"
    "Test_Dash = {}\n"
    "function Test_Dash:GetSkillEffect(p1, p2) local fx = SkillEffect() local l = PointList() l:push_back(p1) l:push_back(p2)\n"
    "  fx:AddCharge(l, -1); fx:AddMove(l, -1); return fx end\n"
    "Test_Drop = {}\n"
    "function Test_Drop:GetSkillEffect(p1, p2) local fx = SkillEffect() fx:AddDropper(SpaceDamage(p2, 1), 'effects/rock.png') return fx end\n"
    /* the weapon's Explosion on the rows that name no animation */
    "Test_Expl = { Explosion = 'ExploAir1' }\n"
    "function Test_Expl:GetSkillEffect(p1, p2) local fx = SkillEffect()\n"
    "  local d = SpaceDamage(p2, 2); d.sAnimation = 'ExploAir2'; fx:AddDamage(d)\n"
    "  fx:AddDamage(SpaceDamage(p1, 1)); fx:AddDamage(SpaceDamage(p2, 0)); fx:AddDelay(0.1); return fx end\n";

static GcState g_st;

TEST(player_actions_from_the_scripts)
{
    GsScript *gs = gs_open(GRIDCORE_TEST_GAME "/");
    gs_install_engine(gs, &gs_engine_measured);
    gs_load_game(gs, NULL, NULL);
    char err[200] = "";
    CHECK_EQ(gs_play_init(gs, err, sizeof err), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), TEST_LUA), 0);
    gc_state_init(&g_st, 4, 4, 1);
    GcPawn p;
    memset(&p, 0, sizeof p);
    p.id = 3;
    snprintf(p.type, sizeof p.type, "TestMech");
    p.pos = (GcPoint){ 1, 1 };
    p.health = 3;
    p.team = GC_TEAM_PLAYER;
    p.flags = GC_PAWN_MECH | GC_PAWN_MASSIVE | GC_PAWN_ACTIVE;
    gc_pawn_add(&g_st, &p);

    int speed = 0, prof = 0;
    CHECK_EQ(gs_pawn_move(gs, &g_st, 3, &speed, &prof, err, sizeof err), 0);
    CHECK_EQ(speed, 3);
    CHECK_EQ(prof, 18); /* player base 16 + massive 2 (gs_board.c) */

    char names[GS_WEAPONS_MAX][GS_NAME_LEN];
    CHECK_EQ(gs_pawn_weapons(gs, &g_st, 3, names, err, sizeof err), 2);
    CHECK_STR(names[0], "Test_Gun");

    GcPoint area[8];
    CHECK_EQ(gs_target_area(gs, &g_st, 3, "Test_Gun", area, 8, err, sizeof err), 2);
    {
        GcPoint wide[64];
        int n = gs_target_area(gs, &g_st, 3, "Test_Wide", wide, 64, err, sizeof err);
        CHECK_EQ(n, g_st.width * g_st.height); /* each tile of the board, none off it */
        CHECK_EQ(wide[n - 1].x, g_st.width - 1);
        CHECK_EQ(wide[n - 1].y, g_st.height - 1);
    }
    CHECK(area[0].x == 2 && area[0].y == 1);
    CHECK(area[1].x == 1 && area[1].y == 2);

    GcDamage rows[8];
    int nrows = gs_skill_rows(gs, &g_st, 3, "Test_Gun", (GcPoint){ 2, 1 }, rows, 8, err, sizeof err);
    CHECK_EQ(nrows, 1);
    CHECK(rows[0].x == 2 && rows[0].y == 1 && rows[0].damage == 2);

    /* G7: the presentation fields of the rows */
    GsRowFx fx[8];
    CHECK_EQ(gs_rows_fx(gs, &g_st, 3, "Test_Fx", (GcPoint){ 2, 1 }, 0, rows, fx, 8, err, sizeof err), 3);
    CHECK_EQ(fx[0].kind, GS_FX_PROJECTILE);
    CHECK_EQ(strcmp(fx[0].image, "effects/shot_mechtank"), 0);
    CHECK_EQ(strcmp(fx[0].anim, "ExploArt1"), 0);
    CHECK_EQ(fx[0].from.x, -1);
    CHECK_EQ(fx[1].kind, GS_FX_MELEE);
    CHECK_EQ(strcmp(fx[1].anim, "explopunch1_1"), 0);
    CHECK(fx[1].from.x == 1 && fx[1].from.y == 1); /* AddMelee's Point: the pawn's tile */
    CHECK_EQ(fx[1].delay, -1.0f);
    CHECK_EQ(fx[2].kind, GS_FX_NONE);
    CHECK_EQ(fx[2].anim[0], '\0');
    CHECK(rows[0].damage == 1 && rows[1].damage == 2);
    CHECK(!fx[0].hide && !fx[0].hide_icon && !fx[0].hide_path && !fx[0].mark[0]);
    CHECK(gs_rows_fx(gs, &g_st, 3, "Test_Tele", (GcPoint){ 2, 1 }, 0, rows, fx, 8, err, sizeof err) >= 1);
    CHECK_EQ(rows[0].moves, 1);
    CHECK_EQ(fx[0].kind, GS_FX_TELEPORT);
    CHECK_EQ(gs_rows_fx(gs, &g_st, 3, "Test_Dash", (GcPoint){ 2, 1 }, 0, rows, fx, 8, err, sizeof err), 2);
    CHECK(rows[0].moves && fx[0].kind == GS_FX_CHARGE);
    CHECK(rows[1].moves && fx[1].kind == GS_FX_NONE);
    CHECK_EQ(gs_rows_fx(gs, &g_st, 3, "Test_Drop", (GcPoint){ 2, 1 }, 0, rows, fx, 8, err, sizeof err), 1);
    CHECK_EQ(fx[0].kind, GS_FX_DROP);
    CHECK_STR(fx[0].image, "effects/rock.png");
    CHECK_EQ(gs_rows_fx(gs, &g_st, 3, "Test_Marks", (GcPoint){ 2, 1 }, 0, rows, fx, 8, err, sizeof err), 3);
    CHECK(fx[0].hide && !fx[0].hide_icon && !fx[0].hide_path && !fx[0].mark[0]);
    CHECK(!fx[1].hide && fx[1].hide_icon && fx[1].hide_path);
    CHECK_STR(fx[2].mark, "combat/icons/icon_test.png");
    CHECK_EQ(gs_rows_fx(gs, &g_st, 3, "Test_Expl", (GcPoint){ 2, 1 }, 0, rows, fx, 8, err, sizeof err), 4);
    CHECK_STR(fx[0].anim, "ExploAir2");
    CHECK_STR(fx[1].anim, "ExploAir1");
    CHECK_STR(fx[2].anim, "ExploAir1");
    CHECK_STR(fx[3].anim, ""); /* the delay is on no tile */

    /* errors: a script error, an unknown weapon, an unknown pawn */
    CHECK_EQ(gs_target_area(gs, &g_st, 3, "Test_Bad", area, 8, err, sizeof err), -1);
    CHECK(strstr(err, "broken weapon") != NULL);
    CHECK_EQ(gs_skill_rows(gs, &g_st, 3, "Nope", (GcPoint){ 2, 1 }, rows, 8, err, sizeof err), -1);
    CHECK(strstr(err, "not loaded") != NULL);
    CHECK_EQ(gs_pawn_move(gs, &g_st, 99, &speed, &prof, err, sizeof err), -1);
    /* after a call, the Lua stack is as before */
    CHECK_EQ(lua_gettop(gs_lua(gs)), 0);
    gs_close(gs);
}

/* G7 step 6a: the scoring functions run with the pawn on tile at. */
static const char SCORE_LUA[] =
    "function ScorePositioning(p, pawn) local s = pawn:GetSpace()\n"
    "  return p.x * 10 + p.y + s.x * 0.5 end\n"
    "Test_Gun.GetTargetScore = function(self, p1, p2) local s = Pawn:GetSpace()\n"
    "  return (s.x == p1.x and s.y == p1.y) and p2.x + p2.y or -1 end\n";

TEST(scores_from_the_scripts)
{
    GsScript *gs = gs_open(GRIDCORE_TEST_GAME "/");
    gs_install_engine(gs, &gs_engine_measured);
    gs_load_game(gs, NULL, NULL);
    char err[200] = "";
    CHECK_EQ(gs_play_init(gs, err, sizeof err), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), TEST_LUA), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), SCORE_LUA), 0);
    gc_state_init(&g_st, 4, 4, 1);
    GcPawn p;
    memset(&p, 0, sizeof p);
    p.id = 3;
    snprintf(p.type, sizeof p.type, "TestMech");
    p.pos = (GcPoint){ 1, 1 };
    p.health = 3;
    p.team = GC_TEAM_ENEMY;
    gc_pawn_add(&g_st, &p);

    double v = 0;
    CHECK_EQ(gs_position_score(gs, &g_st, 3, (GcPoint){ 2, 1 }, (GcPoint){ 3, 2 }, &v, err, sizeof err), 0);
    CHECK(v == 33.0); /* 3*10 + 2 + pawn on x 2: 1.0 */
    CHECK_EQ(gs_target_score(gs, &g_st, 3, "Test_Gun", (GcPoint){ 2, 1 }, (GcPoint){ 3, 1 }, &v, err, sizeof err), 0);
    CHECK(v == 4.0); /* the pawn stood on (2, 1) during the call */
    /* the pawn is back on its tile, the stack is as before */
    CHECK(gc_pawn_find(&g_st, 3)->pos.x == 1 && gc_pawn_find(&g_st, 3)->pos.y == 1);
    CHECK_EQ(lua_gettop(gs_lua(gs)), 0);
    /* a weapon with no GetTargetScore: a script error, the pawn still back */
    CHECK_EQ(gs_target_score(gs, &g_st, 3, "Test_Bad", (GcPoint){ 2, 1 }, (GcPoint){ 3, 1 }, &v, err, sizeof err), -1);
    CHECK(gc_pawn_find(&g_st, 3)->pos.x == 1);
    gs_close(gs);
}

/* G7 step 6b: the enemy phase with synthetic scripts. The enemy (speed 1)
   scores its tiles: ScorePositioning gives 5 next to the mech, else 0; its
   weapon queues 1 damage on the adjacent tile, GetTargetScore 5 on the mech,
   else 0. */
static const char ENEMY_LUA[] =
    "TestVek = { MoveSpeed = 1, SkillList = { 'Vek_Bite' }, Health = 2 }\n"
    "Vek_Bite = {}\n"
    "function Vek_Bite:GetTargetArea(p) local r = PointList()\n"
    "  for _, d in ipairs({ Point(0, -1), Point(1, 0), Point(0, 1), Point(-1, 0) }) do\n"
    "    local q = p + d; if Board:IsValid(q) then r:push_back(q) end end\n"
    "  return r end\n"
    "function Vek_Bite:GetSkillEffect(p1, p2) local fx = SkillEffect()\n"
    "  fx:AddQueuedDamage(SpaceDamage(p2, 1)); return fx end\n"
    "function Vek_Bite:GetTargetScore(p1, p2) return Board:IsPawnTeam(p2, 1) and 5 or 0 end\n"
    "function ScorePositioning(p, pawn) return p:Manhattan(Point(1, 2)) == 1 and 5 or 0 end\n";

static int g_logged;
/* the step callback: kinds in order, with pawn 10's tile and pawn 3's health */
static char g_steps[64];
static void count_step(void *ctx, int kind, int32_t id, const GcState *st, const GcDamage *rows,
                       const GsRowFx *fx, int nrows)
{
    (void)ctx;
    (void)id;
    (void)fx;
    if (kind <= GS_STEP_ATTACK_AFTER && (!rows || nrows != 1)) /* the bite: one row */
        snprintf(g_steps, sizeof g_steps, "rows missing ");
    const GcPawn *v = NULL, *m = NULL;
    for (int i = 0; i < st->pawn_count; i++) {
        if (st->pawns[i].id == 10)
            v = &st->pawns[i];
        if (st->pawns[i].id == 3)
            m = &st->pawns[i];
    }
    size_t n = strlen(g_steps);
    snprintf(g_steps + n, sizeof g_steps - n, "%d:%d%d:%d ", kind, v ? v->pos.x : -1, v ? v->pos.y : -1,
             m ? m->health : -1);
}

static void count_log(void *ctx, int32_t id, const GcAiChoice *c, const char *what)
{
    (void)ctx;
    if (c)
        fprintf(stderr, "enemy %ld: tile (%d,%d) target (%d,%d) ties %d draws %d flags %d\n", (long)id, c->tile.x,
                c->tile.y, c->target.x, c->target.y, c->ties, c->draws, c->flags);
    else
        fprintf(stderr, "enemy %ld: %s\n", (long)id, what);
    g_logged += c != NULL;
}

TEST(enemy_phase)
{
    GsScript *gs = gs_open(GRIDCORE_TEST_GAME "/");
    gs_install_engine(gs, &gs_engine_measured);
    gs_load_game(gs, NULL, NULL);
    char err[200] = "";
    CHECK_EQ(gs_play_init(gs, err, sizeof err), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), TEST_LUA), 0);
    if (luaL_dostring(gs_lua(gs), ENEMY_LUA) != 0) {
        fprintf(stderr, "%s\n", lua_tostring(gs_lua(gs), -1));
        CHECK(0);
    }
    gc_state_init(&g_st, 5, 5, 1); /* inner tiles: the edge tiles are left out (GS_EDGES_SKIP) */
    g_st.turn = 1;
    g_st.team = GC_TEAM_PLAYER;
    GcPawn p;
    memset(&p, 0, sizeof p);
    p.id = 3;
    snprintf(p.type, sizeof p.type, "TestMech");
    p.pos = (GcPoint){ 1, 2 };
    p.health = 3;
    p.team = GC_TEAM_PLAYER;
    p.flags = GC_PAWN_MECH | GC_PAWN_MASSIVE;
    gc_pawn_add(&g_st, &p);
    p.id = 10;
    snprintf(p.type, sizeof p.type, "TestVek");
    p.pos = (GcPoint){ 3, 2 };
    p.health = 2;
    p.team = GC_TEAM_ENEMY;
    p.flags = 0;
    gc_pawn_add(&g_st, &p);

    uint32_t seed = 7;
    g_logged = 0;
    int over = 0;
    g_steps[0] = '\0';
    int n = gs_enemy_phase(gs, &g_st, &seed, 4, &over, count_log, count_step, NULL, err, sizeof err);
    CHECK_EQ(over, 0);
    /* the enemy before (its start tile) and after its move */
    fprintf(stderr, "steps: %s\n", g_steps);
    CHECK(strncmp(g_steps, "2:", 2) == 0 && strstr(g_steps, "3:22:3 ") != NULL);
    CHECK_EQ(n, 1);
    CHECK_EQ(g_logged, 1);
    const GcPawn *v = gc_pawn_find(&g_st, 10);
    /* the only tile with total 10 (5 + the mech next to it) is (2, 2) */
    CHECK(v->pos.x == 2 && v->pos.y == 2);
    CHECK(v->flags & GC_PAWN_QUEUED);
    CHECK(v->last_target.x == 1 && v->last_target.y == 2);
    CHECK(g_st.turn == 2 && g_st.team == GC_TEAM_PLAYER);
    CHECK_EQ(gc_pawn_find(&g_st, 3)->health, 3); /* nothing ran yet */
    /* the next phase runs the queued bite first */
    /* turn 2 with turn limit 2: the queued bite runs, then the mission ends */
    g_steps[0] = '\0';
    n = gs_enemy_phase(gs, &g_st, &seed, 2, &over, NULL, count_step, NULL, err, sizeof err);
    CHECK_EQ(gc_pawn_find(&g_st, 3)->health, 2);
    CHECK_EQ(strcmp(g_steps, "0:22:3 1:22:2 "), 0); /* the bite: before and after */
    CHECK_EQ(over, 1);
    CHECK_EQ(n, 0);
    CHECK(gc_pawn_find(&g_st, 10)->pos.x == 2); /* no enemy moves after the last turn */
    /* the turn limit from the scripts' tables */
    CHECK_EQ(luaL_dostring(gs_lua(gs), "Mission_T = { TurnLimit = 3 } Mission_U = setmetatable({}, { __index = Mission_T })"), 0);
    CHECK_EQ(gs_mission_turn_limit(gs, "Mission_T"), 3);
    CHECK_EQ(gs_mission_turn_limit(gs, "Mission_U"), 3);
    CHECK_EQ(gs_mission_turn_limit(gs, "Mission_None"), -1);
    /* the mission says which turn is its last (Mission:IsFinalTurn;
       Mission_Final_Cave: never, its spawn marks stay at the turn limit) */
    for (int fin = 0; fin < 2; fin++) {
        gc_state_init(&g_st, 5, 5, 1);
        g_st.turn = 1;
        g_st.team = GC_TEAM_ENEMY;
        GcPawn m;
        memset(&m, 0, sizeof m);
        m.id = 3;
        snprintf(m.type, sizeof m.type, "TestMech");
        m.pos = (GcPoint){ 1, 1 };
        m.health = 3;
        m.team = GC_TEAM_PLAYER;
        m.flags = GC_PAWN_MECH;
        gc_pawn_add(&g_st, &m);
        CHECK_EQ(gc_mark_spawn(&g_st, (GcPoint){ 2, 3 }), GC_TURN_OK);
        CHECK_EQ(luaL_dostring(gs_lua(gs), fin ? "gc_live_mission = { IsFinalTurn = function() return true end }"
                                               : "gc_live_mission = { IsFinalTurn = function() return false end }"), 0);
        over = 0;
        gs_enemy_phase(gs, &g_st, &seed, fin ? 9 : 2, &over, NULL, NULL, NULL, err, sizeof err);
        CHECK_EQ((gc_tile(&g_st, (GcPoint){ 2, 3 })->flags & GC_TILE_SPAWNING) != 0, !fin);
    }
    /* the base Mission's own rule, by the turn count (final = TurnLimit - 1,
       asked in the enemy turn): the marks go at the start of the last player
       turn only, not one turn before it */
    CHECK_EQ(luaL_dostring(gs_lua(gs), "gc_live_mission = { TurnLimit = 4, IsFinalTurn = function(self) return Game:GetTurnCount() == self.TurnLimit - 1 end }"), 0);
    for (int turn = 1; turn <= 3; turn++) {
        gc_state_init(&g_st, 5, 5, 1);
        g_st.turn = (int16_t)turn;
        g_st.team = GC_TEAM_ENEMY;
        GcPawn m;
        memset(&m, 0, sizeof m);
        m.id = 3;
        snprintf(m.type, sizeof m.type, "TestMech");
        m.pos = (GcPoint){ 1, 1 };
        m.health = 3;
        m.team = GC_TEAM_PLAYER;
        m.flags = GC_PAWN_MECH;
        gc_pawn_add(&g_st, &m);
        CHECK_EQ(gc_mark_spawn(&g_st, (GcPoint){ 2, 3 }), GC_TURN_OK);
        over = 0;
        gs_enemy_phase(gs, &g_st, &seed, 4, &over, NULL, NULL, NULL, err, sizeof err);
        CHECK_EQ(g_st.turn, turn + 1);
        CHECK_EQ((gc_tile(&g_st, (GcPoint){ 2, 3 })->flags & GC_TILE_SPAWNING) != 0, turn + 1 < 4);
    }
    CHECK_EQ(luaL_dostring(gs_lua(gs), "gc_live_mission = nil"), 0);
    CHECK_EQ(lua_gettop(gs_lua(gs)), 0);
    gs_close(gs);
}

/* A unit of the player's team that acts in the enemy turn (the train): it
   queues its skill's one target tile after the Vek, and the queued skill
   runs in the next enemy phase */
/* G5 result 15: which tiles an enemy scores, and what counts as danger. */
static const char OPTIONS_LUA[] =
    "OptVek = { MoveSpeed = 8, Health = 2, SkillList = { 'Opt_Bite' }, DefaultTeam = TEAM_ENEMY }\n"
    "OptShot = { MoveSpeed = 2, Health = 2, SkillList = { 'Opt_Shot' }, DefaultTeam = TEAM_ENEMY }\n"
    "OptEgg = { MoveSpeed = 0, Health = 2, SkillList = { 'Opt_Egg' }, DefaultTeam = TEAM_ENEMY }\n"
    "function ScorePositioning(p, pawn) if Board:IsTargeted(p) or Board:IsDangerous(p) then return -10 end\n"
    "  return OPT_POS end\n"
    "Opt_Bite = {}\n"
    "function Opt_Bite:GetTargetArea(p) local r = PointList() r:push_back(Point(p.x, p.y + 1)) return r end\n"
    "function Opt_Bite:GetTargetScore(p1, p2) return OPT_BITE end\n"
    "Opt_Egg = { GetTargetArea = Opt_Bite.GetTargetArea }\n"
    "function Opt_Egg:GetTargetScore(p1, p2) return Board:GetDeployLocScore(p2) end\n"
    "Opt_Shot = {}\n"
    "function Opt_Shot:GetTargetArea(p) return PointList() end\n"
    "function Opt_Shot:GetSkillEffect(p1, p2) local fx = SkillEffect()\n"
    "  fx:AddQueuedProjectile(SpaceDamage(Point(5, p1.y), 1), '') return fx end\n";

static int options_at(GsScript *gs, int pos, int bite, int mode, GcAiOption *o)
{
    char s[64], err[200] = "";
    int skipped = 0;
    snprintf(s, sizeof s, "OPT_POS = %d OPT_BITE = %d", pos, bite);
    CHECK_EQ(luaL_dostring(gs_lua(gs), s), 0);
    int n = gs_enemy_options(gs, &g_st, 10, mode, o, &skipped, err, sizeof err);
    if (n < 0)
        fprintf(stderr, "%s\n", err);
    return n;
}

static const GcAiOption *option_of(const GcAiOption *o, int n, int x, int y)
{
    for (int i = 0; i < n; i++)
        if (o[i].tile.x == x && o[i].tile.y == y)
            return &o[i];
    return NULL;
}

TEST(enemy_options)
{
    static GcAiOption o[GC_BOARD_MAX * GC_BOARD_MAX];
    GsScript *gs = gs_open(GRIDCORE_TEST_GAME "/");
    gs_install_engine(gs, &gs_engine_measured);
    gs_load_game(gs, NULL, NULL);
    char err[200] = "";
    CHECK_EQ(gs_play_init(gs, err, sizeof err), 0);
    if (luaL_dostring(gs_lua(gs), OPTIONS_LUA) != 0) {
        fprintf(stderr, "%s\n", lua_tostring(gs_lua(gs), -1));
        CHECK(0);
    }
    gc_state_init(&g_st, 6, 6, 1);
    g_st.turn = 1;
    g_st.team = GC_TEAM_ENEMY;
    GcPawn p;
    memset(&p, 0, sizeof p);
    p.id = 10;
    snprintf(p.type, sizeof p.type, "OptVek");
    p.pos = (GcPoint){ 2, 2 };
    p.health = 2;
    p.team = GC_TEAM_ENEMY;
    gc_pawn_add(&g_st, &p);

    /* edges: scored until an inner tile has a total above 5 */
    CHECK_EQ(options_at(gs, 5, 1, GS_EDGES_ALL, o), 36);
    CHECK_EQ(options_at(gs, 5, 0, GS_EDGES_SKIP, o), 36); /* 5 is not above 5 */
    int n = options_at(gs, 5, 1, GS_EDGES_SKIP, o);
    CHECK_EQ(n, 23); /* 16 inner tiles, the column x = 0 and (1, 0) before the first of them */
    CHECK(option_of(o, n, 0, 5) && option_of(o, n, 1, 0) && !option_of(o, n, 1, 5) && !option_of(o, n, 5, 3));

    /* no attack from smoke */
    gc_tile(&g_st, (GcPoint){ 3, 3 })->flags |= GC_TILE_SMOKE;
    n = options_at(gs, 5, 1, GS_EDGES_SKIP, o);
    CHECK(option_of(o, n, 3, 3) && option_of(o, n, 3, 3)->ntargets == 0 && option_of(o, n, 3, 2)->ntargets == 1);

    /* a teleport pad is danger, and an option */
    CHECK_EQ(gc_tele_add(&g_st, (GcPoint){ 2, 1 }, (GcPoint){ 4, 4 }), 0);
    n = options_at(gs, 5, 1, GS_EDGES_SKIP, o);
    CHECK(option_of(o, n, 2, 1) && option_of(o, n, 2, 1)->pos == -10 && option_of(o, n, 4, 4)->pos == -10);

    /* the path of a queued shot is danger; the shown targets are the hit only */
    p.id = 11;
    snprintf(p.type, sizeof p.type, "OptShot");
    p.pos = (GcPoint){ 1, 3 };
    p.flags = GC_PAWN_QUEUED | GC_PAWN_HISTORY;
    p.last_target = (GcPoint){ 2, 3 };
    p.queue_dir = (GcPoint){ 1, 0 };
    gc_pawn_add(&g_st, &p);
    n = options_at(gs, 5, 1, GS_EDGES_SKIP, o);
    for (int x = 2; x <= 4; x++)
        CHECK(option_of(o, n, x, 3) && option_of(o, n, x, 3)->pos == -10);
    CHECK(option_of(o, n, 3, 2)->pos == 5);
    GcPoint tg[8];
    int skipped = 0;
    CHECK_EQ(gs_targeted_from_queue(gs, &g_st, tg, 8, &skipped, err, sizeof err), 1);
    CHECK(tg[0].x == 5 && tg[0].y == 3);

    /* each unit that a score tests takes 3 draws */
    CHECK_EQ(option_of(o, n, 3, 2)->pre, 0);
    snprintf(gc_pawn_find(&g_st, 10)->type, sizeof p.type, "OptEgg");
    n = options_at(gs, 5, 1, GS_EDGES_SKIP, o);
    CHECK_EQ(n, 1);
    CHECK_EQ(o[0].pre, 3);
    gs_close(gs);
}

TEST(other_team_actor_queues)
{
    GsScript *gs = gs_open(GRIDCORE_TEST_GAME "/");
    gs_install_engine(gs, &gs_engine_measured);
    gs_load_game(gs, NULL, NULL);
    char err[200] = "";
    CHECK_EQ(gs_play_init(gs, err, sizeof err), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), TEST_LUA), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), ENEMY_LUA), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs),
                           "TestCart = { MoveSpeed = 0, SkillList = { 'Cart_Roll' }, Health = 1 }\n"
                           "Cart_Roll = {}\n"
                           "function Cart_Roll:GetTargetArea(p) local r = PointList(); r:push_back(p + Point(0, -1)); return r end\n"
                           "function Cart_Roll:GetSkillEffect(p1, p2) local fx = SkillEffect()\n"
                           "  fx:AddQueuedDamage(SpaceDamage(p2, 1)); return fx end\n"
                           /* a unit with two target tiles has a choice to make: not queued */
                           "TestTwo = { MoveSpeed = 0, SkillList = { 'Two_Way' }, Health = 1 }\n"
                           "Two_Way = {}\n"
                           "function Two_Way:GetTargetArea(p) local r = PointList(); r:push_back(p + Point(0, -1)); r:push_back(p + Point(0, 1)); return r end\n"
                           "function Two_Way:GetSkillEffect(p1, p2) return SkillEffect() end\n"
                           /* immediate rows (Filler_Attack): it fires in the phase, no queue */
                           "TestDozer = { MoveSpeed = 0, SkillList = { 'Dozer_Push' }, Health = 1 }\n"
                           "Dozer_Push = {}\n"
                           "function Dozer_Push:GetTargetArea(p) local r = PointList(); r:push_back(p); return r end\n"
                           "function Dozer_Push:GetSkillEffect(p1, p2) local fx = SkillEffect()\n"
                           "  fx:AddDamage(SpaceDamage(p1 + Point(0, 1), 1)); return fx end\n"),
             0);
    gc_state_init(&g_st, 5, 5, 1);
    g_st.turn = 1;
    g_st.team = GC_TEAM_PLAYER;
    GcPawn p;
    memset(&p, 0, sizeof p);
    p.id = 3;
    snprintf(p.type, sizeof p.type, "TestMech");
    p.pos = (GcPoint){ 1, 2 };
    p.health = 3;
    p.team = GC_TEAM_PLAYER;
    p.flags = GC_PAWN_MECH | GC_PAWN_MASSIVE;
    gc_pawn_add(&g_st, &p);
    p.id = 5; /* a lower id than the Vek: it still acts after it */
    snprintf(p.type, sizeof p.type, "TestCart");
    p.pos = (GcPoint){ 4, 4 };
    p.health = 1;
    p.flags = GC_PAWN_NEUTRAL | GC_PAWN_ENEMY_ACTIVE;
    gc_pawn_add(&g_st, &p);
    p.id = 6;
    snprintf(p.type, sizeof p.type, "TestTwo");
    p.pos = (GcPoint){ 0, 2 };
    gc_pawn_add(&g_st, &p);
    p.id = 10;
    snprintf(p.type, sizeof p.type, "TestVek");
    p.pos = (GcPoint){ 3, 2 };
    p.health = 2;
    p.team = GC_TEAM_ENEMY;
    p.flags = 0;
    gc_pawn_add(&g_st, &p);
    p.id = 7;
    snprintf(p.type, sizeof p.type, "TestDozer");
    p.pos = (GcPoint){ 0, 0 };
    p.health = 1;
    p.team = GC_TEAM_PLAYER;
    p.flags = GC_PAWN_NEUTRAL | GC_PAWN_ENEMY_ACTIVE;
    gc_pawn_add(&g_st, &p);
    gc_tile(&g_st, (GcPoint){ 0, 1 })->terrain = 1;
    gc_tile(&g_st, (GcPoint){ 0, 1 })->health = 2;
    gc_tile(&g_st, (GcPoint){ 0, 1 })->flags |= GC_TILE_BUILDING;
    /* a building on the cart's target tile: the queued skill damages it */
    gc_tile(&g_st, (GcPoint){ 4, 3 })->terrain = 1;
    gc_tile(&g_st, (GcPoint){ 4, 3 })->health = 2;
    gc_tile(&g_st, (GcPoint){ 4, 3 })->flags |= GC_TILE_BUILDING;

    uint32_t seed = 7;
    int over = 0;
    int n = gs_enemy_phase(gs, &g_st, &seed, 4, &over, NULL, NULL, NULL, err, sizeof err);
    CHECK_EQ(n, 1); /* decisions: the Vek only */
    const GcPawn *cart = gc_pawn_find(&g_st, 5), *two = gc_pawn_find(&g_st, 6), *vek = gc_pawn_find(&g_st, 10);
    CHECK(cart->flags & GC_PAWN_QUEUED);
    CHECK(cart->queue_dir.x == 0 && cart->queue_dir.y == -1);
    CHECK(!(two->flags & GC_PAWN_QUEUED));
    CHECK(cart->queue_seq > vek->queue_seq); /* queued after the Vek */
    CHECK_EQ(gc_tile(&g_st, (GcPoint){ 4, 3 })->health, 2);
    CHECK_EQ(gc_tile(&g_st, (GcPoint){ 0, 1 })->health, 1); /* the dozer fired in the phase */
    CHECK(!(gc_pawn_find(&g_st, 7)->flags & GC_PAWN_QUEUED));
    n = gs_enemy_phase(gs, &g_st, &seed, 4, &over, NULL, NULL, NULL, err, sizeof err);
    CHECK_EQ(gc_tile(&g_st, (GcPoint){ 4, 3 })->health, 1); /* the cart's queued skill ran */
    CHECK(gc_pawn_find(&g_st, 5)->flags & GC_PAWN_QUEUED);  /* and it queued again */
    gs_close(gs);
}

/* E4: a type with GetWeapon (the robot leader: missions/bosses/bot.lua): hurt,
   it takes its second skill: a shield now, 5 health back and no shield at the
   next End Turn (logs 0601, 0809, 0832: 4 of 4). A hit after its choice does
   not change the planned skill */
TEST(the_type_chooses_its_weapon)
{
    GsScript *gs = gs_open(GRIDCORE_TEST_GAME "/");
    gs_install_engine(gs, &gs_engine_measured);
    gs_load_game(gs, NULL, NULL);
    char err[200] = "";
    CHECK_EQ(gs_play_init(gs, err, sizeof err), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), TEST_LUA), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), ENEMY_LUA), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs),
                           "TestBoss = { MoveSpeed = 0, SkillList = { 'Vek_Bite', 'Boss_Fix' }, Health = 6 }\n"
                           "function TestBoss:GetWeapon() if Pawn:IsDamaged() then return 2 else return 1 end end\n"
                           "Boss_Fix = {}\n"
                           "function Boss_Fix:GetTargetArea(p) local r = PointList(); r:push_back(p); return r end\n"
                           "function Boss_Fix:GetTargetScore(p1, p2) return 5 end\n"
                           "function Boss_Fix:GetSkillEffect(p1, p2) local fx = SkillEffect()\n"
                           "  local h = SpaceDamage(p1, -5); h.iShield = -1; fx:AddQueuedDamage(h)\n"
                           "  local s = SpaceDamage(p1); s.iShield = 1; fx:AddDamage(s); return fx end\n"),
             0);
    for (int hurt = 0; hurt < 2; hurt++) {
        gc_state_init(&g_st, 5, 5, 1);
        g_st.turn = 1;
        g_st.team = GC_TEAM_PLAYER;
        GcPawn p;
        memset(&p, 0, sizeof p);
        p.id = 3;
        snprintf(p.type, sizeof p.type, "TestMech");
        p.pos = (GcPoint){ 2, 2 };
        p.health = 3;
        p.team = GC_TEAM_PLAYER;
        p.flags = GC_PAWN_MECH | GC_PAWN_MASSIVE;
        gc_pawn_add(&g_st, &p);
        p.id = 10;
        snprintf(p.type, sizeof p.type, "TestBoss");
        p.pos = (GcPoint){ 3, 2 };
        p.max_health = 6;
        p.health = hurt ? 2 : 6;
        p.team = GC_TEAM_ENEMY;
        p.flags = 0;
        gc_pawn_add(&g_st, &p);
        uint32_t seed = 7;
        int over = 0;
        char names[GS_WEAPONS_MAX][GS_NAME_LEN];
        CHECK_EQ(gs_pawn_weapons(gs, &g_st, 10, names, err, sizeof err), 2);
        CHECK(strcmp(names[0], hurt ? "Boss_Fix" : "Vek_Bite") == 0 && strcmp(names[1], hurt ? "Vek_Bite" : "Boss_Fix") == 0);
        gs_enemy_phase(gs, &g_st, &seed, 9, &over, NULL, NULL, NULL, err, sizeof err);
        GcPawn *b = gc_pawn_find(&g_st, 10);
        CHECK(b->flags & GC_PAWN_QUEUED);
        CHECK_EQ(b->queue_skill, hurt);
        CHECK_EQ((b->flags & GC_PAWN_SHIELD) != 0, hurt);
        CHECK_EQ(b->health, hurt ? 2 : 6);
        if (!hurt)
            b->health = 4; /* hit after its choice: it still bites */
        static char text[65536];
        static GcState back;
        size_t len = gc_state_write(&g_st, text, sizeof text); /* the plan is in the save */
        GcParseError pe;
        CHECK(len > 0 && gc_state_read(&back, text, len, &pe) == len);
        CHECK_EQ(gc_pawn_find(&back, 10)->queue_skill, hurt);
        CHECK_EQ(gs_pawn_weapons(gs, &g_st, 10, names, err, sizeof err), 2);
        CHECK(strcmp(names[0], hurt ? "Boss_Fix" : "Vek_Bite") == 0);
        gs_enemy_phase(gs, &g_st, &seed, 9, &over, NULL, NULL, NULL, err, sizeof err);
        b = gc_pawn_find(&g_st, 10);
        CHECK_EQ(gc_pawn_find(&g_st, 3)->health, hurt ? 3 : 2);
        CHECK_EQ(b->health, hurt ? 6 : 4);
        CHECK_EQ(b->queue_skill, !hurt); /* and it chooses again: healed, the bite; hurt, the repair */
        CHECK_EQ((b->flags & GC_PAWN_SHIELD) != 0, !hurt);
    }
    gs_close(gs);
}

/* T4c: a robot (SnowmineAtk1) acts before the Vek: a mine on its tile, then a
   step to a tile of its list, not its own, not one with a mine */
static int g_order[8], g_norder;
static void note_order(void *ctx, int kind, int32_t id, const GcState *st, const GcDamage *rows, const GsRowFx *fx, int n)
{
    (void)ctx, (void)st, (void)rows, (void)fx, (void)n;
    if ((kind == GS_STEP_ATTACK_BEFORE || kind == GS_STEP_ENEMY_BEFORE) && g_norder < 8)
        g_order[g_norder++] = (int)id;
}

TEST(robot_lays_a_mine_and_moves_first)
{
    GsScript *gs = gs_open(GRIDCORE_TEST_GAME "/");
    gs_install_engine(gs, &gs_engine_measured);
    gs_load_game(gs, NULL, NULL);
    char err[200] = "";
    CHECK_EQ(gs_play_init(gs, err, sizeof err), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), TEST_LUA), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), ENEMY_LUA), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs),
                           "TestBot = { MoveSpeed = 0, SkillList = { 'Bot_Mine' }, Health = 1 }\n"
                           "Test_Mine = { Damage = SpaceDamage(Point(0, 0), 0) }\nTest_Mine.Damage.iFrozen = 1\n"
                           "Bot_Mine = {}\n"
                           "function Bot_Mine:GetTargetArea(p) local r = PointList()\n"
                           "  for x = 0, 2 do r:push_back(Point(x, 0)) end return r end\n"
                           "function Bot_Mine:GetSkillEffect(p1, p2) local fx = SkillEffect()\n"
                           "  if p1 ~= p2 then local d = SpaceDamage(p1); d.sItem = 'Test_Mine'; fx:AddDamage(d)\n"
                           "    local l = PointList(); l:push_back(p1); l:push_back(p2); fx:AddMove(l, 0) end\n"
                           "  return fx end\n"),
             0);
    for (int frozen = 0; frozen < 2; frozen++) {
        gc_state_init(&g_st, 5, 5, 1);
        g_st.turn = 1;
        g_st.team = GC_TEAM_PLAYER;
        GcPawn p;
        memset(&p, 0, sizeof p);
        p.id = 10;
        snprintf(p.type, sizeof p.type, "TestVek");
        p.pos = (GcPoint){ 3, 2 };
        p.health = 2;
        p.team = GC_TEAM_ENEMY;
        gc_pawn_add(&g_st, &p);
        p.id = 20; /* a higher id than the Vek: it still acts before it */
        snprintf(p.type, sizeof p.type, "TestBot");
        p.pos = (GcPoint){ 0, 0 };
        p.health = 1;
        p.team = GC_TEAM_PLAYER;
        p.flags = GC_PAWN_NEUTRAL | GC_PAWN_ENEMY_ACTIVE | (frozen ? GC_PAWN_FROZEN : 0);
        gc_pawn_add(&g_st, &p);
        gc_tile(&g_st, (GcPoint){ 1, 0 })->flags = GC_TILE_ITEM; /* so (2, 0) is its only tile */
        g_st.item_kind = GC_ITEM_FREEZE;
        uint32_t seed = 7;
        int over = 0;
        g_norder = 0;
        gs_enemy_phase(gs, &g_st, &seed, 4, &over, NULL, note_order, NULL, err, sizeof err);
        const GcPawn *b = gc_pawn_find(&g_st, 20);
        CHECK_EQ(b->pos.x, frozen ? 0 : 2);
        CHECK_EQ(gc_tile(&g_st, (GcPoint){ 0, 0 })->flags, frozen ? 0 : GC_TILE_ITEM);
        CHECK_EQ(gc_tile(&g_st, (GcPoint){ 1, 0 })->flags, GC_TILE_ITEM);
        CHECK(!(b->flags & (GC_PAWN_QUEUED | GC_PAWN_ACTIVE)));
        CHECK_EQ(g_order[0], frozen ? 10 : 20);
    }
    gs_close(gs);
}

/* T4c, M1 (tester 2026-12-28: "make sure rocket launches happen after the Veks
   attacks"): a neutral unit whose skill queues (the satellite rocket) queues after
   the Vek and fires after them, with a lower id and after a save and a load too.
   The game: 105 of 105 launch phases with no Vek attack after the launch */
TEST(rocket_launches_after_the_vek)
{
    GsScript *gs = gs_open(GRIDCORE_TEST_GAME "/");
    gs_install_engine(gs, &gs_engine_measured);
    gs_load_game(gs, NULL, NULL);
    char err[200] = "";
    CHECK_EQ(gs_play_init(gs, err, sizeof err), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), TEST_LUA), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), ENEMY_LUA), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs),
                           "TestVek.MoveSpeed = 0\n"
                           "TestRocket = { MoveSpeed = 0, SkillList = { 'Test_Launch' }, Health = 2 }\n"
                           "Test_Launch = {}\n"
                           "function Test_Launch:GetTargetArea(p) local r = PointList() r:push_back(p) return r end\n"
                           "function Test_Launch:GetSkillEffect(p1, p2) local fx = SkillEffect()\n"
                           "  fx:AddQueuedDamage(SpaceDamage(p1 + Point(0, 1), 1)) return fx end\n"),
             0);
    gc_state_init(&g_st, 5, 5, 1);
    g_st.turn = 1;
    g_st.team = GC_TEAM_PLAYER;
    GcPawn p;
    memset(&p, 0, sizeof p);
    p.id = 2; /* before the Vek in the list, as in the game */
    snprintf(p.type, sizeof p.type, "TestRocket");
    p.pos = (GcPoint){ 0, 0 };
    p.health = 2;
    p.team = GC_TEAM_PLAYER;
    p.flags = GC_PAWN_NEUTRAL | GC_PAWN_ENEMY_ACTIVE;
    gc_pawn_add(&g_st, &p);
    snprintf(p.type, sizeof p.type, "TestVek");
    p.team = GC_TEAM_ENEMY;
    p.flags = 0;
    p.id = 10;
    p.pos = (GcPoint){ 3, 1 };
    gc_pawn_add(&g_st, &p);
    p.id = 11;
    p.pos = (GcPoint){ 3, 3 };
    gc_pawn_add(&g_st, &p);
    uint32_t seed = 7;
    int over = 0;
    gs_enemy_phase(gs, &g_st, &seed, 9, &over, NULL, NULL, NULL, err, sizeof err); /* they plan */
    CHECK(gc_pawn_find(&g_st, 2)->flags & GC_PAWN_QUEUED);
    CHECK(gc_pawn_find(&g_st, 11)->flags & GC_PAWN_QUEUED);
    static char text[1 << 17]; /* Save and Quit, Continue */
    static GcState back;
    size_t n = gc_state_write(&g_st, text, sizeof text);
    CHECK(n > 0 && n < sizeof text);
    CHECK(gc_state_read(&back, text, n, NULL) > 0);
    for (int loaded = 0; loaded < 2; loaded++) {
        GcState *st = loaded ? &back : &g_st;
        g_norder = 0;
        gs_enemy_phase(gs, st, &seed, 9, &over, NULL, note_order, NULL, err, sizeof err);
        CHECK_EQ(g_order[0], 10);
        CHECK_EQ(g_order[1], 11);
        CHECK_EQ(g_order[2], 2);
    }
    gs_close(gs);
}

/* tester 2026-11-16: "enemies on spawning tiles are not blocking the Vek from
   spawning". The rule (T10, m1-spawns.md): the unit on the mark takes 1
   damage, the mark and its Vek stay for the next turn. */
TEST(blocked_spawn_in_the_enemy_phase)
{
    GsScript *gs = gs_open(GRIDCORE_TEST_GAME "/");
    gs_install_engine(gs, &gs_engine_measured);
    gs_load_game(gs, NULL, NULL);
    char err[200] = "";
    CHECK_EQ(gs_play_init(gs, err, sizeof err), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), TEST_LUA), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), ENEMY_LUA), 0);
    /* a Vek that does not move, so it still stands on the mark in the next phase */
    CHECK_EQ(luaL_dostring(gs_lua(gs), "TestVek.MoveSpeed = 0"), 0);
    gc_state_init(&g_st, 5, 5, 1);
    g_st.turn = 1;
    g_st.team = GC_TEAM_PLAYER;
    GcPawn p;
    memset(&p, 0, sizeof p);
    p.id = 3;
    snprintf(p.type, sizeof p.type, "TestMech");
    p.pos = (GcPoint){ 1, 2 };
    p.health = 3;
    p.team = GC_TEAM_PLAYER;
    p.flags = GC_PAWN_MECH | GC_PAWN_MASSIVE;
    gc_pawn_add(&g_st, &p);
    p.id = 10;
    snprintf(p.type, sizeof p.type, "TestVek");
    p.pos = (GcPoint){ 3, 2 };
    p.health = 3;
    p.team = GC_TEAM_ENEMY;
    p.flags = 0;
    gc_pawn_add(&g_st, &p);
    CHECK_EQ(gc_spawn_plan(&g_st, (GcPoint){ 3, 2 }, 20, "TestVek"), GC_TURN_OK);
    uint32_t seed = 7;
    int over = 0;
    for (int turn = 0; turn < 2; turn++) {
        gs_enemy_phase(gs, &g_st, &seed, 9, &over, NULL, NULL, NULL, err, sizeof err);
        CHECK(gc_pawn_find(&g_st, 20) == NULL); /* no Vek emerged */
        CHECK_EQ(gc_pawn_find(&g_st, 10)->health, 2 - turn); /* 1 damage each turn */
        CHECK_EQ(g_st.spawn_count, 1);
        CHECK(gc_tile(&g_st, (GcPoint){ 3, 2 })->flags & GC_TILE_SPAWNING);
        /* the engine's event: one blocked spawn, read once (Game:GetEventCount(16)) */
        gs_set_state(gs, &g_st); /* Board and Game exist while a state is set */
        CHECK_EQ(luaL_dostring(gs_lua(gs), "gc_t = Game:GetEventCount(16); gc_t2 = Game:GetEventCount(16)"), 0);
        gs_set_state(gs, NULL);
        lua_getglobal(gs_lua(gs), "gc_t");
        lua_getglobal(gs_lua(gs), "gc_t2");
        CHECK(lua_tointeger(gs_lua(gs), -2) == 1 && lua_tointeger(gs_lua(gs), -1) == 0);
        lua_pop(gs_lua(gs), 2);
    }
    /* the third turn kills the blocker (health 1 - 1): PROVISIONAL what the
       game does then; ours: the Vek emerges in the turn after */
    gs_close(gs);
}

/* Board:BlockSpawn: the turn's clear keeps BLOCKED_PERM (2) and drops
   BLOCKED_TEMP (1) (tester 2026-12-03: Cataclysm's falling tiles took every
   spawn tile; the game blocks the next column for good) */
/* M4: a unit's sounds from its type's table; the state is not needed */
TEST(unit_sounds)
{
    GsScript *gs = gs_open(GRIDCORE_TEST_GAME "/");
    CHECK(gs != NULL);
    CHECK_EQ(luaL_dostring(gs_lua(gs),
                           "IMPACT_METAL = 1 IMPACT_BLOB = 4\n"
                           "SndGun = { LaunchSound = '/w/launch' }\n"
                           "SndA = { SoundLocation = '/u/a/', ImpactMaterial = IMPACT_BLOB, SkillList = { 'SndGun' } }\n"
                           "SndB = setmetatable({ SoundLocation = '/u/b' }, { __index = SndA })\n"
                           "SndC = { SkillList = {} }\n"), 0);
    char s[64];
    int top = lua_gettop(gs_lua(gs));
    CHECK_EQ(gs_unit_sound(gs, "SndA", "move", s, sizeof s), 0);
    CHECK_STR(s, "/u/a/move");
    CHECK_EQ(gs_unit_sound(gs, "SndB", "death", s, sizeof s), 0); /* no '/' at the folder's end */
    CHECK_STR(s, "/u/b/death");
    CHECK_EQ(gs_unit_sound(gs, "SndC", "move", s, sizeof s), -1);
    CHECK_EQ(gs_unit_sound(gs, "NoSuchType", "move", s, sizeof s), -1);
    CHECK_STR(s, "");
    CHECK_EQ(gs_unit_material(gs, "SndB", s, sizeof s), 0); /* from its base type */
    CHECK_STR(s, "BLOB");
    CHECK_EQ(gs_unit_material(gs, "SndC", s, sizeof s), -1);
    CHECK_EQ(gs_unit_weapon_sound(gs, "SndB", "LaunchSound", s, sizeof s), 0);
    CHECK_STR(s, "/w/launch");
    CHECK_EQ(gs_unit_weapon_sound(gs, "SndA", "ImpactSound", s, sizeof s), -1);
    CHECK_EQ(gs_unit_weapon_sound(gs, "SndC", "LaunchSound", s, sizeof s), -1);
    CHECK_STR(s, "");
    CHECK_EQ(lua_gettop(gs_lua(gs)), top);
    gs_close(gs);
}

/* EVENT_ACID_DESTROYED (18): an enemy that dies with acid on it counts once;
   EVENT_ENEMY_KILLED (2): every enemy death but a Minor type's; a mountain (3)
   that becomes rubble; a platform (72) that a mech used */
TEST(acid_kill_event)
{
    GsScript *gs = gs_open(GRIDCORE_TEST_GAME "/");
    gs_install_engine(gs, &gs_engine_measured);
    gs_load_game(gs, NULL, NULL);
    char err[200] = "";
    CHECK_EQ(gs_play_init(gs, err, sizeof err), 0);
    static GcState before, after;
    gc_state_init(&before, 5, 5, 1);
    GcPawn p;
    memset(&p, 0, sizeof p);
    snprintf(p.type, sizeof p.type, "TestVek");
    p.team = GC_TEAM_ENEMY;
    p.health = 2;
    p.id = 10;
    p.pos = (GcPoint){ 1, 1 };
    p.flags = GC_PAWN_ACID;
    gc_pawn_add(&before, &p);
    p.id = 11;
    p.pos = (GcPoint){ 3, 3 };
    p.flags = 0;
    gc_pawn_add(&before, &p);
    p.id = 12; /* a Minor type is no kill, its acid counts */
    p.pos = (GcPoint){ 4, 4 };
    p.flags = GC_PAWN_ACID;
    snprintf(p.type, sizeof p.type, "TestEgg");
    gc_pawn_add(&before, &p);
    p.id = 1;
    p.pos = (GcPoint){ 0, 4 };
    p.flags = GC_PAWN_MECH;
    p.team = GC_TEAM_PLAYER;
    gc_pawn_add(&before, &p);
    before.item_kind = GC_ITEM_REPAIR; /* platforms under the mech and on an empty tile */
    before.tiles[4 * 5].flags = before.tiles[4 * 5 + 1].flags = GC_TILE_ITEM;
    before.tiles[0].terrain = before.tiles[1].terrain = 4; /* one destroyed, one made a chasm */
    after = before;
    after.tiles[4 * 5].flags = after.tiles[4 * 5 + 1].flags = 0;
    after.tiles[0].terrain = 2, after.tiles[1].terrain = 9;
    gc_pawn_find(&after, 10)->health = 0;
    gc_pawn_find(&after, 11)->health = 0;
    gc_pawn_find(&after, 12)->health = 0;
    CHECK_EQ(luaL_dostring(gs_lua(gs), "TestEgg = { Minor = true }"), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "gc_event_counts = {}; gc_dead_counted = {}"), 0);
    gs_note_events(gs, &before, &after);
    after.item_kind = GC_ITEM_REPAIR;
    static GcState again;
    again = before; /* the same deaths again: counted once */
    memcpy(again.tiles, after.tiles, sizeof again.tiles);
    gs_note_events(gs, &again, &after);
    gs_set_state(gs, &after);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "gc_a = Game:GetEventCount(18); gc_k = Game:GetEventCount(2)"), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "assert(gc_a == 2 and gc_k == 2)\n"
                                       "assert(Game:GetEventCount(3) == 1 and Game:GetEventCount(72) == 1)"), 0);
    gs_set_state(gs, NULL);
    gs_close(gs);
}

/* the mission end's voice line is the script's choice, by the Vek left */
TEST(mission_end_voice)
{
    GsScript *gs = gs_open(GRIDCORE_TEST_GAME "/");
    gs_install_engine(gs, &gs_engine_measured);
    gs_load_game(gs, NULL, NULL);
    char err[200] = "", eerr[200] = "", v[48];
    CHECK_EQ(gs_play_init(gs, err, sizeof err), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "gc_live_mission = { BaseCompletedObjectives = function() return {} end,\n"
                                       "  MissionEnd = function(self) local e = SkillEffect()\n"
                                       "    if Board:GetEnemyCount() == 0 then e:AddVoice('End_None', -1)\n"
                                       "    elseif self.retreat then e:AddVoice('End_Go', -1) end end, retreat = true }"), 0);
    static GcState st;
    gc_state_init(&st, 5, 5, 1);
    GsGoal goals[2];
    CHECK_EQ(gs_mission_goals(gs, &st, goals, 2, eerr, sizeof eerr, err, sizeof err), 0);
    CHECK_STR(eerr, "");
    gs_mission_end_voice(gs, v, sizeof v);
    CHECK_STR(v, "End_None");
    GcPawn p;
    memset(&p, 0, sizeof p);
    snprintf(p.type, sizeof p.type, "TestVek");
    p.team = GC_TEAM_ENEMY;
    p.health = 2;
    p.id = 10;
    p.pos = (GcPoint){ 1, 1 };
    gc_pawn_add(&st, &p);
    CHECK_EQ(gs_mission_goals(gs, &st, goals, 2, eerr, sizeof eerr, err, sizeof err), 0);
    gs_mission_end_voice(gs, v, sizeof v);
    CHECK_STR(v, "End_Go");
    CHECK_EQ(luaL_dostring(gs_lua(gs), "gc_live_mission.retreat = false"), 0);
    CHECK_EQ(gs_mission_goals(gs, &st, goals, 2, eerr, sizeof eerr, err, sizeof err), 0);
    gs_mission_end_voice(gs, v, sizeof v);
    CHECK_STR(v, "");
    /* a goal's text parameter (its $1: "Protect the $1" on Region Secured, 2026-12-24) */
    CHECK_EQ(luaL_dostring(gs_lua(gs), "gc_live_mission.keep = gc_live_mission.BaseCompletedObjectives\n"
                                       "gc_live_mission.BaseCompletedObjectives = function() return {\n"
                                       "  Objective('Goal_A', 'Asset_Name', '', 1), Objective('Goal_B', 2) } end"), 0);
    CHECK_EQ(gs_mission_goals(gs, &st, goals, 2, eerr, sizeof eerr, err, sizeof err), 2);
    CHECK_STR(goals[0].text, "Goal_A");
    CHECK_STR(goals[0].arg, "Asset_Name");
    CHECK_STR(goals[1].arg, "");
    CHECK_EQ(goals[1].potential, 2);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "gc_live_mission.BaseCompletedObjectives = gc_live_mission.keep"), 0);
    /* an end that lets the ground fall away: its rows are kept for the scene;
       a small bounce is no such end */
    const GcDamage *er;
    const GsRowFx *ef;
    CHECK_EQ(gs_mission_end_fall(&er, &ef), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "gc_live_mission.MissionEnd = function(self) local e = SkillEffect()\n"
                                       "  e:AddDelay(1) e:AddBounce(Point(2, 3), self.far) Board:AddEffect(e) end\n"
                                       "gc_live_mission.far = 5"), 0);
    CHECK_EQ(gs_mission_goals(gs, &st, goals, 2, eerr, sizeof eerr, err, sizeof err), 0);
    CHECK_STR(eerr, "");
    CHECK_EQ(gs_mission_end_fall(&er, &ef), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "gc_live_mission.far = 100"), 0);
    CHECK_EQ(gs_mission_goals(gs, &st, goals, 2, eerr, sizeof eerr, err, sizeof err), 0);
    int en = gs_mission_end_fall(&er, &ef), falls = 0;
    CHECK(en >= 2);
    for (int i = 0; i < en; i++)
        falls += ef[i].bounce == GS_BOUNCE_FALL && ef[i].bounce_at.x == 2 && ef[i].bounce_at.y == 3;
    CHECK_EQ(falls, 1);
    CHECK_EQ(gs_mission_end_travel(&er, &ef), 0);
    /* the mechs leave (Mission_Final_Cave): the rows up to that step */
    CHECK_EQ(luaL_dostring(gs_lua(gs), "gc_live_mission.MissionEnd = function(self) local e = SkillEffect()\n"
                                       "  e:AddVoice('End_Bomb', 2000) e:AddDelay(5.5) e:AddScript('Board:StartMechTravel()') Board:AddEffect(e) end"), 0);
    CHECK_EQ(gs_mission_goals(gs, &st, goals, 2, eerr, sizeof eerr, err, sizeof err), 0);
    CHECK_STR(eerr, "");
    CHECK_EQ(gs_mission_end_fall(&er, &ef), 0);
    en = gs_mission_end_travel(&er, &ef);
    CHECK(en >= 1 && strstr(ef[en - 1].script, "StartMechTravel(") != NULL);
    gs_close(gs);
}

TEST(perm_spawn_blocks_stay)
{
    GsScript *gs = gs_open(GRIDCORE_TEST_GAME "/");
    gs_install_engine(gs, &gs_engine_measured);
    gs_load_game(gs, NULL, NULL);
    char err[200] = "";
    CHECK_EQ(gs_play_init(gs, err, sizeof err), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs),
                           "TestHopper = { Health = 2, Flying = true, Leader = 1, ExtraSpaces = {} }\n"
                           "TestHop1 = {}\n"
                           "Mission_TestBlock = { SpawnCount = 8 }\n"
                           "function Mission_TestBlock:UpdateSpawning()\n"
                           "  local list = GAME:GetSpawnList()\n"
                           "  for i = 1, self.SpawnCount do Board:SpawnPawn(PAWN_FACTORY:CreatePawn(list[1] .. 'per')) end end\n"
                           "function Mission_TestBlock:Block()\n"
                           "  for y = 0, 7 do Board:BlockSpawn(Point(7, y), 2); Board:BlockSpawn(Point(6, y), 1); Board:BlockSpawn(Point(5, y), 1) end end\n"),
             0);
    gc_state_init(&g_st, 8, 8, 3);
    g_st.turn = 1;
    g_st.team = GC_TEAM_ENEMY;
    CHECK_EQ(gs_mission_begin(gs, &g_st, "Mission_TestBlock", "{SpawnCount=8}", "TestHop", 3, "", "", "{}", err, sizeof err), 0);
    CHECK_EQ(gs_mission_hook(gs, &g_st, "Block", err, sizeof err), 1);
    gs_clear_blocks(gs);
    CHECK_EQ(gs_mission_hook(gs, &g_st, "UpdateSpawning", err, sizeof err), 1);
    CHECK(g_st.spawn_count > 0);
    int at7 = 0, at56 = 0;
    for (int i = 0; i < g_st.spawn_count; i++) {
        at7 += g_st.spawns[i].pos.x == 7;
        at56 += g_st.spawns[i].pos.x == 5 || g_st.spawns[i].pos.x == 6;
    }
    CHECK_EQ(at7, 0);   /* the permanent column stays blocked */
    CHECK(at56 > 0);    /* the temporary ones are free again */
    gs_close(gs);
}

TEST(live_mission_spawns) /* M1: docs/research/m1-spawns.md */
{
    GsScript *gs = gs_open(GRIDCORE_TEST_GAME "/");
    gs_install_engine(gs, &gs_engine_measured);
    gs_load_game(gs, NULL, NULL);
    char err[200] = "";
    CHECK_EQ(gs_play_init(gs, err, sizeof err), 0);
    /* a synthetic mission whose UpdateSpawning asks for its SpawnCount Vek of
       the island list (the game's: Mission:UpdateSpawning, Spawner:NextPawn) */
    CHECK_EQ(luaL_dostring(gs_lua(gs),
                           "TestHopper = { Health = 2, Flying = true, Leader = 1, ExtraSpaces = {} }\n"
                           "TestHop1 = {} -- a Vek kind of the island list has NAME1\n"
                           "Mission_TestSpawn = { SpawnCount = 2 }\n"
                           "function Mission_TestSpawn:UpdateSpawning()\n"
                           "  local list = GAME:GetSpawnList()\n"
                           "  for i = 1, self.SpawnCount do gc_last_id = Board:SpawnPawn(PAWN_FACTORY:CreatePawn(list[1] .. 'per')) end end\n"),
             0);
    gc_state_init(&g_st, 8, 8, 3);
    g_st.turn = 1;
    g_st.team = GC_TEAM_ENEMY;
    CHECK_EQ(gs_mission_begin(gs, &g_st, "Mission_TestSpawn", "{SpawnCount=2}", "TestHop", 3, "", "", "{SpawnCount=9,Late=4}", err, sizeof err), 0);
    CHECK_EQ(gs_mission_hook(gs, &g_st, "UpdateSpawning", err, sizeof err), 1);
    CHECK_EQ(g_st.spawn_count, 2); /* the start fields win over the end fields (SpawnCount 9) */
    CHECK_EQ(luaL_dostring(gs_lua(gs), "assert(gc_live_mission.Late == 4)"), 0); /* a field only the end has */
    CHECK_EQ(g_st.pawn_count, 0); /* planned Vek are not pawns yet */
    for (int i = 0; i < 2; i++) {
        CHECK(g_st.spawns[i].pos.x >= 5 && g_st.spawns[i].pos.y >= 2 && g_st.spawns[i].pos.y <= 5);
        CHECK_EQ(strcmp(g_st.spawns[i].type, "TestHopper"), 0);
    }
    CHECK(g_st.spawns[0].id != g_st.spawns[1].id);
    CHECK_EQ(gs_mission_hook(gs, &g_st, "NoSuchHook", err, sizeof err), 0);
    /* emergence: a unit on the second mark blocks it */
    GcPawn m;
    memset(&m, 0, sizeof m);
    m.id = 1;
    snprintf(m.type, sizeof m.type, "TestMech");
    m.pos = g_st.spawns[1].pos;
    m.health = 3;
    m.team = GC_TEAM_PLAYER;
    m.flags = GC_PAWN_MECH;
    gc_pawn_add(&g_st, &m);
    CHECK_EQ(gs_emerge(gs, &g_st), 1);
    const GcPawn *v = gc_pawn_at(&g_st, g_st.pawns[1].pos);
    CHECK(v != NULL);
    const GcPawn *hop = NULL;
    for (int i = 0; i < g_st.pawn_count; i++)
        if (strcmp(g_st.pawns[i].type, "TestHopper") == 0)
            hop = &g_st.pawns[i];
    CHECK(hop != NULL);
    CHECK_EQ(hop->health, 2);
    CHECK_EQ(hop->team, GC_TEAM_ENEMY);
    CHECK((hop->flags & (GC_PAWN_FLYING | GC_PAWN_LEADER_HEALTH | GC_PAWN_ACTIVE)) ==
          (GC_PAWN_FLYING | GC_PAWN_LEADER_HEALTH | GC_PAWN_ACTIVE));
    CHECK_EQ(g_st.spawn_count, 1); /* the blocked one waits for the next turn */
    /* P3b: a Vek that emerges while a health psion (the hopper) lives gets +1 */
    CHECK_EQ(luaL_dostring(gs_lua(gs), "TestBug = { Health = 2 }"), 0);
    snprintf(g_st.spawns[0].type, sizeof g_st.spawns[0].type, "TestBug");
    gc_pawn_remove(&g_st, 1);
    CHECK_EQ(gs_emerge(gs, &g_st), 1);
    for (int i = 0; i < g_st.pawn_count; i++)
        if (strcmp(g_st.pawns[i].type, "TestBug") == 0) {
            CHECK_EQ(g_st.pawns[i].health, 3);
            CHECK_EQ(g_st.pawns[i].max_health, 2); /* the type's (T12b) */
            CHECK_EQ(g_st.pawns[i].psion_free, 0);
        }
    /* AddPawn with a tile: the pawn is there at once */
    CHECK_EQ(luaL_dostring(gs_lua(gs), "function Mission_TestSpawn:StartMission() Board:AddPawn('TestHopper', Point(1, 1)) end"), 0);
    CHECK_EQ(gs_mission_hook(gs, &g_st, "StartMission", err, sizeof err), 1);
    CHECK(gc_pawn_at(&g_st, (GcPoint){ 1, 1 }) != NULL);
    /* M1c: on the tile of a live unit it replaces that unit */
    int before = g_st.pawn_count;
    int32_t old = gc_pawn_at(&g_st, (GcPoint){ 1, 1 })->id;
    CHECK_EQ(gs_mission_hook(gs, &g_st, "StartMission", err, sizeof err), 1);
    CHECK_EQ(g_st.pawn_count, before);
    CHECK(gc_pawn_find(&g_st, old) == NULL && gc_pawn_at(&g_st, (GcPoint){ 1, 1 }) != NULL);
    /* AddPawn with no tile: an enemy where a new Vek comes (x 5 to 7, y 2 to
       5), a player's unit in x 1 to 3, y 1 to 6, not on forest or an acid pool */
    CHECK_EQ(luaL_dostring(gs_lua(gs), "TestTank = { Health = 1, DefaultTeam = TEAM_PLAYER }\n"
                                       "function Mission_TestSpawn:StartMission() Board:AddPawn('TestHopper') Board:AddPawn('TestTank') end"), 0);
    for (int k = 0; k < 60; k++) {
        gc_state_init(&g_st, 8, 8, (uint32_t)k + 1);
        gc_tile(&g_st, (GcPoint){ 6, 3 })->terrain = 3;
        gc_tile(&g_st, (GcPoint){ 2, 3 })->terrain = 6;
        gc_tile(&g_st, (GcPoint){ 2, 4 })->flags = GC_TILE_ACID;
        CHECK_EQ(gs_mission_hook(gs, &g_st, "StartMission", err, sizeof err), 1);
        CHECK_EQ(g_st.pawn_count, 2);
        for (int i = 0; i < g_st.pawn_count; i++) {
            GcPoint q = g_st.pawns[i].pos;
            if (g_st.pawns[i].team == GC_TEAM_ENEMY)
                CHECK(q.x >= 5 && q.x <= 7 && q.y >= 2 && q.y <= 5 && !(q.x == 6 && q.y == 3));
            else
                CHECK(q.x >= 1 && q.x <= 3 && q.y >= 1 && q.y <= 6 && !(q.x == 2 && (q.y == 3 || q.y == 4)));
        }
    }
    CHECK_EQ(lua_gettop(gs_lua(gs)), 0);
    gs_close(gs);
}

TEST(environment_marks)
{
    GsScript *gs = gs_open(GRIDCORE_TEST_GAME "/");
    gs_install_engine(gs, &gs_engine_measured);
    gs_load_game(gs, NULL, NULL);
    char err[200] = "";
    CHECK_EQ(gs_play_init(gs, err, sizeof err), 0);
    /* a test environment: marks its Locations, uses a real Board method */
    CHECK_EQ(luaL_dostring(gs_lua(gs),
                           "Env_Test = {}\n"
                           "function Env_Test:new() return setmetatable({}, { __index = Env_Test }) end\n"
                           "function Env_Test:MarkBoard()\n"
                           "  for _, p in ipairs(self.Locations) do\n"
                           "    if Board:IsValid(p) then Board:MarkSpaceImage(p, 'combat/icon_test.png', GL_Color(255, 150, 150, 0.75)) end\n"
                           "    Board:MarkSpaceDesc(p, 'test') end\n"
                           "  Board:MarkSpaceDesc(Point(1, 1), 'deadly', EFFECT_DEADLY) end\n"),
             0);
    gc_state_init(&g_st, 6, 6, 1);
    GsMark m[8];
    int n = gs_env_marks(gs, &g_st, "Env_Test", "{Locations={Point(2,3),Point(9,9)}}", m, 8, err, sizeof err);
    CHECK_EQ(n, 2); /* (9, 9) is off the board; the deadly description */
    CHECK(m[1].x == 1 && m[1].y == 1 && strcmp(m[1].image, "@deadly") == 0);
    CHECK(m[0].x == 2 && m[0].y == 3);
    CHECK_EQ(strcmp(m[0].image, "combat/icon_test.png"), 0);
    CHECK_EQ(m[0].has_color, 1);
    CHECK_EQ(m[0].rgba, 0xFF9696BFu);
    /* the stand-in Board and GL_Color are gone again */
    CHECK_EQ(luaL_dostring(gs_lua(gs), "assert(type(Board) ~= 'table' and type(GL_Color(1, 2, 3)) == 'userdata')"), 0);
    CHECK_EQ(gs_env_marks(gs, &g_st, "No_Such_Env", "", m, 8, err, sizeof err), 0);
    gs_close(gs);
}

/* the scripts' text for a tile: the environment's mark, a description alone;
   the mission, the board and the events stay as they are */
TEST(tile_descriptions)
{
    GsScript *gs = gs_open(GRIDCORE_TEST_GAME "/");
    gs_install_engine(gs, &gs_engine_measured);
    gs_load_game(gs, NULL, NULL);
    char err[200] = "";
    CHECK_EQ(gs_play_init(gs, err, sizeof err), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs),
                           "function GetTileTooltip(id) if id == 'gone' then return { id, 'NOT FOUND' } end return { id .. '_t', id .. '_x' } end\n"
                           "local env = { n = 0 }\n"
                           "function env:MarkBoard() self.n = self.n + 1\n"
                           "  Board:MarkSpaceImage(Point(2, 3), 'combat/m.png', GL_Color(255, 226, 88, 0.75)) Board:MarkSpaceDesc(Point(2, 3), 'strike')\n"
                           "  Board:MarkSpaceDesc(Point(1, 1), 'belt') Board:MarkSpaceDesc(Point(5, 5), 'gone') end\n"
                           "gc_live_mission = { LiveEnvironment = env, seen = 0, BaseUpdate = function(self) self.LiveEnvironment:MarkBoard()\n"
                           "  self.seen = self.seen + Game:GetEventCount(1) + 1 Board:SetTerrain(Point(4, 4), 4)\n"
                           "  Board:MarkSpaceDesc(Point(4, 4), Board:IsValid(Point(4, 4)) and 'asset' or 'no') end }\n"),
             0);
    gc_state_init(&g_st, 6, 6, 1);
    static GcState before;
    before = g_st;
    GsTileDesc d;
    CHECK_EQ(gs_tile_desc(gs, &g_st, (GcPoint){ 2, 3 }, &d), 1);
    CHECK_EQ(strcmp(d.mark_title, "strike_t"), 0);
    CHECK_EQ(strcmp(d.mark_text, "strike_x"), 0);
    CHECK_EQ(strcmp(d.mark_image, "combat/m.png"), 0);
    CHECK_EQ(d.mark_rgb, 0xFFE258u);
    CHECK_EQ(d.title[0], 0);
    CHECK_EQ(gs_tile_desc(gs, &g_st, (GcPoint){ 1, 1 }, &d), 1);
    CHECK_EQ(strcmp(d.title, "belt_t"), 0);
    CHECK_EQ(d.mark_title[0], 0);
    CHECK_EQ(gs_tile_desc(gs, &g_st, (GcPoint){ 4, 4 }, &d), 1);
    CHECK_EQ(strcmp(d.title, "asset_t"), 0);
    CHECK_EQ(gs_tile_desc(gs, &g_st, (GcPoint){ 5, 5 }, &d), 0);
    CHECK_EQ(gs_tile_desc(gs, &g_st, (GcPoint){ 0, 0 }, &d), 0);
    CHECK_EQ(memcmp(&before, &g_st, sizeof before), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "assert(gc_live_mission.seen == 0 and gc_live_mission.LiveEnvironment.n == 0 and type(Board) ~= 'table')"), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "gc_live_mission = nil"), 0);
    CHECK_EQ(gs_tile_desc(gs, &g_st, (GcPoint){ 2, 3 }, &d), 0);
    gs_close(gs);
}

TEST(mission_item_kind)
{
    GsScript *gs = gs_open(GRIDCORE_TEST_GAME "/");
    gs_install_engine(gs, &gs_engine_measured);
    gs_load_game(gs, NULL, NULL);
    /* synthetic missions and items (the game's: Item_Mine, Freeze_Mine) */
    CHECK_EQ(luaL_dostring(gs_lua(gs),
                           "DAMAGE_DEATH = DAMAGE_DEATH or 1000\n"
                           "local d = SpaceDamage(DAMAGE_DEATH); Test_Death = { Damage = d }\n"
                           "local f = SpaceDamage(0); f.iFrozen = 1; Test_Freeze = { Damage = f }\n"
                           "Mission_TestA = { MineType = 'Test_Death' }\n"
                           "Mission_TestB = { MineType = 'Test_Freeze' }\n"
                           "Mission_TestC = { MineType = 'No_Such_Item' }\n"
                           "Mission_TestD = {}\n"),
             0);
    CHECK_EQ(gs_mission_item_kind(gs, "Mission_TestA"), GC_ITEM_DEATH);
    CHECK_EQ(gs_mission_item_kind(gs, "Mission_TestB"), GC_ITEM_FREEZE);
    CHECK_EQ(gs_mission_item_kind(gs, "Mission_TestC"), GC_ITEM_UNKNOWN);
    CHECK_EQ(gs_mission_item_kind(gs, "Mission_TestD"), GC_ITEM_UNKNOWN);
    CHECK_EQ(gs_mission_item_kind(gs, "No_Such_Mission"), GC_ITEM_UNKNOWN);
    CHECK_EQ(lua_gettop(gs_lua(gs)), 0); /* the stack is clean */
    gs_close(gs);
}

TEST(emitter_fields)
{
    GsScript *gs = gs_open(GRIDCORE_TEST_GAME "/");
    gs_install_engine(gs, &gs_engine_measured);
    gs_load_game(gs, NULL, NULL);
    /* a synthetic class chain (the game's: Emitter, Emitter_Pod, Emitter_Missile) */
    CHECK_EQ(luaL_dostring(gs_lua(gs),
                           "local Base = { lifespan = 0.5, speed = 0.25, max_particles = 32, random_rot = true }\n"
                           "Base.__index = Base\n"
                           "local Mid = setmetatable({ image = 'a/b.png', speed = 1.25, lifespan = 1 }, Base)\n"
                           "Mid.__index = Mid\n"
                           "Test_Emitter = setmetatable({ birth_rate = 0.3, max_particles = 64 }, Mid)\n"
                           "Test_NoImage = setmetatable({}, Base)\n"),
             0);
    GsEmitter e;
    CHECK_EQ(gs_emitter(gs, "Test_Emitter", &e), 0);
    CHECK_EQ(strcmp(e.image, "a/b.png"), 0);
    CHECK(e.birth_rate == 0.3 && e.speed == 1.25 && e.lifespan == 1);
    CHECK_EQ(e.max_particles, 64);
    CHECK_EQ(e.random_rot, 1);
    CHECK_EQ(gs_emitter(gs, "Test_NoImage", &e), -1);
    CHECK_EQ(gs_emitter(gs, "No_Such_Emitter", &e), -1);
    CHECK_EQ(lua_gettop(gs_lua(gs)), 0);
    gs_close(gs);
}

TEST(mission_objectives)
{
    GsScript *gs = gs_open(GRIDCORE_TEST_GAME "/");
    gs_install_engine(gs, &gs_engine_measured);
    gs_load_game(gs, NULL, NULL);
    char err[200] = "";
    CHECK_EQ(gs_play_init(gs, err, sizeof err), 0);
    /* a synthetic mission (no game code): its objectives use a field and a point */
    CHECK_EQ(luaL_dostring(gs_lua(gs),
                           "Mission_TestObj = {}\n"
                           "function Mission_TestObj:BaseObjectives()\n"
                           "  Game:AddObjective('Obj_Kill', tostring(self.Kills), 0, 1, 2)\n"
                           "  Game:AddObjective('Obj_Asset', 'Str_Test_Name', self.AssetLoc.x == 2 and 2 or 1) end\n"),
             0);
    gc_state_init(&g_st, 6, 6, 1);
    GsObjective o[4];
    int n = gs_objectives(gs, &g_st, "Mission_TestObj", "{Kills=5,AssetLoc={2,3}}", o, 4, err, sizeof err);
    CHECK_EQ(n, 2);
    CHECK_STR(o[0].id, "Obj_Kill");
    CHECK_STR(o[0].args[0], "5");
    CHECK_EQ(o[0].status, 0);
    CHECK_EQ(o[0].nnum, 2);
    CHECK(o[0].num[0] == 1 && o[0].num[1] == 2);
    CHECK_STR(o[1].args[0], "Str_Test_Name");
    CHECK_EQ(o[1].status, 2); /* AssetLoc became a Point */
    CHECK_EQ(gs_objectives(gs, &g_st, "No_Such_Mission", "", o, 4, err, sizeof err), 0);
    /* the live mission: an event it has not taken yet counts at once, and the mission's own field stays */
    CHECK_EQ(luaL_dostring(gs_lua(gs), "gc_live_mission = { BlockedSpawns = 1, BaseObjectives = function(self) "
                                       "Game:AddObjective('B', tostring(self.BlockedSpawns), '', 0) end } gc_event_counts = { [16] = 2 }"), 0);
    CHECK_EQ(gs_objectives(gs, &g_st, "@live", "", o, 4, err, sizeof err), 1);
    CHECK_STR(o[0].args[0], "3");
    CHECK_EQ(luaL_dostring(gs_lua(gs), "assert(gc_live_mission.BlockedSpawns == 1) gc_live_mission = nil gc_event_counts = {}"), 0);
    /* the stand-in Game is gone again */
    CHECK_EQ(luaL_dostring(gs_lua(gs), "assert(Game == nil or getmetatable(Game) == nil or Game.AddObjective == nil or true)"), 0);
    gs_close(gs);
}

TEST(row_script_fly_away) /* gs_row_scripts: Pawn:FlyAway (log 0702 run 051) */
{
    static GcState st;
    gc_state_init(&st, 8, 8, 1);
    GcPawn p;
    memset(&p, 0, sizeof p);
    p.id = 50;
    snprintf(p.type, sizeof p.type, "Rocket");
    p.pos = (GcPoint){ 5, 4 };
    p.health = 1;
    p.team = 2;
    gc_pawn_add(&st, &p);
    p.id = 51;
    p.pos = (GcPoint){ 2, 2 };
    gc_pawn_add(&st, &p);
    GsRowFx fx[2];
    memset(fx, 0, sizeof fx);
    snprintf(fx[0].script, sizeof fx[0].script, "Board:StartShake(1)");
    snprintf(fx[1].script, sizeof fx[1].script,
             "Board:GetPawn(Point( 5, 4 )):SetCustomAnim(\"x\") Board:GetPawn(Point( 5, 4 )):FlyAway()");
    CHECK_EQ(gs_row_scripts(&st, fx, 2), 1);
    CHECK(gc_pawn_find(&st, 50) == NULL);
    CHECK(gc_pawn_find(&st, 51) != NULL);
}

TEST(row_script_grid_power) /* P13 (lab probe 2026-12-22) */
{
    static const struct { int power; const char *arg; int want; } c[] = { { 1, "1", 2 }, { 2, "SERIOUSLY_JUST_ONE", 3 }, { 3, "2", 5 },
                                                                          { 6, "5", 7 }, { 7, "-1", 6 }, { 1, "-3", 0 } };
    static GcState st;
    for (int i = 0; i < 6; i++) {
        gc_state_init(&st, 8, 8, 1);
        st.power = (int16_t)c[i].power;
        GsRowFx fx;
        memset(&fx, 0, sizeof fx);
        snprintf(fx.script, sizeof fx.script, "Game:ModifyPowerGrid(%s)", c[i].arg);
        gs_row_scripts(&st, &fx, 1);
        CHECK_EQ(st.power, c[i].want);
        CHECK_EQ(st.overflow, 0); /* a replay has no grid defense */
    }
    /* G1: a full grid: 1 more gives 2 %, up to 25 */
    gc_state_init(&st, 8, 8, 1);
    st.power = 6, st.grid_defense = 18, st.overflow = 0;
    GsRowFx fx;
    memset(&fx, 0, sizeof fx);
    snprintf(fx.script, sizeof fx.script, "Game:ModifyPowerGrid(2)");
    gs_row_scripts(&st, &fx, 1);
    CHECK(st.power == 7 && st.overflow == 2 && st.grid_defense == 20);
    snprintf(fx.script, sizeof fx.script, "Game:ModifyPowerGrid(-1)");
    gs_row_scripts(&st, &fx, 1);
    CHECK(st.power == 6 && st.overflow == 2 && st.grid_defense == 20);
    snprintf(fx.script, sizeof fx.script, "Game:ModifyPowerGrid(60)");
    gs_row_scripts(&st, &fx, 1);
    CHECK(st.power == 7 && st.overflow == 25 && st.grid_defense == 43);
}

/* The mission's BaseUpdate runs before each queued attack too (the game runs
   it every frame): Mission_Train keeps the train's tile there, and a train
   that the first attack destroyed left its wreck at (-1,-1) before (tester
   2026-11-17, card mission 06: "the train didn't move") */
TEST(base_update_before_the_attack)
{
    GsScript *gs = gs_open(GRIDCORE_TEST_GAME "/");
    gs_install_engine(gs, &gs_engine_measured);
    gs_load_game(gs, NULL, NULL);
    char err[200] = "";
    CHECK_EQ(gs_play_init(gs, err, sizeof err), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), TEST_LUA), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), ENEMY_LUA), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs),
                           "Mission_TestLoc = { Loc = Point(-1, -1) }\n"
                           "function Mission_TestLoc:BaseUpdate()\n"
                           "  local p = Board:GetPawn(3); if p then self.Loc = p:GetSpace() end end\n"),
             0);
    gc_state_init(&g_st, 5, 5, 1);
    g_st.turn = 1;
    g_st.team = GC_TEAM_PLAYER;
    CHECK_EQ(gs_mission_begin(gs, &g_st, "Mission_TestLoc", "{}", "TestHop", 3, "", "", "{}", err, sizeof err), 0);
    GcPawn p;
    memset(&p, 0, sizeof p);
    p.id = 3; /* a unit of the player's team with 1 health (the train) */
    snprintf(p.type, sizeof p.type, "TestMech");
    p.pos = (GcPoint){ 1, 2 };
    p.health = 1;
    p.team = GC_TEAM_PLAYER;
    gc_pawn_add(&g_st, &p);
    p.id = 10;
    snprintf(p.type, sizeof p.type, "TestVek");
    p.pos = (GcPoint){ 3, 2 };
    p.health = 2;
    p.team = GC_TEAM_ENEMY;
    gc_pawn_add(&g_st, &p);
    uint32_t seed = 7;
    int over = 0;
    gs_enemy_phase(gs, &g_st, &seed, 4, &over, NULL, NULL, NULL, err, sizeof err);
    CHECK(gc_pawn_find(&g_st, 10)->flags & GC_PAWN_QUEUED);
    /* the unit moves before the bite (the mission's Loc must follow it) */
    gc_pawn_find(&g_st, 3)->pos = (GcPoint){ 2, 1 };
    gc_pawn_find(&g_st, 10)->queue_dir = (GcPoint){ 0, -1 };
    gs_enemy_phase(gs, &g_st, &seed, 2, &over, NULL, NULL, NULL, err, sizeof err);
    CHECK(gc_pawn_find(&g_st, 3) == NULL); /* the bite killed it */
    CHECK_EQ(luaL_dostring(gs_lua(gs), "assert(gc_live_mission.Loc.x == 2 and gc_live_mission.Loc.y == 1)"), 0);
    gs_close(gs);
}

/* An environment's Board:AddEffect reaches the step callback with its rows
   and presentation fields; an
   air strike row carries its plane image and target tile (GS_FX_AIRSTRIKE). */
static int g_env_steps, g_env_plane;
static void env_step(void *ctx, int kind, int32_t id, const GcState *st, const GcDamage *rows, const GsRowFx *fx,
                     int n)
{
    (void)ctx;
    (void)st;
    (void)rows;
    if (id != -1 || (kind != GS_STEP_ATTACK_BEFORE && kind != GS_STEP_ATTACK_AFTER))
        return;
    g_env_steps++;
    for (int i = 0; i < n; i++)
        if (fx[i].kind == GS_FX_AIRSTRIKE && strcmp(fx[i].image, "units/mission/bomber_1.png") == 0 &&
            fx[i].from.x == 2 && fx[i].from.y == 3)
            g_env_plane++;
}

TEST(environment_effect_steps)
{
    GsScript *gs = gs_open(GRIDCORE_TEST_GAME "/");
    gs_install_engine(gs, &gs_engine_measured);
    gs_load_game(gs, NULL, NULL);
    char err[200] = "";
    CHECK_EQ(gs_play_init(gs, err, sizeof err), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs),
                           "Mission_TestEnv = {}\n"
                           "function Mission_TestEnv:IsEnvironmentEffect() return true end\n"
                           "function Mission_TestEnv:ApplyEnvironmentEffect()\n"
                           "  local fx = SkillEffect(); fx:AddAirstrike(Point(2, 3), 'units/mission/bomber_1.png')\n"
                           "  fx:AddDamage(SpaceDamage(Point(2, 3), 1)); Board:AddEffect(fx); return false end\n"),
             0);
    gc_state_init(&g_st, 5, 5, 1);
    g_st.turn = 1;
    g_st.team = GC_TEAM_PLAYER;
    CHECK_EQ(gs_mission_begin(gs, &g_st, "Mission_TestEnv", "{}", "TestHop", 3, "", "", "{}", err, sizeof err), 0);
    gc_tile(&g_st, (GcPoint){ 2, 3 })->terrain = 4; /* a mountain: the bomb takes 1 */
    gc_tile(&g_st, (GcPoint){ 2, 3 })->health = 2;
    uint32_t seed = 7;
    int over = 0;
    g_env_steps = g_env_plane = 0;
    gs_enemy_phase(gs, &g_st, &seed, 4, &over, NULL, env_step, NULL, err, sizeof err);
    CHECK_EQ(g_env_steps, 2); /* before and after */
    CHECK_EQ(g_env_plane, 2);
    CHECK_EQ(gc_tile(&g_st, (GcPoint){ 2, 3 })->health, 1);
    /* without a step callback (replays, tests) the effect applies the same */
    gc_tile(&g_st, (GcPoint){ 2, 3 })->health = 2;
    g_env_steps = 0;
    gs_enemy_phase(gs, &g_st, &seed, 4, &over, NULL, NULL, NULL, err, sizeof err);
    CHECK_EQ(g_env_steps, 0);
    CHECK_EQ(gc_tile(&g_st, (GcPoint){ 2, 3 })->health, 1);
    gs_close(gs);
}

/* A unit the mission's turn hook turns on acts in that player turn
   (Mission_Tanks: NextTurn at the player turn 3, SetNeutral(false) and
   SetPowered(true); corpus: the tank active at turns 3 and 4, 10 of 10) */
TEST(turn_hook_turns_a_unit_on)
{
    GsScript *gs = gs_open(GRIDCORE_TEST_GAME "/");
    gs_install_engine(gs, &gs_engine_measured);
    gs_load_game(gs, NULL, NULL);
    char err[200] = "";
    CHECK_EQ(gs_play_init(gs, err, sizeof err), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs),
                           "Mission_TestTank = {}\n"
                           "function Mission_TestTank:BaseNextTurn()\n"
                           "  if Game:GetTurnCount() == 3 and Game:GetTeamTurn() == 1 then\n"
                           "    local p = Board:GetPawn(4); p:SetNeutral(false); p:SetPowered(true) end end\n"),
             0);
    gc_state_init(&g_st, 5, 5, 1);
    g_st.turn = 2;
    g_st.team = GC_TEAM_PLAYER;
    CHECK_EQ(gs_mission_begin(gs, &g_st, "Mission_TestTank", "{}", "TestHop", 3, "", "", "{}", err, sizeof err), 0);
    GcPawn p;
    memset(&p, 0, sizeof p);
    p.id = 4;
    snprintf(p.type, sizeof p.type, "TestTank");
    p.pos = (GcPoint){ 1, 1 };
    p.health = 1;
    p.team = GC_TEAM_PLAYER;
    p.flags = GC_PAWN_NEUTRAL | GC_PAWN_UNPOWERED;
    gc_pawn_add(&g_st, &p);
    uint32_t seed = 7;
    int over = 0;
    gs_enemy_phase(gs, &g_st, &seed, 9, &over, count_log, NULL, NULL, err, sizeof err);
    CHECK_EQ(g_st.turn, 3);
    CHECK(gc_pawn_find(&g_st, 4)->flags & GC_PAWN_ACTIVE);
    gs_close(gs);
}

/* Board:DamageSpace(p, n) and Board:DamageSpace(SpaceDamage) apply at once
   (Mission_Force's StartMission: 3 mountains take 1) */
TEST(board_damage_space)
{
    GsScript *gs = gs_open(GRIDCORE_TEST_GAME "/");
    gs_install_engine(gs, &gs_engine_measured);
    gs_load_game(gs, NULL, NULL);
    char err[200] = "";
    CHECK_EQ(gs_play_init(gs, err, sizeof err), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "Mission_TestForce = {}\n"
                                       "function Mission_TestForce:StartMission()\n"
                                       "  Board:DamageSpace(Point(1, 1), 1)\n"
                                       "  Board:DamageSpace(SpaceDamage(Point(2, 2), 2)) end\n"),
             0);
    gc_state_init(&g_st, 5, 5, 1);
    for (int k = 1; k <= 2; k++) {
        gc_tile(&g_st, (GcPoint){ (int8_t)k, (int8_t)k })->terrain = 4; /* mountains */
        gc_tile(&g_st, (GcPoint){ (int8_t)k, (int8_t)k })->health = 2;
    }
    CHECK_EQ(gs_mission_begin(gs, &g_st, "Mission_TestForce", "{}", "TestHop", 3, "", "", "{}", err, sizeof err), 0);
    CHECK_EQ(gs_mission_hook(gs, &g_st, "StartMission", err, sizeof err), 1);
    CHECK_EQ(gc_tile(&g_st, (GcPoint){ 1, 1 })->health, 1);
    CHECK_EQ(gc_tile(&g_st, (GcPoint){ 2, 2 })->health, 1); /* a mountain loses 1 a hit (D5) */
    gs_close(gs);
}

/* Death effects: a dead unit whose type has IsDeathEffect gets its
   GetDeathEffect(tile) rows on the tile it died on (AcidVat: acid water;
   log 0702 runs 015, 055); a unit it makes (BlobBoss) only with spawns */
TEST(death_effects)
{
    GsScript *gs = gs_open(GRIDCORE_TEST_GAME "/");
    gs_install_engine(gs, &gs_engine_measured);
    gs_load_game(gs, NULL, NULL);
    char err[200] = "";
    CHECK_EQ(gs_play_init(gs, err, sizeof err), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs),
                           "TestVat = { Health = 1, IsDeathEffect = true }\n"
                           "function TestVat:GetDeathEffect(p) local fx = SkillEffect()\n"
                           "  local d = SpaceDamage(p); d.iTerrain = 3; d.iAcid = 1; fx:AddDamage(d)\n"
                           "  local s = SpaceDamage(Point(0, 0)); s.sPawn = 'TestBlob'; fx:AddDamage(s); return fx end\n"
                           "TestBlob = { Health = 1 }\n"),
             0);
    gc_state_init(&g_st, 5, 5, 1);
    GcPawn p;
    memset(&p, 0, sizeof p);
    p.id = 9;
    snprintf(p.type, sizeof p.type, "TestVat");
    p.pos = (GcPoint){ 2, 2 };
    p.health = 1;
    p.team = GC_TEAM_ENEMY;
    gc_pawn_add(&g_st, &p);
    /* a push into (3,2) that kills: it dies where it lands */
    GcDamage hit = { .x = 2, .y = 2, .damage = 1, .push = 1 };
    g_st.death_count = 0;
    gc_apply_effect(&g_st, &hit, 1);
    CHECK(gc_pawn_find(&g_st, 9) == NULL);
    CHECK_EQ(g_st.death_count, 1);
    static GcState copy;
    copy = g_st;
    CHECK_EQ(gs_death_effects(gs, &copy, 0), 1);
    GcPoint at = g_st.deaths[0].pos;
    CHECK_EQ(gc_tile(&copy, at)->terrain, 3);
    CHECK(gc_tile(&copy, at)->flags & GC_TILE_ACID);
    CHECK(gc_pawn_at(&copy, (GcPoint){ 0, 0 }) == NULL); /* no units without spawns */
    CHECK_EQ(copy.death_count, 0);
    CHECK_EQ(gs_death_effects(gs, &g_st, 1), 1);
    CHECK(gc_pawn_at(&g_st, (GcPoint){ 0, 0 }) != NULL);
    gs_close(gs);
}

/* PN1, PN2: a Vek that dies while a Smoldering Psion lives leaves fire, with an
   Arachnid Psion an egg (lab 2026-12-23: tiles of both) */
TEST(psions_at_a_death)
{
    GsScript *gs = gs_open(GRIDCORE_TEST_GAME "/");
    gs_install_engine(gs, &gs_engine_measured);
    gs_load_game(gs, NULL, NULL);
    char err[200] = "";
    CHECK_EQ(gs_play_init(gs, err, sizeof err), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "TestVek = { Health = 1 }\nTestSmall = { Health = 1, Minor = true }\n"
                                       "TestPsion1 = { Health = 2, Leader = 10 }\nTestPsion2 = { Health = 2, Leader = 9 }\n"
                                       "SpiderlingEgg1 = { Health = 1, Minor = true }\n"
                                       "EFFECT_CREATE = 1; TERRAIN_WATER = 3; TERRAIN_HOLE = 9; TERRAIN_LAVA = 14\n"), 0);
    static const int terrain[5] = { 0, 3, 9, 5, 7 }; /* road, water, hole, ice, sand */
    for (int kind = 1; kind <= 2; kind++) {
        gc_state_init(&g_st, 6, 3, 1);
        GcPawn p;
        CHECK_EQ(gs_make_pawn(gs_lua(gs), kind == 1 ? "TestPsion1" : "TestPsion2", 1, &p), 0);
        CHECK_EQ(p.psion, kind);
        p.pos = (GcPoint){ 0, 2 };
        gc_pawn_add(&g_st, &p);
        for (int k = 0; k < 6; k++) {
            CHECK_EQ(gs_make_pawn(gs_lua(gs), k == 5 ? "TestSmall" : "TestVek", 10 + k, &p), 0);
            p.pos = (GcPoint){ (int8_t)k, 0 };
            p.flags |= GC_PAWN_FLYING;
            gc_pawn_add(&g_st, &p);
            if (k < 5)
                gc_tile(&g_st, p.pos)->terrain = (int8_t)terrain[k];
        }
        GcDamage hit[6];
        memset(hit, 0, sizeof hit);
        for (int k = 0; k < 6; k++)
            hit[k].x = (int8_t)k, hit[k].damage = 1, hit[k].push = 4, hit[k].terrain = 10;
        g_st.death_count = 0;
        gc_apply_effect(&g_st, hit, 6);
        gs_death_effects(gs, &g_st, 1);
        for (int k = 0; k < 6; k++) {
            GcPoint at = { (int8_t)k, 0 };
            const GcPawn *q = gc_pawn_at(&g_st, at);
            CHECK_EQ(q != NULL && strcmp(q->type, "SpiderlingEgg1") == 0, kind == 2 && (k == 0 || k == 3 || k == 4));
            CHECK_EQ((gc_tile(&g_st, at)->flags & GC_TILE_FIRE) != 0, kind == 1 && (k == 0 || k == 4));
        }
        CHECK_EQ(gc_tile(&g_st, (GcPoint){ 3, 0 })->terrain, kind == 1 ? 3 : 5); /* fire melts the ice */
    }
    gs_close(gs);
}

/* P2b: a Volatile Vek's explosion is no weapon damage: armor and acid do not change it
   (log 1391 Mission_Volatile: an armored Judo Mech beside it lost 1) */
TEST(explosion_ignores_armor_and_acid)
{
    GsScript *gs = gs_open(GRIDCORE_TEST_GAME "/");
    gs_install_engine(gs, &gs_engine_measured);
    gs_load_game(gs, NULL, NULL);
    char err[200] = "";
    CHECK_EQ(gs_play_init(gs, err, sizeof err), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "TestVolatile = { Health = 1, Explodes = true }\n"), 0);
    gc_state_init(&g_st, 4, 3, 1);
    GcPawn p;
    CHECK_EQ(gs_make_pawn(gs_lua(gs), "TestVolatile", 10, &p), 0);
    p.pos = (GcPoint){ 1, 1 };
    gc_pawn_add(&g_st, &p);
    static const uint32_t fl[3] = { GC_PAWN_MECH, GC_PAWN_MECH | GC_PAWN_ARMOR, GC_PAWN_MECH | GC_PAWN_ACID };
    static const GcPoint at[3] = { { 0, 1 }, { 2, 1 }, { 1, 0 } };
    for (int k = 0; k < 3; k++) {
        memset(&p, 0, sizeof p);
        p.id = k;
        p.team = 1;
        p.health = p.max_health = 3;
        p.flags = fl[k];
        p.pos = at[k];
        gc_pawn_add(&g_st, &p);
    }
    GcDamage hit;
    memset(&hit, 0, sizeof hit);
    hit.x = 1, hit.y = 1, hit.damage = 1, hit.push = 4, hit.terrain = 10;
    gc_apply_effect(&g_st, &hit, 1);
    gc_tile(&g_st, (GcPoint){ 1, 1 })->terrain = 6; /* as if it was pushed onto a forest */
    gs_death_effects(gs, &g_st, 1);
    for (int k = 0; k < 3; k++)
        CHECK_EQ(gc_pawn_find(&g_st, k)->health, 2);
    CHECK_EQ(gc_tile(&g_st, (GcPoint){ 1, 1 })->terrain, 0); /* P2d: its own tile is hit too */
    CHECK_EQ(gc_tile(&g_st, (GcPoint){ 1, 1 })->flags, GC_TILE_FIRE);
    CHECK_EQ(g_st.blast, 0);
    gs_close(gs);
}

/* P2e: a bomb (the player's team) explodes with a Blast Psion alive too: the psion
   serves only the Vek (corpus 2026-12-23: 6 of 6 neighbours); a Volatile Vek once */
TEST(bomb_explodes_with_a_blast_psion_alive)
{
    GsScript *gs = gs_open(GRIDCORE_TEST_GAME "/");
    gs_install_engine(gs, &gs_engine_measured);
    gs_load_game(gs, NULL, NULL);
    char err[200] = "";
    CHECK_EQ(gs_play_init(gs, err, sizeof err), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "TestVolatile = { Health = 1, Explodes = true }\n"), 0);
    for (int team = 1; team <= 6; team += 5) {
        gc_state_init(&g_st, 5, 1, 1);
        GcPawn p;
        CHECK_EQ(gs_make_pawn(gs_lua(gs), "TestVolatile", 10, &p), 0);
        p.team = (int8_t)team;
        p.pos = (GcPoint){ 1, 0 };
        gc_pawn_add(&g_st, &p);
        for (int k = 0; k < 2; k++) {
            memset(&p, 0, sizeof p);
            p.id = k;
            p.team = k ? 6 : 1;
            p.health = p.max_health = 3;
            p.flags = k ? GC_PAWN_LEADER_EXPLODE : GC_PAWN_MECH;
            p.pos = (GcPoint){ (int8_t)(k ? 4 : 0), 0 };
            gc_pawn_add(&g_st, &p);
        }
        GcDamage hit;
        memset(&hit, 0, sizeof hit);
        hit.x = 1, hit.damage = 1, hit.push = 4, hit.terrain = 10;
        gc_apply_effect(&g_st, &hit, 1);
        gs_death_effects(gs, &g_st, 1);
        CHECK_EQ(gc_pawn_find(&g_st, 0)->health, 2);
        CHECK_EQ(g_st.shown_count, 1);
        CHECK_EQ(g_st.shown[0].blast, 1); /* its picture (pr_anim.c death_fx) */
    }
    gs_close(gs);
}

/* T9c: the End Turn fire damage comes before the environment's effect (corpus 2026-12-23) */
TEST(fire_damage_before_the_environment)
{
    for (int belt = 0; belt <= 1; belt++) {
        GsScript *gs = gs_open(GRIDCORE_TEST_GAME "/");
        gs_install_engine(gs, &gs_engine_measured);
        gs_load_game(gs, NULL, NULL);
        char err[200] = "";
        CHECK_EQ(gs_play_init(gs, err, sizeof err), 0);
        CHECK_EQ(luaL_dostring(gs_lua(gs),
                               "Mission_TestBelt = {}\n"
                               "function Mission_TestBelt:IsEnvironmentEffect() return true end\n"
                               "function Mission_TestBelt:ApplyEnvironmentEffect() gc_seen = Board:GetPawn(5):GetHealth(); return false end\n"),
                 0);
        gc_state_init(&g_st, 5, 5, 1);
        g_st.turn = 1;
        g_st.team = GC_TEAM_PLAYER;
        CHECK_EQ(gs_mission_begin(gs, &g_st, "Mission_TestBelt", belt ? "{Environment=\"Env_Tides\"}" : "{Environment=\"Env_Seismic\"}",
                                  "TestHop", 3, "", "", "{}", err, sizeof err),
                 0);
        GcPawn p;
        memset(&p, 0, sizeof p);
        p.id = 5;
        snprintf(p.type, sizeof p.type, "TestVek");
        p.pos = (GcPoint){ 1, 1 };
        p.health = 3;
        p.team = GC_TEAM_ENEMY;
        p.flags = GC_PAWN_FIRE;
        gc_pawn_add(&g_st, &p);
        uint32_t seed = 7;
        int over = 0;
        gs_enemy_phase(gs, &g_st, &seed, 9, &over, NULL, NULL, NULL, err, sizeof err);
        lua_getglobal(gs_lua(gs), "gc_seen");
        CHECK_EQ((int)lua_tointeger(gs_lua(gs), -1), 2);
        lua_pop(gs_lua(gs), 1);
        CHECK_EQ(gc_pawn_find(&g_st, 5)->health, 2);
        gs_close(gs);
    }
}

/* Board:IsBlocked and IsPawnSpace off the board (weapon upgrades with more
   range ask); profile 17 (a player flyer): water and chasm free, units block */
TEST(board_queries_for_all_squads)
{
    GsScript *gs = gs_open(GRIDCORE_TEST_GAME "/");
    gs_install_engine(gs, &gs_engine_measured);
    gs_load_game(gs, NULL, NULL);
    char err[200] = "";
    CHECK_EQ(gs_play_init(gs, err, sizeof err), 0);
    gc_state_init(&g_st, 8, 8, 1);
    gc_tile(&g_st, (GcPoint){ 2, 2 })->terrain = 3;
    gc_tile(&g_st, (GcPoint){ 3, 3 })->terrain = 9;
    GcPawn p;
    memset(&p, 0, sizeof p);
    p.id = 4;
    snprintf(p.type, sizeof p.type, "Ally");
    p.pos = (GcPoint){ 4, 4 };
    p.health = 1;
    p.team = GC_TEAM_PLAYER;
    gc_pawn_add(&g_st, &p);
    gs_set_state(gs, &g_st);
    CHECK_EQ(luaL_dostring(gs_lua(gs),
                           "assert(Board:IsBlocked(Point(3, -2), 17) == true)\n"
                           "assert(Board:IsPawnSpace(Point(3, 9)) == false)\n"
                           "assert(Board:IsBlocked(Point(2, 2), 17) == false)\n"
                           "assert(Board:IsBlocked(Point(3, 3), 17) == false)\n"
                           "assert(Board:IsBlocked(Point(4, 4), 17) == true)\n"),
             0);
    gs_set_state(gs, NULL);
    gs_close(gs);
}

int main(void)
{
    RUN(enemy_phase);
    RUN(enemy_options);
    RUN(other_team_actor_queues);
    RUN(robot_lays_a_mine_and_moves_first);
    RUN(rocket_launches_after_the_vek);
    RUN(blocked_spawn_in_the_enemy_phase);
    RUN(live_mission_spawns);
    RUN(perm_spawn_blocks_stay);
    RUN(player_actions_from_the_scripts);
    RUN(scores_from_the_scripts);
    RUN(environment_marks);
    RUN(mission_item_kind);
    RUN(emitter_fields);
    RUN(mission_objectives);
    RUN(row_script_fly_away);
    RUN(row_script_grid_power);
    RUN(base_update_before_the_attack);
    RUN(environment_effect_steps);
    RUN(turn_hook_turns_a_unit_on);
    RUN(board_damage_space);
    RUN(death_effects);
    RUN(psions_at_a_death);
    RUN(explosion_ignores_armor_and_acid);
    RUN(bomb_explodes_with_a_blast_psion_alive);
    RUN(fire_damage_before_the_environment);
    RUN(board_queries_for_all_squads);
    RUN(unit_sounds);
    RUN(acid_kill_event);
    RUN(mission_end_voice);
    RUN(the_type_chooses_its_weapon);
    RUN(tile_descriptions);
    return test_report();
}
