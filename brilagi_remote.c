#include <furi.h>
#include <furi_hal_bt.h>
#include <furi_hal_random.h>
#include <furi_hal_rtc.h>
#include <gui/gui.h>
#include <gui/elements.h>
#include <input/input.h>

#include "protocol.h"
#include "my_remote.h"

#define SEND_MS 350 /* how long one packet is repeated */
#define LEVEL_STEP 100

typedef enum {
    ProtocolBoth,
    ProtocolLampSmart,
    ProtocolZhiMei,
    ProtocolCount,
} Protocol;

typedef enum {
    RowHour,
    RowMinute,
    RowAction,
    RowArmed,
    //RowProtocol,
    RowCount,
} Row;

typedef struct {
    FuriMessageQueue* queue;
    FuriMutex* mutex; /* draw runs in another thread, so shared data is locked */
    ViewPort* view_port;

    bool timer_page;
    Row row;
    uint8_t hour, minute;
    bool timer_turns_on;
    bool armed;
    Protocol protocol;
    const char* status;

    uint8_t counter;
    uint16_t brightness; /* only Zhi Mei needs these two */
    uint16_t colour;
    uint8_t address[EXTRA_BEACON_MAC_ADDR_SIZE];
} App;

/* ---------- Sending ---------- */

static bool send_packet(App* app, const uint8_t packet[ADV_LEN]) {
    GapExtraBeaconConfig config = {
        .min_adv_interval_ms = 20,
        .max_adv_interval_ms = 30,
        .adv_channel_map = GapAdvChannelMapAll,
        .adv_power_level = GapAdvPowerLevel_6dBm,
        .address_type = GapAddressTypeRandom,
    };
    memcpy(config.address, app->address, sizeof(config.address));

    if(furi_hal_bt_extra_beacon_is_active()) furi_hal_bt_extra_beacon_stop();
    if(!furi_hal_bt_extra_beacon_set_config(&config)) return false;
    if(!furi_hal_bt_extra_beacon_set_data(packet, ADV_LEN)) return false;
    if(!furi_hal_bt_extra_beacon_start()) return false;
    furi_delay_ms(SEND_MS);
    return furi_hal_bt_extra_beacon_stop();
}

static uint16_t step_level(uint16_t level, bool up) {
    if(up) return level + LEVEL_STEP > 1000 ? 1000 : level + LEVEL_STEP;
    return level <= 2 * LEVEL_STEP ? LEVEL_STEP : level - LEVEL_STEP;
}

static void set_status(App* app, const char* text) {
    furi_mutex_acquire(app->mutex, FuriWaitForever);
    app->status = text;
    furi_mutex_release(app->mutex);
    view_port_update(app->view_port);
}

static void send_action(App* app, LampAction action) {
    static const char* const names[] = {"ON", "OFF", "Brighter", "Dimmer", "Warmer", "Colder"};
    set_status(app, "Sending...");

    app->counter++; /* a new number, so the lamp sees a new press */
    uint16_t level = 0;
    if(action == LampBrighter || action == LampDimmer) {
        level = app->brightness = step_level(app->brightness, action == LampBrighter);
    } else if(action == LampWarmer || action == LampColder) {
        level = app->colour = step_level(app->colour, action == LampColder);
    }

    uint8_t packet[ADV_LEN];
    bool ok = true;
    if(app->protocol != ProtocolZhiMei) {
        uint16_t seed = furi_hal_random_get() % 0xFFF5;
        lampsmart_build(packet, MY_REMOTE_ID, app->counter, seed, action);
        ok = send_packet(app, packet);
    }
    if(ok && app->protocol != ProtocolLampSmart) {
        uint8_t seed = furi_hal_random_get() % 0xF5;
        zhimei_build(packet, MY_REMOTE_ID, app->counter, seed, action, level);
        ok = send_packet(app, packet);
    }
    set_status(app, ok ? names[action] : "Bluetooth error");
}

/* ---------- Screen ---------- */

static void draw_row(Canvas* canvas, int y, bool selected, const char* label, const char* value) {
    if(selected) canvas_draw_str(canvas, 0, y, ">");
    canvas_draw_str(canvas, 8, y, label);
    canvas_draw_str_aligned(canvas, 126, y, AlignRight, AlignBottom, value);
}

static void draw_callback(Canvas* canvas, void* context) {
    App* app = context;
    //static const char* const protocols[] = {"Both", "LampSmart", "Zhi Mei"};
    char text[24];

    furi_mutex_acquire(app->mutex, FuriWaitForever);
    canvas_clear(canvas);

    DateTime now;
    furi_hal_rtc_get_datetime(&now);
    snprintf(text, sizeof(text), "%02u:%02u", now.hour, now.minute);
    canvas_set_font(canvas, FontPrimary);
    canvas_draw_str(canvas, 0, 9, app->timer_page ? "Timer" : "Brilagi Remote");
    canvas_draw_str_aligned(canvas, 126, 9, AlignRight, AlignBottom, text);
    canvas_set_font(canvas, FontSecondary);

    if(app->timer_page) {
        snprintf(text, sizeof(text), "%02u", app->hour);
        draw_row(canvas, 21, app->row == RowHour, "Hour", text);
        snprintf(text, sizeof(text), "%02u", app->minute);
        draw_row(canvas, 31, app->row == RowMinute, "Minute", text);
        draw_row(canvas, 41, app->row == RowAction, "Lamp", app->timer_turns_on ? "ON" : "OFF");
        draw_row(canvas, 51, app->row == RowArmed, "Timer", app->armed ? "Armed" : "Not set");
        //draw_row(canvas, 61, app->row == RowProtocol, "Protocol", protocols[app->protocol]);
        elements_button_center(canvas, "Test signal");

        
    } else {
        canvas_draw_str(canvas, 0, 21, "Up/Down: brightness");
        canvas_draw_str(canvas, 0, 31, "Left/Right: warm/cold");
        canvas_draw_str(canvas, 0, 41, "OK: on   Hold OK: off");
        canvas_draw_str(canvas, 0, 51, "Back: timer  Hold: exit");
        if(app->armed) {
            snprintf(
                text,
                sizeof(text),
                "%s %02u:%02u",
                app->timer_turns_on ? "ON" : "OFF",
                app->hour,
                app->minute);
            canvas_draw_str_aligned(canvas, 126, 63, AlignRight, AlignBottom, text);
        }
        canvas_draw_str(canvas, 0, 63, app->status);
    }
    furi_mutex_release(app->mutex);
}

/* ---------- Buttons ---------- */

static void input_callback(InputEvent* event, void* context) {
    App* app = context;
    if(event->type == InputTypePress || event->type == InputTypeRelease) return;
    /* Only queue it here. Timeout 0: extra presses are dropped while sending. */
    furi_message_queue_put(app->queue, event, 0);
}

static void change_row(App* app, int dir) {
    switch(app->row) {
    case RowHour:
        app->hour = (app->hour + 24 + dir) % 24;
        break;
    case RowMinute:
        app->minute = (app->minute + 60 + dir) % 60;
        break;
    case RowAction:
        app->timer_turns_on = !app->timer_turns_on;
        break;
    case RowArmed:
        app->armed = !app->armed;
        break;
    //case RowProtocol:
    //    app->protocol = (app->protocol + ProtocolCount + dir) % ProtocolCount;
    //    break;
    default:
        break;
    }
}

static void handle_timer_page(App* app, const InputEvent* event) {
    if(event->type != InputTypeShort && event->type != InputTypeRepeat) return;
    furi_mutex_acquire(app->mutex, FuriWaitForever);
    if(event->key == InputKeyUp) app->row = (app->row + RowCount - 1) % RowCount;
    if(event->key == InputKeyDown) app->row = (app->row + 1) % RowCount;
    if(event->key == InputKeyLeft) change_row(app, -1);
    if(event->key == InputKeyRight) change_row(app, +1);
    //if(event->key == InputKeyOk && event->type == InputTypeShort) app->armed = !app->armed;
    furi_mutex_release(app->mutex);
    if(event->key == InputKeyOk && event->type == InputTypeShort){
        if (app->timer_turns_on == true){
            send_action(app, LampOn);
            return;
        }
        else if (app->timer_turns_on == false){
            send_action(app, LampOff);
            return;
        }
        

    } 
}

static void handle_remote_page(App* app, const InputEvent* event) {
    if(event->key == InputKeyOk && event->type == InputTypeLong) {
        send_action(app, LampOff);
        return;
    }
    if(event->type != InputTypeShort) return;
    if(event->key == InputKeyOk) send_action(app, LampOn);
    if(event->key == InputKeyUp) send_action(app, LampBrighter);
    if(event->key == InputKeyDown) send_action(app, LampDimmer);
    if(event->key == InputKeyLeft) send_action(app, LampWarmer);
    if(event->key == InputKeyRight) send_action(app, LampColder);
}

/* ---------- Main ---------- */

int32_t brilagi_remote_app(void* p) {
    UNUSED(p);
    App* app = malloc(sizeof(App)); /* Flipper's malloc fills memory with zeros */
    app->queue = furi_message_queue_alloc(8, sizeof(InputEvent));
    app->mutex = furi_mutex_alloc(FuriMutexTypeNormal);
    app->hour = 7;
    app->timer_turns_on = true;
    app->status = "Ready";
    app-> protocol = ProtocolLampSmart;
    app->counter = furi_hal_random_get() & 0xFF;
    app->brightness = 500;
    app->colour = 500;
    furi_hal_random_fill_buf(app->address, sizeof(app->address));
    app->address[5] |= 0xC0; /* marks a "random static" Bluetooth address */

    /* Remember another app's beacon so it can be restored on exit */
    uint8_t old_data[EXTRA_BEACON_MAX_DATA_SIZE];
    GapExtraBeaconConfig old_config;
    const GapExtraBeaconConfig* old = furi_hal_bt_extra_beacon_get_config();
    bool had_config = old != NULL;
    if(had_config) old_config = *old;
    uint8_t old_len = furi_hal_bt_extra_beacon_get_data(old_data);
    bool was_active = furi_hal_bt_extra_beacon_is_active();

    app->view_port = view_port_alloc();
    view_port_draw_callback_set(app->view_port, draw_callback, app);
    view_port_input_callback_set(app->view_port, input_callback, app);
    Gui* gui = furi_record_open(RECORD_GUI);
    gui_add_view_port(gui, app->view_port, GuiLayerFullscreen);

    DateTime now;
    furi_hal_rtc_get_datetime(&now);
    int last_minute = now.hour * 60 + now.minute;

    bool running = true;
    while(running) {
        InputEvent event;
        /* Wait for a button, but wake up twice a second to check the clock */
        if(furi_message_queue_get(app->queue, &event, 500) == FuriStatusOk) {
            if(event.key == InputKeyBack) {
                if(event.type == InputTypeLong) running = false;
                if(event.type == InputTypeShort) {
                    furi_mutex_acquire(app->mutex, FuriWaitForever);
                    app->timer_page = !app->timer_page;
                    furi_mutex_release(app->mutex);
                }
            } else if(app->timer_page) {
                handle_timer_page(app, &event);
            } else {
                handle_remote_page(app, &event);
            }
        }

        /* Fire only when the minute changes, so it happens once */
        furi_hal_rtc_get_datetime(&now);
        int this_minute = now.hour * 60 + now.minute;
        if(this_minute != last_minute) {
            last_minute = this_minute;
            if(app->armed && this_minute == app->hour * 60 + app->minute) {
                furi_mutex_acquire(app->mutex, FuriWaitForever);
                app->armed = false;
                furi_mutex_release(app->mutex);
                send_action(app, app->timer_turns_on ? LampOn : LampOff);
            }
        }
        view_port_update(app->view_port);
    }

    gui_remove_view_port(gui, app->view_port);
    furi_record_close(RECORD_GUI);
    view_port_free(app->view_port);

    if(furi_hal_bt_extra_beacon_is_active()) furi_hal_bt_extra_beacon_stop();
    if(had_config) {
        furi_hal_bt_extra_beacon_set_config(&old_config);
        furi_hal_bt_extra_beacon_set_data(old_data, old_len);
        if(was_active) furi_hal_bt_extra_beacon_start();
    }

    furi_message_queue_free(app->queue);
    furi_mutex_free(app->mutex);
    free(app);
    return 0;
}
