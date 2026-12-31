/* Tests for present/pr_play.c with synthetic scripts (no game code). */
#include <stdlib.h>
#include <string.h>

#include "../test.h"
#include "gs_engine.h"
#include "gs_internal.h"
#include "lauxlib.h"
#include "pr_buttons.h"
#include "pr_hud.h"
#include "pr_play.h"
#include "pr_sound.h"
#include "gc_turn.h"

static const char TEST_LUA[] =
    "TestMech = { MoveSpeed = 2, SkillList = { 'Test_Gun' }, Health = 3 }\n"
    "Test_Gun = {}\n"
    "function Test_Gun:GetTargetArea(p) local r = PointList()\n"
    "  r:push_back(Point(p.x + 1, p.y)); return r end\n"
    "function Test_Gun:GetSkillEffect(p1, p2) local fx = SkillEffect()\n"
    "  fx:AddDamage(SpaceDamage(p2, 2)); return fx end\n";

/* G7 6b: an enemy whose queued bite marks the tile it will hit */
static const char VEK_LUA[] =
    "TestVek = { MoveSpeed = 1, SkillList = { 'Vek_Bite' }, Health = 2 }\n"
    "Vek_Bite = {}\n"
    "function Vek_Bite:GetSkillEffect(p1, p2) local fx = SkillEffect()\n"
    "  fx:AddQueuedDamage(SpaceDamage(p2, 1)); return fx end\n";

static GcState g_st;
static PrPlay g_p;

static void add(int32_t id, const char *type, int x, int y, int team, unsigned flags)
{
    GcPawn p;
    memset(&p, 0, sizeof p);
    p.id = id;
    snprintf(p.type, sizeof p.type, "%s", type);
    p.pos = (GcPoint){ (int8_t)x, (int8_t)y };
    p.health = 3;
    p.max_health = 3;
    p.team = (int8_t)team;
    p.flags = flags;
    gc_pawn_add(&g_st, &p);
}

#define PT(X, Y) ((GcPoint){ (int8_t)(X), (int8_t)(Y) })

/* The next environment marks come one by one in the enemy turn (VM videos
   2026-12-22: lightning, cave: 1.31 s apart), a frame only when one is new. */
TEST(environment_marks_one_by_one)
{
    static PrAnim a;
    static GcState st;
    uint8_t t[GC_BOARD_MAX] = { 0 };
    gc_state_init(&st, 8, 8, 1);
    pr_anim_clear(&a);
    CHECK_EQ(pr_anim_env_plan(&a, &st, t, 1), -1); /* nothing planned yet */
    t[2] = 1u << 3;
    CHECK_EQ(pr_anim_env_plan(&a, &st, t, 1), 0);
    CHECK_EQ(a.f[0].env_off, 3);
    CHECK_EQ(a.f[0].ms, PR_ANIM_ENV_PLAN_MS);
    CHECK_EQ(a.f[0].env_tiles[2], 1u << 3);
    CHECK_EQ(pr_anim_env_plan(&a, &st, t, 0), -1); /* the last call found none */
    t[5] = 1;
    CHECK_EQ(pr_anim_env_plan(&a, &st, t, 0), 1);
    CHECK_EQ(a.f[1].ms, 33); /* the last mark: the Vek go on */
    CHECK_EQ(a.f[1].env_tiles[2], 1u << 3);
    CHECK_EQ(a.f[1].env_tiles[5], 1);
}

/* a two-click weapon: the second area shows beside the first while the cursor
   is on a first tile; after the click the first area goes, the tile is marked
   and its picture stays (game video 2026-12-22 21:39:58) */
TEST(two_click_marks)
{
    GsScript *gs = gs_open(GRIDCORE_TEST_GAME "/");
    gs_install_engine(gs, &gs_engine_measured);
    gs_load_game(gs, NULL, NULL);
    char err[200];
    CHECK_EQ(gs_play_init(gs, err, sizeof err), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "TwoMech = { MoveSpeed = 2, SkillList = { 'Test_Two' }, Health = 3 }\n"
                                       "Test_Two = {}\n"
                                       "function Test_Two:GetTwoClick() return true end\n"
                                       "function Test_Two:GetTargetArea(p) local r = PointList()\n"
                                       "  r:push_back(Point(p.x + 1, p.y)); r:push_back(Point(p.x, p.y + 1)); return r end\n"
                                       "function Test_Two:GetSecondTargetArea(p1, p2) local r = PointList()\n"
                                       "  r:push_back(Point(p2.x + 1, p2.y + 1)); return r end\n"
                                       "function Test_Two:GetSkillEffect(p1, p2) return SkillEffect() end\n"
                                       "function Test_Two:GetFinalEffect(p1, p2, p3) local fx = SkillEffect()\n"
                                       "  fx:AddDamage(SpaceDamage(p3, 2)); return fx end\n"), 0);
    gc_state_init(&g_st, 6, 6, 1);
    g_st.turn = 2;
    g_st.team = GC_TEAM_PLAYER;
    add(1, "TwoMech", 1, 1, GC_TEAM_PLAYER, GC_PAWN_MECH | GC_PAWN_MASSIVE | GC_PAWN_ACTIVE);
    memset(&g_p, 0, sizeof g_p);
    pr_play_begin(&g_p, gs, &g_st);
    CHECK_EQ(pr_play_button(&g_p, GP_A, PT(1, 1)), PR_PLAY_CHANGED);
    CHECK_EQ(pr_play_button(&g_p, GP_R1, PT(1, 1)), PR_PLAY_CHANGED);
    CHECK_EQ(g_p.marks[1 * 6 + 2], PR_MARK_TARGET);
    CHECK_EQ(g_p.marks[2 * 6 + 3], PR_MARK_NONE);
    CHECK_EQ(pr_play_hover(&g_p, PT(2, 1)), 1);
    CHECK_EQ(g_p.marks[2 * 6 + 1], PR_MARK_TARGET); /* the other first tile stays */
    CHECK_EQ(g_p.marks[2 * 6 + 3], PR_MARK_TARGET2);
    CHECK_EQ(pr_play_button(&g_p, GP_A, PT(2, 1)), PR_PLAY_CHANGED);
    CHECK_EQ(g_p.marks[1 * 6 + 2], PR_MARK_FIRST);
    CHECK_EQ(g_p.marks[2 * 6 + 1], PR_MARK_NONE);
    CHECK_EQ(g_p.marks[2 * 6 + 3], PR_MARK_TARGET2);
    CHECK_EQ(pr_play_hover(&g_p, PT(5, 5)), 1); /* off the area: the first click's picture */
    CHECK_EQ(pr_play_hover(&g_p, PT(5, 4)), 0);
    CHECK_EQ(g_p.marks[1 * 6 + 2], PR_MARK_FIRST);
    CHECK_EQ(pr_play_button(&g_p, GP_A, PT(5, 4)), PR_PLAY_NONE); /* no second tile: no shot */
    CHECK_EQ(pr_play_hover(&g_p, PT(3, 2)), 1);
    CHECK_EQ(g_p.marks[2 * 6 + 3], PR_MARK_HURT);
    /* a preview shows the damage to a building also when the grid would resist */
    GcTile *b = &g_p.b.st.tiles[2 * 6 + 3];
    b->terrain = 1, b->flags = GC_TILE_BUILDING, b->health = 3;
    g_p.b.st.grid_defense = 100, g_p.b.st.power = 5;
    pr_play_hover(&g_p, PT(5, 5));
    CHECK_EQ(pr_play_hover(&g_p, PT(3, 2)), 1);
    CHECK(g_p.view.tiles[2 * 6 + 3].health == 1 && g_p.view.power == 3 && b->health == 3 && g_p.b.st.grid_defense == 100);
    gs_close(gs);
}

TEST(select_move_undo_attack_end)
{
    GsScript *gs = gs_open(GRIDCORE_TEST_GAME "/");
    gs_install_engine(gs, &gs_engine_measured);
    gs_load_game(gs, NULL, NULL);
    char err[200];
    CHECK_EQ(gs_play_init(gs, err, sizeof err), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), TEST_LUA), 0);
    gc_state_init(&g_st, 6, 6, 1);
    g_st.turn = 1;
    g_st.team = GC_TEAM_PLAYER;
    add(1, "TestMech", 1, 1, GC_TEAM_PLAYER, GC_PAWN_MECH | GC_PAWN_MASSIVE | GC_PAWN_ACTIVE);
    add(50, "Enemy", 3, 2, GC_TEAM_ENEMY, 0);
    memset(&g_p, 0, sizeof g_p);
    pr_play_begin(&g_p, gs, &g_st);

    CHECK_EQ(pr_play_button(&g_p, GP_A, PT(0, 0)), PR_PLAY_NONE); /* empty tile */
    CHECK_EQ(pr_play_button(&g_p, GP_A, PT(1, 1)), PR_PLAY_CHANGED);
    CHECK_EQ(g_p.sel, 1);
    CHECK(g_p.reach.count > 0);
    CHECK_EQ(g_p.marks[1 * 6 + 1], PR_MARK_SELECTED);
    CHECK_EQ(g_p.marks[1 * 6 + 3], PR_MARK_RANGE); /* (3, 1): 2 tiles away */
    CHECK_EQ(g_p.marks[1 * 6 + 4], PR_MARK_NONE);  /* (4, 1): 3 tiles away */
    /* the move path under the cursor: (1, 1) right to (3, 1) */
    CHECK_EQ(pr_play_hover(&g_p, PT(3, 1)), 1);
    CHECK_EQ(g_p.npath, 2);
    CHECK_EQ(g_p.icons[1 * 6 + 1][0], PR_ICON_MOVE_CAP + 1);
    CHECK_EQ(g_p.icons[1 * 6 + 2][0], PR_ICON_MOVE_LR);
    CHECK_EQ(g_p.icons[1 * 6 + 3][0], PR_ICON_MOVE_HEAD + 1);
    /* (1, 1) to (2, 2): one corner (the search goes along x first or y first) */
    CHECK_EQ(pr_play_hover(&g_p, PT(2, 2)), 1);
    CHECK_EQ(g_p.npath, 2);
    CHECK(g_p.icons[1 * 6 + 2][0] == PR_ICON_MOVE_CORNER + 3 || g_p.icons[2 * 6 + 1][0] == PR_ICON_MOVE_CORNER + 2);
    CHECK_EQ(g_p.icons[2 * 6 + 2][0], PR_ICON_MOVE_HEAD + (g_p.path[0].x == 2 ? 2 : 1));
    CHECK_EQ(pr_play_hover(&g_p, PT(0, 5)), 1); /* out of reach: no path */
    CHECK_EQ(g_p.npath, 0);

    /* A out of reach: no unit is selected (VM lab 2026-12-26) */
    CHECK_EQ(pr_play_button(&g_p, GP_A, PT(0, 5)), PR_PLAY_CHANGED);
    CHECK_EQ(g_p.sel, -1);
    CHECK_EQ(pr_play_button(&g_p, GP_A, PT(1, 1)), PR_PLAY_CHANGED);
    CHECK_EQ(g_p.sel, 1);
    /* an undo with no unit selected selects none */
    CHECK_EQ(pr_play_button(&g_p, GP_A, PT(2, 2)), PR_PLAY_CHANGED);
    CHECK_EQ(pr_play_button(&g_p, GP_B, PT(2, 2)), PR_PLAY_CHANGED);
    CHECK_EQ(pr_play_button(&g_p, GP_L2, PT(2, 2)), PR_PLAY_CHANGED);
    CHECK_EQ(g_p.sel, -1);
    CHECK_EQ(pr_play_button(&g_p, GP_A, PT(1, 1)), PR_PLAY_CHANGED);

    /* move to (2, 2) (2 steps), undo, move again */
    CHECK_EQ(pr_play_button(&g_p, GP_A, PT(2, 2)), PR_PLAY_CHANGED);
    CHECK(gc_pawn_find(&g_p.b.st, 1)->pos.x == 2 && gc_pawn_find(&g_p.b.st, 1)->pos.y == 2);
    CHECK_EQ(pr_play_button(&g_p, GP_L2, PT(2, 2)), PR_PLAY_CHANGED);
    CHECK(gc_pawn_find(&g_p.b.st, 1)->pos.x == 1 && gc_pawn_find(&g_p.b.st, 1)->pos.y == 1);
    CHECK_EQ(g_p.sel, 1);
    CHECK_EQ(pr_play_button(&g_p, GP_A, PT(2, 2)), PR_PLAY_CHANGED);

    /* weapon 1: target area (3, 2) from (2, 2); fire at the enemy */
    /* tester 2026-11-18: R2 is weapon 2 (this mech has one: no weapon chosen), R1 weapon 1 */
    pr_play_button(&g_p, GP_R2, PT(2, 2));
    CHECK_EQ(g_p.weapon, -1);
    CHECK_EQ(pr_play_button(&g_p, GP_R1, PT(2, 2)), PR_PLAY_CHANGED);
    CHECK_EQ(g_p.weapon, 0);
    CHECK_EQ(g_p.marks[2 * 6 + 3], PR_MARK_TARGET);
    CHECK_EQ(pr_play_button(&g_p, GP_A, PT(0, 0)), PR_PLAY_NONE); /* not in the area */
    CHECK_EQ(pr_play_button(&g_p, GP_A, PT(3, 2)), PR_PLAY_CHANGED);
    CHECK_EQ(gc_pawn_find(&g_p.b.st, 50)->health, 1); /* 3 - 2 */
    CHECK_EQ(g_p.sel, -1);
    CHECK_EQ(pr_play_button(&g_p, GP_L2, PT(0, 0)), PR_PLAY_NONE); /* no undo after an attack */
    CHECK_EQ(pr_play_button(&g_p, GP_A, PT(2, 2)), PR_PLAY_CHANGED);   /* the mech has acted */
    CHECK_EQ(g_p.sel, -1);

    /* end the turn: a mech that can still act needs a second press (the
       button blinks); with none left, one press ends it */
    gc_pawn_find(&g_p.b.st, 1)->flags |= GC_PAWN_ACTIVE;
    CHECK_EQ(pr_play_button(&g_p, GP_X, PT(0, 0)), PR_PLAY_CHANGED);
    CHECK_EQ(g_p.confirm_end, 1);
    CHECK_EQ(pr_play_button(&g_p, GP_B, PT(0, 0)), PR_PLAY_CHANGED); /* another button cancels */
    CHECK_EQ(g_p.confirm_end, 0);
    CHECK_EQ(pr_play_button(&g_p, GP_X, PT(0, 0)), PR_PLAY_CHANGED);
    CHECK_EQ(pr_play_button(&g_p, GP_START, PT(0, 0)), PR_PLAY_END_TURN);
    gc_pawn_find(&g_p.b.st, 1)->flags &= ~(uint32_t)GC_PAWN_ACTIVE;
    CHECK_EQ(pr_play_button(&g_p, GP_X, PT(0, 0)), PR_PLAY_END_TURN);
    { /* an action left after the attack (Sidestep): still selected, its move range shows (VM lab 2026-12-26) */
        GcPawn *m = gc_pawn_find(&g_p.b.st, 1);
        m->flags = (m->flags & ~(uint32_t)GC_PAWN_ATTACKED) | GC_PAWN_ACTIVE | GC_PAWN_SIDESTEP;
        gc_pawn_find(&g_p.b.st, 50)->health = 3;
        gs_battle_begin_turn(&g_p.b, NULL);
        CHECK_EQ(pr_play_button(&g_p, GP_A, PT(2, 2)), PR_PLAY_CHANGED);
        CHECK_EQ(pr_play_button(&g_p, GP_R1, PT(2, 2)), PR_PLAY_CHANGED);
        CHECK_EQ(pr_play_button(&g_p, GP_A, PT(3, 2)), PR_PLAY_CHANGED);
        CHECK_EQ(gc_pawn_find(&g_p.b.st, 50)->health, 1);
        CHECK_EQ(g_p.sel, 1);
        CHECK_EQ(g_p.weapon, -1);
        CHECK_EQ(g_p.marks[2 * 6 + 2], PR_MARK_SELECTED);
        CHECK(g_p.reach.count > 0);
    }
    gs_close(gs);
}

/* a charge, an artillery shot, a push and a fire row of queued attacks (still audit 2026-12-22) */
static const char VEK2_LUA[] =
    "TestRam = { MoveSpeed = 1, SkillList = { 'Vek_Ram' }, Health = 2 }\n"
    "Vek_Ram = {}\n"
    "function Vek_Ram:GetSkillEffect(p1, p2) local fx = SkillEffect()\n"
    "  local to = Point(p1.x, p1.y - 2)\n"
    "  fx:AddQueuedCharge(Board:GetSimplePath(p1, to), -1)\n"
    "  local d = SpaceDamage(Point(p1.x, p1.y - 3), 1, 0) fx:AddQueuedDamage(d)\n"
    "  local f = SpaceDamage(p1, 0) f.iFire = 1 fx:AddQueuedDamage(f) return fx end\n"
    "TestLob = { MoveSpeed = 1, SkillList = { 'Vek_Lob' }, Health = 2 }\n"
    "Vek_Lob = {}\n"
    "function Vek_Lob:GetSkillEffect(p1, p2) local fx = SkillEffect()\n"
    "  fx:AddQueuedArtillery(SpaceDamage(p2, 1), 'x.png') return fx end\n";

TEST(queued_charge_lob_and_push)
{
    GsScript *gs = gs_open(GRIDCORE_TEST_GAME "/");
    gs_install_engine(gs, &gs_engine_measured);
    gs_load_game(gs, NULL, NULL);
    char err[200];
    CHECK_EQ(gs_play_init(gs, err, sizeof err), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), VEK2_LUA), 0);
    gc_state_init(&g_st, 6, 6, 1);
    g_st.turn = 2;
    g_st.team = GC_TEAM_PLAYER;
    add(50, "TestRam", 1, 4, GC_TEAM_ENEMY, 0);
    add(51, "TestLob", 5, 5, GC_TEAM_ENEMY, 0);
    CHECK_EQ(gc_queue_attack_at(&g_st, 50, PT(1, 3)), GC_TURN_OK);
    CHECK_EQ(gc_queue_attack_at(&g_st, 51, PT(2, 5)), GC_TURN_OK);
    memset(&g_p, 0, sizeof g_p);
    pr_play_begin(&g_p, gs, &g_st);
    int seen[3] = { 0, 0, 0 };
    for (int k = 0; k < g_p.nqarc; k++) {
        if (g_p.qarc[k].hl == PR_QARC_CHARGE) /* to the tile where it stops */
            seen[0] += g_p.qarc[k].fx == 1 && g_p.qarc[k].fy == 4 && g_p.qarc[k].tx == 1 && g_p.qarc[k].ty == 2;
        else if (g_p.qarc[k].hl == PR_QARC_PUSH) /* upwards, no unit there */
            seen[1] += g_p.qarc[k].fx == 1 && g_p.qarc[k].fy == 1;
        else if (g_p.qarc[k].hl == 0)
            seen[2] += g_p.qarc[k].fx == 5 && g_p.qarc[k].tx == 2 && g_p.qarc[k].ty == 5;
    }
    CHECK_EQ(seen[0], 1);
    CHECK_EQ(seen[1], 1);
    CHECK_EQ(seen[2], 1);
    CHECK_EQ(g_p.danger[1 * 6 + 1], PR_DANGER_HIT);
    CHECK_EQ(g_p.danger[4 * 6 + 1], PR_DANGER_CHANGE); /* only fire: the grey stripes */
    CHECK_EQ(g_p.marks[4 * 6 + 1], PR_MARK_DANGER);
    gs_close(gs);
}

/* what a planned attack shows (End Turn pictures 2026-12-27): the path of a
   unit that is pulled, no dots for a grapple or a laser at the next tile, no
   stripes where it only pushes, heads to the diagonals, the skull */
static const char VEK3_LUA[] =
    "TestPull = { MoveSpeed = 1, SkillList = { 'Vek_Pull' }, Health = 2 }\n"
    "Vek_Pull = {}\n"
    "function Vek_Pull:GetSkillEffect(p1, p2) local fx = SkillEffect()\n"
    "  local far = Point(p1.x, 0)\n"
    "  if self.Near then far = p2 end\n"
    "  fx:AddQueuedProjectile(SpaceDamage(far, 0), 'x')\n"
    "  if far.y < p1.y - 1 then fx:AddQueuedCharge(Board:GetSimplePath(far, Point(p1.x, p1.y - 1)), -1) end\n"
    "  fx:AddQueuedDamage(SpaceDamage(far, 1)) return fx end\n"
    "TestGrab = { MoveSpeed = 1, SkillList = { 'Vek_Grab' }, Health = 2 }\n"
    "Vek_Grab = { Near = true, GetSkillEffect = Vek_Pull.GetSkillEffect }\n"
    "TestRay = { MoveSpeed = 1, SkillList = { 'Vek_Ray' }, Health = 2 }\n"
    "Vek_Ray = {}\n"
    "function Vek_Ray:GetSkillEffect(p1, p2) local fx = SkillEffect()\n"
    "  fx:AddQueuedProjectile(SpaceDamage(Point(p1.x, 0), 1), 'x')\n"
    "  for y = 1, p1.y - 1 do fx:AddQueuedDamage(SpaceDamage(Point(p1.x, y), 2)) end return fx end\n"
    "TestStar = { MoveSpeed = 1, SkillList = { 'Vek_Star' }, Health = 2 }\n"
    "Vek_Star = {}\n"
    "function Vek_Star:GetSkillEffect(p1, p2) local fx = SkillEffect()\n"
    "  fx:AddQueuedDamage(SpaceDamage(Point(p1.x - 1, p1.y - 1), 3))\n"
    "  fx:AddQueuedDamage(SpaceDamage(Point(p1.x + 1, p1.y - 1), 3))\n"
    "  fx:AddQueuedDamage(SpaceDamage(Point(p1.x, p1.y - 1), 0, 0))\n"
    "  fx:AddQueuedDamage(SpaceDamage(p1, 1000)) return fx end\n";

static int icons_on(const PrPlay *p, int icon)
{
    int n = 0;
    for (int i = 0; i < 36; i++)
        for (int k = 0; k < PR_ICON_SLOTS; k++)
            n += p->icons[i][k] == icon;
    return n;
}

TEST(planned_attack_signs)
{
    GsScript *gs = gs_open(GRIDCORE_TEST_GAME "/");
    gs_install_engine(gs, &gs_engine_measured);
    gs_load_game(gs, NULL, NULL);
    char err[200];
    CHECK_EQ(gs_play_init(gs, err, sizeof err), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), VEK3_LUA), 0);
    for (int empty = 0; empty < 2; empty++) {
        gc_state_init(&g_st, 6, 6, 1);
        g_st.turn = 2;
        g_st.team = GC_TEAM_PLAYER;
        add(50, "TestPull", 0, 5, GC_TEAM_ENEMY, 0);
        add(51, "TestGrab", 1, 5, GC_TEAM_ENEMY, 0);
        add(52, "TestRay", 2, 5, GC_TEAM_ENEMY, 0);
        add(53, "TestStar", 4, 3, GC_TEAM_ENEMY, 0);
        if (!empty)
            add(1, "TestWall", 0, 0, GC_TEAM_PLAYER, 0);
        CHECK_EQ(gc_queue_attack_at(&g_st, 50, PT(0, 4)), GC_TURN_OK);
        CHECK_EQ(gc_queue_attack_at(&g_st, 51, PT(1, 4)), GC_TURN_OK);
        CHECK_EQ(gc_queue_attack_at(&g_st, 52, PT(2, 4)), GC_TURN_OK);
        CHECK_EQ(gc_queue_attack_at(&g_st, 53, PT(4, 3)), GC_TURN_OK);
        memset(&g_p, 0, sizeof g_p);
        pr_play_begin(&g_p, gs, &g_st);
        int path = 0, push = 0;
        for (int k = 0; k < g_p.nqarc; k++) {
            path += g_p.qarc[k].hl == (PR_QARC_CHARGE | (empty ? PR_QARC_EMPTY : 0)) && g_p.qarc[k].fy == 0 && g_p.qarc[k].ty == 4;
            push += (g_p.qarc[k].hl & PR_QARC_PUSH) && g_p.qarc[k].fx == 4 && g_p.qarc[k].fy == 2;
        }
        CHECK_EQ(path, 1); /* to the Vek; grey when nobody stands there */
        CHECK_EQ(push, 1);
        CHECK_EQ(icons_on(&g_p, PR_ICON_QARROW), 3);      /* the grapple, the laser, the push */
        CHECK_EQ(icons_on(&g_p, PR_ICON_QSHOT), 0);
        CHECK_EQ(icons_on(&g_p, PR_ICON_QDOT2), 0);
        CHECK_EQ(icons_on(&g_p, PR_ICON_QDIAG), 1);       /* up on the screen */
        CHECK_EQ(icons_on(&g_p, PR_ICON_QDIAG + 3), 1);   /* right */
        CHECK_EQ(icons_on(&g_p, PR_ICON_KILL), 1);        /* without the cursor on it */
        CHECK_EQ(g_p.marks[2 * 6 + 4], PR_MARK_NONE);     /* only pushed */
        CHECK_EQ(g_p.marks[2 * 6 + 3], PR_MARK_DANGER);
    }
    gs_close(gs);
}

/* an enemy's attack about to run (VM videos 2026-12-23): its arc and number
   yellow, its two arrows red, the building's hurt tile and bolts */
TEST(telegraph_as_the_aim)
{
    static PrIcon icons[GC_BOARD_MAX * GC_BOARD_MAX][PR_ICON_SLOTS];
    static uint8_t marks[GC_BOARD_MAX * GC_BOARD_MAX], dmg[GC_BOARD_MAX * GC_BOARD_MAX];
    GsScript *gs = gs_open(GRIDCORE_TEST_GAME "/");
    gs_install_engine(gs, &gs_engine_measured);
    gs_load_game(gs, NULL, NULL);
    char err[200];
    CHECK_EQ(gs_play_init(gs, err, sizeof err), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), VEK2_LUA), 0);
    gc_state_init(&g_st, 6, 6, 1);
    g_st.turn = 2;
    g_st.team = GC_TEAM_PLAYER;
    add(51, "TestLob", 5, 5, GC_TEAM_ENEMY, 0);
    GcTile *t = &g_st.tiles[5 * 6 + 2];
    t->terrain = 1, t->flags |= GC_TILE_BUILDING, t->health = 2;
    CHECK_EQ(gc_queue_attack_at(&g_st, 51, PT(2, 5)), GC_TURN_OK);
    memset(&g_p, 0, sizeof g_p);
    pr_play_begin(&g_p, gs, &g_st);
    memset(dmg, 0, sizeof dmg);
    dmg[5 * 6 + 2] = 1;
    pr_play_queued_view(&g_p, &g_st, marks, icons, -1, NULL);
    CHECK_EQ(marks[5 * 6 + 2], PR_MARK_DANGER);
    CHECK_EQ(pr_play_queued_arcs()->qarc[0].hl, 0);
    pr_play_queued_view(&g_p, &g_st, marks, icons, 51, dmg);
    CHECK_EQ(marks[5 * 6 + 2], PR_MARK_HURT_OWN);
    CHECK_EQ(pr_play_queued_arcs()->nqarc, 1);
    CHECK_EQ(pr_play_queued_arcs()->qarc[0].hl, PR_QARC_HL | PR_QARC_TELE);
    int bolt = 0, number = 0;
    for (int k = 0; k < PR_ICON_SLOTS; k++) {
        bolt += icons[5 * 6 + 2][k] == PR_ICON_POWER;
        number += icons[5 * 6 + 2][k] == (PR_ICON_DAMAGE | PR_ICON_HIGHLIGHT);
    }
    CHECK_EQ(bolt, 1);
    CHECK_EQ(number, 1);
    CHECK_EQ(g_p.marks[5 * 6 + 2], PR_MARK_DANGER); /* the play state is not changed */
    gs_close(gs);
}

TEST(danger_marks)
{
    GsScript *gs = gs_open(GRIDCORE_TEST_GAME "/");
    gs_install_engine(gs, &gs_engine_measured);
    gs_load_game(gs, NULL, NULL);
    char err[200];
    CHECK_EQ(gs_play_init(gs, err, sizeof err), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), TEST_LUA), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), VEK_LUA), 0);
    gc_state_init(&g_st, 6, 6, 1);
    g_st.turn = 2;
    g_st.team = GC_TEAM_PLAYER;
    add(1, "TestMech", 1, 1, GC_TEAM_PLAYER, GC_PAWN_MECH | GC_PAWN_MASSIVE | GC_PAWN_ACTIVE);
    add(50, "TestVek", 3, 3, GC_TEAM_ENEMY, 0);
    CHECK_EQ(gc_queue_attack_at(&g_st, 50, PT(3, 2)), GC_TURN_OK);
    memset(&g_p, 0, sizeof g_p);
    pr_play_begin(&g_p, gs, &g_st);
    CHECK_EQ(g_p.marks[2 * 6 + 3], PR_MARK_DANGER); /* (3, 2) */
    CHECK_EQ(g_p.marks[3 * 6 + 3], PR_MARK_NONE); /* the enemy's own tile: no mark; the board shades every unit's tile */
    /* the queued bite: the arrowhead from the attacker's side (it moves up,
       towards y - 1), no number (as the game) */
    CHECK_EQ(g_p.icons[2 * 6 + 3][0], PR_ICON_QARROW + 0);
    CHECK_EQ(g_p.icons[2 * 6 + 3][1], PR_ICON_NONE);
    /* selecting the mech: its reach covers (3, 2)? no (3 tiles); the danger stays */
    CHECK_EQ(pr_play_button(&g_p, GP_A, PT(1, 1)), PR_PLAY_CHANGED);
    CHECK_EQ(g_p.marks[2 * 6 + 3], PR_MARK_DANGER);
    CHECK_EQ(g_p.danger[2 * 6 + 3], 1); /* the stripes' own mask: drawn over any other mark */
    /* measured (game video 0601_083, 5:30 to 5:42): the cursor on the enemy
       turns its queued attack's arrow yellow; the tile marks stay */
    CHECK_EQ(pr_play_button(&g_p, GP_B, PT(1, 1)), PR_PLAY_CHANGED); /* deselect the mech */
    CHECK_EQ(pr_play_hover(&g_p, PT(3, 3)), 1);
    CHECK_EQ(g_p.marks[2 * 6 + 3], PR_MARK_DANGER);
    CHECK_EQ(g_p.icons[2 * 6 + 3][0], (PR_ICON_QARROW + 0) | PR_ICON_HIGHLIGHT);
    CHECK_EQ(g_p.nlook_tiles, 1); /* the unit on the attack's tile shows its health bar */
    CHECK(g_p.look_tiles[0].x == 3 && g_p.look_tiles[0].y == 2);
    CHECK_EQ(pr_play_hover(&g_p, PT(3, 3)), 0); /* no change: no redraw */
    /* A on the enemy selects it: its move range in green, its tile in red */
    CHECK_EQ(pr_play_button(&g_p, GP_A, PT(3, 3)), PR_PLAY_CHANGED);
    CHECK_EQ(g_p.range_id, 50);
    CHECK(g_p.look_reach.count > 0);
    CHECK_EQ(g_p.marks[3 * 6 + 4], PR_MARK_REACH); /* (4, 3), next to it */
    CHECK_EQ(g_p.marks[3 * 6 + 3], PR_MARK_ENEMY);
    /* the cursor leaves: the arrow is pink again, the selection stays */
    CHECK_EQ(pr_play_hover(&g_p, PT(0, 0)), 1);
    CHECK_EQ(g_p.icons[2 * 6 + 3][0], PR_ICON_QARROW + 0);
    CHECK_EQ(g_p.marks[3 * 6 + 4], PR_MARK_REACH);
    /* B takes the selection away */
    CHECK_EQ(pr_play_button(&g_p, GP_B, PT(0, 0)), PR_PLAY_CHANGED);
    CHECK_EQ(g_p.range_id, -1);
    CHECK_EQ(g_p.marks[3 * 6 + 4], PR_MARK_NONE);
    CHECK_EQ(g_p.marks[3 * 6 + 3], PR_MARK_NONE);
    /* selecting a mech takes an enemy selection away too */
    CHECK_EQ(pr_play_button(&g_p, GP_A, PT(3, 3)), PR_PLAY_CHANGED);
    CHECK_EQ(pr_play_button(&g_p, GP_A, PT(1, 1)), PR_PLAY_CHANGED);
    CHECK_EQ(g_p.range_id, -1);
    gs_close(gs);
}

TEST(no_attack_in_water)
{
    GsScript *gs = gs_open(GRIDCORE_TEST_GAME "/");
    gs_install_engine(gs, &gs_engine_measured);
    gs_load_game(gs, NULL, NULL);
    char err[200];
    CHECK_EQ(gs_play_init(gs, err, sizeof err), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), TEST_LUA), 0);
    gc_state_init(&g_st, 6, 6, 1);
    g_st.turn = 2;
    g_st.team = GC_TEAM_PLAYER;
    gc_tile(&g_st, PT(1, 1))->terrain = 3; /* water */
    add(1, "TestMech", 1, 1, GC_TEAM_PLAYER, GC_PAWN_MECH | GC_PAWN_MASSIVE | GC_PAWN_ACTIVE);
    memset(&g_p, 0, sizeof g_p);
    pr_play_begin(&g_p, gs, &g_st);
    CHECK_EQ(pr_play_button(&g_p, GP_A, PT(1, 1)), PR_PLAY_CHANGED);
    CHECK_EQ(pr_play_button(&g_p, GP_R1, PT(1, 1)), PR_PLAY_CHANGED);
    CHECK_EQ(g_p.weapon, -1);
    CHECK(strstr(g_p.msg, "WATER") != NULL);
    gs_close(gs);
}

TEST(repair) /* tester 2026-11-12: "unable to repair": every mech has Skill_Repair (X) */
{
    GsScript *gs = gs_open(GRIDCORE_TEST_GAME "/");
    gs_install_engine(gs, &gs_engine_measured);
    gs_load_game(gs, NULL, NULL);
    char err[200];
    CHECK_EQ(gs_play_init(gs, err, sizeof err), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), TEST_LUA), 0);
    /* the game's Skill_Repair, reduced: the own tile, damage -1, fire and acid removed */
    CHECK_EQ(luaL_dostring(gs_lua(gs),
                           "Skill_Repair = {}\n"
                           "function Skill_Repair:GetTargetArea(p) local r = PointList(); r:push_back(p); return r end\n"
                           "function Skill_Repair:GetSkillEffect(p1, p2) local fx = SkillEffect()\n"
                           "  local d = SpaceDamage(p2, -1); d.iFire = 2; fx:AddDamage(d); return fx end\n"),
             0);
    gc_state_init(&g_st, 6, 6, 1);
    g_st.turn = 1;
    g_st.team = GC_TEAM_PLAYER;
    add(1, "TestMech", 1, 1, GC_TEAM_PLAYER, GC_PAWN_MECH | GC_PAWN_MASSIVE | GC_PAWN_ACTIVE | GC_PAWN_FIRE);
    gc_pawn_find(&g_st, 1)->health = 1;
    gc_pawn_find(&g_st, 1)->max_health = 3;
    memset(&g_p, 0, sizeof g_p);
    pr_play_begin(&g_p, gs, &g_st);
    CHECK_EQ(pr_play_button(&g_p, GP_A, PT(1, 1)), PR_PLAY_CHANGED); /* select */
    CHECK_EQ(pr_play_button(&g_p, GP_Y, PT(1, 1)), PR_PLAY_CHANGED); /* the repair skill */
    CHECK(strstr(g_p.msg, "NO REPAIR") == NULL);
    pr_play_hover(&g_p, PT(1, 1));
    CHECK_EQ(g_p.marks[1 * 6 + 1], PR_MARK_REPAIR);
    CHECK_EQ(pr_play_button(&g_p, GP_A, PT(1, 1)), PR_PLAY_CHANGED); /* on its own tile */
    const GcPawn *m = gc_pawn_find(&g_p.b.st, 1);
    CHECK_EQ(m->health, 2);
    CHECK_EQ(m->flags & GC_PAWN_FIRE, 0);
    gs_close(gs);
}

/* a weapon that can aim at its own tile (Repulse): that tile keeps the green
   edge on the orange (VM lab 2026-12-26) */
TEST(own_tile_is_a_target)
{
    GsScript *gs = gs_open(GRIDCORE_TEST_GAME "/");
    gs_install_engine(gs, &gs_engine_measured);
    gs_load_game(gs, NULL, NULL);
    char err[200];
    CHECK_EQ(gs_play_init(gs, err, sizeof err), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), TEST_LUA), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "function Test_Gun:GetTargetArea(p) local r = PointList()\n"
                                       "  r:push_back(p); r:push_back(Point(p.x + 1, p.y)); return r end\n"
                                       "function Test_Gun:GetSkillEffect(p1, p2) local fx = SkillEffect()\n"
                                       "  fx:AddDamage(SpaceDamage(Point(p1.x + 1, p1.y), 0)); return fx end\n"),
             0);
    gc_state_init(&g_st, 6, 6, 1);
    g_st.turn = 1;
    g_st.team = GC_TEAM_PLAYER;
    add(1, "TestMech", 1, 1, GC_TEAM_PLAYER, GC_PAWN_MECH | GC_PAWN_MASSIVE | GC_PAWN_ACTIVE);
    memset(&g_p, 0, sizeof g_p);
    pr_play_begin(&g_p, gs, &g_st);
    CHECK_EQ(pr_play_button(&g_p, GP_A, PT(1, 1)), PR_PLAY_CHANGED);
    CHECK_EQ(g_p.marks[1 * 6 + 1], PR_MARK_SELECTED);
    CHECK_EQ(pr_play_button(&g_p, GP_R1, PT(1, 1)), PR_PLAY_CHANGED); /* arm */
    CHECK_EQ(g_p.marks[1 * 6 + 1], PR_MARK_REPAIR);
    pr_play_hover(&g_p, PT(2, 1));
    CHECK_EQ(g_p.marks[1 * 6 + 1], PR_MARK_REPAIR);
    gs_close(gs);
}

TEST(reset_turn)
{
    GsScript *gs = gs_open(GRIDCORE_TEST_GAME "/");
    gs_install_engine(gs, &gs_engine_measured);
    gs_load_game(gs, NULL, NULL);
    char err[200];
    CHECK_EQ(gs_play_init(gs, err, sizeof err), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), TEST_LUA), 0);
    gc_state_init(&g_st, 6, 6, 1);
    g_st.turn = 1;
    g_st.team = GC_TEAM_PLAYER;
    add(1, "TestMech", 1, 1, GC_TEAM_PLAYER, GC_PAWN_MECH | GC_PAWN_MASSIVE | GC_PAWN_ACTIVE);
    add(50, "Enemy", 3, 2, GC_TEAM_ENEMY, 0);
    memset(&g_p, 0, sizeof g_p);
    pr_play_begin(&g_p, gs, &g_st);
    CHECK_EQ(pr_play_button(&g_p, GP_SELECT, PT(0, 0)), PR_PLAY_CHANGED); /* nothing done yet */
    CHECK(strstr(g_p.msg, "NOTHING") != NULL);
    /* move, attack, then reset: Select twice (the game asks first) */
    CHECK_EQ(pr_play_button(&g_p, GP_A, PT(1, 1)), PR_PLAY_CHANGED);
    CHECK_EQ(pr_play_button(&g_p, GP_A, PT(2, 2)), PR_PLAY_CHANGED);
    CHECK_EQ(pr_play_button(&g_p, GP_R1, PT(2, 2)), PR_PLAY_CHANGED);
    CHECK_EQ(pr_play_button(&g_p, GP_A, PT(3, 2)), PR_PLAY_CHANGED);
    CHECK_EQ(gc_pawn_find(&g_p.b.st, 50)->health, 1);
    CHECK_EQ(pr_play_button(&g_p, GP_SELECT, PT(0, 0)), PR_PLAY_CHANGED);
    CHECK_EQ(gc_pawn_find(&g_p.b.st, 50)->health, 1); /* asked, not done */
    CHECK_EQ(pr_play_button(&g_p, GP_SELECT, PT(0, 0)), PR_PLAY_CHANGED);
    CHECK_EQ(gc_pawn_find(&g_p.b.st, 50)->health, 3); /* back to the turn's start */
    CHECK(gc_pawn_find(&g_p.b.st, 1)->pos.x == 1 && gc_pawn_find(&g_p.b.st, 1)->pos.y == 1);
    /* once per battle: the next turn has no reset */
    pr_play_begin(&g_p, gs, &g_p.b.st);
    CHECK_EQ(pr_play_button(&g_p, GP_A, PT(1, 1)), PR_PLAY_CHANGED);
    CHECK_EQ(pr_play_button(&g_p, GP_A, PT(2, 2)), PR_PLAY_CHANGED);
    CHECK_EQ(pr_play_button(&g_p, GP_SELECT, PT(0, 0)), PR_PLAY_CHANGED);
    CHECK(strstr(g_p.msg, "USED") != NULL);
    gs_close(gs);
}

TEST(attack_preview)
{
    GsScript *gs = gs_open(GRIDCORE_TEST_GAME "/");
    gs_install_engine(gs, &gs_engine_measured);
    gs_load_game(gs, NULL, NULL);
    char err[200];
    CHECK_EQ(gs_play_init(gs, err, sizeof err), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), TEST_LUA), 0);
    gc_state_init(&g_st, 6, 6, 1);
    g_st.turn = 1;
    g_st.team = GC_TEAM_PLAYER;
    add(1, "TestMech", 2, 2, GC_TEAM_PLAYER, GC_PAWN_MECH | GC_PAWN_MASSIVE | GC_PAWN_ACTIVE);
    add(50, "Enemy", 3, 2, GC_TEAM_ENEMY, 0);
    memset(&g_p, 0, sizeof g_p);
    pr_play_begin(&g_p, gs, &g_st);
    CHECK_EQ(pr_play_hover(&g_p, PT(3, 2)), 1); /* no weapon: no preview; the enemy under the cursor is looked at */
    CHECK(!g_p.preview);
    CHECK_EQ(g_p.look_id, 50);
    CHECK_EQ(pr_play_button(&g_p, GP_A, PT(2, 2)), PR_PLAY_CHANGED);
    CHECK_EQ(pr_play_button(&g_p, GP_R1, PT(2, 2)), PR_PLAY_CHANGED);
    CHECK_EQ(pr_play_hover(&g_p, PT(2, 2)), 1); /* not in the target area; the look at the enemy ends (a weapon is armed) */
    CHECK_EQ(g_p.look_id, -1);
    CHECK_EQ(pr_play_hover(&g_p, PT(2, 2)), 0);
    CHECK(pr_play_state(&g_p) == &g_p.b.st);
    /* on the target: the board of before (the game draws no result yet), the
       health after the attack in hp_after */
    CHECK_EQ(pr_play_hover(&g_p, PT(3, 2)), 1);
    CHECK_EQ(pr_play_hover(&g_p, PT(3, 2)), 0); /* the same tile: no change */
    CHECK(pr_play_state(&g_p) == &g_p.shown);
    CHECK_EQ(gc_pawn_find(&g_p.shown, 50)->health, 3);
    CHECK_EQ(g_p.hp_after[0], 1);
    CHECK_EQ(gc_pawn_find(&g_p.view, 50)->health, 1);
    CHECK_EQ(gc_pawn_find(&g_p.b.st, 50)->health, 3);
    CHECK_EQ(g_p.marks[2 * 6 + 3], PR_MARK_HURT);
    CHECK_EQ(g_p.marks[2 * 6 + 2], PR_MARK_SELECTED); /* the aiming mech's tile in green (battle clips 2026-12-19) */
    CHECK(strstr(g_p.msg, "Enemy 3>1") != NULL);
    CHECK_EQ(g_p.icons[2 * 6 + 3][0], (PR_ICON_DAMAGE + 1) | PR_ICON_HIGHLIGHT); /* damage_2 on the target */
    CHECK_EQ(g_p.icons[2 * 6 + 3][1], PR_ICON_NONE);
    CHECK_EQ(pr_play_boosted(&g_p), 0);
    gc_pawn_find(&g_p.b.st, 1)->boosted = 1; /* a boosted attacker's number: one more (VM lab 2026-12-26) */
    pr_play_hover(&g_p, PT(2, 2));
    CHECK_EQ(pr_play_hover(&g_p, PT(3, 2)), 1);
    CHECK_EQ(pr_play_boosted(&g_p), 1);
    CHECK_EQ(g_p.icons[2 * 6 + 3][0], (PR_ICON_DAMAGE + 2) | PR_ICON_HIGHLIGHT);
    gc_pawn_find(&g_p.b.st, 1)->boosted = 0;
    pr_play_hover(&g_p, PT(2, 2));
    pr_play_hover(&g_p, PT(3, 2));
    /* the health the attack takes blinks: from 1 to 3 */
    CHECK(g_p.nhp == 1 && g_p.hp_ids[0] == 50 && g_p.hp_before[0] == 3);
    /* a target that the attack destroys: its whole bar blinks, no skull
 */
    gc_pawn_find(&g_p.b.st, 50)->health = 2;
    CHECK_EQ(pr_play_hover(&g_p, PT(0, 0)), 1);
    CHECK_EQ(pr_play_hover(&g_p, PT(3, 2)), 1);
    CHECK(g_p.icons[2 * 6 + 3][0] != PR_ICON_KILL && g_p.icons[2 * 6 + 3][1] != PR_ICON_KILL &&
          g_p.icons[2 * 6 + 3][2] != PR_ICON_KILL);
    CHECK(g_p.nhp == 1 && g_p.hp_ids[0] == 50 && g_p.hp_before[0] == 2);
    CHECK_EQ(g_p.hp_after[0], 0); /* the whole bar blinks, though the preview keeps it at 1 to show it */
    gc_pawn_find(&g_p.b.st, 50)->health = 3;
    /* away from the target: back to the play state */
    CHECK_EQ(pr_play_hover(&g_p, PT(0, 0)), 1);
    CHECK(pr_play_state(&g_p) == &g_p.b.st);
    CHECK_EQ(g_p.marks[2 * 6 + 3], PR_MARK_TARGET);
    /* fire: the same result as the preview */
    /* a Shell psion (LEADER_ARMOR) of the target's team: the damage_armor
       badge behind the lowered number; a shield, ice, acid:
       their badges (VM videos 2026-12-23) */
    {
        GcPawn ps;
        memset(&ps, 0, sizeof ps);
        ps.id = 60;
        snprintf(ps.type, sizeof ps.type, "Psion");
        ps.pos = PT(5, 5);
        ps.health = 2;
        ps.team = GC_TEAM_ENEMY;
        ps.flags = GC_PAWN_LEADER_ARMOR;
        gc_pawn_add(&g_p.b.st, &ps);
    }
    CHECK_EQ(pr_play_hover(&g_p, PT(3, 2)), 1);
    CHECK_EQ(g_p.icons[2 * 6 + 3][0], PR_ICON_ARMOR);
    CHECK_EQ(g_p.icons[2 * 6 + 3][1], PR_ICON_DAMAGE | PR_ICON_HIGHLIGHT); /* 2, armor takes 1 */
    gc_pawn_find(&g_p.b.st, 50)->flags |= GC_PAWN_SHIELD;
    CHECK_EQ(pr_play_hover(&g_p, PT(0, 0)), 1);
    CHECK_EQ(pr_play_hover(&g_p, PT(3, 2)), 1);
    CHECK_EQ(g_p.icons[2 * 6 + 3][0], PR_ICON_SHIELD); /* its 0 is in the picture: no number */
    CHECK((g_p.icons[2 * 6 + 3][1] & ~PR_ICON_HIGHLIGHT) != PR_ICON_DAMAGE + 1);
    gc_pawn_find(&g_p.b.st, 50)->flags &= ~(uint32_t)GC_PAWN_SHIELD;
    gc_pawn_find(&g_p.b.st, 50)->flags |= GC_PAWN_FROZEN | GC_PAWN_ACID;
    CHECK_EQ(pr_play_hover(&g_p, PT(0, 0)), 1);
    CHECK_EQ(pr_play_hover(&g_p, PT(3, 2)), 1);
    CHECK_EQ(g_p.icons[2 * 6 + 3][0], PR_ICON_ICE);
    gc_pawn_find(&g_p.b.st, 50)->flags &= ~(uint32_t)GC_PAWN_FROZEN;
    CHECK_EQ(pr_play_hover(&g_p, PT(0, 0)), 1);
    CHECK_EQ(pr_play_hover(&g_p, PT(3, 2)), 1);
    CHECK_EQ(g_p.icons[2 * 6 + 3][0], PR_ICON_ACID_HIT); /* acid cancels the armor and doubles the hit */
    CHECK_EQ(g_p.icons[2 * 6 + 3][1], (PR_ICON_DAMAGE + 3) | PR_ICON_HIGHLIGHT);
    gc_pawn_find(&g_p.b.st, 50)->flags &= ~(uint32_t)GC_PAWN_ACID;
    gc_pawn_find(&g_p.b.st, 60)->health = 0; /* the psion dead: no icon */
    CHECK_EQ(pr_play_hover(&g_p, PT(0, 0)), 1);
    CHECK_EQ(pr_play_hover(&g_p, PT(3, 2)), 1);
    CHECK_EQ(g_p.icons[2 * 6 + 3][1], PR_ICON_NONE);
    CHECK_EQ(pr_play_hover(&g_p, PT(3, 2)), 0);
    CHECK_EQ(pr_play_button(&g_p, GP_A, PT(3, 2)), PR_PLAY_CHANGED);
    CHECK_EQ(g_p.preview, 0);
    CHECK_EQ(gc_pawn_find(&g_p.b.st, 50)->health, 1);
    gs_close(gs);
}

/* tester 2026-11-17: killing a unit that explodes (Explodes = true: 1 damage
   to the adjacent tiles) must show the building it will damage */
TEST(preview_shows_a_death_explosion)
{
    GsScript *gs = gs_open(GRIDCORE_TEST_GAME "/");
    gs_install_engine(gs, &gs_engine_measured);
    gs_load_game(gs, NULL, NULL);
    char err[200];
    CHECK_EQ(gs_play_init(gs, err, sizeof err), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), TEST_LUA), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "Boomer = { Health = 1, Explodes = true }"), 0);
    gc_state_init(&g_st, 6, 6, 1);
    g_st.turn = 1;
    g_st.team = GC_TEAM_PLAYER;
    add(1, "TestMech", 2, 2, GC_TEAM_PLAYER, GC_PAWN_MECH | GC_PAWN_MASSIVE | GC_PAWN_ACTIVE);
    add(50, "Boomer", 3, 2, GC_TEAM_ENEMY, 0);
    gc_pawn_find(&g_st, 50)->health = 1;
    GcTile *bt = gc_tile(&g_st, PT(4, 2));
    bt->terrain = 1;
    bt->health = 2;
    bt->flags |= GC_TILE_BUILDING;
    memset(&g_p, 0, sizeof g_p);
    pr_play_begin(&g_p, gs, &g_st);
    CHECK_EQ(pr_play_button(&g_p, GP_A, PT(2, 2)), PR_PLAY_CHANGED);
    CHECK_EQ(pr_play_button(&g_p, GP_R1, PT(2, 2)), PR_PLAY_CHANGED);
    CHECK_EQ(pr_play_hover(&g_p, PT(3, 2)), 1);
    CHECK_EQ(gc_tile(&g_p.view, PT(4, 2))->health, 1); /* the explosion hit it */
    CHECK_EQ(g_p.marks[2 * 6 + 4], PR_MARK_HURT_OWN); /* a building of ours: the pink tile (preview recordings 2026-12-22) */
    CHECK_EQ(g_p.icons[2 * 6 + 4][0], (PR_ICON_DAMAGE + 0) | PR_ICON_HIGHLIGHT); /* damage_1 */
    gs_close(gs);
}

static PrAnim g_anim;

TEST(anim_move_attack_timing)
{
    gc_state_init(&g_st, 5, 5, 1);
    add(1, "TestMech", 0, 0, GC_TEAM_PLAYER, GC_PAWN_MECH);
    add(2, "Other", 1, 1, GC_TEAM_ENEMY, 0);
    g_st.tiles[0 * 5 + 1].terrain = 4; /* a mountain at (1, 0) */
    pr_anim_clear(&g_anim);
    /* (0, 0) to (2, 0): (1, 0) is a mountain and (1, 1) has a pawn: around by (0, 1), (0, 2), (1, 2), (2, 2), (2, 1) */
    pr_anim_move(&g_anim, &g_st, 1, PT(2, 0));
    CHECK_EQ(g_anim.n, 6);
    const GcPawn *m = gc_pawn_find(&g_anim.f[0].st, 1);
    CHECK(m->pos.x == 0 && m->pos.y == 1);
    /* each step glides from the tile before: (0, 0) is (0, -1) away from (0, 1) */
    CHECK_EQ(g_anim.f[0].nslide, 1);
    CHECK(g_anim.f[0].slide[0].id == 1 && g_anim.f[0].slide[0].dx == 0 && g_anim.f[0].slide[0].dy == -1);
    CHECK(g_anim.f[5].slide[0].dx == 0 && g_anim.f[5].slide[0].dy == 1);
    /* no turn while walking (not measured) */
    CHECK(g_anim.f[0].face_dx == 0 && g_anim.f[5].face_dx == 0);
    m = gc_pawn_find(&g_anim.f[5].st, 1);
    CHECK(m->pos.x == 2 && m->pos.y == 0);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->pos.x, 0); /* the source state is unchanged */
    /* flying: straight over the mountain */
    gc_pawn_find(&g_st, 1)->flags |= GC_PAWN_FLYING;
    pr_anim_clear(&g_anim);
    pr_anim_move(&g_anim, &g_st, 1, PT(2, 0));
    CHECK_EQ(g_anim.n, 2);
    /* a jumper (Leaper): straight to its landing tile, not around (tester
       2026-11-28: a Leaper seemed to move 10 to 15 tiles) */
    gc_pawn_find(&g_st, 1)->flags &= ~(uint32_t)GC_PAWN_FLYING;
    gc_pawn_find(&g_st, 1)->flags |= GC_PAWN_JUMPER;
    pr_anim_clear(&g_anim);
    pr_anim_move(&g_anim, &g_st, 1, PT(2, 0));
    CHECK_EQ(g_anim.n, 1); /* one glide from the start tile */
    CHECK_EQ(gc_pawn_find(&g_anim.f[0].st, 1)->pos.x, 2);
    CHECK(g_anim.f[0].slide[0].dx == -2 && g_anim.f[0].slide[0].dy == 0);
    CHECK(g_anim.f[0].slide[0].hop == 3 && g_anim.f[0].ms == PR_ANIM_LEAP_MS); /* VM video 2026-12-23 10:06:14 */
    CHECK(pr_anim_leaps(&g_anim.f[0], 1) && !pr_anim_leaps(&g_anim.f[0], 2));
    gc_pawn_find(&g_st, 1)->flags &= ~(uint32_t)GC_PAWN_JUMPER;
    gc_pawn_find(&g_st, 1)->flags |= GC_PAWN_FLYING;
    /* an attack: 7 frames (3 flashes, the result, its hold), the hit tile marked; nothing changed: no frame */
    static GcState after;
    after = g_st;
    gc_pawn_find(&after, 2)->health = 1;
    gc_pawn_find(&after, 1)->flags &= ~(uint32_t)GC_PAWN_ACTIVE; /* turn flags are not a hit */
    pr_anim_clear(&g_anim);
    pr_anim_attack(&g_anim, &g_st, &after);
    CHECK_EQ(g_anim.n, 7);
    CHECK_EQ(g_anim.f[5].nslide, 0); /* nothing pushed */
    CHECK_EQ(g_anim.f[0].marks[1 * 5 + 1], PR_MARK_HIT);
    CHECK_EQ(g_anim.f[0].marks[0], PR_MARK_NONE);
    CHECK_EQ(g_anim.f[1].marks[1 * 5 + 1], PR_MARK_NONE);
    CHECK_EQ(gc_pawn_find(&g_anim.f[4].st, 2)->health, 3);
    CHECK_EQ(gc_pawn_find(&g_anim.f[5].st, 2)->health, 1);
    pr_anim_clear(&g_anim);
    pr_anim_attack(&g_anim, &g_st, &g_st);
    CHECK_EQ(g_anim.n, 0);
    /* timing: frames of 100 and 50 ms from the first call */
    pr_anim_add(&g_anim, &g_st, NULL, 100);
    pr_anim_add(&g_anim, &after, NULL, 50);
    CHECK(pr_anim_frame(&g_anim, 1000) == &g_anim.f[0]);
    CHECK(pr_anim_frame(&g_anim, 1099) == &g_anim.f[0]);
    CHECK(pr_anim_frame(&g_anim, 1100) == &g_anim.f[1]);
    CHECK(pr_anim_frame(&g_anim, 1150) == NULL);
    CHECK_EQ(g_anim.n, 0);
}

static int fake_length(void *ctx, const char *name)
{
    (void)ctx;
    return strcmp(name, "explo_test") == 0 ? 400 : strcmp(name, "pawn_death:Other") == 0 ? 1120 : strcmp(name, "Splash") == 0 ? 600 : -1;
}

/* after a resisted hit the next attack waits 1.96 s from the hit */
TEST(a_resisted_hit_waits)
{
    gc_state_init(&g_st, 6, 6, 1);
    add(1, "TestMech", 0, 2, GC_TEAM_PLAYER, GC_PAWN_MECH);
    g_st.tiles[2 * 6 + 3].terrain = 1, g_st.tiles[2 * 6 + 3].flags |= GC_TILE_BUILDING, g_st.tiles[2 * 6 + 3].health = 1;
    static GcState after;
    GcDamage rows[1];
    GsRowFx fx[1];
    memset(rows, 0, sizeof rows);
    memset(fx, 0, sizeof fx);
    rows[0].x = 3, rows[0].y = 2, rows[0].damage = 1, rows[0].push = 4;
    int ms[2];
    for (int k = 0; k < 2; k++) {
        after = g_st;
        after.nresist = (uint8_t)k;
        after.resist[0] = PT(3, 2);
        pr_anim_clear(&g_anim);
        pr_anim_attack_fx(&g_anim, &g_st, &after, PT(0, 2), rows, fx, 1);
        ms[k] = 0;
        for (int i = 0; i < g_anim.n; i++)
            ms[k] += g_anim.f[i].ms;
    }
    CHECK(ms[1] >= PR_ANIM_RESIST_MS);
    CHECK(ms[1] > ms[0]);
}

TEST(anim_attack_fx)
{
    gc_state_init(&g_st, 6, 6, 1);
    add(1, "TestMech", 0, 2, GC_TEAM_PLAYER, GC_PAWN_MECH);
    add(2, "Other", 3, 2, GC_TEAM_ENEMY, 0);
    static GcState after;
    after = g_st;
    gc_pawn_find(&after, 2)->health = 1;
    GcDamage rows[1];
    memset(rows, 0, sizeof rows);
    rows[0].x = 3;
    rows[0].y = 2;
    rows[0].damage = 2;
    GsRowFx fx[1];
    memset(fx, 0, sizeof fx);
    fx[0].kind = GS_FX_PROJECTILE;
    fx[0].from = PT(-1, -1);
    snprintf(fx[0].image, sizeof fx[0].image, "effects/shot_test");
    snprintf(fx[0].anim, sizeof fx[0].anim, "explo_test");
    pr_anim_set_length(fake_length, NULL);
    gc_pawn_find(&after, 2)->pos = PT(4, 2); /* pushed one tile */
    pr_anim_clear(&g_anim);
    pr_anim_attack_fx(&g_anim, &g_st, &after, PT(0, 2), rows, fx, 1);
    /* 9 flight frames (3 tiles, 83 ms a tile, 28 ms a frame, gliding from the
       start tile along +x: the _R image; tester 2026-11-18), the impact with
       the push's glide at once (measured 2026-12-21), its hold */
    const int F = 9;
    CHECK_EQ(g_anim.n, F + 2);
    CHECK_EQ(g_anim.f[0].nfx, 1);
    CHECK_EQ(strcmp(g_anim.f[0].fx[0].name, "effects/shot_test_R.png"), 0);
    CHECK(g_anim.f[0].fx[0].at.x == 0 && g_anim.f[0].fx[0].dx > 0); /* anchored on the start, moved on */
    CHECK(g_anim.f[F - 1].fx[0].dx > g_anim.f[0].fx[0].dx);
    CHECK_EQ(g_anim.f[0].ms, 28);
    CHECK_EQ(g_anim.f[F].fx[0].kind, PR_ANIM_FX_ANIM);
    CHECK_EQ(strcmp(g_anim.f[F].fx[0].name, "explo_test"), 0);
    CHECK_EQ(g_anim.f[F].marks[2 * 6 + 3], PR_MARK_NONE); /* no tile marks */
    CHECK_EQ(gc_pawn_find(&g_anim.f[F - 1].st, 2)->health, 3);
    CHECK_EQ(gc_pawn_find(&g_anim.f[F].st, 2)->health, 1);
    CHECK_EQ(g_anim.f[F].nslide, 1); /* the pushed pawn glides from (3, 2) */
    CHECK(g_anim.f[F].slide[0].id == 2 && g_anim.f[F].slide[0].dx == -1 && g_anim.f[F].slide[0].dy == 0);
    CHECK_EQ(g_anim.f[F].ms, PR_ANIM_PUSH_MS); /* the game's push glide (burst 033024_8) */
    CHECK_EQ(g_anim.f[F + 1].nslide, 0);
    CHECK_EQ(g_anim.f[F].nfx, 1); /* nobody died */
    /* the whole attack after the flight: the game's measured length */
    CHECK_EQ(g_anim.f[F].ms + g_anim.f[F + 1].ms, PR_ANIM_SETTLE_MS);
    /* a pawn the attack destroys (no push): its death animation on its tile, the last frame as long */
    rows[0].push = 4;
    gc_pawn_find(&after, 2)->pos = PT(3, 2);
    gc_pawn_find(&after, 2)->health = 0;
    pr_anim_clear(&g_anim);
    pr_anim_attack_fx(&g_anim, &g_st, &after, PT(0, 2), rows, fx, 1);
    /* the strip starts with the impact (held: the corpse stays), the pawn hidden there */
    CHECK_EQ(g_anim.n, F + 1);
    CHECK_EQ(g_anim.f[F].nfx, 2);
    CHECK_EQ(g_anim.f[F].fx[1].kind, PR_ANIM_FX_HOLD);
    CHECK_EQ(strcmp(g_anim.f[F].fx[1].name, "pawn_death:Other"), 0);
    CHECK_EQ(g_anim.f[F].fx[1].why, PR_WHY_HIT);
    CHECK(g_anim.f[F].fx[1].at.x == 3 && g_anim.f[F].fx[1].at.y == 2);
    CHECK(gc_pawn_find(&g_anim.f[F].st, 2)->health <= 0);
    CHECK(gc_pawn_find(&g_st, 2)->health > 0); /* the source state is unchanged */
    /* the end does not wait for the strip (1120): the game's length */
    CHECK_EQ(g_anim.f[F].ms, PR_ANIM_SETTLE_MS);
    /* a flyer or a Massive Vek killed in place over water goes at once: the
       splash, no strip, no corpse (VM lab 2026-12-26, fly_kill_water, boss_kill_water) */
    for (int c = 0; c < 2; c++) {
        GcPawn *u = gc_pawn_find(&g_st, 2);
        uint32_t was = u->flags;
        u->flags |= c ? GC_PAWN_MASSIVE : GC_PAWN_FLYING;
        gc_tile(&g_st, PT(3, 2))->terrain = gc_tile(&after, PT(3, 2))->terrain = 3;
        pr_anim_clear(&g_anim);
        pr_anim_attack_fx(&g_anim, &g_st, &after, PT(0, 2), rows, fx, 1);
        CHECK_EQ(g_anim.f[F].nfx, 2);
        CHECK(g_anim.f[F].fx[1].kind == PR_ANIM_FX_ANIM && strcmp(g_anim.f[F].fx[1].name, "Splash") == 0);
        gc_tile(&g_st, PT(3, 2))->terrain = gc_tile(&after, PT(3, 2))->terrain = 0;
        u->flags = was;
    }
    /* tester 2026-11-27: pushed and destroyed: it glides first, then dies on
       its new tile (the core removes it: not in after) */
    rows[0].push = 1;
    {
        static GcState gone;
        gone = after;
        gone.pawn_count = 1; /* pawn 2 removed */
        static const struct { int terrain; int bump; const char *strip; int why; int damage; } cases[] = {
            { 0, 0, "pawn_death:Other", PR_WHY_PUSH, 2 }, /* ground */
            { 3, 0, "Splash", PR_WHY_WATER, 2 },          /* into water: it drowns, the splash only */
            { 4, 1, "pawn_death:Other", PR_WHY_BUMP, 2 }, /* into a mountain: the bump, on its own tile */
            { 3, 0, "Splash", PR_WHY_WATER, 3 },          /* the hit killed it: the strip goes with it, then the splash */
            { 0, 0, NULL, 0, 3 },                         /* on the ground the strip goes on */
            { 4, 1, NULL, 0, 3 },                         /* and in a bump */
        };
        for (int c = 0; c < 6; c++) {
            rows[0].damage = (int16_t)cases[c].damage;
            gc_tile(&g_st, PT(4, 2))->terrain = (int8_t)cases[c].terrain;
            gc_tile(&gone, PT(4, 2))->terrain = (int8_t)cases[c].terrain;
            pr_anim_clear(&g_anim);
            pr_anim_attack_fx(&g_anim, &g_st, &gone, PT(0, 2), rows, fx, 1);
            /* the push alone kills it: it goes alive, the impact only. The hit kills it: its strip goes with it */
            int hit = cases[c].damage >= 3;
            CHECK_EQ(g_anim.f[F].nfx, 1 + hit);
            const GcPawn *v = gc_pawn_find(&g_anim.f[F].st, 2);
            CHECK(v && (v->health > 0) == !hit);
            CHECK(v && v->pos.x == (cases[c].bump ? 3 : 4) && v->pos.y == 2);
            CHECK_EQ(g_anim.f[F].nslide, 1);
            CHECK_EQ(g_anim.f[F].slide[0].bump, cases[c].bump);
            CHECK_EQ(g_anim.f[F].slide[0].hit, hit);
            CHECK_EQ(g_anim.f[F].slide[0].dx, -1 + 2 * cases[c].bump);
            if (hit) {
                const PrAnimFx *e = &g_anim.f[F].fx[1];
                CHECK(e->kind == PR_ANIM_FX_HOLD && strcmp(e->name, "pawn_death:Other") == 0);
                CHECK(e->with == 1 && e->unit == 2 && e->at.x == (cases[c].bump ? 3 : 4));
            }
            /* the next frame: its death on the landing tile, or the end of the strip in the water */
            uint32_t t = 1000;
            pr_anim_frame(&g_anim, t);
            for (int i = 0; i <= F; i++)
                t += g_anim.f[i].ms;
            CHECK(pr_anim_frame(&g_anim, t) == &g_anim.f[F + 1]);
            CHECK(gc_pawn_find(&g_st, 2)->health == 3);
            int nfx = !cases[c].strip ? 0 : hit && cases[c].terrain == 3 ? 2 : 1, last = nfx - 1;
            CHECK_EQ(g_anim.f[F + 1].nfx, nfx);
            if (nfx) {
                CHECK_EQ(strcmp(g_anim.f[F + 1].fx[last].name, cases[c].strip), 0);
                CHECK_EQ(g_anim.f[F + 1].fx[last].why, cases[c].why);
                CHECK(g_anim.f[F + 1].fx[last].at.x == (cases[c].bump ? 3 : 4));
            }
            if (nfx == 2)
                CHECK_EQ(g_anim.f[F + 1].fx[0].kind, PR_ANIM_FX_SINK);
        }
        gc_tile(&g_st, PT(4, 2))->terrain = 0;
        rows[0].damage = 2;
    }
    rows[0].push = 0;
    gc_pawn_find(&after, 2)->pos = PT(4, 2);
    gc_pawn_find(&after, 2)->health = 1;
    /* the progress in a frame */
    pr_anim_clear(&g_anim);
    pr_anim_add(&g_anim, &g_st, NULL, 200);
    pr_anim_frame(&g_anim, 1000);
    CHECK_EQ(pr_anim_progress(&g_anim, 1050), 64);
    /* an artillery shell: twice the frames, lifted in the middle, the image name as given */
    fx[0].kind = GS_FX_ARTILLERY;
    snprintf(fx[0].image, sizeof fx[0].image, "effects/shotup_test.png");
    pr_anim_clear(&g_anim);
    pr_anim_attack_fx(&g_anim, &g_st, &after, PT(0, 2), rows, fx, 1);
    CHECK_EQ(g_anim.n, PR_ANIM_SHELL_FRAMES + 2); /* the flight, the impact with the glide, the hold */
    CHECK_EQ(g_anim.f[0].ms, PR_ANIM_SHELL_MS / PR_ANIM_SHELL_FRAMES);
    /* turned along the arc (the converter's NAME@K, K x 22.5 degrees clockwise):
       3 tiles to (3, 2) = (84, 63) px, peak 66: climbing at 29 degrees (K 1),
       falling at 164 degrees (K 7) */
    CHECK_EQ(strcmp(g_anim.f[0].fx[1].name, "effects/shotup_test.png@1"), 0);
    CHECK_EQ(strcmp(g_anim.f[PR_ANIM_SHELL_FRAMES - 1].fx[1].name, "effects/shotup_test.png@7"), 0);
    CHECK(g_anim.f[2].fx[1].dy < g_anim.f[0].fx[1].dy);
    /* its shadow runs along the ground: first in the frame, no arc */
    CHECK_EQ(g_anim.f[2].fx[0].kind, PR_ANIM_FX_SHADOW);
    CHECK_EQ(g_anim.f[2].fx[0].dx, g_anim.f[2].fx[1].dx);
    CHECK(g_anim.f[2].fx[0].dy > g_anim.f[2].fx[1].dy);
    /* two shells fired together (tester 2026-11-28: the Artillery Support's
       Archive_ArtShot fires its first shell with NO_DELAY): both in each
       flight frame; with the default delay (-2) only the first */
    {
        GcDamage r2[2];
        GsRowFx f2[2];
        memset(r2, 0, sizeof r2);
        memset(f2, 0, sizeof f2);
        r2[0].x = 3, r2[0].y = 2, r2[1].x = 4, r2[1].y = 2;
        for (int k = 0; k < 2; k++) {
            f2[k].kind = GS_FX_ARTILLERY;
            f2[k].from = PT(-1, -1);
            f2[k].delay = k ? -2.0f : 0.0f;
            snprintf(f2[k].image, sizeof f2[k].image, "effects/shotup_test.png");
        }
        pr_anim_clear(&g_anim);
        pr_anim_attack_fx(&g_anim, &g_st, &after, PT(0, 2), r2, f2, 2);
        CHECK_EQ(g_anim.f[0].nfx, 4); /* each with its shadow */
        CHECK(g_anim.f[PR_ANIM_SHELL_FRAMES - 1].fx[3].dx > g_anim.f[PR_ANIM_SHELL_FRAMES - 1].fx[1].dx);
        f2[0].delay = -2.0f;
        pr_anim_clear(&g_anim);
        pr_anim_attack_fx(&g_anim, &g_st, &after, PT(0, 2), r2, f2, 2);
        CHECK_EQ(g_anim.f[0].nfx, 2);
    }
    pr_anim_set_length(NULL, NULL);
    pr_anim_clear(&g_anim);
}

/* a beam (laser art): on every tile at once, 330 ms, then a
   fade of 3 pictures of 40 ms (push beam clip 2026-12-18 13:48:30) */
TEST(beam_fades_out)
{
    gc_state_init(&g_st, 6, 6, 1);
    add(1, "TestMech", 0, 2, GC_TEAM_PLAYER, GC_PAWN_MECH);
    add(2, "Other", 3, 2, GC_TEAM_ENEMY, 0);
    static GcState after;
    after = g_st;
    GcDamage rows[1];
    memset(rows, 0, sizeof rows);
    rows[0].x = 3;
    rows[0].y = 2;
    GsRowFx fx[1];
    memset(fx, 0, sizeof fx);
    fx[0].kind = GS_FX_PROJECTILE;
    fx[0].from = PT(-1, -1);
    snprintf(fx[0].image, sizeof fx[0].image, "effects/laser_test");
    pr_anim_set_length(fake_length, NULL);
    pr_anim_clear(&g_anim);
    pr_anim_attack_fx(&g_anim, &g_st, &after, PT(0, 2), rows, fx, 1);
    CHECK(g_anim.n >= 4);
    for (int k = 0; k < 4; k++) {
        CHECK_EQ(g_anim.f[k].ms, k == 0 ? PR_ANIM_BEAM_MS : 40);
        CHECK(g_anim.f[k].nfx >= 2);
        for (int q = 0; q < g_anim.f[k].nfx; q++)
            CHECK_EQ(g_anim.f[k].fx[q].alpha, k == 0 ? 0 : 16 - 4 * k);
     }
}

/* M4: a damage row's sound plays with the impact; an AddSound row (at
   (-1, -1)) when the attack starts */
TEST(attack_sounds)
{
    gc_state_init(&g_st, 6, 6, 1);
    add(1, "TestMech", 0, 2, GC_TEAM_PLAYER, GC_PAWN_MECH);
    add(2, "Other", 3, 2, GC_TEAM_ENEMY, 0);
    static GcState after;
    after = g_st;
    gc_pawn_find(&after, 2)->health = 1;
    GcDamage rows[2];
    memset(rows, 0, sizeof rows);
    rows[0].x = rows[0].y = -1; /* AddSound */
    rows[1].x = 3;
    rows[1].y = 2;
    rows[1].damage = 2;
    GsRowFx fx[2];
    memset(fx, 0, sizeof fx);
    fx[0].from = fx[1].from = PT(-1, -1);
    snprintf(fx[0].sound, sizeof fx[0].sound, "/test/fire");
    fx[1].kind = GS_FX_PROJECTILE;
    snprintf(fx[1].image, sizeof fx[1].image, "effects/shot_test");
    snprintf(fx[1].anim, sizeof fx[1].anim, "explo_test");
    snprintf(fx[1].sound, sizeof fx[1].sound, "/test/hit");
    pr_anim_set_length(fake_length, NULL);
    pr_anim_clear(&g_anim);
    pr_anim_attack_fx(&g_anim, &g_st, &after, PT(0, 2), rows, fx, 2);
    int fire = -1, hit = -1, impact = -1;
    for (int k = 0; k < g_anim.n; k++)
        for (int q = 0; q < g_anim.f[k].nfx; q++) {
            const PrAnimFx *e = &g_anim.f[k].fx[q];
            if (e->kind == PR_ANIM_FX_SOUND && strcmp(e->name, "/test/fire") == 0)
                fire = k;
            if (e->kind == PR_ANIM_FX_SOUND && strcmp(e->name, "/test/hit") == 0)
                hit = k;
            if (e->kind == PR_ANIM_FX_ANIM && strcmp(e->name, "explo_test") == 0)
                impact = k;
        }
    CHECK_EQ(fire, 0);
    CHECK(impact > 0);
    CHECK_EQ(hit, impact);
}

/* M4: the fired weapon's own sounds (LaunchSound first, ImpactSound with the
   impact), once: not when a row names the same sound, and for one call only */
static int sounds_on(int k, const char *name)
{
    int c = 0;
    for (int q = 0; q < g_anim.f[k].nfx; q++)
        c += g_anim.f[k].fx[q].kind == PR_ANIM_FX_SOUND && strcmp(g_anim.f[k].fx[q].name, name) == 0;
    return c;
}
static int sounds_all(const char *name)
{
    int c = 0;
    for (int k = 0; k < g_anim.n; k++)
        c += sounds_on(k, name);
    return c;
}
TEST(weapon_sounds)
{
    gc_state_init(&g_st, 6, 6, 1);
    add(1, "TestMech", 0, 2, GC_TEAM_PLAYER, GC_PAWN_MECH);
    add(2, "Other", 3, 2, GC_TEAM_ENEMY, 0);
    static GcState after;
    after = g_st;
    gc_pawn_find(&after, 2)->health = 1;
    GcDamage row;
    memset(&row, 0, sizeof row);
    row.x = 3, row.y = 2, row.damage = 2;
    GsRowFx fx;
    memset(&fx, 0, sizeof fx);
    fx.from = PT(-1, -1);
    fx.kind = GS_FX_PROJECTILE;
    snprintf(fx.image, sizeof fx.image, "effects/shot_test");
    snprintf(fx.anim, sizeof fx.anim, "explo_test");
    pr_anim_set_length(fake_length, NULL);
    pr_anim_clear(&g_anim);
    pr_anim_weapon_sounds("/test/launch", "/test/impact");
    pr_anim_attack_fx(&g_anim, &g_st, &after, PT(0, 2), &row, &fx, 1);
    int impact = -1;
    for (int k = 0; k < g_anim.n; k++)
        for (int q = 0; q < g_anim.f[k].nfx; q++)
            if (g_anim.f[k].fx[q].kind == PR_ANIM_FX_ANIM && strcmp(g_anim.f[k].fx[q].name, "explo_test") == 0)
                impact = k;
    CHECK_EQ(sounds_on(0, "/test/launch"), 1);
    CHECK_EQ(sounds_all("/test/launch"), 1);
    CHECK(impact > 0);
    CHECK_EQ(sounds_on(impact, "/test/impact"), 1);
    CHECK_EQ(sounds_all("/test/impact"), 1);
    /* the next attack: none */
    pr_anim_clear(&g_anim);
    pr_anim_attack_fx(&g_anim, &g_st, &after, PT(0, 2), &row, &fx, 1);
    CHECK_EQ(sounds_all("/test/launch"), 0);
    /* the base weapon's placeholder is no sound */
    pr_anim_clear(&g_anim);
    pr_anim_weapon_sounds("default", NULL);
    pr_anim_attack_fx(&g_anim, &g_st, &after, PT(0, 2), &row, &fx, 1);
    CHECK_EQ(sounds_all("default"), 0);
    /* a row that names it: once */
    snprintf(fx.sound, sizeof fx.sound, "/test/launch");
    pr_anim_clear(&g_anim);
    pr_anim_weapon_sounds("/test/launch", NULL);
    pr_anim_attack_fx(&g_anim, &g_st, &after, PT(0, 2), &row, &fx, 1);
    CHECK_EQ(sounds_all("/test/launch"), 1);
}

/* M4: the sounds of units and tiles from two frames (pr_sound.h) */
static int has_sound(const PrSound *s, int n, const char *type, const char *name)
{
    int c = 0;
    for (int i = 0; i < n; i++)
        c += strcmp(s[i].type, type) == 0 && strcmp(s[i].name, name) == 0;
    return c;
}
TEST(frame_sounds)
{
    PrSound s[PR_SOUND_MAX];
    gc_state_init(&g_st, 6, 6, 1);
    add(1, "TestMech", 0, 2, GC_TEAM_PLAYER, GC_PAWN_MECH);
    add(2, "Other", 3, 2, GC_TEAM_ENEMY, 0);
    /* a move of three tiles: one move sound, on its first frame */
    GcPoint path[3] = { PT(0, 3), PT(0, 4), PT(0, 5) };
    pr_anim_clear(&g_anim);
    pr_anim_move_path(&g_anim, &g_st, 1, path, 3, PT(0, 5));
    CHECK_EQ(g_anim.n, 3);
    int moves = 0;
    for (int k = 0; k < g_anim.n; k++) {
        int n = pr_sound_frame(k ? &g_anim.f[k - 1].st : NULL, &g_anim.f[k], s, PR_SOUND_MAX);
        CHECK_EQ(n, k == 0 ? 1 : 0);
        moves += has_sound(s, n, "TestMech", "move");
    }
    CHECK_EQ(moves, 1);
    /* a hit, two damaged buildings (one sound), a broken mountain, smoke */
    for (int i = 0; i < 2; i++) {
        GcTile *b = &g_st.tiles[5 * g_st.width + i];
        b->terrain = 1, b->health = 2, b->flags |= GC_TILE_BUILDING;
    }
    g_st.tiles[4].terrain = 4, g_st.tiles[4].health = 1;
    static PrAnimFrame f;
    memset(&f, 0, sizeof f);
    f.st = g_st;
    CHECK_EQ(pr_sound_frame(&g_st, &f, s, PR_SOUND_MAX), 0); /* no change: silent */
    gc_pawn_find(&f.st, 2)->health = 1;
    f.st.tiles[5 * g_st.width].health = 1;
    f.st.tiles[5 * g_st.width + 1].health = 1;
    f.st.tiles[4].terrain = 0, f.st.tiles[4].health = 0;
    f.st.tiles[8].flags |= GC_TILE_SMOKE;
    int n = pr_sound_frame(&g_st, &f, s, PR_SOUND_MAX);
    CHECK_EQ(n, 4);
    CHECK_EQ(has_sound(s, n, "Other", "hurt"), 1);
    CHECK_EQ(has_sound(s, n, "", "/props/building_destroyed_partial"), 1);
    CHECK_EQ(has_sound(s, n, "", "/props/mountain_break"), 1);
    CHECK_EQ(has_sound(s, n, "", "/props/smoke_cloud"), 1);
    CHECK_EQ(pr_sound_frame(&g_st, &f, s, 2), 2); /* never more than max */
    /* a unit hidden while its strip plays (health 0) is not hurt; its strip
       is its death */
    f.st = g_st;
    gc_pawn_find(&f.st, 2)->health = 0;
    gc_pawn_find(&f.st, 2)->flags |= GC_PAWN_DEAD;
    CHECK_EQ(pr_sound_frame(&g_st, &f, s, PR_SOUND_MAX), 0);
    f.nfx = 1;
    f.fx[0].kind = PR_ANIM_FX_ANIM;
    snprintf(f.fx[0].name, sizeof f.fx[0].name, "pawn_death:Other");
    n = pr_sound_frame(&g_st, &f, s, PR_SOUND_MAX);
    CHECK_EQ(n, 1);
    CHECK_EQ(has_sound(s, n, "Other", "death"), 1);
}

TEST(status_names) /* each status of the name plate and of the UNIT STATUS window has its own name */
{
    for (int k = 0; k < PR_ST_COUNT; k++) {
        const char *n = pr_hud_status_name(k);
        CHECK(n && n[0]);
        for (int j = 0; j < k; j++)
            CHECK(strcmp(n, pr_hud_status_name(j)) != 0);
    }
    CHECK_STR(pr_hud_status_name(-1), "");
    CHECK_STR(pr_hud_status_name(PR_ST_COUNT), "");
    /* measured orders (VM survey 2026-12-25): Mites and Frozen before Massive; Burrower, A.C.I.D., Stable; Lava, Fire */
    CHECK(PR_ST_MITES < PR_ST_MASSIVE && PR_ST_FROZEN < PR_ST_MASSIVE && PR_ST_BURROW < PR_ST_ACID && PR_ST_ACID < PR_ST_STABLE);
    CHECK(PR_ST_LAVA < PR_ST_FIRE && PR_ST_MASSIVE < PR_ST_LAVA && PR_ST_ACID_WATER < PR_ST_ACID && PR_ST_NOSMOKE < PR_ST_STABLE);
}

TEST(cycle_mechs)
{
    GsScript *gs = gs_open(GRIDCORE_TEST_GAME "/");
    gs_install_engine(gs, &gs_engine_measured);
    gs_load_game(gs, NULL, NULL);
    char err[200];
    CHECK_EQ(gs_play_init(gs, err, sizeof err), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), TEST_LUA), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), VEK_LUA), 0);
    gc_state_init(&g_st, 6, 6, 1);
    g_st.turn = 1;
    g_st.team = GC_TEAM_PLAYER;
    add(1, "TestMech", 1, 1, GC_TEAM_PLAYER, GC_PAWN_MECH | GC_PAWN_ACTIVE);
    add(2, "TestMech", 4, 2, GC_TEAM_PLAYER, GC_PAWN_MECH | GC_PAWN_ACTIVE | GC_PAWN_DEAD); /* skipped */
    add(3, "TestMech", 2, 4, GC_TEAM_PLAYER, GC_PAWN_MECH | GC_PAWN_ACTIVE);
    add(4, "TestMech", 5, 5, GC_TEAM_PLAYER, GC_PAWN_ACTIVE); /* K18: an ally (an Archive tank) is controlled */
    add(5, "TestMech", 0, 5, GC_TEAM_PLAYER, GC_PAWN_NEUTRAL); /* a neutral one (the train): not */
    add(50, "TestVek", 3, 3, GC_TEAM_ENEMY, 0); /* not a mech */
    memset(&g_p, 0, sizeof g_p);
    pr_play_begin(&g_p, gs, &g_st);
    GcPoint cur = PT(0, 0);
    CHECK_EQ(pr_play_cycle(&g_p, 1, &cur), PR_PLAY_CHANGED); /* none selected: the first */
    CHECK_EQ(g_p.sel, 1);
    CHECK_EQ(cur.x * 10 + cur.y, 11);
    CHECK(g_p.reach.count > 0);
    CHECK_EQ(pr_play_cycle(&g_p, 1, &cur), PR_PLAY_CHANGED);
    CHECK_EQ(g_p.sel, 3);
    CHECK_EQ(cur.x * 10 + cur.y, 24);
    CHECK_EQ(pr_play_cycle(&g_p, 1, &cur), PR_PLAY_CHANGED);
    CHECK_EQ(g_p.sel, 4);
    CHECK_EQ(pr_play_cycle(&g_p, 1, &cur), PR_PLAY_CHANGED); /* wraps; the neutral unit is skipped */
    CHECK_EQ(g_p.sel, 1);
    CHECK_EQ(pr_play_cycle(&g_p, -1, &cur), PR_PLAY_CHANGED);
    CHECK_EQ(g_p.sel, 4);
    /* the unit that the last shot made comes next, once; one that is gone or has acted does not */
    CHECK_EQ(pr_play_cycle(&g_p, 1, &cur), PR_PLAY_CHANGED);
    CHECK_EQ(g_p.sel, 1);
    g_p.sel = -1; /* it fired */
    g_p.made[0] = 77, g_p.made[1] = 4, g_p.nmade = 2;
    CHECK_EQ(pr_play_cycle(&g_p, 1, &cur), PR_PLAY_CHANGED);
    CHECK_EQ(g_p.sel, 4);
    CHECK_EQ(g_p.nmade, 0);
    CHECK_EQ(pr_play_cycle(&g_p, 1, &cur), PR_PLAY_CHANGED);
    CHECK_EQ(g_p.sel, 1);
    gc_pawn_find(&g_p.b.st, 4)->flags &= ~(uint32_t)GC_PAWN_ACTIVE;
    g_p.made[0] = 4, g_p.nmade = 1;
    CHECK_EQ(pr_play_cycle(&g_p, 1, &cur), PR_PLAY_CHANGED);
    CHECK_EQ(g_p.sel, 3);
    gs_close(gs);
}

/* tester M8: a pawn that walks onto an Old Earth mine: one frame of the
   after state with the mine's ExploAir2 on that tile; a freeze mine: none */
/* a leap lasts 800 ms for 2 tiles and for 4 (VM clips of Prime_Leap), then the damage */
/* a melee row: the attacker's lunge first, then the hit; after a dash the lunge
   starts from the landing tile; a shot has none */
TEST(melee_lunges_first)
{
    for (int mode = 0; mode < 3; mode++) { /* melee, dash and melee, shot */
        static GcState st, after;
        gc_state_init(&st, 8, 8, 1);
        GcPawn m;
        memset(&m, 0, sizeof m);
        m.id = 1;
        m.team = GC_TEAM_PLAYER;
        m.pos = PT(1, 1);
        m.health = m.max_health = 3;
        gc_pawn_add(&st, &m);
        int tx = mode == 1 ? 5 : 2;
        m.id = 2;
        m.team = GC_TEAM_ENEMY;
        m.pos = PT((int8_t)tx, 1);
        gc_pawn_add(&st, &m);
        after = st;
        gc_pawn_find(&after, 2)->health = 1;
        if (mode == 1)
            gc_pawn_find(&after, 1)->pos = PT(4, 1);
        GcDamage rows[2];
        static GsRowFx fx[2];
        memset(rows, 0, sizeof rows);
        memset(fx, 0, sizeof fx);
        int n = 0;
        if (mode == 1) {
            rows[0].x = rows[0].y = -1;
            rows[0].moves = 1;
            rows[0].from = PT(1, 1);
            rows[0].to = PT(4, 1);
            fx[0].delay = -1.0f; /* FULL_DELAY: the strike after the dash */
            fx[0].kind = GS_FX_CHARGE;
            n = 1;
        }
        rows[n].x = (int8_t)tx;
        rows[n].y = 1;
        rows[n].damage = 2;
        rows[n].push = -1;
        fx[n].kind = mode == 2 ? GS_FX_PROJECTILE : GS_FX_MELEE;
        fx[n].from = PT((int8_t)(tx - 1), 1);
        if (mode == 2)
            snprintf(fx[n].image, sizeof fx[n].image, "effects/shot_test");
        n++;
        pr_anim_clear(&g_anim);
        pr_anim_attack_fx(&g_anim, &st, &after, PT(1, 1), rows, fx, n);
        int at = -1, count = 0;
        for (int k = 0; k < g_anim.n; k++)
            for (int q = 0; q < g_anim.f[k].nslide; q++)
                if (g_anim.f[k].slide[q].hop == 4)
                    at = k, count++;
        CHECK_EQ(count, mode == 2 ? 0 : 1);
        if (at < 0)
            continue;
        CHECK_EQ(at, mode); /* the first frame, or the one after the dash */
        CHECK_EQ(g_anim.f[at].ms, PR_ANIM_LUNGE_MS);
        CHECK_EQ(g_anim.f[at].slide[0].id, 1);
        CHECK_EQ(g_anim.f[at].slide[0].dx, 1);
        CHECK_EQ(gc_pawn_find(&g_anim.f[at].st, 2)->health, 3); /* the hit comes after */
    }
    pr_anim_clear(&g_anim);
}

/* the satellite rocket's launch row: the picture that climbs, on its tile */
TEST(a_rocket_flies_away)
{
    static GcState st, after;
    gc_state_init(&st, 8, 8, 1);
    GcPawn m;
    memset(&m, 0, sizeof m);
    m.id = 1;
    m.team = GC_TEAM_PLAYER;
    m.pos = PT(3, 3);
    m.health = m.max_health = 2;
    gc_pawn_add(&st, &m);
    after = st;
    gc_pawn_remove(&after, 1);
    GcDamage rows[2];
    static GsRowFx fx[2];
    memset(rows, 0, sizeof rows);
    memset(fx, 0, sizeof fx);
    rows[0].x = rows[0].y = -1; /* the engine warms up: a delay */
    fx[0].delay = 0.75f;
    snprintf(fx[0].script, sizeof fx[0].script, "Board:StartShake(1)");
    st.pawns[0].boosted = 1; /* a boosted unit: plain from its first picture */
    rows[1].x = rows[1].y = 3;
    rows[0].push = rows[1].push = -1;
    snprintf(fx[1].script, sizeof fx[1].script,
             "Board:GetPawn(Point( 3, 3 )):SetCustomAnim(\"test_flying\") Board:GetPawn(Point( 3, 3 )):FlyAway()");
    pr_anim_clear(&g_anim);
    pr_anim_attack_fx(&g_anim, &st, &after, PT(3, 3), rows, fx, 2);
    int seen = 0, t = 0;
    CHECK(gc_pawn_find(&g_anim.f[0].st, 1) && !gc_pawn_find(&g_anim.f[0].st, 1)->boosted);
    CHECK(g_anim.f[0].nfx > 0 && g_anim.f[0].fx[0].kind == PR_ANIM_FX_SHAKE && g_anim.f[0].fx[0].dx == 1000);
    for (int k = 0; k < g_anim.n; t += (int)g_anim.f[k++].ms)
        for (int e = 0; e < g_anim.f[k].nfx; e++) {
            const PrAnimFx *x = &g_anim.f[k].fx[e];
            if (x->kind != PR_ANIM_FX_FLYAWAY)
                continue;
            seen++;
            CHECK(x->at.x == 3 && x->at.y == 3 && strcmp(x->name, "test_flying") == 0);
            CHECK(!gc_pawn_find(&g_anim.f[k].st, 1));
            CHECK_EQ(t, 750);
        }
    CHECK_EQ(seen, 1);
}

/* each melee row lunges, its fDelay runs from the lunge's start (the Scorpion
   leader's strikes, the Hornet leader's stings: lab recordings 2026-12-22) */
/* AddDropper: the image falls 750 ms at an even speed with its shadow, then
   its row acts, with stones and the dark cloud (lab clips 2026-12-22); the
   next row does not wait for it */
/* the final cave's opening: a mech lands in its turn, a voice speaks in its
   turn, a pylon dropped twice shows one picture, lands and rises, and the
   unit under a dropped one dies with time to see it */
TEST(a_mission_opens_by_script)
{
    static GcState st, after;
    gc_state_init(&st, 8, 8, 1);
    GcPawn m;
    memset(&m, 0, sizeof m);
    m.id = 7;
    m.team = GC_TEAM_ENEMY;
    m.pos = PT(3, 3);
    m.health = m.max_health = 3;
    snprintf(m.type, sizeof m.type, "Other");
    gc_pawn_add(&st, &m);
    gc_state_init(&after, 8, 8, 1);
    m.id = 0;
    m.team = GC_TEAM_PLAYER;
    m.pos = PT(2, 4);
    gc_pawn_add(&after, &m);
    m.id = 1000;
    m.pos = PT(3, 3);
    snprintf(m.type, sizeof m.type, "Bomb");
    gc_pawn_add(&after, &m);
    gc_tile(&after, PT(5, 5))->terrain = 1;
    enum { N = 8 };
    GcDamage rows[N];
    static GsRowFx fx[N];
    memset(rows, 0, sizeof rows);
    memset(fx, 0, sizeof fx);
    for (int i = 0; i < N; i++) {
        rows[i].x = rows[i].y = -1;
        rows[i].push = -1;
        rows[i].terrain = 10;
    }
    fx[0].delay = 1.0f;
    snprintf(fx[1].script, sizeof fx[1].script, "Board:GetPawn(0):SetSpace(Point( 2, 4 )) Board:GetPawn(0):SpawnAnimation()");
    fx[2].delay = 0.5f;
    snprintf(fx[3].script, sizeof fx[3].script, "PrepareVoiceEvent(\"Some_Line\",2000)");
    for (int i = 4; i < 6; i++) {
        rows[i].x = rows[i].y = 5;
        rows[i].terrain = 1;
        fx[i].kind = GS_FX_DROP;
        snprintf(fx[i].image, sizeof fx[i].image, "fall.png");
    }
    fx[6].delay = 1.0f;
    rows[7].x = rows[7].y = 3;
    rows[7].damage = 1000;
    fx[7].kind = GS_FX_DROP;
    snprintf(fx[7].image, sizeof fx[7].image, "bomb.png");
    snprintf(fx[7].spawn, sizeof fx[7].spawn, "Bomb");
    pr_anim_set_length(fake_length, NULL);
    pr_anim_clear(&g_anim);
    pr_anim_attack_fx(&g_anim, &st, &after, PT(-1, -1), rows, fx, N);
    pr_anim_set_length(NULL, NULL);
    int t = 0, land = -1, voice = -1, build = 0, twice = 0, mech = -1, dead = -1;
    for (int k = 0; k < g_anim.n; k++) {
        int pics = 0;
        if (mech < 0 && gc_pawn_find(&g_anim.f[k].st, 0))
            mech = t;
        if (dead < 0 && !gc_pawn_find(&g_anim.f[k].st, 7))
            dead = t;
        for (int e = 0; e < g_anim.f[k].nfx; e++) {
            const PrAnimFx *x = &g_anim.f[k].fx[e];
            pics += x->kind == PR_ANIM_FX_IMAGE && strcmp(x->name, "fall.png") == 0;
            build += x->kind == PR_ANIM_FX_BUILD && x->at.x == 5;
            if (x->kind == PR_ANIM_FX_LAND && x->dx == 0 && x->at.x == 2)
                land = t;
            if (x->kind == PR_ANIM_FX_VOICE && x->dx == 2000 && strcmp(x->name, "Some_Line") == 0)
                voice = t;
        }
        twice |= pics > 1;
        t += g_anim.f[k].ms;
    }
    CHECK_EQ(land, 1000);
    CHECK_EQ(mech, 1000);
    CHECK_EQ(voice, 1500);
    CHECK(build >= 1 && !twice);
    CHECK_EQ(dead, 2500 + PR_ANIM_DROPPER_MS);
    CHECK_EQ(t, dead + PR_ANIM_CRUSH_MS);
}

TEST(a_mission_ends_by_script)
{
    /* Mission_Final's end: the shake, the falling tiles and the slide each in their turn */
    static GcState st;
    gc_state_init(&st, 8, 8, 1);
    enum { N = 6 };
    GcDamage rows[N];
    static GsRowFx fx[N];
    memset(rows, 0, sizeof rows);
    memset(fx, 0, sizeof fx);
    for (int i = 0; i < N; i++) {
        rows[i].x = rows[i].y = -1;
        rows[i].push = -1;
        rows[i].terrain = 10;
    }
    fx[0].delay = 2.5f;
    snprintf(fx[1].script, sizeof fx[1].script, "Board:StartShake(4)");
    fx[2].delay = 1.5f;
    fx[3].bounce = 100;
    fx[3].bounce_at = PT(4, 4);
    fx[4].delay = 1.0f;
    snprintf(fx[5].script, sizeof fx[5].script, "Board:Slide(DIR_UP)");
    pr_anim_clear(&g_anim);
    pr_anim_attack_fx(&g_anim, &st, &st, PT(-1, -1), rows, fx, N);
    int t = 0, shake = -1, nshake = 0, fall = -1, slide = -1;
    for (int k = 0; k < g_anim.n; k++) {
        for (int e = 0; e < g_anim.f[k].nfx; e++) {
            const PrAnimFx *x = &g_anim.f[k].fx[e];
            if (x->kind == PR_ANIM_FX_SHAKE)
                shake = t, nshake++;
            if (x->kind == PR_ANIM_FX_BOUNCE && x->dx == 100 && x->at.x == 4)
                fall = t;
            if (x->kind == PR_ANIM_FX_SLIDE_UP)
                slide = t;
        }
        t += g_anim.f[k].ms;
    }
    CHECK_EQ(shake, 2500);
    CHECK_EQ(nshake, 1);
    CHECK_EQ(fall, 4000);
    CHECK_EQ(slide, 5000);
    CHECK_EQ(t, 5000 + PR_BOARD_SLIDE_MS);
}

TEST(an_environment_attacks_tile_by_tile)
{
    /* the final cave (VM videos 2026-12-22): 0.5 s between the steps, 1.85 s
       before the first Vek; a step that changes nothing takes no time */
    static GcState st, was;
    gc_state_init(&st, 8, 8, 1);
    was = st;
    GcDamage row[2];
    memset(row, 0, sizeof row);
    row[0].x = 3, row[0].y = 2;
    row[1].x = row[1].y = -1;
    pr_anim_clear(&g_anim);
    pr_anim_env_rest(&g_anim, 1); /* nothing before it */
    pr_anim_add(&g_anim, &st, NULL, 533);
    pr_anim_env_step(&g_anim, 0, &was, &st, row, NULL, 2);
    CHECK_EQ(g_anim.f[0].ms, 33);
    CHECK_EQ(g_anim.f[0].env_off, 2);
    CHECK_EQ(g_anim.f[0].env_tiles[2], 1 << 3);
    CHECK_EQ(g_anim.f[0].env_tiles[3], 0);
    pr_anim_env_rest(&g_anim, 1);
    CHECK_EQ(g_anim.f[0].ms, 33);
    for (int k = 1; k < 3; k++) {
        was = st;
        gc_tile(&st, PT(k, 1))->terrain = 14;
        pr_anim_add(&g_anim, &st, NULL, 533);
        pr_anim_env_step(&g_anim, k, &was, &st, row, NULL, 2);
        pr_anim_env_rest(&g_anim, k == 1);
        pr_anim_env_rest(&g_anim, 0); /* once only */
    }
    CHECK_EQ(g_anim.f[1].ms, 533 + PR_ANIM_ENV_GAP_MS);
    CHECK_EQ(g_anim.f[2].ms, 533 + PR_ANIM_ENV_END_MS);
    /* a lightning strike on an empty tile: the script's delay counts */
    static GsRowFx fx[2];
    memset(fx, 0, sizeof fx);
    fx[1].delay = 1.0f;
    was = st;
    pr_anim_clear(&g_anim);
    pr_anim_add(&g_anim, &st, NULL, 1000);
    pr_anim_env_step(&g_anim, 0, &was, &st, row, fx, 2);
    pr_anim_env_rest(&g_anim, 1);
    CHECK_EQ(g_anim.f[0].ms, 1000 + PR_ANIM_ENV_GAP_MS);
    snprintf(fx[0].anim, sizeof fx[0].anim, "LightningBolt1");
    pr_anim_clear(&g_anim);
    pr_anim_add(&g_anim, &st, NULL, 1000);
    pr_anim_add(&g_anim, &st, NULL, 533);
    pr_anim_env_step(&g_anim, 0, &was, &st, row, fx, 2);
    pr_anim_env_rest(&g_anim, 1);
    CHECK_EQ(g_anim.f[0].ms + g_anim.f[1].ms, 1840);
    pr_anim_env_step(&g_anim, 0, &was, &st, row, fx, 2); /* the last strike: 2.07 s to the first Vek */
    pr_anim_env_rest(&g_anim, 0);
    CHECK_EQ(g_anim.f[1].ms, 2070);
}

TEST(the_mechs_leave_one_by_one)
{
    /* the victory (VM video 2026-12-22 21:54:36): 4.5 s for each mech alive */
    static GcState st;
    gc_state_init(&st, 8, 8, 1);
    for (int i = 0; i < 4; i++) {
        GcPawn p;
        memset(&p, 0, sizeof p);
        p.id = i;
        p.health = i == 1 ? 0 : 2;
        p.flags = i < 3 ? GC_PAWN_MECH : 0;
        p.pos = PT(i + 1, 2);
        gc_pawn_add(&st, &p);
    }
    pr_anim_clear(&g_anim);
    pr_anim_farewell(&g_anim, &st);
    int t = 0, line[3] = { -1, -1, -1 }, beam[3] = { -1, -1, -1 }, off[3] = { -1, -1, -1 };
    for (int k = 0; k < g_anim.n; k++) {
        for (int e = 0; e < g_anim.f[k].nfx; e++) {
            const PrAnimFx *x = &g_anim.f[k].fx[e];
            if (x->kind == PR_ANIM_FX_VOICE)
                line[x->dx] = t;
            if (x->kind == PR_ANIM_FX_ANIM)
                beam[x->at.x - 1] = t;
        }
        for (int i = 0; i < 3; i++)
            if (off[i] < 0 && (gc_pawn_find(&g_anim.f[k].st, i)->flags & GC_PAWN_UNPOWERED))
                off[i] = t;
        t += g_anim.f[k].ms;
    }
    CHECK_EQ(line[0], 0);
    CHECK_EQ(beam[0], PR_LOST_SEEN_MS);
    CHECK_EQ(off[0], PR_BYE_OFF_MS);
    CHECK_EQ(line[1], -1); /* the wreck stays */
    CHECK_EQ(line[2], 4500);
    CHECK_EQ(off[2], 4500 + PR_BYE_OFF_MS);
    CHECK_EQ(t, 9000 + PR_BYE_END_MS);
    CHECK(!(gc_pawn_find(&st, 3)->flags & GC_PAWN_UNPOWERED));
}

TEST(a_dropped_object_lands)
{
    static GcState st, after;
    gc_state_init(&st, 8, 8, 1);
    GcPawn m;
    memset(&m, 0, sizeof m);
    m.id = 1;
    m.team = GC_TEAM_ENEMY;
    m.pos = PT(3, 3);
    m.health = m.max_health = 3;
    gc_pawn_add(&st, &m);
    after = st;
    after.pawns[0].health = 0;
    GcDamage rows[2];
    static GsRowFx fx[2];
    memset(rows, 0, sizeof rows);
    memset(fx, 0, sizeof fx);
    rows[0].x = rows[0].y = 3;
    rows[0].damage = 1000;
    rows[1].x = rows[1].y = 5;
    rows[0].push = rows[1].push = -1;
    fx[0].kind = GS_FX_DROP;
    snprintf(fx[0].image, sizeof fx[0].image, "effects/shotdown_rock.png");
    snprintf(fx[1].sound, sizeof fx[1].sound, "/next");
    pr_anim_clear(&g_anim);
    pr_anim_attack_fx(&g_anim, &st, &after, PT(-1, -1), rows, fx, 2);
    int t = 0, next = -1, land = -1, dead = -1, high = 0, low = -999, shade = 0, last = -1, burst = 0;
    for (int k = 0; k < g_anim.n; k++) {
        const GcPawn *q = gc_pawn_find(&g_anim.f[k].st, 1);
        if (dead < 0 && (!q || q->health <= 0))
            dead = t;
        for (int e = 0; e < g_anim.f[k].nfx; e++) {
            const PrAnimFx *x = &g_anim.f[k].fx[e];
            if (x->kind == PR_ANIM_FX_SOUND && strcmp(x->name, "/next") == 0)
                next = t;
            if (x->kind == PR_ANIM_FX_IMAGE) {
                high = x->dy < high ? x->dy : high;
                low = x->dy > low ? x->dy : low;
            }
            if (x->kind == PR_ANIM_FX_DROP_SHADOW) {
                CHECK(x->dx >= last);
                last = x->dx;
                shade++;
            }
            if (x->kind == PR_ANIM_FX_RUBBLE)
                land = t;
            burst += x->kind == PR_ANIM_FX_BURST && strcmp(x->name, "Emitter_Pod_Burst") == 0;
        }
        t += g_anim.f[k].ms;
    }
    CHECK_EQ(next, 0);
    CHECK_EQ(land, PR_ANIM_DROPPER_MS);
    CHECK_EQ(dead, PR_ANIM_DROPPER_MS);
    CHECK(high < -pr_board_dropper_height() * 9 / 10);
    CHECK(low > -20 && low < 0);
    CHECK_EQ(last, 5);
    CHECK(shade > 20);
    CHECK_EQ(burst, 1);
    pr_anim_clear(&g_anim);
}

TEST(melee_rows_each_lunge)
{
    static GcState st, after;
    gc_state_init(&st, 8, 8, 1);
    GcPawn m;
    memset(&m, 0, sizeof m);
    m.id = 1;
    m.team = GC_TEAM_ENEMY;
    m.pos = PT(3, 3);
    m.health = m.max_health = 3;
    gc_pawn_add(&st, &m);
    after = st;
    GcDamage rows[3];
    static GsRowFx fx[3];
    memset(rows, 0, sizeof rows);
    memset(fx, 0, sizeof fx);
    static const GcPoint at[3] = { { 3, 2 }, { 4, 3 }, { 4, 4 } };
    for (int i = 0; i < 3; i++) {
        rows[i].x = at[i].x;
        rows[i].y = at[i].y;
        rows[i].damage = 1;
        rows[i].push = -1;
        fx[i].kind = i < 2 ? GS_FX_MELEE : GS_FX_NONE;
        fx[i].from = PT(3, 3);
        fx[i].delay = i < 2 ? 0.25f : 0.0f;
        snprintf(fx[i].sound, sizeof fx[i].sound, "/s%d", i);
    }
    pr_anim_clear(&g_anim);
    pr_anim_attack_fx(&g_anim, &st, &after, PT(3, 3), rows, fx, 3);
    int t = 0, nl = 0, lunge[4] = { 0 }, hit[3] = { -1, -1, -1 };
    for (int k = 0; k < g_anim.n; k++) {
        for (int q = 0; q < g_anim.f[k].nslide; q++)
            if (g_anim.f[k].slide[q].hop == 4 && g_anim.f[k].slide[q].part0 == 0 && nl < 4)
                lunge[nl++] = t;
        for (int e = 0; e < g_anim.f[k].nfx; e++)
            if (g_anim.f[k].fx[e].kind == PR_ANIM_FX_SOUND && g_anim.f[k].fx[e].name[0] == '/')
                hit[g_anim.f[k].fx[e].name[2] - '0'] = t;
        t += g_anim.f[k].ms;
    }
    CHECK_EQ(nl, 2);
    CHECK_EQ(lunge[0], 0);
    CHECK_EQ(lunge[1], 250);
    CHECK_EQ(hit[0], PR_ANIM_LUNGE_MS);
    CHECK_EQ(hit[1], 250 + PR_ANIM_LUNGE_MS);
    CHECK_EQ(hit[2], 500);
    pr_anim_clear(&g_anim);
}

/* a charge and nothing else (a Beetle with nothing in its way): the shot's
   speed and the trail (hop 5); AddMove alone: the walk, tile by tile */
TEST(charge_alone_has_its_trail)
{
    for (int charge = 0; charge < 2; charge++) {
        static GcState st, after;
        gc_state_init(&st, 8, 8, 1);
        GcPawn m;
        memset(&m, 0, sizeof m);
        m.id = 1;
        m.team = GC_TEAM_ENEMY;
        m.pos = PT(2, 3);
        m.health = m.max_health = 3;
        gc_pawn_add(&st, &m);
        after = st;
        gc_pawn_find(&after, 1)->pos = PT(2, 0);
        GcDamage row;
        static GsRowFx fx;
        memset(&row, 0, sizeof row);
        memset(&fx, 0, sizeof fx);
        row.x = row.y = -1;
        row.moves = 1;
        row.from = PT(2, 3);
        row.to = PT(2, 0);
        fx.delay = -1.0f;
        fx.kind = charge ? GS_FX_CHARGE : GS_FX_NONE;
        pr_anim_clear(&g_anim);
        pr_anim_attack_fx(&g_anim, &st, &after, PT(2, 3), &row, &fx, 1);
        int trail = 0, glide = 0;
        for (int k = 0; k < g_anim.n; k++)
            for (int q = 0; q < g_anim.f[k].nslide; q++) {
                trail += g_anim.f[k].slide[q].hop == 5;
                glide += g_anim.f[k].ms;
            }
        CHECK_EQ(trail > 0, charge);
        CHECK_EQ(glide, charge ? 3 * PR_ANIM_CHARGE_MS : 3 * PR_ANIM_STEP_MS);
    }
    pr_anim_clear(&g_anim);
}

TEST(teleport_swaps_with_two_strips)
{
    /* preview recording 2026-12-21, Science_Swap: UnitRift where each unit
       leaves, 550 ms later again where it arrives */
    static GcState st, after;
    gc_state_init(&st, 8, 8, 1);
    GcPawn m;
    memset(&m, 0, sizeof m);
    m.team = GC_TEAM_PLAYER;
    m.health = m.max_health = 3;
    m.id = 1;
    m.pos = PT(2, 2);
    gc_pawn_add(&st, &m);
    m.id = 2;
    m.pos = PT(2, 1);
    gc_pawn_add(&st, &m);
    after = st;
    gc_pawn_find(&after, 1)->pos = PT(2, 1);
    gc_pawn_find(&after, 2)->pos = PT(2, 2);
    GcDamage rows[2];
    static GsRowFx fx[2];
    memset(rows, 0, sizeof rows);
    memset(fx, 0, sizeof fx);
    for (int i = 0; i < 2; i++) {
        rows[i].x = rows[i].y = -1;
        rows[i].push = 4;
        rows[i].moves = 1;
        rows[i].from = PT(2, 2 - i);
        rows[i].to = PT(2, 1 + i);
        fx[i].kind = GS_FX_TELEPORT;
        fx[i].delay = i ? -1.0f : 0.0f;
    }
    pr_anim_clear(&g_anim);
    pr_anim_attack_fx(&g_anim, &st, &after, PT(2, 2), rows, fx, 2);
    int t = 0, strips[2] = { 0, 0 }, slides = 0;
    for (int k = 0; k < g_anim.n; k++) {
        for (int e = 0; e < g_anim.f[k].nfx; e++)
            if (strcmp(g_anim.f[k].fx[e].name, "UnitRift") == 0) {
                CHECK(t == 0 || t == PR_ANIM_RIFT_MS);
                strips[t > 0]++;
            }
        for (int q = 0; q < g_anim.f[k].nslide; q++)
            slides += g_anim.f[k].slide[q].hop == 6;
        t += g_anim.f[k].ms;
    }
    CHECK_EQ(strips[0], 2);
    CHECK_EQ(strips[1], 2);
    CHECK(slides >= 2);
    pr_anim_clear(&g_anim);
}

TEST(a_status_acts_at_once)
{
    /* preview recording 2026-12-21, Science_SmokeDefense: no flashes first */
    static GcState st, after;
    gc_state_init(&st, 8, 8, 1);
    after = st;
    gc_tile(&after, PT(3, 3))->flags = GC_TILE_SMOKE;
    GcDamage rows[1];
    static GsRowFx fx[1];
    memset(rows, 0, sizeof rows);
    memset(fx, 0, sizeof fx);
    rows[0].x = rows[0].y = 3;
    rows[0].push = 4;
    rows[0].smoke = 1;
    pr_anim_clear(&g_anim);
    pr_anim_attack_fx(&g_anim, &st, &after, PT(1, 1), rows, fx, 1);
    CHECK(g_anim.n > 0);
    CHECK(gc_tile(&g_anim.f[0].st, PT(3, 3))->flags & GC_TILE_SMOKE);
    pr_anim_clear(&g_anim);
}

TEST(a_bump_hurts_late)
{
    /* preview recordings 2026-12-21: both units' damage PR_ANIM_BUMP_MS after the push */
    static GcState st, after;
    gc_state_init(&st, 8, 8, 1);
    GcPawn m;
    memset(&m, 0, sizeof m);
    m.team = GC_TEAM_ENEMY;
    m.health = m.max_health = 3;
    m.id = 1;
    m.pos = PT(2, 2);
    gc_pawn_add(&st, &m);
    m.id = 2;
    m.pos = PT(3, 2);
    gc_pawn_add(&st, &m);
    after = st;
    GcDamage rows[1];
    static GsRowFx fx[1];
    memset(rows, 0, sizeof rows);
    memset(fx, 0, sizeof fx);
    rows[0].x = rows[0].y = 2;
    rows[0].push = 1;
    snprintf(fx[0].anim, sizeof fx[0].anim, "airpush_1");
    gc_apply_effect(&after, rows, 1);
    CHECK_EQ(gc_pawn_find(&after, 1)->health, 2);
    CHECK_EQ(gc_pawn_find(&after, 2)->health, 2);
    pr_anim_clear(&g_anim);
    pr_anim_attack_fx(&g_anim, &st, &after, PT(1, 2), rows, fx, 1);
    int t = 0, seen = -1;
    for (int k = 0; k < g_anim.n; k++) {
        int h1 = gc_pawn_find(&g_anim.f[k].st, 1)->health, h2 = gc_pawn_find(&g_anim.f[k].st, 2)->health;
        CHECK_EQ(h1, h2);
        if (h1 < 3 && seen < 0)
            seen = t;
        t += g_anim.f[k].ms;
    }
    CHECK_EQ(seen, PR_ANIM_BUMP_MS);
    pr_anim_clear(&g_anim);
}

/* rows on a board, with their animation */
static void hit(GcState *st, GcState *after, GcDamage row)
{
    static GsRowFx fx[1];
    memset(fx, 0, sizeof fx);
    snprintf(fx[0].anim, sizeof fx[0].anim, "airpush_1");
    *after = *st;
    gc_apply_effect(after, &row, 1);
    pr_anim_clear(&g_anim);
    pr_anim_attack_fx(&g_anim, st, after, PT(0, 2), &row, fx, 1);
}

TEST(what_waits_acts_at_the_arrival) /* VM lab 2026-12-26, tools/vm/statelab.py */
{
    for (int k = 0; k < 6; k++) { /* fire, acid, a mine, a building, a frozen mountain, a building that resists */
        static GcState st, after;
        gc_state_init(&st, 8, 8, 1);
        GcPawn m;
        memset(&m, 0, sizeof m);
        m.team = GC_TEAM_ENEMY;
        m.health = m.max_health = 5;
        m.id = 1;
        m.pos = PT(2, 2);
        gc_pawn_add(&st, &m);
        st.power = 5;
        GcTile *t = gc_tile(&st, PT(3, 2));
        if (k < 3)
            t->flags |= k == 0 ? GC_TILE_FIRE : k == 1 ? GC_TILE_ACID : GC_TILE_ITEM;
        if (k == 2)
            st.item_kind = GC_ITEM_FREEZE;
        if (k == 3 || k == 5) {
            t->terrain = 1;
            t->flags |= GC_TILE_BUILDING;
            t->health = 2;
            st.grid_defense = k == 5 ? 100 : 0;
        }
        if (k == 4) {
            t->terrain = 4;
            t->flags |= GC_TILE_FROZEN;
            t->health = 2;
        }
        GcDamage row;
        memset(&row, 0, sizeof row);
        row.x = row.y = 2;
        row.damage = 2;
        row.push = 1;
        hit(&st, &after, row);
        uint32_t flag = k == 0 ? GC_PAWN_FIRE : k == 1 ? GC_PAWN_ACID : k == 2 ? GC_PAWN_FROZEN : 0;
        if (flag)
            CHECK(gc_pawn_find(&after, 1)->flags & flag);
        CHECK_EQ(gc_pawn_find(&g_anim.f[0].st, 1)->health, 3); /* the hit at once */
        int t0 = 0, seen = -1, label = -1, splash = -1;
        for (int i = 0; i < g_anim.n; i++) {
            const GcState *f = &g_anim.f[i].st;
            const GcTile *z = gc_tile_c(f, PT(3, 2));
            int on = k < 3 ? (gc_pawn_find((GcState *)f, 1)->flags & flag) != 0 : k == 3 ? f->power == 4 && z->health == 1 : k == 4 ? !(z->flags & GC_TILE_FROZEN)
                     : gc_pawn_find((GcState *)f, 1)->health == 2;
            if (k == 3)
                CHECK_EQ(f->power == 4, z->health == 1); /* together */
            if (on && seen < 0)
                seen = t0;
            for (int j = 0; j < g_anim.f[i].nfx; j++) {
                if (strcmp(g_anim.f[i].fx[j].name, "Alert_Resisted") == 0)
                    label = t0;
                if (strcmp(g_anim.f[i].fx[j].name, "Splash_acid") == 0)
                    splash = t0;
            }
            t0 += g_anim.f[i].ms;
        }
        CHECK_EQ(seen, k < 3 ? PR_ANIM_PUSH_MS : PR_ANIM_BUMP_MS);
        CHECK_EQ(label, k == 5 ? PR_ANIM_BUMP_MS : -1);
        CHECK_EQ(splash, k == 1 ? PR_ANIM_PUSH_MS : -1);
    }
    pr_anim_clear(&g_anim);
}

TEST(leap_time_is_the_same_for_any_distance)
{
    for (int d = 2; d <= 4; d += 2) {
        static GcState st, after;
        gc_state_init(&st, 8, 8, 1);
        GcPawn m;
        memset(&m, 0, sizeof m);
        m.id = 1;
        m.team = GC_TEAM_PLAYER;
        m.pos = PT(1, 1);
        m.health = m.max_health = 3;
        gc_pawn_add(&st, &m);
        after = st;
        gc_pawn_find(&after, 1)->pos = PT(1 + d, 1);
        GcDamage rows[1];
        static GsRowFx fx[1];
        memset(rows, 0, sizeof rows);
        memset(fx, 0, sizeof fx);
        rows[0].x = rows[0].y = -1;
        rows[0].moves = 1;
        rows[0].from = PT(1, 1);
        rows[0].to = PT(1 + d, 1);
        fx[0].kind = GS_FX_LEAP;
        fx[0].delay = -1.0f; /* FULL_DELAY */
        pr_anim_clear(&g_anim);
        pr_anim_attack_fx(&g_anim, &st, &after, PT(1, 1), rows, fx, 1);
        int k = 0;
        while (k < g_anim.n && !(g_anim.f[k].nslide && g_anim.f[k].slide[0].hop == 3))
            k++;
        CHECK(k < g_anim.n);
        CHECK_EQ(g_anim.f[k].ms, 800);
        CHECK_EQ(g_anim.f[k].slide[0].dx, -d);
        CHECK_EQ(g_anim.f[k + 1].nslide, 0); /* landed at the impact */
    }
    pr_anim_clear(&g_anim);
}

TEST(mine_blast_after_a_move)
{
    gc_state_init(&g_st, 5, 5, 1);
    add(1, "TestMech", 0, 0, GC_TEAM_PLAYER, GC_PAWN_MECH);
    g_st.tiles[0 * 5 + 2].flags |= GC_TILE_ITEM;
    g_st.item_kind = GC_ITEM_DEATH;
    static GcState after;
    after = g_st;
    gc_pawn_find(&after, 1)->pos = PT(2, 0);
    gc_pawn_find(&after, 1)->health = 0;
    after.tiles[0 * 5 + 2].flags &= ~(uint32_t)GC_TILE_ITEM;
    pr_anim_clear(&g_anim);
    pr_anim_items(&g_anim, &g_st, &after);
    CHECK_EQ(g_anim.n, 1);
    CHECK_EQ(g_anim.f[0].nfx, 1);
    CHECK(strcmp(g_anim.f[0].fx[0].name, "ExploAir2") == 0);
    CHECK(g_anim.f[0].fx[0].at.x == 2 && g_anim.f[0].fx[0].at.y == 0);
    /* the mine stayed: nothing */
    pr_anim_clear(&g_anim);
    pr_anim_items(&g_anim, &g_st, &g_st);
    CHECK_EQ(g_anim.n, 0);
    /* a freeze mine: no blast */
    g_st.item_kind = GC_ITEM_FREEZE;
    pr_anim_items(&g_anim, &g_st, &after);
    CHECK_EQ(g_anim.n, 0);
}

static int burrow_length(void *ctx, const char *name)
{
    (void)ctx;
    return strcmp(name, "pawn_emerge:Burrower1") == 0 ? 600 : -1;
}

TEST(burrower_moves_underground)
{
    /* tester K24: a Burrower's move is its burrow at the start and its
       emergence at the end tile, not a walk */
    gc_state_init(&g_st, 5, 5, 1);
    add(7, "Burrower1", 0, 0, GC_TEAM_ENEMY, GC_PAWN_BURROWS);
    pr_anim_set_length(burrow_length, NULL);
    pr_anim_clear(&g_anim);
    pr_anim_move(&g_anim, &g_st, 7, PT(3, 0));
    CHECK_EQ(g_anim.n, 2);
    CHECK_EQ(g_anim.f[0].ms, 600);
    CHECK_EQ(g_anim.f[0].fx[0].kind, PR_ANIM_FX_REVERSE);
    CHECK(g_anim.f[0].fx[0].at.x == 0 && g_anim.f[0].fx[0].at.y == 0);
    CHECK(!gc_in_board(&g_anim.f[0].st, gc_pawn_find(&g_anim.f[0].st, 7)->pos));
    CHECK_EQ(g_anim.f[1].fx[0].kind, PR_ANIM_FX_ANIM);
    CHECK(g_anim.f[1].fx[0].at.x == 3 && g_anim.f[1].fx[0].at.y == 0);
    CHECK(gc_pawn_find(&g_anim.f[1].st, 7)->flags & GC_PAWN_DEAD); /* hidden while it comes up */
    /* another walker: a walk (3 steps) */
    add(8, "Other", 0, 1, GC_TEAM_ENEMY, 0);
    pr_anim_clear(&g_anim);
    pr_anim_move(&g_anim, &g_st, 8, PT(3, 1));
    CHECK_EQ(g_anim.n, 3);
    pr_anim_set_length(NULL, NULL);
}

static int death_length(void *ctx, const char *name)
{
    (void)ctx;
    return strcmp(name, "pawn_death:Other") == 0 ? 700 : strcmp(name, "Splash") == 0 ? 630 : strcmp(name, "pawn:Other") == 0 ? 100 :
           strcmp(name, "explo_fire1") == 0 ? 750 : strcmp(name, "ExploAir1") == 0 ? 500 : -1;
}

static int emerge_length(void *ctx, const char *name)
{
    return strcmp(name, "pawn_emerge:Other") == 0 ? 900 : death_length(ctx, name);
}

TEST(custom_tiles_in_a_wave)
{
    /* tester 2026-11-27 (Terraformer): two groups of tile changes, the
       second 0.5 s after the first (the effect's AddDelay) */
    gc_state_init(&g_st, 6, 6, 1);
    static GcState after;
    after = g_st;
    gc_tile(&after, PT(1, 1))->terrain = 7; /* sand */
    gc_tile(&after, PT(1, 2))->terrain = 7;
    GcDamage rows[5];
    GsRowFx fx[5];
    memset(rows, 0, sizeof rows);
    memset(fx, 0, sizeof fx);
    for (int i = 0; i < 5; i++)
        rows[i].push = 4;
    rows[0].x = rows[0].y = -1;
    fx[0].delay = 0.5f;
    rows[1].x = 1;
    rows[1].y = 1;
    snprintf(fx[1].script, sizeof fx[1].script, "Board:SetCustomTile(Point(1,1),\"\")");
    rows[2].x = rows[2].y = -1;
    fx[2].delay = 0.5f;
    rows[3].x = 1;
    rows[3].y = 2;
    snprintf(fx[3].script, sizeof fx[3].script, "Board:SetCustomTile(Point(1,2),\"\")");
    rows[4].x = rows[4].y = -1;
    fx[4].delay = 0.5f;
    pr_anim_set_length(death_length, NULL);
    pr_anim_clear(&g_anim);
    pr_anim_attack_fx(&g_anim, &g_st, &after, PT(0, 0), rows, fx, 5);
    int t = 0, first = -1, second = -1;
    for (int k = 0; k < g_anim.n; t += g_anim.f[k++].ms) {
        if (first < 0 && gc_tile(&g_anim.f[k].st, PT(1, 1))->terrain == 7)
            first = t;
        if (second < 0 && gc_tile(&g_anim.f[k].st, PT(1, 2))->terrain == 7)
            second = t;
    }
    CHECK_EQ(first, 500); /* after the first delay */
    CHECK_EQ(second, 1000);
}

static GcPawn *put_unit(GcState *st, int id, int x, int y, int hp, int team)
{
    GcPawn v;
    memset(&v, 0, sizeof v);
    v.id = id;
    snprintf(v.type, sizeof v.type, "Other");
    v.pos = PT((int8_t)x, (int8_t)y);
    v.health = (int16_t)hp;
    v.max_health = 5;
    v.team = (int8_t)team;
    gc_pawn_add(st, &v);
    return gc_pawn_find(st, id);
}

static int frame_has(const PrAnimFrame *f, int kind, const char *name)
{
    for (int k = 0; k < f->nfx; k++)
        if (f->fx[k].kind == kind && strcmp(f->fx[k].name, name) == 0)
            return 1;
    return 0;
}

/* The Void Shocker (VM videos 2026-12-26): the attack first, then the hit with
   the lightning and the weapon's name; a Vek that it kills is alive till then */
TEST(void_shocker_after_the_attack)
{
    pr_anim_set_length(death_length, NULL);
    for (int hp = 1; hp <= 3; hp += 2) {
        gc_state_init(&g_st, 6, 6, 1);
        put_unit(&g_st, 5, 1, 1, hp, GC_TEAM_ENEMY)->flags = GC_PAWN_QUEUED;
        g_st.void_shock = 1;
        GcDamage row;
        GsRowFx fx;
        memset(&row, 0, sizeof row);
        memset(&fx, 0, sizeof fx);
        snprintf(fx.anim, sizeof fx.anim, "ExploAir1");
        row.x = 2, row.y = 1, row.damage = 1, row.push = 4, row.terrain = 10;
        static GcState after;
        after = g_st;
        gc_queued_attack(&after, 5, &row, 1);
        pr_anim_clear(&g_anim);
        pr_anim_attack_fx(&g_anim, &g_st, &after, PT(1, 1), &row, &fx, 1);
        CHECK(g_anim.n >= 2);
        const PrAnimFrame *last = &g_anim.f[g_anim.n - 1];
        CHECK(frame_has(last, PR_ANIM_FX_ALERT, "Passive_VoidShock_Name"));
        CHECK(frame_has(last, PR_ANIM_FX_ANIM, "LightningBolt_Animated"));
        CHECK_EQ(frame_has(last, PR_ANIM_FX_ANIM, "pawn_death:Other") || frame_has(last, PR_ANIM_FX_HOLD, "pawn_death:Other"), hp == 1);
        for (int i = 0; i < g_anim.n - 1; i++) {
            const GcPawn *p = gc_pawn_find(&g_anim.f[i].st, 5);
            CHECK(p && p->health == hp);
            CHECK(!frame_has(&g_anim.f[i], PR_ANIM_FX_ALERT, "Passive_VoidShock_Name"));
        }
        const GcPawn *p = gc_pawn_find(&g_anim.f[g_anim.n - 1].st, 5);
        CHECK(hp == 1 ? !p || p->health <= 0 : p && p->health == 2);
    }
    pr_anim_set_length(NULL, NULL);
}

/* Nanofilter Mending (VM videos 2026-12-26): the smoke stands on the mech's
   tile, then it is gone and the mech has the look of a repair */
TEST(smoke_mends_after_the_attack)
{
    gc_state_init(&g_st, 6, 6, 1);
    put_unit(&g_st, 0, 1, 1, 2, GC_TEAM_PLAYER)->flags = GC_PAWN_MECH | GC_PAWN_FIRE;
    g_st.squad = GC_SQ_HEAL_SMOKE;
    GcDamage row;
    GsRowFx fx;
    memset(&row, 0, sizeof row);
    memset(&fx, 0, sizeof fx);
    snprintf(fx.anim, sizeof fx.anim, "ExploAir1");
    row.x = 1, row.y = 1, row.push = 4, row.terrain = 10, row.smoke = 1;
    static GcState after;
    after = g_st;
    gc_apply_effect(&after, &row, 1);
    CHECK_EQ(gc_pawn_find(&after, 0)->health, 3);
    pr_anim_clear(&g_anim);
    pr_anim_attack_fx(&g_anim, &g_st, &after, PT(1, 1), &row, &fx, 1);
    CHECK(g_anim.n >= 2);
    const PrAnimFrame *hit = &g_anim.f[g_anim.n - 2], *last = &g_anim.f[g_anim.n - 1];
    CHECK_EQ(gc_pawn_find((GcState *)&hit->st, 0)->health, 2);
    CHECK(gc_tile((GcState *)&hit->st, PT(1, 1))->flags & GC_TILE_SMOKE);
    CHECK(frame_has(last, PR_ANIM_FX_HEAL, ""));
    CHECK_EQ(gc_pawn_find((GcState *)&last->st, 0)->health, 3);
    CHECK(!(gc_tile((GcState *)&last->st, PT(1, 1))->flags & GC_TILE_SMOKE));
    int n = g_anim.n; /* an old repair is not shown again */
    pr_anim_mends(&g_anim, &after, &after);
    CHECK_EQ(g_anim.n, n);
}

/* A unit that explodes as it dies does so when the whole effect has ended: its
   push, the strips of all rows (VM lab 2026-12-26: vol_push, r_anim, r_else,
   r_later); the units beside it lose their health then, one that dies of it
   explodes after that (gs_death_blast) */
TEST(explosions_wait_for_the_attack)
{
    GsScript *gs = gs_open(GRIDCORE_TEST_GAME "/");
    gs_install_engine(gs, &gs_engine_measured);
    gs_load_game(gs, NULL, NULL);
    char err[200] = "";
    CHECK_EQ(gs_play_init(gs, err, sizeof err), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "Other = { Health = 1, Explodes = true } Firm = { Health = 5 }\n"), 0);
    pr_anim_set_length(death_length, NULL);
    for (int c = 0; c < 3; c++) { /* 0: a push; 1: a strip of 500 ms, no push; 2: as 1, the next unit explodes too */
        gc_state_init(&g_st, 6, 6, 1);
        put_unit(&g_st, 5, 1, 1, 1, GC_TEAM_ENEMY);
        int d = c == 0; /* the push moves it one tile */
        GcPawn *q = put_unit(&g_st, 6, 2 + d, 1, c == 2 ? 1 : 5, GC_TEAM_ENEMY);
        if (c != 2)
            snprintf(q->type, sizeof q->type, "Firm");
        GcDamage row;
        GsRowFx fx;
        memset(&row, 0, sizeof row);
        memset(&fx, 0, sizeof fx);
        row.x = 1, row.y = 1, row.damage = 1, row.push = c == 0 ? 1 : 4, row.terrain = 10;
        fx.kind = GS_FX_MELEE;
        if (c > 0)
            snprintf(fx.anim, sizeof fx.anim, "ExploAir1");
        static GcState after;
        after = g_st;
        gc_apply_effect(&after, &row, 1);
        gs_death_effects(gs, &after, 1);
        CHECK_EQ((uint8_t)(after.blast_n - g_st.blast_n), c == 2 ? 2 : 1);
        pr_anim_clear(&g_anim);
        pr_anim_attack_fx(&g_anim, &g_st, &after, PT(0, 1), &row, &fx, 1);
        int hit = -1, t = 0, first = -1, n = 0, hurt = -1;
        for (int i = 0; i < g_anim.n; i++) {
            const PrAnimFrame *f = &g_anim.f[i];
            const GcPawn *p = gc_pawn_find((GcState *)&f->st, 6);
            if (hit < 0 && (c == 0 ? f->nslide > 0 : frame_has(f, PR_ANIM_FX_ANIM, "ExploAir1")))
                hit = t;
            if (frame_has(f, PR_ANIM_FX_ANIM, "explo_fire1")) {
                n++;
                first = first < 0 ? t : first;
            }
            if (hurt < 0 && (!p || p->health < (c == 2 ? 1 : 5)))
                hurt = t;
            t += f->ms;
        }
        CHECK(hit >= 0);
        CHECK_EQ(n, c == 2 ? 2 : 1);
        CHECK_EQ(hurt, first);
        if (c == 0)
            CHECK(first - hit >= PR_ANIM_PUSH_MS && first - hit < PR_ANIM_PUSH_MS + 70);
        else
            CHECK(first - hit >= 500 && first - hit < 570);
    }
    pr_anim_set_length(NULL, NULL);
    gs_close(gs);
}

TEST(death_on_the_tile_it_ended)
{
    /* tester 2026-12-18: a Vek thrown to another tile (a move row, not a
       push) died on the tile it started on; the core records where it died */
    gc_state_init(&g_st, 6, 6, 1);
    GcPawn v;
    memset(&v, 0, sizeof v);
    v.id = 5;
    snprintf(v.type, sizeof v.type, "Other");
    v.pos = PT(1, 1);
    v.health = 2;
    v.team = GC_TEAM_ENEMY;
    gc_pawn_add(&g_st, &v);
    static GcState after;
    after = g_st;
    gc_pawn_remove(&after, 5);
    after.death_count = 1;
    after.deaths[0].id = 5;
    snprintf(after.deaths[0].type, sizeof after.deaths[0].type, "Other");
    after.deaths[0].pos = PT(4, 1);
    GcDamage rows[1];
    GsRowFx fx[1];
    memset(rows, 0, sizeof rows);
    memset(fx, 0, sizeof fx);
    rows[0].x = rows[0].y = -1;
    rows[0].push = 4;
    rows[0].moves = 1;
    rows[0].from = PT(1, 1);
    rows[0].to = PT(4, 1);
    pr_anim_set_length(death_length, NULL);
    pr_anim_clear(&g_anim);
    pr_anim_attack_fx(&g_anim, &g_st, &after, PT(0, 0), rows, fx, 1);
    int at_end = 0, at_start = 0;
    for (int i = 0; i < g_anim.n; i++)
        for (int k = 0; k < g_anim.f[i].nfx; k++)
            if (strcmp(g_anim.f[i].fx[k].name, "pawn_death:Other") == 0) {
                at_end += g_anim.f[i].fx[k].at.x == 4 && g_anim.f[i].fx[k].at.y == 1;
                at_start += g_anim.f[i].fx[k].at.x == 1 && g_anim.f[i].fx[k].at.y == 1;
            }
    CHECK(at_end > 0);
    CHECK_EQ(at_start, 0);
    /* after the script's death step: deaths[] empty, the kept copy (shown) */
    after.death_count = 0;
    after.shown_count = 1;
    after.shown[0].id = 5;
    after.shown[0].pos = PT(4, 1);
    pr_anim_clear(&g_anim);
    pr_anim_attack_fx(&g_anim, &g_st, &after, PT(0, 0), rows, fx, 1);
    at_end = at_start = 0;
    for (int i = 0; i < g_anim.n; i++)
        for (int k = 0; k < g_anim.f[i].nfx; k++)
            if (strcmp(g_anim.f[i].fx[k].name, "pawn_death:Other") == 0) {
                at_end += g_anim.f[i].fx[k].at.x == 4 && g_anim.f[i].fx[k].at.y == 1;
                at_start += g_anim.f[i].fx[k].at.x == 1 && g_anim.f[i].fx[k].at.y == 1;
            }
    CHECK(at_end > 0);
    CHECK_EQ(at_start, 0);
    pr_anim_set_length(NULL, NULL);
}

static int has(const PrPlay *p, int x, int y, int icon)
{
    int n = 0;
    for (int k = 0; k < PR_ICON_SLOTS; k++)
        n += (p->icons[y * 6 + x][k] & ~PR_ICON_HIGHLIGHT) == icon;
    return n;
}

TEST(aim_icons_of_special_rows)
{
    /* preview recordings 2026-12-21 and 22: the crack weapons, the KO
       weapons, Confuse, the skull tiles (Support_Destruct) */
    static const struct { const char *set; int health, cracked, icon, not_icon, mark; } c[] = {
        { "d.iDamage = 0 d.iCrack = 1", 3, 0, PR_ICON_CRACK, PR_ICON_HOLE, -1 },
        { "d.iDamage = 1 d.iCrack = 1", 3, 1, PR_ICON_HOLE, PR_ICON_CRACK, PR_MARK_HURT },
        { "d.bKO_Effect = true", 2, 0, PR_ICON_KO, PR_ICON_KILL, PR_MARK_HURT },
        { "d.iDamage = 0 d.iPush = 6", 3, 0, PR_ICON_FLIP, PR_ICON_FLIP_OFF, PR_MARK_PUSHED },
        { "d.iDamage = 1000", 3, 0, PR_ICON_KILL, PR_ICON_KO, PR_MARK_HURT },
    };
    for (int i = 0; i < 5; i++) {
        GsScript *gs = gs_open(GRIDCORE_TEST_GAME "/");
        gs_install_engine(gs, &gs_engine_measured);
        gs_load_game(gs, NULL, NULL);
        char err[200], lua[300];
        CHECK_EQ(gs_play_init(gs, err, sizeof err), 0);
        CHECK_EQ(luaL_dostring(gs_lua(gs), TEST_LUA), 0);
        snprintf(lua, sizeof lua, "function Test_Gun:GetSkillEffect(p1, p2) local fx, d = SkillEffect(), SpaceDamage(p2, 2) %s fx:AddDamage(d) return fx end", c[i].set);
        CHECK_EQ(luaL_dostring(gs_lua(gs), lua), 0);
        gc_state_init(&g_st, 6, 6, 1);
        g_st.turn = 1;
        g_st.team = GC_TEAM_PLAYER;
        add(1, "TestMech", 2, 2, GC_TEAM_PLAYER, GC_PAWN_MECH | GC_PAWN_MASSIVE | GC_PAWN_ACTIVE);
        add(50, "Enemy", 3, 2, GC_TEAM_ENEMY, 0);
        gc_pawn_find(&g_st, 50)->health = (int16_t)c[i].health;
        if (c[i].cracked)
            gc_tile(&g_st, PT(3, 2))->flags |= GC_TILE_CRACKED;
        memset(&g_p, 0, sizeof g_p);
        pr_play_begin(&g_p, gs, &g_st);
        pr_play_button(&g_p, GP_A, PT(2, 2));
        pr_play_button(&g_p, GP_R1, PT(2, 2));
        CHECK_EQ(pr_play_hover(&g_p, PT(3, 2)), 1);
        CHECK_EQ(has(&g_p, 3, 2, c[i].icon), 1);
        CHECK_EQ(has(&g_p, 3, 2, c[i].not_icon), 0);
        if (c[i].mark >= 0)
            CHECK_EQ(g_p.marks[2 * 6 + 3], c[i].mark);
        gs_close(gs);
    }
}

TEST(a_unit_on_two_tiles) /* the dam and the train in the aim (VM lab 2026-12-26) */
{
    for (int far = 0; far < 2; far++) {
        GsScript *gs = gs_open(GRIDCORE_TEST_GAME "/");
        gs_install_engine(gs, &gs_engine_measured);
        gs_load_game(gs, NULL, NULL);
        char err[200];
        CHECK_EQ(gs_play_init(gs, err, sizeof err), 0);
        CHECK_EQ(luaL_dostring(gs_lua(gs), TEST_LUA), 0);
        CHECK_EQ(luaL_dostring(gs_lua(gs), "function Test_Gun:GetSkillEffect(p1, p2) local fx, d = SkillEffect(), SpaceDamage(p2, 2) d.iPush = 1 fx:AddDamage(d) return fx end"), 0);
        gc_state_init(&g_st, 6, 6, 1);
        g_st.turn = 1;
        g_st.team = GC_TEAM_PLAYER;
        add(1, "TestMech", 2, 2, GC_TEAM_PLAYER, GC_PAWN_MECH | GC_PAWN_MASSIVE | GC_PAWN_ACTIVE);
        add(50, "Enemy", 3, 2 - far, GC_TEAM_ENEMY, GC_PAWN_UNPUSHABLE);
        gc_pawn_find(&g_st, 50)->extra_count = 1;
        gc_pawn_find(&g_st, 50)->extra[0] = PT(0, 1);
        memset(&g_p, 0, sizeof g_p);
        pr_play_begin(&g_p, gs, &g_st);
        pr_play_button(&g_p, GP_A, PT(2, 2));
        pr_play_button(&g_p, GP_R1, PT(2, 2));
        CHECK_EQ(pr_play_hover(&g_p, PT(3, 2)), 1);
        CHECK_EQ(gc_pawn_find(&g_p.view, 50)->health, 1);
        CHECK_EQ(g_p.marks[2 * 6 + 3], PR_MARK_HURT);
        CHECK(g_p.marks[(far ? 1 : 3) * 6 + 3] != PR_MARK_HURT);
        CHECK_EQ(has(&g_p, 3, 2, PR_ICON_DAMAGE + 1), 1);
        CHECK_EQ(has(&g_p, 3, far ? 1 : 3, PR_ICON_DAMAGE + 1), 0); /* the number on the hit tile only */
        CHECK_EQ(has(&g_p, 3, 2, PR_ICON_PUSH_GUARD + 1), 1);                             /* and the shield */
        CHECK_EQ(has(&g_p, 3, 2, PR_ICON_BOX_OFF), 0);
        CHECK_EQ(has(&g_p, 3, far ? 1 : 3, PR_ICON_STATUS), 0); /* no grey outline */
        gs_close(gs);
    }
}

TEST(a_push_that_kills) /* the aim's arrow and the mech under the cursor (VM lab 2026-12-26) */
{
    GsScript *gs = gs_open(GRIDCORE_TEST_GAME "/");
    gs_install_engine(gs, &gs_engine_measured);
    gs_load_game(gs, NULL, NULL);
    char err[200];
    CHECK_EQ(gs_play_init(gs, err, sizeof err), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), TEST_LUA), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "function Test_Gun:GetSkillEffect(p1, p2) local fx, d = SkillEffect(), SpaceDamage(p2, 9) d.iPush = 1 fx:AddDamage(d) return fx end"), 0);
    for (int k = 0; k < 5; k++) { /* free, water, a rock, the edge, a unit that no push moves */
        int x = k == 3 ? 5 : 3;
        gc_state_init(&g_st, 6, 6, 1);
        g_st.turn = 1;
        g_st.team = GC_TEAM_PLAYER;
        add(1, "TestMech", (int8_t)(x - 1), 2, GC_TEAM_PLAYER, GC_PAWN_MECH | GC_PAWN_MASSIVE | GC_PAWN_ACTIVE);
        add(50, "Enemy", (int8_t)x, 2, GC_TEAM_ENEMY, k == 4 ? GC_PAWN_UNPUSHABLE : 0);
        if (k == 1)
            gc_tile(&g_st, PT(4, 2))->terrain = 3;
        if (k == 2)
            add(51, "Enemy", 4, 2, GC_TEAM_ENEMY, 0);
        memset(&g_p, 0, sizeof g_p);
        pr_play_begin(&g_p, gs, &g_st);
        if (k == 0) { /* nothing selected, the cursor on the mech: its move range in the pale green, not its own tile */
            CHECK_EQ(pr_play_hover(&g_p, PT(2, 2)), 1);
            CHECK_EQ(g_p.marks[2 * 6 + 1], PR_MARK_REACH);
            CHECK(g_p.marks[2 * 6 + 2] != PR_MARK_REACH);
            CHECK_EQ(pr_play_hover(&g_p, PT(2, 2)), 0);
            CHECK_EQ(pr_play_hover(&g_p, PT(5, 5)), 1);
            CHECK(g_p.marks[2 * 6 + 1] != PR_MARK_REACH);
        }
        pr_play_button(&g_p, GP_A, PT(x - 1, 2));
        pr_play_button(&g_p, GP_R1, PT(x - 1, 2));
        CHECK_EQ(pr_play_hover(&g_p, PT(x, 2)), 1);
        CHECK_EQ(has(&g_p, x, 2, PR_ICON_PUSH + 1), k == 0 || k == 1);
        CHECK_EQ(has(&g_p, x, 2, PR_ICON_PUSH_HIT + 1), k == 2);
        CHECK_EQ(has(&g_p, x, 2, PR_ICON_PUSH_OFF + 1), k == 3);
        CHECK_EQ(has(&g_p, x, 2, PR_ICON_PUSH_GUARD + 1), k == 4);
    }
    gs_close(gs);
}

TEST(aims_at_things_and_into_things) /* VM lab 2026-12-26, tools/vm/statelab.py */
{
    GsScript *gs = gs_open(GRIDCORE_TEST_GAME "/");
    gs_install_engine(gs, &gs_engine_measured);
    gs_load_game(gs, NULL, NULL);
    char err[200];
    CHECK_EQ(gs_play_init(gs, err, sizeof err), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), TEST_LUA), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "function Test_Gun:GetSkillEffect(p1, p2) local fx, d = SkillEffect(), SpaceDamage(p2, 2) d.iPush = 1 fx:AddDamage(d) return fx end"), 0);
    for (int k = 0; k < 7; k++) { /* at a building in ice, with a shield, a mountain in ice; a Vek into a building, into one with a shield; into a chasm, a frozen Vek into a unit */
        gc_state_init(&g_st, 6, 6, 1);
        g_st.turn = 1;
        g_st.team = GC_TEAM_PLAYER;
        add(1, "TestMech", 2, 2, GC_TEAM_PLAYER, GC_PAWN_MECH | GC_PAWN_MASSIVE | GC_PAWN_ACTIVE);
        GcTile *t = gc_tile(&g_st, PT(k < 3 ? 3 : 4, 2));
        if (k >= 3) {
            add(50, "Enemy", 3, 2, GC_TEAM_ENEMY, k == 6 ? GC_PAWN_FROZEN : 0);
            gc_pawn_find(&g_st, 50)->health = gc_pawn_find(&g_st, 50)->max_health = 5;
        }
        if (k == 5)
            t->terrain = 9;
        else if (k == 6)
            add(51, "Enemy", 4, 2, GC_TEAM_ENEMY, 0);
        else {
            t->terrain = k == 2 ? 4 : 1;
            t->health = 2;
            t->flags |= (k == 2 ? 0 : GC_TILE_BUILDING) | (k == 0 || k == 2 ? GC_TILE_FROZEN : k == 1 || k == 4 ? GC_TILE_SHIELD : 0);
        }
        memset(&g_p, 0, sizeof g_p);
        pr_play_begin(&g_p, gs, &g_st);
        pr_play_button(&g_p, GP_A, PT(2, 2));
        pr_play_button(&g_p, GP_R1, PT(2, 2));
        CHECK_EQ(pr_play_hover(&g_p, PT(3, 2)), 1);
        CHECK_EQ(has(&g_p, 3, 2, PR_ICON_ICE), k == 0 || k == 2 || k == 6);
        CHECK_EQ(has(&g_p, 3, 2, PR_ICON_SHIELD), k == 1);
        CHECK_EQ(has(&g_p, 3, 2, PR_ICON_DAMAGE + 1), k >= 3 && k < 6);
        if (k < 3)
            continue;
        CHECK_EQ(has(&g_p, 3, 2, PR_ICON_PUSH_HIT + 1), k != 5); /* the star, also when ice takes the hit */
        CHECK_EQ(has(&g_p, 3, 2, PR_ICON_PUSH + 1), k == 5);
        CHECK_EQ(has(&g_p, 4, 2, PR_ICON_POWER), k == 3); /* a bolt goes; no number, no red tile */
        CHECK_EQ(has(&g_p, 4, 2, PR_ICON_DAMAGE), 0);
        CHECK(g_p.marks[2 * 6 + 4] != PR_MARK_HURT);
        if (k == 5) /* only the hit's loss */
            CHECK(g_p.nhp == 1 && g_p.hp_ids[0] == 50 && g_p.hp_before[0] == 5 && g_p.hp_after[0] == 3);
    }
    gs_close(gs);
}

TEST(a_mech_stands_at_its_move_target) /* VM lab 2026-12-26: its grey copy at the start */
{
    GsScript *gs = gs_open(GRIDCORE_TEST_GAME "/");
    gs_install_engine(gs, &gs_engine_measured);
    gs_load_game(gs, NULL, NULL);
    char err[200];
    CHECK_EQ(gs_play_init(gs, err, sizeof err), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), TEST_LUA), 0);
    gc_state_init(&g_st, 6, 6, 1);
    g_st.turn = 1;
    g_st.team = GC_TEAM_PLAYER;
    add(1, "TestMech", 2, 2, GC_TEAM_PLAYER, GC_PAWN_MECH | GC_PAWN_MASSIVE | GC_PAWN_ACTIVE);
    memset(&g_p, 0, sizeof g_p);
    pr_play_begin(&g_p, gs, &g_st);
    pr_play_button(&g_p, GP_A, PT(2, 2));
    static PrBoard bd;
    for (int k = 0; k < 3; k++) {
        GcPoint c = k == 1 ? PT(3, 2) : k == 2 ? PT(5, 5) : PT(2, 2);
        pr_play_hover(&g_p, c);
        CHECK_EQ(pr_play_going(&g_p), k == 1);
        GcPoint at = gc_pawn_find((GcState *)pr_play_state(&g_p), 1)->pos, real = gc_pawn_find(&g_p.b.st, 1)->pos;
        CHECK(at.x == (k == 1 ? 3 : 2) && at.y == 2 && real.x == 2 && real.y == 2);
        CHECK_EQ(pr_play_aim_ghosts(&g_p, &bd), k == 1);
        CHECK_EQ(bd.nghost, k == 1);
    }
    pr_play_hover(&g_p, PT(3, 2));
    pr_play_button(&g_p, GP_A, PT(3, 2)); /* it goes: no copy any more */
    CHECK_EQ(pr_play_going(&g_p), 0);
    CHECK_EQ(gc_pawn_find((GcState *)pr_play_state(&g_p), 1)->pos.x, 3);
    gs_close(gs);
}

static int fx_frame(const PrAnim *a, int kind, const char *name) /* the start of the first such picture, ms; -1: none */
{
    int t = 0;
    for (int i = 0; i < a->n; i++) {
        for (int k = 0; k < a->f[i].nfx; k++)
            if (a->f[i].fx[k].kind == kind && (!name || strcmp(a->f[i].fx[k].name, name) == 0))
                return t;
        t += a->f[i].ms;
    }
    return -1;
}

TEST(a_move_row_walks_the_games_path)
{
    /* preview recording 2026-12-22, Science_TC_Control_AB: tile by tile, of
       the shortest paths left before up before down before right (M15) */
    gc_state_init(&g_st, 6, 6, 1);
    add(50, "Enemy", 2, 3, GC_TEAM_ENEMY, 0);
    static GcState after;
    after = g_st;
    gc_pawn_find(&after, 50)->pos = PT(1, 0);
    GcPoint path[8];
    CHECK_EQ(pr_anim_path(&g_st, 50, PT(1, 0), path, 8), 4);
    CHECK(path[0].x == 1 && path[0].y == 3 && path[1].x == 1 && path[1].y == 2);
    CHECK_EQ(pr_anim_path(&g_st, 50, PT(3, 1), path, 8), 3);
    CHECK(path[0].x == 2 && path[0].y == 2 && path[2].x == 3 && path[2].y == 1);
    GcDamage row;
    GsRowFx fx;
    memset(&row, 0, sizeof row);
    memset(&fx, 0, sizeof fx);
    row.x = row.y = -1;
    row.push = 4;
    row.moves = 1;
    row.from = PT(2, 3);
    row.to = PT(1, 0);
    fx.delay = -1.0f;
    pr_anim_clear(&g_anim);
    pr_anim_attack_fx(&g_anim, &g_st, &after, PT(0, 3), &row, &fx, 1);
    CHECK_EQ(g_anim.n, 4);
    CHECK(gc_pawn_find(&g_anim.f[0].st, 50)->pos.x == 1 && gc_pawn_find(&g_anim.f[0].st, 50)->pos.y == 3);
    pr_anim_clear(&g_anim);
}

/* a Cataclysm's column: its marks stay for the fall, 1.8 s to the Vek; the
   train's box covers its two tiles; a psion's flash joins the next frame */
TEST(column_box_and_merged_flash)
{
    gc_state_init(&g_st, 6, 6, 1);
    static GcState after;
    after = g_st;
    GcDamage rows[2];
    memset(rows, 0, sizeof rows);
    rows[0].x = rows[1].x = 2;
    rows[0].y = 1;
    rows[1].y = 3;
    pr_anim_clear(&g_anim);
    pr_anim_add(&g_anim, &after, NULL, 200);
    CHECK_EQ(pr_anim_env_column(&g_anim, 0, &g_st, rows, 2), 0); /* no chasm */
    CHECK_EQ(g_anim.f[0].env_off, 0);
    rows[0].terrain = rows[1].terrain = 9;
    gc_tile(&after, PT(2, 1))->terrain = gc_tile(&after, PT(2, 3))->terrain = 9;
    pr_anim_clear(&g_anim);
    pr_anim_add(&g_anim, &g_st, NULL, 200);
    pr_anim_add(&g_anim, &after, NULL, 200);
    pr_anim_add(&g_anim, &after, NULL, 300);
    CHECK_EQ(pr_anim_env_column(&g_anim, 0, &g_st, rows, 2), 1);
    CHECK_EQ(g_anim.f[0].env_off, 2);
    CHECK(g_anim.f[0].env_tiles[1] == (uint8_t)~4u && g_anim.f[0].env_tiles[3] == (uint8_t)~4u && g_anim.f[0].env_tiles[2] == 0xFF);
    CHECK_EQ(g_anim.f[1].ms + g_anim.f[2].ms, PR_ANIM_ENV_COLUMN_MS);
    /* Seismic: the mark goes at the step's start, the bare tile sinks later (VM video 2026-12-23 09:52:25) */
    pr_anim_clear(&g_anim);
    pr_anim_add(&g_anim, &g_st, NULL, 200);
    pr_anim_env_step(&g_anim, 0, &g_st, &after, rows, NULL, 1);
    CHECK(g_anim.f[0].env_off == 2 && g_anim.f[0].env_tiles[1] == 4 && g_anim.f[0].env_tiles[3] == 0);
    GcPawn t;
    memset(&t, 0, sizeof t);
    t.id = 9;
    t.pos = PT(4, 2);
    t.health = t.max_health = 1;
    t.team = 1;
    t.extra_count = 1;
    t.extra[0] = PT(0, 1);
    gc_pawn_add(&g_st, &t);
    pr_anim_clear(&g_anim);
    pr_anim_add(&g_anim, &g_st, NULL, 200);
    pr_anim_mark_unit(&g_anim, 0, 9, PR_MARK_OUTLINE, NULL);
    CHECK(g_anim.f[0].marks[2 * 6 + 4] == PR_MARK_OUTLINE && g_anim.f[0].marks[3 * 6 + 4] == PR_MARK_OUTLINE);
    CHECK(g_anim.f[0].marks[1 * 6 + 4] == 0 && g_anim.f[0].marks[4 * 6 + 4] == 0);
    for (int gap = 33; gap <= 34; gap++) {
        pr_anim_clear(&g_anim);
        pr_anim_add(&g_anim, &g_st, NULL, 100);
        g_anim.f[0].fx[g_anim.f[0].nfx++].kind = PR_ANIM_FX_IMAGE;
        pr_anim_add(&g_anim, &g_st, NULL, gap);
        pr_anim_add(&g_anim, &g_st, NULL, 1250);
        CHECK_EQ(pr_anim_merge_fx(&g_anim, 0), gap == 33 ? 0 : -1);
        CHECK_EQ(g_anim.n, gap == 33 ? 2 : 3);
        CHECK_EQ(g_anim.f[g_anim.n - 1].nfx, gap == 33);
    }
    pr_anim_clear(&g_anim);
}

/* armor stops a hit of 1: the shell, and a long rest (VM video 2026-12-23 05:20:58) */
TEST(armor_stops_a_hit)
{
    gc_state_init(&g_st, 6, 6, 1);
    GcPawn t;
    memset(&t, 0, sizeof t);
    t.id = 9;
    t.pos = PT(3, 2);
    t.health = t.max_health = 3;
    t.team = 1;
    gc_pawn_add(&g_st, &t);
    GcDamage row;
    GsRowFx fx;
    memset(&row, 0, sizeof row);
    memset(&fx, 0, sizeof fx);
    row.x = 3;
    row.y = 2;
    row.push = 4;
    snprintf(fx.anim, sizeof fx.anim, "ExploAir1");
    fx.delay = -1.0f;
    static const struct { uint32_t flags; int damage, lost, shell; } k_case[6] = {
        { GC_PAWN_ARMOR, 1, 0, 1 },
        { 0, 1, 1, 0 },
        { GC_PAWN_ARMOR, 2, 1, 1 }, /* only smaller: the shell, no longer rest (VM recording 2026-12-30) */
        { GC_PAWN_ARMOR | GC_PAWN_ACID, 1, 2, 0 },
        { GC_PAWN_ARMOR | GC_PAWN_SHIELD, 1, 0, 0 },
        { GC_PAWN_ARMOR, 0, 0, 0 },
    };
    for (int k = 0; k < 6; k++) {
        static GcState after;
        gc_pawn_find(&g_st, 9)->flags = k_case[k].flags;
        after = g_st;
        gc_pawn_find(&after, 9)->health = (int16_t)(3 - k_case[k].lost);
        row.damage = (int16_t)k_case[k].damage;
        pr_anim_clear(&g_anim);
        pr_anim_attack_fx(&g_anim, &g_st, &after, PT(3, 3), &row, &fx, 1);
        int shell = 0, at = -1, ms = 0;
        for (int i = 0; i < g_anim.n; i++) {
            for (int q = 0; q < g_anim.f[i].nfx; q++)
                if (g_anim.f[i].fx[q].kind == PR_ANIM_FX_ARMOR && g_anim.f[i].fx[q].at.x == 3 && g_anim.f[i].fx[q].at.y == 2)
                    shell++, at = i;
            if (at >= 0)
                ms += g_anim.f[i].ms;
        }
        CHECK_EQ(shell, k_case[k].shell);
        if (shell && !k_case[k].lost)
            CHECK(ms >= PR_ANIM_ARMOR_REST_MS - 34 && ms <= PR_ANIM_ARMOR_REST_MS + 34);
    }
    pr_anim_clear(&g_anim);
}

TEST(a_leader_repairs_itself) /* comparison video 0832_004 at 132.6 s */
{
    gc_state_init(&g_st, 6, 6, 1);
    GcPawn t;
    memset(&t, 0, sizeof t);
    t.id = 9;
    t.pos = PT(3, 2);
    t.health = 3;
    t.max_health = 6;
    t.team = 6;
    gc_pawn_add(&g_st, &t);
    GcDamage row;
    GsRowFx fx;
    memset(&row, 0, sizeof row);
    memset(&fx, 0, sizeof fx);
    row.x = 3;
    row.y = 2;
    row.push = 4;
    row.damage = -5;
    fx.delay = -1.0f;
    for (int k = 0; k < 3; k++) { /* hurt; at full health; a mech (its look starts with the press) */
        static GcState after;
        gc_pawn_find(&g_st, 9)->health = k == 1 ? 6 : 3;
        gc_pawn_find(&g_st, 9)->flags = k == 2 ? GC_PAWN_MECH : 0;
        after = g_st;
        gc_pawn_find(&after, 9)->health = 6;
        pr_anim_clear(&g_anim);
        pr_anim_attack_fx(&g_anim, &g_st, &after, PT(3, 2), &row, &fx, 1);
        int heals = 0, at = -1, ms = 0;
        for (int i = 0; i < g_anim.n; i++) {
            for (int q = 0; q < g_anim.f[i].nfx; q++)
                if (g_anim.f[i].fx[q].kind == PR_ANIM_FX_HEAL && g_anim.f[i].fx[q].at.x == 3 && g_anim.f[i].fx[q].dy == 3)
                    heals++, at = i;
            if (at >= 0)
                ms += g_anim.f[i].ms;
        }
        CHECK_EQ(heals, k == 0);
        if (heals)
            CHECK(ms >= PR_ANIM_HEAL_REST_MS - 34 && ms <= PR_ANIM_HEAL_REST_MS + 34);
    }
    pr_anim_clear(&g_anim);
}

/* the previews of the Blood Psion and the Psion Tyrant (VM recordings 2026-12-30, tools/vm/vekrec.py) */
TEST(heal_after_a_push_and_plain_damage)
{
    gc_state_init(&g_st, 6, 6, 1);
    GcPawn t;
    memset(&t, 0, sizeof t);
    t.id = 1;
    t.pos = PT(0, 2);
    t.health = t.max_health = 3;
    t.team = 1;
    gc_pawn_add(&g_st, &t);
    t.id = 9;
    t.pos = PT(1, 2);
    t.team = 6;
    gc_pawn_add(&g_st, &t);
    static GcState after;
    after = g_st;
    gc_pawn_find(&after, 9)->pos = PT(2, 2);
    gc_pawn_find(&after, 9)->health = 2;
    GcDamage rows[3];
    GsRowFx fx[3];
    memset(rows, 0, sizeof rows);
    memset(fx, 0, sizeof fx);
    rows[0].x = 1, rows[0].y = 2, rows[0].damage = 2, rows[0].push = 1; /* the punch pushes it to the right */
    fx[0].kind = GS_FX_MELEE, fx[0].from = PT(0, 2), fx[0].delay = -1.0f;
    rows[1].x = rows[1].y = -1, rows[1].push = 4, fx[1].delay = 1.0f;
    rows[2].x = rows[2].y = 2, rows[2].damage = -1, rows[2].push = 4; /* where it stands by then */
    pr_anim_clear(&g_anim);
    pr_anim_attack_fx(&g_anim, &g_st, &after, PT(0, 2), rows, fx, 3);
    int at = -1, t0 = 0, hit = -1;
    for (int i = 0; i < g_anim.n; i++) {
        if (hit < 0 && gc_pawn_find(&g_anim.f[i].st, 9)->health == 1)
            hit = t0;
        for (int q = 0; q < g_anim.f[i].nfx; q++)
            if (g_anim.f[i].fx[q].kind == PR_ANIM_FX_HEAL) {
                CHECK(at < 0 && g_anim.f[i].fx[q].at.x == 2 && g_anim.f[i].fx[q].dy == 1);
                at = t0;
            }
        t0 += g_anim.f[i].ms;
    }
    CHECK(hit >= 0 && at - hit >= 1340 && at - hit <= 1400); /* the game: 1.37 s */

    /* damage alone, no picture, no delay: at once; with a walk: as before */
    after = g_st;
    gc_pawn_find(&after, 9)->health = 2;
    memset(rows, 0, sizeof rows[0]);
    memset(fx, 0, sizeof fx[0]);
    rows[0].x = 1, rows[0].y = 2, rows[0].damage = 1, rows[0].push = 4;
    pr_anim_clear(&g_anim);
    pr_anim_attack_fx(&g_anim, &g_st, &after, PT(5, 5), rows, fx, 1);
    CHECK(g_anim.n > 0 && gc_pawn_find(&g_anim.f[0].st, 9)->health == 2);
    pr_anim_clear(&g_anim);
}

/* the Arachnid Psion: what dies shows its death, the egg under it; an egg that
   hatches shows none */
TEST(an_egg_under_a_dead_vek)
{
    for (int psion = 0; psion < 2; psion++) {
        gc_state_init(&g_st, 6, 6, 1);
        GcPawn t;
        memset(&t, 0, sizeof t);
        t.id = 9;
        t.pos = PT(2, 2);
        t.health = t.max_health = 3;
        t.team = 6;
        snprintf(t.type, sizeof t.type, "Other");
        gc_pawn_add(&g_st, &t);
        if (psion) {
            t.id = 10;
            t.pos = PT(4, 4);
            t.psion = GC_PSION_SPIDER;
            gc_pawn_add(&g_st, &t);
        }
        static GcState after;
        gc_state_init(&after, 6, 6, 1);
        if (psion)
            gc_pawn_add(&after, &t);
        memset(&t, 0, sizeof t);
        t.id = 20;
        t.pos = PT(2, 2);
        t.health = t.max_health = 1;
        t.team = 6;
        t.psion = GC_PSION_MINOR;
        snprintf(t.type, sizeof t.type, "SpiderlingEgg1");
        gc_pawn_add(&after, &t);
        GcDamage row;
        GsRowFx fx;
        memset(&row, 0, sizeof row);
        memset(&fx, 0, sizeof fx);
        row.x = row.y = 2, row.damage = 3, row.push = 4;
        pr_anim_set_length(death_length, NULL);
        pr_anim_clear(&g_anim);
        pr_anim_attack_fx(&g_anim, &g_st, &after, PT(2, 1), &row, &fx, 1);
        int dead = 0;
        for (int i = 0; i < g_anim.n; i++)
            for (int q = 0; q < g_anim.f[i].nfx; q++)
                if (g_anim.f[i].fx[q].kind == PR_ANIM_FX_HOLD) {
                    dead++;
                    CHECK((g_anim.f[i].fx[q].dead & PR_DEAD) && (g_anim.f[i].fx[q].dead & PR_DEAD_TEAM) == 6);
                }
        CHECK_EQ(dead, psion);
    }
    pr_anim_clear(&g_anim);
}

TEST(snow_row_and_drained_water)
{
    gc_state_init(&g_st, 6, 6, 1);
    gc_tile(&g_st, PT(2, 2))->terrain = 3;
    static GcState after;
    after = g_st;
    gc_tile(&after, PT(2, 2))->terrain = 9;
    GcDamage rows[3];
    GsRowFx fx[3];
    memset(rows, 0, sizeof rows);
    memset(fx, 0, sizeof fx);
    rows[0].x = rows[0].y = 2;
    rows[0].push = rows[1].push = rows[2].push = 4;
    rows[0].terrain = 9;
    fx[0].delay = -1.0f;
    rows[1].x = 3;
    rows[1].y = 2;
    snprintf(fx[1].anim, sizeof fx[1].anim, "ExploAir1");
    rows[2].x = rows[2].y = -1;
    snprintf(fx[2].script, sizeof fx[2].script, "Board:SetWeather(5,2,Point( 1, 1 ),Point( 4, 3 ),2)");
    pr_anim_set_length(death_length, NULL);
    pr_anim_clear(&g_anim);
    pr_anim_attack_fx(&g_anim, &g_st, &after, PT(0, 0), rows, fx, 3);
    CHECK(fx_frame(&g_anim, PR_ANIM_FX_ANIM, "ExploAir1") >= PR_BOARD_DRAIN_MS); /* it waits for the water */
    CHECK_EQ(fx_frame(&g_anim, PR_ANIM_FX_SNOWFALL, NULL), 0);
    for (int i = 0; i < g_anim.n; i++)
        for (int k = 0; k < g_anim.f[i].nfx; k++)
            if (g_anim.f[i].fx[k].kind == PR_ANIM_FX_SNOWFALL) {
                const PrAnimFx *e = &g_anim.f[i].fx[k];
                CHECK(e->at.x == 1 && e->at.y == 1 && e->dx == 4 && e->dy == 3 && e->alpha == 2);
            }
    /* the lightning's rain: kind 0; the kinds are all different (12, 13 and 14 were given twice, 2026-12-23) */
    snprintf(fx[2].script, sizeof fx[2].script, "Board:SetWeather(3,0,Point( 1, 1 ),Point(2,2),2)");
    pr_anim_clear(&g_anim);
    pr_anim_attack_fx(&g_anim, &g_st, &after, PT(0, 0), rows, fx, 3);
    CHECK_EQ(fx_frame(&g_anim, PR_ANIM_FX_RAIN, NULL), 0);
    CHECK_EQ(fx_frame(&g_anim, PR_ANIM_FX_SNOWFALL, NULL), -1);
    CHECK(PR_ANIM_FX_SNOWFALL != PR_ANIM_FX_DROP_SHADOW && PR_ANIM_FX_ALERT != PR_ANIM_FX_RUBBLE && PR_ANIM_FX_POD != PR_ANIM_FX_FLYAWAY);
    /* acid rain (kind 1, Advanced Edition) is not modelled: no snow */
    snprintf(fx[2].script, sizeof fx[2].script, "Board:SetWeather(5,1,Point( 1, 1 ),Point( 4, 3 ),2)");
    pr_anim_clear(&g_anim);
    pr_anim_attack_fx(&g_anim, &g_st, &after, PT(0, 0), rows, fx, 3);
    CHECK_EQ(fx_frame(&g_anim, PR_ANIM_FX_SNOWFALL, NULL), -1);
    pr_anim_clear(&g_anim);
}

TEST(board_shake_from_a_row)
{
    /* the game's SkillEffect:AddBoardShake(T): a row with the script
       Board:StartShake(T) (T seconds; Terraformer 1.5) */
    gc_state_init(&g_st, 6, 6, 1);
    static GcState after;
    after = g_st;
    gc_tile(&after, PT(2, 2))->health = 0;
    GcDamage rows[2];
    GsRowFx fx[2];
    memset(rows, 0, sizeof rows);
    memset(fx, 0, sizeof fx);
    rows[0].x = rows[0].y = 2;
    rows[0].damage = 1;
    rows[0].push = 4;
    snprintf(fx[0].anim, sizeof fx[0].anim, "ExploAir1");
    rows[1].x = rows[1].y = -1;
    rows[1].push = 4;
    snprintf(fx[1].anim, sizeof fx[1].anim, "@Board:StartShake(1.500000)");
    snprintf(fx[1].script, sizeof fx[1].script, "Board:StartShake(1.500000)");
    CHECK_EQ(pr_anim_shake_ms(fx[1].script), 1500);
    CHECK_EQ(pr_anim_shake_ms("Pawn:FlyAway()"), 0);
    pr_anim_set_length(death_length, NULL);
    pr_anim_clear(&g_anim);
    pr_anim_attack_fx(&g_anim, &g_st, &after, PT(0, 0), rows, fx, 2);
    int found = 0;
    for (int i = 0; i < g_anim.n; i++)
        for (int k = 0; k < g_anim.f[i].nfx; k++)
            if (g_anim.f[i].fx[k].kind == PR_ANIM_FX_SHAKE) {
                found++;
                CHECK_EQ(g_anim.f[i].fx[k].dx, 1500);
            }
    CHECK_EQ(found, 1);
    /* the board: an offset while it runs, none after */
    static PrBoard b;
    memset(&b, 0, sizeof b);
    b.time_ms = 1000;
    pr_board_shake(&b, 1500);
    int moved = 0, dx, dy;
    for (uint32_t t = 1000; t < 2200; t += PR_BOARD_SHAKE_STEP_MS) {
        pr_board_shake_offset(&b, t, &dx, &dy);
        CHECK(dx >= -PR_BOARD_SHAKE_PX && dx <= PR_BOARD_SHAKE_PX);
        CHECK(dy >= -PR_BOARD_SHAKE_PX && dy <= PR_BOARD_SHAKE_PX);
        moved += dx != 0 || dy != 0;
    }
    CHECK(moved >= 25);
    pr_board_shake_offset(&b, 2500, &dx, &dy);
    CHECK(dx == 0 && dy == 0);
}

TEST(spawn_marks_one_after_another)
{
    /* VM lab 2026-12-26: free and blocked marks in the marks' order, 1.02 s each;
       a blocked tile bounces 0.17 s after the hit; a Vek comes out while the next
       mark plays; the unit that dies of it: until its body is gone */
    static GcState hit, after;
    gc_state_init(&g_st, 5, 5, 1);
    add(1, "Other", 2, 2, GC_TEAM_PLAYER, GC_PAWN_MECH);
    add(2, "Other", 3, 3, GC_TEAM_ENEMY, 0);
    gc_pawn_find(&g_st, 1)->health = 3;
    gc_pawn_find(&g_st, 2)->health = 1;
    CHECK_EQ(gc_spawn_plan(&g_st, PT(4, 1), 10, "Other"), 0);
    CHECK_EQ(gc_spawn_plan(&g_st, PT(2, 2), 11, "Other"), 0);
    CHECK_EQ(gc_spawn_plan(&g_st, PT(3, 3), 12, "Other"), 0);
    hit = g_st;
    gc_pawn_find(&hit, 1)->health = 2;
    gc_pawn_find(&hit, 2)->health = 0;
    gc_pawn_find(&hit, 2)->flags |= GC_PAWN_DEAD;
    after = hit;
    GcPawn v = *gc_pawn_find(&g_st, 1);
    v.id = 10, v.pos = PT(4, 1), v.team = GC_TEAM_ENEMY, v.flags = 0;
    gc_pawn_add(&after, &v);
    gc_tile(&after, PT(4, 1))->flags &= (uint16_t)~GC_TILE_SPAWNING;
    pr_anim_set_length(emerge_length, NULL);
    pr_anim_clear(&g_anim);
    pr_anim_emerge(&g_anim, &g_st, &hit, &after);
    int t = 0, seen = 0;
    for (int i = 0; i < g_anim.n; t += g_anim.f[i++].ms) {
        const PrAnimFrame *f = &g_anim.f[i];
        const GcPawn *m = gc_pawn_find((GcState *)&f->st, 1), *nv = gc_pawn_find((GcState *)&f->st, 10);
        CHECK_EQ(m->health, t < PR_SPAWN_STEP_MS ? 3 : 2);
        CHECK_EQ(nv != NULL, t >= 900); /* emerge_length */
        CHECK_EQ(f->label_blocked, t == PR_SPAWN_STEP_MS || t == 2 * PR_SPAWN_STEP_MS);
        if (t == 0) {
            CHECK(f->nfx == 1 && strcmp(f->fx[0].name, "pawn_emerge:Other") == 0);
            seen++;
        }
        if (t == PR_SPAWN_STEP_MS) {
            CHECK(f->label_x == 2 && f->label_y == 2);
            seen++;
        }
        if (t == PR_SPAWN_STEP_MS + PR_SPAWN_BOUNCE_MS) {
            CHECK(f->nfx == 1 && f->fx[0].kind == PR_ANIM_FX_BOUNCE && f->fx[0].dx == -5 && f->fx[0].at.x == 2);
            seen++;
        }
        if (t == 2 * PR_SPAWN_STEP_MS) {
            CHECK(f->label_x == 3 && f->nfx == 1 && strcmp(f->fx[0].name, "pawn_death:Other") == 0);
            seen++;
        }
    }
    CHECK_EQ(seen, 4);
    CHECK_EQ(t, 2 * PR_SPAWN_STEP_MS + 700 + PR_ANIM_CORPSE_MS);
    pr_anim_set_length(NULL, NULL);
}

static int retreat_length(void *ctx, const char *name)
{
    (void)ctx, (void)name;
    return 800;
}

TEST(the_vek_leave_at_the_end)
{
    /* VM lab 2026-12-26: by columns, 0.5 s each, a Vek in ice stays; over water a
       flyer goes up, a ground unit splashes; the band 4.05 s after the start */
    gc_state_init(&g_st, 5, 5, 1);
    add(1, "Other", 3, 0, GC_TEAM_ENEMY, 0);
    add(2, "Other", 1, 4, GC_TEAM_ENEMY, GC_PAWN_FLYING);
    add(3, "Other", 2, 2, GC_TEAM_ENEMY, GC_PAWN_FROZEN);
    add(4, "Other", 4, 4, GC_TEAM_ENEMY, 0);
    add(5, "Other", 0, 0, GC_TEAM_PLAYER, GC_PAWN_MECH);
    gc_tile(&g_st, PT(1, 4))->terrain = 3;
    gc_tile(&g_st, PT(4, 4))->terrain = 3;
    pr_anim_set_length(retreat_length, NULL);
    pr_anim_clear(&g_anim);
    pr_anim_burrow(&g_anim, &g_st);
    CHECK_EQ(g_anim.n, 4);
    CHECK_EQ(g_anim.f[0].retreat, 1);
    CHECK(g_anim.f[0].fx[0].kind == PR_ANIM_FX_FALL && g_anim.f[0].fx[0].alpha == PR_FALL_UP && g_anim.f[0].fx[0].at.x == 1);
    CHECK_EQ(g_anim.f[1].nfx, 0);
    CHECK(g_anim.f[2].fx[0].kind == PR_ANIM_FX_REVERSE && g_anim.f[2].fx[0].at.x == 3);
    CHECK(strcmp(g_anim.f[3].fx[0].name, "Splash") == 0);
    CHECK_EQ(gc_pawn_find(&g_anim.f[3].st, 3)->pos.x, 2);
    CHECK_EQ(gc_pawn_find(&g_anim.f[3].st, 1)->pos.x, -1);
    int t = 0;
    for (int i = 0; i < g_anim.n; i++)
        t += g_anim.f[i].ms;
    CHECK_EQ(t, PR_RETREAT_MS);
    pr_anim_clear(&g_anim);
    gc_state_init(&g_st, 5, 5, 1);
    pr_anim_burrow(&g_anim, &g_st);
    CHECK(g_anim.n == 1 && g_anim.f[0].ms == PR_RETREAT_MS && g_anim.f[0].retreat);
    pr_anim_set_length(NULL, NULL);
}

TEST(blast_psion_death_explodes)
{
    /* tester 2026-11-27: a Vek that dies with a Blast Psion alive explodes
       (rule P2); its picture as measured 2026-12-26: explo_fire1 on its own
       tile, a jet on each of the 4 tiles next to it */
    gc_state_init(&g_st, 5, 5, 1);
    add(1, "Other", 2, 2, GC_TEAM_ENEMY, 0);
    add(2, "Psion", 0, 4, GC_TEAM_ENEMY, GC_PAWN_LEADER_EXPLODE);
    pr_anim_set_length(death_length, NULL);
    static GcState after;
    after = g_st;
    gc_pawn_find(&after, 1)->health = 0;
    gc_pawn_find(&after, 1)->flags |= GC_PAWN_DEAD;
    pr_anim_clear(&g_anim);
    pr_anim_add(&g_anim, &g_st, NULL, 100);
    pr_anim_add(&g_anim, &after, NULL, 100);
    pr_anim_frame(&g_anim, 1000);
    CHECK(pr_anim_frame(&g_anim, 1100) == &g_anim.f[1]);
    CHECK_EQ(g_anim.f[1].nfx, 6);
    int blasts = 0, own = 0;
    for (int e = 0; e < g_anim.f[1].nfx; e++) {
        blasts += strncmp(g_anim.f[1].fx[e].name, "exploout1_", 10) == 0 &&
                  abs(g_anim.f[1].fx[e].at.x - 2) + abs(g_anim.f[1].fx[e].at.y - 2) == 1;
        own += strcmp(g_anim.f[1].fx[e].name, "explo_fire1") == 0 && g_anim.f[1].fx[e].at.x == 2 && g_anim.f[1].fx[e].at.y == 2;
    }
    CHECK_EQ(blasts, 4);
    CHECK_EQ(own, 1);
    /* no psion alive: the death strip only */
    gc_pawn_find(&after, 2)->health = 0;
    gc_pawn_find(&after, 2)->flags |= GC_PAWN_DEAD;
    gc_pawn_find(&g_st, 2)->health = 0;
    gc_pawn_find(&g_st, 2)->flags |= GC_PAWN_DEAD;
    pr_anim_clear(&g_anim);
    pr_anim_add(&g_anim, &g_st, NULL, 100);
    pr_anim_add(&g_anim, &after, NULL, 100);
    pr_anim_frame(&g_anim, 1000);
    CHECK(pr_anim_frame(&g_anim, 1100) == &g_anim.f[1]);
    CHECK_EQ(g_anim.f[1].nfx, 1);
    /* no psion, but the script layer says that it explodes (Volatile Vek) */
    after.shown_count = 1, after.shown[0].id = 1, after.shown[0].pos = PT(2, 2), after.shown[0].blast = 1;
    pr_anim_clear(&g_anim);
    pr_anim_add(&g_anim, &g_st, NULL, 100);
    pr_anim_add(&g_anim, &after, NULL, 100);
    pr_anim_frame(&g_anim, 1000);
    CHECK(pr_anim_frame(&g_anim, 1100) == &g_anim.f[1]);
    CHECK_EQ(g_anim.f[1].nfx, 6);
}

TEST(hurt_marks_and_pod_frames)
{
    /* fire: a frame for each unit in turn, its alert, the death at its own frame; together: one frame */
    gc_state_init(&g_st, 5, 5, 1);
    add(1, "Other", 1, 1, GC_TEAM_ENEMY, 0);
    add(2, "Other", 3, 3, GC_TEAM_ENEMY, 0);
    add(3, "Other", 4, 4, GC_TEAM_ENEMY, 0);
    pr_anim_set_length(death_length, NULL);
    static GcState after;
    after = g_st;
    int h = g_st.pawns[0].health;
    after.pawns[0].health = 0;
    after.pawns[0].flags |= GC_PAWN_DEAD;
    after.pawns[1].health = (int16_t)(h - 1);
    pr_anim_clear(&g_anim);
    pr_anim_hurt(&g_anim, &g_st, &after, PR_ANIM_BURN_MS, 0, "Alert_Fire", NULL, NULL);
    CHECK_EQ(g_anim.n, 2);
    CHECK_EQ(g_anim.f[0].nfx, 2); /* the alert and the death */
    CHECK_EQ(g_anim.f[0].fx[0].kind, PR_ANIM_FX_ALERT);
    CHECK_EQ(gc_pawn_find(&g_anim.f[0].st, 2)->health, h);
    CHECK_EQ(gc_pawn_find(&g_anim.f[1].st, 2)->health, h - 1);
    CHECK(g_anim.f[1].fx[0].at.x == 3 && g_anim.f[1].ms == PR_ANIM_BURN_MS);
    pr_anim_clear(&g_anim);
    pr_anim_hurt(&g_anim, &g_st, &after, PR_ANIM_REGEN_MS, 1, "Alert_Regen", NULL, NULL);
    CHECK_EQ(g_anim.n, 1);
    pr_anim_clear(&g_anim);
    pr_anim_hurt(&g_anim, &g_st, &g_st, PR_ANIM_BURN_MS, 0, "Alert_Fire", NULL, NULL);
    CHECK_EQ(g_anim.n, 0);
    /* the acting unit's tile is marked where it stands, the range under it */
    uint8_t range[GC_BOARD_MAX * GC_BOARD_MAX] = { 0 };
    range[0] = range[1 * 5 + 1] = PR_MARK_REACH;
    pr_anim_add(&g_anim, &g_st, NULL, 100);
    pr_anim_mark_unit(&g_anim, 0, 1, PR_MARK_ACTING, range);
    CHECK(g_anim.f[0].marks[0] == PR_MARK_REACH && g_anim.f[0].marks[1 * 5 + 1] == PR_MARK_ACTING);
    /* two new spawn marks: one after the other */
    after = g_st;
    g_st.tiles[2].flags |= GC_TILE_SPAWNING;
    after.tiles[2].flags |= GC_TILE_SPAWNING;
    after.tiles[7].flags |= GC_TILE_SPAWNING;
    after.tiles[9].flags |= GC_TILE_SPAWNING;
    pr_anim_clear(&g_anim);
    pr_anim_marks(&g_anim, &g_st, &after);
    CHECK_EQ(g_anim.n, 2);
    CHECK((g_anim.f[0].st.tiles[7].flags & GC_TILE_SPAWNING) && !(g_anim.f[0].st.tiles[9].flags & GC_TILE_SPAWNING));
    CHECK(g_anim.f[1].st.tiles[9].flags & GC_TILE_SPAWNING);
    /* the pod shows from its last frame on */
    pr_anim_clear(&g_anim);
    pr_anim_pod(&g_anim, &g_st, PT(4, 2));
    CHECK(g_anim.n > 2);
    CHECK_EQ(g_anim.f[g_anim.n - 1].fx[0].kind, PR_ANIM_FX_POD);
    CHECK(pr_anim_casualties(PT(1, 2), 1) > 0 && pr_anim_casualties(PT(1, 2), 0) == 0);
    pr_anim_set_no_people(1); /* the final battles' pylons: "0 Casualties" */
    CHECK(pr_anim_casualties(PT(1, 2), 1) == -1 && pr_anim_casualties(PT(1, 2), 0) == 0);
    pr_anim_set_no_people(0);
}

TEST(every_death_shows)
{
    /* tester 2026-11-26: deaths with no animation (a blocker killed at the
       emerge step, pushes into water, crowded attacks) */
    gc_state_init(&g_st, 5, 5, 1);
    add(1, "Other", 1, 1, GC_TEAM_ENEMY, 0);
    add(2, "Other", 3, 3, GC_TEAM_ENEMY, 0);
    pr_anim_set_length(death_length, NULL);
    static GcState after;
    after = g_st;
    gc_pawn_find(&after, 1)->health = 0;
    gc_pawn_find(&after, 1)->flags |= GC_PAWN_DEAD;
    /* a frame queue of any path that loses a pawn between two frames: the
       death strip starts with the frame that loses it */
    pr_anim_clear(&g_anim);
    pr_anim_add(&g_anim, &g_st, NULL, 100);
    pr_anim_add(&g_anim, &after, NULL, 100);
    pr_anim_frame(&g_anim, 1000);
    CHECK(pr_anim_frame(&g_anim, 1100) == &g_anim.f[1]);
    CHECK_EQ(g_anim.f[1].nfx, 1);
    CHECK_EQ(strcmp(g_anim.f[1].fx[0].name, "pawn_death:Other"), 0);
    CHECK(g_anim.f[1].fx[0].at.x == 1 && g_anim.f[1].fx[0].at.y == 1);
    /* no mark: no frame */
    pr_anim_clear(&g_anim);
    pr_anim_emerge(&g_anim, &g_st, &g_st, &g_st);
    CHECK_EQ(g_anim.n, 0);
    /* a ground unit dying in water: the splash, not the death strip */
    gc_tile(&after, PT(1, 1))->terrain = 3;
    pr_anim_clear(&g_anim);
    pr_anim_attack(&g_anim, &g_st, &after);
    int splash = 0;
    for (int i = 0; i < g_anim.n; i++)
        for (int k = 0; k < g_anim.f[i].nfx; k++)
            splash += strcmp(g_anim.f[i].fx[k].name, "Splash") == 0;
    CHECK_EQ(splash, 1);
    /* a ground unit dying in a chasm falls (its own picture), no burrow
       strip */
    gc_tile(&after, PT(1, 1))->terrain = 9;
    pr_anim_clear(&g_anim);
    pr_anim_attack(&g_anim, &g_st, &after);
    int falls = 0, burrows = 0;
    for (int i = 0; i < g_anim.n; i++)
        for (int k = 0; k < g_anim.f[i].nfx; k++) {
            falls += g_anim.f[i].fx[k].kind == PR_ANIM_FX_FALL && strcmp(g_anim.f[i].fx[k].name, "pawn:Other") == 0;
            burrows += g_anim.f[i].fx[k].kind == PR_ANIM_FX_REVERSE;
        }
    CHECK_EQ(falls, 1);
    CHECK_EQ(burrows, 0);
    pr_anim_set_length(NULL, NULL);
}

TEST(goo_split_shells)
{
    /* tester 2026-11-27 ("the goo boss's split animation seems wrong"): the
       new units wait for their shells (comparison 0724_391 at 85 s) */
    gc_state_init(&g_st, 6, 6, 1);
    add(1, "Other", 2, 2, GC_TEAM_ENEMY, 0);
    static GcState after;
    after = g_st;
    gc_pawn_find(&after, 1)->health = 0;
    gc_pawn_find(&after, 1)->flags |= GC_PAWN_DEAD;
    GcPawn m;
    memset(&m, 0, sizeof m);
    m.id = 7;
    snprintf(m.type, sizeof m.type, "OtherMed");
    m.pos = PT(4, 2);
    m.health = 2;
    m.max_health = 2;
    m.team = GC_TEAM_ENEMY;
    gc_pawn_add(&after, &m);
    pr_anim_clear(&g_anim);
    pr_anim_attack(&g_anim, &g_st, &after);
    int n0 = 0, n1 = g_anim.n;
    GsDeathShell sh[1] = { { PT(2, 2), PT(4, 2), "effects/shotup_test.png" } };
    pr_anim_death_shells(&g_anim, &g_st, &after, n0, sh, 1);
    CHECK(g_anim.n > n1 + 1);
    for (int f = 0; f < g_anim.n - 1; f++) { /* hidden until the last frame */
        const GcPawn *q = gc_pawn_find(&g_anim.f[f].st, 7);
        CHECK(!q || q->health <= 0 || (q->flags & GC_PAWN_DEAD));
    }
    const GcPawn *q = gc_pawn_find(&g_anim.f[g_anim.n - 1].st, 7);
    CHECK(q && q->health == 2);
    CHECK_EQ(g_anim.f[n1].nfx, 1);
    CHECK_EQ(g_anim.f[n1].fx[0].kind, PR_ANIM_FX_IMAGE);
    CHECK_EQ(strcmp(g_anim.f[n1].fx[0].name, "effects/shotup_test.png"), 0);
    /* the landing frame: the new unit flashes green */
    const PrAnimFrame *lf = &g_anim.f[g_anim.n - 1];
    CHECK_EQ(lf->nfx, 1);
    CHECK_EQ(lf->fx[0].kind, PR_ANIM_FX_FLASH);
    CHECK_EQ(strcmp(lf->fx[0].name, "50FF50"), 0);
}

int main(void)
{
    RUN(anim_move_attack_timing);
    RUN(anim_attack_fx);
    RUN(melee_lunges_first);
    RUN(a_dropped_object_lands);
    RUN(a_mission_opens_by_script);
    RUN(a_mission_ends_by_script);
    RUN(the_mechs_leave_one_by_one);
    RUN(an_environment_attacks_tile_by_tile);
    RUN(a_rocket_flies_away);
    RUN(melee_rows_each_lunge);
    RUN(charge_alone_has_its_trail);
    RUN(teleport_swaps_with_two_strips);
    RUN(a_status_acts_at_once);
    RUN(a_bump_hurts_late);
    RUN(what_waits_acts_at_the_arrival);
    RUN(leap_time_is_the_same_for_any_distance);
    RUN(mine_blast_after_a_move);
    RUN(burrower_moves_underground);
    RUN(every_death_shows);
    RUN(hurt_marks_and_pod_frames);
    RUN(blast_psion_death_explodes);
    RUN(spawn_marks_one_after_another);
    RUN(the_vek_leave_at_the_end);
    RUN(void_shocker_after_the_attack);
    RUN(smoke_mends_after_the_attack);
    RUN(explosions_wait_for_the_attack);
    RUN(death_on_the_tile_it_ended);
    RUN(board_shake_from_a_row);
    RUN(aim_icons_of_special_rows);
    RUN(a_unit_on_two_tiles);
    RUN(a_push_that_kills);
    RUN(aims_at_things_and_into_things);
    RUN(a_mech_stands_at_its_move_target);
    RUN(snow_row_and_drained_water);
    RUN(column_box_and_merged_flash);
    RUN(armor_stops_a_hit);
    RUN(heal_after_a_push_and_plain_damage);
    RUN(an_egg_under_a_dead_vek);
    RUN(a_leader_repairs_itself);
    RUN(a_move_row_walks_the_games_path);
    RUN(custom_tiles_in_a_wave);
    RUN(goo_split_shells);
    RUN(attack_preview);
    RUN(preview_shows_a_death_explosion);
    RUN(no_attack_in_water);
    RUN(repair);
    RUN(own_tile_is_a_target);
    RUN(reset_turn);
    RUN(beam_fades_out);
    RUN(attack_sounds);
    RUN(weapon_sounds);
    RUN(frame_sounds);
    RUN(status_names);
    RUN(cycle_mechs);
    RUN(danger_marks);
    RUN(telegraph_as_the_aim);
    RUN(a_resisted_hit_waits);
    RUN(queued_charge_lob_and_push);
    RUN(planned_attack_signs);
    RUN(select_move_undo_attack_end);
    RUN(two_click_marks);
    RUN(environment_marks_one_by_one);
    return test_report();
}
