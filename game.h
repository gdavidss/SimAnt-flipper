// Anthill: core game state. Plain-old-data so the whole struct is the save file.
// Rules marked "ROM:" follow a reverse-engineered 1993 ant-colony sim; "P:" values are tuned here.
#pragma once
#include <stdbool.h>
#include <stdint.h>
#ifdef HOST
#include "host/gui_host.h"
#else
#include <gui/gui.h>
#include <input/input.h>
#endif

#define GAME_MAGIC 0x414E5432u // bump when Game layout changes
#define TICK_MS    116 // ROM: one sim tick per 7 NMIs = 8.59 Hz

// Surface patch and both nests share one grid: 64x28 cells (ROM scent map is 64x32), 6 px each.
#define GW    64
#define GH    28
#define CELL  6

#define MAX_ANTS 220
#define MAX_EGGS 48
#define ME_HP    3
#define MAX_HOLES 4
#define HUNGRY   0x30 // ROM: "hungry" below $30

enum { LocSurf, LocNestB, LocNestR };
enum { TeamB, TeamR };
enum { CasteWorker, CasteSoldier, CasteBreeder, CasteQueen };
enum { JobForage, JobDig, JobNurse, JobGuard };
enum { CarryNone, CarryFood, CarryDirt };

#define S_ROCK 0x80
#define S_FOOD 0x0F
enum { N_DIRT = 0, N_TUNNEL = 1, N_ROCK = 2 };

enum { ScrTitle, ScrPick, ScrPlay, ScrMenu, ScrMap, ScrColony, ScrStatus, ScrAntMenu, ScrHelp, ScrEnd };
enum { ReqNone, ReqLoad, ReqSave, ReqSaveQuit, ReqQuit };
enum { SfxNone, SfxBump, SfxHurt, SfxGood, SfxBad };

// Hazard flags per scenario
#define HZ_SPIDER 1
#define HZ_RAIN   2
#define HZ_STOMP  4  // cat paw / feet
#define HZ_SWEEP  8  // bicycle / mower
#define HZ_HUNGRY 16 // energy drains twice as fast
#define HZ_SCARCE 32 // half the food

typedef struct {
    uint8_t x, y;
    uint8_t loc : 2, team : 1, caste : 2, alive : 1, follow : 1, raid : 1;
    uint8_t job : 2, carry : 2, dir : 3, busy : 1; // dir: 0 N .. 7 NW (ROM order); busy = in a fight
    uint8_t energy; // ROM "hunger" byte: $FF full, 0 starving
    uint8_t timer;
} Ant;

typedef struct {
    uint8_t x, y, loc, age; // age 0 = free slot
} Egg;

// ROM combatant pool ($7F:E87E): fighters lock together for a while, then one dies.
#define MAX_FIGHTS 8
#define FIGHT_T    20 // ticks (~2.3 s); ROM holds 25/50
typedef struct {
    uint8_t a, b, t; // t 0 = free slot
} Fight;

typedef struct {
    uint16_t pop, eggs, food;
    uint16_t born, died, kills, flights;
    uint8_t beh[3];   // Forage / Dig / Nurse %   (ROM default 60/20/20)
    uint8_t caste[3]; // Worker / Soldier / Breeder % (ROM default 60/40/0)
    uint8_t queen;    // ant index of queen, 0xFF = dead
    uint8_t hole_x[MAX_HOLES], hole_y[MAX_HOLES]; // [0] = main entrance
    uint8_t holes;
    uint8_t qx, qy;   // queen chamber
    uint16_t tunnels;
    uint8_t queen_energy;
    uint8_t lay_t;
} Colony;

typedef struct {
    uint32_t magic;
    uint32_t rng;
    uint32_t ticks;

    uint8_t surf[GH][GW];
    uint8_t nest[2][GH][GW];
    uint8_t trail[2][GH][GW]; // ROM trail scent maps (B, R)
    // Derived maps (rebuilt by BFS; also saved, simpler than rebuilding on load)
    uint8_t home[2][GH][GW];  // surface distance to each hole (ROM nest scent stand-in)
    uint8_t up[2][GH][GW];    // nest distance to exit
    uint8_t toq[2][GH][GW];   // nest distance to queen chamber

    Ant ants[MAX_ANTS];
    Egg eggs[MAX_EGGS];
    Fight fights[MAX_FIGHTS];
    Colony col[2];

    uint8_t me;
    uint8_t me_hp;
    uint8_t lives;
    uint8_t held;      // held d-pad: dir+1
    uint8_t move_cd;
    uint8_t ok_down;

    uint8_t scenario, hazards;
    uint8_t spider_x, spider_y, spider_on, spider_app; // ROM $E940 appetite
    uint16_t spider_t;
    uint8_t rain;
    uint16_t rain_t;
    uint8_t stomp_x, stomp_y, stomp_t; // warning countdown; 0 = idle
    uint16_t stomp_cd;
    uint8_t sweep_x, sweep_on;
    uint16_t sweep_cd;
    uint16_t food_cd;
    uint8_t nest_dirty;
    uint8_t holes_dirty;
    uint8_t flight_cd;

    uint8_t screen, cursor, sub, back_to;
    uint8_t req, sfx;
    uint8_t speed; // 0 slow 1 normal 2 fast
    uint8_t subtick;
    char toast[32];
    uint8_t toast_t;
    uint8_t has_save;
    uint8_t won; // 1 won, 2 lost
    uint8_t why; // end reason
    uint16_t tips;
} Game;

void game_boot(Game* g, uint32_t seed);
void game_new(Game* g, uint8_t scenario);
void game_tick(Game* g);
void game_input(Game* g, InputKey key, InputType type);
void game_draw(Game* g, Canvas* c);
