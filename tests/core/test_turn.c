/* Tests for core/gc_turn.c: one test per rule. */
#include "../test.h"
#include "gc_turn.h"

static GcState g_st;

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

static unsigned flags(int32_t id)
{
    const GcPawn *p = gc_pawn_find(&g_st, id);
    return p ? p->flags : 0xffffffffu;
}

static void board(void)
{
    gc_state_init(&g_st, 4, 4, 1);
    g_st.team = GC_TEAM_ENEMY; /* the deployment is in the enemy turn 0 */
}

TEST(deployment_end) /* T1 */
{
    board();
    put(0, -1, -1, 3, GC_TEAM_PLAYER, GC_PAWN_MECH | GC_PAWN_ACTIVE);
    put(10, 2, 2, 3, GC_TEAM_ENEMY, 0);
    put(11, 3, 3, 1, GC_TEAM_PLAYER, 0); /* a mission unit */
    put(12, 3, 2, 1, GC_TEAM_ENEMY, GC_PAWN_NEUTRAL);
    put(13, 3, 1, 0, GC_TEAM_ENEMY, GC_PAWN_DEAD);
    CHECK_EQ(gc_deploy(&g_st, 0, (GcPoint){ 1, 1 }), GC_TURN_OK);
    CHECK_EQ(gc_deploy(&g_st, 0, (GcPoint){ 4, 1 }), GC_TURN_BAD_INPUT);
    { /* onto another mech: the two change places */
        static GcState two;
        two = g_st;
        GcPawn *o = &two.pawns[two.pawn_count++];
        *o = *gc_pawn_find(&two, 0);
        o->id = 77;
        o->flags |= GC_PAWN_MECH;
        o->pos = (GcPoint){ -1, -1 };
        gc_pawn_find(&two, 0)->flags |= GC_PAWN_MECH;
        CHECK_EQ(gc_deploy(&two, 77, (GcPoint){ 1, 1 }), GC_TURN_OK);
        CHECK_EQ(gc_pawn_find(&two, 77)->pos.x, 1);
        CHECK_EQ(gc_pawn_find(&two, 0)->pos.x, -1);
    }
    CHECK_EQ(gc_end_deployment(&g_st), GC_TURN_OK);
    CHECK_EQ(flags(0), GC_PAWN_MECH);
    CHECK_EQ(flags(10), 0);
    CHECK_EQ(gc_start_turn(&g_st, 0, GC_TEAM_ENEMY), GC_TURN_OK); /* T4 */
    CHECK_EQ(flags(10), GC_PAWN_ACTIVE);
    CHECK_EQ(flags(11), 0);
    CHECK_EQ(flags(12), GC_PAWN_NEUTRAL); /* neutral and dead pawns stay inactive */
    CHECK_EQ(flags(13), GC_PAWN_DEAD);
}

TEST(neutral_unit_active_in_the_enemy_phase) /* T4b */
{
    board();
    put(20, 2, 2, 2, GC_TEAM_PLAYER, GC_PAWN_NEUTRAL | GC_PAWN_ENEMY_ACTIVE); /* a train */
    put(21, 3, 3, 2, GC_TEAM_PLAYER, GC_PAWN_NEUTRAL);                        /* a bomb */
    put(22, 1, 1, 0, GC_TEAM_PLAYER, GC_PAWN_NEUTRAL | GC_PAWN_ENEMY_ACTIVE | GC_PAWN_DEAD);
    CHECK_EQ(gc_start_turn(&g_st, 1, GC_TEAM_PLAYER), GC_TURN_OK);
    CHECK_EQ(flags(20), GC_PAWN_NEUTRAL | GC_PAWN_ENEMY_ACTIVE); /* not in the player turn */
    CHECK_EQ(gc_start_turn(&g_st, 0, GC_TEAM_ENEMY), GC_TURN_OK); /* turn 0: no T10 step */
    CHECK_EQ(flags(20), GC_PAWN_NEUTRAL | GC_PAWN_ENEMY_ACTIVE | GC_PAWN_ACTIVE);
    CHECK_EQ(flags(21), GC_PAWN_NEUTRAL);
    CHECK_EQ(flags(22), GC_PAWN_NEUTRAL | GC_PAWN_ENEMY_ACTIVE | GC_PAWN_DEAD);
}

/* M1: an unpowered pawn (Pawn:SetPowered(false)) is not activated */
TEST(unpowered_unit_stays_inactive)
{
    board();
    put(30, 2, 2, 1, GC_TEAM_PLAYER, GC_PAWN_UNPOWERED); /* an Archive_Tank before turn 3 */
    put(31, 3, 3, 1, GC_TEAM_PLAYER, 0);
    CHECK_EQ(gc_start_turn(&g_st, 1, GC_TEAM_PLAYER), GC_TURN_OK);
    CHECK_EQ(flags(30), GC_PAWN_UNPOWERED);
    CHECK_EQ(flags(31), GC_PAWN_ACTIVE);
}

TEST(attack_ends_the_mech_turn_except_sidestep) /* T2 */
{
    board();
    g_st.team = GC_TEAM_PLAYER;
    put(0, 0, 0, 3, GC_TEAM_PLAYER, GC_PAWN_MECH | GC_PAWN_ACTIVE);
    put(1, 1, 0, 3, GC_TEAM_PLAYER, GC_PAWN_MECH | GC_PAWN_ACTIVE | GC_PAWN_SIDESTEP);
    GcDamage none = { -1, -1, 0, 4, 0, 0, 0, 0, 0, 10, 0, { 0, 0 }, { 0, 0 }, 0, 0, 0 };
    CHECK_EQ(gc_move_end(&g_st, 0, (GcPoint){ 0, 1 }), GC_TURN_OK);
    CHECK_EQ(flags(0), GC_PAWN_MECH | GC_PAWN_ACTIVE); /* a move alone keeps it active */
    CHECK_EQ(gc_mech_attack(&g_st, 0, &none, 1), GC_FX_OK);
    CHECK_EQ(flags(0), GC_PAWN_MECH);
    CHECK_EQ(gc_mech_attack(&g_st, 1, &none, 1), GC_FX_OK);
    CHECK_EQ(flags(1), GC_PAWN_MECH | GC_PAWN_ACTIVE | GC_PAWN_SIDESTEP | GC_PAWN_ATTACKED);
    CHECK_EQ(gc_move_end(&g_st, 1, (GcPoint){ 2, 0 }), GC_TURN_OK); /* the free move ends its turn */
    CHECK_EQ(flags(1), GC_PAWN_MECH | GC_PAWN_SIDESTEP);
}

TEST(leech_mech_survives_its_own_lethal_shot_with_a_kill) /* L1b, log 0741 */
{
    /* the Unstable Cannon's self-damage 2 on a 1-health leech mech: with a
       kill it comes back at 1 (no death record); without one it is destroyed */
    for (int kill = 0; kill < 2; kill++) {
        board();
        g_st.team = GC_TEAM_PLAYER;
        GcPawn *m = put(0, 0, 0, 1, GC_TEAM_PLAYER, GC_PAWN_MECH | GC_PAWN_ACTIVE | GC_PAWN_LEECH);
        m->max_health = 3;
        gc_tile(&g_st, (GcPoint){ 0, 0 })->flags |= GC_TILE_POD; /* P17: alive again, it takes the pod */
        put(1, 0, 2, kill ? 1 : 3, GC_TEAM_ENEMY, 0);
        GcDamage rows[2] = { { 0, 0, 2, 4, 0, 0, 0, 0, 0, 10, 0, { 0, 0 }, { 0, 0 }, 0, 0, 0 },
                             { 0, 2, 2, 4, 0, 0, 0, 0, 0, 10, 0, { 0, 0 }, { 0, 0 }, 0, 0, 0 } };
        gc_mech_attack(&g_st, 0, rows, 2);
        const GcPawn *a = gc_pawn_find(&g_st, 0);
        CHECK(a != NULL);
        CHECK_EQ(a->health, kill ? 1 : 0);
        CHECK_EQ((a->flags & GC_PAWN_DEAD) != 0, !kill);
        if (kill)
            CHECK_EQ(gc_tile(&g_st, (GcPoint){ 0, 0 })->flags & GC_TILE_POD, 0);
        int recorded = 0;
        for (int i = 0; i < g_st.death_count; i++)
            recorded |= g_st.deaths[i].id == 0;
        CHECK_EQ(recorded, !kill);
    }
}

TEST(revived_leech_mech_fire) /* L1f: its old fire is out; a burning tile or lava burns it */
{
    for (int k = 0; k < 3; k++) {
        board();
        g_st.team = GC_TEAM_PLAYER;
        g_st.lava = 0;
        GcTile *t = gc_tile(&g_st, (GcPoint){ 0, 0 });
        *t = (GcTile){ .terrain = k == 2 ? 3 : 0, .flags = k == 1 ? GC_TILE_FIRE : 0 };
        if (k == 2)
            gc_set_lava(&g_st, (GcPoint){ 0, 0 }, 1);
        put(0, 0, 0, 1, GC_TEAM_PLAYER,
            GC_PAWN_MECH | GC_PAWN_MASSIVE | GC_PAWN_ACTIVE | GC_PAWN_LEECH | (k ? 0 : GC_PAWN_FIRE))->max_health = 3;
        put(1, 0, 2, 1, GC_TEAM_ENEMY, 0);
        GcDamage rows[2] = { { 0, 0, 2, 4, 0, 0, 0, 0, 0, 10, 0, { 0, 0 }, { 0, 0 }, 0, 0, 0 },
                             { 0, 2, 2, 4, 0, 0, 0, 0, 0, 10, 0, { 0, 0 }, { 0, 0 }, 0, 0, 0 } };
        gc_mech_attack(&g_st, 0, rows, 2);
        CHECK_EQ(gc_pawn_find(&g_st, 0)->health, 1);
        CHECK_EQ(gc_pawn_find(&g_st, 0)->flags & GC_PAWN_FIRE, k ? GC_PAWN_FIRE : 0);
    }
    g_st.lava = 0;
}

TEST(leech_a_heals_two_per_kill) /* L1e: Passive_Leech_A, Heal = 2 */
{
    board();
    g_st.team = GC_TEAM_PLAYER;
    g_st.leech_heal = 2;
    GcPawn *m = put(0, 0, 0, 3, GC_TEAM_PLAYER, GC_PAWN_MECH | GC_PAWN_ACTIVE | GC_PAWN_LEECH);
    m->max_health = 5;
    put(1, 0, 2, 1, GC_TEAM_ENEMY, 0);
    GcDamage rows[2] = { { 0, 0, 2, 4, 0, 0, 0, 0, 0, 10, 0, { 0, 0 }, { 0, 0 }, 0, 0, 0 },
                         { 0, 2, 2, 4, 0, 0, 0, 0, 0, 10, 0, { 0, 0 }, { 0, 0 }, 0, 0, 0 } };
    gc_mech_attack(&g_st, 0, rows, 2);
    CHECK_EQ(gc_pawn_find(&g_st, 0)->health, 3); /* 3 - 2 self damage + 2 */
}

TEST(flood_of_a_broken_dam_heals) /* L1g */
{
    for (int k = 0; k < 3; k++) { /* two Vek drown; none; an attack of another turn */
        board();
        g_st.team = GC_TEAM_PLAYER;
        GcPawn *m = put(0, 0, 0, 3, GC_TEAM_PLAYER, GC_PAWN_MECH | GC_PAWN_ACTIVE | GC_PAWN_LEECH);
        m->max_health = 5;
        put(1, 2, 2, 3, GC_TEAM_ENEMY, k == 1 ? GC_PAWN_FLYING : 0);
        put(2, 2, 3, 1, GC_TEAM_ENEMY, k == 1 ? GC_PAWN_FLYING : 0);
        GcDamage hit = { 0, 0, 1, 4, 0, 0, 0, 0, 0, 10, 0, { 0, 0 }, { 0, 0 }, 0, 0, 0 };
        gc_mech_attack(&g_st, 0, &hit, 1);
        if (k == 2) {
            gc_end_player_turn(&g_st);
            g_st.team = GC_TEAM_PLAYER;
        }
        GcDamage flood[2] = { { 2, 2, 0, 4, 0, 0, 0, 0, 0, 10, 0, { 0, 0 }, { 0, 0 }, 0, 0, 0 },
                              { 2, 3, 0, 4, 0, 0, 0, 0, 0, 10, 0, { 0, 0 }, { 0, 0 }, 0, 0, 0 } };
        flood[0].terrain = flood[1].terrain = 3;
        gc_mission_effect(&g_st, flood, 2);
        CHECK_EQ(gc_pawn_find(&g_st, 0)->health, k == 0 ? 4 : 2);
    }
}

TEST(leech_heals_one_per_kill_to_the_max) /* L1c, log 0741 */
{
    for (int hp = 2; hp <= 4; hp += 2) { /* from 2: 2 - 1 + 2 = 3; from 4: capped at 4 */
        board();
        g_st.team = GC_TEAM_PLAYER;
        GcPawn *m = put(0, 0, 0, hp, GC_TEAM_PLAYER, GC_PAWN_MECH | GC_PAWN_ACTIVE | GC_PAWN_LEECH);
        m->max_health = 4;
        put(1, 0, 2, 1, GC_TEAM_ENEMY, 0);
        put(2, 2, 2, 1, GC_TEAM_ENEMY, 0);
        GcDamage rows[3] = { { 0, 0, 1, 4, 0, 0, 0, 0, 0, 10, 0, { 0, 0 }, { 0, 0 }, 0, 0, 0 },
                             { 0, 2, 2, 4, 0, 0, 0, 0, 0, 10, 0, { 0, 0 }, { 0, 0 }, 0, 0, 0 },
                             { 2, 2, 2, 4, 0, 0, 0, 0, 0, 10, 0, { 0, 0 }, { 0, 0 }, 0, 0, 0 } };
        CHECK_EQ(gc_mech_attack(&g_st, 0, rows, 3), GC_FX_OK);
        CHECK_EQ(gc_pawn_find(&g_st, 0)->health, hp == 2 ? 3 : 4);
        CHECK_EQ(g_st.leeched, hp == 2 ? 2 : 1); /* the screen's log */
    }
}

TEST(leech_does_not_count_the_health_psions_side_kills) /* L1d, log 0741 */
{
    board();
    g_st.team = GC_TEAM_PLAYER;
    GcPawn *m = put(0, 0, 0, 1, GC_TEAM_PLAYER, GC_PAWN_MECH | GC_PAWN_ACTIVE | GC_PAWN_LEECH);
    m->max_health = 4;
    put(1, 0, 2, 1, GC_TEAM_ENEMY, GC_PAWN_LEADER_HEALTH); /* the psion */
    put(2, 3, 3, 1, GC_TEAM_ENEMY, 0);                     /* at 1 with its +1: dies with it */
    GcDamage row = { 0, 2, 2, 4, 0, 0, 0, 0, 0, 10, 0, { 0, 0 }, { 0, 0 }, 0, 0, 0 };
    gc_mech_attack(&g_st, 0, &row, 1);
    const GcPawn *o = gc_pawn_find(&g_st, 2);
    CHECK(!o || o->health <= 0);
    CHECK_EQ(gc_pawn_find(&g_st, 0)->health, 2); /* +1: the psion only */
}

TEST(tile_at_the_end_of_a_move) /* T8 */
{
    board();
    GcTile *t;
    put(0, 0, 0, 3, GC_TEAM_PLAYER, GC_PAWN_MECH);
    put(1, 0, 1, 3, GC_TEAM_PLAYER, GC_PAWN_MECH | GC_PAWN_FIRE_IMMUNE);
    put(2, 0, 2, 3, GC_TEAM_ENEMY, GC_PAWN_FLYING);
    put(3, 0, 3, 3, GC_TEAM_ENEMY, 0);
    gc_tile(&g_st, (GcPoint){ 1, 0 })->flags = GC_TILE_FIRE | GC_TILE_POD;
    gc_tile(&g_st, (GcPoint){ 1, 1 })->flags = GC_TILE_FIRE;
    t = gc_tile(&g_st, (GcPoint){ 1, 2 });
    t->terrain = 3;
    t->flags = GC_TILE_ACID;
    gc_tile(&g_st, (GcPoint){ 1, 3 })->flags = GC_TILE_ACID;
    CHECK_EQ(gc_move_end(&g_st, 0, (GcPoint){ 1, 0 }), GC_TURN_OK);
    CHECK_EQ(flags(0), GC_PAWN_MECH | GC_PAWN_FIRE);
    CHECK_EQ(gc_tile(&g_st, (GcPoint){ 1, 0 })->flags, GC_TILE_FIRE); /* the pod is gone */
    gc_move_end(&g_st, 1, (GcPoint){ 1, 1 });
    CHECK_EQ(flags(1), GC_PAWN_MECH | GC_PAWN_FIRE_IMMUNE);
    gc_move_end(&g_st, 2, (GcPoint){ 1, 2 }); /* a flyer over acid water */
    CHECK_EQ(flags(2), GC_PAWN_FLYING);
    CHECK_EQ(t->flags, GC_TILE_ACID);
    gc_move_end(&g_st, 3, (GcPoint){ 1, 3 });
    CHECK_EQ(flags(3), GC_PAWN_ACID);
    CHECK_EQ(gc_tile(&g_st, (GcPoint){ 1, 3 })->flags, 0);
    gc_move_end(&g_st, 3, (GcPoint){ 1, 2 }); /* in acid water: the water keeps it */
    CHECK_EQ(t->flags, GC_TILE_ACID);
    /* M2: a shield blocks the fire of the tile and stays (log 0601 runs 009, 094, 103) */
    put(4, 2, 0, 3, GC_TEAM_PLAYER, GC_PAWN_MECH | GC_PAWN_SHIELD);
    gc_tile(&g_st, (GcPoint){ 3, 0 })->flags = GC_TILE_FIRE;
    gc_move_end(&g_st, 4, (GcPoint){ 3, 0 });
    CHECK_EQ(flags(4), GC_PAWN_MECH | GC_PAWN_SHIELD);
    /* M4: the squad passive FIRE_ABSORB: the tile is put out, no fire on the mech */
    put(5, 2, 1, 3, GC_TEAM_PLAYER, GC_PAWN_MECH | GC_PAWN_FIRE_ABSORB);
    gc_tile(&g_st, (GcPoint){ 3, 1 })->flags = GC_TILE_FIRE;
    gc_move_end(&g_st, 5, (GcPoint){ 3, 1 });
    CHECK_EQ(flags(5), GC_PAWN_MECH | GC_PAWN_FIRE_ABSORB);
    CHECK_EQ(gc_pawn_find(&g_st, 5)->boosted, 1); /* and Boost (Heat Engines) */
    CHECK_EQ(gc_tile(&g_st, (GcPoint){ 3, 1 })->flags & GC_TILE_FIRE, 0);
    {
        /* Boost: the next attack's damage rows +1, then it goes */
        put(7, 0, 3, 3, GC_TEAM_ENEMY, 0);
        GcDamage r[1];
        memset(r, 0, sizeof r);
        r[0].x = 0;
        r[0].y = 3;
        r[0].damage = 1;
        gc_mech_attack(&g_st, 5, r, 1);
        CHECK_EQ(gc_pawn_find(&g_st, 7)->health, 1);
        CHECK_EQ(gc_pawn_find(&g_st, 5)->boosted, 0);
        /* BO2: a boosted repair heals 2 */
        GcPawn *m = gc_pawn_find(&g_st, 5);
        m->boosted = 1;
        m->health = 1;
        m->max_health = 5;
        m->flags |= GC_PAWN_ACTIVE;
        r[0].x = 3;
        r[0].y = 1;
        r[0].damage = -1;
        r[0].push = 4;
        r[0].terrain = 10;
        gc_mech_attack(&g_st, 5, r, 1);
        CHECK_EQ(gc_pawn_find(&g_st, 5)->health, 3);
        CHECK_EQ(gc_pawn_find(&g_st, 5)->boosted, 0);
    }
    /* M5: a shield keeps the tile's acid off; the tile keeps it (run 047) */
    put(6, 2, 2, 3, GC_TEAM_PLAYER, GC_PAWN_MECH | GC_PAWN_SHIELD);
    gc_tile(&g_st, (GcPoint){ 3, 2 })->flags = GC_TILE_ACID;
    gc_move_end(&g_st, 6, (GcPoint){ 3, 2 });
    CHECK_EQ(flags(6), GC_PAWN_MECH | GC_PAWN_SHIELD);
    CHECK_EQ(gc_tile(&g_st, (GcPoint){ 3, 2 })->flags, GC_TILE_ACID);
    /* M3: a burning ground pawn that moves into water is no longer on fire (run 023) */
    gc_move_end(&g_st, 0, (GcPoint){ 1, 2 });
    CHECK_EQ(flags(0) & GC_PAWN_FIRE, 0);
}

TEST(end_of_player_turn) /* T3 */
{
    board();
    g_st.team = GC_TEAM_PLAYER;
    put(0, 0, 0, 3, GC_TEAM_PLAYER, GC_PAWN_MECH | GC_PAWN_ACTIVE | GC_PAWN_SIDESTEP | GC_PAWN_ATTACKED);
    put(10, 2, 2, 3, GC_TEAM_ENEMY, GC_PAWN_QUEUED);
    CHECK_EQ(gc_end_player_turn(&g_st), GC_TURN_OK);
    CHECK_EQ(flags(0), GC_PAWN_MECH | GC_PAWN_SIDESTEP);
    CHECK_EQ(flags(10), GC_PAWN_QUEUED);
}

TEST(fire_damage_at_the_end_of_the_player_turn) /* T9 */
{
    board();
    g_st.team = GC_TEAM_PLAYER;
    put(0, 0, 0, 1, GC_TEAM_PLAYER, GC_PAWN_MECH | GC_PAWN_FIRE);
    put(1, 1, 0, 3, GC_TEAM_PLAYER, GC_PAWN_MECH | GC_PAWN_FIRE | GC_PAWN_ACID);
    put(10, 2, 0, 1, GC_TEAM_ENEMY, GC_PAWN_FIRE);
    put(11, 3, 0, 2, GC_TEAM_ENEMY, 0);
    put(12, -1, -1, 2, GC_TEAM_ENEMY, GC_PAWN_FIRE); /* off the board */
    CHECK_EQ(gc_end_player_turn(&g_st), GC_FX_OK);
    CHECK_EQ(gc_pawn_find(&g_st, 0)->health, 0); /* a destroyed mech stays, not burning */
    CHECK_EQ(flags(0), GC_PAWN_MECH | GC_PAWN_DEAD);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->health, 2); /* acid does not double it */
    CHECK(gc_pawn_find(&g_st, 10) == NULL);
    CHECK_EQ(gc_pawn_find(&g_st, 11)->health, 2);
    CHECK_EQ(gc_pawn_find(&g_st, 12)->health, 2);
}

TEST(turn_start_and_done) /* T4, T5 */
{
    board();
    g_st.team = GC_TEAM_PLAYER;
    put(0, 0, 0, 3, GC_TEAM_PLAYER, GC_PAWN_MECH);
    put(10, 2, 2, 3, GC_TEAM_ENEMY, GC_PAWN_QUEUED);
    CHECK_EQ(gc_start_turn(&g_st, 2, GC_TEAM_ENEMY), GC_TURN_OK);
    CHECK_EQ(g_st.turn, 2);
    CHECK_EQ(g_st.team, GC_TEAM_ENEMY);
    CHECK_EQ(flags(0), GC_PAWN_MECH);
    CHECK_EQ(flags(10), GC_PAWN_ACTIVE); /* the queued attack is spent */
    CHECK_EQ(gc_pawn_done(&g_st, 10), GC_TURN_OK);
    CHECK_EQ(flags(10), 0);
    CHECK_EQ(gc_queue_attack(&g_st, 10), GC_TURN_OK);
    CHECK_EQ(gc_start_turn(&g_st, 3, GC_TEAM_PLAYER), GC_TURN_OK);
    CHECK_EQ(flags(0), GC_PAWN_MECH | GC_PAWN_ACTIVE);
    CHECK_EQ(flags(10), GC_PAWN_QUEUED); /* kept for the next enemy phase */
    CHECK_EQ(gc_pawn_done(&g_st, 99), GC_TURN_BAD_INPUT);
}

TEST(queued_attacks_in_id_order) /* T6, superseded by M1: the order of queueing (log 0601: 157 of 157 phases) */
{
    board();
    put(12, 0, 0, 3, GC_TEAM_ENEMY, 0);
    put(10, 1, 0, 3, GC_TEAM_ENEMY, 0);
    put(11, 2, 0, 3, GC_TEAM_ENEMY, 0);
    put(13, -1, -1, 3, GC_TEAM_ENEMY, 0);
    CHECK_EQ(gc_next_queued(&g_st), -1);
    gc_queue_attack(&g_st, 11); /* queued first: runs first (M1), also before a lower id */
    gc_queue_attack(&g_st, 12);
    gc_queue_attack(&g_st, 13); /* off the board: no attack */
    CHECK_EQ(gc_next_queued(&g_st), 11);
    GcDamage hit = { 0, 0, 3, 4, 0, 0, 0, 0, 0, 10, 0, { 0, 0 }, { 0, 0 }, 0, 0, 0 };
    CHECK_EQ(gc_queued_attack(&g_st, 11, &hit, 1), GC_FX_OK); /* kills pawn 12 */
    CHECK(gc_pawn_find(&g_st, 12) == NULL);
    CHECK_EQ(gc_next_queued(&g_st), -1);
    CHECK_EQ(gc_queue_attack(&g_st, 99), GC_TURN_BAD_INPUT);
    /* M1: queue order, not id order */
    board();
    put(20, 0, 0, 3, GC_TEAM_ENEMY, 0);
    put(21, 1, 0, 3, GC_TEAM_ENEMY, 0);
    gc_queue_attack(&g_st, 21);
    gc_queue_attack(&g_st, 20);
    CHECK_EQ(gc_next_queued(&g_st), 21);
    put(10, 2, 0, 3, GC_TEAM_ENEMY, 0);
    /* M1: a frozen pawn's queued attack does not run */
    gc_pawn_find(&g_st, 21)->flags &= ~(uint32_t)GC_PAWN_QUEUED;
    gc_pawn_find(&g_st, 20)->flags &= ~(uint32_t)GC_PAWN_QUEUED;
    gc_queue_attack(&g_st, 10);
    gc_pawn_find(&g_st, 10)->flags |= GC_PAWN_FROZEN;
    CHECK_EQ(gc_next_queued(&g_st), -1);
}

TEST(queue_with_target) /* G7 step 6a */
{
    board();
    put(12, 2, 3, 3, GC_TEAM_ENEMY, 0);
    CHECK_EQ(gc_queue_attack_at(&g_st, 12, (GcPoint){ 2, 1 }), GC_TURN_OK);
    const GcPawn *p = gc_pawn_find(&g_st, 12);
    CHECK(p->flags & GC_PAWN_QUEUED);
    CHECK(p->queue_dir.x == 0 && p->queue_dir.y == -2);
    CHECK(p->last_target.x == 2 && p->last_target.y == 1 && (p->flags & GC_PAWN_HISTORY));
    CHECK_EQ(gc_next_queued(&g_st), 12);
    CHECK_EQ(gc_queue_attack_at(&g_st, 12, (GcPoint){ 9, 1 }), GC_TURN_BAD_INPUT); /* off the board */
    GcPoint at;
    CHECK_EQ(gc_queued_aim(&g_st, p, &at), 1); /* T6c: the aim goes with the unit; off the board: no attack */
    CHECK(at.x == 2 && at.y == 1);
    gc_pawn_find(&g_st, 12)->pos.y = 1;
    CHECK_EQ(gc_queued_aim(&g_st, p, &at), 0);
    CHECK_EQ(gc_queue_attack_at(&g_st, 99, (GcPoint){ 1, 1 }), GC_TURN_BAD_INPUT);
}

TEST(spawns_and_marks)
{
    board();
    GcPawn p;
    memset(&p, 0, sizeof p);
    p.id = 20;
    snprintf(p.type, sizeof p.type, "Vek");
    p.pos = (GcPoint){ 1, 2 };
    p.health = 2;
    p.team = GC_TEAM_ENEMY;
    CHECK_EQ(gc_spawn(&g_st, &p), GC_TURN_OK);
    CHECK_EQ(gc_spawn(&g_st, &p), GC_TURN_BAD_INPUT); /* the id exists */
    CHECK_EQ(gc_mark_spawn(&g_st, (GcPoint){ 3, 3 }), GC_TURN_OK);
    CHECK_EQ(gc_tile(&g_st, (GcPoint){ 3, 3 })->flags, GC_TILE_SPAWNING);
    CHECK_EQ(gc_mark_spawn(&g_st, (GcPoint){ 4, 3 }), GC_TURN_BAD_INPUT);
    p.id = 21; /* T7: a pawn that emerges on a marked tile clears the mark */
    p.pos = (GcPoint){ 3, 3 };
    CHECK_EQ(gc_spawn(&g_st, &p), GC_TURN_OK);
    CHECK_EQ(gc_tile(&g_st, (GcPoint){ 3, 3 })->flags, 0);
    /* M1: a spawn on a live pawn's tile replaces it (an egg hatching) */
    p.id = 22;
    snprintf(p.type, sizeof p.type, "Spiderling1");
    p.pos = (GcPoint){ 1, 2 }; /* pawn 20's tile */
    CHECK_EQ(gc_spawn(&g_st, &p), GC_TURN_OK);
    CHECK(gc_pawn_find(&g_st, 20) == NULL && gc_pawn_find(&g_st, 22) != NULL);
    CHECK_EQ(gc_place_pod(&g_st, (GcPoint){ 0, 0 }), GC_TURN_OK);
    CHECK_EQ(gc_tile(&g_st, (GcPoint){ 0, 0 })->flags, GC_TILE_POD);
    gc_tile(&g_st, (GcPoint){ 1, 0 })->terrain = 6; /* T9b: a pod on a forest leaves road */
    CHECK_EQ(gc_place_pod(&g_st, (GcPoint){ 1, 0 }), GC_TURN_OK);
    CHECK_EQ(gc_tile(&g_st, (GcPoint){ 1, 0 })->terrain, 0);
    gc_tile(&g_st, (GcPoint){ 1, 0 })->terrain = 7; /* and on sand (22 of 22) */
    gc_tile(&g_st, (GcPoint){ 1, 0 })->flags = GC_TILE_CRACKED; /* T9d: and no crack (log 0769) */
    gc_place_pod(&g_st, (GcPoint){ 1, 0 });
    CHECK_EQ(gc_tile(&g_st, (GcPoint){ 1, 0 })->terrain, 0);
    CHECK_EQ(gc_tile(&g_st, (GcPoint){ 1, 0 })->flags, GC_TILE_POD);
    /* M1b: a dead non-mech pawn on the tile is replaced (Train_Damaged on the destroyed train) */
    GcPawn *dead = put(40, 3, 0, 0, GC_TEAM_PLAYER, GC_PAWN_DEAD);
    (void)dead;
    p.id = 41;
    p.pos = (GcPoint){ 3, 0 };
    CHECK_EQ(gc_spawn(&g_st, &p), GC_TURN_OK);
    CHECK(gc_pawn_find(&g_st, 40) == NULL && gc_pawn_find(&g_st, 41) != NULL);
    /* T7b: on a burning tile the new pawn is on fire */
    gc_tile(&g_st, (GcPoint){ 2, 2 })->flags = GC_TILE_FIRE;
    p.id = 23;
    snprintf(p.type, sizeof p.type, "Vek");
    p.pos = (GcPoint){ 2, 2 };
    CHECK_EQ(gc_spawn(&g_st, &p), GC_TURN_OK);
    CHECK(gc_pawn_find(&g_st, 23)->flags & GC_PAWN_FIRE);
    /* T7c: on an acid tile the new pawn takes the acid */
    gc_tile(&g_st, (GcPoint){ 3, 3 })->flags = GC_TILE_ACID;
    p.id = 24;
    p.pos = (GcPoint){ 3, 3 };
    CHECK_EQ(gc_spawn(&g_st, &p), GC_TURN_OK);
    CHECK(gc_pawn_find(&g_st, 24)->flags & GC_PAWN_ACID);
    CHECK_EQ(gc_tile(&g_st, (GcPoint){ 3, 3 })->flags & GC_TILE_ACID, 0);
}

TEST(health_psion_appears) /* P3: a health psion's spawn gives its team +1 */
{
    board();
    GcPawn *a = put(30, 1, 1, 5, GC_TEAM_ENEMY, 0);
    a->max_health = 5;
    put(31, 2, 1, 3, GC_TEAM_PLAYER, GC_PAWN_MECH);
    GcPawn p;
    memset(&p, 0, sizeof p);
    p.id = 32;
    snprintf(p.type, sizeof p.type, "Psion");
    p.pos = (GcPoint){ 4, 4 };
    p.health = 2;
    p.max_health = 2;
    p.team = GC_TEAM_ENEMY;
    p.flags = GC_PAWN_LEADER_HEALTH;
    CHECK_EQ(gc_spawn(&g_st, &p), GC_TURN_OK);
    CHECK_EQ(gc_pawn_find(&g_st, 30)->health, 6); /* above its old max, as the log's Firefly2 */
    CHECK_EQ(gc_pawn_find(&g_st, 30)->max_health, 5); /* the max stays the type's; the +1 counts at the cap (T12b) */
    CHECK_EQ(gc_pawn_find(&g_st, 31)->health, 3);  /* other team: no change */
    CHECK_EQ(gc_pawn_find(&g_st, 32)->health, 2);  /* not the psion itself */
    /* a Vek of the same spawn batch (appeared this turn) gets no +1 (runs 022, 023, 057, 086) */
    p.id = 33;
    p.pos = (GcPoint){ 0, 3 };
    p.flags = 0;
    p.health = 3;
    CHECK_EQ(gc_spawn(&g_st, &p), GC_TURN_OK);
    p.id = 34;
    p.pos = (GcPoint){ 1, 3 };
    p.flags = GC_PAWN_LEADER_HEALTH;
    CHECK_EQ(gc_spawn(&g_st, &p), GC_TURN_OK);
    CHECK_EQ(gc_pawn_find(&g_st, 33)->health, 3);
    CHECK_EQ(gc_pawn_find(&g_st, 30)->health, 6); /* P1d: two psions, one +1 */
}

/* P1c: a unit that appears off a spawn mark while a health psion lives (a
   weapon made it: a Blob) has no +1 and keeps its health when the psion
   dies; a Vek with the +1 (health over its max) or from a mark loses 1
   (logs 0707 runs 032, 033, 035, 036, 046) */
TEST(health_psion_dies_units_without_the_bonus)
{
    board();
    GcPawn *ps = put(40, 0, 3, 1, GC_TEAM_ENEMY, GC_PAWN_LEADER_HEALTH);
    ps->max_health = 2;
    GcPawn p;
    memset(&p, 0, sizeof p);
    snprintf(p.type, sizeof p.type, "Blob");
    p.team = GC_TEAM_ENEMY;
    p.id = 41; /* a Blob off a mark: no +1 */
    p.pos = (GcPoint){ 1, 1 };
    p.health = p.max_health = 1;
    CHECK_EQ(gc_spawn(&g_st, &p), GC_TURN_OK);
    CHECK_EQ(gc_pawn_find(&g_st, 41)->psion_free, 1);
    p.id = 42; /* a Vek with the +1 already (the replay's spawn health) */
    p.pos = (GcPoint){ 2, 1 };
    p.health = 3;
    p.max_health = 2;
    CHECK_EQ(gc_spawn(&g_st, &p), GC_TURN_OK);
    CHECK_EQ(gc_pawn_find(&g_st, 42)->psion_free, 0);
    gc_mark_spawn(&g_st, (GcPoint){ 3, 1 });
    p.id = 43; /* from a spawn mark */
    p.pos = (GcPoint){ 3, 1 };
    p.health = p.max_health = 2;
    CHECK_EQ(gc_spawn(&g_st, &p), GC_TURN_OK);
    CHECK_EQ(gc_pawn_find(&g_st, 43)->psion_free, 0);
    /* the state text keeps the mark */
    static char text[16384];
    static GcState back;
    size_t len = gc_state_write(&g_st, text, sizeof text);
    CHECK(len > 0 && len < sizeof text);
    CHECK(strstr(text, "psionfree 41\n") != NULL);
    GcParseError perr;
    CHECK(gc_state_read(&back, text, len, &perr) > 0);
    CHECK_EQ(gc_pawn_find(&back, 41)->psion_free, 1);
    /* the psion dies (a 1-damage hit): the Blob keeps its 1, the others lose 1 */
    GcDamage hit = { .x = 0, .y = 3, .damage = 1, .push = 4 };
    gc_apply_effect(&g_st, &hit, 1);
    CHECK(gc_pawn_find(&g_st, 40) == NULL);
    CHECK_EQ(gc_pawn_find(&g_st, 41)->health, 1);
    CHECK_EQ(gc_pawn_find(&g_st, 42)->health, 2);
    CHECK_EQ(gc_pawn_find(&g_st, 43)->health, 1);
}

TEST(regen_cap_with_a_health_psion) /* T12b */
{
    board();
    put(60, 0, 0, 3, GC_TEAM_ENEMY, GC_PAWN_LEADER_HEALTH | GC_PAWN_LEADER_REGEN); /* the boss */
    GcPawn *a = put(61, 1, 1, 3, GC_TEAM_ENEMY, 0);
    a->max_health = 3; /* the type's 3; with the boss's +1 the cap is 4 */
    GcPawn *b = put(62, 2, 2, 1, GC_TEAM_ENEMY, 0);
    b->max_health = 1;
    b->psion_free = 1; /* never had the +1: its cap stays 1 */
    g_st.team = GC_TEAM_PLAYER;
    gc_end_player_turn(&g_st);
    CHECK_EQ(gc_pawn_find(&g_st, 61)->health, 4);
    CHECK_EQ(gc_pawn_find(&g_st, 62)->health, 1);
    gc_end_player_turn(&g_st);
    CHECK_EQ(gc_pawn_find(&g_st, 61)->health, 4);
}

TEST(arrive_on_a_mine) /* a unit a weapon makes on a mine sets it off */
{
    board();
    g_st.item_kind = GC_ITEM_DEATH;
    gc_tile(&g_st, (GcPoint){ 1, 1 })->flags |= GC_TILE_ITEM;
    put(50, 1, 1, 1, GC_TEAM_ENEMY, 0);
    CHECK_EQ(gc_arrive_item(&g_st, 50), 1);
    CHECK(gc_pawn_find(&g_st, 50) == NULL);
    CHECK_EQ(gc_tile(&g_st, (GcPoint){ 1, 1 })->flags & GC_TILE_ITEM, 0);
    g_st.item_kind = GC_ITEM_FREEZE;
    gc_tile(&g_st, (GcPoint){ 2, 2 })->flags |= GC_TILE_ITEM;
    put(51, 2, 2, 1, GC_TEAM_ENEMY, 0);
    CHECK_EQ(gc_arrive_item(&g_st, 51), 1);
    CHECK(gc_pawn_find(&g_st, 51)->flags & GC_PAWN_FROZEN);
    CHECK(gc_tile(&g_st, (GcPoint){ 2, 2 })->flags & GC_TILE_FROZEN);
    put(52, 3, 3, 1, GC_TEAM_ENEMY, 0); /* no item */
    CHECK_EQ(gc_arrive_item(&g_st, 52), 0);
}

TEST(blocked_spawns) /* T10 */
{
    board();
    put(0, 1, 1, 3, GC_TEAM_PLAYER, GC_PAWN_MECH);
    put(10, 2, 2, 1, GC_TEAM_ENEMY, GC_PAWN_FLYING);
    put(11, 3, 3, 2, GC_TEAM_ENEMY, 0);
    gc_mark_spawn(&g_st, (GcPoint){ 1, 1 });
    gc_mark_spawn(&g_st, (GcPoint){ 2, 2 });
    gc_mark_spawn(&g_st, (GcPoint){ 0, 3 });
    CHECK_EQ(gc_start_turn(&g_st, 0, GC_TEAM_ENEMY), GC_TURN_OK); /* turn 0: no damage */
    CHECK_EQ(gc_pawn_find(&g_st, 0)->health, 3);
    CHECK_EQ(gc_start_turn(&g_st, 1, GC_TEAM_PLAYER), GC_TURN_OK); /* player turn: no damage */
    CHECK_EQ(gc_pawn_find(&g_st, 0)->health, 3);
    CHECK_EQ(gc_start_turn(&g_st, 1, GC_TEAM_ENEMY), GC_FX_OK);
    CHECK_EQ(gc_pawn_find(&g_st, 0)->health, 2);
    CHECK(gc_pawn_find(&g_st, 10) == NULL);       /* flyers too; the dead Vek is removed */
    CHECK_EQ(gc_pawn_find(&g_st, 11)->health, 2); /* not on a marked tile */
    CHECK_EQ(gc_tile(&g_st, (GcPoint){ 1, 1 })->flags, GC_TILE_SPAWNING); /* the mark stays */
    /* T10b: a shield takes the hit and is gone; the health stays (log 0601, run 048) */
    gc_pawn_find(&g_st, 0)->flags |= GC_PAWN_SHIELD;
    CHECK_EQ(gc_start_turn(&g_st, 2, GC_TEAM_ENEMY), GC_FX_OK);
    CHECK_EQ(gc_pawn_find(&g_st, 0)->health, 2);
    CHECK_EQ(gc_pawn_find(&g_st, 0)->flags & GC_PAWN_SHIELD, 0);
}

TEST(blocked_spawn_takes_the_mites) /* N1 with T10; a shield keeps them, as at any hit on one */
{
    for (int k = 0; k < 2; k++) {
        board();
        put(1, 1, 1, 3, GC_TEAM_PLAYER, GC_PAWN_MECH | (k ? GC_PAWN_SHIELD : 0));
        gc_pawn_find(&g_st, 1)->mites = 1;
        gc_mark_spawn(&g_st, (GcPoint){ 1, 1 });
        gc_start_turn(&g_st, 1, GC_TEAM_ENEMY);
        CHECK_EQ(gc_pawn_find(&g_st, 1)->health, k ? 3 : 2);
        CHECK_EQ(gc_pawn_find(&g_st, 1)->mites, k);
    }
}

TEST(a_wreck_on_a_mark_blocks) /* T10g: corpus, 0 of 2161 state pairs with a Vek there; VM lab 2026-12-26 */
{
    board();
    put(1, 3, 3, 0, GC_TEAM_PLAYER, GC_PAWN_MECH | GC_PAWN_DEAD);
    CHECK_EQ(gc_spawn_plan(&g_st, (GcPoint){ 3, 3 }, 200, "Hornet1"), GC_TURN_OK);
    CHECK_EQ(gc_spawn_plan(&g_st, (GcPoint){ 1, 1 }, 201, "Hornet1"), GC_TURN_OK);
    CHECK_EQ(gc_start_turn(&g_st, 1, GC_TEAM_ENEMY), GC_FX_OK);
    GcPoint pos[4];
    int32_t ids[4];
    char types[4][GC_TYPE_LEN];
    CHECK_EQ(gc_spawn_resolve(&g_st, pos, ids, types, 4), 1);
    CHECK_EQ(ids[0], 201);
    CHECK_EQ(g_st.spawn_count, 1); /* the mark stays */
    CHECK_EQ(gc_spawn_resolve(&g_st, pos, ids, types, 4), 0);
}

TEST(blocker_that_dies_still_blocks) /* T10c, tester J4 */
{
    board();
    put(12, 3, 3, 1, GC_TEAM_ENEMY, 0); /* a 1-health Vek (or psion) on the mark */
    CHECK_EQ(gc_spawn_plan(&g_st, (GcPoint){ 3, 3 }, 200, "Hornet1"), GC_TURN_OK);
    CHECK_EQ(gc_start_turn(&g_st, 1, GC_TEAM_ENEMY), GC_FX_OK);
    CHECK(gc_pawn_find(&g_st, 12) == NULL); /* the hit killed it */
    GcPoint pos[4];
    int32_t ids[4];
    char types[4][GC_TYPE_LEN];
    CHECK_EQ(gc_spawn_resolve(&g_st, pos, ids, types, 4), 0); /* no Vek this turn */
    CHECK_EQ(g_st.spawn_count, 1);
    CHECK_EQ(gc_tile(&g_st, (GcPoint){ 3, 3 })->flags & GC_TILE_SPAWNING, GC_TILE_SPAWNING);
    CHECK_EQ(gc_spawn_resolve(&g_st, pos, ids, types, 4), 1); /* the next turn: it emerges */
    CHECK(ids[0] == 200);
}

TEST(regeneration_psion) /* T12 */
{
    board();
    put(0, 0, 0, 3, GC_TEAM_PLAYER, GC_PAWN_MECH)->max_health = 5;
    put(10, 1, 1, 1, GC_TEAM_ENEMY, GC_PAWN_LEADER_REGEN)->max_health = 2;
    put(11, 2, 2, 1, GC_TEAM_ENEMY, 0)->max_health = 3;
    put(12, 3, 3, 3, GC_TEAM_ENEMY, 0)->max_health = 3;
    put(13, 0, 3, 2, GC_TEAM_ENEMY, GC_PAWN_FIRE)->max_health = 3;
    CHECK_EQ(gc_end_player_turn(&g_st), GC_FX_OK);
    CHECK_EQ(gc_pawn_find(&g_st, 11)->health, 2); /* below max: +1 */
    CHECK_EQ(gc_pawn_find(&g_st, 12)->health, 3); /* at max */
    CHECK_EQ(gc_pawn_find(&g_st, 10)->health, 1); /* the psion itself */
    CHECK_EQ(gc_pawn_find(&g_st, 13)->health, 2); /* fire -1, regen +1 */
    CHECK_EQ(gc_pawn_find(&g_st, 0)->health, 3);  /* other team */
    gc_pawn_find(&g_st, 12)->max_health = 0;      /* an unknown max: reported */
    gc_pawn_find(&g_st, 12)->health = 2;
    CHECK_EQ(gc_end_player_turn(&g_st), GC_FX_UNVERIFIED);
    CHECK_EQ(gc_pawn_find(&g_st, 12)->health, 2);
    gc_pawn_remove(&g_st, 10); /* no psion: no heal */
    CHECK_EQ(gc_end_player_turn(&g_st), GC_FX_OK);
    CHECK_EQ(gc_pawn_find(&g_st, 11)->health, 3);
    gc_end_player_turn(&g_st);
    CHECK_EQ(gc_pawn_find(&g_st, 11)->health, 3);
}

TEST(level_up) /* T11 */
{
    board();
    put(0, 1, 1, 3, GC_TEAM_PLAYER, GC_PAWN_MECH);
    put(10, 2, 2, 2, GC_TEAM_ENEMY, 0);
    CHECK_EQ(gc_level_up(&g_st, 0, GC_SKILL_HEALTH), GC_TURN_OK);
    CHECK_EQ(gc_pawn_find(&g_st, 0)->health, 5);
    CHECK_EQ(gc_level_up(&g_st, 0, GC_SKILL_MOVE), GC_TURN_OK); /* not in the state */
    CHECK_EQ(gc_pawn_find(&g_st, 0)->health, 5);
    CHECK_EQ(gc_level_up(&g_st, 10, GC_SKILL_HEALTH), GC_TURN_BAD_INPUT); /* mechs only */
    CHECK_EQ(gc_level_up(&g_st, 99, GC_SKILL_HEALTH), GC_TURN_BAD_INPUT);
}

TEST(move_onto_a_mine) /* I1 */
{
    board();
    g_st.team = GC_TEAM_ENEMY;
    g_st.item_kind = GC_ITEM_DEATH;
    gc_tile(&g_st, (GcPoint){ 1, 1 })->flags |= GC_TILE_ITEM;
    put(10, 0, 1, 3, GC_TEAM_ENEMY, 0);
    CHECK_EQ(gc_move_end(&g_st, 10, (GcPoint){ 1, 1 }), GC_TURN_OK);
    CHECK(gc_pawn_find(&g_st, 10) == NULL);
    CHECK_EQ(gc_tile(&g_st, (GcPoint){ 1, 1 })->flags & GC_TILE_ITEM, 0);
    /* I1b: a jumper too (corpus 2026-12-23: 10 of 10) */
    gc_tile(&g_st, (GcPoint){ 2, 1 })->flags |= GC_TILE_ITEM;
    put(11, 3, 1, 1, GC_TEAM_ENEMY, GC_PAWN_JUMPER);
    CHECK_EQ(gc_move_end(&g_st, 11, (GcPoint){ 2, 1 }), GC_TURN_OK);
    CHECK(gc_pawn_find(&g_st, 11) == NULL);
    CHECK_EQ(gc_tile(&g_st, (GcPoint){ 2, 1 })->flags & GC_TILE_ITEM, 0);
}

TEST(spawn_pick_plan_resolve) /* M1: docs/research/m1-spawns.md */
{
    gc_state_init(&g_st, 8, 8, 5);
    g_st.team = GC_TEAM_ENEMY;
    /* default zone x 5..7, y 2..5: leave only (6, 4) and (7, 5) free */
    for (int x = 5; x <= 7; x++)
        for (int y = 2; y <= 5; y++)
            gc_tile(&g_st, (GcPoint){ (int8_t)x, (int8_t)y })->terrain = 4; /* mountain */
    gc_tile(&g_st, (GcPoint){ 6, 4 })->terrain = 0;
    gc_tile(&g_st, (GcPoint){ 7, 5 })->terrain = 7;  /* sand counts */
    gc_tile(&g_st, (GcPoint){ 5, 5 })->terrain = 6;  /* forest does not (never chosen in the logs) */
    gc_tile(&g_st, (GcPoint){ 1, 1 })->terrain = 0;  /* outside the zone */
    int seen64 = 0, seen75 = 0;
    for (int k = 0; k < 40; k++) {
        GcPoint p;
        CHECK_EQ(gc_spawn_pick(&g_st, NULL, 0, &p), 0);
        CHECK((p.x == 6 && p.y == 4) || (p.x == 7 && p.y == 5));
        seen64 += p.x == 6;
        seen75 += p.x == 7;
    }
    CHECK(seen64 > 5 && seen75 > 5); /* both picked */
    /* a time pod takes a tile out */
    gc_tile(&g_st, (GcPoint){ 7, 5 })->flags |= GC_TILE_POD;
    for (int k = 0; k < 20; k++) {
        GcPoint q;
        CHECK_EQ(gc_spawn_pick(&g_st, NULL, 0, &q), 0);
        CHECK(q.x == 6 && q.y == 4);
    }
    gc_tile(&g_st, (GcPoint){ 7, 5 })->flags &= (uint16_t)~GC_TILE_POD;
    /* an acid pool (4 marks on 5675 such tiles in the saves) */
    gc_tile(&g_st, (GcPoint){ 7, 5 })->flags |= GC_TILE_ACID;
    for (int k = 0; k < 20; k++) {
        GcPoint q;
        CHECK_EQ(gc_spawn_pick(&g_st, NULL, 0, &q), 0);
        CHECK(q.x == 6 && q.y == 4);
    }
    gc_tile(&g_st, (GcPoint){ 7, 5 })->flags &= (uint16_t)~GC_TILE_ACID;
    /* TP2: and a teleport pad */
    gc_tele_add(&g_st, (GcPoint){ 7, 5 }, (GcPoint){ 1, 1 });
    for (int k = 0; k < 20; k++) {
        GcPoint q;
        CHECK_EQ(gc_spawn_pick(&g_st, NULL, 0, &q), 0);
        CHECK(q.x == 6 && q.y == 4);
    }
    g_st.tele_count = 0;
    /* a mine takes a tile out */
    gc_tile(&g_st, (GcPoint){ 6, 4 })->flags |= GC_TILE_ITEM;
    for (int k = 0; k < 20; k++) {
        GcPoint q;
        CHECK_EQ(gc_spawn_pick(&g_st, NULL, 0, &q), 0);
        CHECK(q.x == 7 && q.y == 5);
    }
    gc_tile(&g_st, (GcPoint){ 6, 4 })->flags &= ~GC_TILE_ITEM;
    /* a unit or a mark takes a tile out */
    put(30, 6, 4, 2, GC_TEAM_PLAYER, GC_PAWN_MECH);
    CHECK_EQ(gc_spawn_plan(&g_st, (GcPoint){ 7, 5 }, 100, "Firefly1"), GC_TURN_OK);
    CHECK_EQ(gc_tile(&g_st, (GcPoint){ 7, 5 })->flags, GC_TILE_SPAWNING);
    GcPoint p;
    CHECK_EQ(gc_spawn_pick(&g_st, NULL, 0, &p), -1);
    /* a map zone instead of the default */
    GcPoint zone[2] = { { 1, 1 }, { 6, 4 } };
    CHECK_EQ(gc_spawn_pick(&g_st, zone, 2, &p), 0);
    CHECK(p.x == 1 && p.y == 1);
    /* the state text keeps the planned spawns */
    char text[8192];
    gc_state_write(&g_st, text, sizeof text);
    CHECK(strstr(text, "spawn 7 5 100 Firefly1\n") != NULL);
    static GcState back;
    CHECK(gc_state_read(&back, text, strlen(text), NULL) > 0);
    CHECK(gc_state_equal(&back, &g_st));
    /* resolve: the free mark gives its Vek; a mark under a unit keeps its Vek for the next turn */
    CHECK_EQ(gc_spawn_plan(&g_st, (GcPoint){ 6, 4 }, 101, "Hornet1"), GC_TURN_OK); /* under the mech */
    GcPoint pos[4];
    int32_t ids[4];
    char types[4][GC_TYPE_LEN];
    CHECK_EQ(gc_spawn_resolve(&g_st, pos, ids, types, 4), 1);
    CHECK(pos[0].x == 7 && pos[0].y == 5 && ids[0] == 100 && strcmp(types[0], "Firefly1") == 0);
    CHECK_EQ(g_st.spawn_count, 1);
    CHECK(g_st.spawns[0].id == 101);
    CHECK_EQ(gc_tile(&g_st, (GcPoint){ 6, 4 })->flags & GC_TILE_SPAWNING, GC_TILE_SPAWNING);
    CHECK_EQ(gc_tile(&g_st, (GcPoint){ 7, 5 })->flags & GC_TILE_SPAWNING, 0);
    /* the mech leaves: the Vek emerges at the next resolve */
    gc_pawn_find(&g_st, 30)->pos = (GcPoint){ 1, 1 };
    CHECK_EQ(gc_spawn_resolve(&g_st, pos, ids, types, 4), 1);
    CHECK(ids[0] == 101 && g_st.spawn_count == 0);
    /* the last player turn clears every mark */
    gc_spawn_plan(&g_st, (GcPoint){ 6, 4 }, 102, "Hornet1");
    gc_mark_spawn(&g_st, (GcPoint){ 2, 2 }); /* a recorded mark without a planned Vek */
    CHECK_EQ(gc_clear_spawns(&g_st), GC_TURN_OK);
    CHECK(g_st.spawn_count == 0 && !(gc_tile(&g_st, (GcPoint){ 6, 4 })->flags & GC_TILE_SPAWNING) &&
          !(gc_tile(&g_st, (GcPoint){ 2, 2 })->flags & GC_TILE_SPAWNING));
}

TEST(move_onto_freeze_mine) /* I3 (M1): the pawn is frozen, the mine used, the tile frozen */
{
    board();
    put(10, 0, 0, 3, GC_TEAM_ENEMY, 0);
    gc_tile(&g_st, (GcPoint){ 2, 1 })->flags = GC_TILE_ITEM;
    g_st.item_kind = GC_ITEM_FREEZE;
    CHECK_EQ(gc_move_end(&g_st, 10, (GcPoint){ 2, 1 }), GC_TURN_OK);
    CHECK(gc_pawn_find(&g_st, 10)->flags & GC_PAWN_FROZEN);
    CHECK_EQ(gc_tile(&g_st, (GcPoint){ 2, 1 })->flags, GC_TILE_FROZEN);
    /* I3b: a jumper too (log 1217: a Leaper1 and a Leaper2) */
    put(11, 0, 1, 2, GC_TEAM_ENEMY, GC_PAWN_JUMPER);
    gc_tile(&g_st, (GcPoint){ 3, 1 })->flags = GC_TILE_ITEM;
    CHECK_EQ(gc_move_end(&g_st, 11, (GcPoint){ 3, 1 }), GC_TURN_OK);
    CHECK(gc_pawn_find(&g_st, 11)->flags & GC_PAWN_FROZEN);
    CHECK_EQ(gc_tile(&g_st, (GcPoint){ 3, 1 })->flags, GC_TILE_FROZEN);
}

TEST(technician_repairs_at_end_turn) /* T12c (log 1391) */
{
    board();
    put(0, 0, 0, 1, GC_TEAM_PLAYER, GC_PAWN_MECH);
    put(1, 1, 0, 3, GC_TEAM_PLAYER, GC_PAWN_MECH);
    put(2, 2, 0, 1, GC_TEAM_PLAYER, GC_PAWN_MECH);
    for (int i = 0; i < 3; i++)
        gc_pawn_find(&g_st, i)->max_health = 3;
    gc_pawn_find(&g_st, 0)->repairs = gc_pawn_find(&g_st, 1)->repairs = 1;
    gc_end_player_turn(&g_st);
    CHECK_EQ(gc_pawn_find(&g_st, 0)->health, 1); /* T12d: the Tyrant's hit comes between */
    gc_technicians(&g_st);
    CHECK_EQ(gc_pawn_find(&g_st, 0)->health, 2);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->health, 3); /* full */
    CHECK_EQ(gc_pawn_find(&g_st, 2)->health, 1); /* no Technician */
}

TEST(spawn_mark_on_a_forest) /* T10h */
{
    static const int8_t was[4] = { 6, 4, 7, 2 }, now[4] = { 0, 2, 7, 2 };
    for (int k = 0; k < 4; k++) {
        board();
        *gc_tile(&g_st, (GcPoint){ 1, 0 }) = (GcTile){ .terrain = was[k], .health = was[k] == 4 ? 2 : 0 };
        CHECK_EQ(gc_mark_spawn(&g_st, (GcPoint){ 1, 0 }), GC_TURN_OK);
        CHECK_EQ(gc_tile(&g_st, (GcPoint){ 1, 0 })->terrain, now[k]);
        CHECK_EQ(gc_tile(&g_st, (GcPoint){ 1, 0 })->health, 0);
        CHECK(gc_tile(&g_st, (GcPoint){ 1, 0 })->flags & GC_TILE_SPAWNING);
    }
}

TEST(inert_units_are_never_active) /* T4e: BonusDebris, 1638 of 1638 */
{
    board();
    put(1, 0, 0, 1, GC_TEAM_ENEMY, 0);
    put(2, 1, 0, 1, GC_TEAM_ENEMY, 0);
    gc_pawn_find(&g_st, 1)->psion = GC_PSION_INERT;
    gc_pawn_find(&g_st, 2)->psion = GC_PSION_MINOR;
    gc_start_turn(&g_st, 1, GC_TEAM_ENEMY);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->flags & GC_PAWN_ACTIVE, 0);
    CHECK(gc_pawn_find(&g_st, 2)->flags & GC_PAWN_ACTIVE);
    CHECK_EQ(gc_activate(&g_st, GC_TEAM_ENEMY), 0);
}

TEST(blocked_spawn_with_force_amp) /* T10f (log 0601) */
{
    board();
    put(0, 0, 0, 5, GC_TEAM_PLAYER, GC_PAWN_MECH | GC_PAWN_FORCE_AMP);
    put(1, 1, 0, 4, GC_TEAM_ENEMY, 0);
    gc_tile(&g_st, (GcPoint){ 0, 0 })->flags |= GC_TILE_SPAWNING;
    gc_tile(&g_st, (GcPoint){ 1, 0 })->flags |= GC_TILE_SPAWNING;
    g_st.turn = 1;
    gc_block_spawns(&g_st);
    CHECK_EQ(gc_pawn_find(&g_st, 0)->health, 4);
    CHECK_EQ(gc_pawn_find(&g_st, 1)->health, 2);
}

TEST(blocked_spawn_thaws) /* T10e (logs 1259, 1283): no damage, the tile thaws too */
{
    board();
    put(12, 3, 3, 5, GC_TEAM_ENEMY, GC_PAWN_FROZEN);
    gc_mark_spawn(&g_st, (GcPoint){ 3, 3 });
    gc_tile(&g_st, (GcPoint){ 3, 3 })->flags |= GC_TILE_FROZEN;
    CHECK_EQ(gc_start_turn(&g_st, 1, GC_TEAM_ENEMY), GC_FX_OK);
    CHECK_EQ(gc_pawn_find(&g_st, 12)->health, 5);
    CHECK_EQ(gc_pawn_find(&g_st, 12)->flags & GC_PAWN_FROZEN, 0);
    CHECK_EQ(gc_tile(&g_st, (GcPoint){ 3, 3 })->flags, GC_TILE_SPAWNING);
}

int main(void)
{
    RUN(deployment_end);
    RUN(move_onto_a_mine);
    RUN(neutral_unit_active_in_the_enemy_phase);
    RUN(unpowered_unit_stays_inactive);
    RUN(attack_ends_the_mech_turn_except_sidestep);
    RUN(leech_mech_survives_its_own_lethal_shot_with_a_kill);
    RUN(leech_heals_one_per_kill_to_the_max);
    RUN(revived_leech_mech_fire);
    RUN(leech_a_heals_two_per_kill);
    RUN(flood_of_a_broken_dam_heals);
    RUN(leech_does_not_count_the_health_psions_side_kills);
    RUN(tile_at_the_end_of_a_move);
    RUN(end_of_player_turn);
    RUN(fire_damage_at_the_end_of_the_player_turn);
    RUN(turn_start_and_done);
    RUN(queued_attacks_in_id_order);
    RUN(queue_with_target);
    RUN(spawns_and_marks);
    RUN(health_psion_appears);
    RUN(health_psion_dies_units_without_the_bonus);
    RUN(arrive_on_a_mine);
    RUN(regen_cap_with_a_health_psion);
    RUN(blocked_spawns);
    RUN(blocked_spawn_takes_the_mites);
    RUN(a_wreck_on_a_mark_blocks);
    RUN(blocker_that_dies_still_blocks);
    RUN(spawn_pick_plan_resolve);
    RUN(move_onto_freeze_mine);
    RUN(technician_repairs_at_end_turn);
    RUN(inert_units_are_never_active);
    RUN(spawn_mark_on_a_forest);
    RUN(blocked_spawn_with_force_amp);
    RUN(blocked_spawn_thaws);
    RUN(regeneration_psion);
    RUN(level_up);
    return test_report();
}
