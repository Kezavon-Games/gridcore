/* Achievements: see gs_achieve.h. The conditions follow the game's texts
 * (Achievements.csv); how the game's engine counts the edge cases (a bump
 * as a push, overkill damage, a bought grid power) is not measured: CLOSE
 * MODEL each. */
#include "gs_achieve.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const struct {
    const char *id;
    const char *squad; /* NULL: any squad */
} k_ach[GS_ACH_COUNT] = {
    [GS_ACH_VICTORY_ANY] = { "Ach_Global_Victory_Any", NULL },
    [GS_ACH_META_BLOCK] = { "Ach_Global_Meta_Block", NULL },
    [GS_ACH_ISLAND_PERFECT] = { "Ach_Global_Island_Perfect", NULL },
    [GS_ACH_ISLAND_BUILDING] = { "Ach_Global_Island_Building", NULL },
    [GS_ACH_ISLAND_MECHS] = { "Ach_Global_Island_Mechs", NULL },
    [GS_ACH_ISLAND_POWER] = { "Ach_Global_Island_Power", NULL },
    [GS_ACH_ISLAND_REP] = { "Ach_Global_Island_Rep", NULL },
    [GS_ACH_PILOT_MAX] = { "Ach_Global_Pilot_Max", NULL },
    [GS_ACH_PILOT_THREE] = { "Ach_Global_Pilot_Three", NULL },
    [GS_ACH_RANDOM_1] = { "Ach_Random_1", NULL },
    [GS_ACH_RANDOM_3] = { "Ach_Random_3", NULL },
    [GS_ACH_ARCHIVE_A_1] = { "Ach_Archive_A_1", "Archive_A" },
    [GS_ACH_ARCHIVE_A_2] = { "Ach_Archive_A_2", "Archive_A" },
    [GS_ACH_ARCHIVE_A_3] = { "Ach_Archive_A_3", "Archive_A" },
    [GS_ACH_ARCHIVE_B_2] = { "Ach_Archive_B_2", "Archive_B" },
    [GS_ACH_ARCHIVE_B_3] = { "Ach_Archive_B_3", "Archive_B" },
    [GS_ACH_RUST_A_3] = { "Ach_Rust_A_3", "Rust_A" },
    [GS_ACH_RUST_B_1] = { "Ach_Rust_B_1", "Rust_B" },
    [GS_ACH_RUST_B_2] = { "Ach_Rust_B_2", "Rust_B" },
    [GS_ACH_RUST_B_3] = { "Ach_Rust_B_3", "Rust_B" },
    [GS_ACH_PINNACLE_A_1] = { "Ach_Pinnacle_A_1", "Pinnacle_A" },
    [GS_ACH_PINNACLE_A_2] = { "Ach_Pinnacle_A_2", "Pinnacle_A" },
    [GS_ACH_PINNACLE_A_3] = { "Ach_Pinnacle_A_3", "Pinnacle_A" },
    [GS_ACH_PINNACLE_B_1] = { "Ach_Pinnacle_B_1", "Pinnacle_B" },
    [GS_ACH_PINNACLE_B_2] = { "Ach_Pinnacle_B_2", "Pinnacle_B" },
    [GS_ACH_PINNACLE_B_3] = { "Ach_Pinnacle_B_3", "Pinnacle_B" },
    [GS_ACH_DETRITUS_A_1] = { "Ach_Detritus_A_1", "Detritus_A" },
    [GS_ACH_DETRITUS_A_3] = { "Ach_Detritus_A_3", "Detritus_A" },
    [GS_ACH_DETRITUS_B_1] = { "Ach_Detritus_B_1", "Detritus_B" },
    [GS_ACH_DETRITUS_B_2] = { "Ach_Detritus_B_2", "Detritus_B" },
    [GS_ACH_DETRITUS_B_3] = { "Ach_Detritus_B_3", "Detritus_B" },
    [GS_ACH_VICTORY_ISLANDS] = { "Ach_Global_Victory_Islands", NULL },
    [GS_ACH_VICTORY_FOUR] = { "Ach_Global_Victory_Four", NULL },
    [GS_ACH_VICTORY_COMPLETE] = { "Ach_Global_Victory_Complete", NULL },
    [GS_ACH_META_REPUTATION] = { "Ach_Global_Meta_Reputation", NULL },
    [GS_ACH_META_PERFECT] = { "Ach_Global_Meta_Perfect", NULL },
    [GS_ACH_CHALLENGE_POWER] = { "Ach_Global_Challenge_Power", NULL },
    [GS_ACH_CHALLENGE_PERFECT] = { "Ach_Global_Challenge_Perfect", NULL },
    [GS_ACH_RANDOM_2] = { "Ach_Random_2", NULL },
    [GS_ACH_CUSTOM_1] = { "Ach_Custom_1", NULL },
    [GS_ACH_CUSTOM_2] = { "Ach_Custom_2", NULL },
    [GS_ACH_CUSTOM_3] = { "Ach_Custom_3", NULL },
    [GS_ACH_BOMBER_1] = { "Ach_Squad_Bomber_1", "Bomber" },
    [GS_ACH_BOMBER_2] = { "Ach_Squad_Bomber_2", "Bomber" },
    [GS_ACH_BOMBER_3] = { "Ach_Squad_Bomber_3", "Bomber" },
    [GS_ACH_SPIDERS_1] = { "Ach_Squad_Spiders_1", "Spiders" },
    [GS_ACH_SPIDERS_2] = { "Ach_Squad_Spiders_2", "Spiders" },
    [GS_ACH_SPIDERS_3] = { "Ach_Squad_Spiders_3", "Spiders" },
    [GS_ACH_MIST_1] = { "Ach_Squad_Mist_1", "Mist" },
    [GS_ACH_MIST_2] = { "Ach_Squad_Mist_2", "Mist" },
    [GS_ACH_MIST_3] = { "Ach_Squad_Mist_3", "Mist" },
    [GS_ACH_HEAT_2] = { "Ach_Squad_Heat_2", "Heat" },
    [GS_ACH_HEAT_3] = { "Ach_Squad_Heat_3", "Heat" },
    [GS_ACH_CATACLYSM_1] = { "Ach_Squad_Cataclysm_1", "Cataclysm" },
    [GS_ACH_CATACLYSM_2] = { "Ach_Squad_Cataclysm_2", "Cataclysm" },
    [GS_ACH_CATACLYSM_3] = { "Ach_Squad_Cataclysm_3", "Cataclysm" },
    [GS_ACH_META_UNLOCK] = { "Ach_Global_Meta_Unlock", NULL },
    [GS_ACH_DETRITUS_A_2] = { "Ach_Detritus_A_2", "Detritus_A" },
    [GS_ACH_RUST_A_1] = { "Ach_Rust_A_1", "Rust_A" },
    [GS_ACH_HEAT_1] = { "Ach_Squad_Heat_1", "Heat" },
    [GS_ACH_VICTORY_HARD] = { "Ach_Global_Victory_Hard", NULL },
    [GS_ACH_CHALLENGE_MODS] = { "Ach_Global_Challenge_Mods", NULL },
    [GS_ACH_CHALLENGE_PODS] = { "Ach_Global_Challenge_Pods", NULL },
    [GS_ACH_ARCHIVE_B_1] = { "Ach_Archive_B_1", "Archive_B" },
    [GS_ACH_RUST_A_2] = { "Ach_Rust_A_2", "Rust_A" },
    [GS_ACH_META_RESCUE] = { "Ach_Global_Meta_Rescue", NULL },
    [GS_ACH_PILOT_UNLOCKED] = { "Ach_Global_Pilot_Unlocked", NULL },
    [GS_ACH_PILOT_FINAL] = { "Ach_Global_Pilot_Final", NULL },
    [GS_ACH_PILOT_FACE] = { "Ach_Global_Pilot_Face", NULL },
    [GS_ACH_CHALLENGE_NEW] = { "Ach_Global_Challenge_New", NULL },
};

/* the primary squads (Victory_Four, Victory_Complete): the game's squad keys
   (Squad_X) without Random and Custom */
static const char *const k_primary[] = { "Archive_A", "Rust_A",  "Pinnacle_A", "Detritus_A", "Archive_B",
                                         "Rust_B",    "Pinnacle_B", "Detritus_B", "Secret",    "Bomber",
                                         "Spiders",   "Mist",    "Heat",       "Cataclysm" };
#define NPRIMARY (int)(sizeof k_primary / sizeof k_primary[0])
/* the squad keys by the game's index (the medals) */
static const char *const k_squad[GS_ACH_SQUADS] = { "Archive_A", "Rust_A",     "Pinnacle_A", "Detritus_A", "Archive_B", "Rust_B",
                                                    "Pinnacle_B", "Detritus_B", "Random",     "Custom",     "Secret",    "Bomber",
                                                    "Spiders",   "Mist",       "Heat",       "Cataclysm" };

#define TERRAIN_WATER 3
#define TERRAIN_MOUNTAIN 4
#define TERRAIN_HOLE 9

_Static_assert(GS_ACH_CHALLENGE_PODS + 1 == GS_ACH_LOW && GS_ACH_COUNT - GS_ACH_LOW <= 32, "the bits of the achievements");

int gs_ach_has(const GsAch *a, int i)
{
    if (i < 0 || i >= GS_ACH_COUNT)
        return 0;
    return i < GS_ACH_LOW ? (int)((a->earned >> i) & 1) : (int)((a->earned_hi >> (i - GS_ACH_LOW)) & 1);
}

static void set_earned(GsAch *a, int i)
{
    if (i < GS_ACH_LOW)
        a->earned |= (uint64_t)1 << i;
    else
        a->earned_hi |= (uint32_t)1 << (i - GS_ACH_LOW);
}

int gs_ach_take(GsAch *a, uint64_t *got)
{
    for (int i = 0; i < GS_ACH_LOW; i++)
        if (*got & ((uint64_t)1 << i)) {
            *got &= ~((uint64_t)1 << i);
            return i;
        }
    for (int k = 0; (*got & GS_ACH_HI) && k < 32; k++)
        if (a->fresh_hi & ((uint32_t)1 << k)) {
            a->fresh_hi &= ~((uint32_t)1 << k);
            return GS_ACH_LOW + k;
        }
    *got &= ~GS_ACH_HI;
    return -1;
}

const char *gs_ach_id(int i) { return i >= 0 && i < GS_ACH_COUNT ? k_ach[i].id : ""; }

void gs_ach_init(GsAch *a)
{
    memset(a, 0, sizeof *a);
    a->squads = 1; /* Rift Walkers */
}

int gs_ach_squad_price(int index)
{
    /* getStartingSquad index (engine_api.txt SQUAD_x): 0 to 7 Archive_A,
       Rust_A, Pinnacle_A, Detritus_A, Archive_B, Rust_B, Pinnacle_B,
       Detritus_B; 8 and 9 Random and Custom Squad (not bought, no list
       here); 10 Secret; 11 to 15 Bomber, Spiders, Mist, Heat, Cataclysm */
    static const int k_price[GS_ACH_SQUADS] = { 0, 2, 2, 3, 3, 3, 3, 4, -1, -1, 25, 4, 4, 4, 4, 4 };
    return index >= 0 && index < GS_ACH_SQUADS ? k_price[index] : -1;
}

int gs_ach_coins(const GsAch *a)
{
    int earned = 0;
    for (int i = 0; i < GS_ACH_COUNT; i++)
        earned += gs_ach_has(a, i);
    int spent = 0;
    for (int k = 1; k < GS_ACH_SQUADS; k++)
        if ((a->squads & (1 << k)) && gs_ach_squad_price(k) > 0)
            spent += gs_ach_squad_price(k);
    /* not below 0: before 2026-12-22 the Secret Squad was sold for 4 */
    return earned > spent ? earned - spent : 0;
}

int gs_ach_buy_squad(GsAch *a, int index, uint64_t *got)
{
    int price = gs_ach_squad_price(index);
    if (price < 0 || (a->squads & (1 << index)) || gs_ach_coins(a) < price)
        return -1;
    a->squads |= 1 << index;
    if (got && !gs_ach_has(a, GS_ACH_META_UNLOCK)) {
        set_earned(a, GS_ACH_META_UNLOCK);
        *got |= GS_ACH_BIT(GS_ACH_META_UNLOCK);
    }
    return 0;
}

int gs_ach_squad_index(const char *squad)
{
    if (squad && strncmp(squad, "Squad_", 6) == 0)
        squad += 6;
    for (int k = 0; squad && k < GS_ACH_SQUADS; k++)
        if (strcmp(squad, k_squad[k]) == 0)
            return k;
    return -1;
}

void gs_ach_set_squad(GsAch *a, const char *squad)
{
    if (!squad)
        squad = "";
    if (strncmp(squad, "Squad_", 6) == 0)
        squad += 6;
    snprintf(a->squad, sizeof a->squad, "%s", squad);
}

static void island_clear(GsAch *a)
{
    a->isl_failed = a->isl_rep = a->isl_power = a->isl_hurt_mech = a->isl_hurt_bld = a->isl_mech_lost = 0;
    a->isl_healed = a->isl_pits = a->isl_spiders = 0;
}

void gs_ach_new_game(GsAch *a)
{
    island_clear(a);
    a->pods = a->islands_no_loss = 0;
    a->game_islands = a->game_blocked = a->game_low_power = a->game_failed = a->game_spent = a->game_moved = 0;
    a->game_mountains = a->game_mods = a->game_known = a->game_new = 0;
    memset(a->kit_pilot, 0, sizeof a->kit_pilot);
    memset(a->kit_weapon, 0, sizeof a->kit_weapon);
}

void gs_ach_battle_start(GsAch *a)
{
    a->drowned = a->enemy_kills = a->kills = a->healed = a->hurt_mech = a->hurt_bld = 0;
    a->shield_blocks = a->cryo_shots = a->cracked = a->boosts = 0;
    a->turn_seen = -1;
    a->turn_deaths = 0;
}

/* bit of achievement i when it is newly earned now (its squad's only) */
static uint64_t earn(GsAch *a, int i)
{
    if (gs_ach_has(a, i))
        return 0;
    if (k_ach[i].squad && strcmp(a->squad, k_ach[i].squad) != 0)
        return 0;
    set_earned(a, i);
    if (i >= GS_ACH_LOW)
        a->fresh_hi |= (uint32_t)1 << (i - GS_ACH_LOW);
    return GS_ACH_BIT(i);
}

static const GcPawn *find(const GcState *st, int32_t id)
{
    for (int i = 0; i < st->pawn_count; i++)
        if (st->pawns[i].id == id)
            return &st->pawns[i];
    return NULL;
}

static int alive(const GcPawn *p) { return p && p->health > 0 && !(p->flags & GC_PAWN_DEAD); }

static int on_board(const GcState *st, GcPoint p) { return p.x >= 0 && p.y >= 0 && p.x < st->width && p.y < st->height; }

static int dist(GcPoint a, GcPoint b) { return abs(a.x - b.x) + abs(a.y - b.y); }

/* where pawn r of before died in after: the core's death list, else its
   tile in after, else its tile before */
static GcPoint died_at(const GcPawn *r, const GcPawn *q, const GcState *after)
{
    for (int k = 0; k < after->death_count && k < 8; k++)
        if (after->deaths[k].id == r->id)
            return after->deaths[k].pos;
    if (q && on_board(after, q->pos))
        return q->pos;
    return r->pos;
}

uint64_t gs_ach_action(GsAch *a, const GcState *before, const GcState *after, int actor_team, const char *weapon)
{
    uint64_t got = 0;
    int pushed = 0, lasered = 0, big = 0, deaths = 0;
    int laser = weapon && strstr(weapon, "Laser") != NULL;
    for (int i = 0; i < before->pawn_count; i++) {
        const GcPawn *r = &before->pawns[i];
        if (!alive(r) || !on_board(before, r->pos))
            continue;
        const GcPawn *q = find(after, r->id);
        int dead = !alive(q);
        int lost = r->health - (dead ? 0 : q->health);
        if (lost >= 8)
            big = 1; /* the unit's health lost: overkill damage is not seen (CLOSE MODEL) */
        /* a shield that took a hit: gone, no health lost (the player's side) */
        if (r->team != GC_TEAM_ENEMY && (r->flags & GC_PAWN_SHIELD) && q && !dead && !(q->flags & GC_PAWN_SHIELD) &&
            lost == 0)
            a->shield_blocks++;
        if (dead)
            deaths++;
        if (r->flags & GC_PAWN_MECH) {
            a->boosts += q && !dead && q->boosted > 0 && r->boosted <= 0;
            if (q && q->health > r->health) {
                a->healed += q->health - r->health;
                a->isl_healed += q->health - r->health;
            }
            if (lost > 0)
                a->hurt_mech = 1;
        }
        if (r->team != GC_TEAM_ENEMY)
            continue;
        if (laser && lost > 0)
            lasered++;
        if (q && on_board(after, q->pos) && (q->pos.x != r->pos.x || q->pos.y != r->pos.y) && actor_team == GC_TEAM_PLAYER)
            pushed++;
        if (!dead)
            continue;
        a->kills++;
        if (actor_team == GC_TEAM_ENEMY)
            a->enemy_kills++;
        GcPoint at = died_at(r, q, after);
        const GcTile *t = on_board(after, at) ? &after->tiles[at.y * after->width + at.x] : NULL;
        if (t && t->terrain == TERRAIN_WATER && !(r->flags & GC_PAWN_FLYING)) /* died in water */
            a->drowned++;
        if (t && t->terrain == TERRAIN_HOLE && !(r->flags & GC_PAWN_FLYING)) /* fell into a chasm */
            a->isl_pits++;
    }
    /* the deaths of one turn (a team's turn: CLOSE MODEL) */
    int key = after->turn * 16 + after->team;
    if (key != a->turn_seen) {
        a->turn_seen = key;
        a->turn_deaths = 0;
    }
    a->turn_deaths += deaths;
    /* Arachnoids made: a new unit of the type DeployUnit_Aracnoid (the game's spelling) or its upgrade */
    for (int i = 0; i < after->pawn_count; i++)
        if (strncmp(after->pawns[i].type, "DeployUnit_Aracnoid", 19) == 0 && !find(before, after->pawns[i].id))
            a->isl_spiders++;
    if (a->boosts >= 8)
        got |= earn(a, GS_ACH_HEAT_1);
    if (after->armor_took >= 5) /* the core counts them for the battle: 1 a hit */
        got |= earn(a, GS_ACH_ARCHIVE_B_1);
    if (after->smoke_hurt >= 12)
        got |= earn(a, GS_ACH_RUST_A_2);
    if (after->power < 4)
        a->game_low_power = 1;
    /* buildings: a lost health point is building damage; a shield that took
       the hit instead counts as a block */
    for (int k = 0; k < before->width * before->height && k < after->width * after->height; k++) {
        const GcTile *t0 = &before->tiles[k], *t1 = &after->tiles[k];
        if ((t0->flags & GC_TILE_BUILDING) && t1->health < t0->health)
            a->hurt_bld = 1;
        if ((t0->flags & GC_TILE_BUILDING) && (t0->flags & GC_TILE_SHIELD) && !(t1->flags & GC_TILE_SHIELD) &&
            t1->health == t0->health)
            a->shield_blocks++;
        if (actor_team == GC_TEAM_PLAYER && !(t0->flags & GC_TILE_CRACKED) && (t1->flags & GC_TILE_CRACKED))
            a->cracked++;
        if (actor_team == GC_TEAM_PLAYER && t0->terrain == TERRAIN_MOUNTAIN && t1->terrain != TERRAIN_MOUNTAIN)
            a->game_mountains++;
    }
    int burning = 0;
    for (int i = 0; i < after->pawn_count; i++) {
        const GcPawn *q = &after->pawns[i];
        burning += q->team == GC_TEAM_ENEMY && alive(q) && on_board(after, q->pos) && (q->flags & GC_PAWN_FIRE);
    }
    if (a->drowned >= 3)
        got |= earn(a, GS_ACH_ARCHIVE_A_1);
    if (a->enemy_kills >= 4)
        got |= earn(a, GS_ACH_ARCHIVE_B_2);
    if (pushed >= 3)
        got |= earn(a, GS_ACH_ARCHIVE_B_3);
    if (burning >= 5)
        got |= earn(a, GS_ACH_RUST_B_3);
    if (lasered >= 4 && actor_team == GC_TEAM_PLAYER)
        got |= earn(a, GS_ACH_PINNACLE_A_2);
    if (a->shield_blocks >= 4)
        got |= earn(a, GS_ACH_PINNACLE_A_3);
    if (a->healed >= 10)
        got |= earn(a, GS_ACH_DETRITUS_B_1);
    if (big && actor_team == GC_TEAM_PLAYER)
        got |= earn(a, GS_ACH_DETRITUS_B_3);
    if (a->turn_deaths >= 7)
        got |= earn(a, GS_ACH_BOMBER_2);
    if (a->isl_spiders >= 15)
        got |= earn(a, GS_ACH_SPIDERS_1);
    if (a->isl_healed >= 12)
        got |= earn(a, GS_ACH_MIST_1);
    if (a->cracked >= 10)
        got |= earn(a, GS_ACH_CATACLYSM_1);
    if (a->isl_pits >= 10)
        got |= earn(a, GS_ACH_CATACLYSM_2);
    if (a->game_mountains >= 20)
        got |= earn(a, GS_ACH_CATACLYSM_3);
    return got;
}

static int starts(const char *s, const char *p) { return s && strncmp(s, p, strlen(p)) == 0; }

uint64_t gs_ach_attack(GsAch *a, const GcState *before, const GcState *after, int32_t shooter, const char *weapon,
                       int nrows)
{
    uint64_t got = gs_ach_action(a, before, after, GC_TEAM_PLAYER, weapon);
    const GcPawn *me = find(before, shooter);
    GcPoint from = me ? me->pos : (GcPoint){ -1, -1 };
    int kills = 0, far_kill = 0, pull_kill = 0, moved4 = 0, lit = 0, damage = 0, moved = 0, steps = 0, bomb_kill = 0;
    for (int i = 0; i < before->pawn_count; i++) {
        const GcPawn *r = &before->pawns[i];
        if (!alive(r) || !on_board(before, r->pos))
            continue;
        const GcPawn *q = find(after, r->id);
        if (q && alive(q) && on_board(after, q->pos) && dist(q->pos, r->pos) >= 4)
            moved4 = 1;
        if (q && alive(q) && on_board(after, q->pos) && dist(q->pos, r->pos) > 0)
            moved++;
        damage += r->health - (alive(q) ? q->health : 0) > 0 ? r->health - (alive(q) ? q->health : 0) : 0;
        if (r->team == GC_TEAM_ENEMY && q && alive(q) && on_board(after, q->pos))
            steps += dist(q->pos, r->pos);
        if (r->team == GC_TEAM_ENEMY && !(r->flags & GC_PAWN_FIRE) && alive(q) && (q->flags & GC_PAWN_FIRE))
            lit++;
        if (r->team != GC_TEAM_ENEMY || alive(q))
            continue;
        kills++;
        /* a Walking Bomb (DeployUnit_Bomby) on the line from the shooter to it */
        for (int k = 0; me && k < before->pawn_count && !bomb_kill; k++) {
            const GcPawn *w = &before->pawns[k];
            if (strncmp(w->type, "DeployUnit_Bomby", 16) != 0 || !alive(w))
                continue;
            int inline_x = w->pos.x == from.x && r->pos.x == from.x &&
                           (w->pos.y - from.y) * (r->pos.y - w->pos.y) > 0;
            int inline_y = w->pos.y == from.y && r->pos.y == from.y &&
                           (w->pos.x - from.x) * (r->pos.x - w->pos.x) > 0;
            bomb_kill = inline_x || inline_y;
        }
        if (me && dist(r->pos, from) >= 5)
            far_kill = 1;
        /* pulled into the shooter: it died against it (on its own tile, next to the shooter) */
        if (me && dist(died_at(r, q, after), from) == 1)
            pull_kill = 1;
    }
    /* the Titan Fist with its Dash upgrade (Prime_Punchmech_A, _AB) */
    if (starts(weapon, "Prime_Punchmech_A") && far_kill)
        got |= earn(a, GS_ACH_ARCHIVE_A_2);
    if (starts(weapon, "Science_Swap") && moved4)
        got |= earn(a, GS_ACH_RUST_B_1);
    if (starts(weapon, "Science_Pullmech") && pull_kill)
        got |= earn(a, GS_ACH_PINNACLE_A_1);
    if (starts(weapon, "Ranged_Ice") && ++a->cryo_shots >= 4)
        got |= earn(a, GS_ACH_PINNACLE_B_1);
    if (starts(weapon, "Brute_Mirrorshot") && kills >= 3)
        got |= earn(a, GS_ACH_PINNACLE_B_2);
    if (starts(weapon, "Prime_Lightning") && nrows >= 10) /* one row per tile the whip reaches */
        got |= earn(a, GS_ACH_DETRITUS_A_1);
    /* the Advanced Edition squads' weapons (ae_weapons.lua ids); damage: the
       units' health lost, overkill not seen (CLOSE MODEL) */
    if (starts(weapon, "Brute_PierceShot") && bomb_kill)
        got |= earn(a, GS_ACH_BOMBER_3);
    if (starts(weapon, "Science_MassShift") && moved >= 4)
        got |= earn(a, GS_ACH_SPIDERS_2);
    if (starts(weapon, "Brute_TC_Ricochet") && kills >= 3)
        got |= earn(a, GS_ACH_SPIDERS_3);
    if (starts(weapon, "Science_TC_Control") && (a->game_moved += steps) >= 120)
        got |= earn(a, GS_ACH_MIST_2);
    if (starts(weapon, "Brute_KickBack") && damage >= 4)
        got |= earn(a, GS_ACH_MIST_3);
    if (lit >= 3)
        got |= earn(a, GS_ACH_HEAT_2);
    if (starts(weapon, "Brute_TC_DoubleShot") && damage >= 8)
        got |= earn(a, GS_ACH_HEAT_3);
    return got;
}

uint64_t gs_ach_blocked(GsAch *a, int n)
{
    uint64_t got = 0;
    if (n <= 0)
        return 0;
    a->blocked_total += n;
    a->game_blocked += n;
    if (a->game_islands < 2 && a->game_blocked >= 30) /* by the end of island 2 */
        got |= earn(a, GS_ACH_BOMBER_1);
    if (n >= 4)
        got |= earn(a, GS_ACH_DETRITUS_A_3);
    if (a->blocked_total >= 100)
        got |= earn(a, GS_ACH_META_BLOCK);
    return got;
}

uint64_t gs_ach_battle_end(GsAch *a, const GcState *end, int won)
{
    uint64_t got = 0;
    int fire = 0;
    for (int k = 0; k < end->width * end->height; k++)
        fire += (end->tiles[k].flags & GC_TILE_FIRE) != 0;
    for (int i = 0; i < end->pawn_count; i++)
        if ((end->pawns[i].flags & GC_PAWN_MECH) && !alive(&end->pawns[i]))
            a->isl_mech_lost = 1;
    a->isl_hurt_mech |= a->hurt_mech;
    a->isl_hurt_bld |= a->hurt_bld;
    if (end->armor_took >= 5)
        got |= earn(a, GS_ACH_ARCHIVE_B_1);
    if (end->smoke_hurt >= 12)
        got |= earn(a, GS_ACH_RUST_A_2);
    if (won && fire >= 12)
        got |= earn(a, GS_ACH_RUST_B_2);
    if (won && a->kills < 3)
        got |= earn(a, GS_ACH_PINNACLE_B_3);
    if (won && !a->hurt_mech && !a->hurt_bld)
        got |= earn(a, GS_ACH_RUST_A_3);
    return got;
}

uint64_t gs_ach_region_end(GsAch *a, int rep, int power, int failed, int pod)
{
    uint64_t got = 0;
    a->isl_rep += rep > 0 ? rep : 0;
    a->isl_power += power > 0 ? power : 0;
    a->isl_failed |= failed != 0;
    a->game_failed |= failed != 0;
    if (pod && ++a->pods >= 5)
        got |= earn(a, GS_ACH_RANDOM_1);
    if (a->isl_rep >= 9)
        got |= earn(a, GS_ACH_ISLAND_REP);
    if (a->isl_power >= 10)
        got |= earn(a, GS_ACH_ISLAND_POWER);
    return got;
}

uint64_t gs_ach_island_end(GsAch *a, int n)
{
    uint64_t got = 0;
    (void)n;
    a->game_islands++;
    got |= earn(a, GS_ACH_ARCHIVE_A_3);
    if (!a->isl_failed && ++a->perfect_total >= 10)
        got |= earn(a, GS_ACH_META_PERFECT);
    if (a->game_islands >= 3 && !a->game_failed)
        got |= earn(a, GS_ACH_CHALLENGE_PERFECT);
    if (a->game_islands >= 3 && !a->game_low_power)
        got |= earn(a, GS_ACH_CHALLENGE_POWER);
    if (a->game_islands >= 3 && !a->game_mods)
        got |= earn(a, GS_ACH_CHALLENGE_MODS);
    if (a->game_islands >= 3 && a->game_known && !a->game_new)
        got |= earn(a, GS_ACH_CHALLENGE_NEW);
    if (a->game_islands >= 3 && !a->pods) /* a pod on the board is kept or destroyed (CLOSE MODEL: a game without a pod counts) */
        got |= earn(a, GS_ACH_CHALLENGE_PODS);
    if (!a->isl_failed)
        got |= earn(a, GS_ACH_ISLAND_PERFECT);
    if (!a->isl_hurt_bld)
        got |= earn(a, GS_ACH_ISLAND_BUILDING);
    if (!a->isl_hurt_mech)
        got |= earn(a, GS_ACH_ISLAND_MECHS);
    a->islands_no_loss = a->isl_mech_lost ? 0 : a->islands_no_loss + 1;
    if (a->islands_no_loss >= 4)
        got |= earn(a, GS_ACH_DETRITUS_B_2);
    island_clear(a);
    return got;
}

uint64_t gs_ach_play_time(GsAch *a, long secs)
{
    return a->game_islands == 2 && secs < 30 * 60 ? earn(a, GS_ACH_DETRITUS_A_2) : 0;
}

void gs_ach_weapon(GsAch *a, const char *weapon)
{
    size_t n = strlen(weapon);
    if (weapon[0] != '~' && n > 3 &&
        (strcmp(weapon + n - 2, "_A") == 0 || strcmp(weapon + n - 2, "_B") == 0 || strcmp(weapon + n - 3, "_AB") == 0))
        a->game_mods = 1;
}

/* twice: GameData.overflow is 2 % after the first point, 4 % after the second */
uint64_t gs_ach_overflow(GsAch *a, int percent) { return percent >= 4 ? earn(a, GS_ACH_RUST_A_1) : 0; }

uint64_t gs_ach_pilots(GsAch *a, const int *level, int n)
{
    uint64_t got = 0;
    int max = 0;
    for (int k = 0; k < n; k++)
        max += level[k] >= 2;
    if (max >= 1)
        got |= earn(a, GS_ACH_PILOT_MAX);
    if (max >= 3)
        got |= earn(a, GS_ACH_PILOT_THREE);
    return got;
}

int gs_ach_medal(const GsAch *a, const char *squad, int n)
{
    if (strncmp(squad, "Squad_", 6) == 0)
        squad += 6;
    for (int k = 0; k < GS_ACH_SQUADS && n >= 0 && n < 3; k++)
        if (strcmp(squad, k_squad[k]) == 0)
            for (int d = 3; d >= 0; d--)
                if (a->medal[n][d] & (1 << k))
                    return d + 1;
    return 0;
}

uint64_t gs_ach_victory(GsAch *a, int difficulty, const char *const type[3], const char *const cls[3], const int flying[3])
{
    uint64_t got = earn(a, GS_ACH_VICTORY_ANY);
    if (difficulty >= 2)
        got |= earn(a, GS_ACH_VICTORY_HARD);
    if (a->game_islands >= 2 && a->game_islands <= 4)
        a->won_lengths |= 1 << a->game_islands;
    for (int k = 0; k < GS_ACH_SQUADS; k++)
        if (a->game_islands >= 2 && a->game_islands <= 4 && difficulty >= 0 && difficulty < 4 && strcmp(a->squad, k_squad[k]) == 0)
            a->medal[a->game_islands - 2][difficulty] |= 1 << k;
    if ((a->won_lengths & 0x1C) == 0x1C)
        got |= earn(a, GS_ACH_VICTORY_ISLANDS);
    for (int k = 0; k < NPRIMARY; k++)
        if (strcmp(a->squad, k_primary[k]) == 0)
            a->won_squads |= 1 << k;
    int nsq = 0;
    for (int k = 0; k < NPRIMARY; k++)
        nsq += (a->won_squads >> k) & 1;
    if (nsq >= 4)
        got |= earn(a, GS_ACH_VICTORY_FOUR);
    if (nsq >= 10)
        got |= earn(a, GS_ACH_VICTORY_COMPLETE);
    if (a->game_spent == 0)
        got |= earn(a, GS_ACH_RANDOM_2);
    if (type && type[0] && type[1] && type[2]) {
        int same = strcmp(type[0], type[1]) == 0 && strcmp(type[1], type[2]) == 0;
        int differ = strcmp(type[0], type[1]) != 0 && strcmp(type[1], type[2]) != 0 && strcmp(type[0], type[2]) != 0;
        if (same)
            got |= earn(a, GS_ACH_CUSTOM_1);
        if (differ && cls && cls[0] && cls[1] && cls[2] && cls[0][0] && strcmp(cls[0], cls[1]) == 0 &&
            strcmp(cls[1], cls[2]) == 0)
            got |= earn(a, GS_ACH_CUSTOM_2);
    }
    if (flying && flying[0] && flying[1] && flying[2])
        got |= earn(a, GS_ACH_CUSTOM_3);
    return got;
}

uint64_t gs_ach_spend(GsAch *a, int rep)
{
    if (rep <= 0)
        return 0;
    a->game_spent += rep;
    a->spent_total += rep;
    return a->spent_total >= 50 ? earn(a, GS_ACH_META_REPUTATION) : 0;
}

uint64_t gs_ach_rescue(GsAch *a, int people)
{
    a->rescued_total += people > 0 ? people : 0;
    return a->rescued_total >= 100000 ? earn(a, GS_ACH_META_RESCUE) : 0;
}

uint64_t gs_ach_unlocked(GsAch *a, int pilots) { return pilots >= 6 ? earn(a, GS_ACH_PILOT_UNLOCKED) : 0; }

uint64_t gs_ach_final(GsAch *a, int times) { return times >= 3 ? earn(a, GS_ACH_PILOT_FINAL) : 0; }

uint64_t gs_ach_face(GsAch *a) { return earn(a, GS_ACH_PILOT_FACE); }

/* an id's hash, never 0 for a name; a weapon without its upgrade letters and
   the mark of no power */
static int kit_hash(const char *s, int weapon)
{
    size_t n = s ? strlen(s) : 0;
    if (weapon && n && s[0] == '~')
        s++, n--;
    if (weapon && n > 3 && strcmp(s + n - 3, "_AB") == 0)
        n -= 3;
    else if (weapon && n > 2 && (strcmp(s + n - 2, "_A") == 0 || strcmp(s + n - 2, "_B") == 0))
        n -= 2;
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < n; i++)
        h = (h ^ (uint8_t)s[i]) * 16777619u;
    return n ? (int)((h & 0x7FFFFFFFu) | 1u) : 0;
}

void gs_ach_kit(GsAch *a, const char *const pilot[3], const char *const weapon[6])
{
    int p[3], w[6];
    for (int k = 0; k < 3; k++)
        p[k] = pilot[k] && strcmp(pilot[k], "Pilot_Artificial") != 0 ? kit_hash(pilot[k], 0) : 0;
    for (int k = 0; k < 6; k++)
        w[k] = kit_hash(weapon[k], 1);
    if (!a->game_known) {
        a->game_known = 1;
        a->game_new = a->game_islands > 0; /* a game from before this count: not known */
        memcpy(a->kit_pilot, p, sizeof p);
        memcpy(a->kit_weapon, w, sizeof w);
        return;
    }
    for (int k = 0; k < 3; k++) {
        int had = !p[k];
        for (int j = 0; j < 3; j++)
            had |= p[k] == a->kit_pilot[j];
        a->game_new |= !had;
    }
    for (int k = 0; k < 6; k++) {
        int had = !w[k];
        for (int j = 0; j < 6; j++)
            had |= w[k] == a->kit_weapon[j];
        a->game_new |= !had;
    }
}

uint64_t gs_ach_defense(GsAch *a, int percent) { return percent >= 30 ? earn(a, GS_ACH_RANDOM_3) : 0; }

/* the saved counts: name and place */
#define SAVED(f) { #f, offsetof(GsAch, f) }
static const struct {
    const char *name;
    size_t off;
} k_saved[] = { SAVED(blocked_total), SAVED(isl_failed),    SAVED(isl_rep),         SAVED(isl_power),
                SAVED(isl_hurt_mech), SAVED(isl_hurt_bld),  SAVED(isl_mech_lost),   SAVED(pods),
                SAVED(islands_no_loss), SAVED(isl_healed),   SAVED(isl_pits),        SAVED(isl_spiders),
                SAVED(game_islands),  SAVED(game_blocked),  SAVED(game_low_power),  SAVED(game_failed),
                SAVED(game_spent),    SAVED(game_moved),    SAVED(game_mountains),  SAVED(spent_total),
                SAVED(game_mods), SAVED(rescued_total), SAVED(game_known), SAVED(game_new),
                SAVED(kit_pilot[0]), SAVED(kit_pilot[1]), SAVED(kit_pilot[2]), SAVED(kit_weapon[0]), SAVED(kit_weapon[1]),
                SAVED(kit_weapon[2]), SAVED(kit_weapon[3]), SAVED(kit_weapon[4]), SAVED(kit_weapon[5]),
                SAVED(perfect_total), SAVED(won_lengths),   SAVED(won_squads),    SAVED(squads),
                SAVED(unlocked_island), SAVED(opening), SAVED(tips[0]), SAVED(tips[1]), SAVED(tips_hide),
                SAVED(medal[0][0]),   SAVED(medal[0][1]),   SAVED(medal[0][2]),     SAVED(medal[0][3]),
                SAVED(medal[1][0]),   SAVED(medal[1][1]),   SAVED(medal[1][2]),     SAVED(medal[1][3]),
                SAVED(medal[2][0]),   SAVED(medal[2][1]),   SAVED(medal[2][2]),     SAVED(medal[2][3]) };
#define NSAVED (int)(sizeof k_saved / sizeof k_saved[0])

int gs_ach_unlock_island(GsAch *a, int secured)
{
    int n = secured > 3 ? 3 : secured;
    if (n <= a->unlocked_island)
        return 0;
    a->unlocked_island = n;
    return n;
}

int gs_ach_save(const GsAch *a, char *out, size_t cap)
{
    size_t n = 0;
    for (int i = 0; i < NSAVED + GS_ACH_COUNT; i++) {
        int w;
        if (i < NSAVED)
            w = snprintf(out + n, cap - n, "%s %d\n", k_saved[i].name, *(const int *)((const char *)a + k_saved[i].off));
        else if (gs_ach_has(a, i - NSAVED))
            w = snprintf(out + n, cap - n, "%s 1\n", k_ach[i - NSAVED].id);
        else
            continue;
        if (w < 0 || (size_t)w >= cap - n)
            return -1;
        n += (size_t)w;
    }
    return (int)n;
}

void gs_ach_load(GsAch *a, const char *text)
{
    const char *s = text;
    if (s && *s)
        a->unlocked_island = 3, a->opening = 1, a->tips_hide = 1; /* a record without the lines: a player from before the locks and the tips */
    while (s && *s) {
        char key[64];
        int v = 0;
        if (sscanf(s, "%63s %d", key, &v) == 2) {
            for (int i = 0; i < NSAVED; i++)
                if (strcmp(key, k_saved[i].name) == 0)
                    *(int *)((char *)a + k_saved[i].off) = v;
            for (int i = 0; i < GS_ACH_COUNT; i++)
                if (v && strcmp(key, k_ach[i].id) == 0)
                    set_earned(a, i);
        }
        s = strchr(s, '\n');
        if (s)
            s++;
    }
    a->squads |= 1; /* Rift Walkers: always open (a record saved as 0 lost it) */
}
