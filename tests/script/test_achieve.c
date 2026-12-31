/* Tests for script/gs_achieve.c: the conditions as the game's texts state
 * them (made-up states; no game data). */
#include <stdio.h>
#include <string.h>

#include "../test.h"
#include "gc_effect.h"
#include "gs_achieve.h"

static GcState g_a, g_b;

static GcPawn *put(GcState *st, int32_t id, int x, int y, int hp, int team, uint32_t flags)
{
    GcPawn p;
    memset(&p, 0, sizeof p);
    p.id = id;
    snprintf(p.type, sizeof p.type, "T%d", (int)id);
    p.pos = (GcPoint){ (int8_t)x, (int8_t)y };
    p.health = p.max_health = (int16_t)hp;
    p.team = (int8_t)team;
    p.flags = flags;
    gc_pawn_add(st, &p);
    return gc_pawn_find(st, id);
}

TEST(squad_achievements_need_their_squad)
{
    GsAch a;
    gs_ach_init(&a);
    gs_ach_set_squad(&a, "Squad_Archive_B");
    gc_state_init(&g_a, 6, 6, 1);
    for (int i = 0; i < 3; i++)
        put(&g_a, 10 + i, i, 0, 2, GC_TEAM_ENEMY, 0);
    g_b = g_a;
    for (int i = 0; i < 3; i++) /* each pushed one tile down */
        gc_pawn_find(&g_b, 10 + i)->pos.y = 1;
    CHECK_EQ(gs_ach_action(&a, &g_a, &g_b, GC_TEAM_PLAYER, "Test"), GS_ACH_BIT(GS_ACH_ARCHIVE_B_3));
    CHECK_EQ(gs_ach_action(&a, &g_a, &g_b, GC_TEAM_PLAYER, "Test"), 0u); /* once */
    /* another squad: not earned */
    GsAch o;
    gs_ach_init(&o);
    gs_ach_set_squad(&o, "Archive_A");
    CHECK_EQ(gs_ach_action(&o, &g_a, &g_b, GC_TEAM_PLAYER, "Test"), 0u);
}

TEST(drown_three_in_one_battle)
{
    GsAch a;
    gs_ach_init(&a);
    gs_ach_set_squad(&a, "Archive_A");
    gs_ach_battle_start(&a);
    gc_state_init(&g_a, 6, 6, 1);
    for (int i = 0; i < 3; i++) {
        put(&g_a, 10 + i, i, 0, 2, GC_TEAM_ENEMY, 0);
        g_a.tiles[1 * 6 + i].terrain = 3; /* water below each */
    }
    put(&g_a, 20, 5, 5, 2, GC_TEAM_ENEMY, GC_PAWN_FLYING);
    uint64_t got = 0;
    for (int i = 0; i < 3; i++) {
        g_b = g_a;
        GcPawn *q = gc_pawn_find(&g_b, 10 + i);
        q->pos.y = 1; /* pushed into the water: dead there */
        q->health = 0;
        q->flags |= GC_PAWN_DEAD;
        got |= gs_ach_action(&a, &g_a, &g_b, GC_TEAM_PLAYER, "Test");
        CHECK_EQ(a.drowned, i + 1);
    }
    CHECK_EQ(got, GS_ACH_BIT(GS_ACH_ARCHIVE_A_1));
    /* a new battle starts the count again */
    gs_ach_battle_start(&a);
    CHECK_EQ(a.drowned, 0);
}

TEST(battle_end_and_record)
{
    GsAch a;
    gs_ach_init(&a);
    gs_ach_set_squad(&a, "Pinnacle_B");
    gs_ach_battle_start(&a);
    gc_state_init(&g_a, 6, 6, 1);
    CHECK_EQ(gs_ach_battle_end(&a, &g_a, 0), 0u);              /* lost: nothing */
    CHECK_EQ(gs_ach_battle_end(&a, &g_a, 1), GS_ACH_BIT(GS_ACH_PINNACLE_B_3)); /* won, 0 kills */
    CHECK_EQ(gs_ach_defense(&a, 29), 0u);
    CHECK_EQ(gs_ach_defense(&a, 30), GS_ACH_BIT(GS_ACH_RANDOM_3)); /* any squad */
    CHECK_EQ(gs_ach_blocked(&a, 2), 0u);
    char text[1024];
    int n = gs_ach_save(&a, text, sizeof text);
    CHECK(n > 0);
    GsAch b;
    gs_ach_init(&b);
    gs_ach_load(&b, text);
    CHECK_EQ(b.earned, a.earned);
    CHECK_EQ(b.blocked_total, 2);
    CHECK(strstr(text, "Ach_Random_3 1") != NULL);
}

TEST(no_damage_battle)
{
    GsAch a;
    gs_ach_init(&a);
    gs_ach_set_squad(&a, "Rust_A");
    gs_ach_battle_start(&a);
    gc_state_init(&g_a, 6, 6, 1);
    put(&g_a, 0, 1, 1, 3, GC_TEAM_PLAYER, GC_PAWN_MECH);
    g_a.tiles[2 * 6 + 2].flags = GC_TILE_BUILDING;
    g_a.tiles[2 * 6 + 2].health = 2;
    g_b = g_a;
    g_b.tiles[2 * 6 + 2].health = 1; /* a building hit */
    gs_ach_action(&a, &g_a, &g_b, GC_TEAM_ENEMY, "");
    CHECK_EQ(gs_ach_battle_end(&a, &g_b, 1), 0u);
    gs_ach_battle_start(&a);
    gs_ach_action(&a, &g_a, &g_a, GC_TEAM_ENEMY, "");
    CHECK_EQ(gs_ach_battle_end(&a, &g_a, 1), GS_ACH_BIT(GS_ACH_RUST_A_3));
}

TEST(weapon_achievements)
{
    GsAch a;
    gs_ach_init(&a);
    gs_ach_set_squad(&a, "Archive_A");
    gs_ach_battle_start(&a);
    gc_state_init(&g_a, 8, 8, 1);
    put(&g_a, 0, 0, 0, 3, GC_TEAM_PLAYER, GC_PAWN_MECH);
    put(&g_a, 10, 0, 5, 1, GC_TEAM_ENEMY, 0); /* 5 tiles away */
    g_b = g_a;
    gc_pawn_find(&g_b, 0)->pos = (GcPoint){ 0, 4 }; /* the dash */
    gc_pawn_find(&g_b, 10)->health = 0;
    gc_pawn_find(&g_b, 10)->flags |= GC_PAWN_DEAD;
    CHECK_EQ(gs_ach_attack(&a, &g_a, &g_b, 0, "Prime_Punchmech", 1), 0u); /* no Dash upgrade */
    CHECK_EQ(gs_ach_attack(&a, &g_a, &g_b, 0, "Prime_Punchmech_A", 1), GS_ACH_BIT(GS_ACH_ARCHIVE_A_2));
    /* the Cryo-Launcher: the 4th shot of a battle */
    gs_ach_set_squad(&a, "Pinnacle_B");
    for (int k = 0; k < 3; k++)
        CHECK_EQ(gs_ach_attack(&a, &g_a, &g_a, 0, "Ranged_Ice", 2), 0u);
    CHECK_EQ(gs_ach_attack(&a, &g_a, &g_a, 0, "Ranged_Ice_A", 2), GS_ACH_BIT(GS_ACH_PINNACLE_B_1));
}

TEST(island_and_game)
{
    GsAch a;
    gs_ach_init(&a);
    gs_ach_set_squad(&a, "Rust_A");
    gs_ach_new_game(&a);
    gc_state_init(&g_a, 6, 6, 1);
    put(&g_a, 0, 1, 1, 3, GC_TEAM_PLAYER, GC_PAWN_MECH);
    for (int r = 0; r < 4; r++) {
        gs_ach_battle_start(&a);
        gs_ach_battle_end(&a, &g_a, 1);
        gs_ach_region_end(&a, 2, 3, 0, 1);
    }
    /* 8 reputation, 12 grid power, 4 pods so far */
    CHECK(a.earned & (GS_ACH_BIT(GS_ACH_ISLAND_POWER)));
    CHECK(!(a.earned & (GS_ACH_BIT(GS_ACH_ISLAND_REP))));
    uint64_t got = gs_ach_island_end(&a, 1);
    CHECK(got & (GS_ACH_BIT(GS_ACH_ISLAND_PERFECT)));
    CHECK(got & (GS_ACH_BIT(GS_ACH_ISLAND_BUILDING)));
    CHECK(got & (GS_ACH_BIT(GS_ACH_ISLAND_MECHS)));
    CHECK(!(got & (GS_ACH_BIT(GS_ACH_ARCHIVE_A_3)))); /* another squad's */
    CHECK_EQ(a.isl_rep, 0);                     /* the island's counts start again */
    CHECK_EQ(gs_ach_region_end(&a, 0, 0, 1, 1), GS_ACH_BIT(GS_ACH_RANDOM_1)); /* the 5th pod */
    /* saved and loaded: the counts too */
    char text[1024];
    CHECK(gs_ach_save(&a, text, sizeof text) > 0);
    GsAch b;
    gs_ach_init(&b);
    gs_ach_load(&b, text);
    CHECK_EQ(b.pods, 5);
    CHECK_EQ(b.isl_failed, 1);
    CHECK_EQ(b.earned, a.earned);
    int lv[3] = { 2, 2, 1 };
    CHECK_EQ(gs_ach_pilots(&a, lv, 3), GS_ACH_BIT(GS_ACH_PILOT_MAX));
    CHECK(gs_ach_victory(&a, 1, NULL, NULL, NULL) & GS_ACH_BIT(GS_ACH_VICTORY_ANY));
}

/* the victory medals: one per game length, the best difficulty stays */
TEST(victory_medals)
{
    GsAch a, b;
    gs_ach_init(&a);
    gs_ach_set_squad(&a, "Squad_Heat");
    a.game_islands = 4;
    CHECK_EQ(gs_ach_medal(&a, "Squad_Heat", 2), 0);
    gs_ach_victory(&a, 2, NULL, NULL, NULL);
    a.game_islands = 4;
    gs_ach_victory(&a, 0, NULL, NULL, NULL);
    CHECK_EQ(gs_ach_medal(&a, "Squad_Heat", 2), 3); /* Hard: gold */
    CHECK_EQ(gs_ach_medal(&a, "Heat", 0), 0);
    CHECK_EQ(gs_ach_medal(&a, "Squad_Mist", 2), 0);
    char text[2048];
    CHECK(gs_ach_save(&a, text, sizeof text) > 0);
    gs_ach_init(&b);
    gs_ach_load(&b, text);
    CHECK_EQ(gs_ach_medal(&b, "Squad_Heat", 2), 3);
}

/* 15 Arachnoids on one island: the type has the game's spelling, the upgraded
   one counts too; a unit that was there does not */
TEST(arachnoids_counted)
{
    GsAch a;
    gs_ach_init(&a);
    gs_ach_set_squad(&a, "Spiders");
    gc_state_init(&g_a, 6, 6, 1);
    put(&g_a, 0, 0, 0, 3, GC_TEAM_PLAYER, GC_PAWN_MECH);
    for (int i = 0; i < 15; i++) {
        CHECK(!gs_ach_has(&a, GS_ACH_SPIDERS_1));
        g_b = g_a;
        GcPawn *q = put(&g_b, 1000 + i, i % 6, 1 + i / 6, 1, GC_TEAM_PLAYER, GC_PAWN_ACTIVE);
        snprintf(q->type, sizeof q->type, i % 2 ? "DeployUnit_AracnoidB" : "DeployUnit_Aracnoid");
        uint64_t got = gs_ach_action(&a, &g_a, &g_b, GC_TEAM_PLAYER, "Test");
        CHECK_EQ((got & GS_ACH_BIT(GS_ACH_SPIDERS_1)) != 0, i == 14);
        g_a = g_b;
        gs_ach_action(&a, &g_a, &g_b, GC_TEAM_PLAYER, "Test"); /* nothing new */
    }
    CHECK(gs_ach_has(&a, GS_ACH_SPIDERS_1));
}

TEST(advanced_squads)
{
    GsAch a;
    gs_ach_init(&a);
    gs_ach_set_squad(&a, "Squad_Cataclysm");
    gs_ach_new_game(&a);
    gs_ach_battle_start(&a);
    gc_state_init(&g_a, 8, 8, 5);
    g_a.power = 5;
    put(&g_a, 0, 0, 0, 3, GC_TEAM_PLAYER, GC_PAWN_MECH);
    for (int i = 0; i < 8; i++) {
        g_a.tiles[7 * 8 + i].terrain = 4; /* mountains */
        g_a.tiles[7 * 8 + i].health = 1;
    }
    g_b = g_a;
    for (int i = 0; i < 8; i++) {
        g_b.tiles[7 * 8 + i].terrain = 2; /* destroyed */
        g_b.tiles[6 * 8 + i].flags |= GC_TILE_CRACKED;
    }
    uint64_t got = gs_ach_action(&a, &g_a, &g_b, GC_TEAM_PLAYER, "Test");
    CHECK_EQ(a.game_mountains, 8);
    CHECK_EQ(a.cracked, 8);
    CHECK_EQ(got, 0u);
    GcState c = g_b;
    c.tiles[5 * 8 + 0].flags |= GC_TILE_CRACKED;
    c.tiles[5 * 8 + 1].flags |= GC_TILE_CRACKED;
    CHECK_EQ(gs_ach_action(&a, &g_b, &c, GC_TEAM_PLAYER, "Test"), GS_ACH_BIT(GS_ACH_CATACLYSM_1));
    /* enemies into a chasm: 10 on the island */
    for (int k = 0; k < 10; k++) {
        gc_state_init(&g_a, 6, 6, 5);
        put(&g_a, 10, 2, 2, 2, GC_TEAM_ENEMY, 0);
        g_a.tiles[2 * 6 + 3].terrain = 9;
        g_b = g_a;
        GcPawn *q = gc_pawn_find(&g_b, 10);
        q->pos.x = 3;
        q->health = 0;
        q->flags |= GC_PAWN_DEAD;
        got |= gs_ach_action(&a, &g_a, &g_b, GC_TEAM_PLAYER, "Test");
    }
    CHECK(got & GS_ACH_BIT(GS_ACH_CATACLYSM_2));
    /* another squad's weapon: the Ricochet Rocket's 3 kills (Spiders) */
    gs_ach_set_squad(&a, "Spiders");
    gc_state_init(&g_a, 8, 8, 5);
    put(&g_a, 0, 0, 0, 3, GC_TEAM_PLAYER, GC_PAWN_MECH);
    for (int i = 0; i < 3; i++)
        put(&g_a, 10 + i, 3 + i, 3, 1, GC_TEAM_ENEMY, 0);
    g_b = g_a;
    for (int i = 0; i < 3; i++) {
        gc_pawn_find(&g_b, 10 + i)->health = 0;
        gc_pawn_find(&g_b, 10 + i)->flags |= GC_PAWN_DEAD;
    }
    CHECK(gs_ach_attack(&a, &g_a, &g_b, 0, "Brute_TC_Ricochet_A", 3) & GS_ACH_BIT(GS_ACH_SPIDERS_3));
    /* 7 deaths in one turn (Bomber): 3 here, then 4 in the same turn */
    gs_ach_set_squad(&a, "Bomber");
    gs_ach_battle_start(&a);
    CHECK(!(gs_ach_action(&a, &g_a, &g_b, GC_TEAM_PLAYER, "Test") & GS_ACH_BIT(GS_ACH_BOMBER_2)));
    gc_state_init(&g_a, 8, 8, 5);
    for (int i = 0; i < 4; i++)
        put(&g_a, 20 + i, i, 5, 1, GC_TEAM_ENEMY, 0);
    g_a.turn = g_b.turn;
    g_a.team = g_b.team;
    GcState d = g_a;
    for (int i = 0; i < 4; i++)
        gc_pawn_find(&d, 20 + i)->flags |= GC_PAWN_DEAD;
    CHECK(gs_ach_action(&a, &g_a, &d, GC_TEAM_PLAYER, "Test") & GS_ACH_BIT(GS_ACH_BOMBER_2));
    /* the AP Cannon through a Walking Bomb */
    gc_state_init(&g_a, 8, 8, 5);
    put(&g_a, 0, 0, 2, 3, GC_TEAM_PLAYER, GC_PAWN_MECH);
    GcPawn *bomb = put(&g_a, 5, 1, 2, 1, GC_TEAM_PLAYER, 0);
    snprintf(bomb->type, sizeof bomb->type, "DeployUnit_Bomby");
    put(&g_a, 10, 2, 2, 1, GC_TEAM_ENEMY, 0);
    g_b = g_a;
    gc_pawn_find(&g_b, 10)->flags |= GC_PAWN_DEAD;
    CHECK(gs_ach_attack(&a, &g_a, &g_b, 0, "Brute_PierceShot", 2) & GS_ACH_BIT(GS_ACH_BOMBER_3));
}

TEST(victories_and_challenges)
{
    GsAch a;
    gs_ach_init(&a);
    const char *same[3] = { "PunchMech", "PunchMech", "PunchMech" };
    const char *cls[3] = { "Prime", "Prime", "Prime" };
    int fly[3] = { 1, 1, 1 };
    int len[3] = { 2, 3, 4 };
    const char *sq[4] = { "Archive_A", "Rust_A", "Pinnacle_A", "Detritus_A" };
    uint64_t got = 0;
    for (int g = 0; g < 4; g++) {
        gs_ach_set_squad(&a, sq[g]);
        gs_ach_new_game(&a);
        for (int i = 0; i < len[g < 3 ? g : 2]; i++) {
            gs_ach_region_end(&a, 1, 1, 0, 0);
            got |= gs_ach_island_end(&a, i + 1);
        }
        if (g == 1)
            got |= gs_ach_spend(&a, 60);
        got |= gs_ach_victory(&a, 1, g == 0 ? same : NULL, cls, g == 0 ? fly : NULL);
    }
    CHECK(got & GS_ACH_BIT(GS_ACH_RANDOM_2));
    CHECK(got & GS_ACH_BIT(GS_ACH_CUSTOM_1));
    CHECK(!(got & GS_ACH_BIT(GS_ACH_CUSTOM_2))); /* the same mech: not "different" */
    CHECK(got & GS_ACH_BIT(GS_ACH_CUSTOM_3));
    CHECK(got & GS_ACH_BIT(GS_ACH_VICTORY_ISLANDS));
    CHECK(got & GS_ACH_BIT(GS_ACH_VICTORY_FOUR));
    CHECK(!(got & GS_ACH_BIT(GS_ACH_VICTORY_COMPLETE)));
    CHECK(got & GS_ACH_BIT(GS_ACH_META_REPUTATION));
    CHECK(got & GS_ACH_BIT(GS_ACH_CHALLENGE_PERFECT));
    CHECK(got & GS_ACH_BIT(GS_ACH_META_PERFECT)); /* 2 + 3 + 4 + 4 = 13 perfect islands */
    /* the low grid power (no action under 4 in these games): earned too */
    CHECK(got & GS_ACH_BIT(GS_ACH_CHALLENGE_POWER));
    /* saved and loaded (bits over 32) */
    char text[4096];
    CHECK(gs_ach_save(&a, text, sizeof text) > 0);
    GsAch b;
    gs_ach_init(&b);
    gs_ach_load(&b, text);
    CHECK(b.earned == a.earned);
    CHECK_EQ(b.won_squads, a.won_squads);
    CHECK_EQ(b.spent_total, 60);
    /* a record saved with "squads 0": Rift Walkers stay open (2026-12-10) */
    {
        GsAch z;
        gs_ach_init(&z);
        gs_ach_load(&z, "squads 0\nAch_Random_1 1\n");
        CHECK(z.squads & 1);
        CHECK_EQ(gs_ach_coins(&z), 1);
    }
    /* a game with grid power under 4: no Challenge_Power from it */
    GsAch c;
    gs_ach_init(&c);
    gs_ach_new_game(&c);
    gc_state_init(&g_a, 6, 6, 3);
    g_a.power = 3;
    gs_ach_battle_start(&c);
    gs_ach_action(&c, &g_a, &g_a, GC_TEAM_ENEMY, "");
    for (int i = 0; i < 3; i++)
        CHECK(!(gs_ach_island_end(&c, i + 1) & GS_ACH_BIT(GS_ACH_CHALLENGE_POWER)));
}

/* the achievements of 2026-12-23: Lightning War, Overpowered, Hard Victory,
   no upgrades, no pods, Boosted */
TEST(time_power_and_challenges)
{
    GsAch a;
    gs_ach_init(&a);
    gs_ach_set_squad(&a, "Squad_Detritus_A");
    gs_ach_new_game(&a);
    gs_ach_island_end(&a, 1);
    CHECK_EQ(gs_ach_play_time(&a, 600), 0); /* one island */
    gs_ach_island_end(&a, 1);
    CHECK_EQ(gs_ach_play_time(&a, 1800), 0); /* 30 minutes are too long */
    CHECK_EQ(gs_ach_play_time(&a, 1799), GS_ACH_BIT(GS_ACH_DETRITUS_A_2));
    CHECK_EQ(gs_ach_overflow(&a, 4), 0); /* another squad's */
    gs_ach_weapon(&a, "Prime_Lightning");
    gs_ach_weapon(&a, "~Prime_Leap_A"); /* not powered */
    gs_ach_weapon(&a, "");
    uint64_t got = gs_ach_island_end(&a, 1);
    CHECK(got & GS_ACH_BIT(GS_ACH_CHALLENGE_MODS));
    CHECK(got & GS_ACH_BIT(GS_ACH_CHALLENGE_PODS));
    CHECK(!(gs_ach_victory(&a, 1, NULL, NULL, NULL) & GS_ACH_BIT(GS_ACH_VICTORY_HARD)));
    CHECK(gs_ach_victory(&a, 2, NULL, NULL, NULL) & GS_ACH_BIT(GS_ACH_VICTORY_HARD));
    /* another game: an upgrade and a pod; the record keeps the upgrade */
    GsAch b, c;
    gs_ach_init(&b);
    gs_ach_set_squad(&b, "Rust_A");
    gs_ach_new_game(&b);
    gs_ach_weapon(&b, "Ranged_Dual_AB");
    gs_ach_region_end(&b, 0, 0, 0, 1);
    char text[4096];
    CHECK(gs_ach_save(&b, text, sizeof text) > 0);
    gs_ach_init(&c);
    gs_ach_load(&c, text);
    gs_ach_set_squad(&c, "Rust_A");
    got = 0;
    for (int i = 0; i < 3; i++)
        got |= gs_ach_island_end(&c, 1) | gs_ach_play_time(&c, 60);
    CHECK(!(got & (GS_ACH_BIT(GS_ACH_CHALLENGE_MODS) | GS_ACH_BIT(GS_ACH_CHALLENGE_PODS) | GS_ACH_BIT(GS_ACH_DETRITUS_A_2))));
    CHECK_EQ(gs_ach_overflow(&c, 2), 0);
    CHECK_EQ(gs_ach_overflow(&c, 4), GS_ACH_BIT(GS_ACH_RUST_A_1));
    /* Boosted: 8 in one mission */
    static GcState z;
    gs_ach_set_squad(&c, "Squad_Heat");
    gs_ach_battle_start(&c);
    gc_state_init(&g_a, 6, 6, 3);
    put(&g_a, 0, 1, 1, 3, GC_TEAM_PLAYER, GC_PAWN_MECH);
    z = g_a;
    z.pawns[0].boosted = 1;
    for (int i = 0; i < 7; i++)
        CHECK_EQ(gs_ach_action(&c, &g_a, &z, GC_TEAM_PLAYER, "") & GS_ACH_BIT(GS_ACH_HEAT_1), 0);
    gs_ach_action(&c, &z, &z, GC_TEAM_PLAYER, ""); /* still boosted: no new one */
    CHECK(gs_ach_action(&c, &g_a, &z, GC_TEAM_PLAYER, "") & GS_ACH_BIT(GS_ACH_HEAT_1));
}

/* coins and squad purchases (docs/research/unlocks.md: 1 coin an
   achievement; prices 2, 2, 3, 3, 3, 3, 4, Secret 25, AE 4; the first
   purchase earns Global_Meta_Unlock) */
TEST(coins_and_squads)
{
    GsAch a;
    gs_ach_init(&a);
    CHECK_EQ(a.squads, 1);
    CHECK_EQ(gs_ach_coins(&a), 0);
    uint64_t got = 0;
    CHECK_EQ(gs_ach_buy_squad(&a, 1, &got), -1); /* no coins */
    a.earned = GS_ACH_BIT(GS_ACH_VICTORY_ANY) | GS_ACH_BIT(GS_ACH_META_BLOCK) | GS_ACH_BIT(GS_ACH_ISLAND_PERFECT);
    CHECK_EQ(gs_ach_coins(&a), 3);
    CHECK_EQ(gs_ach_buy_squad(&a, 1, &got), 0); /* Rusting Hulks, 2 */
    CHECK(got & GS_ACH_BIT(GS_ACH_META_UNLOCK));
    CHECK_EQ(gs_ach_coins(&a), 2); /* 4 earned (with the unlock) less 2 */
    CHECK_EQ(gs_ach_buy_squad(&a, 1, &got), -1); /* bought already */
    CHECK_EQ(gs_ach_buy_squad(&a, 10, &got), -1); /* the Secret Squad: 25 */
    CHECK_EQ(gs_ach_squad_price(10), 25);
    CHECK_EQ(gs_ach_squad_price(8), -1); /* Random Squad: no price */
    CHECK_EQ(gs_ach_squad_price(15), 4); /* Cataclysm, the last */
    CHECK_EQ(gs_ach_squad_price(16), -1);
    char text[4096];
    CHECK(gs_ach_save(&a, text, sizeof text) > 0);
    GsAch b;
    gs_ach_init(&b);
    gs_ach_load(&b, text);
    CHECK_EQ(b.squads, 3);
    CHECK_EQ(gs_ach_coins(&b), 2);
}

TEST(the_later_seven)
{
    GsAch a;
    uint64_t got;
    gs_ach_init(&a);
    gs_ach_set_squad(&a, "Squad_Archive_B");
    gc_state_init(&g_a, 6, 6, 1);
    put(&g_a, 0, 1, 1, 3, GC_TEAM_PLAYER, GC_PAWN_MECH | GC_PAWN_ARMOR);
    /* the core counts the armor: 1 a weapon hit, none for a hit with acid */
    GcDamage hit;
    memset(&hit, 0, sizeof hit);
    hit.x = 1, hit.y = 1, hit.damage = 1, hit.push = 4, hit.terrain = 10;
    for (int k = 0; k < 5; k++)
        gc_apply_effect(&g_a, &hit, 1);
    CHECK_EQ(g_a.armor_took, 5);
    CHECK_EQ(gc_pawn_find(&g_a, 0)->health, 3);
    gc_pawn_find(&g_a, 0)->flags |= GC_PAWN_ACID;
    gc_apply_effect(&g_a, &hit, 1);
    CHECK_EQ(g_a.armor_took, 5);
    got = gs_ach_action(&a, &g_a, &g_a, GC_TEAM_ENEMY, "");
    CHECK_EQ(got, GS_ACH_HI);
    CHECK_EQ(gs_ach_take(&a, &got), GS_ACH_ARCHIVE_B_1);
    CHECK_EQ(gs_ach_take(&a, &got), -1);
    CHECK_EQ(gs_ach_action(&a, &g_a, &g_a, GC_TEAM_ENEMY, ""), 0); /* once */
    /* Electric Smoke */
    gs_ach_set_squad(&a, "Squad_Rust_A");
    gc_state_init(&g_a, 6, 6, 1);
    put(&g_a, 7, 2, 2, 20, GC_TEAM_ENEMY, 0);
    g_a.tiles[2 * 6 + 2].flags |= GC_TILE_SMOKE;
    g_a.smoke_damage = 2;
    for (int k = 0; k < 5; k++)
        gc_storm(&g_a);
    CHECK_EQ(gs_ach_battle_end(&a, &g_a, 0), 0);
    gc_storm(&g_a);
    CHECK_EQ(gs_ach_battle_end(&a, &g_a, 0), GS_ACH_HI);
    CHECK(gs_ach_has(&a, GS_ACH_RUST_A_2));
    /* the counts across games */
    CHECK_EQ(gs_ach_rescue(&a, 99999), 0);
    CHECK_EQ(gs_ach_rescue(&a, 1), GS_ACH_HI);
    CHECK_EQ(gs_ach_unlocked(&a, 5), 0);
    CHECK(gs_ach_unlocked(&a, 6));
    CHECK(!gs_ach_final(&a, 2) && gs_ach_final(&a, 3));
    CHECK(gs_ach_face(&a) && !gs_ach_face(&a));
    CHECK_EQ(gs_ach_coins(&a), 6);
    /* the record */
    char text[4096];
    GsAch b;
    CHECK(gs_ach_save(&a, text, sizeof text) > 0);
    gs_ach_init(&b);
    gs_ach_load(&b, text);
    CHECK_EQ(b.earned_hi, a.earned_hi);
    CHECK_EQ(b.rescued_total, 100000);
}

TEST(no_new_equipment)
{
    const char *const pilots[3] = { "Pilot_Original", "Pilot_Rust", "Pilot_Pinnacle" };
    const char *const dead[3] = { "Pilot_Rust", "Pilot_Artificial", "Pilot_Pinnacle" };
    const char *const other[3] = { "Pilot_Genius", "Pilot_Rust", "Pilot_Pinnacle" };
    const char *const w0[6] = { "Prime_Punchmech", "", "Brute_Tankmech", "", "Ranged_Artillerymech", "" };
    const char *const w1[6] = { "Prime_Punchmech_A", "Ranged_Artillerymech_AB", "~Brute_Tankmech", "", "", "" };
    const char *const w2[6] = { "Prime_Punchmech", "Passive_Leech", "", "", "", "" };
    GsAch a;
    for (int run = 0; run < 4; run++) {
        gs_ach_init(&a);
        gs_ach_new_game(&a);
        gs_ach_kit(&a, pilots, w0);
        gs_ach_kit(&a, dead, w1); /* upgrades, a swap, an AI pilot: nothing new */
        if (run == 1)
            gs_ach_kit(&a, other, w0);
        if (run == 2)
            gs_ach_kit(&a, pilots, w2);
        for (int k = 0; k < 3; k++)
            gs_ach_island_end(&a, k);
        CHECK_EQ(gs_ach_has(&a, GS_ACH_CHALLENGE_NEW), run == 0 || run == 3);
    }
    gs_ach_init(&a); /* a game from before this count */
    a.game_islands = 2;
    gs_ach_kit(&a, pilots, w0);
    gs_ach_island_end(&a, 3);
    CHECK(!gs_ach_has(&a, GS_ACH_CHALLENGE_NEW));
    CHECK_EQ(gs_ach_squad_index("Squad_Custom"), 9);
    CHECK_EQ(gs_ach_squad_index("Rust_A"), 1);
    CHECK_EQ(gs_ach_squad_index(""), -1);
}

/* the profile's islands (VM 2026-12-24): a new one has the first only; N
   islands secured in a timeline unlock island N, once; a record from before
   the locks keeps every island */
TEST(islands_unlock)
{
    GsAch a, b;
    char text[4096];
    gs_ach_init(&a);
    CHECK_EQ(a.unlocked_island, 0);
    CHECK_EQ(gs_ach_unlock_island(&a, 0), 0);
    CHECK_EQ(gs_ach_unlock_island(&a, 1), 1);
    CHECK_EQ(gs_ach_unlock_island(&a, 1), 0);
    CHECK_EQ(gs_ach_unlock_island(&a, 2), 2);
    CHECK(gs_ach_save(&a, text, sizeof text) > 0);
    gs_ach_init(&b);
    gs_ach_load(&b, text);
    CHECK_EQ(b.unlocked_island, 2);
    gs_ach_new_game(&b); /* another timeline: they stay open */
    CHECK_EQ(gs_ach_unlock_island(&b, 1), 0);
    CHECK_EQ(b.unlocked_island, 2);
    CHECK_EQ(gs_ach_unlock_island(&b, 4), 3);
    CHECK_EQ(gs_ach_unlock_island(&b, 4), 0);
    gs_ach_init(&b);
    gs_ach_load(&b, "squads 3\n");
    CHECK_EQ(b.unlocked_island, 3);
    CHECK_EQ(b.opening, 1);
    CHECK_EQ(b.tips_hide, 1); /* a player from before the tips: they stay off, Options has the switch */
    gs_ach_init(&b);
    CHECK_EQ(b.tips_hide, 0);
    b.tips[1] = 5, b.tips_hide = 1;
    CHECK(gs_ach_save(&b, text, sizeof text) > 0);
    gs_ach_init(&b);
    gs_ach_load(&b, text);
    CHECK_EQ(b.tips[1], 5);
    CHECK_EQ(b.tips_hide, 1);
    gs_ach_new_game(&b);
    CHECK_EQ(b.tips[1], 5);
    gs_ach_init(&b);
    gs_ach_load(&b, "");
    CHECK_EQ(b.unlocked_island, 0);
}

int main(void)
{
    RUN(islands_unlock);
    RUN(the_later_seven);
    RUN(no_new_equipment);
    RUN(weapon_achievements);
    RUN(island_and_game);
    RUN(squad_achievements_need_their_squad);
    RUN(drown_three_in_one_battle);
    RUN(battle_end_and_record);
    RUN(no_damage_battle);
    RUN(victory_medals);
    RUN(arachnoids_counted);
    RUN(advanced_squads);
    RUN(victories_and_challenges);
    RUN(time_power_and_challenges);
    RUN(coins_and_squads);
    return test_report();
}
