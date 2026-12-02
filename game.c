// Simulation + input. ROM-derived rules are tagged "ROM:", tuned port defaults "P:".
#include "game.h"
#include "ui.h"
#include <stdio.h>
#include <string.h>
#ifdef HOST
int dbg_death[6]; int dbg_floc[3][4]; int dbg_dig[2];
#define DBG(k) dbg_death[k]++
#else
#define DBG(k)
#endif

// ROM direction order 0 N, 1 NE, 2 E, 3 SE, 4 S, 5 SW, 6 W, 7 NW ($02:8065 / $02:8077)
static const int8_t DX[8] = {0, 1, 1, 1, 0, -1, -1, -1};
static const int8_t DY[8] = {-1, -1, 0, 1, 1, 1, 0, -1};

const Scenario SCEN[NSCEN] = {
    {"Meadow", "A spider hunts the grass.", HZ_SPIDER},
    {"Flowerbed", "Pots and stones block the way.", HZ_SPIDER},
    {"Lawn", "Rain washes trails away.", HZ_RAIN},
    {"Kitchen", "Watch out for the cat.", HZ_STOMP},
    {"Sidewalk", "Bikes and heat: you tire fast.", HZ_SWEEP | HZ_HUNGRY},
    {"Creek", "Food is scarce across the water.", HZ_SCARCE | HZ_SPIDER},
    {"Doorstep", "Children's feet stomp.", HZ_STOMP},
    {"Forest", "The red colony is big.", HZ_SPIDER | HZ_RAIN},
};

// ---------- rng: xorshift, scaled like ROM rand_modulo (n*r)>>16 ----------
static uint32_t rnd32(Game* g) {
    uint32_t x = g->rng;
    x ^= x << 13, x ^= x >> 17, x ^= x << 5;
    return g->rng = x;
}
static int rnd(Game* g, int n) {
    return (int)(((rnd32(g) >> 16) * (uint32_t)n) >> 16);
}

static void toast(Game* g, const char* s) {
    snprintf(g->toast, sizeof g->toast, "%s", s);
    g->toast_t = 22;
}

static bool inb(int x, int y) {
    return x >= 0 && y >= 0 && x < GW && y < GH;
}

static bool passable(Game* g, int loc, int x, int y) {
    if(!inb(x, y)) return false;
    if(loc == LocSurf) return !(g->surf[y][x] & S_ROCK);
    return g->nest[loc - 1][y][x] == N_TUNNEL;
}

static int hole_on_surf(Game* g, int t, int x, int y) {
    for(int i = 0; i < g->col[t].holes; i++)
        if(g->col[t].hole_x[i] == x && g->col[t].hole_y[i] == y) return i;
    return -1;
}
static int hole_in_col(Game* g, int t, int x) {
    for(int i = 0; i < g->col[t].holes; i++)
        if(g->col[t].hole_x[i] == x) return i;
    return -1;
}

// ---------- BFS distance fields (stand-in for the ROM nest-scent gradient) ----------
static uint16_t bfs_q[GW * GH];
static void bfs(Game* g, uint8_t (*d)[GW], int loc, const uint8_t* xs, const uint8_t* ys, int n) {
    memset(d, 255, GW * GH);
    int h = 0, t = 0;
    for(int i = 0; i < n; i++) {
        d[ys[i]][xs[i]] = 0;
        bfs_q[t++] = ys[i] * GW + xs[i];
    }
    while(h < t) {
        int i = bfs_q[h++], x = i % GW, y = i / GW;
        int nd = d[y][x] + 1;
        if(nd > 254) nd = 254;
        for(int k = 0; k < 8; k++) {
            int nx = x + DX[k], ny = y + DY[k];
            if(!passable(g, loc, nx, ny) || d[ny][nx] != 255) continue;
            d[ny][nx] = nd;
            bfs_q[t++] = ny * GW + nx;
        }
    }
}

static void rebuild_nest(Game* g, int t) {
    Colony* c = &g->col[t];
    static const uint8_t zero[MAX_HOLES] = {0};
    bfs(g, g->up[t], LocNestB + t, c->hole_x, zero, c->holes);
    bfs(g, g->toq[t], LocNestB + t, &c->qx, &c->qy, 1);
    int n = 0;
    for(int y = 0; y < GH; y++)
        for(int x = 0; x < GW; x++) n += g->nest[t][y][x] == N_TUNNEL;
    c->tunnels = n;
}

// ---------- ants ----------
static int spawn(Game* g, int team, int caste, int loc, int x, int y) {
    for(int i = 0; i < MAX_ANTS; i++) {
        Ant* a = &g->ants[i];
        if(a->alive) continue;
        if(i == g->me && g->ants[g->me].alive) continue;
        memset(a, 0, sizeof *a);
        a->alive = 1, a->team = team, a->caste = caste, a->loc = loc;
        a->x = x, a->y = y, a->energy = 200 + rnd(g, 55), a->dir = rnd(g, 8);
        a->job = caste == CasteSoldier ? JobGuard : JobForage;
        return i;
    }
    return -1;
}

static int pick_job(Game* g, Ant* a) {
    if(a->caste == CasteSoldier) return JobGuard;
    uint8_t* b = g->col[a->team].beh;
    // P: ROM never recovered how % become tasks; re-roll at each trip end.
    int r = rnd(g, 100);
    if(r < b[0]) return JobForage;
    if(r < b[0] + b[1]) return JobDig;
    return JobNurse;
}

static void kill_ant(Game* g, int i, bool corpse) {
    Ant* a = &g->ants[i];
    if(!a->alive) return;
    a->alive = 0;
    Colony* c = &g->col[a->team];
    c->died++;
    if(corpse && a->loc == LocSurf) { // ROM: corpse tile $E8 is edible
        uint8_t* s = &g->surf[a->y][a->x];
        if(!(*s & S_ROCK) && (*s & S_FOOD) < 14) *s += 2;
    }
    if(a->caste == CasteQueen) {
        c->queen = 0xFF;
        if(a->team == TeamR) {
            toast(g, "The red queen is dead!");
            g->won = 1, g->why = 0;
        } else {
            g->won = 2, g->why = 1;
        }
    }
}

// Duel (P: ROM caste odds not recovered): winner by rand(sA+sB) < sA.
static int strength(Game* g, int i) {
    Ant* a = &g->ants[i];
    static const uint8_t S[] = {2, 4, 1, 5};
    int s = S[a->caste];
    if(i == g->me) s += 1;
    return s;
}

static void player_hit(Game* g) {
    g->sfx = SfxHurt;
    if(g->me_hp) g->me_hp--;
    if(!g->me_hp) {
        g->ants[g->me].alive = 0;
        g->col[TeamB].died++;
    } else {
        toast(g, "Ouch! Find food to heal");
    }
}

static void resolve(Game* g, int i, int j) {
    int si = strength(g, i), sj = strength(g, j);
    int win = rnd(g, si + sj) < si ? i : j, lose = win == i ? j : i;
    g->col[g->ants[win].team].kills++;
    if(lose == g->me)
        player_hit(g);
    else
        { DBG(0); kill_ant(g, lose, true); }
    if(win == g->me) g->sfx = SfxGood;
}

// Start a scuffle; the outcome is decided when the dust settles (fights_tick).
static void duel(Game* g, int i, int j) {
    Ant *a = &g->ants[i], *b = &g->ants[j];
    if(a->busy || b->busy) return;
#ifdef HOST
    dbg_floc[a->loc][a->caste]++;
#endif
    for(int f = 0; f < MAX_FIGHTS; f++) {
        Fight* F = &g->fights[f];
        if(F->t) continue;
        F->a = i, F->b = j;
        F->t = (i == g->me || j == g->me) ? FIGHT_T / 2 : FIGHT_T;
        a->busy = b->busy = 1;
        if(i == g->me || j == g->me) g->sfx = SfxBump;
        return;
    }
    resolve(g, i, j); // pool full: settle at once
}

static void fights_tick(Game* g) {
    for(int f = 0; f < MAX_FIGHTS; f++) {
        Fight* F = &g->fights[f];
        if(!F->t) continue;
        Ant *a = &g->ants[F->a], *b = &g->ants[F->b];
        if(!a->alive || !b->alive) { // someone else got them first
            a->busy = b->busy = 0, F->t = 0;
            continue;
        }
        if(--F->t == 0) {
            a->busy = b->busy = 0;
            resolve(g, F->a, F->b);
        }
    }
}

// occupancy: last ant index+1 seen in each cell, per location
static uint8_t occ[3][GH][GW];
static void build_occ(Game* g) {
    memset(occ, 0, sizeof occ);
    for(int i = 0; i < MAX_ANTS; i++) {
        Ant* a = &g->ants[i];
        if(a->alive) occ[a->loc][a->y][a->x] = i + 1;
    }
}

static int enemy_near(Game* g, Ant* a, int r) {
    for(int dy = -r; dy <= r; dy++)
        for(int dx = -r; dx <= r; dx++) {
            int x = a->x + dx, y = a->y + dy;
            if(!inb(x, y)) continue;
            int o = occ[a->loc][y][x];
            if(o && g->ants[o - 1].alive && g->ants[o - 1].team != a->team) return o - 1;
        }
    return -1;
}

// ROM turn smoothing: never snap 180 degrees; turn at most 1 step per move.
static int smooth(int cur, int want) {
    int d = (want - cur) & 7;
    if(d == 0) return cur;
    return d <= 4 ? (cur + 1) & 7 : (cur + 7) & 7;
}

static bool step_dir(Game* g, Ant* a, int d) {
    int nx = a->x + DX[d], ny = a->y + DY[d];
    if(!passable(g, a->loc, nx, ny)) return false;
    a->x = nx, a->y = ny, a->dir = d;
    return true;
}

// Move downhill on a distance field (ROM Path A picks best of 8 neighbours).
static bool descend(Game* g, Ant* a, uint8_t (*d)[GW]) {
    int best = d[a->y][a->x], bd = -1;
    int start = rnd(g, 8);
    for(int k = 0; k < 8; k++) {
        int dd = (start + k) & 7, nx = a->x + DX[dd], ny = a->y + DY[dd];
        if(!passable(g, a->loc, nx, ny)) continue;
        if(d[ny][nx] < best) best = d[ny][nx], bd = dd;
    }
    if(bd < 0) return false;
    return step_dir(g, a, bd);
}

static bool toward(Game* g, Ant* a, int tx, int ty) {
    int best = 9999, bd = -1;
    for(int k = 0; k < 8; k++) {
        int nx = a->x + DX[k], ny = a->y + DY[k];
        if(!passable(g, a->loc, nx, ny)) continue;
        int ddx = nx - tx, ddy = ny - ty;
        int dist = ddx * ddx + ddy * ddy;
        if(dist < best) best = dist, bd = k;
    }
    if(bd < 0) return false;
    return step_dir(g, a, bd);
}

static void wander(Game* g, Ant* a) {
    int want = a->dir;
    int r = rnd(g, 8);
    if(r == 0) want = (a->dir + 1) & 7;
    else if(r == 1) want = (a->dir + 7) & 7;
    if(!step_dir(g, a, smooth(a->dir, want))) {
        a->dir = rnd(g, 8);
    }
}

// Forager outbound: follow own trail away from home (ROM: trail scent, consumed unless >=128).
static bool follow_trail(Game* g, Ant* a) {
    uint8_t(*tr)[GW] = g->trail[a->team];
    uint8_t(*hm)[GW] = g->home[a->team];
    int best = 0, bd = -1;
    for(int k = 0; k < 8; k++) {
        int nx = a->x + DX[k], ny = a->y + DY[k];
        if(!passable(g, LocSurf, nx, ny)) continue;
        if(hm[ny][nx] < hm[a->y][a->x]) continue;
        int v = tr[ny][nx] * 4 + hm[ny][nx];
        if(tr[ny][nx] && v > best) best = v, bd = k;
    }
    if(bd < 0) return false;
    step_dir(g, a, bd);
    uint8_t* c = &tr[a->y][a->x];
    if(*c && !(*c & 0x80)) (*c)--;
    return true;
}

static void enter_nest(Game* g, Ant* a) {
    int h = hole_on_surf(g, a->team, a->x, a->y);
    a->loc = LocNestB + a->team;
    a->x = g->col[a->team].hole_x[h < 0 ? 0 : h], a->y = 0;
}
static void exit_nest(Game* g, Ant* a) {
    int t = a->loc - LocNestB, h = hole_in_col(g, t, a->x);
    a->loc = LocSurf;
    a->x = g->col[t].hole_x[h < 0 ? 0 : h], a->y = g->col[t].hole_y[h < 0 ? 0 : h];
}

static void grab_food_here(Game* g, Ant* a) {
    for(int k = -1; k < 8; k++) {
        int x = a->x + (k < 0 ? 0 : DX[k]), y = a->y + (k < 0 ? 0 : DY[k]);
        if(!inb(x, y)) continue;
        uint8_t* s = &g->surf[y][x];
        if(!(*s & S_ROCK) && (*s & S_FOOD)) {
            (*s)--;
            a->carry = CarryFood;
            return;
        }
    }
}

static void eat_at_home(Game* g, Ant* a) {
    Colony* c = &g->col[a->team];
    if(a->energy < HUNGRY && c->food) {
        c->food--;
        a->energy = 255;
    }
}

static void ai_surface(Game* g, Ant* a) {
    int t = a->team;
    uint8_t(*hm)[GW] = g->home[t];
    bool at_home = hm[a->y][a->x] == 0;

    if(a->follow) {
        Ant* me = &g->ants[g->me];
        if(me->loc == a->loc) {
            int dx = me->x - a->x, dy = me->y - a->y;
            if(dx * dx + dy * dy > 4) toward(g, a, me->x, me->y);
            else wander(g, a);
        } else {
            descend(g, a, hm);
            if(at_home) enter_nest(g, a);
        }
        return;
    }
    if(a->carry || a->energy < HUNGRY || (a->job != JobForage && a->job != JobGuard)) {
        // ROM path B: head home (3/4 of the time), else a random step
        if(a->carry == CarryFood) {
            uint8_t* c = &g->trail[t][a->y][a->x];
            *c = 255; // ROM: carrier deposits $FF, MAX merge
        }
        if(at_home) {
            enter_nest(g, a);
            return;
        }
        if(rnd(g, 4)) descend(g, a, hm);
        else wander(g, a);
        return;
    }
    if(a->job == JobGuard) {
        int e = enemy_near(g, a, 3);
        if(e >= 0 && g->home[t][a->y][a->x] < 16) {
            toward(g, a, g->ants[e].x, g->ants[e].y);
            return;
        }
        // raid: a soldier at the enemy's door may go in
        int o = !t;
        if(g->home[o][a->y][a->x] < 2 && rnd(g, 24) == 0) {
            a->raid = 1;
            a->loc = LocNestB + o;
            a->x = g->col[o].hole_x[0], a->y = 0;
            if(o == TeamB) toast(g, "Red ants invade our nest!");
            return;
        }
        // patrol: stay within ~18 cells of home, drift toward the enemy hole sometimes
        if(hm[a->y][a->x] > 12 && rnd(g, 2)) descend(g, a, hm);
        else if(rnd(g, 40) == 0) descend(g, a, g->home[o]);
        else wander(g, a);
        return;
    }
    // forager
    if(g->surf[a->y][a->x] & S_FOOD) {
        grab_food_here(g, a);
        return;
    }
    for(int k = 0; k < 8; k++) {
        int nx = a->x + DX[k], ny = a->y + DY[k];
        if(inb(nx, ny) && (g->surf[ny][nx] & S_FOOD) && !(g->surf[ny][nx] & S_ROCK)) {
            step_dir(g, a, k);
            return;
        }
    }
    if(!follow_trail(g, a)) {
        if(hm[a->y][a->x] > 40) descend(g, a, hm); // don't get lost
        else wander(g, a);
    }
}

static void dig_near(Game* g, Ant* a) {
    int n = a->loc - LocNestB;
    int start = rnd(g, 8);
    for(int k = 0; k < 8; k++) {
        int d = (start + k) & 7;
        if(d == 0 || d == 1 || d == 7) continue; // dig sideways and down
        int nx = a->x + DX[d], ny = a->y + DY[d];
        if(!inb(nx, ny) || ny < 2 || nx < 1 || nx >= GW - 1 || ny >= GH - 1) continue;
        if(g->nest[n][ny][nx] != N_DIRT) continue;
        g->nest[n][ny][nx] = N_TUNNEL;
        g->nest_dirty |= 1 << n;
        a->carry = CarryDirt;
#ifdef HOST
        dbg_dig[0]++;
#endif
        return;
    }
}

static void ai_nest(Game* g, Ant* a) {
    int n = a->loc - LocNestB;
    Colony* home = &g->col[a->team];
    if(n != a->team) { // raider inside the enemy nest: go for the queen
        if(!descend(g, a, g->toq[n])) wander(g, a);
        return;
    }
    if(a->caste == CasteQueen) return;
    eat_at_home(g, a);
    bool at_exit = g->up[n][a->y][a->x] == 0;
    bool at_q = g->toq[n][a->y][a->x] <= 2;

    if(a->follow) {
        Ant* me = &g->ants[g->me];
        if(me->loc == a->loc) toward(g, a, me->x, me->y);
        else if(at_exit) exit_nest(g, a);
        else descend(g, a, g->up[n]);
        return;
    }
    if(a->carry == CarryFood) { // deliver to the queen's chamber
        if(at_q) {
            a->carry = CarryNone;
            home->food++;
            a->job = pick_job(g, a);
        } else
            descend(g, a, g->toq[n]);
        return;
    }
    if(a->carry == CarryDirt) { // carry spoil up and out
        if(at_exit) {
            a->carry = CarryNone;
            a->job = pick_job(g, a);
        } else
            descend(g, a, g->up[n]);
        return;
    }
    switch(a->job) {
    case JobForage:
    case JobGuard:
        if(at_exit) exit_nest(g, a);
        else descend(g, a, g->up[n]);
        break;
    case JobDig:
        // P: the ROM dig AI is a stub. Dig while the nest is cramped, else help nurse.
        if(home->tunnels > (home->pop + home->eggs) * 2 + 24) {
            a->job = JobNurse;
            break;
        }
        if(rnd(g, 6) == 0 && g->up[n][a->y][a->x] > 3) dig_near(g, a);
        else if(rnd(g, 3) == 0 && g->toq[n][a->y][a->x] < 6) wander(g, a);
        else {
            // drift away from the exit
            int best = -1, bd = -1;
            for(int k = 0; k < 8; k++) {
                int nx = a->x + DX[k], ny = a->y + DY[k];
                if(!passable(g, a->loc, nx, ny)) continue;
                int v = g->up[n][ny][nx] + rnd(g, 4);
                if(v > best) best = v, bd = k;
            }
            if(bd >= 0) step_dir(g, a, bd);
            if(!a->carry && rnd(g, 3) == 0) dig_near(g, a);
        }
        break;
    case JobNurse:
        if(g->toq[n][a->y][a->x] > 4) descend(g, a, g->toq[n]);
        else wander(g, a);
        if(rnd(g, 64) == 0) a->job = pick_job(g, a);
        break;
    }
}

static void ant_step(Game* g, int i) {
    Ant* a = &g->ants[i];
    if(a->loc == LocSurf) ai_surface(g, a);
    else ai_nest(g, a);
}

// ---------- colony ----------
static void colony_tick(Game* g, int t) {
    Colony* c = &g->col[t];
    if(c->queen == 0xFF) return;
    Ant* q = &g->ants[c->queen];
    // P: nurses feed the queen from the store
    int nurses = 0;
    for(int i = 0; i < MAX_ANTS; i++) {
        Ant* a = &g->ants[i];
        if(a->alive && a->team == t && a->job == JobNurse && a->loc == LocNestB + t) nurses++;
    }
    if((g->ticks & 7) == 0 && c->queen_energy) c->queen_energy--;
    if(c->queen_energy < 128 && c->food && (nurses || (g->ticks & 31) == 0)) {
        c->food--;
        c->queen_energy = 255;
    }
    if(!c->queen_energy && (g->ticks & 15) == 0) {
        // starving queen: a slow death, like any ant
        if(rnd(g, 64) == 0) {
            { DBG(1); kill_ant(g, c->queen, false); }
            return;
        }
    }
    // P: lay 1 egg / 32 ticks when fed and the nest has room. Room = tunnel cells.
    int cap = c->tunnels;
    if(++c->lay_t >= 64) {
        c->lay_t = 0;
        if(c->queen_energy > 64 && c->food >= 2 && c->pop + c->eggs < cap) {
            c->food -= 2; // P: an egg costs 2 food
            for(int e = 0; e < MAX_EGGS; e++) {
                Egg* eg = &g->eggs[e];
                if(eg->age) continue;
                // place near the queen on a tunnel cell
                for(int tries = 0; tries < 12; tries++) {
                    int x = q->x - 2 - rnd(g, 4), y = q->y + rnd(g, 3) - 1; // eggs left of the queen, food heap right
                    if(passable(g, LocNestB + t, x, y)) {
                        eg->x = x, eg->y = y, eg->loc = LocNestB + t, eg->age = 1;
                        break;
                    }
                }
                break;
            }
        }
    }
    // eggs develop only with nurses around (P: ROM stage timers not recovered)
    for(int e = 0; e < MAX_EGGS; e++) {
        Egg* eg = &g->eggs[e];
        if(!eg->age || eg->loc != LocNestB + t) continue;
        if(nurses || (g->ticks & 3) == 0) eg->age++;
        if(eg->age >= 160) { // ~19 s with nurses
            eg->age = 0;
            int r = rnd(g, 100), caste = r < c->caste[0] ? CasteWorker :
                                         r < c->caste[0] + c->caste[1] ? CasteSoldier :
                                                                          CasteBreeder;
            int k = spawn(g, t, caste, eg->loc, eg->x, eg->y);
            if(k >= 0) {
                g->ants[k].job = caste == CasteSoldier ? JobGuard : pick_job(g, &g->ants[k]);
                c->born++;
            }
        }
    }
}

static void count(Game* g) {
    for(int t = 0; t < 2; t++) g->col[t].pop = g->col[t].eggs = 0;
    for(int i = 0; i < MAX_ANTS; i++)
        if(g->ants[i].alive) g->col[g->ants[i].team].pop++;
    for(int e = 0; e < MAX_EGGS; e++)
        if(g->eggs[e].age) g->col[g->eggs[e].loc - LocNestB].eggs++;
}

// ---------- world gen ----------
static void dig_rect(Game* g, int n, int x0, int y0, int w, int h) {
    for(int y = y0; y < y0 + h; y++)
        for(int x = x0; x < x0 + w; x++)
            if(inb(x, y)) g->nest[n][y][x] = N_TUNNEL;
}

static void place_food(Game* g, int amount) {
    for(int tries = 0; tries < 50; tries++) {
        int x = 2 + rnd(g, GW - 4), y = 2 + rnd(g, GH - 4);
        if(g->surf[y][x] & (S_ROCK | S_FOOD)) continue;
        if(g->home[0][y][x] < 8 || g->home[1][y][x] < 8) continue;
        // a small pile across a few cells
        for(int k = 0; k < amount; k++) {
            int px = x + rnd(g, 3) - 1, py = y + rnd(g, 3) - 1;
            if(inb(px, py) && !(g->surf[py][px] & S_ROCK) && (g->surf[py][px] & S_FOOD) < 15) g->surf[py][px]++;
        }
        return;
    }
}

static int food_on_surface(Game* g) {
    int n = 0;
    for(int y = 0; y < GH; y++)
        for(int x = 0; x < GW; x++)
            if(!(g->surf[y][x] & S_ROCK)) n += g->surf[y][x] & S_FOOD;
    return n;
}

void game_boot(Game* g, uint32_t seed) {
    memset(g, 0, sizeof *g);
    g->rng = seed | 1;
    g->screen = ScrTitle;
    g->speed = 1;
}

void game_new(Game* g, uint8_t scenario) {
    uint32_t seed = g->rng;
    uint8_t has_save = g->has_save, speed = g->speed;
    memset(g, 0, sizeof *g);
    g->magic = GAME_MAGIC;
    g->rng = seed | 1;
    g->has_save = has_save;
    g->speed = speed;
    g->scenario = scenario;
    g->hazards = SCEN[scenario].hazards;
    g->lives = 3;
    g->me_hp = ME_HP;

    // surface: border-free field, a few rocks; garden/porch get bigger obstacles
    int rocks = 10 + (scenario == 1 || scenario == 6 ? 18 : 0);
    for(int r = 0; r < rocks; r++) {
        int x = rnd(g, GW), y = rnd(g, GH), w = 1 + rnd(g, scenario == 1 ? 4 : 2), h = 1 + rnd(g, 2);
        for(int yy = y; yy < y + h; yy++)
            for(int xx = x; xx < x + w; xx++)
                if(inb(xx, yy)) g->surf[yy][xx] = S_ROCK;
    }
    if(scenario == 5) { // river: a wall of water with two crossings
        int cx = GW / 2;
        for(int y = 0; y < GH; y++)
            if(y != 6 && y != 21) g->surf[y][cx] = g->surf[y][cx + 1] = S_ROCK;
    }
    Colony* B = &g->col[TeamB];
    Colony* R = &g->col[TeamR];
    B->holes = R->holes = 1;
    B->hole_x[0] = 12 + rnd(g, 6), B->hole_y[0] = 16 + rnd(g, 6);
    R->hole_x[0] = 46 + rnd(g, 6), R->hole_y[0] = 4 + rnd(g, 6);
    for(int t = 0; t < 2; t++) {
        Colony* c = &g->col[t];
        for(int dy = -2; dy <= 2; dy++)
            for(int dx = -2; dx <= 2; dx++)
                if(inb(c->hole_x[0] + dx, c->hole_y[0] + dy)) g->surf[c->hole_y[0] + dy][c->hole_x[0] + dx] = 0;
        // ROM defaults: behavior 60/20/20, caste 60/40/0
        c->beh[0] = 60, c->beh[1] = 20, c->beh[2] = 20;
        c->caste[0] = 60, c->caste[1] = 40, c->caste[2] = 0;
        c->queen_energy = 255;
        // nest: shaft from the exit down to a chamber, plus one side gallery
        int hx = c->hole_x[0];
        for(int y = 0; y < GH; y++)
            for(int x = 0; x < GW; x++)
                g->nest[t][y][x] = (x == 0 || y == GH - 1 || x == GW - 1) ? N_ROCK : N_DIRT;
        // a few buried rocks
        for(int r = 0; r < 14; r++) {
            int x = 1 + rnd(g, GW - 2), y = 4 + rnd(g, GH - 6);
            g->nest[t][y][x] = N_ROCK;
        }
        dig_rect(g, t, hx, 0, 1, 9);
        c->qx = hx, c->qy = 10;
        dig_rect(g, t, hx - 5, 9, 12, 3);
        dig_rect(g, t, hx + 1, 5, 6, 1);
        rebuild_nest(g, t);
        bfs(g, g->home[t], LocSurf, c->hole_x, c->hole_y, c->holes);
    }
    for(int t = 0; t < 2; t++) {
        Colony* c = &g->col[t];
        int q = spawn(g, t, CasteQueen, LocNestB + t, c->qx, c->qy);
        g->ants[q].dir = 2;
        c->queen = q;
        int workers = 8, soldiers = 4;
        if(t == TeamR && scenario == 7) workers = 16, soldiers = 10;
        for(int k = 0; k < workers + soldiers; k++) {
            int i = spawn(g, t, k < workers ? CasteWorker : CasteSoldier, LocNestB + t, c->qx - 2 + rnd(g, 5), c->qy);
            g->ants[i].job = k < workers ? pick_job(g, &g->ants[i]) : JobGuard;
        }
        c->food = 20;
    }
    // the player: a worker standing at the black hole
    g->me = spawn(g, TeamB, CasteWorker, LocSurf, B->hole_x[0] + 3, B->hole_y[0]);
    g->ants[g->me].energy = 255;
    g->ants[g->me].dir = 4;

    int piles = g->hazards & HZ_SCARCE ? 4 : 8;
    for(int p = 0; p < piles; p++) place_food(g, 24);

    g->spider_app = 100;
    g->spider_t = 300;
    g->rain_t = 500;
    g->stomp_cd = 400;
    g->sweep_cd = 300;
    count(g);
    g->screen = ScrPlay;
    toast(g, "That's you, in the corners");
}

// ---------- hazards ----------
static void hazards_tick(Game* g) {
    // Spider (ROM predator $03:C0FD): hunts every 16 ticks, eats with p=(appetite+1)/128.
    if(g->hazards & HZ_SPIDER) {
        if(!g->spider_on) {
            if(g->spider_t) g->spider_t--;
            else {
                g->spider_on = 1, g->spider_app = 100;
                g->spider_x = rnd(g, 2) ? 1 : GW - 2, g->spider_y = rnd(g, GH);
                toast(g, "A spider is hunting!");
                g->sfx = SfxBad;
            }
        } else {
            if((g->ticks & 3) == 0) { // crawl toward the nearest surface ant
                int bx = -1, by = -1, bd = 1 << 20;
                for(int i = 0; i < MAX_ANTS; i++) {
                    Ant* a = &g->ants[i];
                    if(!a->alive || a->loc != LocSurf) continue;
                    int dx = a->x - g->spider_x, dy = a->y - g->spider_y, d = dx * dx + dy * dy;
                    if(d < bd) bd = d, bx = a->x, by = a->y;
                }
                if(bx >= 0 && bd < 200) {
                    g->spider_x += (bx > g->spider_x) - (bx < g->spider_x);
                    g->spider_y += (by > g->spider_y) - (by < g->spider_y);
                } else {
                    int d = rnd(g, 8), nx = g->spider_x + DX[d], ny = g->spider_y + DY[d];
                    if(inb(nx, ny)) g->spider_x = nx, g->spider_y = ny;
                }
            }
            if((g->ticks & 15) == 0) {
                for(int i = 0; i < MAX_ANTS; i++) {
                    Ant* a = &g->ants[i];
                    if(!a->alive || a->loc != LocSurf) continue;
                    int dx = a->x - g->spider_x, dy = a->y - g->spider_y;
                    if(dx * dx + dy * dy > 4) continue;
                    if(rnd(g, 128) > g->spider_app) continue;
                    if(i == g->me) {
                        g->me_hp = 1;
                        player_hit(g);
                    } else
                        { DBG(2); kill_ant(g, i, false); }
                    if(g->spider_app) g->spider_app -= 20 > g->spider_app ? g->spider_app : 20;
                    break;
                }
                if(!g->spider_app) {
                    g->spider_on = 0, g->spider_t = 600 + rnd(g, 600);
                    toast(g, "The spider is full");
                }
            }
        }
    }
    // Rain (ROM wash $02:96A0: trail = 0)
    if(g->hazards & HZ_RAIN) {
        if(g->rain) {
            g->rain--;
            if((g->ticks & 15) == 0) memset(g->trail, 0, sizeof g->trail);
        } else if(g->rain_t)
            g->rain_t--;
        else {
            g->rain = 150, g->rain_t = 900 + rnd(g, 600);
            toast(g, "Rain! Trails wash away");
        }
    }
    // Stomp: shadow warns, then 25% of ants underneath die (ROM mass_kill 25%, P: with a footprint)
    if(g->hazards & HZ_STOMP) {
        if(g->stomp_t) {
            if(--g->stomp_t == 0) {
                for(int i = 0; i < MAX_ANTS; i++) {
                    Ant* a = &g->ants[i];
                    if(!a->alive || a->loc != LocSurf) continue;
                    if(a->x < g->stomp_x - 2 || a->x > g->stomp_x + 2 || a->y < g->stomp_y - 2 || a->y > g->stomp_y + 2) continue;
                    if(i == g->me) player_hit(g);
                    else if(rnd(g, 4) == 0) { DBG(3); kill_ant(g, i, true); }
                }
                g->stomp_cd = 250 + rnd(g, 300);
                g->sfx = SfxBump;
            }
        } else if(g->stomp_cd)
            g->stomp_cd--;
        else {
            // aim at a random black ant on the surface
            for(int tries = 0; tries < 30; tries++) {
                Ant* a = &g->ants[rnd(g, MAX_ANTS)];
                if(!a->alive || a->loc != LocSurf) continue;
                g->stomp_x = a->x, g->stomp_y = a->y, g->stomp_t = 20;
                toast(g, g->scenario == 3 ? "The cat's paw!" : "Feet! Get clear!");
                break;
            }
            if(!g->stomp_t) g->stomp_cd = 60;
        }
    }
    // Sweep: a bike crosses top to bottom along one column
    if(g->hazards & HZ_SWEEP) {
        if(g->sweep_on) {
            int row = g->sweep_on - 1;
            for(int i = 0; i < MAX_ANTS; i++) {
                Ant* a = &g->ants[i];
                if(!a->alive || a->loc != LocSurf || a->y != row) continue;
                if(a->x < g->sweep_x || a->x > g->sweep_x + 1) continue;
                if(i == g->me) player_hit(g);
                else if(rnd(g, 4) == 0) { DBG(3); kill_ant(g, i, true); }
            }
            if(++g->sweep_on > GH) g->sweep_on = 0, g->sweep_cd = 200 + rnd(g, 300);
        } else if(g->sweep_cd)
            g->sweep_cd--;
        else {
            g->sweep_x = rnd(g, GW - 2), g->sweep_on = 1;
            toast(g, "Bicycle coming!");
        }
    }
}

// ---------- player ----------
static Ant* me(Game* g) {
    return &g->ants[g->me];
}

static void take_followers(Game* g, int from_loc, int ox, int oy) {
    Ant* m = me(g);
    for(int i = 0; i < MAX_ANTS; i++) {
        Ant* a = &g->ants[i];
        if(!a->alive || !a->follow || a->loc != from_loc || i == g->me) continue;
        int dx = a->x - ox, dy = a->y - oy;
        if(dx * dx + dy * dy > 100) continue;
        a->loc = m->loc;
        a->x = m->x, a->y = m->y;
    }
}

static void rebirth(Game* g) {
    if(g->lives) g->lives--;
    if(!g->lives) {
        g->won = 2, g->why = 2;
        return;
    }
    // ROM: take over the first own egg/larva; else (P) any black worker
    int pick = -1;
    for(int e = 0; e < MAX_EGGS && pick < 0; e++) {
        Egg* eg = &g->eggs[e];
        if(eg->age && eg->loc == LocNestB) {
            eg->age = 0;
            pick = spawn(g, TeamB, CasteWorker, eg->loc, eg->x, eg->y);
            if(pick >= 0) g->col[TeamB].born++;
        }
    }
    for(int i = 0; i < MAX_ANTS && pick < 0; i++) {
        Ant* a = &g->ants[i];
        if(a->alive && a->team == TeamB && a->caste != CasteQueen) pick = i;
    }
    if(pick < 0) {
        g->won = 2, g->why = 2;
        return;
    }
    g->me = pick;
    Ant* m = me(g);
    m->follow = 0, m->energy = 255, m->carry = CarryNone, m->busy = 0;
    g->me_hp = ME_HP;
    char b[32];
    snprintf(b, sizeof b, "Reborn. %d live%s left", g->lives, g->lives == 1 ? "" : "s");
    toast(g, b);
}

static void player_move(Game* g, int d8) {
    Ant* m = me(g);
    if(m->busy) return; // locked in a fight
    m->dir = d8;
    int nx = m->x + DX[d8], ny = m->y + DY[d8];
    // nest exit: walking up out of row 0 at the shaft
    if(m->loc != LocSurf && ny < 0) {
        int t = m->loc - LocNestB;
        if(hole_in_col(g, t, m->x) >= 0) {
            int from = m->loc, ox = m->x, oy = m->y;
            exit_nest(g, m);
            take_followers(g, from, ox, oy);
        }
        return;
    }
    if(!inb(nx, ny)) return;
    int o = occ[m->loc][ny][nx];
    if(o && g->ants[o - 1].alive && g->ants[o - 1].team != m->team) {
        duel(g, g->me, o - 1);
        return;
    }
    if(m->loc == LocSurf) {
        if(g->surf[ny][nx] & S_ROCK) {
            g->sfx = SfxBump;
            return;
        }
        m->x = nx, m->y = ny;
        if(m->carry == CarryFood) g->trail[TeamB][ny][nx] = 255; // ROM: carrier lays $FF trail
        for(int t = 0; t < 2; t++)
            if(hole_on_surf(g, t, nx, ny) >= 0) {
                m->loc = LocNestB + t;
                m->y = 0;
                take_followers(g, LocSurf, nx, ny);
                if(t == TeamB && m->carry == CarryFood) {
                    m->carry = CarryNone;
                    g->col[TeamB].food++;
                    toast(g, "Food delivered! +1");
                    g->sfx = SfxGood;
                }
                if(t == TeamR) toast(g, "Red nest! Find their queen");
            }
        return;
    }
    int n = m->loc - LocNestB;
    uint8_t c = g->nest[n][ny][nx];
    if(c == N_ROCK) {
        g->sfx = SfxBump;
        return;
    }
    if(c == N_DIRT) {
        // you dig by walking into dirt; slower than walking
        if(nx < 1 || nx >= GW - 1 || ny >= GH - 1) return;
        if(ny == 0) { // break through to the yard: a new entrance right above
            Colony* col = &g->col[n];
            if(col->holes >= MAX_HOLES) {
                toast(g, "Too many entrances already");
                g->sfx = SfxBad;
                return;
            }
            int sy = col->hole_y[0];
            for(int dy = -1; dy <= 1; dy++)
                for(int dx = -1; dx <= 1; dx++)
                    if(inb(nx + dx, sy + dy)) g->surf[sy + dy][nx + dx] &= ~S_ROCK;
            col->hole_x[col->holes] = nx, col->hole_y[col->holes] = sy;
            col->holes++;
            g->holes_dirty |= 1 << n;
            toast(g, "Broke through! New entrance");
            g->sfx = SfxGood;
        }
        g->nest[n][ny][nx] = N_TUNNEL;
        g->nest_dirty |= 1 << n;
        g->move_cd = 3;
#ifdef HOST
        dbg_dig[1]++;
#endif
    }
    m->x = nx, m->y = ny;
}

static int food_adjacent(Game* g, int* fx, int* fy) {
    Ant* m = me(g);
    if(m->loc != LocSurf) return 0;
    for(int k = -1; k < 8; k++) {
        int x = m->x + (k < 0 ? 0 : DX[k]), y = m->y + (k < 0 ? 0 : DY[k]);
        if(inb(x, y) && !(g->surf[y][x] & S_ROCK) && (g->surf[y][x] & S_FOOD)) {
            *fx = x, *fy = y;
            return 1;
        }
    }
    return 0;
}

const char* game_hint(Game* g) {
    Ant* m = me(g);
    int fx, fy;
    bool hungry = m->energy < HUNGRY || g->me_hp < ME_HP;
    if(m->carry == CarryFood) return hungry ? "Eat it" : "Drop";
    if(food_adjacent(g, &fx, &fy)) return hungry ? "Eat" : "Grab food";
    if(m->loc == LocNestB && hungry && g->col[TeamB].food) return "Eat stores";
    return NULL;
}

static void player_ok(Game* g) {
    Ant* m = me(g);
    int fx, fy;
    bool hungry = m->energy < HUNGRY || g->me_hp < ME_HP;
    if(m->carry == CarryFood) {
        if(hungry) {
            m->carry = CarryNone, m->energy = 255, g->me_hp = ME_HP;
            toast(g, "Yum. Full again");
        } else if(m->loc == LocNestB) {
            m->carry = CarryNone;
            g->col[TeamB].food++;
            toast(g, "Food stored +1");
        } else if(m->loc == LocSurf && (g->surf[m->y][m->x] & S_FOOD) < 15 && !(g->surf[m->y][m->x] & S_ROCK)) {
            m->carry = CarryNone;
            g->surf[m->y][m->x]++;
        }
        g->sfx = SfxBump;
        return;
    }
    if(food_adjacent(g, &fx, &fy)) {
        g->surf[fy][fx]--;
        if(hungry) {
            m->energy = 255, g->me_hp = ME_HP;
            toast(g, "Yum. Full again");
        } else {
            m->carry = CarryFood;
            if(!(g->tips & 1)) {
                g->tips |= 1;
                toast(g, "Carry it home. Trail!");
            }
        }
        g->sfx = SfxBump;
        return;
    }
    if(m->loc == LocNestB && hungry && g->col[TeamB].food) {
        g->col[TeamB].food--;
        m->energy = 255, g->me_hp = ME_HP;
        toast(g, "Yum. Full again");
        g->sfx = SfxBump;
    }
}

// ROM recruit_apply_02A1F4: scan from the last index down, no distance check.
// P: nearest first feels better on a small screen, so we sort by distance.
static void recruit(Game* g, int n) {
    Ant* m = me(g);
    int got = 0;
    for(int r = 1; r < 64 && got < n; r++)
        for(int i = MAX_ANTS - 1; i >= 0 && got < n; i--) {
            Ant* a = &g->ants[i];
            if(!a->alive || a->team != TeamB || a->follow || i == g->me) continue;
            if(a->caste != CasteWorker && a->caste != CasteSoldier) continue;
            int d = (a->loc == m->loc) ? (a->x - m->x) * (a->x - m->x) + (a->y - m->y) * (a->y - m->y) : 64 * 64;
            if(d > r * r) continue;
            a->follow = 1;
            a->carry = CarryNone;
            got++;
        }
    char b[32];
    snprintf(b, sizeof b, got ? "%d ants follow you" : "No free ants nearby", got);
    toast(g, b);
    g->sfx = got ? SfxGood : SfxBad;
}

static void release(Game* g) {
    int n = 0;
    for(int i = 0; i < MAX_ANTS; i++)
        if(g->ants[i].follow) g->ants[i].follow = 0, n++;
    toast(g, n ? "Followers released" : "Nobody was following");
}

// ---------- tick ----------
static void sim_tick(Game* g) {
    g->ticks++;
    build_occ(g);
    for(int t = 0; t < 2; t++) {
        if(g->holes_dirty & (1 << t))
            bfs(g, g->home[t], LocSurf, g->col[t].hole_x, g->col[t].hole_y, g->col[t].holes);
        if((g->nest_dirty | g->holes_dirty) & (1 << t)) rebuild_nest(g, t);
    }
    g->nest_dirty = g->holes_dirty = 0;

    // P: ROM steps every 2 ticks; we step every 4 (2.1 cells/s) because 6 px jumps at 4 Hz
    // smear on the Flipper LCD. Rates below that are per-tick are halved to match.
    for(int i = (g->ticks & 3); i < MAX_ANTS; i += 4) {
        Ant* a = &g->ants[i];
        if(!a->alive || i == g->me || a->busy) continue;
        int e = enemy_near(g, a, 1);
        bool fighter = a->caste == CasteSoldier || a->loc != LocSurf || a->follow;
        if(e >= 0 && fighter && a->caste != CasteBreeder && rnd(g, a->loc == LocSurf ? 16 : 6) == 0) {
            duel(g, i, e);
            continue;
        }
        ant_step(g, i);
    }
    // hunger: P -1 per 8 ticks (x2 in Road); starving ants die
    int hshift = g->hazards & HZ_HUNGRY ? 2 : 3;
    if((g->ticks & ((1 << hshift) - 1)) == 0)
        for(int i = 0; i < MAX_ANTS; i++) {
            Ant* a = &g->ants[i];
            if(!a->alive || a->caste == CasteQueen) continue;
            if(a->energy) a->energy--;
            else if(i == g->me) {
                if((g->ticks & 63) == 0) {
                    toast(g, "Starving! Eat something");
                    player_hit(g);
                }
            } else if(rnd(g, 16) == 0)
                { DBG(4); kill_ant(g, i, true); }
        }
    // trophallaxis (ROM): hungry yellow ant fed by an adjacent nestmate with >= $80
    Ant* m = me(g);
    if(m->alive && m->energy < HUNGRY) {
        for(int k = 0; k < 8; k++) {
            int x = m->x + DX[k], y = m->y + DY[k];
            if(!inb(x, y)) continue;
            int o = occ[m->loc][y][x];
            if(!o) continue;
            Ant* d = &g->ants[o - 1];
            if(d->team != TeamB || d->energy < 0x80 || o - 1 == g->me) continue;
            int amt = d->energy - 0x10;
            if(amt > 0x80) amt = 0x80;
            d->energy -= amt;
            m->energy = m->energy + amt > 255 ? 255 : m->energy + amt;
            toast(g, "A nestmate shared food");
            break;
        }
    }
    // scent decay (ROM: once per 128 ticks, trail halves, <8 -> 0)
    if((g->ticks & 127) == 64) {
        uint8_t* p = &g->trail[0][0][0];
        for(int i = 0; i < 2 * GW * GH; i++) p[i] = p[i] < 8 ? 0 : p[i] >> 1;
    }
    fights_tick(g);
    for(int t = 0; t < 2; t++) colony_tick(g, t);
    // P: keep food on the ground
    // P: ROM food spawner is a stub. One fresh pile every ~25 s while the yard runs low.
    int want = (g->hazards & HZ_SCARCE ? 60 : 140);
    if(g->food_cd) g->food_cd--;
    else if(food_on_surface(g) < want) {
        place_food(g, 24);
        g->food_cd = g->hazards & HZ_SCARCE ? 200 : 90;
    }
    // marriage flight (ROM $02:9E35): pop >= 100 and breeders >= 20, cooldown 200
    if(g->flight_cd) g->flight_cd--;
    for(int t = 0; t < 2 && !g->flight_cd; t++) {
        int br = 0;
        for(int i = 0; i < MAX_ANTS; i++)
            br += g->ants[i].alive && g->ants[i].team == t && g->ants[i].caste == CasteBreeder;
        if(g->col[t].pop >= 100 && br >= 20) {
            g->flight_cd = 200;
            int flew = 0;
            for(int i = 0; i < MAX_ANTS && flew < 20; i++) {
                Ant* a = &g->ants[i];
                if(a->alive && a->team == t && a->caste == CasteBreeder) a->alive = 0, flew++;
            }
            g->col[t].flights++;
            if(t == TeamB) toast(g, "Marriage flight! New queens fly");
        }
    }
    hazards_tick(g);
    count(g);
    // red queen dead and no reds left: also counts (ROM victory = red presence 0)
    if(!g->won && g->col[TeamR].pop == 0) g->won = 1, g->why = 0;
}

void game_tick(Game* g) {
    if(g->screen == ScrTitle || g->screen == ScrPick || g->screen == ScrHelp) {
        g->ticks++;
        return;
    }
    if(g->screen == ScrEnd) return;
    if(g->toast_t && g->screen == ScrPlay) g->toast_t--;
    if(g->screen != ScrPlay) return; // paused in menus

    // player moves every tick while a direction is held (faster than colony ants)
    if(g->move_cd) g->move_cd--;
    else if(g->held && me(g)->alive) {
        static const uint8_t D8[] = {0, 4, 2, 6}; // Up Down Right Left -> ROM dir
        player_move(g, D8[g->held - 1]);
        if(!g->move_cd) g->move_cd = 2; // ~4 cells/s while held
    }

    int runs = g->speed == 2 ? 2 : 1;
    if(g->speed == 0 && (g->subtick++ & 1)) runs = 0;
    for(int r = 0; r < runs && !g->won; r++) sim_tick(g);

    if(!me(g)->alive && !g->won) rebirth(g);
    count(g);
    if(g->won) {
        g->screen = ScrEnd;
        g->sfx = g->won == 1 ? SfxGood : SfxBad;
        g->has_save = 0;
    }
}

// ---------- menus ----------
int title_items(Game* g, const char** out) {
    int n = 0;
    if(g->has_save) out[n++] = "Continue";
    out[n++] = "New colony";
    out[n++] = "How to play";
    return n;
}

void menu_items(Game* g, const char** out) {
    static const char* const sp[] = {"Speed: slow", "Speed: normal", "Speed: fast"};
    out[0] = "Resume";
    out[1] = "Map";
    out[2] = "Colony jobs";
    out[3] = "Status";
    out[4] = sp[g->speed];
    out[5] = "Save & quit";
}

const char* game_advice(Game* g) {
    Colony* b = &g->col[TeamB];
    if(b->queen == 0xFF) return "Our queen is dead";
    if(b->food < 3) return "Hungry! Bring food home";
    if(b->pop + b->eggs >= b->tunnels) return "Nest is full: dig more";
    if(g->col[TeamR].pop > b->pop + 8) return "Reds outnumber us";
    if(b->pop > g->col[TeamR].pop + 15) return "Strong! Raid the red nest";
    return "The colony is doing fine";
}

static void adjust(uint8_t* v, int i, int delta) {
    // keep sum 100: move points one at a time to/from the other two
    for(int s = 0; s < 5; s++) {
        int a = (i + 1) % 3, b = (i + 2) % 3;
        if(delta > 0) {
            if(v[i] >= 100) return;
            int from = v[a] >= v[b] ? a : b;
            if(!v[from]) return;
            v[from]--, v[i]++;
        } else {
            if(!v[i]) return;
            int to = v[a] <= v[b] ? a : b;
            v[to]++, v[i]--;
        }
    }
}

void game_input(Game* g, InputKey key, InputType type) {
    // d-pad hold tracking for walking
    if(g->screen == ScrPlay && key <= InputKeyLeft) {
        if(type == InputTypePress) {
            g->held = key + 1;
            static const uint8_t D8[] = {0, 4, 2, 6};
            if(me(g)->alive) player_move(g, D8[key]);
            g->move_cd = 3; // brief pause before auto-walk, so taps are single steps
        } else if(type == InputTypeRelease && g->held == key + 1)
            g->held = 0;
        return;
    }
    if(type == InputTypeRelease || type == InputTypePress) return;
    bool nav = type == InputTypeShort || type == InputTypeRepeat;

    switch(g->screen) {
    case ScrTitle: {
        const char* it[4];
        int n = title_items(g, it);
        if(key == InputKeyUp && nav) g->cursor = (g->cursor + n - 1) % n;
        if(key == InputKeyDown && nav) g->cursor = (g->cursor + 1) % n;
        if(key == InputKeyBack && type == InputTypeShort) g->req = ReqQuit;
        if(key == InputKeyOk && type == InputTypeShort) {
            const char* s = it[g->cursor];
            if(!strcmp(s, "Continue")) g->req = ReqLoad;
            else if(!strcmp(s, "New colony")) g->screen = ScrPick, g->cursor = 0;
            else g->screen = ScrHelp, g->sub = 0, g->back_to = ScrTitle;
        }
        break;
    }
    case ScrPick:
        if(key == InputKeyUp && nav) g->cursor = (g->cursor + NSCEN - 1) % NSCEN;
        if(key == InputKeyDown && nav) g->cursor = (g->cursor + 1) % NSCEN;
        if(key == InputKeyBack && type == InputTypeShort) g->screen = ScrTitle, g->cursor = 0;
        if(key == InputKeyOk && type == InputTypeShort) game_new(g, g->cursor);
        break;
    case ScrPlay:
        if(key == InputKeyOk && type == InputTypeShort) player_ok(g);
        if(key == InputKeyOk && type == InputTypeLong) g->screen = ScrAntMenu, g->cursor = 0;
        if(key == InputKeyBack && (type == InputTypeShort || type == InputTypeLong)) {
            g->screen = ScrMenu, g->cursor = 0, g->held = 0;
        }
        break;
    case ScrMenu:
        if(key == InputKeyUp && nav) g->cursor = (g->cursor + MENU_N - 1) % MENU_N;
        if(key == InputKeyDown && nav) g->cursor = (g->cursor + 1) % MENU_N;
        if(key == InputKeyBack && type == InputTypeShort) g->screen = ScrPlay;
        if(key == InputKeyOk && type == InputTypeShort) switch(g->cursor) {
            case 0: g->screen = ScrPlay; break;
            case 1: g->screen = ScrMap, g->sub = me(g)->loc; break;
            case 2: g->screen = ScrColony, g->sub = 0, g->cursor = 0; break;
            case 3: g->screen = ScrStatus; break;
            case 4: g->speed = (g->speed + 1) % 3; break;
            case 5: g->req = ReqSaveQuit; break;
            }
        // left/right also cycles speed when it is highlighted
        if(g->cursor == 4 && nav && (key == InputKeyLeft || key == InputKeyRight))
            g->speed = (g->speed + (key == InputKeyRight ? 1 : 2)) % 3;
        break;
    case ScrMap:
        if(nav && key == InputKeyRight) g->sub = (g->sub + 1) % 3;
        if(nav && key == InputKeyLeft) g->sub = (g->sub + 2) % 3;
        if(type == InputTypeShort && (key == InputKeyBack || key == InputKeyOk)) g->screen = ScrMenu, g->cursor = 1;
        break;
    case ScrColony: {
        uint8_t* v = g->sub ? g->col[TeamB].caste : g->col[TeamB].beh;
        if(key == InputKeyUp && nav) g->cursor = (g->cursor + 2) % 3;
        if(key == InputKeyDown && nav) g->cursor = (g->cursor + 1) % 3;
        if(key == InputKeyRight && nav) adjust(v, g->cursor, 1);
        if(key == InputKeyLeft && nav) adjust(v, g->cursor, -1);
        if(key == InputKeyOk && type == InputTypeShort) g->sub ^= 1;
        if(key == InputKeyBack && type == InputTypeShort) g->screen = ScrMenu, g->cursor = 2;
        break;
    }
    case ScrStatus:
        if(type == InputTypeShort && (key == InputKeyBack || key == InputKeyOk)) g->screen = ScrMenu, g->cursor = 3;
        break;
    case ScrAntMenu:
        if(key == InputKeyUp && nav) g->cursor = (g->cursor + 2) % 3;
        if(key == InputKeyDown && nav) g->cursor = (g->cursor + 1) % 3;
        if(key == InputKeyBack && type == InputTypeShort) g->screen = ScrPlay;
        if(key == InputKeyOk && type == InputTypeShort) {
            if(g->cursor == 0) recruit(g, 5);
            if(g->cursor == 1) recruit(g, 10);
            if(g->cursor == 2) release(g);
            g->screen = ScrPlay;
        }
        break;
    case ScrHelp:
        if(nav && (key == InputKeyRight || key == InputKeyOk)) {
            if(g->sub < 3) g->sub++;
            else g->screen = g->back_to, g->cursor = 0;
        }
        if(nav && key == InputKeyLeft && g->sub) g->sub--;
        if(key == InputKeyBack && type == InputTypeShort) g->screen = g->back_to, g->cursor = 0;
        break;
    case ScrEnd:
        if(type == InputTypeShort && (key == InputKeyOk || key == InputKeyBack)) {
            g->screen = ScrTitle, g->cursor = 0;
            g->req = ReqSave; // overwrite with a finished game so Continue disappears
        }
        break;
    }
}
