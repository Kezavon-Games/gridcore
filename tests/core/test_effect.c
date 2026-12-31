/* Tests for core/gc_effect.c: unit tests per rule, then a differential test
 * against every mech attack in fixture files (state before, effect rows from
 * the weapon, state after).
 * Usage: test_core_effect [FIXTURE...]  (FIXTURE.exceptions lists known gaps) */
#include <stdlib.h>

#include "../test.h"
#include "gc_effect.h"
#include "gc_turn.h"

static GcState g_st, g_before, g_pred, g_after, g_old;
/* G1 rerun: the state before a pre state (recorder v22). In a pre state the
 * game has already marked the attacking mech as used, so its active flag
 * comes from this state. */
static GcState g_prev;

static void board(int w, int h)
{
    gc_state_init(&g_st, w, h, 1);
    g_st.turn = 1;
}

static GcPawn *put(int32_t id, int x, int y, int hp, int team, unsigned flags)
{
    GcPawn p;
    memset(&p, 0, sizeof p);
    p.id = id;
    snprintf(p.type, sizeof p.type, "T%d", (int)id);
    p.pos.x = (int8_t)x;
    p.pos.y = (int8_t)y;
    p.health = (int16_t)hp;
    p.team = (int8_t)team;
    p.flags = (uint32_t)flags;
    return gc_pawn_add(&g_st, &p);
}

static GcDamage row(int x, int y, int dmg, int push)
{
    GcDamage d = { (int8_t)x, (int8_t)y, (int16_t)dmg, (int8_t)push, 0, 0, 0, 0, 0, 10, 0, { 0, 0 }, { 0, 0 }, 0, 0, 0 };
    return d;
}

static GcTile *tile(int x, int y)
{
    return gc_tile(&g_st, (GcPoint){ (int8_t)x, (int8_t)y });
}

TEST(damage_and_death)
{
    board(3, 1);
    put(1, 0, 0, 3, 6, 0);
    GcDamage r = row(0, 0, 2, 4);
    CHECK_EQ(gc_apply_effect(&g_st, &r, 1), GC_FX_OK);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->health, 1);
    gc_apply_effect(&g_st, &r, 1);
    CHECK(gc_pawn_find(&g_st, 1) == NULL); /* removed at 0 or less */
}

/* M1: Board:GetMechDamage's count: the health the mechs miss, not others',
   not a hit on a shield; a repair lowers it */
TEST(mech_damage_count)
{
    board(3, 1);
    put(1, 0, 0, 3, 1, GC_PAWN_MECH);
    put(2, 1, 0, 3, 6, 0);
    put(3, 2, 0, 3, 1, GC_PAWN_MECH | GC_PAWN_SHIELD);
    gc_pawn_find(&g_st, 1)->max_health = gc_pawn_find(&g_st, 2)->max_health = gc_pawn_find(&g_st, 3)->max_health = 3;
    GcDamage a = row(0, 0, 2, 4), b = row(1, 0, 2, 4), c = row(2, 0, 2, 4);
    gc_apply_effect(&g_st, &a, 1);
    gc_apply_effect(&g_st, &b, 1);
    gc_apply_effect(&g_st, &c, 1);
    CHECK_EQ(gc_mech_damage(&g_st), 2);
    GcDamage h = row(0, 0, -1, 4);
    gc_apply_effect(&g_st, &h, 1);
    CHECK_EQ(gc_mech_damage(&g_st), 1);
    gc_apply_effect(&g_st, &a, 1); /* 2 left: destroyed */
    CHECK_EQ(gc_mech_damage(&g_st), 3);
    /* a hit on the wreck adds nothing, whatever its damage */
    GcDamage d = row(0, 0, 1000, 4);
    gc_apply_effect(&g_st, &d, 1);
    CHECK_EQ(gc_mech_damage(&g_st), 3);
}

/* M1 (Mission_Terraform): a DAMAGE_DEATH row with iTerrain sand: the terrain
   comes after the tile damage (D18b), the row's EFFECT_REMOVE ends the fire
   and the smoke (D18c); without it: burning road, smoky sand,
   DAMAGE_DEATH destroys a mountain at once (D5b) */
TEST(death_row_with_sand)
{
    board(3, 1);
    tile(0, 0)->terrain = 6;  /* forest: the damage burns it, the sand ends the fire */
    tile(1, 0)->terrain = 7;  /* sand: the damage smokes it, the sand stays */
    tile(2, 0)->terrain = 4;  /* mountain at 2 */
    tile(2, 0)->health = 2;
    GcDamage a = row(0, 0, 1000, 4), b = row(1, 0, 1000, 4), c = row(2, 0, 1000, 4);
    a.terrain = b.terrain = 7;
    a.fire = b.fire = a.smoke = b.smoke = 2; /* EFFECT_REMOVE */
    gc_apply_effect(&g_st, &a, 1);
    gc_apply_effect(&g_st, &b, 1);
    gc_apply_effect(&g_st, &c, 1);
    CHECK_EQ(tile(0, 0)->terrain, 7);
    CHECK_EQ(tile(0, 0)->flags, 0);
    CHECK_EQ(tile(1, 0)->terrain, 7);
    CHECK_EQ(tile(1, 0)->flags, 0);
    CHECK_EQ(tile(2, 0)->terrain, 2);
    board(2, 1);
    tile(0, 0)->flags = GC_TILE_FIRE;
    tile(1, 0)->flags = GC_TILE_SMOKE;
    a = row(0, 0, 0, 4), b = row(1, 0, 0, 4);
    a.terrain = b.terrain = 7;
    gc_apply_effect(&g_st, &a, 1);
    gc_apply_effect(&g_st, &b, 1);
    CHECK_EQ(tile(0, 0)->terrain, 0);
    CHECK_EQ(tile(0, 0)->flags, GC_TILE_FIRE);
    CHECK_EQ(tile(1, 0)->terrain, 7);
    CHECK_EQ(tile(1, 0)->flags, GC_TILE_SMOKE);
}

/* S8: a deadly hit on a shielded or frozen unit reaches its tile */
TEST(deadly_hit_reaches_the_tile)
{
    for (int ice = 0; ice < 2; ice++) {
        board(3, 1);
        tile(0, 0)->terrain = 6;
        tile(1, 0)->terrain = 7;
        for (int k = 0; k < 2; k++) {
            put(k + 1, k, 0, 3, 6, ice ? GC_PAWN_FROZEN : GC_PAWN_SHIELD);
            tile(k, 0)->flags = ice ? GC_TILE_FROZEN : 0;
            GcDamage r = row(k, 0, 1000, 4);
            gc_apply_effect(&g_st, &r, 1);
            CHECK(gc_pawn_find(&g_st, k + 1) == NULL);
            CHECK_EQ(tile(k, 0)->terrain, 0);
            CHECK_EQ(tile(k, 0)->flags, k ? GC_TILE_SMOKE : GC_TILE_FIRE);
        }
    }
}

TEST(push_moves_one_tile_edge_does_nothing)
{
    board(3, 1);
    put(1, 1, 0, 3, 6, 0);
    GcDamage r = row(1, 0, 0, 1); /* push right */
    gc_apply_effect(&g_st, &r, 1);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->pos.x, 2);
    gc_apply_effect(&g_st, &r, 1); /* row is on (1,0): empty now */
    r = row(2, 0, 0, 1);             /* push into the edge */
    gc_apply_effect(&g_st, &r, 1);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->pos.x, 2);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->health, 3);
}

/* M1 (G4): a movement row moves the pawn on its start tile to its end tile;
 * the next row hits it there (a Prime_Shift throw over the mech). */
TEST(movement_row_moves_the_pawn)
{
    board(4, 1);
    put(1, 1, 0, 3, 6, 0);
    put(2, 2, 0, 3, 1, GC_PAWN_MECH);
    GcDamage rows[3] = { row(-1, -1, 0, 4), row(3, 0, 1, 4), row(-1, -1, 0, 4) };
    rows[0].moves = 1;
    rows[0].from = (GcPoint){ 1, 0 };
    rows[0].to = (GcPoint){ 3, 0 };
    CHECK_EQ(gc_apply_effect(&g_st, rows, 3), GC_FX_OK);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->pos.x, 3);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->health, 2);
    CHECK_EQ(gc_pawn_find(&g_st, 2)->health, 3); /* passed over, not hit */
    /* no pawn on the start tile: nothing moves, and the case is reported */
    CHECK_EQ(gc_apply_effect(&g_st, rows, 1), GC_FX_UNVERIFIED);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->pos.x, 3);
}

/* D18 (G4 step 6): iTerrain sets the terrain; a pawn on the tile lands like a pushed pawn */
TEST(terrain_rows)
{
    board(4, 1);
    put(1, 0, 0, 3, 6, 0);                                 /* ground Vek: drowns */
    put(2, 1, 0, 3, 1, GC_PAWN_MECH | GC_PAWN_MASSIVE | GC_PAWN_FIRE); /* massive mech: stays, fire out */
    put(3, 2, 0, 2, 6, GC_PAWN_FLYING);                    /* flyer over a new chasm: stays */
    CHECK_EQ(gc_spawn_plan(&g_st, (GcPoint){ 3, 0 }, 50, "Firefly1"), GC_TURN_OK);
    GcDamage rows[4] = { row(0, 0, 0, 4), row(1, 0, 0, 4), row(2, 0, 0, 4), row(3, 0, 0, 4) };
    rows[0].terrain = rows[1].terrain = 3; /* water */
    rows[2].terrain = rows[3].terrain = 9; /* chasm */
    CHECK_EQ(gc_apply_effect(&g_st, rows, 4), GC_FX_OK);
    CHECK(gc_pawn_find(&g_st, 1) == NULL);
    CHECK_EQ(gc_pawn_find(&g_st, 2)->flags & GC_PAWN_FIRE, 0);
    CHECK_EQ(gc_pawn_find(&g_st, 3)->health, 2);
    CHECK_EQ(tile(0, 0)->terrain, 3);
    CHECK_EQ(tile(3, 0)->terrain, 9);
    CHECK_EQ(tile(3, 0)->flags, 0); /* the spawn mark is gone */
    CHECK_EQ(g_st.spawn_count, 0);  /* and its Vek: none emerges there */
    /* D18d: a building row makes a building of 2 health (log 0601 Mission_Final) */
    board(1, 1);
    GcDamage b = row(0, 0, 0, 4);
    b.terrain = 1;
    gc_apply_effect(&g_st, &b, 1);
    CHECK_EQ(tile(0, 0)->terrain, 1);
    CHECK_EQ(tile(0, 0)->health, 2);
    CHECK_EQ(tile(0, 0)->flags, GC_TILE_BUILDING);
}

TEST(bump_into_pawn_and_mountain)
{
    board(3, 1);
    put(1, 0, 0, 3, 6, 0);
    put(2, 1, 0, 3, 1, GC_PAWN_MECH);
    GcDamage r = row(0, 0, 0, 1);
    gc_apply_effect(&g_st, &r, 1);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->health, 2);
    CHECK_EQ(gc_pawn_find(&g_st, 2)->health, 2);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->pos.x, 0);
    gc_pawn_remove(&g_st, 2);
    tile(1, 0)->terrain = 4;
    tile(1, 0)->health = 1;
    gc_apply_effect(&g_st, &r, 1);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->health, 1);
    CHECK_EQ(tile(1, 0)->terrain, 2); /* mountain at 0 health becomes terrain 2 */
    CHECK_EQ(tile(1, 0)->health, 0);
}

TEST(push_onto_a_pod) /* D17: log 0601 runs 098 (live) and 032 (killed) */
{
    board(3, 1);
    put(1, 0, 0, 3, 6, 0);
    tile(1, 0)->flags = GC_TILE_POD;
    GcDamage r = row(0, 0, 1, 1); /* 1 damage, push right */
    gc_apply_effect(&g_st, &r, 1);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->pos.x, 1);
    CHECK_EQ(tile(1, 0)->flags & GC_TILE_POD, 0); /* a live pawn ends the pod */
    board(3, 1);
    put(1, 0, 0, 1, 6, 0);
    tile(1, 0)->flags = GC_TILE_POD;
    gc_apply_effect(&g_st, &r, 1); /* killed and pushed */
    CHECK_EQ(tile(1, 0)->flags & GC_TILE_POD, GC_TILE_POD);
}

/* SO (VM 2026-12-24): the object under a mountain; a Vek or damage changes
   nothing; a mech pushed onto the open object uses it; then its pod can fall */
TEST(strange_object)
{
    board(4, 1);
    CHECK(gc_place_secret(&g_st, (GcPoint){ 2, 0 }) != GC_TURN_OK); /* ground */
    tile(2, 0)->terrain = 4;
    CHECK_EQ(gc_place_secret(&g_st, (GcPoint){ 2, 0 }), GC_TURN_OK);
    CHECK_EQ(g_st.secret, GC_SECRET_OBJECT);
    CHECK(!gc_secret_open(&g_st, (GcPoint){ 2, 0 }));
    CHECK(gc_place_secret_pod(&g_st, (GcPoint){ 0, 0 }) != GC_TURN_OK); /* not used yet */
    tile(2, 0)->terrain = 2; /* rubble */
    CHECK(gc_secret_open(&g_st, (GcPoint){ 2, 0 }));
    GcDamage hit = row(2, 0, 1, 4);
    gc_apply_effect(&g_st, &hit, 1);
    CHECK(gc_secret_open(&g_st, (GcPoint){ 2, 0 }));
    put(1, 1, 0, 3, 6, 0);
    GcDamage push = row(1, 0, 0, 1);
    gc_apply_effect(&g_st, &push, 1); /* a Vek pushed onto it */
    CHECK_EQ(gc_pawn_find(&g_st, 1)->pos.x, 2);
    CHECK(gc_secret_open(&g_st, (GcPoint){ 2, 0 }));
    CHECK_EQ(g_st.secret, GC_SECRET_OBJECT);
    gc_pawn_find(&g_st, 1)->pos.x = 3;
    put(2, 1, 0, 3, 1, GC_PAWN_MECH);
    gc_apply_effect(&g_st, &push, 1); /* a mech */
    CHECK_EQ(gc_pawn_find(&g_st, 2)->pos.x, 2);
    CHECK_EQ(tile(2, 0)->flags & GC_TILE_SECRET, 0);
    CHECK_EQ(g_st.secret, GC_SECRET_USED);
    CHECK_EQ(gc_place_secret_pod(&g_st, (GcPoint){ 0, 0 }), GC_TURN_OK);
    CHECK_EQ(g_st.secret, GC_SECRET_POD);
    CHECK_EQ(tile(0, 0)->flags & GC_TILE_POD, GC_TILE_POD);
    CHECK(gc_place_secret_pod(&g_st, (GcPoint){ 1, 0 }) != GC_TURN_OK); /* once */
}

/* V2: Storm Generator: each live enemy on smoke takes smoke_damage; mechs
   and enemies off smoke do not */
TEST(storm_generator_smoke)
{
    board(3, 1);
    put(1, 0, 0, 3, 6, 0);
    put(2, 1, 0, 3, 6, 0);
    put(3, 2, 0, 3, 1, GC_PAWN_MECH);
    tile(0, 0)->flags |= GC_TILE_SMOKE;
    tile(2, 0)->flags |= GC_TILE_SMOKE;
    gc_storm(&g_st); /* smoke_damage 0: nothing */
    CHECK_EQ(gc_pawn_find(&g_st, 1)->health, 3);
    g_st.smoke_damage = 1;
    gc_storm(&g_st);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->health, 2);
    CHECK_EQ(gc_pawn_find(&g_st, 2)->health, 3);
    CHECK_EQ(gc_pawn_find(&g_st, 3)->health, 3);
}

/* V2, T12: at End Turn the storm comes before the regeneration (logs 0812,
   0823): 1 health dies, 2 of 6 stays 2 */
TEST(storm_before_regeneration)
{
    board(4, 1);
    put(1, 0, 0, 1, 6, 0);
    put(2, 1, 0, 2, 6, 0);
    put(3, 2, 0, 2, 6, 0);
    put(4, 3, 0, 2, 6, GC_PAWN_LEADER_REGEN);
    for (int i = 1; i <= 4; i++)
        gc_pawn_find(&g_st, i)->max_health = 3;
    tile(0, 0)->flags |= GC_TILE_SMOKE;
    tile(1, 0)->flags |= GC_TILE_SMOKE;
    g_st.smoke_damage = 1;
    g_st.team = 1;
    gc_end_player_turn(&g_st);
    CHECK(gc_pawn_find(&g_st, 1) == NULL || gc_pawn_find(&g_st, 1)->health == 0);
    CHECK_EQ(gc_pawn_find(&g_st, 2)->health, 2);
    CHECK_EQ(gc_pawn_find(&g_st, 3)->health, 3);
}

/* PV1, PV1b: Auto-Shields: a damaged building that stands gets a shield; the
   shield takes the next hit, before the grid defense, and does not come back */
TEST(auto_shields)
{
    board(2, 1);
    tile(0, 0)->terrain = 1;
    tile(0, 0)->health = 2;
    tile(0, 0)->flags = GC_TILE_BUILDING;
    g_st.power = 5;
    g_st.squad = GC_SQ_AUTO_SHIELD;
    GcDamage r = row(0, 0, 1, 4);
    gc_apply_effect(&g_st, &r, 1);
    CHECK_EQ(tile(0, 0)->health, 1);
    CHECK(tile(0, 0)->flags & GC_TILE_SHIELD);
    r.resisted = 1;
    gc_apply_effect(&g_st, &r, 1);
    CHECK_EQ(tile(0, 0)->health, 1);
    CHECK(!(tile(0, 0)->flags & GC_TILE_SHIELD));
    r.resisted = 0;
    gc_apply_effect(&g_st, &r, 1);
    CHECK_EQ(tile(0, 0)->terrain, 2);
    CHECK_EQ(g_st.power, 3);
}

/* PV2: Critical Shields: at grid power 1 every standing building is shielded */
TEST(critical_shields)
{
    board(3, 1);
    for (int x = 0; x < 3; x++) {
        tile(x, 0)->terrain = 1;
        tile(x, 0)->health = 1;
        tile(x, 0)->flags = GC_TILE_BUILDING;
    }
    g_st.power = 3;
    g_st.squad = GC_SQ_CRIT_SHIELD;
    GcDamage a = row(0, 0, 1, 4), b = row(1, 0, 1, 4);
    gc_apply_effect(&g_st, &a, 1);
    CHECK_EQ(g_st.power, 2);
    CHECK(!(tile(2, 0)->flags & GC_TILE_SHIELD));
    gc_apply_effect(&g_st, &b, 1);
    CHECK_EQ(g_st.power, 1);
    CHECK(tile(2, 0)->flags & GC_TILE_SHIELD);
    CHECK(!(tile(1, 0)->flags & GC_TILE_SHIELD));
}

/* PV3: Stabilizers: a mech on a spawn mark blocks it and takes no damage; a Vek does */
TEST(stabilizers)
{
    board(2, 1);
    put(1, 0, 0, 3, 1, GC_PAWN_MECH);
    put(2, 1, 0, 3, 6, 0);
    tile(0, 0)->flags = tile(1, 0)->flags = GC_TILE_SPAWNING;
    g_st.squad = GC_SQ_NO_BLOCK_HIT;
    gc_block_spawns(&g_st);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->health, 3);
    CHECK_EQ(gc_pawn_find(&g_st, 2)->health, 2);
    CHECK(tile(0, 0)->flags & GC_TILE_SPAWNING);
}

/* PV4: Nanofilter Mending: a smoke row, a push into smoke and a walk into it */
TEST(smoke_repairs_mechs)
{
    board(4, 1);
    put(1, 0, 0, 1, 1, GC_PAWN_MECH | GC_PAWN_FIRE | GC_PAWN_ACID)->max_health = 4;
    put(2, 3, 0, 1, 6, 0)->max_health = 3;
    g_st.squad = GC_SQ_HEAL_SMOKE;
    GcDamage s[2] = { row(0, 0, 0, 4), row(3, 0, 0, 4) };
    s[0].smoke = s[1].smoke = 1;
    gc_apply_effect(&g_st, s, 2);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->health, 2);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->flags & (GC_PAWN_FIRE | GC_PAWN_ACID), 0);
    CHECK(!(tile(0, 0)->flags & GC_TILE_SMOKE));
    CHECK_EQ(gc_pawn_find(&g_st, 2)->health, 1); /* not a Vek */
    CHECK(tile(3, 0)->flags & GC_TILE_SMOKE);
    tile(1, 0)->flags |= GC_TILE_SMOKE;
    GcDamage p = row(0, 0, 0, 1);
    gc_apply_effect(&g_st, &p, 1);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->health, 3);
    CHECK(!(tile(1, 0)->flags & GC_TILE_SMOKE));
    tile(1, 0)->terrain = 7; /* PV4b: hit sand makes smoke, the mech uses it */
    p = row(1, 0, 2, 4);
    gc_apply_effect(&g_st, &p, 1);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->health, 2);
    CHECK_EQ(tile(1, 0)->terrain, 0);
    CHECK(!(tile(1, 0)->flags & GC_TILE_SMOKE));
    gc_pawn_find(&g_st, 1)->health = 3;
    for (int k = 0; k < 2; k++) { /* the smoke goes at full health too */
        tile(2, 0)->flags |= GC_TILE_SMOKE;
        gc_move_end(&g_st, 1, (GcPoint){ 2, 0 });
        CHECK_EQ(gc_pawn_find(&g_st, 1)->health, 4);
        CHECK(!(tile(2, 0)->flags & GC_TILE_SMOKE));
    }
}

/* PV5: Psionic Receiver: the Vek psions serve the mechs */
TEST(psionic_receiver)
{
    for (int on = 0; on < 2; on++) {
        board(4, 1);
        g_st.squad = on ? GC_SQ_PSIONS : 0;
        put(1, 0, 0, 3, 1, GC_PAWN_MECH)->max_health = 3;
        put(2, 1, 0, 3, 6, 0)->max_health = 3;
        GcPawn ps = *gc_pawn_find(&g_st, 2);
        ps.id = 9;
        ps.pos.x = 3;
        ps.flags = GC_PAWN_LEADER_HEALTH;
        gc_spawn(&g_st, &ps);
        CHECK_EQ(gc_pawn_find(&g_st, 1)->health, 3 + on);
        GcDamage k = row(3, 0, 9, 4);
        gc_apply_effect(&g_st, &k, 1);
        CHECK_EQ(gc_pawn_find(&g_st, 1)->health, 3);
        ps.flags = GC_PAWN_LEADER_ARMOR;
        gc_spawn(&g_st, &ps);
        GcDamage h = row(0, 0, 2, 4);
        gc_apply_effect(&g_st, &h, 1);
        CHECK_EQ(gc_pawn_find(&g_st, 1)->health, 1 + on);
        gc_apply_effect(&g_st, &k, 1);
        CHECK(gc_pawn_find(&g_st, 9) == NULL || gc_pawn_find(&g_st, 9)->health <= 0);
        gc_pawn_find(&g_st, 1)->health = 1;
        ps.flags = GC_PAWN_LEADER_REGEN;
        gc_spawn(&g_st, &ps);
        gc_end_player_turn(&g_st);
        CHECK_EQ(gc_pawn_find(&g_st, 1)->health, 1 + on);
        gc_pawn_find(&g_st, 9)->flags = GC_PAWN_LEADER_EXPLODE;
        int before = gc_pawn_find(&g_st, 2)->health;
        GcDamage d = row(0, 0, 9, 4);
        gc_apply_effect(&g_st, &d, 1);
        CHECK_EQ(gc_pawn_find(&g_st, 2)->health, before - on);
    }
}

/* PV6: Networked Shielding: no damage to a mech in the player's turn, hits and
   bumps; fire sticks; damage again after End Turn */
TEST(networked_shielding)
{
    board(3, 1);
    put(1, 0, 0, 3, 1, GC_PAWN_MECH);
    put(2, 1, 0, 3, 6, 0);
    g_st.team = 1;
    g_st.squad = GC_SQ_TURN_SHIELD;
    GcDamage r[2] = { row(0, 0, 1000, 4), row(0, 0, 0, 1) };
    r[1].fire = 1;
    gc_apply_effect(&g_st, r, 2);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->health, 3);
    CHECK(gc_pawn_find(&g_st, 1)->flags & GC_PAWN_FIRE);
    CHECK_EQ(gc_pawn_find(&g_st, 2)->health, 2); /* the Vek takes the bump */
    gc_pawn_find(&g_st, 1)->flags &= ~(uint32_t)GC_PAWN_FIRE;
    gc_end_player_turn(&g_st);
    GcDamage q = row(0, 0, 1, 4);
    gc_apply_effect(&g_st, &q, 1);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->health, 2);
}

/* PV7: Void Shocker: a queued attack that hurts nothing costs the Vek 1
   health, armor or not; one that hurts a unit does not */
TEST(void_shocker)
{
    board(4, 1);
    put(1, 0, 0, 3, 6, GC_PAWN_QUEUED | GC_PAWN_ARMOR);
    put(2, 1, 0, 3, 1, GC_PAWN_MECH);
    tile(2, 0)->terrain = 1;
    tile(2, 0)->health = 1;
    tile(2, 0)->flags = GC_TILE_BUILDING | GC_TILE_SHIELD;
    g_st.void_shock = 1;
    GcDamage hit = row(1, 0, 1, 4), dome = row(2, 0, 1, 4), miss = row(3, 0, 1, 4);
    gc_queued_attack(&g_st, 1, &hit, 1);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->health, 3);
    gc_queued_attack(&g_st, 1, &dome, 1);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->health, 2);
    gc_queued_attack(&g_st, 1, &miss, 1);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->health, 1);
    CHECK_EQ(g_st.shock_n, 2); /* for its picture */
    CHECK_EQ(g_st.shocked, 1);
    gc_queued_attack(&g_st, 1, &dome, 1); /* the shield is gone: the building falls */
    CHECK_EQ(gc_pawn_find(&g_st, 1)->health, 1);
    gc_queued_attack(&g_st, 1, &miss, 1);
    CHECK(gc_pawn_find(&g_st, 1) == NULL);
}

/* T13: the Psion Tyrant's hit: every unit of the player, not the Vek; armor
   stops it, a shield and ice take it, acid does not double it, the ground stays */
TEST(tyrant_hits_the_players_units)
{
    static const struct { uint32_t f; int team, left; } U[] = {
        { GC_PAWN_MECH, 1, 2 }, { GC_PAWN_NEUTRAL, 1, 2 }, { GC_PAWN_MECH | GC_PAWN_ARMOR, 1, 3 },
        { GC_PAWN_MECH | GC_PAWN_SHIELD, 1, 3 }, { GC_PAWN_FROZEN, 1, 3 }, { GC_PAWN_ACID, 1, 2 }, { 0, 6, 3 } };
    board(8, 1);
    for (int i = 0; i < 7; i++) {
        put(i, i, 0, 3, U[i].team, U[i].f);
        tile(i, 0)->terrain = 6; /* forest */
    }
    gc_tyrant_hit(&g_st);
    for (int i = 0; i < 7; i++) {
        CHECK_EQ(gc_pawn_find(&g_st, i)->health, U[i].left);
        CHECK_EQ(gc_pawn_find(&g_st, i)->flags & (GC_PAWN_SHIELD | GC_PAWN_FROZEN | GC_PAWN_FIRE), 0);
        CHECK_EQ(tile(i, 0)->terrain, 6);
    }
}

/* V1: Vek Hormones: an enemy's queued attack does enemy_ff more to an enemy,
   not to a mech */
TEST(vek_hormones)
{
    board(3, 1);
    put(1, 0, 0, 3, 6, GC_PAWN_QUEUED);
    put(2, 1, 0, 4, 6, 0);
    put(3, 2, 0, 4, 1, GC_PAWN_MECH);
    g_st.enemy_ff = 1;
    GcDamage r[2] = { row(1, 0, 1, 4), row(2, 0, 1, 4) };
    gc_queued_attack(&g_st, 1, r, 2);
    CHECK_EQ(gc_pawn_find(&g_st, 2)->health, 2);
    CHECK_EQ(gc_pawn_find(&g_st, 3)->health, 3);
    /* a mech's attack: no bonus */
    gc_mech_attack(&g_st, 3, r, 1);
    CHECK_EQ(gc_pawn_find(&g_st, 2)->health, 1);
}

/* A2: an acid pawn that the hit kills leaves acid on its tile, a flyer too
   (corpus: Mission_Barrels 0707_071 check 9118, an acid Hornet1 at 2 health,
   1 damage doubled) */
TEST(acid_flyer_death_drops_acid)
{
    board(3, 1);
    put(1, 1, 0, 2, 6, GC_PAWN_FLYING | GC_PAWN_ACID);
    GcDamage r = row(1, 0, 1, 4);
    gc_apply_effect(&g_st, &r, 1);
    CHECK(gc_pawn_find(&g_st, 1) == NULL);
    CHECK(tile(1, 0)->flags & GC_TILE_ACID);
}

TEST(acid_death_with_armor_psion)
{
    board(4, 2);
    put(1, 1, 0, 2, 6, GC_PAWN_ACID);
    put(2, 2, 0, 2, 6, 0);
    put(3, 0, 1, 2, 6, GC_PAWN_LEADER_ARMOR);
    GcDamage r = row(1, 0, 1, 1);
    gc_apply_effect(&g_st, &r, 1);
    CHECK(gc_pawn_find(&g_st, 1) == NULL); /* 1 doubled, no armor: dead */
    CHECK(tile(1, 0)->flags & GC_TILE_ACID);
}

/* Z1b: smoke on a building and on a mountain (corpus 55 of 55, 26 of 26) */
TEST(smoke_on_buildings_and_mountains)
{
    board(2, 1);
    tile(0, 0)->terrain = 1;
    tile(0, 0)->health = 1;
    tile(0, 0)->flags = GC_TILE_BUILDING;
    tile(1, 0)->terrain = 4;
    tile(1, 0)->health = 2;
    GcDamage r[2] = { row(0, 0, 0, 4), row(1, 0, 0, 4) };
    r[0].smoke = r[1].smoke = 1;
    CHECK_EQ(gc_apply_effect(&g_st, r, 2), 0);
    CHECK_EQ(tile(0, 0)->flags, GC_TILE_BUILDING | GC_TILE_SMOKE);
    CHECK_EQ(tile(1, 0)->flags, GC_TILE_SMOKE);
    CHECK_EQ(tile(1, 0)->health, 2);
}

/* acid on empty sand: road with acid (corpus 16 of 16) */
TEST(acid_on_sand)
{
    board(1, 1);
    tile(0, 0)->terrain = 7;
    GcDamage r = row(0, 0, 0, 4);
    r.acid = 1;
    CHECK_EQ(gc_apply_effect(&g_st, &r, 1), 0);
    CHECK_EQ(tile(0, 0)->terrain, 0);
    CHECK_EQ(tile(0, 0)->flags, GC_TILE_ACID);
}

/* fire on a mountain (flag, stays), on rubble under a pawn, on ice under a
   walking pawn (water) - corpus 2026-12-19 */
TEST(fire_on_mountain_rubble_ice)
{
    board(3, 1);
    tile(0, 0)->terrain = 4;
    tile(0, 0)->health = 2;
    tile(1, 0)->terrain = 2;
    tile(2, 0)->terrain = 5;
    tile(2, 0)->health = 2;
    put(1, 1, 0, 3, 1, GC_PAWN_MECH);
    put(2, 2, 0, 3, 1, GC_PAWN_MECH);
    GcDamage r[3] = { row(0, 0, 0, 4), row(1, 0, 0, 4), row(2, 0, 0, 4) };
    r[0].fire = r[1].fire = r[2].fire = 1;
    gc_apply_effect(&g_st, r, 3);
    CHECK_EQ(tile(0, 0)->terrain, 4);
    CHECK(tile(0, 0)->flags & GC_TILE_FIRE);
    CHECK(tile(1, 0)->flags & GC_TILE_FIRE);
    CHECK_EQ(tile(2, 0)->terrain, 3);
}

/* Z9: freezing a mountain gives it the frozen flag (corpus 45 of 45) */
TEST(freeze_mountain)
{
    board(1, 1);
    tile(0, 0)->terrain = 4;
    tile(0, 0)->health = 2;
    GcDamage r = row(0, 0, 0, 4);
    r.frozen = 1;
    CHECK_EQ(gc_apply_effect(&g_st, &r, 1), 0);
    CHECK_EQ(tile(0, 0)->flags, GC_TILE_FROZEN);
}

/* D19: a destroyed flying mech is a wreck without the flying flag */
TEST(wreck_not_flying)
{
    board(1, 1);
    put(1, 0, 0, 1, 1, GC_PAWN_MECH | GC_PAWN_FLYING);
    GcDamage r = row(0, 0, 2, 4);
    gc_apply_effect(&g_st, &r, 1);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->flags, GC_PAWN_MECH | GC_PAWN_DEAD);
}

/* T8b: a fire row does not set a fire-immune mech on fire */
TEST(fire_immune_mech_fire_row)
{
    board(1, 1);
    put(1, 0, 0, 3, 1, GC_PAWN_MECH | GC_PAWN_FIRE_IMMUNE);
    GcDamage r = row(0, 0, 0, 4);
    r.fire = 1;
    gc_apply_effect(&g_st, &r, 1);
    CHECK(!(gc_pawn_find(&g_st, 1)->flags & GC_PAWN_FIRE));
    CHECK(tile(0, 0)->flags & GC_TILE_FIRE);
}

/* M2: a teleport pair (A -> B, B -> A) swaps the two pawns */
TEST(teleport_swap)
{
    board(3, 1);
    put(1, 0, 0, 3, 1, GC_PAWN_MECH);
    put(2, 2, 0, 2, 6, 0);
    GcDamage r[2] = { row(-1, -1, 0, 4), row(-1, -1, 0, 4) };
    r[0].moves = r[1].moves = 1;
    r[0].from = (GcPoint){ 0, 0 };
    r[0].to = (GcPoint){ 2, 0 };
    r[1].from = (GcPoint){ 2, 0 };
    r[1].to = (GcPoint){ 0, 0 };
    gc_apply_effect(&g_st, r, 2);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->pos.x, 2);
    CHECK_EQ(gc_pawn_find(&g_st, 2)->pos.x, 0);
}

/* M3: DIR_FLIP (6) turns a queued attack around */
TEST(flip_queued_attack)
{
    board(3, 1);
    GcPawn *v = put(1, 1, 0, 3, 6, GC_PAWN_QUEUED);
    v->queue_dir = (GcPoint){ 1, 0 };
    GcDamage r = row(1, 0, 2, 6);
    gc_apply_effect(&g_st, &r, 1);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->queue_dir.x, -1);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->pos.x, 1);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->health, 1);
}

TEST(force_amp_bump) /* D16: Passive_ForceAmp, log 0601 runs 080 to 085 */
{
    board(3, 1);
    put(1, 0, 0, 4, 6, 0);
    put(2, 1, 0, 4, 6, 0);
    put(3, 2, 0, 3, 1, GC_PAWN_MECH | GC_PAWN_FORCE_AMP);
    GcDamage r = row(0, 0, 0, 1);
    gc_apply_effect(&g_st, &r, 1);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->health, 2); /* a Vek: 1 + 1 */
    CHECK_EQ(gc_pawn_find(&g_st, 2)->health, 2);
    CHECK_EQ(gc_pawn_find(&g_st, 3)->health, 3); /* not in the bump */
}

TEST(terrain_damage)
{
    board(3, 1);
    tile(0, 0)->terrain = 6;
    tile(1, 0)->terrain = 7;
    tile(2, 0)->terrain = 4;
    tile(2, 0)->health = 2;
    GcDamage rows[3] = { row(0, 0, 1, 4), row(1, 0, 1, 4), row(2, 0, 1, 4) };
    CHECK_EQ(gc_apply_effect(&g_st, rows, 3), GC_FX_OK);
    CHECK(tile(0, 0)->terrain == 0 && (tile(0, 0)->flags & GC_TILE_FIRE));
    CHECK(tile(1, 0)->terrain == 0 && (tile(1, 0)->flags & GC_TILE_SMOKE));
    CHECK(tile(2, 0)->terrain == 4 && tile(2, 0)->health == 1);
    GcDamage zero = row(0, 0, 0, 4);
    tile(0, 0)->terrain = 6;
    tile(0, 0)->flags = 0;
    gc_apply_effect(&g_st, &zero, 1); /* damage 0 changes nothing */
    CHECK(tile(0, 0)->terrain == 6 && tile(0, 0)->flags == 0);
}

TEST(buildings_and_grid_power)
{
    board(3, 1);
    g_st.power = 7;
    tile(0, 0)->terrain = 1;
    tile(0, 0)->health = 2;
    tile(0, 0)->flags = GC_TILE_BUILDING;
    GcDamage r = row(0, 0, 1, 4);
    CHECK_EQ(gc_apply_effect(&g_st, &r, 1), GC_FX_OK);
    CHECK_EQ(tile(0, 0)->health, 1);
    CHECK_EQ(g_st.power, 6);
    r.damage = 3; /* only the health it has left counts */
    gc_apply_effect(&g_st, &r, 1);
    CHECK_EQ(g_st.power, 5);
    CHECK_EQ(tile(0, 0)->terrain, 2);
    CHECK_EQ(tile(0, 0)->flags & GC_TILE_BUILDING, 0);
    tile(1, 0)->terrain = 4; /* mountain: 1 per hit */
    tile(1, 0)->health = 2;
    r = row(1, 0, 3, 4);
    gc_apply_effect(&g_st, &r, 1);
    CHECK_EQ(tile(1, 0)->health, 1);
    CHECK_EQ(tile(1, 0)->terrain, 4);
}

TEST(drowning)
{
    board(2, 1);
    tile(1, 0)->terrain = 3;
    put(1, 0, 0, 3, 6, 0);
    GcDamage r = row(0, 0, 0, 1);
    gc_apply_effect(&g_st, &r, 1);
    CHECK(gc_pawn_find(&g_st, 1) == NULL);
    put(2, 0, 0, 3, 6, GC_PAWN_MASSIVE);
    gc_apply_effect(&g_st, &r, 1);
    CHECK(gc_pawn_find(&g_st, 2) && gc_pawn_find(&g_st, 2)->pos.x == 1);
}

TEST(health_psion_death)
{
    board(4, 1);
    put(1, 0, 0, 2, 6, GC_PAWN_LEADER_HEALTH);
    put(2, 2, 0, 4, 6, 0);
    put(3, 3, 0, 3, 1, GC_PAWN_MECH);
    GcDamage r = row(0, 0, 2, 4);
    CHECK_EQ(gc_apply_effect(&g_st, &r, 1), GC_FX_OK);
    CHECK(gc_pawn_find(&g_st, 1) == NULL);
    CHECK_EQ(gc_pawn_find(&g_st, 2)->health, 3); /* same team: -1 */
    CHECK_EQ(gc_pawn_find(&g_st, 3)->health, 3); /* other team: unchanged */
    /* P1b: a pawn at 1 health dies with it (22 recorded psion deaths; an
       tester observation said otherwise) */
    board(3, 1);
    put(1, 0, 0, 2, 6, GC_PAWN_LEADER_HEALTH);
    put(2, 2, 0, 1, 6, 0);
    CHECK_EQ(gc_apply_effect(&g_st, &r, 1), GC_FX_UNVERIFIED);
    CHECK(gc_pawn_find(&g_st, 2) == NULL);
}

TEST(death_damage_goes_through) /* S8: lab probe death_shield 2026-12-23 */
{
    board(4, 1);
    put(1, 0, 0, 3, 6, GC_PAWN_SHIELD);
    put(2, 1, 0, 3, 6, GC_PAWN_FROZEN);
    put(3, 2, 0, 3, 6, GC_PAWN_SHIELD | GC_PAWN_ARMOR);
    put(4, 3, 0, 3, 6, GC_PAWN_SHIELD);
    GcDamage r[4] = { row(0, 0, 1000, 4), row(1, 0, 1000, 4), row(2, 0, 1000, 4), row(3, 0, 9, 4) };
    gc_apply_effect(&g_st, r, 4);
    CHECK(!gc_pawn_find(&g_st, 1) && !gc_pawn_find(&g_st, 2) && !gc_pawn_find(&g_st, 3));
    CHECK(gc_pawn_find(&g_st, 4) && gc_pawn_find(&g_st, 4)->health == 3); /* any other hit: the shield takes it */
}

TEST(move_onto_a_living_unit) /* M2b: lab probe move_onto 2026-12-23 */
{
    for (int shield = 0; shield < 2; shield++) {
        board(3, 1);
        put(1, 0, 0, 3, 6, 0);
        put(2, 1, 0, 3, 6, shield ? GC_PAWN_SHIELD : 0);
        GcDamage r[2] = { row(1, 0, 4, 4), row(1, 0, 0, 4) };
        r[1].moves = 1;
        r[1].from = (GcPoint){ 0, 0 };
        r[1].to = (GcPoint){ 1, 0 };
        gc_apply_effect(&g_st, r, 2);
        CHECK_EQ(gc_pawn_find(&g_st, 1)->pos.x, shield ? 0 : 1);
        CHECK((gc_pawn_find(&g_st, 2) != NULL) == shield);
    }
}

TEST(two_health_psions) /* P1d: lab probe two_psions 2026-12-23 */
{
    board(6, 1);
    put(1, 2, 0, 3, 6, 0);
    g_st.pawns[0].max_health = 3;
    GcPawn a = { .id = 2, .type = "J", .pos = { 0, 0 }, .health = 2, .team = 6, .flags = GC_PAWN_LEADER_HEALTH }, b = a;
    b.id = 3;
    b.pos.x = 4;
    gc_spawn(&g_st, &a);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->health, 4);
    gc_spawn(&g_st, &b);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->health, 4); /* the second one adds nothing */
    CHECK_EQ(gc_pawn_find(&g_st, 1)->health, gc_health_cap(&g_st, gc_pawn_find(&g_st, 1)));
    GcState both = g_st;
    GcDamage r[2] = { row(0, 0, 5, 4), row(4, 0, 5, 4) };
    gc_apply_effect(&g_st, r, 1);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->health, 4); /* one still lives */
    gc_apply_effect(&g_st, r + 1, 1);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->health, 3);
    gc_apply_effect(&both, r, 2); /* both at once: 1, not 2 */
    CHECK_EQ(gc_pawn_find(&both, 1)->health, 3);
}

TEST(killed_pawn_is_still_pushed) /* D7 */
{
    board(3, 1);
    put(1, 0, 0, 1, 6, 0);
    put(2, 1, 0, 3, 6, 0);
    GcDamage r = row(0, 0, 1, 1);
    CHECK_EQ(gc_apply_effect(&g_st, &r, 1), GC_FX_OK);
    CHECK(gc_pawn_find(&g_st, 1) == NULL);
    CHECK_EQ(gc_pawn_find(&g_st, 2)->health, 2); /* the dead pawn's bump */
}

TEST(corpse_stays_at_zero_health) /* D8 */
{
    board(2, 1);
    put(1, 0, 0, 1, 2, GC_PAWN_CORPSE);
    GcDamage r = row(0, 0, 1, 4);
    CHECK_EQ(gc_apply_effect(&g_st, &r, 1), GC_FX_OK);
    GcPawn *p = gc_pawn_find(&g_st, 1);
    CHECK(p != NULL);
    if (p) {
        CHECK_EQ(p->health, 0);
        CHECK(p->flags & GC_PAWN_DEAD);
    }
    CHECK_EQ(gc_apply_effect(&g_st, &r, 1), GC_FX_OK); /* a hit on the corpse changes nothing */
    CHECK_EQ(gc_pawn_find(&g_st, 1)->health, 0);
}

TEST(damage_zero_spares_buildings) /* D9 */
{
    board(1, 1);
    g_st.power = 5;
    tile(0, 0)->terrain = 1;
    tile(0, 0)->health = 2;
    tile(0, 0)->flags = GC_TILE_BUILDING;
    GcDamage r = row(0, 0, 500, 4);
    CHECK_EQ(gc_apply_effect(&g_st, &r, 1), GC_FX_OK);
    CHECK_EQ(tile(0, 0)->health, 2);
    CHECK_EQ(g_st.power, 5);
    put(1, 0, 0, 3, 6, 0);
    CHECK_EQ(gc_apply_effect(&g_st, &r, 1), GC_FX_UNVERIFIED); /* on a pawn: not seen */
}

TEST(pushed_into_chasm) /* D10 */
{
    board(2, 1);
    tile(1, 0)->terrain = 9;
    put(1, 0, 0, 3, 6, 0);
    GcDamage r = row(0, 0, 0, 1);
    CHECK_EQ(gc_apply_effect(&g_st, &r, 1), GC_FX_OK);
    CHECK(gc_pawn_find(&g_st, 1) == NULL);
    put(2, 0, 0, 3, 6, GC_PAWN_FLYING);
    CHECK_EQ(gc_apply_effect(&g_st, &r, 1), GC_FX_UNVERIFIED);
}

TEST(mines) /* I1, I2 */
{
    board(3, 1);
    tile(1, 0)->flags |= GC_TILE_ITEM;
    put(1, 0, 0, 3, 6, GC_PAWN_FLYING);
    GcDamage r0 = row(0, 0, 0, 1);
    gc_apply_effect(&g_st, &r0, 1); /* the item kind not known: no item rule */
    CHECK_EQ(gc_pawn_find(&g_st, 1)->pos.x, 1);
    CHECK(tile(1, 0)->flags & GC_TILE_ITEM);
    gc_pawn_find(&g_st, 1)->pos.x = 0;
    g_st.item_kind = GC_ITEM_DEATH; /* flyers too (a Hornet1, log 0581) */
    GcDamage r = row(0, 0, 0, 1);
    CHECK_EQ(gc_apply_effect(&g_st, &r, 1), GC_FX_OK);
    CHECK(gc_pawn_find(&g_st, 1) == NULL);
    CHECK_EQ(tile(1, 0)->flags & GC_TILE_ITEM, 0); /* the mine is used */
    tile(2, 0)->flags |= GC_TILE_ITEM;
    r = row(2, 0, 1, 4); /* damage on an empty mine tile */
    gc_apply_effect(&g_st, &r, 1);
    CHECK_EQ(tile(2, 0)->flags & GC_TILE_ITEM, 0);
    /* I3: a freeze mine */
    board(2, 1);
    g_st.item_kind = GC_ITEM_FREEZE;
    tile(1, 0)->flags |= GC_TILE_ITEM;
    put(2, 0, 0, 3, 6, 0);
    CHECK_EQ(gc_apply_effect(&g_st, &r, 0), GC_FX_OK);
    r = row(0, 0, 0, 1);
    CHECK_EQ(gc_apply_effect(&g_st, &r, 1), GC_FX_OK);
    CHECK(gc_pawn_find(&g_st, 2)->flags & GC_PAWN_FROZEN);
    CHECK_EQ(tile(1, 0)->flags & (GC_TILE_ITEM | GC_TILE_FROZEN), GC_TILE_FROZEN);
}

/* P2d: the Vek that the shot killed explodes before the second push (log 0829); D15b: one that its bump killed blocks (log 0771) */
TEST(blast_before_the_second_push)
{
    for (int hp = 2; hp <= 3; hp++) {
        board(8, 1);
        put(1, 1, 0, 2, 6, 0)->max_health = 2;
        put(9, 2, 0, hp, 6, 0)->max_health = 3;
        if (hp == 2)
            put(7, 7, 0, 2, 6, GC_PAWN_LEADER_EXPLODE);
        tile(3, 0)->terrain = 4;
        tile(3, 0)->health = 2;
        GcDamage r[2] = { row(2, 0, 2, 1), row(1, 0, 0, 1) };
        gc_apply_effect(&g_st, r, 2);
        CHECK(gc_pawn_find(&g_st, 9) == NULL);
        CHECK_EQ(gc_pawn_find(&g_st, 1)->health, 1);
        CHECK_EQ(gc_pawn_find(&g_st, 1)->pos.x, hp == 2 ? 2 : 1);
    }
}

/* A2c: a unit pushed onto the tile of an acid Vek that the same shot killed takes the acid (log 1383, Brute_PierceShot) */
TEST(pushed_onto_a_dead_acid_vek)
{
    board(5, 1);
    put(1, 1, 0, 2, 1, GC_PAWN_MECH)->max_health = 2;
    put(9, 2, 0, 3, 6, GC_PAWN_ACID)->max_health = 3;
    tile(3, 0)->terrain = 4;
    tile(3, 0)->health = 2;
    GcDamage r[2] = { row(2, 0, 2, 1), row(1, 0, 0, 1) };
    gc_apply_effect(&g_st, r, 2);
    CHECK_EQ(tile(3, 0)->health, 1);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->pos.x, 2);
    CHECK(gc_pawn_find(&g_st, 1)->flags & GC_PAWN_ACID);
    CHECK(!(tile(2, 0)->flags & GC_TILE_ACID));
}

TEST(repair_platform) /* I4 */
{
    board(4, 1);
    g_st.item_kind = GC_ITEM_REPAIR;
    tile(1, 0)->flags |= GC_TILE_ITEM;
    tile(3, 0)->flags |= GC_TILE_ITEM;
    put(1, 0, 0, 1, 6, 0);
    GcPawn *p = gc_pawn_find(&g_st, 1);
    p->max_health = 3;
    p->mites = 1;
    p->flags |= GC_PAWN_FIRE | GC_PAWN_ACID; /* lab probe platform: both go */
    GcDamage r = row(0, 0, 0, 1);
    CHECK_EQ(gc_apply_effect(&g_st, &r, 1), GC_FX_OK); /* pushed onto it */
    p = gc_pawn_find(&g_st, 1);
    CHECK_EQ(p->pos.x, 1);
    CHECK_EQ(p->health, 3); /* full, not over the maximum */
    CHECK_EQ(p->mites, 0);
    CHECK_EQ(p->flags & (GC_PAWN_FIRE | GC_PAWN_ACID), 0);
    CHECK_EQ(tile(1, 0)->flags & GC_TILE_ITEM, 0);
    CHECK_EQ(g_st.spent, (uint64_t)1 << 1);
    r = row(3, 0, 3, 4); /* damage and ice leave an empty platform, fire ends it (lab platform_hit, item_rows) */
    gc_apply_effect(&g_st, &r, 1);
    CHECK(tile(3, 0)->flags & GC_TILE_ITEM);
    r = row(3, 0, 0, 4);
    r.fire = 1;
    gc_apply_effect(&g_st, &r, 1);
    CHECK_EQ(tile(3, 0)->flags & GC_TILE_ITEM, 0);
    CHECK_EQ(g_st.spent, ((uint64_t)1 << 1) | ((uint64_t)1 << 3));
}

TEST(vek_mites_stay) /* N1 (lab probe mites 2026-12-23: a hit on a shield, smoke, a push, a new shield) */
{
    for (int k = 0; k < 4; k++) {
        board(2, 1);
        put(1, 0, 0, 3, 1, GC_PAWN_MECH | (k == 0 ? GC_PAWN_SHIELD : 0));
        gc_pawn_find(&g_st, 1)->mites = 1;
        GcDamage r = row(0, 0, k == 0 ? 1 : 0, k == 2 ? 1 : 4);
        r.smoke = k == 1;
        r.shield = k == 3;
        gc_apply_effect(&g_st, &r, 1);
        CHECK_EQ(gc_pawn_find(&g_st, 1)->mites, 1);
    }
}

TEST(vek_mites_leave) /* N1 */
{
    for (int k = 0; k < 4; k++) {
        board(2, 1);
        put(1, 0, 0, 3, 1, GC_PAWN_MECH);
        gc_pawn_find(&g_st, 1)->mites = 1;
        GcDamage r = row(0, 0, k == 0 ? 1 : 0, 4);
        if (k == 1)
            r.fire = 1;
        if (k == 2)
            r.acid = 1;
        if (k == 3)
            r.frozen = 1;
        gc_apply_effect(&g_st, &r, 1);
        CHECK_EQ(gc_pawn_find(&g_st, 1)->mites, 0);
    }
    board(2, 1); /* a row that does nothing leaves them */
    put(1, 0, 0, 3, 1, GC_PAWN_MECH);
    gc_pawn_find(&g_st, 1)->mites = 1;
    GcDamage r = row(1, 0, 1, 4);
    gc_apply_effect(&g_st, &r, 1);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->mites, 1);
}

/* PN1 to PN3: the Smoldering, Arachnid and Raging Psions (lab 2026-12-23) */
TEST(new_psions)
{
    board(6, 2);
    g_st.turn = 1;
    put(1, 5, 1, 2, 6, GC_PAWN_FLYING);
    gc_pawn_find(&g_st, 1)->psion = GC_PSION_FIRE;
    put(2, 0, 0, 3, 6, GC_PAWN_FIRE);
    put(3, 2, 0, 1, 6, GC_PAWN_FIRE);
    gc_pawn_find(&g_st, 3)->psion = GC_PSION_MINOR; /* a Spiderling: no bonus */
    put(4, 4, 0, 3, 1, GC_PAWN_FIRE | GC_PAWN_MECH);
    static char text[8000];
    static GcState back;
    GcParseError perr;
    size_t len = gc_state_write(&g_st, text, sizeof text);
    CHECK(strstr(text, "psion 1 1\n") != NULL && strstr(text, "psion 3 -1\n") != NULL && len < sizeof text);
    CHECK(gc_state_read(&back, text, len, &perr) > 0);
    CHECK_EQ(gc_pawn_find(&back, 1)->psion, GC_PSION_FIRE);
    CHECK_EQ(gc_pawn_find(&back, 3)->psion, GC_PSION_MINOR);
    g_st.death_count = 0;
    gc_burn(&g_st);
    CHECK_EQ(gc_pawn_find(&g_st, 2)->health, 3);
    CHECK(gc_pawn_find(&g_st, 2)->flags & GC_PAWN_FIRE);
    CHECK(gc_pawn_find(&g_st, 3) == NULL);
    CHECK_EQ(g_st.deaths[0].psion, 0); /* nor its fire */
    CHECK_EQ(gc_pawn_find(&g_st, 4)->health, 2);
    GcDamage kill = row(0, 0, 3, 4);
    g_st.death_count = 0;
    gc_apply_effect(&g_st, &kill, 1);
    CHECK_EQ(g_st.death_count, 1);
    CHECK_EQ(g_st.deaths[0].psion, 1);
    put(5, 1, 0, 3, 6, GC_PAWN_FIRE);
    GcDamage two[2] = { row(5, 1, 2, 4), row(1, 0, 3, 4) };
    g_st.death_count = 0;
    gc_apply_effect(&g_st, two, 2); /* the psion dies with it: no bonus (not measured) */
    CHECK_EQ(g_st.death_count, 2);
    CHECK_EQ(g_st.deaths[0].psion + g_st.deaths[1].psion, 0);
}

/* PN4: no psion's bonus for a Minor unit (lab 2026-12-23: a Spiderling and a blob
   beside a live Blast Psion; corpus: 53 missions better) */
TEST(no_bonus_for_minor_units)
{
    board(5, 2);
    put(1, 4, 1, 2, 6, GC_PAWN_LEADER_EXPLODE | GC_PAWN_LEADER_HEALTH);
    put(2, 0, 0, 1, 6, 0);
    gc_pawn_find(&g_st, 2)->psion = GC_PSION_MINOR;
    put(3, 1, 0, 3, 1, GC_PAWN_MECH);
    put(4, 0, 1, 1, 6, 0);
    gc_pawn_find(&g_st, 4)->psion = GC_PSION_MINOR;
    gc_pawn_find(&g_st, 4)->max_health = 1;
    CHECK_EQ(gc_health_cap(&g_st, gc_pawn_find(&g_st, 4)), 1);
    GcDamage kill = row(0, 0, 1, 4);
    gc_apply_effect(&g_st, &kill, 1);
    CHECK_EQ(gc_pawn_find(&g_st, 3)->health, 3); /* no explosion */
    CHECK_EQ(gc_pawn_find(&g_st, 4)->health, 1);
    GcDamage psion = row(4, 1, 2, 4);
    gc_apply_effect(&g_st, &psion, 1);
    CHECK_EQ(gc_pawn_find(&g_st, 4)->health, 1); /* it had no +1 to lose */
}

TEST(leap_onto_a_freeze_mine) /* I3c (logs 1259, 1335) */
{
    board(3, 1);
    g_st.item_kind = GC_ITEM_FREEZE;
    tile(2, 0)->flags |= GC_TILE_ITEM;
    put(1, 0, 0, 3, 1, GC_PAWN_MECH);
    GcDamage r[2] = { row(-1, -1, 0, 4), row(2, 0, 1, 4) };
    r[0].moves = 1;
    r[0].from = (GcPoint){ 0, 0 };
    r[0].to = (GcPoint){ 2, 0 };
    gc_apply_effect(&g_st, r, 2);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->health, 2); /* the leap's own damage first */
    CHECK(gc_pawn_find(&g_st, 1)->flags & GC_PAWN_FROZEN);
    CHECK_EQ(tile(2, 0)->flags & (GC_TILE_ITEM | GC_TILE_FROZEN), GC_TILE_FROZEN);
}

TEST(armor_does_not_save_a_shield) /* S10 (9 of 9, ice 3 of 3) */
{
    board(5, 1);
    put(1, 0, 0, 3, 1, GC_PAWN_MECH | GC_PAWN_ARMOR | GC_PAWN_SHIELD);
    put(2, 1, 0, 3, 6, GC_PAWN_ARMOR | GC_PAWN_FROZEN);
    put(3, 2, 0, 3, 6, GC_PAWN_SHIELD);
    put(4, 3, 0, 2, 6, GC_PAWN_LEADER_ARMOR | GC_PAWN_FLYING);
    put(5, 4, 0, 3, 1, GC_PAWN_MECH | GC_PAWN_ARMOR);
    for (int i = 0; i < 5; i++) {
        GcDamage r = row(i, 0, i == 3 ? 0 : 1, 4);
        gc_apply_effect(&g_st, &r, 1);
        if (i != 3) {
            CHECK_EQ(gc_pawn_find(&g_st, i + 1)->health, 3);
            CHECK_EQ(gc_pawn_find(&g_st, i + 1)->flags & (GC_PAWN_SHIELD | GC_PAWN_FROZEN), 0);
        }
    }
    gc_pawn_find(&g_st, 1)->flags |= GC_PAWN_SHIELD; /* the Tyrant's hit (log 1813) */
    gc_tyrant_hit(&g_st);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->flags & GC_PAWN_SHIELD, 0);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->health, 3);
}

TEST(crack_and_fire_clear_the_tile) /* D20b, F6d, P18, D18h (all logs, 2026-12-27) */
{
    board(7, 1);
    g_st.item_kind = GC_ITEM_FREEZE;
    tile(0, 0)->flags = GC_TILE_ITEM | GC_TILE_SMOKE;
    tile(1, 0)->flags = GC_TILE_POD;
    *tile(2, 0) = (GcTile){ .terrain = 5, .health = 2, .flags = GC_TILE_ITEM };
    *tile(3, 0) = (GcTile){ .terrain = 1, .health = 2, .flags = GC_TILE_BUILDING | GC_TILE_ACID };
    tile(4, 0)->flags = GC_TILE_POD;
    tile(5, 0)->flags = GC_TILE_CRACKED | GC_TILE_SMOKE;
    GcDamage r[6];
    for (int i = 0; i < 6; i++) {
        r[i] = row(i, 0, 0, 4);
        if (i < 3)
            r[i].crack = 1;
        else if (i < 5)
            r[i].fire = 1;
        else
            r[i].terrain = 3;
    }
    gc_apply_effect(&g_st, r, 6);
    CHECK_EQ(tile(0, 0)->flags, GC_TILE_SMOKE | GC_TILE_CRACKED);
    CHECK_EQ(tile(1, 0)->flags, GC_TILE_CRACKED);
    CHECK_EQ(tile(2, 0)->flags, 0);
    CHECK_EQ(tile(2, 0)->health, 1);
    CHECK_EQ(tile(3, 0)->flags, GC_TILE_BUILDING | GC_TILE_FIRE);
    CHECK_EQ(tile(4, 0)->flags, GC_TILE_FIRE);
    CHECK_EQ(tile(5, 0)->terrain, 3);
    CHECK_EQ(tile(5, 0)->flags, GC_TILE_SMOKE);
}

TEST(no_move_onto_a_standing_building) /* M2c: the goo leader, 16 of 16 */
{
    for (int hp = 2; hp >= 1; hp--) { /* 2 damage: a shield saves it, then not */
        board(3, 1);
        put(1, 0, 0, 1, 6, GC_PAWN_MASSIVE);
        *tile(1, 0) = (GcTile){ .terrain = 1, .health = 2, .flags = (uint16_t)(GC_TILE_BUILDING | (hp == 2 ? GC_TILE_SHIELD : 0)) };
        GcDamage r[2] = { row(1, 0, 4, 4), row(-1, -1, 0, 4) };
        r[1].moves = 1;
        r[1].from = (GcPoint){ 0, 0 };
        r[1].to = (GcPoint){ 1, 0 };
        gc_apply_effect(&g_st, r, 2);
        CHECK_EQ(gc_pawn_find(&g_st, 1)->pos.x, hp == 2 ? 0 : 1);
    }
}

TEST(blocked_spawn_breaks_a_shield) /* T10b: the tile's acid comes to the unit (2 of 2) */
{
    board(2, 1);
    put(1, 0, 0, 3, 1, GC_PAWN_MECH | GC_PAWN_SHIELD);
    tile(0, 0)->flags = GC_TILE_SPAWNING | GC_TILE_ACID;
    gc_block_spawns(&g_st);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->health, 3);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->flags, GC_PAWN_MECH | GC_PAWN_ACID);
    CHECK_EQ(tile(0, 0)->flags, GC_TILE_SPAWNING);
}

TEST(acid_flyer_wreck_in_water) /* A2e (log 1701) */
{
    board(1, 1);
    tile(0, 0)->terrain = 3;
    put(1, 0, 0, 1, 1, GC_PAWN_MECH | GC_PAWN_FLYING | GC_PAWN_ACID);
    GcDamage r = row(0, 0, 3, 4);
    gc_apply_effect(&g_st, &r, 1);
    CHECK(gc_pawn_find(&g_st, 1)->flags & GC_PAWN_DEAD);
    CHECK_EQ(tile(0, 0)->flags, GC_TILE_ACID);
}

TEST(armor_psion_killed_by_the_same_effect) /* P3b (logs 1228, 1274) */
{
    board(3, 1);
    put(1, 0, 0, 2, 6, GC_PAWN_LEADER_ARMOR | GC_PAWN_FLYING);
    put(2, 1, 0, 4, 6, 0);
    GcDamage r[2] = { row(0, 0, 3, 4), row(1, 0, 2, 4) };
    gc_apply_effect(&g_st, r, 2);
    CHECK(gc_pawn_find(&g_st, 1) == NULL);
    CHECK_EQ(gc_pawn_find(&g_st, 2)->health, 3);
    gc_apply_effect(&g_st, &r[1], 1); /* the next effect: no armor */
    CHECK_EQ(gc_pawn_find(&g_st, 2)->health, 1);
}

TEST(acid_kill_on_ice) /* A4 (logs 1255, 1283) */
{
    for (int hp = 1; hp <= 2; hp++) {
        board(1, 1);
        tile(0, 0)->terrain = 5;
        tile(0, 0)->health = (int8_t)hp;
        put(1, 0, 0, 1, 6, GC_PAWN_FLYING);
        GcDamage r = row(0, 0, 2, 4);
        r.acid = 1;
        gc_apply_effect(&g_st, &r, 1);
        CHECK(gc_pawn_find(&g_st, 1) == NULL);
        CHECK_EQ(tile(0, 0)->terrain, hp == 2 ? 5 : 3);
        CHECK_EQ(tile(0, 0)->flags & GC_TILE_ACID, GC_TILE_ACID);
    }
}

TEST(unpushable_pawn) /* D11 */
{
    board(3, 1);
    put(1, 0, 0, 3, 1, GC_PAWN_UNPUSHABLE);
    put(2, 1, 0, 3, 6, 0);
    GcDamage r = row(0, 0, 0, 1);
    CHECK_EQ(gc_apply_effect(&g_st, &r, 1), GC_FX_OK);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->pos.x, 0);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->health, 3); /* no bump */
    CHECK_EQ(gc_pawn_find(&g_st, 2)->health, 3);
}

TEST(blast_psion_explosion) /* P2 */
{
    board(4, 2);
    put(1, 3, 1, 2, 6, GC_PAWN_LEADER_EXPLODE | GC_PAWN_FLYING);
    put(2, 1, 0, 2, 6, 0);
    tile(3, 0)->terrain = 4; /* mountain next to where the dead pawn ends */
    tile(3, 0)->health = 2;
    tile(1, 1)->terrain = 7; /* sand next to where it started */
    GcDamage r = row(1, 0, 2, 1); /* kill and push right: ends on (2, 0) */
    CHECK_EQ(gc_apply_effect(&g_st, &r, 1), GC_FX_OK);
    CHECK(gc_pawn_find(&g_st, 2) == NULL);
    CHECK_EQ(tile(3, 0)->health, 1);  /* adjacent to (2, 0) */
    CHECK_EQ(tile(1, 1)->terrain, 7); /* not adjacent to (2, 0) */
    CHECK_EQ(gc_pawn_find(&g_st, 1)->health, 2);
}

TEST(armor_psion_reduces_weapon_damage_not_bumps) /* P3 */
{
    board(3, 2);
    put(1, 0, 1, 2, 6, GC_PAWN_LEADER_ARMOR | GC_PAWN_FLYING);
    put(2, 1, 0, 2, 6, 0);
    put(3, 2, 0, 1, 6, 0);
    GcDamage r = row(1, 0, 1, 1); /* 1 damage, push right into pawn 3 */
    CHECK_EQ(gc_apply_effect(&g_st, &r, 1), GC_FX_OK);
    CHECK_EQ(gc_pawn_find(&g_st, 2)->health, 1); /* 0 from the shot, 1 from the bump */
    CHECK(gc_pawn_find(&g_st, 3) == NULL);        /* the bump is not reduced */
    put(4, 0, 0, 3, 1, GC_PAWN_MECH);             /* other team: full damage */
    r = row(0, 0, 1, 4);
    CHECK_EQ(gc_apply_effect(&g_st, &r, 1), GC_FX_OK);
    CHECK_EQ(gc_pawn_find(&g_st, 4)->health, 2);
    r = row(0, 1, 1, 4); /* a hit on the psion itself: not seen */
    CHECK_EQ(gc_apply_effect(&g_st, &r, 1), GC_FX_UNVERIFIED);
    r = row(1, 0, 2, 4); /* 2 damage with armor: not seen */
    CHECK_EQ(gc_apply_effect(&g_st, &r, 1), GC_FX_UNVERIFIED);
}

TEST(own_armor_reduces_weapon_damage_not_bumps) /* P4 */
{
    board(3, 2);
    put(0, 1, 0, 5, 1, GC_PAWN_MECH | GC_PAWN_ARMOR);
    put(1, 2, 0, 2, 6, 0);
    GcDamage r = row(1, 0, 1, 1); /* 1 damage, push right into pawn 1 */
    CHECK_EQ(gc_apply_effect(&g_st, &r, 1), GC_FX_OK);
    CHECK_EQ(gc_pawn_find(&g_st, 0)->health, 4); /* 0 from the shot, 1 from the bump */
    CHECK_EQ(gc_pawn_find(&g_st, 1)->health, 1);
    r = row(1, 0, 3, 4);
    CHECK_EQ(gc_apply_effect(&g_st, &r, 1), GC_FX_OK);
    CHECK_EQ(gc_pawn_find(&g_st, 0)->health, 2);
}

TEST(ice_takes_a_mountains_hit) /* D5c, VM lab 2026-12-26 */
{
    for (int bump = 0; bump < 2; bump++) {
        board(3, 1);
        tile(1, 0)->terrain = 4;
        tile(1, 0)->health = 2;
        tile(1, 0)->flags = GC_TILE_FROZEN;
        put(1, 2, 0, 9, 6, 0);
        GcDamage r = bump ? row(2, 0, 2, 3) : row(1, 0, 2, 4);
        for (int k = 0; k < 2; k++) { /* the ice first, then the rock */
            CHECK_EQ(gc_apply_effect(&g_st, &r, 1), GC_FX_OK);
            CHECK_EQ(tile(1, 0)->flags & GC_TILE_FROZEN, 0);
            CHECK_EQ(tile(1, 0)->health, 2 - k);
        }
        CHECK_EQ(gc_pawn_find(&g_st, 1)->health, bump ? 3 : 9);
    }
}

TEST(frozen_pawn_thaws_instead_of_damage) /* S1 */
{
    board(3, 1);
    put(1, 1, 0, 3, 6, GC_PAWN_FROZEN);
    put(2, 0, 0, 3, 6, 0);
    tile(1, 0)->flags = GC_TILE_FROZEN;
    GcDamage r = row(1, 0, 1, 3); /* 1 damage, push left into pawn 2 */
    CHECK_EQ(gc_apply_effect(&g_st, &r, 1), GC_FX_OK);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->health, 2); /* the hit thawed it; the bump did 1 */
    CHECK_EQ(gc_pawn_find(&g_st, 1)->flags & GC_PAWN_FROZEN, 0);
    CHECK_EQ(tile(1, 0)->flags & GC_TILE_FROZEN, 0);
    CHECK_EQ(gc_pawn_find(&g_st, 2)->health, 2);
    gc_pawn_find(&g_st, 2)->flags = GC_PAWN_FROZEN; /* a bump into a frozen pawn thaws it */
    r = row(1, 0, 0, 3);
    CHECK_EQ(gc_apply_effect(&g_st, &r, 1), GC_FX_OK);
    CHECK_EQ(gc_pawn_find(&g_st, 2)->health, 2);
    CHECK_EQ(gc_pawn_find(&g_st, 2)->flags & GC_PAWN_FROZEN, 0);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->health, 1);
}

TEST(destroyed_mech_stays) /* D12 */
{
    board(2, 1);
    put(1, 0, 0, 2, 1, GC_PAWN_MECH);
    GcDamage r = row(0, 0, 2, 4);
    CHECK_EQ(gc_apply_effect(&g_st, &r, 1), GC_FX_OK);
    GcPawn *m = gc_pawn_find(&g_st, 1);
    CHECK(m != NULL);
    if (m) {
        CHECK_EQ(m->health, 0);
        CHECK_EQ(m->flags, GC_PAWN_MECH | GC_PAWN_DEAD);
    }
}

TEST(ice_cracks_then_becomes_water) /* D13 */
{
    board(1, 1);
    tile(0, 0)->terrain = 5;
    tile(0, 0)->health = 2;
    GcDamage r = row(0, 0, 2, 4);
    CHECK_EQ(gc_apply_effect(&g_st, &r, 1), 0);
    CHECK_EQ(tile(0, 0)->terrain, 5);
    CHECK_EQ(tile(0, 0)->health, 1);
    r = row(0, 0, 1, 4);
    CHECK_EQ(gc_apply_effect(&g_st, &r, 1), 0);
    CHECK_EQ(tile(0, 0)->terrain, 3);
    CHECK_EQ(tile(0, 0)->health, 0);
    /* S1: a hit that thaws a frozen pawn does not crack the ice under it */
    board(1, 1);
    tile(0, 0)->terrain = 5;
    tile(0, 0)->health = 2;
    put(0, 0, 0, 1, 6, GC_PAWN_FROZEN);
    CHECK_EQ(gc_apply_effect(&g_st, &r, 1), 0);
    CHECK_EQ(tile(0, 0)->health, 2);
    CHECK_EQ(g_st.pawns[0].flags, 0);
    CHECK_EQ(g_st.pawns[0].health, 1);
    /* ice health not read (logs before v10): the result is not known */
    board(1, 1);
    tile(0, 0)->terrain = 5;
    CHECK_EQ(gc_apply_effect(&g_st, &r, 1), GC_FX_UNVERIFIED);
    CHECK_EQ(tile(0, 0)->terrain, 5);
}

TEST(fire_rows) /* F3, F2 (run 17 test cases) */
{
    board(4, 1);
    tile(1, 0)->terrain = 6; /* forest */
    tile(2, 0)->terrain = 3; /* water */
    put(1, 3, 0, 3, 6, GC_PAWN_FROZEN);
    tile(3, 0)->flags = GC_TILE_FROZEN;
    GcDamage r[4] = { row(0, 0, 0, 4), row(1, 0, 0, 4), row(2, 0, 0, 4), row(3, 0, 0, 4) };
    for (int i = 0; i < 4; i++)
        r[i].fire = 1;
    CHECK_EQ(gc_apply_effect(&g_st, r, 4), 0);
    CHECK_EQ(tile(0, 0)->flags, GC_TILE_FIRE);
    CHECK_EQ(tile(1, 0)->terrain, 0); /* burning forest becomes road */
    CHECK_EQ(tile(1, 0)->flags, GC_TILE_FIRE);
    CHECK_EQ(tile(2, 0)->flags, 0); /* water does not burn */
    CHECK_EQ(tile(3, 0)->flags, GC_TILE_FIRE);
    CHECK_EQ(g_st.pawns[0].flags, GC_PAWN_FIRE); /* thawed and burning */
    CHECK_EQ(g_st.pawns[0].health, 3);
}

TEST(fire_from_pushes_and_burning_forest) /* F1, F2 */
{
    board(4, 2);
    tile(1, 0)->flags = GC_TILE_FIRE;
    put(1, 0, 0, 3, 6, 0);
    GcDamage r = row(0, 0, 0, 1); /* push right onto the fire */
    CHECK_EQ(gc_apply_effect(&g_st, &r, 1), 0);
    CHECK_EQ(g_st.pawns[0].flags, GC_PAWN_FIRE);
    /* a damaged forest burns: the pawn that stays burns, a pushed one does not */
    board(4, 2);
    tile(0, 1)->terrain = 6;
    tile(2, 1)->terrain = 6;
    put(1, 0, 1, 3, 6, GC_PAWN_FLYING);
    put(2, 2, 1, 3, 6, 0);
    GcDamage rows[2] = { row(0, 1, 1, 4), row(2, 1, 1, 1) };
    CHECK_EQ(gc_apply_effect(&g_st, rows, 2), 0);
    CHECK_EQ(g_st.pawns[0].flags, GC_PAWN_FLYING | GC_PAWN_FIRE);
    CHECK_EQ(g_st.pawns[1].pos.x, 3);
    CHECK_EQ(g_st.pawns[1].flags, 0);
    CHECK_EQ(tile(2, 1)->flags, GC_TILE_FIRE);
}

TEST(smoke_acid_freeze_rows) /* Z1, A3, Z2 */
{
    board(5, 1);
    put(1, 2, 0, 2, 6, GC_PAWN_FLYING);
    put(2, 3, 0, 3, 6, 0);
    GcDamage r[5] = { row(0, 0, 0, 4), row(1, 0, 0, 4), row(2, 0, 0, 4), row(3, 0, 0, 4), row(4, 0, 0, 4) };
    r[0].smoke = 1;
    r[1].acid = 1;
    r[2].acid = 1;   /* on the flyer: the pawn, not the tile */
    r[3].frozen = 1; /* on a ground pawn: pawn and tile */
    r[4].frozen = 1; /* empty road: nothing */
    CHECK_EQ(gc_apply_effect(&g_st, r, 5), 0);
    CHECK_EQ(tile(0, 0)->flags, GC_TILE_SMOKE);
    CHECK_EQ(tile(1, 0)->flags, GC_TILE_ACID);
    CHECK_EQ(tile(2, 0)->flags, 0);
    CHECK_EQ(g_st.pawns[0].flags, GC_PAWN_FLYING | GC_PAWN_ACID);
    CHECK_EQ(g_st.pawns[1].flags, GC_PAWN_FROZEN);
    CHECK_EQ(tile(3, 0)->flags, GC_TILE_FROZEN);
    CHECK_EQ(tile(4, 0)->flags, 0);
    /* run 18: water freezes to ice, acid on water, smoke on forest, fire ends smoke */
    board(4, 1);
    tile(0, 0)->terrain = 3;
    tile(1, 0)->terrain = 3;
    tile(2, 0)->terrain = 6;
    tile(3, 0)->flags = GC_TILE_SMOKE;
    GcDamage w[4] = { row(0, 0, 0, 4), row(1, 0, 0, 4), row(2, 0, 0, 4), row(3, 0, 0, 4) };
    w[0].frozen = 1;
    w[1].acid = 1;
    w[2].smoke = 1;
    w[3].fire = 1;
    CHECK_EQ(gc_apply_effect(&g_st, w, 4), 0);
    CHECK_EQ(tile(0, 0)->terrain, 5);
    CHECK_EQ(tile(0, 0)->health, 2);
    CHECK_EQ(tile(1, 0)->terrain, 3);
    CHECK_EQ(tile(1, 0)->flags, GC_TILE_ACID);
    CHECK_EQ(tile(2, 0)->terrain, 6);
    CHECK_EQ(tile(2, 0)->flags, GC_TILE_SMOKE);
    CHECK_EQ(tile(3, 0)->flags, GC_TILE_FIRE);
}

TEST(frozen_building_thaws) /* D6b: log 0601 run 006, Mission_FreezeBldg */
{
    board(1, 1);
    tile(0, 0)->terrain = 1;
    tile(0, 0)->health = 2;
    tile(0, 0)->flags = GC_TILE_BUILDING | GC_TILE_FROZEN;
    int16_t power = g_st.power;
    GcDamage r = row(0, 0, 1, 4);
    gc_apply_effect(&g_st, &r, 1);
    CHECK_EQ(tile(0, 0)->flags, GC_TILE_BUILDING);
    CHECK_EQ(tile(0, 0)->health, 2);
    CHECK_EQ(g_st.power, power);
}

TEST(grid_defense_resists_ice_and_wrecks_freeze) /* G2, Z12 */
{
    board(3, 1);
    tile(0, 0)->terrain = 1;
    tile(0, 0)->health = 1;
    tile(0, 0)->flags = GC_TILE_BUILDING;
    GcDamage r = row(0, 0, 0, 4);
    r.frozen = 1;
    gc_rng_seed(&g_st.rng, 5);
    g_st.grid_defense = 100;
    gc_mission_effect(&g_st, &r, 1); /* a snow storm */
    CHECK_EQ(tile(0, 0)->flags & GC_TILE_FROZEN, 0);
    CHECK_EQ(tile(0, 0)->health, 1);
    gc_apply_effect(&g_st, &r, 1); /* a weapon: always (lab probe ice_buildings) */
    CHECK(tile(0, 0)->flags & GC_TILE_FROZEN);
    tile(0, 0)->flags = GC_TILE_BUILDING;
    g_st.grid_defense = 0;
    gc_apply_effect(&g_st, &r, 1);
    CHECK(tile(0, 0)->flags & GC_TILE_FROZEN);
    put(1, 1, 0, 0, 1, GC_PAWN_MECH | GC_PAWN_DEAD);
    r.x = 1;
    gc_apply_effect(&g_st, &r, 1);
    CHECK(gc_pawn_find(&g_st, 1)->flags & GC_PAWN_FROZEN);
    CHECK(tile(1, 0)->flags & GC_TILE_FROZEN);
    tile(2, 0)->terrain = 1; /* a destroyed structure */
    tile(2, 0)->health = 0;
    tile(2, 0)->flags = GC_TILE_BUILDING;
    r.x = 2;
    gc_apply_effect(&g_st, &r, 1);
    CHECK(tile(2, 0)->flags & GC_TILE_FROZEN);
}

TEST(healing_row_revives_a_wreck) /* H4 (lab 2026-12-23) */
{
    board(2, 1);
    GcPawn *m = put(1, 0, 0, 3, 1, GC_PAWN_MECH | GC_PAWN_FLYING | GC_PAWN_ACID);
    m->max_health = 4;
    GcDamage r = row(0, 0, 1000, 4);
    gc_apply_effect(&g_st, &r, 1);
    m = gc_pawn_find(&g_st, 1);
    CHECK(m && (m->flags & GC_PAWN_DEAD) && !(m->flags & GC_PAWN_FLYING));
    static char text[8192];
    static GcState back;
    GcParseError err;
    size_t n = gc_state_write(&g_st, text, sizeof text);
    CHECK(n > 0 && n < sizeof text);
    CHECK_EQ(gc_state_read(&back, text, n, &err), n);
    CHECK_EQ(gc_pawn_find(&back, 1)->wreck_flies, 1);
    r.damage = -1;
    tile(0, 0)->flags |= GC_TILE_FIRE;
    gc_apply_effect(&g_st, &r, 1);
    CHECK_EQ(m->health, 1);
    CHECK_EQ(m->flags & (GC_PAWN_DEAD | GC_PAWN_FLYING | GC_PAWN_FIRE | GC_PAWN_ACID), GC_PAWN_FLYING | GC_PAWN_FIRE);
    r.damage = 1000;
    gc_apply_effect(&g_st, &r, 1);
    r.damage = -10;
    gc_apply_effect(&g_st, &r, 1);
    CHECK_EQ(m->health, 4);
}

TEST(ice_breaks_under_a_unit) /* D13b */
{
    static const unsigned F[3] = { 0, GC_PAWN_MECH | GC_PAWN_MASSIVE, GC_PAWN_FLYING };
    for (int k = 0; k < 3; k++) {
        board(2, 1);
        tile(0, 0)->terrain = 5;
        tile(0, 0)->health = 1;
        put(1, 0, 0, 3, k == 1 ? 1 : 6, F[k]);
        GcDamage r = row(0, 0, 1, 4);
        gc_apply_effect(&g_st, &r, 1);
        const GcPawn *p = gc_pawn_find(&g_st, 1);
        CHECK_EQ(tile(0, 0)->terrain, 3);
        CHECK_EQ(p != NULL && p->health > 0, k != 0);
    }
}

TEST(burning_dead_unit_lights_a_forest) /* F8b, M12b */
{
    for (int k = 0; k < 2; k++) {
        board(2, 1);
        tile(1, 0)->terrain = 6;
        put(1, 0, 0, 1, 6, k ? GC_PAWN_FIRE : 0);
        tile(0, 0)->flags = k ? GC_TILE_FIRE : 0;
        GcDamage r = row(0, 0, 2, 1);
        gc_apply_effect(&g_st, &r, 1);
        CHECK_EQ(tile(1, 0)->terrain, k ? 0 : 6);
        CHECK_EQ(tile(1, 0)->flags & GC_TILE_FIRE, k ? GC_TILE_FIRE : 0);
    }
    board(2, 1); /* a wreck in a chasm does not block a push */
    tile(1, 0)->terrain = 9;
    put(1, 0, 0, 3, 6, 0);
    put(2, 1, 0, 0, 1, GC_PAWN_MECH | GC_PAWN_DEAD);
    GcDamage r = row(0, 0, 0, 1);
    gc_apply_effect(&g_st, &r, 1);
    CHECK(gc_pawn_find(&g_st, 1) == NULL || gc_pawn_find(&g_st, 1)->health <= 0);
}

TEST(new_chasm_keeps_smoke_only) /* D18f */
{
    board(1, 1);
    tile(0, 0)->flags = GC_TILE_ACID | GC_TILE_CRACKED | GC_TILE_SMOKE;
    GcDamage r = row(0, 0, 0, 4);
    r.terrain = 9;
    gc_apply_effect(&g_st, &r, 1);
    CHECK_EQ(tile(0, 0)->terrain, 9);
    CHECK_EQ(tile(0, 0)->flags, GC_TILE_SMOKE);
}

TEST(pushed_off_the_new_chasm) /* D17b, A3d */
{
    for (int k = 0; k < 3; k++) { /* pushed, blocked by the edge, no push */
        board(2, 1);
        tile(0, 0)->flags = GC_TILE_CRACKED;
        put(1, 0, 0, 3, 6, 0);
        GcDamage r = row(0, 0, 1, k == 0 ? 1 : k == 1 ? 3 : 4);
        gc_apply_effect(&g_st, &r, 1);
        const GcPawn *p = gc_pawn_find(&g_st, 1);
        CHECK_EQ(tile(0, 0)->terrain, 9);
        CHECK_EQ(p && p->health > 0, k == 0);
    }
    for (int k = 0; k < 2; k++) { /* acid on a unit in or over water */
        board(1, 1);
        tile(0, 0)->terrain = 3;
        put(1, 0, 0, 3, 6, k ? GC_PAWN_FLYING : GC_PAWN_MASSIVE);
        GcDamage r = row(0, 0, 0, 4);
        r.acid = 1;
        gc_apply_effect(&g_st, &r, 1);
        CHECK(gc_pawn_find(&g_st, 1)->flags & GC_PAWN_ACID);
        CHECK_EQ(tile(0, 0)->flags & GC_TILE_ACID, k ? 0 : GC_TILE_ACID);
    }
}

TEST(leaves_its_new_chasm_by_a_charge) /* D17c: Brute_KickBack from cracked ground, log 1495 */
{
    for (int k = 0; k < 2; k++) { /* it charges away; it stays */
        board(3, 1);
        tile(1, 0)->flags = GC_TILE_CRACKED;
        put(1, 1, 0, 3, 1, GC_PAWN_MECH);
        GcDamage r[2] = { row(1, 0, 1, 4), row(-1, -1, 0, 4) };
        r[1].moves = 1;
        r[1].from = (GcPoint){ 1, 0 };
        r[1].to = (GcPoint){ 2, 0 };
        gc_apply_effect(&g_st, r, k ? 1 : 2);
        const GcPawn *p = gc_pawn_find(&g_st, 1);
        CHECK_EQ(tile(1, 0)->terrain, 9);
        CHECK_EQ(p->health, k ? 0 : 2);
        CHECK_EQ(p->pos.x, k ? 1 : 2);
    }
}

TEST(fire_ends_smoke_everywhere) /* F6 a building (log 1497), M4b a mech that takes the fire (log 1506) */
{
    board(2, 1);
    tile(0, 0)->terrain = 1;
    tile(0, 0)->health = 2;
    tile(0, 0)->flags = GC_TILE_BUILDING | GC_TILE_SMOKE;
    tile(1, 0)->flags = GC_TILE_SMOKE;
    put(1, 1, 0, 2, 1, GC_PAWN_MECH | GC_PAWN_FIRE_ABSORB);
    GcDamage r[2] = { row(0, 0, 0, 4), row(1, 0, 0, 4) };
    r[0].fire = r[1].fire = 1;
    gc_apply_effect(&g_st, r, 2);
    CHECK_EQ(tile(0, 0)->flags, GC_TILE_BUILDING | GC_TILE_FIRE);
    CHECK_EQ(tile(0, 0)->health, 2);
    CHECK_EQ(tile(1, 0)->flags, 0);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->boosted, 1);
}

TEST(a_flyer_burns_on_over_new_water) /* D18g: Mission_Dam, log 1497 */
{
    for (int k = 0; k < 2; k++) { /* a flyer; a mech in the water */
        board(1, 1);
        put(1, 0, 0, 2, 6, GC_PAWN_FIRE | (k ? GC_PAWN_MECH | GC_PAWN_MASSIVE : GC_PAWN_FLYING));
        GcDamage r = row(0, 0, 0, 4);
        r.terrain = 3;
        gc_apply_effect(&g_st, &r, 1);
        CHECK_EQ(tile(0, 0)->terrain, 3);
        CHECK_EQ(gc_pawn_find(&g_st, 1)->flags & GC_PAWN_FIRE, k ? 0 : GC_PAWN_FIRE);
    }
}

TEST(freeze_mine_ends_the_fire) /* Z2b */
{
    board(2, 1);
    g_st.item_kind = GC_ITEM_FREEZE;
    tile(1, 0)->flags = GC_TILE_ITEM;
    put(1, 0, 0, 3, 6, GC_PAWN_FIRE);
    GcDamage r = row(0, 0, 0, 1);
    gc_apply_effect(&g_st, &r, 1);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->flags & (GC_PAWN_FIRE | GC_PAWN_FROZEN), GC_PAWN_FROZEN);
}

TEST(ice_on_a_shield_and_hit_on_a_frozen_wreck) /* S6, Z12b */
{
    board(2, 1);
    put(1, 0, 0, 3, 6, GC_PAWN_SHIELD);
    GcDamage r = row(0, 0, 0, 4);
    r.frozen = 1;
    gc_apply_effect(&g_st, &r, 1);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->flags & (GC_PAWN_SHIELD | GC_PAWN_FROZEN), GC_PAWN_SHIELD);
    CHECK_EQ(tile(0, 0)->flags & GC_TILE_FROZEN, 0);
    put(2, 1, 0, 0, 1, GC_PAWN_MECH | GC_PAWN_DEAD | GC_PAWN_FROZEN);
    tile(1, 0)->flags = GC_TILE_FROZEN;
    r = row(1, 0, 1, 4);
    gc_apply_effect(&g_st, &r, 1);
    CHECK_EQ(gc_pawn_find(&g_st, 2)->flags, GC_PAWN_MECH | GC_PAWN_DEAD);
    CHECK_EQ(tile(1, 0)->flags & GC_TILE_FROZEN, 0);
}

TEST(explosions_go_on) /* P2c, A2d */
{
    board(6, 2);
    put(1, 1, 0, 1, 6, 0); /* killed by the second explosion */
    put(2, 2, 0, 1, 6, 0); /* killed by the first explosion */
    put(3, 3, 0, 1, 6, 0); /* killed by the hit */
    put(4, 0, 0, 2, 6, 0); /* hurt by the last explosion */
    put(5, 5, 1, 2, 6, GC_PAWN_LEADER_EXPLODE | GC_PAWN_FLYING);
    GcDamage r = row(3, 0, 1, 4);
    gc_apply_effect(&g_st, &r, 1);
    CHECK_EQ(g_st.pawn_count, 2);
    CHECK_EQ(gc_pawn_find(&g_st, 4)->health, 1);
    board(4, 1);
    tile(2, 0)->terrain = 7;
    put(1, 2, 0, 1, 6, GC_PAWN_ACID);
    put(5, 0, 0, 2, 6, GC_PAWN_LEADER_EXPLODE | GC_PAWN_FLYING);
    r = row(2, 0, 0, 4);
    r.damage = 1;
    gc_apply_effect(&g_st, &r, 1);
    CHECK_EQ(tile(2, 0)->terrain, 0);
    CHECK(tile(2, 0)->flags & GC_TILE_ACID);
}

TEST(fire_boost_mech_on_a_forest) /* M4c */
{
    for (int hp = 1; hp <= 2; hp++) { /* destroyed by the hit; lives */
        board(1, 1);
        tile(0, 0)->terrain = 6;
        put(1, 0, 0, hp, 1, GC_PAWN_MECH | GC_PAWN_FIRE_ABSORB);
        GcDamage r = row(0, 0, 1, 4);
        gc_apply_effect(&g_st, &r, 1);
        const GcPawn *m = gc_pawn_find(&g_st, 1);
        CHECK_EQ(tile(0, 0)->terrain, 0);
        CHECK_EQ(tile(0, 0)->flags & GC_TILE_FIRE, 0);
        CHECK_EQ(m->flags & GC_PAWN_FIRE, 0);
        CHECK_EQ(m->boosted, 1);
    }
}

TEST(fire_against_ice_acid_and_mines) /* F6b, A5b, I2c, B1c */
{
    board(3, 1);
    tile(0, 0)->terrain = tile(1, 0)->terrain = 1;
    tile(0, 0)->health = tile(1, 0)->health = 2;
    tile(0, 0)->flags = GC_TILE_BUILDING | GC_TILE_FROZEN;
    tile(1, 0)->flags = GC_TILE_BUILDING | GC_TILE_FIRE;
    tile(2, 0)->flags = GC_TILE_ITEM;
    g_st.item_kind = GC_ITEM_FREEZE;
    GcDamage r[3] = { row(0, 0, 0, 4), row(1, 0, 0, 4), row(2, 0, 0, 4) };
    r[0].fire = r[2].fire = r[1].acid = 1;
    gc_apply_effect(&g_st, r, 3);
    CHECK_EQ(tile(0, 0)->flags, GC_TILE_BUILDING | GC_TILE_FIRE);
    CHECK_EQ(tile(1, 0)->flags, GC_TILE_BUILDING | GC_TILE_ACID);
    CHECK_EQ(tile(2, 0)->flags, GC_TILE_FIRE);
    board(1, 1);
    put(1, 0, 0, 3, 6, GC_PAWN_BURROWS | GC_PAWN_FIRE | GC_PAWN_ACID);
    gc_burn(&g_st);
    const GcPawn *b = gc_pawn_find(&g_st, 1);
    CHECK_EQ(b->health, 2);
    CHECK_EQ(b->pos.x, -1);
    CHECK_EQ(b->flags & (GC_PAWN_FIRE | GC_PAWN_ACID), GC_PAWN_ACID);
}

TEST(destroyed_mech_still_jumps) /* M1d */
{
    board(4, 1);
    put(1, 1, 0, 1, 1, GC_PAWN_MECH);
    GcDamage r[2] = { row(1, 0, 1, 4), row(-1, -1, 0, 4) };
    r[1].moves = 1;
    r[1].from = (GcPoint){ 1, 0 };
    r[1].to = (GcPoint){ 3, 0 };
    gc_apply_effect(&g_st, r, 2);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->health, 0);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->pos.x, 3);
}

TEST(killed_unit_is_moved_with_its_acid) /* M1e */
{
    board(4, 1);
    put(1, 1, 0, 1, 6, GC_PAWN_ACID);
    tile(3, 0)->terrain = 3;
    GcDamage r[2] = { row(1, 0, 1, 4), row(-1, -1, 0, 4) };
    r[1].moves = 1;
    r[1].from = (GcPoint){ 1, 0 };
    r[1].to = (GcPoint){ 3, 0 };
    gc_apply_effect(&g_st, r, 2);
    CHECK(!(tile(1, 0)->flags & GC_TILE_ACID));
    CHECK(tile(3, 0)->flags & GC_TILE_ACID);
}

TEST(pushed_wreck_bumps) /* D16b */
{
    board(4, 3);
    for (int y = 0; y < 3; y++)
        put(1 + y, 1, y, 0, 1, GC_PAWN_MECH | GC_PAWN_DEAD);
    put(9, 2, 0, 3, 6, 0);
    tile(2, 1)->terrain = 4;
    tile(2, 1)->health = 2;
    tile(2, 2)->terrain = 1;
    tile(2, 2)->health = 2;
    tile(2, 2)->flags = GC_TILE_BUILDING;
    g_st.power = 5;
    GcDamage r[3] = { row(1, 0, 0, 1), row(1, 1, 0, 1), row(1, 2, 0, 1) };
    gc_apply_effect(&g_st, r, 3);
    CHECK_EQ(gc_pawn_find(&g_st, 9)->health, 2);
    CHECK_EQ(tile(2, 1)->health, 1);
    CHECK_EQ(tile(2, 2)->health, 1);
    CHECK_EQ(g_st.power, 4);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->pos.x, 1);
}

TEST(freeze_building) /* Z8: logs 0124 Mission_SnowStorm, 22 of 28 */
{
    board(1, 1);
    tile(0, 0)->terrain = 1;
    tile(0, 0)->health = 2;
    tile(0, 0)->flags = GC_TILE_BUILDING;
    GcDamage r = row(0, 0, 0, 4);
    r.frozen = 1;
    gc_apply_effect(&g_st, &r, 1);
    CHECK_EQ(tile(0, 0)->flags, GC_TILE_BUILDING | GC_TILE_FROZEN);
    CHECK_EQ(tile(0, 0)->health, 2);
}

TEST(fire_absorb_row) /* M4b: Passive_FireBoost, log 0601 runs 045, 067, 096 */
{
    board(1, 1);
    put(1, 0, 0, 3, 1, GC_PAWN_MECH | GC_PAWN_FIRE_ABSORB);
    GcDamage r[1] = { row(0, 0, 0, 4) };
    r[0].fire = 1;
    gc_apply_effect(&g_st, r, 1);
    CHECK_EQ(tile(0, 0)->flags, 0);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->flags, GC_PAWN_MECH | GC_PAWN_FIRE_ABSORB);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->boosted, 1);
}

TEST(fire_thaws_an_absorber) /* its ice melts, so the bump of the same row hurts (log 0776) */
{
    board(3, 1);
    put(1, 1, 0, 5, 1, GC_PAWN_MECH | GC_PAWN_FIRE_ABSORB | GC_PAWN_FROZEN);
    put(2, 2, 0, 1, 6, 0);
    tile(1, 0)->flags = GC_TILE_FROZEN;
    GcDamage r[1] = { row(1, 0, 0, 1) };
    r[0].fire = 1;
    gc_apply_effect(&g_st, r, 1);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->flags, GC_PAWN_MECH | GC_PAWN_FIRE_ABSORB);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->health, 4);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->pos.x, 1);
    CHECK_EQ(tile(1, 0)->flags, 0);
}

TEST(shield_taken_away) /* S7: lab probe shield_off 2026-12-23 */
{
    board(2, 1);
    for (int k = 0; k < 4; k++) {
        g_st.pawn_count = 0;
        put(1, 0, 0, 4, 6, GC_PAWN_SHIELD);
        gc_pawn_find(&g_st, 1)->max_health = 6;
        GcDamage r[1] = { row(0, 0, k & 1 ? -5 : 0, 4) };
        r[0].shield = k < 2 ? -1 : 2;
        gc_apply_effect(&g_st, r, 1);
        CHECK_EQ(gc_pawn_find(&g_st, 1)->health, k & 1 ? 6 : 4);
        CHECK_EQ(gc_pawn_find(&g_st, 1)->flags, k < 2 ? 0 : GC_PAWN_SHIELD);
    }
}

TEST(fire_on_a_building) /* F6: log 0601, Science_RainingFire */
{
    board(1, 1);
    tile(0, 0)->terrain = 1;
    tile(0, 0)->health = 2;
    tile(0, 0)->flags = GC_TILE_BUILDING;
    GcDamage r[1] = { row(0, 0, 0, 4) };
    r[0].fire = 1;
    gc_apply_effect(&g_st, r, 1);
    CHECK_EQ(tile(0, 0)->flags, GC_TILE_BUILDING | GC_TILE_FIRE);
    CHECK_EQ(tile(0, 0)->health, 2);
    CHECK_EQ(tile(0, 0)->terrain, 1);
}

TEST(acid_puts_fire_out) /* A5: log 0601 runs 103, 104 */
{
    board(1, 1);
    tile(0, 0)->flags = GC_TILE_FIRE;
    GcDamage r[1] = { row(0, 0, 0, 4) };
    r[0].acid = 1;
    gc_apply_effect(&g_st, r, 1);
    CHECK_EQ(tile(0, 0)->flags, GC_TILE_ACID);
}

TEST(acid_on_building_and_rubble) /* A4: log 0601, CentipedeAtk1 */
{
    board(3, 1);
    tile(0, 0)->terrain = 1; /* a standing building */
    tile(0, 0)->health = 2;
    tile(0, 0)->flags = GC_TILE_BUILDING;
    tile(1, 0)->terrain = 2; /* rubble */
    GcDamage r[2] = { row(0, 0, 1, 4), row(1, 0, 0, 4) };
    r[0].acid = 1;
    r[1].acid = 1;
    gc_apply_effect(&g_st, r, 2);
    CHECK(tile(0, 0)->flags & GC_TILE_ACID);
    CHECK(tile(0, 0)->flags & GC_TILE_BUILDING);
    CHECK_EQ(tile(1, 0)->flags, GC_TILE_ACID);
}

TEST(acid_pawn_takes_double_damage_and_leaves_acid) /* A1, A2 */
{
    board(2, 1);
    put(1, 0, 0, 2, 6, GC_PAWN_FLYING | GC_PAWN_ACID);
    GcDamage r = row(0, 0, 1, 4);
    CHECK_EQ(gc_apply_effect(&g_st, &r, 1), 0);
    CHECK_EQ(g_st.pawn_count, 0);
    CHECK_EQ(tile(0, 0)->flags, GC_TILE_ACID);
}

TEST(run19_cases) /* S2, S3, F3, F4, Z1, A2 (run 19 test cases) */
{
    board(6, 1);
    put(1, 0, 0, 2, 6, GC_PAWN_FLYING);
    tile(1, 0)->flags = GC_TILE_ACID;
    tile(2, 0)->flags = GC_TILE_FIRE;
    tile(3, 0)->terrain = 5;
    tile(3, 0)->health = 1;
    tile(4, 0)->terrain = 5;
    tile(4, 0)->health = 2;
    tile(5, 0)->terrain = 3;
    GcDamage r[6] = { row(0, 0, 0, 4), row(1, 0, 0, 4), row(2, 0, 0, 4),
                      row(3, 0, 0, 4), row(4, 0, 0, 4), row(5, 0, 0, 4) };
    r[0].shield = 1;
    r[1].fire = 1;  /* fire ends acid */
    r[2].smoke = 1; /* smoke ends fire */
    r[3].fire = 1;  /* cracked ice melts */
    r[4].fire = 1;  /* intact ice melts */
    r[5].smoke = 1; /* smoke on water */
    CHECK_EQ(gc_apply_effect(&g_st, r, 6), 0);
    CHECK_EQ(g_st.pawns[0].flags, GC_PAWN_FLYING | GC_PAWN_SHIELD);
    CHECK_EQ(tile(1, 0)->flags, GC_TILE_FIRE);
    CHECK_EQ(tile(2, 0)->flags, GC_TILE_SMOKE);
    CHECK_EQ(tile(3, 0)->terrain, 3);
    CHECK_EQ(tile(4, 0)->terrain, 3);
    CHECK_EQ(tile(4, 0)->flags, 0);
    CHECK_EQ(tile(5, 0)->flags, GC_TILE_SMOKE);
    GcDamage hit = row(0, 0, 1, 4); /* the shield takes the hit */
    CHECK_EQ(gc_apply_effect(&g_st, &hit, 1), 0);
    CHECK_EQ(g_st.pawns[0].health, 2);
    CHECK_EQ(g_st.pawns[0].flags, GC_PAWN_FLYING);
    /* an acid pawn that drowns leaves acid on the water */
    board(2, 1);
    tile(1, 0)->terrain = 3;
    put(2, 0, 0, 1, 6, GC_PAWN_ACID);
    GcDamage push = row(0, 0, 0, 1);
    CHECK_EQ(gc_apply_effect(&g_st, &push, 1), 0);
    CHECK_EQ(g_st.pawn_count, 0);
    CHECK_EQ(tile(1, 0)->flags, GC_TILE_ACID);
}

TEST(run20_cases) /* A3, Z2, S4, Z1 (run 20 test cases) */
{
    board(5, 1);
    tile(0, 0)->terrain = 5;
    tile(0, 0)->health = 2;
    tile(1, 0)->terrain = 6;
    tile(2, 0)->terrain = 6;
    put(1, 3, 0, 2, 6, GC_PAWN_SHIELD);
    put(2, 4, 0, 2, 6, GC_PAWN_FLYING);
    GcDamage r[5] = { row(0, 0, 0, 4), row(1, 0, 0, 4), row(2, 0, 0, 4), row(3, 0, 0, 4), row(4, 0, 0, 4) };
    r[0].acid = 1;   /* ice keeps its health, gets acid */
    r[1].acid = 1;   /* forest becomes road with acid */
    r[2].frozen = 1; /* empty forest: no change */
    r[3].fire = 1;   /* the shield blocks the fire; the tile burns */
    r[4].smoke = 1;  /* smoke under a flyer */
    CHECK_EQ(gc_apply_effect(&g_st, r, 5), 0);
    CHECK_EQ(tile(0, 0)->terrain, 5);
    CHECK_EQ(tile(0, 0)->health, 2);
    CHECK_EQ(tile(0, 0)->flags, GC_TILE_ACID);
    CHECK_EQ(tile(1, 0)->terrain, 0);
    CHECK_EQ(tile(1, 0)->flags, GC_TILE_ACID);
    CHECK_EQ(tile(2, 0)->terrain, 6);
    CHECK_EQ(tile(2, 0)->flags, 0);
    CHECK_EQ(g_st.pawns[0].flags, GC_PAWN_SHIELD);
    CHECK_EQ(tile(3, 0)->flags, GC_TILE_FIRE);
    CHECK_EQ(tile(4, 0)->flags, GC_TILE_SMOKE);
}

TEST(run21_cases) /* S2, Z2, Z3, Z4, A4 (run 21) */
{
    board(4, 2);
    tile(0, 0)->terrain = 6;
    put(1, 0, 0, 6, 6, GC_PAWN_SHIELD);   /* shield on forest: the hit does not reach the tile */
    tile(1, 0)->flags = GC_TILE_FIRE;
    put(2, 1, 0, 3, 6, GC_PAWN_FIRE);     /* freezing a burning pawn ends the fire */
    tile(2, 0)->terrain = 3;
    put(3, 2, 0, 2, 6, GC_PAWN_FLYING);   /* freezing a flyer over water makes ice */
    GcDamage r[3] = { row(0, 0, 1, 4), row(1, 0, 0, 4), row(2, 0, 0, 4) };
    r[1].frozen = 1;
    r[2].frozen = 1;
    CHECK_EQ(gc_apply_effect(&g_st, r, 3), 0);
    CHECK_EQ(tile(0, 0)->terrain, 6);
    CHECK_EQ(g_st.pawns[0].flags, 0);
    CHECK_EQ(g_st.pawns[0].health, 6);
    CHECK_EQ(g_st.pawns[1].flags, GC_PAWN_FROZEN);
    CHECK_EQ(tile(1, 0)->flags, GC_TILE_FROZEN);
    CHECK_EQ(tile(2, 0)->terrain, 5);
    CHECK_EQ(tile(2, 0)->health, 2);
    CHECK_EQ(tile(2, 0)->flags, GC_TILE_FROZEN);
    /* the frozen flyer is pushed onto acid: it takes the acid, the frozen flag moves */
    tile(3, 0)->flags = GC_TILE_ACID;
    GcDamage push = row(2, 0, 0, 1);
    CHECK_EQ(gc_apply_effect(&g_st, &push, 1), 0);
    CHECK_EQ(g_st.pawns[2].flags, GC_PAWN_FLYING | GC_PAWN_FROZEN | GC_PAWN_ACID);
    CHECK_EQ(tile(2, 0)->flags, 0);
    CHECK_EQ(tile(3, 0)->flags, GC_TILE_FROZEN);
}

TEST(run22_cases) /* F3 on sand, Z1 on sand, A4 not on water (run 22) */
{
    board(4, 1);
    tile(0, 0)->terrain = 7;
    tile(1, 0)->terrain = 7;
    put(1, 1, 0, 3, 6, 0);
    tile(3, 0)->terrain = 3;
    tile(3, 0)->flags = GC_TILE_ACID;
    put(2, 2, 0, 2, 6, GC_PAWN_FLYING | GC_PAWN_ACID);
    GcDamage r[3] = { row(0, 0, 0, 4), row(1, 0, 0, 4), row(2, 0, 0, 1) };
    r[0].fire = 1;
    r[1].smoke = 1;
    CHECK_EQ(gc_apply_effect(&g_st, r, 3), 0);
    CHECK_EQ(tile(0, 0)->terrain, 0);
    CHECK_EQ(tile(0, 0)->flags, GC_TILE_FIRE);
    CHECK_EQ(tile(1, 0)->terrain, 7);
    CHECK_EQ(tile(1, 0)->flags, GC_TILE_SMOKE);
    CHECK_EQ(g_st.pawns[1].pos.x, 3);
    CHECK_EQ(tile(3, 0)->flags, GC_TILE_ACID);
    /* run 23: a burning ground pawn pushed onto acid ice does not take the acid */
    board(2, 1);
    tile(1, 0)->terrain = 5;
    tile(1, 0)->health = 2;
    tile(1, 0)->flags = GC_TILE_ACID;
    put(3, 0, 0, 4, 6, GC_PAWN_FIRE);
    GcDamage push = row(0, 0, 0, 1);
    CHECK_EQ(gc_apply_effect(&g_st, &push, 1), 0);
    CHECK_EQ(g_st.pawns[0].flags, GC_PAWN_FIRE);
    CHECK_EQ(tile(1, 0)->flags, GC_TILE_ACID);
}

TEST(run24_cases) /* Z1, Z3, Z5, F3 on rubble, P2 own tile (run 24) */
{
    board(5, 1);
    tile(0, 0)->terrain = 2;
    tile(1, 0)->terrain = 5;
    tile(1, 0)->health = 1;
    put(1, 1, 0, 2, 6, 0);
    tile(2, 0)->terrain = 9;
    put(2, 2, 0, 2, 6, GC_PAWN_FLYING);
    GcDamage r[4] = { row(0, 0, 0, 4), row(1, 0, 0, 4), row(1, 0, 0, 4), row(2, 0, 0, 4) };
    r[0].fire = 1;   /* rubble burns */
    r[1].smoke = 1;  /* smoke on ice under a pawn */
    r[2].frozen = 1; /* freezing a pawn on cracked ice restores the ice */
    r[3].frozen = 1; /* a frozen flyer over a chasm falls */
    CHECK_EQ(gc_apply_effect(&g_st, r, 4), 0);
    CHECK_EQ(tile(0, 0)->terrain, 2);
    CHECK_EQ(tile(0, 0)->flags, GC_TILE_FIRE);
    CHECK_EQ(tile(1, 0)->health, 2);
    CHECK_EQ(tile(1, 0)->flags, GC_TILE_SMOKE | GC_TILE_FROZEN);
    CHECK_EQ(g_st.pawn_count, 1); /* the flyer is gone */
    /* a blast psion's explosion also hits the dead pawn's own tile */
    board(4, 1);
    tile(1, 0)->terrain = 5;
    tile(1, 0)->health = 2;
    put(1, 0, 0, 1, 6, 0); /* killed on road, its body pushed onto the ice */
    put(2, 3, 0, 3, 6, GC_PAWN_LEADER_EXPLODE);
    GcDamage hit = row(0, 0, 1, 1);
    gc_apply_effect(&g_st, &hit, 1);
    CHECK_EQ(tile(1, 0)->health, 1);
}

TEST(corpse_blocks_push) /* D15, A2 (run 25) */
{
    board(1, 2);
    put(1, 0, 1, 2, 6, GC_PAWN_FLYING | GC_PAWN_ACID);
    put(2, 0, 0, 0, 1, GC_PAWN_MECH | GC_PAWN_DEAD); /* a destroyed mech */
    GcDamage r = row(0, 1, 1, 0); /* double damage kills it; the push up is blocked */
    CHECK_EQ(gc_apply_effect(&g_st, &r, 1), 0);
    CHECK_EQ(g_st.pawn_count, 1); /* only the wreck */
    CHECK_EQ(tile(0, 1)->flags, GC_TILE_ACID);
    CHECK_EQ(tile(0, 0)->flags, 0);    /* run 27: acid dropped on a burning tile ends the fire */
    board(1, 1);
    tile(0, 0)->flags = GC_TILE_FIRE;
    put(3, 0, 0, 1, 6, GC_PAWN_ACID);
    GcDamage kill = row(0, 0, 1, 4);
    gc_apply_effect(&g_st, &kill, 1);
    CHECK_EQ(tile(0, 0)->flags, GC_TILE_ACID);
}

TEST(push_moves_a_wreck) /* D16 (run 26) */
{
    board(3, 1);
    put(1, 1, 0, 0, 1, GC_PAWN_MECH | GC_PAWN_DEAD);
    GcDamage r = row(1, 0, 0, 3); /* push left */
    CHECK_EQ(gc_apply_effect(&g_st, &r, 1), 0);
    CHECK_EQ(g_st.pawns[0].pos.x, 0);
    CHECK_EQ(g_st.pawns[0].health, 0);
}

TEST(push_moves_a_wreck_into_water_and_a_chasm) /* D16c (log 1528, wind) */
{
    for (int terrain = 3; terrain <= 9; terrain += 6) {
        board(3, 1);
        put(1, 1, 0, 0, 1, GC_PAWN_MECH | GC_PAWN_DEAD);
        tile(0, 0)->terrain = (int8_t)terrain;
        GcDamage r = row(1, 0, 0, 3);
        CHECK_EQ(gc_apply_effect(&g_st, &r, 1), 0);
        CHECK_EQ(g_st.pawn_count, 1);
        CHECK_EQ(g_st.pawns[0].pos.x, 0);
    }
}

TEST(push_moves_a_wreck_onto_ice_not_onto_a_wreck) /* D16, D16c (lab probe wreckpush 2026-12-25) */
{
    board(3, 1);
    put(1, 1, 0, 0, 1, GC_PAWN_MECH | GC_PAWN_DEAD);
    tile(0, 0)->terrain = 5;
    tile(0, 0)->health = 2;
    GcDamage r = row(1, 0, 0, 3);
    CHECK_EQ(gc_apply_effect(&g_st, &r, 1), 0);
    CHECK_EQ(g_st.pawns[0].pos.x, 0);
    CHECK_EQ(tile(0, 0)->health, 2);
    put(2, 1, 0, 0, 1, GC_PAWN_MECH | GC_PAWN_DEAD);
    gc_apply_effect(&g_st, &r, 1);
    CHECK_EQ(gc_pawn_find(&g_st, 2)->pos.x, 1);
}

TEST(hit_on_cracked_ground_ends_the_spawn_mark) /* D18f (96 of 96 marks; log 1528) */
{
    board(3, 1);
    tile(1, 0)->flags = GC_TILE_CRACKED | GC_TILE_SPAWNING | GC_TILE_POD | GC_TILE_SMOKE;
    g_st.spawn_count = 2; /* one here, one on another tile */
    g_st.spawns[0].pos = (GcPoint){ 1, 0 };
    g_st.spawns[1].pos = (GcPoint){ 2, 0 };
    GcDamage r = row(1, 0, 2, 4);
    gc_apply_effect(&g_st, &r, 1);
    CHECK_EQ(g_st.spawn_count, 1);
    CHECK_EQ(g_st.spawns[0].pos.x, 2);
    CHECK_EQ(tile(1, 0)->terrain, 9);
    CHECK_EQ(tile(1, 0)->flags, GC_TILE_SMOKE);
    g_st.spawn_count = 0;
}

TEST(frozen_wreck_takes_its_ice_along) /* Z4 (log 0783) */
{
    board(3, 1);
    put(1, 1, 0, 0, 1, GC_PAWN_MECH | GC_PAWN_DEAD | GC_PAWN_FROZEN);
    tile(1, 0)->flags = GC_TILE_FROZEN;
    GcDamage r = row(1, 0, 0, 3);
    gc_apply_effect(&g_st, &r, 1);
    CHECK_EQ(g_st.pawns[0].pos.x, 0);
    CHECK_EQ(tile(1, 0)->flags, 0);
    CHECK_EQ(tile(0, 0)->flags, GC_TILE_FROZEN);
}

TEST(acid_row_that_kills_a_unit_with_a_body) /* A3e (log 0741) */
{
    for (int corpse = 0; corpse < 2; corpse++) {
        board(1, 1);
        put(1, 0, 0, 1, corpse ? 1 : 6, corpse ? GC_PAWN_CORPSE : 0);
        GcDamage r = row(0, 0, 1, 4);
        r.acid = 1;
        gc_apply_effect(&g_st, &r, 1);
        CHECK_EQ(tile(0, 0)->flags, corpse ? 0 : GC_TILE_ACID);
    }
}

TEST(freezing_makes_cracked_ice_whole) /* Z3b (log 0780) */
{
    board(1, 1);
    *tile(0, 0) = (GcTile){ .terrain = 5, .health = 1, .flags = GC_TILE_ACID };
    GcDamage r = row(0, 0, 0, 4);
    r.frozen = 1;
    gc_apply_effect(&g_st, &r, 1);
    CHECK_EQ(tile(0, 0)->terrain, 5);
    CHECK_EQ(tile(0, 0)->health, 2);
    CHECK_EQ(tile(0, 0)->flags, GC_TILE_ACID);
}

TEST(water_breaks_a_massive_flyers_ice) /* Z4b (log 0802); others drown: run32_cases */
{
    board(2, 1);
    tile(1, 0)->terrain = 3;
    tile(1, 0)->flags = GC_TILE_ACID;
    put(1, 0, 0, 2, 1, GC_PAWN_MECH | GC_PAWN_MASSIVE | GC_PAWN_FLYING | GC_PAWN_FROZEN);
    tile(0, 0)->flags = GC_TILE_FROZEN;
    GcDamage r = row(0, 0, 0, 1);
    gc_apply_effect(&g_st, &r, 1);
    CHECK_EQ(g_st.pawns[0].pos.x, 1);
    CHECK_EQ(g_st.pawns[0].health, 2);
    CHECK_EQ(g_st.pawns[0].flags, GC_PAWN_MECH | GC_PAWN_MASSIVE | GC_PAWN_FLYING);
    CHECK_EQ(tile(0, 0)->flags, 0);
    CHECK_EQ(tile(1, 0)->flags, GC_TILE_ACID);
}

TEST(fire_melts_acid_ice_to_clean_water) /* F4b (log 0780) */
{
    board(1, 1);
    *tile(0, 0) = (GcTile){ .terrain = 5, .health = 2, .flags = GC_TILE_ACID };
    GcDamage r = row(0, 0, 0, 4);
    r.fire = 1;
    gc_apply_effect(&g_st, &r, 1);
    CHECK_EQ(tile(0, 0)->terrain, 3);
    CHECK_EQ(tile(0, 0)->flags, 0);
}

TEST(burning_forest_and_a_mech_that_leaves_it)
{
    /* M4c (log 0769): Heat Engines, hit on its forest and pushed off: no fire */
    board(3, 1);
    tile(1, 0)->terrain = 6;
    put(1, 1, 0, 3, 1, GC_PAWN_MECH | GC_PAWN_FIRE_ABSORB);
    GcDamage r = row(1, 0, 1, 3);
    gc_apply_effect(&g_st, &r, 1);
    CHECK_EQ(g_st.pawns[0].pos.x, 0);
    CHECK_EQ(tile(1, 0)->terrain, 0);
    CHECK_EQ(tile(1, 0)->flags, 0);
    CHECK_EQ(g_st.pawns[0].boosted, 1);
    /* F2b (log 0815): a shot that hits the shooter's forest, then its jump: it
       does not burn, the forest does; without the jump both burn */
    for (int jump = 0; jump < 2; jump++) {
        board(3, 1);
        tile(0, 0)->terrain = 6;
        put(1, 0, 0, 3, 1, GC_PAWN_MECH);
        GcDamage k[2] = { row(0, 0, 1, 4), row(-1, -1, 0, 4) };
        k[1].moves = 1;
        k[1].from = (GcPoint){ 0, 0 };
        k[1].to = (GcPoint){ 2, 0 };
        gc_apply_effect(&g_st, k, 1 + jump);
        CHECK_EQ(g_st.pawns[0].pos.x, jump ? 2 : 0);
        CHECK_EQ(g_st.pawns[0].flags & GC_PAWN_FIRE, jump ? 0 : GC_PAWN_FIRE);
        CHECK_EQ(tile(0, 0)->flags, GC_TILE_FIRE);
    }
}

TEST(acid_body_lands_before_the_next_explosion) /* A2d (log 0769) */
{
    /* the acid unit is pushed onto sand and dies; its explosion kills the
       second one, whose explosion then hits road with acid: no smoke */
    board(5, 1);
    tile(1, 0)->terrain = 7;
    put(1, 0, 0, 1, 6, GC_PAWN_ACID);
    put(2, 2, 0, 1, 6, 0);
    put(3, 4, 0, 9, 6, GC_PAWN_LEADER_EXPLODE);
    GcDamage r = row(0, 0, 1, 1);
    gc_apply_effect(&g_st, &r, 1);
    CHECK(gc_pawn_find(&g_st, 2) == NULL);
    CHECK_EQ(tile(1, 0)->terrain, 0);
    CHECK_EQ(tile(1, 0)->flags, GC_TILE_ACID);
}

TEST(burrower_hit_goes_off_board) /* B1 */
{
    board(3, 1);
    put(1, 0, 0, 3, 6, GC_PAWN_BURROWS);
    put(2, 2, 0, 1, 6, GC_PAWN_BURROWS);
    GcDamage rows[2] = { row(0, 0, 1, 4), row(2, 0, 1, 4) };
    CHECK_EQ(gc_apply_effect(&g_st, rows, 2), GC_FX_OK);
    const GcPawn *p = gc_pawn_find(&g_st, 1);
    CHECK(p && p->pos.x == -1 && p->pos.y == -1 && p->health == 2); /* alive: off the board */
    CHECK(gc_pawn_find(&g_st, 2) == NULL);                            /* killed: removed as usual */
}

TEST(hit_on_cracked_ground_makes_a_chasm) /* D17 (run 28) */
{
    board(1, 1);
    tile(0, 0)->flags = GC_TILE_CRACKED;
    put(1, 0, 0, 3, 6, GC_PAWN_ACID);
    GcDamage r = row(0, 0, 1, 4);
    CHECK_EQ(gc_apply_effect(&g_st, &r, 1), 0);
    CHECK_EQ(tile(0, 0)->terrain, 9);
    CHECK_EQ(tile(0, 0)->flags, 0); /* no acid: the pawn fell */
    CHECK_EQ(g_st.pawn_count, 0);
}

TEST(crack_row_cracks_the_ground) /* D20 (lab probe crack, 2026-12-22) */
{
    static const struct { int terrain, health, flags, want, want_health, want_flags; } c[] = {
        { 0, 4, GC_TILE_FIRE | GC_TILE_ACID, 0, 4, GC_TILE_CRACKED }, { 0, 4, GC_TILE_SMOKE, 0, 4, GC_TILE_CRACKED | GC_TILE_SMOKE },
        { 6, 4, 0, 0, 4, GC_TILE_CRACKED }, { 7, 4, 0, 0, 4, GC_TILE_CRACKED }, { 2, 0, 0, 0, 0, GC_TILE_CRACKED },
        { 5, 2, 0, 5, 1, 0 }, { 4, 2, 0, 4, 1, 0 }, { 3, 4, 0, 3, 4, 0 }, { 9, 4, 0, 9, 4, 0 },
    };
    for (int i = 0; i < 9; i++) {
        board(1, 1);
        *tile(0, 0) = (GcTile){ .terrain = (int8_t)c[i].terrain, .health = (int8_t)c[i].health, .flags = (uint16_t)c[i].flags };
        GcDamage r = row(0, 0, 0, 4);
        r.crack = 1;
        gc_apply_effect(&g_st, &r, 1);
        CHECK_EQ(tile(0, 0)->terrain, c[i].want);
        CHECK_EQ(tile(0, 0)->health, c[i].want_health);
        CHECK_EQ(tile(0, 0)->flags, c[i].want_flags);
    }
    /* a building: nothing while it stands, cracked road when the row destroys it */
    board(1, 1);
    *tile(0, 0) = (GcTile){ .terrain = 1, .health = 2, .flags = GC_TILE_BUILDING };
    GcDamage bc = row(0, 0, 0, 4);
    bc.crack = 1;
    CHECK_EQ(gc_apply_effect(&g_st, &bc, 1), 0);
    CHECK(tile(0, 0)->terrain == 1 && tile(0, 0)->health == 2 && tile(0, 0)->flags == GC_TILE_BUILDING);
    bc.damage = 2;
    gc_apply_effect(&g_st, &bc, 1);
    CHECK(tile(0, 0)->terrain == 0 && tile(0, 0)->flags == GC_TILE_CRACKED);
    /* damage and crack: the damage first, the crack after it; the next hit makes the chasm, smoke stays */
    board(1, 1);
    tile(0, 0)->flags = GC_TILE_SMOKE;
    put(1, 0, 0, 3, 6, 0);
    GcDamage r = row(0, 0, 1, 4);
    r.crack = 1;
    gc_apply_effect(&g_st, &r, 1);
    CHECK(tile(0, 0)->flags & GC_TILE_CRACKED);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->health, 2);
    gc_apply_effect(&g_st, &r, 1);
    CHECK_EQ(tile(0, 0)->terrain, 9);
    CHECK_EQ(tile(0, 0)->flags, GC_TILE_SMOKE);
    CHECK_EQ(g_st.pawn_count, 0);
}

/* one push of the pawn at (0,0) to the east onto a tile */
static GcPawn *shove(int terrain, int tflags, uint32_t pflags, int health)
{
    board(2, 1);
    g_st.lava = 0;
    *tile(1, 0) = (GcTile){ .terrain = (int8_t)terrain, .flags = (uint16_t)tflags };
    g_st.pawn_count = 1;
    g_st.pawns[0] = (GcPawn){ .id = 7, .pos = { 0, 0 }, .health = (int16_t)health, .max_health = 5, .team = 1, .flags = pflags };
    return &g_st.pawns[0];
}

TEST(acid_and_water) /* A4b, A4c, A4d, M3b (corpus 2026-12-22) */
{
    enum { MECH = GC_PAWN_MECH | GC_PAWN_MASSIVE, FLYER = MECH | GC_PAWN_FLYING };
    static const struct { int ter, tflags; uint32_t flags; int hp, dmg, want_tile; uint32_t want_acid; } c[] = {
        { 3, GC_TILE_ACID, MECH, 3, 0, GC_TILE_ACID, GC_PAWN_ACID },         /* a walker takes it, the water keeps it */
        { 3, GC_TILE_ACID, FLYER, 3, 0, GC_TILE_ACID, 0 },                   /* a flyer does not */
        { 3, GC_TILE_ACID, MECH, 1, 1, GC_TILE_ACID, 0 },                    /* destroyed on its way: no acid */
        { 3, 0, MECH | GC_PAWN_ACID, 3, 0, GC_TILE_ACID, GC_PAWN_ACID },     /* an acid walker makes the water acid */
        { 3, 0, FLYER | GC_PAWN_ACID, 3, 0, 0, GC_PAWN_ACID },
        { 0, GC_TILE_ACID, MECH, 3, 0, 0, GC_PAWN_ACID },                    /* a road tile gives it away */
        { 0, GC_TILE_ACID, MECH, 1, 1, GC_TILE_ACID, 0 },                    /* a wreck leaves it */
    };
    for (size_t i = 0; i < sizeof c / sizeof c[0]; i++) {
        shove(c[i].ter, c[i].tflags, c[i].flags, c[i].hp);
        GcDamage r = row(0, 0, c[i].dmg, 1);
        gc_apply_effect(&g_st, &r, 1);
        CHECK_EQ(g_st.pawns[0].pos.x, 1);
        CHECK_EQ(tile(1, 0)->flags, c[i].want_tile);
        CHECK_EQ(g_st.pawns[0].flags & GC_PAWN_ACID, c[i].want_acid);
    }
    /* an acid Vek that drowns: the water gets the acid */
    shove(3, 0, GC_PAWN_ACID, 3)->team = 6;
    GcDamage r = row(0, 0, 0, 1);
    gc_apply_effect(&g_st, &r, 1);
    CHECK_EQ(g_st.pawn_count, 0);
    CHECK_EQ(tile(1, 0)->flags, GC_TILE_ACID);
    /* water puts the fire of a walker out, not of a flyer */
    shove(3, 0, MECH | GC_PAWN_FIRE, 3);
    gc_apply_effect(&g_st, &r, 1);
    CHECK_EQ(g_st.pawns[0].flags & GC_PAWN_FIRE, 0);
    shove(3, 0, FLYER | GC_PAWN_FIRE, 3);
    gc_apply_effect(&g_st, &r, 1);
    CHECK_EQ(g_st.pawns[0].flags & GC_PAWN_FIRE, GC_PAWN_FIRE);
}

TEST(lava_rows_make_lava_everywhere) /* tester 2026-12-23: "a tile that didn't turn into a lava tile" */
{
    static const uint32_t U[] = { 0, GC_PAWN_SHIELD, GC_PAWN_FROZEN, GC_PAWN_SHIELD | GC_PAWN_FROZEN, GC_PAWN_FLYING, GC_PAWN_MECH | GC_PAWN_MASSIVE | GC_PAWN_CORPSE,
                                  GC_PAWN_MECH | GC_PAWN_MASSIVE | GC_PAWN_CORPSE | GC_PAWN_SHIELD, GC_PAWN_MECH | GC_PAWN_MASSIVE | GC_PAWN_CORPSE | GC_PAWN_DEAD,
                                  GC_PAWN_QUEUED | GC_PAWN_FIRE, GC_PAWN_CORPSE | GC_PAWN_NEUTRAL, GC_PAWN_ACID | GC_PAWN_ARMOR };
    static const int T[] = { 0, 1, 2, 3, 4, 5, 6, 7, 9 };
    static const uint16_t F[] = { 0, GC_TILE_FIRE, GC_TILE_SMOKE, GC_TILE_ACID, GC_TILE_FROZEN, GC_TILE_CRACKED, GC_TILE_POD, GC_TILE_ITEM, GC_TILE_SPAWNING, GC_TILE_SHIELD };
    int bad = 0;
    for (int kind = 0; kind < 2; kind++) /* the volcano's row, the cave's */
        for (size_t t = 0; t < sizeof T / sizeof T[0]; t++)
            for (size_t f = 0; f < sizeof F / sizeof F[0]; f++)
                for (int u = -1; u < (int)(sizeof U / sizeof U[0]); u++) {
                    board(4, 4);
                    g_st.lava = 0;
                    GcTile *q = &g_st.tiles[0];
                    q->terrain = (int8_t)T[t];
                    q->health = T[t] == 1 || T[t] == 4 || T[t] == 5 ? 2 : 0;
                    q->flags = (uint16_t)(F[f] | (T[t] == 1 ? GC_TILE_BUILDING : 0));
                    if (u >= 0)
                        put(1, 0, 0, U[u] & GC_PAWN_DEAD ? 0 : 3, U[u] & GC_PAWN_MECH ? GC_TEAM_PLAYER : GC_TEAM_ENEMY, U[u]);
                    GcDamage r = row(0, 0, kind ? 1000 : 0, 4);
                    r.terrain = 14;
                    gc_apply_effect(&g_st, &r, 1);
                    if (!gc_is_lava(&g_st, (GcPoint){ 0, 0 })) {
                        if (bad++ < 12)
                            printf("no lava: row %d terrain %d tile flags %x unit %x -> terrain %d\n", kind, T[t], F[f], u < 0 ? 0u : (unsigned)U[u], g_st.tiles[0].terrain);
                    }
                }
    CHECK_EQ(bad, 0);
}

TEST(lava_burns_and_takes_no_acid) /* L1 (corpus 2026-12-22, the final battles) */
{
    enum { MECH = GC_PAWN_MECH | GC_PAWN_MASSIVE };
    GcDamage r = row(0, 0, 0, 1);
    static const struct { uint32_t flags, want; } c[] = {
        { MECH, GC_PAWN_FIRE }, { MECH | GC_PAWN_FLYING, 0 }, { MECH | GC_PAWN_FIRE_IMMUNE, 0 },
        { MECH | GC_PAWN_ACID, GC_PAWN_FIRE | GC_PAWN_ACID }, { MECH | GC_PAWN_FIRE_ABSORB, 0 } };
    for (int i = 0; i < 5; i++)
        for (int walk = 0; walk < 2; walk++) {
            shove(3, 0, c[i].flags, 3);
            gc_set_lava(&g_st, (GcPoint){ 1, 0 }, 1);
            if (walk)
                gc_move_end(&g_st, 7, (GcPoint){ 1, 0 });
            else
                gc_apply_effect(&g_st, &r, 1);
            CHECK_EQ(g_st.pawns[0].flags & (GC_PAWN_FIRE | GC_PAWN_ACID), c[i].want);
            CHECK_EQ(tile(1, 0)->flags, 0);
            CHECK_EQ(g_st.pawns[0].boosted, i == 4);
        }
    /* an iTerrain 14 row makes lava, a chasm row ends it; an acid row does nothing to it */
    board(1, 1);
    g_st.lava = 0;
    GcDamage lava = row(0, 0, 0, 4), acid = lava, hole = lava;
    lava.terrain = 14;
    acid.acid = 1;
    hole.terrain = 9;
    gc_apply_effect(&g_st, &lava, 1);
    CHECK_EQ(tile(0, 0)->terrain, 3);
    CHECK_EQ(gc_is_lava(&g_st, (GcPoint){ 0, 0 }), 1);
    gc_apply_effect(&g_st, &acid, 1);
    CHECK_EQ(tile(0, 0)->flags, 0);
    gc_apply_effect(&g_st, &hole, 1);
    CHECK_EQ(gc_is_lava(&g_st, (GcPoint){ 0, 0 }), 0);
}

TEST(burning_unit_sets_a_forest_on_fire) /* F8 (corpus 2026-12-22: 29 of 29) */
{
    GcDamage r = row(0, 0, 0, 1);
    static const uint32_t f[3] = { GC_PAWN_FIRE, GC_PAWN_FIRE | GC_PAWN_FLYING, 0 };
    for (int i = 0; i < 3; i++)
        for (int walk = 0; walk < 2; walk++) {
            shove(6, 0, f[i], 3);
            if (walk)
                gc_move_end(&g_st, 7, (GcPoint){ 1, 0 });
            else
                gc_apply_effect(&g_st, &r, 1);
            CHECK_EQ(tile(1, 0)->terrain, i < 2 ? 0 : 6);
            CHECK_EQ(tile(1, 0)->flags, i < 2 ? GC_TILE_FIRE : 0);
            CHECK_EQ(g_st.pawns[0].flags, f[i]);
        }
}

TEST(smoke_puts_a_units_fire_out) /* F9 */
{
    GcDamage r = row(0, 0, 0, 1);
    for (int walk = 0; walk < 2; walk++) {
        shove(6, GC_TILE_SMOKE, GC_PAWN_FIRE, 3);
        if (walk)
            gc_move_end(&g_st, 7, (GcPoint){ 1, 0 });
        else
            gc_apply_effect(&g_st, &r, 1);
        CHECK_EQ(tile(1, 0)->terrain, 6);
        CHECK_EQ(tile(1, 0)->flags, GC_TILE_SMOKE);
        CHECK_EQ(g_st.pawns[0].flags, 0);
    }
    /* a smoke row on a burning unit */
    shove(0, 0, GC_PAWN_FIRE, 3);
    GcDamage smoke = row(0, 0, 0, 4);
    smoke.smoke = 1;
    gc_apply_effect(&g_st, &smoke, 1);
    CHECK_EQ(tile(0, 0)->flags, GC_TILE_SMOKE);
    CHECK_EQ(g_st.pawns[0].flags, 0);
}

TEST(teleport_pads) /* TP1 (corpus 2026-12-22, 57 battles of Mission_Teleporter) */
{
    enum { MECH = GC_PAWN_MECH | GC_PAWN_MASSIVE };
    GcDamage push = row(0, 0, 0, 1);
    for (int kind = 0; kind < 3; kind++) { /* a walk, a push, a leap */
        for (int full = 0; full < 3; full++) { /* the other pad: free, a unit, a wreck */
            board(4, 2);
            CHECK_EQ(gc_tele_add(&g_st, (GcPoint){ 1, 0 }, (GcPoint){ 3, 1 }), 0);
            put(7, 0, 0, 3, GC_TEAM_PLAYER, MECH | (kind == 1 ? GC_PAWN_FLYING : 0));
            if (full)
                put(8, 3, 1, full == 1 ? 2 : 0, full == 1 ? GC_TEAM_ENEMY : GC_TEAM_PLAYER, full == 1 ? 0 : MECH | GC_PAWN_DEAD);
            GcDamage leap = row(-1, -1, 0, 4);
            leap.moves = 1;
            leap.to = (GcPoint){ 1, 0 };
            if (kind == 0)
                CHECK_EQ(gc_move_end(&g_st, 7, (GcPoint){ 1, 0 }), 0);
            else
                gc_apply_effect(&g_st, kind == 1 ? &push : &leap, 1);
            CHECK_EQ(gc_pawn_find(&g_st, 7)->pos.x, 3);
            CHECK_EQ(gc_pawn_find(&g_st, 7)->pos.y, 1);
            CHECK_EQ(g_st.nwarp, full ? 2 : 1);
            if (full) {
                CHECK_EQ(gc_pawn_find(&g_st, 8)->pos.x, 1);
                CHECK_EQ(gc_pawn_find(&g_st, 8)->pos.y, 0);
            }
        }
    }
    /* a unit that stands on a pad stays there: an effect that does not move it */
    GcDamage hit = row(3, 1, 1, 4);
    gc_apply_effect(&g_st, &hit, 1);
    CHECK_EQ(gc_pawn_find(&g_st, 7)->pos.x, 3);
    CHECK_EQ(g_st.nwarp, 0);
    /* a mech that dies on its way onto the pad stays on it */
    board(4, 2);
    gc_tele_add(&g_st, (GcPoint){ 1, 0 }, (GcPoint){ 3, 1 });
    put(7, 0, 0, 1, GC_TEAM_PLAYER, MECH);
    push.damage = 1;
    gc_apply_effect(&g_st, &push, 1);
    CHECK_EQ(gc_pawn_find(&g_st, 7)->health, 0);
    CHECK_EQ(gc_pawn_find(&g_st, 7)->pos.x, 1);
    /* the tile of the other pad acts on the unit (as each landing) */
    board(4, 2);
    gc_tele_add(&g_st, (GcPoint){ 1, 0 }, (GcPoint){ 3, 1 });
    put(7, 0, 0, 3, GC_TEAM_PLAYER, MECH);
    tile(3, 1)->flags = GC_TILE_FIRE;
    gc_move_end(&g_st, 7, (GcPoint){ 1, 0 });
    CHECK(g_st.pawns[0].flags & GC_PAWN_FIRE);
    /* wrong pairs */
    CHECK_EQ(gc_tele_add(&g_st, (GcPoint){ 1, 0 }, (GcPoint){ 2, 0 }), -1);
    CHECK_EQ(gc_tele_add(&g_st, (GcPoint){ 0, 0 }, (GcPoint){ 0, 5 }), -1);
}

TEST(pods_blasts_and_acid) /* P15, P16 */
{
    board(4, 1);
    put(1, 0, 0, 1, GC_TEAM_ENEMY, 0);
    put(2, 3, 0, 2, GC_TEAM_ENEMY, GC_PAWN_LEADER_EXPLODE);
    tile(1, 0)->flags = GC_TILE_POD;
    GcDamage hit = row(0, 0, 1, 4);
    gc_apply_effect(&g_st, &hit, 1);
    CHECK_EQ(tile(1, 0)->flags & GC_TILE_POD, 0);
    /* a dead unit pushed onto a pod: only its acid takes the pod */
    for (int acid = 0; acid < 2; acid++) {
        board(2, 1);
        put(1, 0, 0, 1, GC_TEAM_ENEMY, acid ? GC_PAWN_ACID : 0);
        tile(1, 0)->flags = GC_TILE_POD;
        GcDamage kill = row(0, 0, 1, 1);
        gc_apply_effect(&g_st, &kill, 1);
        CHECK_EQ(tile(1, 0)->flags, acid ? GC_TILE_ACID : GC_TILE_POD);
    }
}

TEST(burrower_and_the_health_psion) /* B1, B1b */
{
    for (int hurt = 0; hurt < 2; hurt++) {
        board(3, 1);
        put(1, 0, 0, 3, GC_TEAM_ENEMY, GC_PAWN_BURROWS);
        put(2, 2, 0, 1, GC_TEAM_ENEMY, GC_PAWN_LEADER_HEALTH);
        GcDamage r[2] = { row(2, 0, 1, 4), row(0, 0, 1, 4) };
        gc_apply_effect(&g_st, r, 1 + hurt);
        CHECK_EQ(g_st.pawns[0].health, 2 - hurt);
        CHECK_EQ(g_st.pawns[0].pos.x, hurt ? -1 : 0);
    }
}

TEST(freeze_ends_fire_and_a_resisted_hit_thaws) /* Z11, D6c */
{
    board(1, 1);
    GcDamage r = row(0, 0, 0, 4);
    r.frozen = 1;
    tile(0, 0)->flags = GC_TILE_FIRE;
    gc_apply_effect(&g_st, &r, 1);
    CHECK_EQ(tile(0, 0)->flags, 0);
    *tile(0, 0) = (GcTile){ .terrain = 1, .health = 2, .flags = GC_TILE_BUILDING | GC_TILE_FROZEN };
    GcDamage hit = row(0, 0, 3, 4);
    hit.resisted = 1;
    gc_apply_effect(&g_st, &hit, 1);
    CHECK_EQ(tile(0, 0)->flags, GC_TILE_BUILDING);
    CHECK_EQ(tile(0, 0)->health, 2);
}

TEST(new_sand_on_acid_and_damaged_freeze_mine) /* D18e, I2 */
{
    for (int acid = 0; acid < 2; acid++) {
        board(1, 1);
        tile(0, 0)->flags = acid ? GC_TILE_ACID : 0;
        GcDamage r = row(0, 0, 1000, 4);
        r.terrain = 7;
        gc_apply_effect(&g_st, &r, 1);
        CHECK_EQ(tile(0, 0)->terrain, acid ? 0 : 7);
        CHECK_EQ(tile(0, 0)->flags, acid ? GC_TILE_ACID : 0);
    }
    for (int dmg = 0; dmg < 2; dmg++) {
        board(1, 1);
        g_st.item_kind = GC_ITEM_FREEZE;
        tile(0, 0)->flags = GC_TILE_ITEM;
        GcDamage r = row(0, 0, dmg, 4);
        gc_apply_effect(&g_st, &r, 1);
        CHECK_EQ(tile(0, 0)->flags, dmg ? 0 : GC_TILE_ITEM);
    }
    g_st.item_kind = 0;
}

TEST(destroyed_mech_is_not_active) /* D19d (corpus 2026-12-22: 15 of 15) */
{
    board(1, 1);
    put(1, 0, 0, 1, 1, GC_PAWN_MECH | GC_PAWN_ACTIVE);
    GcDamage r = row(0, 0, 1, 4);
    gc_apply_effect(&g_st, &r, 1);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->flags, GC_PAWN_MECH | GC_PAWN_DEAD);
}

TEST(acid_row_on_a_wreck_and_drops) /* A3b, A2b */
{
    shove(0, 0, GC_PAWN_MECH | GC_PAWN_MASSIVE | GC_PAWN_DEAD, 0);
    GcDamage r = row(0, 0, 0, 4);
    r.acid = 1;
    gc_apply_effect(&g_st, &r, 1);
    CHECK_EQ(g_st.pawns[0].flags & GC_PAWN_ACID, 0); /* an old wreck: nothing */
    CHECK_EQ(tile(0, 0)->flags, 0);
    /* a burning mech that the row destroys: the acid on it, its tile stays on fire, it does not burn (D19b) */
    shove(0, 0, GC_PAWN_MECH | GC_PAWN_MASSIVE | GC_PAWN_FIRE, 1);
    tile(0, 0)->flags = GC_TILE_FIRE;
    r.damage = 1;
    gc_apply_effect(&g_st, &r, 1);
    CHECK_EQ(g_st.pawns[0].flags & (GC_PAWN_ACID | GC_PAWN_FIRE | GC_PAWN_DEAD), GC_PAWN_ACID | GC_PAWN_DEAD);
    CHECK_EQ(tile(0, 0)->flags, GC_TILE_FIRE);
    /* an acid Vek dies on rubble, ice or sand: the tile gets the acid (sand: road) */
    static const int8_t ter[3] = { 2, 5, 7 }, left[3] = { 2, 5, 0 };
    for (int k = 0; k < 3; k++) {
        shove(0, 0, GC_PAWN_ACID | GC_PAWN_FLYING, 1)->team = 6;
        *tile(0, 0) = (GcTile){ .terrain = ter[k], .health = k == 1 ? 2 : 0 };
        /* killed from outside its tile: a health psion's death (P1) */
        put(9, 1, 0, 1, 6, GC_PAWN_LEADER_HEALTH);
        GcDamage hit = row(1, 0, 1, 4);
        gc_apply_effect(&g_st, &hit, 1);
        CHECK_EQ(g_st.pawn_count, 0);
        CHECK_EQ(tile(0, 0)->flags, GC_TILE_ACID);
        CHECK_EQ(tile(0, 0)->terrain, left[k]);
    }
}

TEST(freeze_leaves_snow_until_fire) /* Z10 (lab probe 2026-12-22) */
{
    static const struct { int terrain, snow; } c[] = { { 0, 1 }, { 2, 1 }, { 6, 1 }, { 7, 1 }, { 3, 0 }, { 5, 0 }, { 9, 0 } };
    for (int i = 0; i < 7; i++) {
        board(1, 1);
        g_st.snow = 0;
        *tile(0, 0) = (GcTile){ .terrain = (int8_t)c[i].terrain, .health = 4 };
        GcDamage r = row(0, 0, 0, 4);
        r.frozen = 1;
        gc_apply_effect(&g_st, &r, 1);
        CHECK_EQ((int)g_st.snow, c[i].snow);
        CHECK_EQ(tile(0, 0)->terrain, c[i].terrain == 3 ? 5 : c[i].terrain);
    }
    board(1, 1);
    g_st.snow = 1;
    GcDamage hit = row(0, 0, 1, 4);
    gc_apply_effect(&g_st, &hit, 1);
    CHECK_EQ((int)g_st.snow, 1);
    hit.damage = 0;
    hit.fire = 1;
    gc_apply_effect(&g_st, &hit, 1);
    CHECK_EQ((int)g_st.snow, 0);
}

TEST(run29_cases) /* Z4 with drowning, forest fire ends smoke (run 29) */
{
    board(2, 1);
    tile(0, 0)->flags = GC_TILE_FROZEN;
    tile(1, 0)->terrain = 3;
    put(1, 0, 0, 4, 6, GC_PAWN_FROZEN);
    GcDamage push = row(0, 0, 0, 1);
    CHECK_EQ(gc_apply_effect(&g_st, &push, 1), 0);
    CHECK_EQ(g_st.pawn_count, 0);
    CHECK_EQ(tile(0, 0)->flags, 0);
    CHECK_EQ(tile(1, 0)->flags, 0);
    board(1, 1);
    tile(0, 0)->terrain = 6;
    tile(0, 0)->flags = GC_TILE_SMOKE;
    GcDamage hit = row(0, 0, 1, 4);
    CHECK_EQ(gc_apply_effect(&g_st, &hit, 1), 0);
    CHECK_EQ(tile(0, 0)->terrain, 0);
    CHECK_EQ(tile(0, 0)->flags, GC_TILE_FIRE);
}

TEST(acid_body_destroys_forest) /* A2 on forest (run 30) */
{
    board(2, 1);
    tile(1, 0)->terrain = 6;
    put(1, 0, 0, 2, 6, GC_PAWN_FLYING | GC_PAWN_ACID);
    GcDamage r = row(0, 0, 1, 1); /* double damage kills it; the body is pushed onto the forest */
    CHECK_EQ(gc_apply_effect(&g_st, &r, 1), 0);
    CHECK_EQ(tile(1, 0)->terrain, 0);
    CHECK_EQ(tile(1, 0)->flags, GC_TILE_ACID);
}

TEST(shielded_building) /* S5: a building takes a shield; the shield takes one hit or bump */
{
    board(3, 1);
    g_st.power = 5;
    tile(1, 0)->terrain = 1;
    tile(1, 0)->health = 2;
    tile(1, 0)->flags = GC_TILE_BUILDING;
    GcDamage sh = row(1, 0, 0, 4);
    sh.shield = 1;
    CHECK_EQ(gc_apply_effect(&g_st, &sh, 1), 0);
    CHECK_EQ(tile(1, 0)->flags, GC_TILE_BUILDING | GC_TILE_SHIELD);
    GcDamage hit = row(1, 0, 1, 4);
    gc_apply_effect(&g_st, &hit, 1);
    CHECK_EQ(tile(1, 0)->flags, GC_TILE_BUILDING);
    CHECK_EQ(tile(1, 0)->health, 2);
    CHECK_EQ(g_st.power, 5);
    gc_apply_effect(&g_st, &hit, 1);
    CHECK_EQ(tile(1, 0)->health, 1);
    CHECK_EQ(g_st.power, 4);
    /* no ice under a shield; DAMAGE_DEATH goes through it (lab probe shield_building) */
    gc_apply_effect(&g_st, &sh, 1);
    GcDamage ice = row(1, 0, 0, 4);
    ice.frozen = 1;
    gc_apply_effect(&g_st, &ice, 1);
    CHECK_EQ(tile(1, 0)->flags, GC_TILE_BUILDING | GC_TILE_SHIELD);
    GcDamage death = row(1, 0, 1000, 4);
    gc_apply_effect(&g_st, &death, 1);
    CHECK_EQ(tile(1, 0)->terrain, 2);
    CHECK_EQ(g_st.power, 3);
    /* a mountain: the shield takes the first hit (lab probe shield_hits: 42, 42, 41, 20) */
    tile(2, 0)->terrain = 4;
    tile(2, 0)->health = 2;
    sh.x = hit.x = 2;
    gc_apply_effect(&g_st, &sh, 1);
    CHECK_EQ(tile(2, 0)->flags, GC_TILE_SHIELD);
    gc_apply_effect(&g_st, &hit, 1);
    CHECK_EQ(tile(2, 0)->health, 2);
    gc_apply_effect(&g_st, &hit, 1);
    CHECK_EQ(tile(2, 0)->health, 1);
    gc_apply_effect(&g_st, &hit, 1);
    CHECK_EQ(tile(2, 0)->terrain, 2);
}

TEST(smoke_and_ice_end_webs) /* W8 (lab probes web_smoke, web_ice) */
{
    for (int k = 0; k < 2; k++) {
        board(3, 1);
        GcPawn a;
        memset(&a, 0, sizeof a);
        a.id = 1;
        a.team = 1;
        a.health = a.max_health = 3;
        gc_pawn_add(&g_st, &a);
        a.id = 2;
        a.team = 6;
        a.pos.x = 1;
        gc_pawn_add(&g_st, &a);
        gc_pawn_find(&g_st, 1)->web_by1 = 3; /* held by pawn 2 */
        gc_pawn_find(&g_st, 1)->web_from = (GcPoint){ 1, 0 };
        GcDamage r = row(1, 0, 0, 4);
        if (k)
            r.frozen = 1;
        else
            r.smoke = 1;
        CHECK_EQ(gc_pawn_find(&g_st, 1)->web_by1, 3);
        gc_apply_effect(&g_st, &r, 1);
        CHECK_EQ(gc_pawn_find(&g_st, 1)->web_by1, 0);
    }
}

TEST(run32_cases) /* Z1 forest flyer, F4 under a flyer, shield + acid, Z6 */
{
    board(4, 1);
    tile(0, 0)->terrain = 6;
    put(1, 0, 0, 2, 6, GC_PAWN_FLYING);
    tile(1, 0)->terrain = 5;
    tile(1, 0)->health = 2;
    put(2, 1, 0, 2, 6, GC_PAWN_FLYING);
    tile(2, 0)->flags = GC_TILE_ACID;
    put(3, 2, 0, 3, 6, GC_PAWN_SHIELD);
    GcDamage r[3] = { row(0, 0, 0, 4), row(1, 0, 0, 4), row(2, 0, 1, 4) };
    r[0].smoke = 1;
    r[1].fire = 1;
    CHECK_EQ(gc_apply_effect(&g_st, r, 3), 0);
    CHECK_EQ(tile(0, 0)->flags, GC_TILE_SMOKE);
    CHECK_EQ(tile(1, 0)->terrain, 3);
    CHECK_EQ(g_st.pawns[1].flags, GC_PAWN_FLYING | GC_PAWN_FIRE);
    CHECK_EQ(g_st.pawns[2].flags, GC_PAWN_ACID);
    CHECK_EQ(g_st.pawns[2].health, 3);
    CHECK_EQ(tile(2, 0)->flags, 0);
    /* a frozen flyer pushed into water drowns */
    board(2, 1);
    tile(1, 0)->terrain = 3;
    put(4, 0, 0, 2, 6, GC_PAWN_FLYING | GC_PAWN_FROZEN);
    GcDamage push = row(0, 0, 0, 1);
    CHECK_EQ(gc_apply_effect(&g_st, &push, 1), 0);
    CHECK_EQ(g_st.pawn_count, 0);
}

TEST(unverified_cases)
{
    board(3, 1);
    put(1, 0, 0, 3, 6, GC_PAWN_SHIELD);
    GcDamage r = row(0, 0, 2, 4); /* shield (S2) with damage other than 1: not seen */
    CHECK_EQ(gc_apply_effect(&g_st, &r, 1), GC_FX_UNVERIFIED);
    g_st.pawns[0].flags |= GC_PAWN_SHIELD | GC_PAWN_FROZEN;
    r = row(0, 0, 0, 4);
    r.fire = 1; /* fire on a shielded frozen pawn: not seen */
    CHECK_EQ(gc_apply_effect(&g_st, &r, 1), GC_FX_UNVERIFIED);
    r = row(1, 0, 0, 4);
    r.fire = 2; /* EFFECT_REMOVE: not seen */
    CHECK_EQ(gc_apply_effect(&g_st, &r, 1), GC_FX_UNVERIFIED);
    tile(2, 0)->flags = GC_TILE_BUILDING;
    tile(2, 0)->terrain = 1;
    r = row(2, 0, 1, 4);
    CHECK_EQ(gc_apply_effect(&g_st, &r, 1), GC_FX_UNVERIFIED);
    r = row(-1, -1, 0, 4); /* off the board: ignored */
    CHECK_EQ(gc_apply_effect(&g_st, &r, 1), GC_FX_OK);
}

/* ---- differential test ---- */

static char *read_all(const char *path, size_t *len)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *buf = n >= 0 ? malloc((size_t)n + 1) : NULL;
    if (buf && fread(buf, 1, (size_t)n, f) != (size_t)n) {
        free(buf);
        buf = NULL;
    }
    fclose(f);
    if (buf) {
        buf[n] = '\0';
        *len = (size_t)n;
    }
    return buf;
}

/* Compare what an attack changes: pawn existence, position and health; tile
 * terrain and health; grid power. Pawns in e that were not in `old` (new
 * spawns) are skipped when old is given. */
/* Status flags compared since the run 17 test cases. */
#define PAWN_STATUS (GC_PAWN_SHIELD | GC_PAWN_FROZEN | GC_PAWN_FIRE | GC_PAWN_ACID)
#define TILE_STATUS (GC_TILE_FIRE | GC_TILE_SMOKE | GC_TILE_ACID | GC_TILE_FROZEN)

static int result_diff(const GcState *e, const GcState *a, const GcState *old, char *msg, size_t cap)
{
    if (e->power != a->power) {
        snprintf(msg, cap, "power: engine %d, core %d", e->power, a->power);
        return 1;
    }
    for (int i = 0; i < e->pawn_count; i++) {
        const GcPawn *p = &e->pawns[i];
        if (old) {
            int was = 0;
            for (int j = 0; j < old->pawn_count; j++)
                was |= old->pawns[j].id == p->id;
            if (!was)
                continue;
        }
        const GcPawn *q = NULL;
        for (int j = 0; j < a->pawn_count; j++)
            if (a->pawns[j].id == p->id)
                q = &a->pawns[j];
        if (!q) {
            snprintf(msg, cap, "pawn %ld %s: engine has it, core removed it", (long)p->id, p->type);
            return 1;
        }
        if ((p->flags ^ q->flags) & PAWN_STATUS) {
            snprintf(msg, cap, "pawn %ld %s: engine status %d, core status %d", (long)p->id, p->type,
                     p->flags & PAWN_STATUS, q->flags & PAWN_STATUS);
            return 1;
        }
        if (p->pos.x != q->pos.x || p->pos.y != q->pos.y || p->health != q->health) {
            snprintf(msg, cap, "pawn %ld %s: engine (%d,%d) hp %d, core (%d,%d) hp %d", (long)p->id, p->type, p->pos.x,
                     p->pos.y, p->health, q->pos.x, q->pos.y, q->health);
            return 1;
        }
    }
    for (int j = 0; j < a->pawn_count; j++) {
        int found = 0;
        for (int i = 0; i < e->pawn_count; i++)
            found |= e->pawns[i].id == a->pawns[j].id;
        if (!found) {
            snprintf(msg, cap, "pawn %ld %s: engine removed it, core has it", (long)a->pawns[j].id, a->pawns[j].type);
            return 1;
        }
    }
    for (int k = 0; k < e->width * e->height; k++)
        if (e->tiles[k].terrain != a->tiles[k].terrain || e->tiles[k].health != a->tiles[k].health) {
            snprintf(msg, cap, "tile (%d,%d): engine terrain %d hp %d, core terrain %d hp %d", k % e->width,
                     k / e->width, e->tiles[k].terrain, e->tiles[k].health, a->tiles[k].terrain, a->tiles[k].health);
            return 1;
        }
    for (int k = 0; k < e->width * e->height; k++)
        if ((e->tiles[k].flags ^ a->tiles[k].flags) & TILE_STATUS) {
            snprintf(msg, cap, "tile (%d,%d): engine status %d, core status %d", k % e->width, k / e->width,
                     e->tiles[k].flags & TILE_STATUS, a->tiles[k].flags & TILE_STATUS);
            return 1;
        }
    return 0;
}

#define MAX_EXC 64
static long g_exc[MAX_EXC];
static int g_exc_n, g_exc_hit[MAX_EXC];

static void load_exceptions(const char *fixture)
{
    char path[512];
    snprintf(path, sizeof path, "%s.exceptions", fixture);
    g_exc_n = 0;
    memset(g_exc_hit, 0, sizeof g_exc_hit);
    size_t len;
    char *t = read_all(path, &len);
    if (!t)
        return;
    for (char *line = strtok(t, "\n"); line && g_exc_n < MAX_EXC; line = strtok(NULL, "\n"))
        if (line[0] != '#')
            g_exc[g_exc_n++] = strtol(line, NULL, 10);
    free(t);
}

static int exception_index(long frame)
{
    for (int i = 0; i < g_exc_n; i++)
        if (g_exc[i] == frame)
            return i;
    return -1;
}

typedef struct {
    int n;
    GcPoint t[GC_BOARD_MAX * GC_BOARD_MAX];
} Targets;

static void read_targets(const char *line, Targets *out)
{
    char *p;
    long n = strtol(line + 9, &p, 10);
    out->n = 0;
    for (long i = 0; i < n && i < GC_BOARD_MAX * GC_BOARD_MAX; i++) {
        out->t[i].x = (int8_t)strtol(p, &p, 10);
        out->t[i].y = (int8_t)strtol(p, &p, 10);
        out->n++;
    }
}

static int targeted(const Targets *t, int x, int y)
{
    for (int i = 0; i < t->n; i++)
        if (t->t[i].x == x && t->t[i].y == y)
            return 1;
    return 0;
}

/* One compared attack: count it as match, known exception or unexpected result. */
/* Evidence tiers ('# tier A|B' lines from fixture.py; docs/research/project-review.md):
 * A = unaltered play, B = parts where the recorder acted. Counted over all fixtures. */
static int g_tier, g_tier_n[2], g_tier_ok[2], g_tier_listed[2], g_excluded;
static char g_skill[64]; /* skill of the last 'act' line, printed with each unexpected result */
/* Origin (p1) of the last 'act' line. The recorder names the current Pawn, and the
 * game also runs enemy skills while a mech is current (log 0086, frame 208258:
 * "mech 1" with ScorpionAtk1 from an enemy's tile). A mech's own attack starts
 * on the mech's tile, so other rows are not judged as its attack. */
static int g_x1, g_y1, g_not_own;

/* Grid defense (random, about 15 %, run 33): a building that the core damaged
 * kept its health in the game, and grid power is higher than the core's. If
 * that explains every difference, the attack is counted as grid defense, not
 * as a match or a miss (G1: 99 of 99 power differences in logs 0060 to 0087
 * had a higher engine power). */
static int g_grid_defense;
/* G1: a unit that the attack created (not in the state before) is the only
 * difference. The rows have no spawn field yet (SpaceDamage sPawn, e.g. the
 * Webegg hatch, Ranged_Rockthrow, Ranged_DeployBomb); recorder v22 adds it.
 * Counted apart, not as a match. */
static int g_spawn_only;

static int grid_defense_only(const GcState *e, const GcState *a, const GcState *before, const GcState *old)
{
    static GcState alt;
    if (e->power <= a->power || e->power > before->power)
        return 0;
    alt = *a;
    alt.power = e->power;
    int kept = 0;
    for (int k = 0; k < e->width * e->height; k++) {
        const GcTile *b = &before->tiles[k], *t = &e->tiles[k];
        if (b->terrain == 1 && t->terrain == b->terrain && t->health == b->health &&
            (a->tiles[k].terrain != t->terrain || a->tiles[k].health != t->health)) {
            alt.tiles[k] = *t;
            kept++;
        }
    }
    char msg[160];
    return kept > 0 && !result_diff(e, &alt, old, msg, sizeof msg);
}

/* The only differences are units that are new in the engine's state, or units that the core
 * kept where the engine replaced them with a spawn on the same tile. */
static int spawn_only(const GcState *e, const GcState *a, const GcState *before)
{
    static GcState alt;
    int spawned = 0;
    alt = *a;
    for (int i = 0; i < e->pawn_count; i++) {
        int was = 0;
        for (int j = 0; j < before->pawn_count; j++)
            was |= before->pawns[j].id == e->pawns[i].id;
        if (!was && alt.pawn_count < GC_PAWN_MAX) {
            spawned++;
            /* a spawn on a tile: the unit there in the core's result (e.g. the
             * hatching egg) is gone in the engine's */
            for (int j = 0; j < alt.pawn_count; j++)
                if (alt.pawns[j].pos.x == e->pawns[i].pos.x && alt.pawns[j].pos.y == e->pawns[i].pos.y) {
                    int in_e = 0;
                    for (int k = 0; k < e->pawn_count; k++)
                        in_e |= e->pawns[k].id == alt.pawns[j].id;
                    if (!in_e) {
                        alt.pawns[j] = alt.pawns[--alt.pawn_count];
                        j--;
                    }
                }
            alt.pawns[alt.pawn_count++] = e->pawns[i];
        }
    }
    char msg[160];
    return spawned > 0 && !result_diff(e, &alt, NULL, msg, sizeof msg);
}

static void judge(const char *path, const char *kind, long frame, const GcState *after, const GcState *pred,
                  const GcState *old, const GcState *before, int *ok, int *unexpected)
{
    char msg[160];
    int differs = result_diff(after, pred, old, msg, sizeof msg);
    if (differs && exception_index(frame) < 0 && grid_defense_only(after, pred, before, old)) {
        g_grid_defense++;
        return;
    }
    if (differs && exception_index(frame) < 0 && spawn_only(after, pred, before)) {
        g_spawn_only++;
        return;
    }
    int ex = exception_index(frame);
    g_tier_n[g_tier]++;
    if (!differs && ex < 0)
        g_tier_ok[g_tier]++;
    else if (differs && ex >= 0)
        g_tier_listed[g_tier]++;
    if (!differs && ex < 0)
        (*ok)++;
    else if (differs && ex >= 0)
        g_exc_hit[ex] = 1;
    else {
        (*unexpected)++;
        fprintf(stderr, "%s: %s attack at frame %ld (%s): %s\n", path, kind, frame, g_skill,
                differs ? msg : "matches now: remove it from the exceptions file");
    }
}

/* the item kind of a mission (gs_mission_item_kind reads it from the
   scripts: Mission_Mines places Item_Mine, Mission_FreezeMines Freeze_Mine) */
static int8_t mission_item_kind(const char *name)
{
    return strncmp(name, "Mission_Mines ", 14) == 0         ? GC_ITEM_DEATH
           : strncmp(name, "Mission_FreezeMines ", 20) == 0 ? GC_ITEM_FREEZE
                                                            : GC_ITEM_UNKNOWN;
}

static void check_fixture(const char *path)
{
    size_t len = 0;
    char *text = read_all(path, &len);
    CHECK(text != NULL);
    if (!text)
        return;
    load_exceptions(path);
    int have_state = 0, pending = 0, attacks = 0, ok = 0, unverified = 0, unexpected = 0;
    int e_attacks = 0, e_ok = 0, c_cases = 0, c_ok = 0, is_case = 0, gd0 = g_grid_defense, sp0 = g_spawn_only;
    long frame = 0, pawn = 0;
    static GcDamage rows[256], qrows[256];
    static Targets t_before, t_after;
    int nrows = 0, nq = 0, after_pending = 0, enemy_turn_start = 0, ts_n = 0, ts_ok = 0;
    /* A mission start or end between two states: the after state is another
     * board, so the action in between is not compared. */
    int mission_seen = 0, skipped = 0, turn_seen = 0, turn_in_pair = 0;
    int next_pre = 0, before_pre = 0;
    size_t pos = 0;
    /* a fixture that starts inside a mission: the kind from its first end line */
    const char *first = strstr(text, "# mission ");
    int8_t item_kind = first && strncmp(first, "# mission end ", 14) == 0 ? mission_item_kind(first + 14) : GC_ITEM_UNKNOWN;
    while (pos < len) {
        char *eol = strchr(text + pos, '\n');
        size_t n = eol ? (size_t)(eol - (text + pos)) : len - pos;
        char *line = text + pos;
        if (strncmp(line, "gridcore-state 1", 16) == 0) {
            GcParseError err;
            size_t used = gc_state_read(&g_after, line, len - pos, &err);
            g_after.item_kind = item_kind; /* not in the state text */
            CHECK(used != 0);
            if (!used)
                break;
            const GcPawn *atk_b = NULL, *atk_a = NULL;
            int was_active = 0;
            if (pending && have_state && mission_seen) {
                skipped++;
                pending = 0;
                nrows = nq = 0;
            }
            mission_seen = 0;
            turn_in_pair = turn_seen;
            turn_seen = 0;
            if (pending && have_state) {
                for (int i = 0; i < g_before.pawn_count; i++)
                    if (g_before.pawns[i].id == pawn)
                        atk_b = &g_before.pawns[i];
                for (int i = 0; i < g_after.pawn_count; i++)
                    if (g_after.pawns[i].id == pawn)
                        atk_a = &g_after.pawns[i];
                if (atk_b)
                    was_active = (atk_b->flags & GC_PAWN_ACTIVE) != 0;
                if (atk_b && before_pre)
                    for (int i = 0; i < g_prev.pawn_count; i++)
                        if (g_prev.pawns[i].id == pawn)
                            was_active |= (g_prev.pawns[i].flags & GC_PAWN_ACTIVE) != 0;
            }
            /* A test case (recorder v12, cases.lua): skill Case_*, no pawn, its own rows. */
            if (pending && have_state && is_case && nrows > 0) {
                c_cases++;
                g_pred = g_before;
                if (gc_apply_effect(&g_pred, rows, nrows) == GC_FX_UNVERIFIED)
                    unverified++;
                judge(path, "case", frame, &g_after, &g_pred, NULL, &g_before, &c_ok, &unexpected);
            }
            /* A mech attack that ran: the mech was active before and is not after. */
            int own = atk_b && atk_b->pos.x == g_x1 && atk_b->pos.y == g_y1;
            if (atk_b && (atk_b->flags & GC_PAWN_MECH) && was_active &&
                (!atk_a || !(atk_a->flags & GC_PAWN_ACTIVE)) && nrows > 0 && !own)
                g_not_own++;
            if (own && (atk_b->flags & GC_PAWN_MECH) && was_active &&
                (!atk_a || !(atk_a->flags & GC_PAWN_ACTIVE)) && nrows > 0) {
                attacks++;
                g_pred = g_before;
                if (gc_apply_effect(&g_pred, rows, nrows) == GC_FX_UNVERIFIED)
                    unverified++;
                judge(path, "mech", frame, &g_after, &g_pred, NULL, &g_before, &ok, &unexpected);
            }
            /* An enemy's queued attack: judged when the 'targeted' line of this state is read. */
            after_pending = atk_b && atk_b->team == 6 && nq > 0;
            enemy_turn_start = turn_in_pair;
            if (after_pending) {
                g_pred = g_before; /* keep the state before the attack until the targets are read */
                g_old = g_before;
                t_before = t_after;
            } else {
                t_before = t_after;
            }
            if (next_pre)
                g_prev = g_before;
            before_pre = next_pre;
            next_pre = 0;
            g_before = g_after;
            t_after.n = 0;
            have_state = 1;
            pending = 0;
            pos += used;
            continue;
        }
        if (strncmp(line, "# state ", 8) == 0)
            next_pre = n >= 4 && strncmp(line + n - 4, " pre", 4) == 0;
        if (strncmp(line, "# tier ", 7) == 0)
            g_tier = line[7] == 'B';
        if (strncmp(line, "# excluded:", 11) == 0)
            g_excluded++;
        if (strncmp(line, "# mission ", 10) == 0)
            mission_seen = 1;
        if (strncmp(line, "# mission start ", 16) == 0)
            item_kind = mission_item_kind(line + 16);
        /* G1: a turn change between the two states mixes turn-start effects
         * (fire, environment, emerging Vek) into the first enemy attack */
        if (strncmp(line, "# turn ", 7) == 0)
            turn_seen = 1;
        if (strncmp(line, "targeted ", 9) == 0) {
            read_targets(line, &t_after);
            if (after_pending) {
                after_pending = 0;
                int ran = 0, any = 0;
                for (int i = 0; i < nq; i++)
                    if (targeted(&t_before, qrows[i].x, qrows[i].y)) {
                        any = 1;
                        ran |= !targeted(&t_after, qrows[i].x, qrows[i].y);
                    }
                if (any && ran) {
                    e_attacks++;
                    if (gc_apply_effect(&g_pred, qrows, nq) == GC_FX_UNVERIFIED)
                        unverified++;
                    int ok0 = e_ok;
                    judge(path, enemy_turn_start ? "enemy_turnstart" : "enemy", frame, &g_before, &g_pred, &g_old,
                          &g_old, &e_ok, &unexpected);
                    if (enemy_turn_start) {
                        ts_n++;
                        ts_ok += e_ok - ok0;
                    }
                }
            }
        }
        if (strncmp(line, "act ", 4) == 0) {
            char skill[64];
            int x1, y1, x2, y2, nfx = 0, nqfx = 0;
            pending = sscanf(line, "act %ld %ld %63s %d %d %d %d %d %d", &frame, &pawn, skill, &x1, &y1, &x2, &y2,
                             &nfx, &nqfx) == 9 &&
                      strcmp(skill, "-") != 0;
            is_case = pending && strncmp(skill, "Case_", 5) == 0;
            if (pending) {
                snprintf(g_skill, sizeof g_skill, "%s", skill);
                g_x1 = x1;
                g_y1 = y1;
            }
            nrows = 0;
            nq = 0;
        } else if (strncmp(line, "qfx ", 4) == 0 && nq < 256) {
            int v[10];
            if (sscanf(line, "qfx %d %d %d %d %d %d %d %d %d %d", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6],
                       &v[7], &v[8], &v[9]) == 10) {
                GcDamage d = { (int8_t)v[0], (int8_t)v[1], (int16_t)v[2], (int8_t)v[3], (int8_t)v[4],
                               (int8_t)v[5], (int8_t)v[6], (int8_t)v[7], (int8_t)v[8], (int16_t)v[9], 0, { 0, 0 }, { 0, 0 }, 0, 0, 0 };
                qrows[nq++] = d;
            }
        } else if (strncmp(line, "fx ", 3) == 0 && nrows < 256) {
            int v[10];
            if (sscanf(line, "fx %d %d %d %d %d %d %d %d %d %d", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6],
                       &v[7], &v[8], &v[9]) == 10) {
                GcDamage d = { (int8_t)v[0], (int8_t)v[1], (int16_t)v[2], (int8_t)v[3], (int8_t)v[4],
                               (int8_t)v[5], (int8_t)v[6], (int8_t)v[7], (int8_t)v[8], (int16_t)v[9], 0, { 0, 0 }, { 0, 0 }, 0, 0, 0 };
                rows[nrows++] = d;
            }
        }
        pos += n + 1;
    }
    int missing = 0;
    for (int i = 0; i < g_exc_n; i++)
        if (!g_exc_hit[i]) {
            missing++;
            fprintf(stderr, "%s: exception for frame %ld did not occur\n", path, g_exc[i]);
        }
    printf("%s: %d mech attacks (%d match), %d enemy attacks (%d match), %d test cases (%d match), "
           "%d known exceptions, %d unverified, %d across a mission change, %d enemy at a turn start (%d match), "
           "%d spawn only, %d grid defense\n",
           path, attacks, ok, e_attacks, e_ok, c_cases, c_ok, g_exc_n, unverified, skipped, ts_n, ts_ok,
           g_spawn_only - sp0, g_grid_defense - gd0);
    CHECK_EQ(unexpected, 0);
    CHECK_EQ(missing, 0);
    free(text);
}

TEST(healing_row_takes_acid_and_ice) /* H3; PL3 */
{
    board(3, 1);
    put(1, 0, 0, 2, 1, GC_PAWN_MECH | GC_PAWN_ACID | GC_PAWN_FROZEN | GC_PAWN_FIRE);
    gc_pawn_find(&g_st, 1)->max_health = 2;
    tile(0, 0)->flags = GC_TILE_FROZEN | GC_TILE_FIRE;
    GcDamage r = row(0, 0, -1, 4);
    gc_apply_effect(&g_st, &r, 1);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->health, 2);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->flags & (GC_PAWN_ACID | GC_PAWN_FROZEN), 0);
    CHECK_EQ(tile(0, 0)->flags & GC_TILE_FROZEN, 0);
    CHECK(gc_pawn_find(&g_st, 1)->flags & GC_PAWN_FIRE); /* its burning tile */
    tile(0, 0)->flags = 0;
    gc_apply_effect(&g_st, &r, 1);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->flags & GC_PAWN_FIRE, 0); /* on another tile it goes (labdiff 2026-12-25) */
}

/* labdiff 2026-12-25: tools/vm/labdiff.py, the same 360 cases in the game */
TEST(a_shield_row_shields_before_its_damage) /* S9 */
{
    board(3, 1);
    put(1, 0, 0, 3, 6, 0);
    GcDamage r = row(0, 0, 2, 1);
    r.shield = 1;
    gc_apply_effect(&g_st, &r, 1);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->health, 3);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->flags & GC_PAWN_SHIELD, 0);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->pos.x, 1);
    tile(2, 0)->terrain = 4;
    tile(2, 0)->health = 2;
    r = row(2, 0, 1, 4);
    r.shield = 1;
    gc_apply_effect(&g_st, &r, 1);
    CHECK_EQ(tile(2, 0)->health, 2);
    CHECK_EQ(tile(2, 0)->flags & GC_TILE_SHIELD, 0);
}

TEST(a_shield_keeps_acid_off_the_unit) /* A3f */
{
    board(2, 1);
    put(1, 0, 0, 3, 6, GC_PAWN_SHIELD);
    tile(0, 0)->flags = GC_TILE_FIRE;
    GcDamage r = row(0, 0, 0, 4);
    r.acid = 1;
    gc_apply_effect(&g_st, &r, 1);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->flags & (GC_PAWN_ACID | GC_PAWN_SHIELD), GC_PAWN_SHIELD);
    CHECK_EQ(tile(0, 0)->flags & (GC_TILE_ACID | GC_TILE_FIRE), GC_TILE_ACID);
}

TEST(a_shield_keeps_the_acid_of_a_tile_off) /* A4g */
{
    for (int k = 0; k < 3; k++) { /* no shield; a shield; the hit breaks it first */
        board(2, 1);
        put(1, 0, 0, 3, 6, k ? GC_PAWN_SHIELD : 0);
        tile(1, 0)->flags = GC_TILE_ACID;
        GcDamage r = row(0, 0, k == 2, 1);
        gc_apply_effect(&g_st, &r, 1);
        const GcPawn *p = gc_pawn_find(&g_st, 1);
        CHECK_EQ(p->pos.x, 1);
        CHECK_EQ((p->flags & GC_PAWN_ACID) != 0, k != 1);
        CHECK_EQ(tile(1, 0)->flags & GC_TILE_ACID, k == 1 ? GC_TILE_ACID : 0);
    }
}

TEST(two_hits_at_one_instant_push_once) /* D21: Brute_TC_Ricochet, both shots on one unit */
{
    for (int now = 0; now < 2; now++) {
        board(4, 1);
        put(1, 0, 0, 3, 6, 0);
        GcDamage r[2] = { row(0, 0, 1, 1), row(0, 0, 1, 1) };
        r[1].now = (int8_t)now;
        gc_apply_effect(&g_st, r, 2);
        CHECK_EQ(gc_pawn_find(&g_st, 1)->pos.x, 1);
        CHECK_EQ(gc_pawn_find(&g_st, 1)->health, now ? 1 : 2);
    }
    /* the first hit and its bump kill it: one bump */
    board(2, 1);
    put(1, 0, 0, 2, 6, 0);
    put(2, 1, 0, 3, 6, 0);
    GcDamage r[2] = { row(0, 0, 1, 1), row(0, 0, 1, 1) };
    r[1].now = 1;
    gc_apply_effect(&g_st, r, 2);
    CHECK_EQ(gc_pawn_find(&g_st, 2)->health, 2);
}

/* D15c: Ranged_Crack, the far rocket first: a Vek that it killed and that could not go away still blocks a push less than 0.2 s later */
TEST(a_fresh_body_blocks)
{
    for (int k = 0; k < 5; k++) { /* 0.15 s; not known; two gaps of 0.15 s; free ground behind; Force Amp */
        board(6, 1);
        put(1, 1, 0, 5, 6, 0);
        put(2, 2, 0, 1, 6, 0);
        if (k == 4)
            put(3, 5, 0, 3, 1, GC_PAWN_MECH | GC_PAWN_FORCE_AMP);
        tile(3, 0)->terrain = k == 3 ? 0 : 4;
        tile(3, 0)->health = 2;
        GcDamage r[3] = { row(2, 0, 1, 1), row(4, 0, 0, 4), row(1, 0, 0, 1) };
        r[1].soon = k == 2 ? 16 : 1;
        r[2].soon = k == 1 ? 0 : 16;
        gc_apply_effect(&g_st, r, 3);
        int blocks = k == 0 || k == 4;
        CHECK_EQ(gc_pawn_find(&g_st, 1)->pos.x, blocks ? 1 : 2);
        CHECK_EQ(gc_pawn_find(&g_st, 1)->health, k == 4 ? 3 : blocks ? 4 : 5);
    }
}

TEST(a_drowned_unit_does_not_block) /* M12c */
{
    board(2, 1);
    put(1, 0, 0, 5, 6, GC_PAWN_MASSIVE);
    put(2, 1, 0, 3, 6, 0);
    tile(1, 0)->terrain = 5;
    tile(1, 0)->health = 2;
    GcDamage r[2] = { row(1, 0, 0, 4), row(0, 0, 0, 1) };
    r[0].fire = 1;
    gc_apply_effect(&g_st, r, 2);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->pos.x, 1);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->health, 5);
}

TEST(a_pushed_body_takes_the_acid_along) /* A3g */
{
    board(2, 1);
    put(1, 0, 0, 1, 6, 0);
    GcDamage r = row(0, 0, 1, 1);
    r.acid = 1;
    gc_apply_effect(&g_st, &r, 1);
    CHECK_EQ(tile(0, 0)->flags & GC_TILE_ACID, 0);
    CHECK_EQ(tile(1, 0)->flags & GC_TILE_ACID, GC_TILE_ACID);
}

TEST(melted_ice_puts_out_a_unit_that_stays) /* F4b, F4c */
{
    for (int push = 0; push < 2; push++) {
        board(2, 1);
        put(1, 0, 0, 5, 6, GC_PAWN_MASSIVE);
        tile(0, 0)->terrain = 5;
        tile(0, 0)->health = 2;
        tile(0, 0)->flags = GC_TILE_SMOKE | GC_TILE_ACID;
        GcDamage r = row(0, 0, 0, push ? 1 : 4);
        r.fire = 1;
        gc_apply_effect(&g_st, &r, 1);
        CHECK_EQ(tile(0, 0)->terrain, 3);
        CHECK_EQ(tile(0, 0)->flags & (GC_TILE_SMOKE | GC_TILE_ACID | GC_TILE_FIRE), 0);
        CHECK_EQ(gc_pawn_find(&g_st, 1)->pos.x, push);
        CHECK_EQ(gc_pawn_find(&g_st, 1)->flags & GC_PAWN_FIRE, push ? GC_PAWN_FIRE : 0);
    }
}

TEST(no_ice_on_lava) /* Z15 */
{
    board(2, 1);
    tile(0, 0)->terrain = 3;
    gc_set_lava(&g_st, (GcPoint){ 0, 0 }, 1);
    put(1, 0, 0, 2, 6, GC_PAWN_FLYING);
    GcDamage r = row(0, 0, 0, 4);
    r.frozen = 1;
    gc_apply_effect(&g_st, &r, 1);
    CHECK_EQ(tile(0, 0)->terrain, 3);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->flags & GC_PAWN_FROZEN, 0);
}

TEST(crack_takes_one_more_after_damage) /* D20 */
{
    board(2, 1);
    for (int x = 0; x < 2; x++) {
        tile(x, 0)->terrain = x ? 5 : 4;
        tile(x, 0)->health = 2;
        GcDamage r = row(x, 0, 1, 4);
        r.crack = 1;
        gc_apply_effect(&g_st, &r, 1);
    }
    CHECK_EQ(tile(0, 0)->terrain, 2);
    CHECK_EQ(tile(1, 0)->terrain, 3);
}

TEST(sand_smoke_removed_by_its_row) /* Z14 */
{
    board(1, 1);
    tile(0, 0)->terrain = 7;
    GcDamage r = row(0, 0, 1, 4);
    r.smoke = 2;
    gc_apply_effect(&g_st, &r, 1);
    CHECK_EQ(tile(0, 0)->terrain, 0);
    CHECK_EQ(tile(0, 0)->flags & GC_TILE_SMOKE, 0);
}

TEST(repair_heals) /* H1: Skill_Repair's row: damage -1, fire and acid EFFECT_REMOVE (2) */
{
    board(4, 4);
    GcPawn *m = put(1, 1, 1, 1, GC_TEAM_PLAYER, GC_PAWN_MECH | GC_PAWN_FIRE | GC_PAWN_ACID);
    m->max_health = 3;
    tile(1, 1)->flags = GC_TILE_FIRE; /* the tile's fire goes too (corpus: 38 of 38) */
    GcDamage r = row(1, 1, -1, 4);
    r.fire = 2;
    r.acid = 2;
    gc_apply_effect(&g_st, &r, 1);
    m = gc_pawn_find(&g_st, 1);
    CHECK_EQ(m->health, 2);
    CHECK_EQ(m->flags & (GC_PAWN_FIRE | GC_PAWN_ACID), 0);
    CHECK_EQ(tile(1, 1)->flags & GC_TILE_FIRE, 0);
    gc_apply_effect(&g_st, &r, 1);
    gc_apply_effect(&g_st, &r, 1); /* not above the max */
    CHECK_EQ(gc_pawn_find(&g_st, 1)->health, 3);
    /* H2: a repair in smoke or water does nothing (corpus: 0 of 48 healed) */
    m = gc_pawn_find(&g_st, 1);
    m->health = 1;
    m->flags |= GC_PAWN_ACTIVE;
    tile(1, 1)->flags = GC_TILE_SMOKE;
    gc_mech_attack(&g_st, 1, &r, 1);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->health, 1);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->flags & GC_PAWN_ACTIVE, 0);
    tile(1, 1)->flags = 0;
    tile(1, 1)->terrain = 3;
    gc_mech_attack(&g_st, 1, &r, 1);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->health, 1);
    tile(1, 1)->terrain = 0;
    gc_mech_attack(&g_st, 1, &r, 1);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->health, 2);
}

TEST(destroyed_structure_stays) /* M1: a structure stays terrain 1 at 0 health; a building becomes rubble */
{
    board(4, 4);
    for (int x = 1; x <= 2; x++) {
        tile(x, 1)->flags = GC_TILE_BUILDING;
        tile(x, 1)->terrain = 1;
        tile(x, 1)->health = 1;
    }
    g_st.structures = (uint64_t)1 << (1 * GC_BOARD_MAX + 2); /* (2, 1) */
    GcDamage r[2] = { row(1, 1, 1, 4), row(2, 1, 1, 4) };
    gc_apply_effect(&g_st, r, 2);
    CHECK(tile(1, 1)->terrain == 2 && !(tile(1, 1)->flags & GC_TILE_BUILDING));
    CHECK(tile(2, 1)->terrain == 1 && (tile(2, 1)->flags & GC_TILE_BUILDING) && tile(2, 1)->health == 0);
    /* the state text keeps the mask */
    char text[8192];
    gc_state_write(&g_st, text, sizeof text);
    CHECK(strstr(text, "structure 2 1\n") != NULL);
}

TEST(placed_freeze_mine) /* M1: a row with sItem Freeze_Mine places the mine and sets the kind */
{
    board(4, 4);
    GcDamage r = row(1, 2, 0, 4);
    r.item = GC_ITEM_FREEZE;
    gc_apply_effect(&g_st, &r, 1);
    CHECK(tile(1, 2)->flags & GC_TILE_ITEM);
    CHECK_EQ(g_st.item_kind, GC_ITEM_FREEZE);
}

TEST(pushed_off_new_fire_burns) /* F5 (M1): fire + push on a pawn: it burns at its new tile */
{
    board(4, 4);
    put(5, 1, 1, 3, GC_TEAM_ENEMY, 0);
    put(6, 2, 2, 3, GC_TEAM_PLAYER, GC_PAWN_MECH | GC_PAWN_FIRE_IMMUNE);
    GcDamage r[2] = { row(1, 1, 0, 1), row(2, 2, 0, 1) }; /* push right */
    r[0].fire = 1;
    r[1].fire = 1;
    gc_apply_effect(&g_st, r, 2);
    const GcPawn *v = gc_pawn_find(&g_st, 5);
    CHECK(v->pos.x == 2 && v->pos.y == 1 && (v->flags & GC_PAWN_FIRE));
    CHECK(!(gc_pawn_find(&g_st, 6)->flags & GC_PAWN_FIRE)); /* fire immune */
}

TEST(lava_reads_as_water) /* M1: iTerrain 14 (lava) is terrain 3 in the recorded states */
{
    board(4, 4);
    GcDamage r = row(1, 1, 0, 4);
    r.terrain = 14;
    gc_apply_effect(&g_st, &r, 1);
    CHECK_EQ(tile(1, 1)->terrain, 3);
}

TEST(pod_falls_into_new_chasm) /* P9 (measured: 10 of 10 in the corpus): a chasm row on a pod tile ends the pod */
{
    board(4, 4);
    tile(1, 1)->flags |= GC_TILE_POD;
    GcDamage r = row(1, 1, 0, 4);
    r.terrain = 9;
    gc_apply_effect(&g_st, &r, 1);
    CHECK_EQ(tile(1, 1)->terrain, 9);
    CHECK_EQ(tile(1, 1)->flags & GC_TILE_POD, 0);
}

TEST(damage_destroys_a_pod) /* P10 (corpus: 7 of 7): damage on an empty pod tile ends the pod; no damage keeps it */
{
    board(4, 4);
    tile(1, 1)->flags |= GC_TILE_POD;
    tile(2, 1)->flags |= GC_TILE_POD;
    GcDamage hit = row(1, 1, 1, 4), push = row(2, 1, 0, 4);
    gc_apply_effect(&g_st, &hit, 1);
    gc_apply_effect(&g_st, &push, 1);
    CHECK_EQ(tile(1, 1)->flags & GC_TILE_POD, 0);
    CHECK(tile(2, 1)->flags & GC_TILE_POD);
}

TEST(pod_gone_in_water_and_under_new_units) /* P11, P12 (corpus 0600 to 0738): water 21 of 21, a building row
                                                1 of 1, a unit made on the tile 10 of 10 */
{
    board(4, 4);
    tile(1, 1)->flags |= GC_TILE_POD;
    tile(2, 1)->flags |= GC_TILE_POD;
    tile(3, 1)->flags |= GC_TILE_POD;
    GcDamage w = row(1, 1, 0, 4), b = row(2, 1, 0, 4);
    w.terrain = 3;
    b.terrain = 1;
    gc_apply_effect(&g_st, &w, 1);
    gc_apply_effect(&g_st, &b, 1);
    CHECK_EQ(tile(1, 1)->flags & GC_TILE_POD, 0);
    CHECK_EQ(tile(2, 1)->flags & GC_TILE_POD, 0);
    put(40, 3, 1, 2, GC_TEAM_PLAYER, 0); /* a Wall a weapon made */
    gc_arrive_item(&g_st, 40);
    CHECK_EQ(tile(3, 1)->flags & GC_TILE_POD, 0);
}

TEST(boost_psion_queued) /* PN3: a queued attack of another Vek does 1 more while the Raging Psion lives */
{
    board(4, 4);
    put(1, 1, 1, 3, GC_TEAM_ENEMY, 0);
    put(2, 2, 1, 5, 1, GC_PAWN_MECH);
    put(3, 0, 3, 2, GC_TEAM_ENEMY, 0)->psion = GC_PSION_BOOST;
    GcDamage r = row(2, 1, 1, 4);
    gc_queued_attack(&g_st, 1, &r, 1);
    CHECK_EQ(gc_pawn_find(&g_st, 2)->health, 3);
    gc_queued_attack(&g_st, 1, &r, 1); /* not used up */
    CHECK_EQ(gc_pawn_find(&g_st, 2)->health, 1);
    gc_pawn_find(&g_st, 2)->health = 5;
    gc_queued_attack(&g_st, 3, &r, 1); /* not the psion itself */
    CHECK_EQ(gc_pawn_find(&g_st, 2)->health, 4);
    gc_pawn_find(&g_st, 3)->health = 0;
    gc_queued_attack(&g_st, 1, &r, 1);
    CHECK_EQ(gc_pawn_find(&g_st, 2)->health, 3);
}

TEST(grid_defense) /* G1: a marked row is resisted; in play a roll with grid_defense percent */
{
    board(4, 4);
    tile(2, 2)->flags = GC_TILE_BUILDING;
    tile(2, 2)->terrain = 1;
    tile(2, 2)->health = 2;
    g_st.power = 5;
    GcDamage r = row(2, 2, 1, 4);
    r.resisted = 1;
    gc_apply_effect(&g_st, &r, 1);
    CHECK(tile(2, 2)->health == 2 && g_st.power == 5);
    CHECK(g_st.nresist == 1 && g_st.resist[0].x == 2 && g_st.resist[0].y == 2); /* the screen's log */
    r.resisted = 0;
    g_st.grid_defense = 100; /* always */
    gc_apply_effect(&g_st, &r, 1);
    CHECK(tile(2, 2)->health == 2 && g_st.power == 5);
    g_st.grid_defense = 0;
    gc_apply_effect(&g_st, &r, 1);
    CHECK(tile(2, 2)->health == 1 && g_st.power == 4);
    CHECK_EQ(g_st.nresist, 0);
    /* G1b: a unit pushed into the building: the same roll; the unit is hurt */
    GcPawn *p = put(1, 1, 2, 5, GC_TEAM_ENEMY, 0);
    r = row(1, 2, 0, 1);
    g_st.grid_defense = 100;
    gc_apply_effect(&g_st, &r, 1);
    CHECK(tile(2, 2)->health == 1 && g_st.power == 4 && p->health == 4);
    CHECK(g_st.nresist == 1 && g_st.resist[0].x == 2 && g_st.resist[0].y == 2);
    tile(2, 2)->flags |= GC_TILE_SHIELD; /* PV1b: the shield is first */
    gc_apply_effect(&g_st, &r, 1);
    CHECK(!(tile(2, 2)->flags & GC_TILE_SHIELD) && tile(2, 2)->health == 1 && g_st.nresist == 0);
    g_st.grid_defense = 0;
    gc_apply_effect(&g_st, &r, 1);
    CHECK(tile(2, 2)->health == 0 && g_st.power == 3 && p->health == 2);
    /* and an explosion beside a building */
    tile(2, 2)->flags = GC_TILE_BUILDING, tile(2, 2)->terrain = 1, tile(2, 2)->health = 1;
    put(9, 3, 0, 2, GC_TEAM_ENEMY, GC_PAWN_LEADER_EXPLODE);
    r = row(1, 2, 9, 4);
    g_st.grid_defense = 100;
    gc_apply_effect(&g_st, &r, 1);
    CHECK(!gc_pawn_find(&g_st, 1) && tile(2, 2)->health == 1 && g_st.power == 3 && g_st.nresist == 1);
    r = row(2, 2, 1000, 4); /* G1c: DAMAGE_DEATH */
    gc_apply_effect(&g_st, &r, 1);
    CHECK(tile(2, 2)->health == 1 && g_st.power == 3 && g_st.nresist == 1);
    g_st.grid_defense = 0;
    gc_apply_effect(&g_st, &r, 1);
    CHECK(tile(2, 2)->health == 0 && g_st.power == 2);
}

int main(int argc, char **argv)
{
    RUN(damage_and_death);
    RUN(storm_generator_smoke);
    RUN(storm_before_regeneration);
    RUN(vek_hormones);
    RUN(acid_flyer_death_drops_acid);
    RUN(acid_death_with_armor_psion);
    RUN(smoke_on_buildings_and_mountains);
    RUN(acid_on_sand);
    RUN(fire_on_mountain_rubble_ice);
    RUN(freeze_mountain);
    RUN(wreck_not_flying);
    RUN(fire_immune_mech_fire_row);
    RUN(teleport_swap);
    RUN(flip_queued_attack);
    RUN(mech_damage_count);
    RUN(death_row_with_sand);
    RUN(deadly_hit_reaches_the_tile);
    RUN(repair_heals);
    RUN(healing_row_takes_acid_and_ice);
    RUN(boost_psion_queued);
    RUN(grid_defense);
    RUN(lava_reads_as_water);
    RUN(pushed_off_new_fire_burns);
    RUN(placed_freeze_mine);
    RUN(destroyed_structure_stays);
    RUN(push_moves_one_tile_edge_does_nothing);
    RUN(movement_row_moves_the_pawn);
    RUN(terrain_rows);
    RUN(bump_into_pawn_and_mountain);
    RUN(push_onto_a_pod);
    RUN(strange_object);
    RUN(force_amp_bump);
    RUN(terrain_damage);
    RUN(buildings_and_grid_power);
    RUN(drowning);
    RUN(health_psion_death);
    RUN(two_health_psions);
    RUN(move_onto_a_living_unit);
    RUN(death_damage_goes_through);
    RUN(killed_pawn_is_still_pushed);
    RUN(corpse_stays_at_zero_health);
    RUN(damage_zero_spares_buildings);
    RUN(pushed_into_chasm);
    RUN(mines);
    RUN(repair_platform);
    RUN(pushed_onto_a_dead_acid_vek);
    RUN(blast_before_the_second_push);
    RUN(vek_mites_leave);
    RUN(vek_mites_stay);
    RUN(new_psions);
    RUN(no_bonus_for_minor_units);
    RUN(leap_onto_a_freeze_mine);
    RUN(armor_psion_killed_by_the_same_effect);
    RUN(armor_does_not_save_a_shield);
    RUN(crack_and_fire_clear_the_tile);
    RUN(no_move_onto_a_standing_building);
    RUN(blocked_spawn_breaks_a_shield);
    RUN(acid_flyer_wreck_in_water);
    RUN(acid_kill_on_ice);
    RUN(unpushable_pawn);
    RUN(blast_psion_explosion);
    RUN(armor_psion_reduces_weapon_damage_not_bumps);
    RUN(own_armor_reduces_weapon_damage_not_bumps);
    RUN(frozen_pawn_thaws_instead_of_damage);
    RUN(ice_takes_a_mountains_hit);
    RUN(destroyed_mech_stays);
    RUN(ice_cracks_then_becomes_water);
    RUN(fire_rows);
    RUN(fire_from_pushes_and_burning_forest);
    RUN(smoke_acid_freeze_rows);
    RUN(frozen_building_thaws);
    RUN(freeze_building);
    RUN(killed_unit_is_moved_with_its_acid);
    RUN(pushed_wreck_bumps);
    RUN(destroyed_mech_still_jumps);
    RUN(fire_against_ice_acid_and_mines);
    RUN(fire_boost_mech_on_a_forest);
    RUN(explosions_go_on);
    RUN(ice_on_a_shield_and_hit_on_a_frozen_wreck);
    RUN(freeze_mine_ends_the_fire);
    RUN(pushed_off_the_new_chasm);
    RUN(new_chasm_keeps_smoke_only);
    RUN(ice_breaks_under_a_unit);
    RUN(burning_dead_unit_lights_a_forest);
    RUN(healing_row_revives_a_wreck);
    RUN(grid_defense_resists_ice_and_wrecks_freeze);
    RUN(fire_absorb_row);
    RUN(leaves_its_new_chasm_by_a_charge);
    RUN(fire_ends_smoke_everywhere);
    RUN(a_flyer_burns_on_over_new_water);
    RUN(fire_on_a_building);
    RUN(acid_puts_fire_out);
    RUN(acid_on_building_and_rubble);
    RUN(acid_pawn_takes_double_damage_and_leaves_acid);
    RUN(run19_cases);
    RUN(run20_cases);
    RUN(run21_cases);
    RUN(run22_cases);
    RUN(run24_cases);
    RUN(corpse_blocks_push);
    RUN(push_moves_a_wreck);
    RUN(push_moves_a_wreck_into_water_and_a_chasm);
    RUN(push_moves_a_wreck_onto_ice_not_onto_a_wreck);
    RUN(hit_on_cracked_ground_ends_the_spawn_mark);
    RUN(frozen_wreck_takes_its_ice_along);
    RUN(water_breaks_a_massive_flyers_ice);
    RUN(freezing_makes_cracked_ice_whole);
    RUN(acid_row_that_kills_a_unit_with_a_body);
    RUN(fire_melts_acid_ice_to_clean_water);
    RUN(burning_forest_and_a_mech_that_leaves_it);
    RUN(acid_body_lands_before_the_next_explosion);
    RUN(hit_on_cracked_ground_makes_a_chasm);
    RUN(burrower_hit_goes_off_board);
    RUN(crack_row_cracks_the_ground);
    RUN(freeze_leaves_snow_until_fire);
    RUN(acid_and_water);
    RUN(lava_burns_and_takes_no_acid);
    RUN(lava_rows_make_lava_everywhere);
    RUN(acid_row_on_a_wreck_and_drops);
    RUN(burning_unit_sets_a_forest_on_fire);
    RUN(smoke_puts_a_units_fire_out);
    RUN(teleport_pads);
    RUN(pods_blasts_and_acid);
    RUN(burrower_and_the_health_psion);
    RUN(freeze_ends_fire_and_a_resisted_hit_thaws);
    RUN(new_sand_on_acid_and_damaged_freeze_mine);
    RUN(destroyed_mech_is_not_active);
    RUN(run29_cases);
    RUN(acid_body_destroys_forest);
    RUN(shielded_building);
    RUN(smoke_and_ice_end_webs);
    RUN(run32_cases);
    RUN(unverified_cases);
    RUN(pod_falls_into_new_chasm);
    RUN(damage_destroys_a_pod);
    RUN(auto_shields);
    RUN(tyrant_hits_the_players_units);
    RUN(critical_shields);
    RUN(stabilizers);
    RUN(smoke_repairs_mechs);
    RUN(psionic_receiver);
    RUN(networked_shielding);
    RUN(void_shocker);
    RUN(pod_gone_in_water_and_under_new_units);
    RUN(fire_thaws_an_absorber);
    RUN(shield_taken_away);
    RUN(a_shield_row_shields_before_its_damage);
    RUN(a_shield_keeps_acid_off_the_unit);
    RUN(two_hits_at_one_instant_push_once);
    RUN(a_fresh_body_blocks);
    RUN(a_shield_keeps_the_acid_of_a_tile_off);
    RUN(a_drowned_unit_does_not_block);
    RUN(a_pushed_body_takes_the_acid_along);
    RUN(melted_ice_puts_out_a_unit_that_stays);
    RUN(no_ice_on_lava);
    RUN(crack_takes_one_more_after_damage);
    RUN(sand_smoke_removed_by_its_row);
    test_current = "effect_fixtures";
    for (int i = 1; i < argc; i++)
        check_fixture(argv[i]);
    printf("tier A (unaltered play): %d judged, %d match, %d listed; tier B (recorder acted): %d judged, %d match, "
           "%d listed; %d forbidden commanded attacks excluded; %d mech rows not from the mech's tile; "
           "%d grid defense; %d spawn only\n",
           g_tier_n[0], g_tier_ok[0], g_tier_listed[0], g_tier_n[1], g_tier_ok[1], g_tier_listed[1], g_excluded,
           g_not_own, g_grid_defense, g_spawn_only);
    return test_report();
}
