// Flipper glue: viewport, 10 Hz tick, input forwarding, save file.
#include <furi.h>
#include <furi_hal.h>
#include <gui/gui.h>
#include <input/input.h>
#include <notification/notification_messages.h>
#include <storage/storage.h>
#include "game.h"

#define SAVE_DIR  EXT_PATH("apps_data/anthill")
#define SAVE_PATH SAVE_DIR "/colony.sav"

typedef struct {
    bool tick;
    InputEvent in;
} Ev;

typedef struct {
    Game* g;
    FuriMutex* mx;
    FuriMessageQueue* q;
} App;

static void draw_cb(Canvas* c, void* ctx) {
    App* a = ctx;
    furi_mutex_acquire(a->mx, FuriWaitForever);
    game_draw(a->g, c);
    furi_mutex_release(a->mx);
}

static void input_cb(InputEvent* in, void* ctx) {
    App* a = ctx;
    Ev e = {.tick = false, .in = *in};
    furi_message_queue_put(a->q, &e, 0);
}

static void timer_cb(void* ctx) {
    App* a = ctx;
    Ev e = {.tick = true};
    furi_message_queue_put(a->q, &e, 0);
}

static bool save_io(Game* g, bool write) {
    Storage* st = furi_record_open(RECORD_STORAGE);
    storage_simply_mkdir(st, SAVE_DIR);
    File* f = storage_file_alloc(st);
    bool ok = false;
    if(storage_file_open(f, SAVE_PATH, write ? FSAM_WRITE : FSAM_READ, write ? FSOM_CREATE_ALWAYS : FSOM_OPEN_EXISTING)) {
        size_t n = write ? storage_file_write(f, g, sizeof(Game)) : storage_file_read(f, g, sizeof(Game));
        ok = n == sizeof(Game);
    }
    storage_file_close(f);
    storage_file_free(f);
    furi_record_close(RECORD_STORAGE);
    return ok;
}

static void play_sfx(NotificationApp* n, uint8_t sfx) {
    static const NotificationSequence* seq[] = {
        [SfxNone] = NULL,
        [SfxBump] = &sequence_single_vibro,
        [SfxHurt] = &sequence_double_vibro,
        [SfxGood] = &sequence_success,
        [SfxBad] = &sequence_error,
    };
    if(sfx < COUNT_OF(seq) && seq[sfx]) notification_message(n, seq[sfx]);
}

int32_t anthill_main(void* p) {
    UNUSED(p);
    App a;
    a.g = malloc(sizeof(Game));
    a.mx = furi_mutex_alloc(FuriMutexTypeNormal);
    a.q = furi_message_queue_alloc(16, sizeof(Ev));

    game_boot(a.g, furi_hal_random_get());
    {
        // Peek for an unfinished save so the title can offer Continue.
        Game* tmp = malloc(sizeof(Game));
        a.g->has_save = save_io(tmp, false) && tmp->magic == GAME_MAGIC && !tmp->won;
        free(tmp);
    }

    ViewPort* vp = view_port_alloc();
    view_port_draw_callback_set(vp, draw_cb, &a);
    view_port_input_callback_set(vp, input_cb, &a);
    Gui* gui = furi_record_open(RECORD_GUI);
    gui_add_view_port(gui, vp, GuiLayerFullscreen);
    NotificationApp* notif = furi_record_open(RECORD_NOTIFICATION);
    FuriTimer* t = furi_timer_alloc(timer_cb, FuriTimerTypePeriodic, &a);
    furi_timer_start(t, furi_ms_to_ticks(TICK_MS));

    Ev e;
    bool run = true;
    while(run) {
        if(furi_message_queue_get(a.q, &e, FuriWaitForever) != FuriStatusOk) continue;
        furi_mutex_acquire(a.mx, FuriWaitForever);
        if(e.tick)
            game_tick(a.g);
        else
            game_input(a.g, e.in.key, e.in.type);

        if(a.g->req == ReqLoad) {
            uint32_t seed = a.g->rng;
            if(!save_io(a.g, false) || a.g->magic != GAME_MAGIC) {
                game_boot(a.g, seed);
            }
            a.g->req = ReqNone;
            a.g->screen = ScrPlay;
        } else if(a.g->req == ReqSave || a.g->req == ReqSaveQuit) {
            bool quit = a.g->req == ReqSaveQuit;
            a.g->req = ReqNone;
            save_io(a.g, true);
            if(quit) run = false;
        } else if(a.g->req == ReqQuit) {
            run = false;
        }
        uint8_t sfx = a.g->sfx;
        a.g->sfx = SfxNone;
        furi_mutex_release(a.mx);
        play_sfx(notif, sfx);
        view_port_update(vp);
    }

    furi_timer_stop(t);
    furi_timer_free(t);
    gui_remove_view_port(gui, vp);
    view_port_free(vp);
    furi_record_close(RECORD_GUI);
    furi_record_close(RECORD_NOTIFICATION);
    furi_message_queue_free(a.q);
    furi_mutex_free(a.mx);
    free(a.g);
    return 0;
}
