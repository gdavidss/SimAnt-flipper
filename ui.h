// Shared between game.c (logic) and draw.c (render).
#pragma once
#include "game.h"

#define MENU_N 6
#define NSCEN  8

typedef struct {
    const char* name;
    const char* blurb;
    uint8_t hazards;
} Scenario;
extern const Scenario SCEN[NSCEN];

const char* game_hint(Game* g);
const char* game_advice(Game* g);
int title_items(Game* g, const char** out);
void menu_items(Game* g, const char** out);
