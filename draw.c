// Rendering. Close-up = 6 px cells under an 8 px HUD; pixel camera follows you.
// Visual language: black ant = solid silhouette, red ant = hollow silhouette,
// you = black ant inside blinking corner brackets, food = round crumbs, nest holes = rings.
#include "game.h"
#include "ui.h"
#include <stdio.h>
#include <string.h>

// Clipped primitives. The Flipper's u8g2 takes unsigned coordinates, so a line or circle that
// pokes off-screen wraps around and streaks across the display. Everything below goes through these.
static void sdot(Canvas* c, int x, int y) {
    if((unsigned)x < 128 && (unsigned)y < 64) canvas_draw_dot(c, x, y);
}
static void sline(Canvas* c, int x0, int y0, int x1, int y1) {
    int dx = x1 > x0 ? x1 - x0 : x0 - x1, sx = x0 < x1 ? 1 : -1;
    int dy = -(y1 > y0 ? y1 - y0 : y0 - y1), sy = y0 < y1 ? 1 : -1, e = dx + dy;
    for(;;) {
        sdot(c, x0, y0);
        if(x0 == x1 && y0 == y1) return;
        int e2 = 2 * e;
        if(e2 >= dy) e += dy, x0 += sx;
        if(e2 <= dx) e += dx, y0 += sy;
    }
}
static void sdisc(Canvas* c, int x, int y, int r, bool fill) {
    for(int dy = -r; dy <= r; dy++)
        for(int dx = -r; dx <= r; dx++) {
            int d = dx * dx + dy * dy;
            if(d <= r * r + r && (fill || d >= r * r - r)) sdot(c, x + dx, y + dy);
        }
}
static void sbox(Canvas* c, int x, int y, int w, int h) {
    if(x < 0) w += x, x = 0;
    if(y < 0) h += y, y = 0;
    if(x + w > 128) w = 128 - x;
    if(y + h > 64) h = 64 - y;
    if(w > 0 && h > 0) canvas_draw_box(c, x, y, w, h);
}
static void srbox(Canvas* c, int x, int y, int w, int h, int r) {
    if(x >= 0 && y >= 0 && x + w <= 128 && y + h <= 64) canvas_draw_rbox(c, x, y, w, h, r);
    else sbox(c, x, y, w, h);
}
#define canvas_draw_dot(c, x, y)          sdot(c, x, y)
#define canvas_draw_line(c, a, b, d, e)   sline(c, a, b, d, e)
#define canvas_draw_circle(c, x, y, r)    sdisc(c, x, y, r, false)
#define canvas_draw_disc(c, x, y, r)      sdisc(c, x, y, r, true)
#define canvas_draw_box(c, x, y, w, h)    sbox(c, x, y, w, h)
#define canvas_draw_rbox(c, x, y, w, h, r) srbox(c, x, y, w, h, r)

#define FY 8 // field top
#define FH 56

// ---------- tiny 3x5 digits for the HUD ----------
static const uint16_t DIG[10] = {
    0x7B6F, 0x2C97, 0x73E7, 0x73CF, 0x5BC9, 0x79CF, 0x79EF, 0x7249, 0x7BEF, 0x7BCF};

static int tiny_num(Canvas* c, int x, int y, int v) {
    char b[6];
    int n = snprintf(b, sizeof b, "%d", v);
    for(int i = 0; i < n; i++) {
        uint16_t g = DIG[b[i] - '0'];
        for(int r = 0; r < 5; r++)
            for(int k = 0; k < 3; k++)
                if(g >> (14 - (r * 3 + k)) & 1) canvas_draw_dot(c, x + k, y + r);
        x += 4;
    }
    return x;
}

// ---------- sprites: rows facing east, rotated in code ----------
static const char* const ANT_B[7] = {
    "...#..#..", "....##..#", ".##.####.", "#########", ".##.####.", "....##..#", "...#..#.."};
static const char* const ANT_R[7] = {
    "...#..#..", "....##..#", ".##.####.", "#..##..#.", ".##.####.", "....##..#", "...#..#.."};
static const char* const QUEEN[9] = {
    "....#..#...", "....#..#...", "..#..##..#.", ".###.####..", "#####.#####",
    ".###.####..", "..#..##..#.", "....#..#...", "....#..#..."};
// small 5x3 HUD glyphs
static const char* const MINI_B[3] = {"#.#.#", "#####", "#.#.#"};
static const char* const MINI_R[3] = {"#.#.#", "##.##", "#.#.#"};

static void blit(Canvas* c, const char* const* rows, int nr, int cx, int cy, int dir) {
    // cx,cy = sprite center; dir 0 E 1 S 2 W 3 N
    int nc = strlen(rows[0]);
    for(int r = 0; r < nr; r++)
        for(int k = 0; k < nc; k++) {
            if(rows[r][k] != '#') continue;
            int u = k - nc / 2, v = r - nr / 2, dx, dy;
            switch(dir) {
            case 0: dx = u, dy = v; break;
            case 2: dx = -u, dy = v; break;
            case 1: dx = -v, dy = u; break;
            default: dx = v, dy = -u; break;
            }
            canvas_draw_dot(c, cx + dx, cy + dy);
        }
}

static int face4(int d8) {
    static const uint8_t F[8] = {3, 0, 0, 0, 1, 2, 2, 2};
    return F[d8 & 7];
}

static void crumb(Canvas* c, int x, int y) {
    canvas_draw_box(c, x - 1, y, 3, 1);
    canvas_draw_box(c, x, y - 1, 1, 3);
}

static void draw_ant(Canvas* c, const Ant* a, int x, int y) {
    int d = face4(a->dir);
    if(a->caste == CasteQueen) {
        blit(c, QUEEN, 9, x, y, d);
        return;
    }
    blit(c, a->team == TeamB ? ANT_B : ANT_R, 7, x, y, d);
    if(a->caste == CasteSoldier) { // soldiers: oversized jaws
        static const int8_t JX[4] = {5, 0, -5, 0}, JY[4] = {0, 5, 0, -5};
        int jx = x + JX[d], jy = y + JY[d];
        canvas_draw_dot(c, jx + (d & 1), jy + !(d & 1));
        canvas_draw_dot(c, jx - (d & 1), jy - !(d & 1));
    }
    if(a->carry) { // load held in the jaws
        static const int8_t CX[4] = {6, 0, -6, 0}, CY[4] = {0, 6, 0, -6};
        if(a->carry == CarryFood) crumb(c, x + CX[d], y + CY[d]);
        else canvas_draw_box(c, x + CX[d], y + CY[d], 2, 2);
    }
}

// ---------- camera ----------
typedef struct {
    int x, y; // world pixel at screen (0, FY)
} Cam;

static Cam cam_for(Game* g) {
    Ant* me = &g->ants[g->me];
    Cam k = {me->x * CELL + CELL / 2 - 64, me->y * CELL + CELL / 2 - FH / 2};
    if(k.x < 0) k.x = 0;
    if(k.y < 0) k.y = 0;
    if(k.x > GW * CELL - 128) k.x = GW * CELL - 128;
    if(k.y > GH * CELL - FH) k.y = GH * CELL - FH;
    return k;
}
// screen center of a cell
#define SX(k, cx) ((cx) * CELL + CELL / 2 - (k).x)
#define SY(k, cy) ((cy) * CELL + CELL / 2 - (k).y + FY)

static bool on_screen(int sx, int sy) {
    return sx > -8 && sx < 136 && sy > FY - 8 && sy < 72;
}

// ---------- world ----------
static void draw_surface(Canvas* c, Game* g, Cam k) {
    int x0 = k.x / CELL, y0 = k.y / CELL;
    for(int y = y0; y <= y0 + FH / CELL + 1 && y < GH; y++)
        for(int x = x0; x <= x0 + 128 / CELL + 1 && x < GW; x++) {
            uint8_t s = g->surf[y][x];
            int px = x * CELL - k.x, py = y * CELL - k.y + FY;
            if(s & S_ROCK) {
                canvas_draw_rbox(c, px, py, CELL, CELL, 1);
                continue;
            }
            int f = s & S_FOOD;
            if(f) { // 1-4 crumbs per cell depending on pile size
                crumb(c, px + 2, py + 2);
                if(f > 2) crumb(c, px + 4, py + 4);
                if(f > 5) crumb(c, px + 4, py + 1);
                if(f > 9) crumb(c, px + 1, py + 4);
                continue;
            }
            // your colony's food trail: a dotted path
            if(g->trail[TeamB][y][x] >= 128 && ((x + y) & 1)) canvas_draw_dot(c, px + 3, py + 3);
        }
    // nest holes: ring + mound; black colony filled, red colony hollow
    for(int t = 0; t < 2; t++)
        for(int h = 0; h < g->col[t].holes; h++) {
        int sx = SX(k, g->col[t].hole_x[h]), sy = SY(k, g->col[t].hole_y[h]);
        if(!on_screen(sx, sy)) continue;
        canvas_set_color(c, ColorWhite);
        canvas_draw_disc(c, sx, sy, 6);
        canvas_set_color(c, ColorBlack);
        canvas_draw_circle(c, sx, sy, 6);
        if(t == TeamB) canvas_draw_disc(c, sx, sy, 3);
        else canvas_draw_circle(c, sx, sy, 3);
    }
}

static void draw_nest(Canvas* c, Game* g, int n, Cam k) {
    int x0 = k.x / CELL, y0 = k.y / CELL;
    for(int y = y0; y <= y0 + FH / CELL + 1 && y < GH; y++)
        for(int x = x0; x <= x0 + 128 / CELL + 1 && x < GW; x++) {
            uint8_t v = g->nest[n][y][x];
            int px = x * CELL - k.x, py = y * CELL - k.y + FY;
            if(v == N_ROCK) {
                canvas_draw_rbox(c, px, py, CELL, CELL, 1);
                continue;
            }
            if(v == N_DIRT) { // soil: one speck per cell
                uint32_t h = (x * 73856093u) ^ (y * 19349663u);
                canvas_draw_dot(c, px + 1 + (h >> 3) % 4, py + 1 + (h >> 7) % 4);
                continue;
            }
            // tunnel: draw a wall wherever it touches soil, so tunnels read as caves
            bool l = x > 0 && g->nest[n][y][x - 1] != N_TUNNEL, r = x < GW - 1 && g->nest[n][y][x + 1] != N_TUNNEL;
            bool u = y > 0 && g->nest[n][y - 1][x] != N_TUNNEL, d = y < GH - 1 && g->nest[n][y + 1][x] != N_TUNNEL;
            if(l) canvas_draw_line(c, px, py, px, py + CELL - 1);
            if(r) canvas_draw_line(c, px + CELL - 1, py, px + CELL - 1, py + CELL - 1);
            if(u && !(y == 0 && g->up[n][y][x] == 0)) canvas_draw_line(c, px, py, px + CELL - 1, py);
            if(d) canvas_draw_line(c, px, py + CELL - 1, px + CELL - 1, py + CELL - 1);
        }
    // sunlight at the exit
    for(int h = 0; h < g->col[n].holes; h++) {
        int sx = SX(k, g->col[n].hole_x[h]), sy = SY(k, 0);
        if(on_screen(sx, sy))
            for(int i = -2; i <= 2; i += 2) canvas_draw_line(c, sx + i, sy - 3, sx + i * 2, sy - 7);
    }
    // food store heaped beside the queen
    Colony* col = &g->col[n];
    int fx = SX(k, col->qx + 2), fy = SY(k, col->qy) + 2;
    int m = col->food > 18 ? 18 : col->food;
    for(int i = 0; i < m; i++) crumb(c, fx + (i % 6) * 4 + (i / 6 & 1) * 2, fy - (i / 6) * 3);
}

// Fight: the two ants tumble inside a dust ball, legs flailing, bodies rolling around.
static void draw_fight(Canvas* c, int x, int y, int f, bool red_vs_black) {
    static const int8_t RX[8] = {0, 5, 7, 5, 0, -5, -7, -5}, RY[8] = {-7, -5, 0, 5, 7, 5, 0, -5};
    canvas_set_color(c, ColorWhite);
    sdisc(c, x, y, 8, true);
    canvas_set_color(c, ColorBlack);
    for(int k = 0; k < 8; k += 2) { // legs kicking out between the puffs
        int d = (k + f + 1) & 7;
        sline(c, x + RX[d] / 2, y + RY[d] / 2, x + RX[d] + RX[d] / 5, y + RY[d] + RY[d] / 5);
    }
    for(int k = 0; k < 8; k++) { // dust puffs rolling around the rim
        if((k + f) % 3 == 0) continue;
        int d = (k + f) & 7;
        sdisc(c, x + RX[d] * 2 / 3, y + RY[d] * 2 / 3, 2, false);
    }
    int d = f & 7, o = (d + 4) & 7; // the two fighters tumbling at the center
    sdisc(c, x + RX[d] / 4, y + RY[d] / 4, 1, true);
    if(red_vs_black) sdot(c, x + RX[o] / 4, y + RY[o] / 4);
    else sdisc(c, x + RX[o] / 4, y + RY[o] / 4, 1, true);
    if(f & 1) { // sparks
        int s = (f >> 1) & 1;
        sline(c, x + 8, y - 9 - s, x + 10, y - 11 - s);
        sline(c, x - 9 - s, y + 7, x - 11 - s, y + 9);
        sdot(c, x + 11, y + 2), sdot(c, x - 4, y - 11);
    }
}

static void draw_brackets(Canvas* c, int x, int y, int r) {
    for(int sx = -1; sx <= 1; sx += 2)
        for(int sy = -1; sy <= 1; sy += 2) {
            int cx = x + sx * r, cy = y + sy * r;
            canvas_draw_line(c, cx, cy, cx - sx * 2, cy);
            canvas_draw_line(c, cx, cy, cx, cy - sy * 2);
        }
}

static void draw_world(Canvas* c, Game* g) {
    Ant* me = &g->ants[g->me];
    int loc = me->loc;
    Cam k = cam_for(g);
    if(loc == LocSurf) draw_surface(c, g, k);
    else draw_nest(c, g, loc - 1, k);

    for(int i = 0; i < MAX_EGGS; i++) {
        Egg* e = &g->eggs[i];
        if(!e->age || e->loc != loc) continue;
        int sx = SX(k, e->x), sy = SY(k, e->y);
        if(!on_screen(sx, sy)) continue;
        sline(c, sx - 1, sy - 1, sx - 1, sy + 1), sline(c, sx + 1, sy - 1, sx + 1, sy + 1); // little egg
        sdot(c, sx, sy - 2), sdot(c, sx, sy + 2);
    }
    for(int i = 0; i < MAX_ANTS; i++) {
        Ant* a = &g->ants[i];
        if(!a->alive || a->loc != loc || i == g->me || a->busy) continue;
        int sx = SX(k, a->x), sy = SY(k, a->y);
        if(on_screen(sx, sy)) draw_ant(c, a, sx, sy);
    }
    for(int f = 0; f < MAX_FIGHTS; f++) {
        Fight* F = &g->fights[f];
        if(!F->t) continue;
        Ant *a = &g->ants[F->a], *b = &g->ants[F->b];
        if(a->loc != loc) continue;
        int sx = (SX(k, a->x) + SX(k, b->x)) / 2, sy = (SY(k, a->y) + SY(k, b->y)) / 2;
        if(on_screen(sx, sy)) draw_fight(c, sx, sy, g->ticks + f * 3, a->team != b->team);
    }
    if(loc == LocSurf) {
        if(g->spider_on) { // 8 legs, body sways a pixel as it walks
            static const char* const SPIDER[9] = {
                "#..#.....#..#", ".#..#...#..#.", "..#.#####.#..", "...#######...", "##.#######.##",
                "...#######...", "..#.#####.#..", ".#..#...#..#.", "#..#.....#..#"};
            blit(c, SPIDER, 9, SX(k, g->spider_x) + ((g->ticks >> 1) & 1), SY(k, g->spider_y), 0);
        }
        if(g->stomp_t) { // the shadow closes in before the stomp
            int sx = SX(k, g->stomp_x), sy = SY(k, g->stomp_y);
            int r = 4 + g->stomp_t;
            canvas_draw_circle(c, sx, sy, r);
            canvas_draw_circle(c, sx, sy, r > 16 ? 16 : r - 2 > 3 ? r - 2 : 3);
        }
        if(g->sweep_on) { // bicycle wheel rolling down its column
            int sx = SX(k, g->sweep_x) + CELL / 2, sy = SY(k, g->sweep_on - 1);
            canvas_draw_circle(c, sx, sy, 6);
            canvas_draw_circle(c, sx, sy, 5);
            canvas_draw_line(c, sx, sy - 5, sx, sy + 5);
            canvas_draw_line(c, sx - 5, sy, sx + 5, sy);
        }
        if(g->rain)
            for(int i = 0; i < 20; i++) {
                int x = (i * 37 + g->ticks * 3) % 128, y = FY + (i * 23 + g->ticks * 7) % FH;
                canvas_draw_line(c, x, y, x - 1, y + 3);
            }
    }
    // you: on a white halo so nothing hides you, with blinking brackets
    int sx = SX(k, me->x), sy = SY(k, me->y);
    if(!me->busy) {
        canvas_set_color(c, ColorWhite);
        canvas_draw_disc(c, sx, sy, 5);
        canvas_set_color(c, ColorBlack);
        draw_ant(c, me, sx, sy);
    }
    draw_brackets(c, sx, sy, (g->ticks >> 2) & 1 ? 7 : 8);
}

// ---------- HUD ----------
static void icon_heart(Canvas* c, int x, int y, bool full) {
    canvas_draw_dot(c, x + 1, y), canvas_draw_dot(c, x + 3, y);
    canvas_draw_line(c, x, y + 1, x + 4, y + 1);
    canvas_draw_line(c, x + 1, y + 2, x + 3, y + 2);
    canvas_draw_dot(c, x + 2, y + 3);
    if(!full) {
        canvas_set_color(c, ColorWhite);
        canvas_draw_line(c, x + 1, y + 1, x + 3, y + 1);
        canvas_draw_dot(c, x + 2, y + 2);
        canvas_set_color(c, ColorBlack);
    }
}

static void draw_hud(Canvas* c, Game* g) {
    Ant* me = &g->ants[g->me];
    canvas_set_color(c, ColorWhite);
    canvas_draw_box(c, 0, 0, 128, 8);
    canvas_set_color(c, ColorBlack);
    for(int i = 0; i < ME_HP; i++) icon_heart(c, i * 6, 1, i < g->me_hp);
    // stomach: blinks when hungry
    if(me->energy >= HUNGRY || (g->ticks >> 1) & 1) {
        canvas_draw_rframe(c, 19, 1, 13, 5, 1);
        canvas_draw_box(c, 20, 2, me->energy * 11 / 255, 3);
    }
    blit(c, MINI_B, 3, 39, 3, 0);
    int x = tiny_num(c, 43, 1, g->col[TeamB].pop);
    blit(c, MINI_R, 3, x + 4, 3, 0);
    x = tiny_num(c, x + 8, 1, g->col[TeamR].pop);
    crumb(c, x + 4, 3);
    tiny_num(c, x + 7, 1, g->col[TeamB].food);
    const char* where = me->loc == LocSurf ? "Yard" : me->loc == LocNestB ? "Our nest" : "Red nest";
    canvas_set_font(c, FontSecondary);
    canvas_draw_str_aligned(c, 127, 6, AlignRight, AlignBottom, where);
    canvas_draw_line(c, 0, 7, 127, 7);
}

// What OK does right now, bottom right. Only shown when there is something to do.
static void draw_hint(Canvas* c, Game* g) {
    const char* h = game_hint(g);
    if(!h) return;
    canvas_set_font(c, FontSecondary);
    int w = canvas_string_width(c, h) + 15;
    int x = 127 - w;
    canvas_set_color(c, ColorWhite);
    canvas_draw_box(c, x - 1, 52, w + 2, 12);
    canvas_set_color(c, ColorBlack);
    canvas_draw_rbox(c, x, 53, w, 11, 2);
    canvas_set_color(c, ColorWhite);
    sdisc(c, x + 6, 58, 3, false); // the round OK button
    sdot(c, x + 6, 58);
    canvas_draw_str(c, x + 12, 62, h);
    canvas_set_color(c, ColorBlack);
}

static void draw_toast(Canvas* c, Game* g) {
    if(!g->toast_t) return;
    canvas_set_font(c, FontSecondary);
    int w = canvas_string_width(c, g->toast) + 8;
    int x = 64 - w / 2;
    Ant* me = &g->ants[g->me];
    int y = SY(cam_for(g), me->y) < 30 ? 41 : 10; // keep clear of you
    canvas_set_color(c, ColorWhite);
    canvas_draw_box(c, x - 1, y - 1, w + 2, 12);
    canvas_set_color(c, ColorBlack);
    canvas_draw_rframe(c, x, y, w, 10, 2);
    canvas_draw_str_aligned(c, 64, y + 8, AlignCenter, AlignBottom, g->toast);
}

// ---------- widgets ----------
static void panel(Canvas* c, int x, int y, int w, int h) {
    canvas_set_color(c, ColorWhite);
    canvas_draw_box(c, x - 1, y - 1, w + 2, h + 2);
    canvas_set_color(c, ColorBlack);
    canvas_draw_rframe(c, x, y, w, h, 3);
}

static void list(Canvas* c, int x, int y, int w, const char* const* items, int n, int sel) {
    canvas_set_font(c, FontSecondary);
    for(int i = 0; i < n; i++) {
        int yy = y + i * 10;
        if(i == sel) {
            canvas_draw_rbox(c, x, yy, w, 10, 2);
            canvas_set_color(c, ColorWhite);
        }
        canvas_draw_str(c, x + 4, yy + 8, items[i]);
        canvas_set_color(c, ColorBlack);
    }
}

static void title_bar(Canvas* c, const char* t, const char* right) {
    canvas_draw_box(c, 0, 0, 128, 11);
    canvas_set_color(c, ColorWhite);
    canvas_set_font(c, FontPrimary);
    canvas_draw_str(c, 3, 9, t);
    if(right) {
        canvas_set_font(c, FontSecondary);
        canvas_draw_str_aligned(c, 125, 9, AlignRight, AlignBottom, right);
    }
    canvas_set_color(c, ColorBlack);
}

// word-wrap into a column, returns next y
static int wrap(Canvas* c, int x, int y, int w, const char* s) {
    char line[40];
    while(*s) {
        int n = 0, cut = 0;
        while(s[n]) {
            memcpy(line, s, n + 1);
            line[n + 1] = 0;
            if(canvas_string_width(c, line) > w) break;
            if(s[n] == ' ') cut = n;
            n++;
        }
        if(s[n] && cut) n = cut;
        memcpy(line, s, n);
        line[n] = 0;
        canvas_draw_str(c, x, y, line);
        s += n;
        while(*s == ' ') s++;
        y += 9;
    }
    return y;
}

// ---------- screens ----------
static void draw_title(Canvas* c, Game* g) {
    for(int i = 0; i < 6; i++) { // a marching line of ants, one red intruder
        int x = ((int)(g->ticks * 2) + i * 24) % 150 - 12;
        blit(c, i == 2 ? ANT_R : ANT_B, 7, x, 59, 0);
    }
    canvas_set_font(c, FontPrimary);
    canvas_draw_str_aligned(c, 64, 10, AlignCenter, AlignBottom, "Anthill");
    const char* items[4];
    int n = title_items(g, items);
    list(c, 24, 15, 80, items, n, g->cursor);
}

static void draw_pick(Canvas* c, Game* g) {
    title_bar(c, "Where to dig?", NULL);
    int first = g->cursor < 2 ? 0 : g->cursor > NSCEN - 3 ? NSCEN - 4 : g->cursor - 1;
    const char* items[4];
    char lab[4][16];
    for(int i = 0; i < 4; i++) {
        snprintf(lab[i], sizeof lab[i], "%d %s", first + i + 1, SCEN[first + i].name);
        items[i] = lab[i];
    }
    list(c, 0, 13, 52, items, 4, g->cursor - first);
    canvas_draw_line(c, 55, 14, 55, 51);
    canvas_set_font(c, FontSecondary);
    wrap(c, 59, 21, 68, SCEN[g->cursor].blurb);
    canvas_draw_line(c, 0, 53, 127, 53);
    canvas_draw_str_aligned(c, 64, 62, AlignCenter, AlignBottom, "Goal: kill the red queen");
}

static void draw_menu(Canvas* c, Game* g) {
    panel(c, 30, 1, 68, 62);
    const char* items[MENU_N];
    menu_items(g, items);
    list(c, 32, 2, 64, items, MENU_N, g->cursor);
}

static void draw_antmenu(Canvas* c, Game* g) {
    panel(c, 22, 9, 84, 46);
    canvas_set_font(c, FontPrimary);
    canvas_draw_str_aligned(c, 64, 19, AlignCenter, AlignBottom, "Call your army");
    static const char* const items[] = {"Recruit 5 ants", "Recruit 10 ants", "Release all"};
    list(c, 24, 22, 80, items, 3, g->cursor);
}

static void draw_map(Canvas* c, Game* g) {
    int loc = g->sub;
    for(int y = 0; y < GH; y++)
        for(int x = 0; x < GW; x++) {
            int px = x * 2, py = FY + y * 2;
            if(loc == LocSurf) {
                uint8_t s = g->surf[y][x];
                if(s & S_ROCK) canvas_draw_dot(c, px + (y & 1), py); // rocks: grey
                else if(s & S_FOOD) canvas_draw_dot(c, px, py), canvas_draw_dot(c, px + 1, py + 1);
            } else {
                uint8_t v = g->nest[loc - 1][y][x];
                if(v == N_ROCK) canvas_draw_box(c, px, py, 2, 2);
                else if(v == N_DIRT) canvas_draw_dot(c, px + (y & 1), py); // soil grey, tunnels clear
            }
        }
    if(loc == LocSurf)
        for(int t = 0; t < 2; t++)
            for(int h = 0; h < g->col[t].holes; h++) {
            int hx = g->col[t].hole_x[h] * 2 + 1, hy = FY + g->col[t].hole_y[h] * 2 + 1;
            canvas_set_color(c, ColorWhite);
            canvas_draw_disc(c, hx, hy, 3);
            canvas_set_color(c, ColorBlack);
            canvas_draw_circle(c, hx, hy, 3);
            if(t == TeamB) canvas_draw_disc(c, hx, hy, 1);
        }
    for(int i = 0; i < MAX_ANTS; i++) {
        Ant* a = &g->ants[i];
        if(!a->alive || a->loc != loc || i == g->me) continue;
        int px = a->x * 2, py = FY + a->y * 2;
        if(a->team == TeamB) canvas_draw_box(c, px, py, 2, 2);
        else if((g->ticks >> 1) & 1) canvas_draw_dot(c, px, py);
    }
    canvas_set_color(c, ColorBlack);
    Ant* me = &g->ants[g->me];
    if(me->loc == loc) {
        int px = me->x * 2 + 1, py = FY + me->y * 2 + 1;
        canvas_set_color(c, ColorWhite);
        canvas_draw_disc(c, px, py, 4);
        canvas_set_color(c, ColorBlack);
        draw_brackets(c, px, py, (g->ticks >> 2) & 1 ? 4 : 5);
        canvas_draw_disc(c, px, py, 1);
    }
    canvas_set_color(c, ColorWhite);
    canvas_draw_box(c, 0, 0, 128, 8);
    canvas_set_color(c, ColorBlack);
    canvas_set_font(c, FontSecondary);
    static const char* const names[] = {"< Yard >", "< Our nest >", "< Red nest >"};
    canvas_draw_str_aligned(c, 64, 6, AlignCenter, AlignBottom, names[loc]);
    canvas_draw_line(c, 0, 7, 127, 7);
}

static void bar_row(Canvas* c, int y, const char* label, int pct, bool sel) {
    canvas_set_font(c, FontSecondary);
    if(sel) {
        canvas_draw_rbox(c, 0, y - 1, 42, 10, 2);
        canvas_set_color(c, ColorWhite);
    }
    canvas_draw_str(c, 3, y + 7, label);
    canvas_set_color(c, ColorBlack);
    canvas_draw_rframe(c, 45, y, 62, 8, 1);
    canvas_draw_box(c, 46, y + 1, pct * 60 / 100, 6);
    char b[6];
    snprintf(b, sizeof b, "%d%%", pct);
    canvas_draw_str_aligned(c, 127, y + 7, AlignRight, AlignBottom, b);
}

static void draw_colony(Canvas* c, Game* g) {
    Colony* col = &g->col[TeamB];
    bool caste = g->sub;
    title_bar(c, caste ? "Castes" : "Jobs", caste ? "OK: jobs" : "OK: castes");
    static const char* const jl[] = {"Forage", "Dig", "Nurse"};
    static const char* const cl[] = {"Worker", "Soldier", "Breeder"};
    for(int i = 0; i < 3; i++)
        bar_row(c, 15 + i * 12, caste ? cl[i] : jl[i], caste ? col->caste[i] : col->beh[i], g->cursor == i);
    canvas_set_font(c, FontSecondary);
    static const char* const tips[2][3] = {
        {"Bring food home", "Make room for more ants", "Feed queen, raise eggs"},
        {"Forage, dig and nurse", "Fight red ants", "Fly off to start nests"}};
    canvas_draw_line(c, 0, 52, 127, 52);
    canvas_draw_str_aligned(c, 64, 62, AlignCenter, AlignBottom, tips[caste][g->cursor]);
}

static void draw_status(Canvas* c, Game* g) {
    char right[16];
    snprintf(right, sizeof right, "%lu min", (unsigned long)(g->ticks * TICK_MS / 60000));
    title_bar(c, "Status", right);
    canvas_set_font(c, FontSecondary);
    canvas_draw_str_aligned(c, 72, 19, AlignCenter, AlignBottom, "Black");
    canvas_draw_str_aligned(c, 108, 19, AlignCenter, AlignBottom, "Red");
    static const char* const rows[] = {"Ants", "Eggs", "Food", "Queen"};
    for(int r = 0; r < 4; r++) canvas_draw_str(c, 2, 28 + r * 9, rows[r]);
    for(int t = 0; t < 2; t++) {
        Colony* col = &g->col[t];
        char b[8];
        int v[] = {col->pop, col->eggs, col->food};
        for(int r = 0; r < 4; r++) {
            if(r == 3) snprintf(b, sizeof b, "%s", col->queen != 0xFF ? "alive" : "dead");
            else snprintf(b, sizeof b, "%d", v[r]);
            canvas_draw_str_aligned(c, t ? 108 : 72, 28 + r * 9, AlignCenter, AlignBottom, b);
        }
    }
    canvas_draw_str_aligned(c, 64, 63, AlignCenter, AlignBottom, game_advice(g));
}

static void draw_help(Canvas* c, Game* g) {
    static const char* const pages[4] = {
        "You are the ant inside the blinking corners. Black ants are your colony, hollow ants are the red enemy.",
        "Find crumbs in the yard. OK grabs one. Carry it into our nest hole, the filled ring. Food lets the queen lay eggs.",
        "Walk into a red ant to bite it. Hold OK to call 5 or 10 ants to follow you into a fight.",
        "Back opens the menu: map, jobs and castes, status, save. Kill the red queen in her nest to win.",
    };
    char t[8];
    snprintf(t, sizeof t, "%d/4", g->sub + 1);
    title_bar(c, "How to play", t);
    canvas_set_font(c, FontSecondary);
    wrap(c, 2, 21, 124, pages[g->sub]);
    if(g->sub == 0) { // legend
        blit(c, ANT_B, 7, 40, 56, 0);
        blit(c, ANT_R, 7, 64, 56, 0);
        blit(c, ANT_B, 7, 88, 56, 0);
        draw_brackets(c, 88, 56, 7);
    }
}

static void draw_end(Canvas* c, Game* g) {
    bool won = g->won == 1;
    title_bar(c, won ? "Victory!" : "Colony lost", SCEN[g->scenario].name);
    canvas_set_font(c, FontSecondary);
    static const char* const why[] = {"The red colony is gone.", "Our queen is dead.", "You ran out of lives."};
    canvas_draw_str(c, 2, 22, why[g->why]);
    char b[40];
    snprintf(b, sizeof b, "Time: %lu min", (unsigned long)(g->ticks * TICK_MS / 60000));
    canvas_draw_str(c, 2, 32, b);
    snprintf(b, sizeof b, "Born %u   Red ants killed %u", g->col[TeamB].born, g->col[TeamB].kills);
    canvas_draw_str(c, 2, 41, b);
    canvas_draw_str_aligned(c, 64, 61, AlignCenter, AlignBottom, "OK: back to title");
}

void game_draw(Game* g, Canvas* c) {
    canvas_clear(c);
    canvas_set_color(c, ColorBlack);
    switch(g->screen) {
    case ScrTitle: draw_title(c, g); return;
    case ScrPick: draw_pick(c, g); return;
    case ScrMap: draw_map(c, g); return;
    case ScrColony: draw_colony(c, g); return;
    case ScrStatus: draw_status(c, g); return;
    case ScrHelp: draw_help(c, g); return;
    case ScrEnd: draw_end(c, g); return;
    default: break;
    }
    draw_world(c, g);
    draw_hud(c, g);
    if(g->screen == ScrPlay) {
        draw_hint(c, g);
        draw_toast(c, g);
    }
    if(g->screen == ScrMenu) draw_menu(c, g);
    if(g->screen == ScrAntMenu) draw_antmenu(c, g);
}
