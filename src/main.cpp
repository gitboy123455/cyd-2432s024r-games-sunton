#include "config.h"
#include <SPI.h>
#include <SD.h>
#include <XPT2046_Touchscreen.h>
#include <Preferences.h>

TFT_eSPI tft = TFT_eSPI();
static SPIClass touch_spi(VSPI);
static XPT2046_Touchscreen ts(XPT2046_CS, XPT2046_IRQ);
static Preferences prefs;

static lv_disp_draw_buf_t draw_buf;
static lv_color_t buf1[SCREEN_WIDTH * 15];
static lv_disp_drv_t disp_drv;
static lv_indev_drv_t indev_drv;
static hw_timer_t* tick_timer = nullptr;
static lv_timer_t* active_game_timer = nullptr;

SystemState sys_state = { false, true, true, true };

void hw_apply_backlight() {
    pinMode(TFT_BL_PIN, OUTPUT);
    // Light Mode ALWAYS pushes full 3.3V HIGH; Dark Mode obeys user toggle
    if (sys_state.light_mode || sys_state.dark_bckl_on) {
        digitalWrite(TFT_BL_PIN, HIGH);
    } else {
        digitalWrite(TFT_BL_PIN, LOW);
    }
}

void hw_play_tone(uint16_t freq, uint16_t ms) {
    if (!sys_state.sound_enabled) return;
    uint8_t pin = sys_state.use_speaker ? SPEAKER_PIN : BUZZER_PIN;
    tone(pin, freq, ms);
}

void hw_register_game_timer(lv_timer_t* timer) {
    hw_stop_game_timer();
    active_game_timer = timer;
}

void hw_stop_game_timer() {
    if (active_game_timer) {
        lv_timer_del(active_game_timer);
        active_game_timer = nullptr;
    }
}

static void IRAM_ATTR on_lvgl_tick() {
    lv_tick_inc(LV_TICK_PERIOD_MS);
}

static void disp_flush(lv_disp_drv_t* drv, const lv_area_t* area, lv_color_t* color_p) {
    uint32_t w = area->x2 - area->x1 + 1;
    uint32_t h = area->y2 - area->y1 + 1;
    tft.startWrite();
    tft.setAddrWindow(area->x1, area->y1, w, h);
    tft.pushColors((uint16_t*)color_p, w * h, true);
    tft.endWrite();
    lv_disp_flush_ready(drv);
}

static void touch_read(lv_indev_drv_t*, lv_indev_data_t* data) {
    if (ts.touched()) {
        TS_Point p = ts.getPoint();
        data->state = LV_INDEV_STATE_PR;
        data->point.x = constrain(map(p.x, TOUCH_CAL_X_MIN, TOUCH_CAL_X_MAX, 0, SCREEN_WIDTH - 1), 0, SCREEN_WIDTH - 1);
        data->point.y = constrain(map(p.y, TOUCH_CAL_Y_MIN, TOUCH_CAL_Y_MAX, 0, SCREEN_HEIGHT - 1), 0, SCREEN_HEIGHT - 1);
    } else {
        data->state = LV_INDEV_STATE_REL;
    }
}

static void load_and_delete_old(lv_obj_t* new_scr) {
    lv_obj_t* old_scr = lv_scr_act();
    lv_scr_load(new_scr);
    if (old_scr && old_scr != new_scr) {
        lv_obj_del(old_scr);
    }
}

static lv_obj_t* make_bw_btn(lv_obj_t* parent, const char* txt, int x, int y, int w, int h) {
    lv_obj_t* btn = lv_btn_create(parent);
    lv_obj_remove_style_all(btn);
    lv_obj_set_pos(btn, x, y);
    lv_obj_set_size(btn, w, h);
    lv_obj_set_style_bg_color(btn, bw_bg(), 0);
    lv_obj_set_style_bg_color(btn, bw_pr(), LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(btn, bw_fg(), 0);
    lv_obj_set_style_border_width(btn, 2, 0);
    lv_obj_set_style_radius(btn, 4, 0);

    lv_obj_t* lbl = lv_label_create(btn);
    lv_label_set_text(lbl, txt);
    lv_obj_set_style_text_color(lbl, bw_fg(), 0);
    lv_obj_set_style_text_font(lbl, &lv_font_montserrat_14, 0);
    lv_obj_center(lbl);
    return btn;
}

lv_obj_t* ui_create_game_header(const char* title_txt) {
    hw_stop_game_timer();
    lv_obj_t* scr = lv_obj_create(NULL);
    lv_obj_remove_style_all(scr);
    lv_obj_set_style_bg_color(scr, bw_bg(), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);

    lv_obj_t* exit_btn = make_bw_btn(scr, "< EXIT", 4, 4, 58, 26);
    lv_obj_add_event_cb(exit_btn, [](lv_event_t*) {
        hw_stop_game_timer();
        hw_play_tone(500, 20);
        ui_load_menu();
    }, LV_EVENT_CLICKED, NULL);

    lv_obj_t* title = lv_label_create(scr);
    lv_label_set_text(title, title_txt);
    lv_obj_set_style_text_color(title, bw_fg(), 0);
    lv_obj_set_style_text_font(title, &lv_font_montserrat_16, 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 16, 7);

    return scr;
}

static lv_obj_t* make_bw_screen(const char* title_text, bool show_back) {
    hw_stop_game_timer();
    lv_obj_t* scr = lv_obj_create(NULL);
    lv_obj_remove_style_all(scr);
    lv_obj_set_style_bg_color(scr, bw_bg(), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);

    lv_obj_t* hdr = lv_obj_create(scr);
    lv_obj_remove_style_all(hdr);
    lv_obj_set_size(hdr, 320, 32);
    lv_obj_set_style_border_color(hdr, bw_fg(), 0);
    lv_obj_set_style_border_width(hdr, 2, 0);
    lv_obj_set_style_border_side(hdr, LV_BORDER_SIDE_BOTTOM, 0);

    if (show_back) {
        lv_obj_t* back = make_bw_btn(hdr, "< BACK", 4, 3, 64, 24);
        lv_obj_add_event_cb(back, [](lv_event_t*) {
            hw_play_tone(500, 20);
            ui_load_menu();
        }, LV_EVENT_CLICKED, NULL);
    }

    lv_obj_t* title = lv_label_create(hdr);
    lv_label_set_text(title, title_text);
    lv_obj_set_style_text_color(title, bw_fg(), 0);
    lv_obj_set_style_text_font(title, &lv_font_montserrat_16, 0);
    lv_obj_align(title, show_back ? LV_ALIGN_RIGHT_MID : LV_ALIGN_CENTER, show_back ? -10 : 0, 0);

    return scr;
}

// ── MAIN MENU ──
void ui_load_menu() {
    lv_obj_t* scr = make_bw_screen("CYD ARCADE // B&W EDITION", false);

    const char* menu_labels[6] = {
        "CHESS", "PONG",
        "TIC-TAC-TOE", "SNAKE",
        "SD LUA GAMES", "SETTINGS"
    };

    for (int i = 0; i < 6; i++) {
        int col = i % 2;
        int row = i / 2;
        lv_obj_t* btn = make_bw_btn(scr, menu_labels[i], 14 + col * 150, 44 + row * 62, 142, 52);
        lv_obj_add_event_cb(btn, [](lv_event_t* e) {
            int id = (int)(intptr_t)lv_event_get_user_data(e);
            hw_play_tone(750, 25);
            if (id == 0) start_chess();
            else if (id == 1) start_pong();
            else if (id == 2) start_tictactoe();
            else if (id == 3) start_snake();
            else if (id == 4) ui_load_sd_browser();
            else ui_load_settings();
        }, LV_EVENT_CLICKED, (void*)(intptr_t)i);
    }
    load_and_delete_old(scr);
}

// ── INTERACTIVE SETTINGS ──
void ui_load_settings() {
    lv_obj_t* scr = make_bw_screen("SETTINGS", true);

    lv_obj_t* btn_theme = make_bw_btn(
        scr,
        sys_state.light_mode ? "THEME: PURE WHITE (3.3V MAX)" : "THEME: PURE BLACK",
        16, 44, 288, 38
    );
    lv_obj_add_event_cb(btn_theme, [](lv_event_t*) {
        sys_state.light_mode = !sys_state.light_mode;
        prefs.putBool("light", sys_state.light_mode);
        hw_apply_backlight();
        hw_play_tone(800, 25);
        ui_load_settings();
    }, LV_EVENT_CLICKED, NULL);

    lv_obj_t* btn_snd = make_bw_btn(
        scr,
        sys_state.sound_enabled ? "SOUND: ON" : "SOUND: OFF",
        16, 90, 140, 38
    );
    lv_obj_add_event_cb(btn_snd, [](lv_event_t*) {
        sys_state.sound_enabled = !sys_state.sound_enabled;
        prefs.putBool("snd", sys_state.sound_enabled);
        hw_play_tone(600, 30);
        ui_load_settings();
    }, LV_EVENT_CLICKED, NULL);

    lv_obj_t* btn_out = make_bw_btn(
        scr,
        sys_state.use_speaker ? "OUT: SPEAKER (26)" : "OUT: BUZZER (22)",
        164, 90, 140, 38
    );
    lv_obj_add_event_cb(btn_out, [](lv_event_t*) {
        sys_state.use_speaker = !sys_state.use_speaker;
        prefs.putBool("spk", sys_state.use_speaker);
        hw_play_tone(900, 40);
        ui_load_settings();
    }, LV_EVENT_CLICKED, NULL);

    lv_obj_t* btn_test = make_bw_btn(scr, "TEST AUDIO TONE", 16, 136, 288, 38);
    lv_obj_add_event_cb(btn_test, [](lv_event_t*) {
        hw_play_tone(523, 80); delay(90);
        hw_play_tone(659, 80); delay(90);
        hw_play_tone(784, 120);
    }, LV_EVENT_CLICKED, NULL);

    lv_obj_t* btn_bckl = make_bw_btn(
        scr,
        sys_state.dark_bckl_on ? "DARK BCKL: ON (3.3V)" : "DARK BCKL: OFF (0V)",
        16, 182, 288, 38
    );
    lv_obj_add_event_cb(btn_bckl, [](lv_event_t*) {
        sys_state.dark_bckl_on = !sys_state.dark_bckl_on;
        prefs.putBool("dbkl", sys_state.dark_bckl_on);
        hw_apply_backlight();
        ui_load_settings();
    }, LV_EVENT_CLICKED, NULL);

    load_and_delete_old(scr);
}

// ── SD CARD LUA BROWSER ──
static char lua_paths[5][64];

void ui_load_sd_browser() {
    lv_obj_t* scr = make_bw_screen("SD CARD (/games/*.lua)", true);

    if (!SD.begin(SD_CS_PIN)) {
        lv_obj_t* err = lv_label_create(scr);
        lv_label_set_text(err, "NO SD CARD DETECTED (CS 5)\nInsert FAT32 SD with /games/*.lua");
        lv_obj_set_style_text_color(err, bw_fg(), 0);
        lv_obj_center(err);
        load_and_delete_old(scr);
        return;
    }

    File dir = SD.open("/games");
    int count = 0;
    if (dir && dir.isDirectory()) {
        while (count < 5) {
            File entry = dir.openNextFile();
            if (!entry) break;
            String name = entry.name();
            if (!entry.isDirectory() && name.endsWith(".lua")) {
                if (name.startsWith("/")) {
                    snprintf(lua_paths[count], sizeof(lua_paths[count]), "%s", name.c_str());
                } else {
                    snprintf(lua_paths[count], sizeof(lua_paths[count]), "/games/%s", name.c_str());
                }
                lv_obj_t* b = make_bw_btn(scr, name.c_str(), 16, 42 + count * 38, 288, 32);
                lv_obj_add_event_cb(b, [](lv_event_t* e) {
                    int idx = (int)(intptr_t)lv_event_get_user_data(e);
                    lua_run_script(lua_paths[idx]);
                }, LV_EVENT_CLICKED, (void*)(intptr_t)count);
                count++;
            }
            entry.close();
        }
    }

    if (count == 0) {
        lv_obj_t* empty = lv_label_create(scr);
        lv_label_set_text(empty, "No .lua scripts found in /games/");
        lv_obj_set_style_text_color(empty, bw_fg(), 0);
        lv_obj_center(empty);
    }
    load_and_delete_old(scr);
}

void setup() {
    pinMode(BOOT_BTN_PIN, INPUT_PULLUP);
    prefs.begin("cyd_bw", false);
    sys_state.light_mode    = prefs.getBool("light", false);
    sys_state.dark_bckl_on  = prefs.getBool("dbkl", true);
    sys_state.sound_enabled = prefs.getBool("snd", true);
    sys_state.use_speaker   = prefs.getBool("spk", true);

    hw_apply_backlight();

    tft.init();
    tft.setRotation(1);
    tft.invertDisplay(false);
    tft.fillScreen(TFT_BLACK);

    touch_spi.begin(XPT2046_CLK, XPT2046_MISO, XPT2046_MOSI, XPT2046_CS);
    ts.begin(touch_spi);
    ts.setRotation(1);

    lv_init();
    lv_disp_draw_buf_init(&draw_buf, buf1, NULL, SCREEN_WIDTH * 15);
    lv_disp_drv_init(&disp_drv);
    disp_drv.hor_res  = SCREEN_WIDTH;
    disp_drv.ver_res  = SCREEN_HEIGHT;
    disp_drv.flush_cb = disp_flush;
    disp_drv.draw_buf = &draw_buf;
    lv_disp_drv_register(&disp_drv);

    lv_indev_drv_init(&indev_drv);
    indev_drv.type    = LV_INDEV_TYPE_POINTER;
    indev_drv.read_cb = touch_read;
    lv_indev_drv_register(&indev_drv);

    tick_timer = timerBegin(0, 80, true);
    timerAttachInterrupt(tick_timer, &on_lvgl_tick, true);
    timerAlarmWrite(tick_timer, LV_TICK_PERIOD_MS * 1000, true);
    timerAlarmEnable(tick_timer);

    ui_load_menu();
}

void loop() {
    lv_timer_handler();
    delay(5);
}
