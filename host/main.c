// Host check: run the sim headless, assert invariants, dump screens as PPM.
//   ./host_sim shots   -> out/*.ppm of every screen
//   ./host_sim         -> soak test across all 8 scenarios
#include "../game.h"
#include "../ui.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

static Game G;
extern int dbg_death[6]; extern int dbg_floc[3][4]; extern int dbg_dig[2];

static void key(Game* g, InputKey k, InputType t) {
    game_input(g, k, t);
}
static void tap(Game* g, InputKey k) {
    key(g, k, InputTypePress);
    key(g, k, InputTypeShort);
    key(g, k, InputTypeRelease);
}
static void shot(Canvas* c, Game* g, const char* name) {
    char p[64];
    snprintf(p, sizeof p, "out/%s.ppm", name);
    game_draw(g, c);
    canvas_host_png(c, p);
}

static void check(Game* g) {
    int pop[2] = {0};
    for(int i = 0; i < MAX_ANTS; i++) {
        Ant* a = &g->ants[i];
        if(!a->alive) continue;
        pop[a->team]++;
        assert(a->x < GW && a->y < GH);
        if(a->loc != LocSurf) assert(g->nest[a->loc - 1][a->y][a->x] == N_TUNNEL);
        else assert(!(g->surf[a->y][a->x] & 0x80));
    }
    assert(pop[0] == g->col[0].pop && pop[1] == g->col[1].pop);
    for(int t = 0; t < 2; t++) {
        uint8_t* b = g->col[t].beh;
        uint8_t* k = g->col[t].caste;
        assert(b[0] + b[1] + b[2] == 100 && k[0] + k[1] + k[2] == 100);
    }
}

int main(int argc, char** argv) {
    Canvas* c = canvas_host_alloc();
    Game* g = &G;
    if(argc > 1 && !strcmp(argv[1], "shots")) {
        game_boot(g, 12345);
        g->has_save = 1;
        for(int i = 0; i < 20; i++) game_tick(g);
        shot(c, g, "00_title");
        g->has_save = 0;
        tap(g, InputKeyOk); // New colony
        tap(g, InputKeyDown);
        shot(c, g, "01_pick");
        tap(g, InputKeyUp);
        tap(g, InputKeyOk);
        shot(c, g, "02_start");
        for(int i = 0; i < 400; i++) game_tick(g);
        // walk to nearest food and grab it
        Ant* m = &g->ants[g->me];
        shot(c, g, "03_yard");
        // teleport next to a food pile for the hint screenshot
        for(int y = 0; y < GH; y++)
            for(int x = 1; x < GW; x++)
                if((g->surf[y][x] & S_FOOD) && !(g->surf[y][x] & S_ROCK) && !(g->surf[y][x - 1] & S_ROCK)) {
                    m->x = x - 1, m->y = y;
                    goto found;
                }
    found:
        game_tick(g);
        shot(c, g, "04_hint_grab");
        tap(g, InputKeyOk);
        for(int i = 0; i < 3; i++) game_tick(g);
        shot(c, g, "05_carry");
        // go home: into the hole
        m->x = g->col[0].hole_x[0] - 1, m->y = g->col[0].hole_y[0];
        key(g, InputKeyRight, InputTypePress);
        key(g, InputKeyRight, InputTypeRelease);
        for(int i = 0; i < 4; i++) game_tick(g);
        shot(c, g, "06_nest");
        // walk down the shaft
        for(int i = 0; i < 9; i++) tap(g, InputKeyDown), game_tick(g), game_tick(g), game_tick(g);
        shot(c, g, "07_queen");
        key(g, InputKeyOk, InputTypePress);
        key(g, InputKeyOk, InputTypeLong);
        key(g, InputKeyOk, InputTypeRelease);
        shot(c, g, "08_antmenu");
        tap(g, InputKeyOk);
        tap(g, InputKeyBack);
        shot(c, g, "09_menu");
        tap(g, InputKeyDown), tap(g, InputKeyOk);
        shot(c, g, "10_map_nest");
        tap(g, InputKeyLeft);
        shot(c, g, "11_map_yard");
        tap(g, InputKeyBack);
        tap(g, InputKeyDown), tap(g, InputKeyOk);
        tap(g, InputKeyRight), tap(g, InputKeyRight);
        shot(c, g, "12_jobs");
        tap(g, InputKeyOk), tap(g, InputKeyDown);
        shot(c, g, "13_castes");
        tap(g, InputKeyBack), tap(g, InputKeyDown), tap(g, InputKeyOk);
        shot(c, g, "14_status");
        g->screen = ScrHelp, g->sub = 1;
        shot(c, g, "15_help");
        g->screen = ScrPlay;
        // hazards
        game_new(g, 3);
        for(int i = 0; i < 300; i++) game_tick(g);
        g->stomp_x = g->ants[g->me].x + 2, g->stomp_y = g->ants[g->me].y, g->stomp_t = 10;
        g->toast_t = 0;
        shot(c, g, "16_stomp");
        game_new(g, 0);
        g->spider_on = 1, g->spider_x = g->ants[g->me].x + 5, g->spider_y = g->ants[g->me].y - 2;
        shot(c, g, "17_spider");
        { // a fight next to the player, plus the player in one
            game_new(g, 0);
            Ant* me = &g->ants[g->me];
            int r = -1, r2 = -1, b = -1;
            for(int i = 0; i < MAX_ANTS; i++) {
                if(!g->ants[i].alive || i == g->me || g->ants[i].caste == CasteQueen) continue;
                if(g->ants[i].team == TeamR) { if(r < 0) r = i; else if(r2 < 0) r2 = i; }
                else if(b < 0) b = i;
            }
            g->ants[r].loc = g->ants[b].loc = g->ants[r2].loc = LocSurf;
            g->ants[b].x = me->x - 6, g->ants[b].y = me->y; g->ants[r].x = me->x - 5, g->ants[r].y = me->y;
            g->ants[r2].x = me->x + 1, g->ants[r2].y = me->y;
            g->toast_t = 0;
            game_tick(g); // builds occupancy
            key(g, InputKeyRight, InputTypePress); key(g, InputKeyRight, InputTypeRelease);
            g->fights[1] = (Fight){b, r, FIGHT_T}; g->ants[b].busy = g->ants[r].busy = 1;
            for(int f = 0; f < 4; f++) {
                char n[24]; snprintf(n, sizeof n, "19_fight_%d", f);
                g->ticks++;
                shot(c, g, n);
            }
            int fx, fy; (void)fx; (void)fy;
            for(int y = 0; y < GH; y++) for(int x = 1; x < GW; x++)
                if((g->surf[y][x] & S_FOOD) && !(g->surf[y][x] & S_ROCK) && !(g->surf[y][x-1] & S_ROCK)) { me->x = x - 1, me->y = y; me->busy = 0; goto f2; }
        f2:
            for(int f = 0; f < MAX_FIGHTS; f++) g->fights[f].t = 0;
            shot(c, g, "20_hint");
            game_new(g, 0);
        }
        { // dig up through the ceiling of our nest: a new entrance appears in the yard
            game_new(g, 0);
            Ant* me = &g->ants[g->me];
            int col = g->col[0].hole_x[0] + 6;
            me->loc = LocNestB, me->x = col, me->y = 5;
            g->nest[0][5][col] = N_TUNNEL;
            for(int i = 0; i < 5; i++) { tap(g, InputKeyUp); g->move_cd = 0; game_tick(g); }
            shot(c, g, "21_dig_up");
            assert(g->col[0].holes == 2);
            tap(g, InputKeyUp); game_tick(g);
            assert(me->loc == LocSurf && me->x == col);
            g->toast_t = 0;
            shot(c, g, "22_new_hole");
            game_new(g, 0);
        }
        g->toast_t = 0;
        g->ants[g->me].x = 12, g->ants[g->me].y = 4;
        g->spider_x = 0, g->spider_y = 0, g->rain = 50;
        shot(c, g, "17b_spider_edge");
        g->won = 1;
        game_tick(g);
        shot(c, g, "18_end");
        return 0;
    }

    if(argc > 1 && !strcmp(argv[1], "idle")) {
        for(int s = 0; s < NSCEN; s++) {
            game_boot(g, 99 + s);
            game_new(g, s);
            Ant* m = &g->ants[g->me];
            m->loc = LocNestB, m->x = g->col[0].qx, m->y = g->col[0].qy; // park in the nest
            printf("%s:", SCEN[s].name);
            for(int t = 1; t <= 12000 && g->screen != ScrEnd; t++) {
                g->ants[g->me].energy = 255;
                game_tick(g);
                check(g);
                if(t % 1500 == 0)
                    printf(" [%dm B%d/%d f%d R%d/%d f%d]", t * TICK_MS / 60000, g->col[0].pop, g->col[0].eggs, g->col[0].food,
                           g->col[1].pop, g->col[1].eggs, g->col[1].food);
            }
            printf(" won=%d\n", g->won);
        }
        return 0;
    }
    // soak: every scenario, ~20 sim-minutes, random player input
    for(int s = 0; s < NSCEN; s++) {
        game_boot(g, 777 + s);
        game_new(g, s);
        int t;
        for(t = 0; t < 10000 && g->screen != ScrEnd; t++) {
            if(t % 7 == 0) {
                InputKey k = (InputKey)(rand() % 4);
                key(g, k, InputTypePress);
                if(rand() % 3 == 0) key(g, k, InputTypeRelease);
            }
            if(t % 53 == 0) tap(g, InputKeyOk);
            game_tick(g);
            check(g);
        }
        int br = 0;
        printf("%-7s t=%5d won=%d B pop %3d food %3d tunnels %3d born %3d | R pop %3d food %3d born %3d | lives %d\n",
               SCEN[s].name, t, g->won, g->col[0].pop, g->col[0].food, g->col[0].tunnels, g->col[0].born,
               g->col[1].pop, g->col[1].food, g->col[1].born, g->lives);
        printf("   deaths fight %d queen %d spider %d hazard %d starve %d\n", dbg_death[0], dbg_death[1], dbg_death[2], dbg_death[3], dbg_death[4]);
        printf("   fights by initiator loc/caste: surf W%d S%d  nestB W%d S%d  nestR W%d S%d | digs ant %d me %d\n", dbg_floc[0][0], dbg_floc[0][1], dbg_floc[1][0], dbg_floc[1][1], dbg_floc[2][0], dbg_floc[2][1], dbg_dig[0], dbg_dig[1]);
        memset(dbg_death, 0, sizeof dbg_death); memset(dbg_floc, 0, sizeof dbg_floc); memset(dbg_dig, 0, sizeof dbg_dig);
        (void)br;
    }
    printf("ok\n");
    return 0;
}
