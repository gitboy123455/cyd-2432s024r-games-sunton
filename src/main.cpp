#include "config.h"
#include <SPI.h>
#include <SD.h>
#include <LittleFS.h>
#include <WiFi.h>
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

SystemState sys_state = { false, true, true, true, true };

// SD and touch share the VSPI peripheral on different pins, so only one owns it
bool sd_bus_begin() {
    touch_spi.end();
    SPI.begin(SD_CLK_PIN, SD_MISO_PIN, SD_MOSI_PIN, SD_CS_PIN);
    return SD.begin(SD_CS_PIN);
}

void sd_bus_end() {
    SD.end();
    SPI.end();
    touch_spi.begin(XPT2046_CLK, XPT2046_MISO, XPT2046_MOSI, XPT2046_CS);
}

void hw_apply_backlight() {
    pinMode(TFT_BL_PIN, OUTPUT);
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

static void IRAM_ATTR on_lvgl_tick() { lv_tick_inc(LV_TICK_PERIOD_MS); }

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

void ui_load_screen(lv_obj_t* new_scr) {
    lv_obj_t* old_scr = lv_scr_act();
    lv_scr_load(new_scr);
    if (old_scr && old_scr != new_scr) lv_obj_del_async(old_scr);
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
    lv_obj_set_style_text_font(lbl, &lv_font_montserrat_12, 0);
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

static void (*pending_game_launch)(bool two_player) = nullptr;

void ui_show_mode_select(const char* title_txt, void (*launch_fn)(bool two_player)) {
    pending_game_launch = launch_fn;
    lv_obj_t* scr = ui_create_game_header(title_txt);

    lv_obj_t* btn_1p = make_bw_btn(scr, "1 PLAYER (VS CPU)", 40, 65, 240, 56);
    lv_obj_set_style_text_font(lv_obj_get_child(btn_1p, 0), &lv_font_montserrat_14, 0);
    lv_obj_add_event_cb(btn_1p, [](lv_event_t*) {
        hw_play_tone(800, 25);
        if (pending_game_launch) pending_game_launch(false);
    }, LV_EVENT_CLICKED, NULL);

    lv_obj_t* btn_2p = make_bw_btn(scr, "2 PLAYERS (LOCAL)", 40, 140, 240, 56);
    lv_obj_set_style_text_font(lv_obj_get_child(btn_2p, 0), &lv_font_montserrat_14, 0);
    lv_obj_add_event_cb(btn_2p, [](lv_event_t*) {
        hw_play_tone(800, 25);
        if (pending_game_launch) pending_game_launch(true);
    }, LV_EVENT_CLICKED, NULL);

    ui_load_screen(scr);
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
    lv_obj_clear_flag(hdr, LV_OBJ_FLAG_SCROLLABLE);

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
        "LUA GAMES", "SETTINGS"
    };

    for (int i = 0; i < 6; i++) {
        int col = i % 2, row = i / 2;
        lv_obj_t* btn = make_bw_btn(scr, menu_labels[i], 14 + col * 150, 44 + row * 62, 142, 52);
        lv_obj_set_style_text_font(lv_obj_get_child(btn, 0), &lv_font_montserrat_14, 0);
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
    ui_load_screen(scr);
}

// ── WIFI ON-SCREEN KEYBOARD SETUP ──
static lv_obj_t* ta_ssid = nullptr;
static lv_obj_t* ta_pass = nullptr;

void ui_load_wifi_setup() {
    lv_obj_t* scr = make_bw_screen("WIFI & OTA SETUP", true);

    Preferences np;
    np.begin("cyd_net", true);
    String saved_ssid = np.getString("ssid", "");
    String saved_pass = np.getString("pass", "");
    np.end();

    ta_ssid = lv_textarea_create(scr);
    lv_obj_set_size(ta_ssid, 145, 32);
    lv_obj_set_pos(ta_ssid, 8, 36);
    lv_textarea_set_one_line(ta_ssid, true);
    lv_textarea_set_placeholder_text(ta_ssid, "WiFi SSID");
    lv_textarea_set_text(ta_ssid, saved_ssid.c_str());
    lv_obj_set_style_bg_color(ta_ssid, bw_bg(), 0);
    lv_obj_set_style_text_color(ta_ssid, bw_fg(), 0);
    lv_obj_set_style_border_color(ta_ssid, bw_fg(), 0);
    lv_obj_set_style_border_width(ta_ssid, 2, 0);

    ta_pass = lv_textarea_create(scr);
    lv_obj_set_size(ta_pass, 145, 32);
    lv_obj_set_pos(ta_pass, 165, 36);
    lv_textarea_set_one_line(ta_pass, true);
    lv_textarea_set_placeholder_text(ta_pass, "Password");
    lv_textarea_set_text(ta_pass, saved_pass.c_str());
    lv_obj_set_style_bg_color(ta_pass, bw_bg(), 0);
    lv_obj_set_style_text_color(ta_pass, bw_fg(), 0);
    lv_obj_set_style_border_color(ta_pass, bw_fg(), 0);
    lv_obj_set_style_border_width(ta_pass, 2, 0);

    lv_obj_t* kb = lv_keyboard_create(scr);
    lv_obj_set_size(kb, 320, 165);
    lv_obj_align(kb, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_keyboard_set_textarea(kb, ta_ssid);
    lv_obj_set_style_bg_color(kb, bw_bg(), 0);
    lv_obj_set_style_bg_color(kb, bw_bg(), LV_PART_ITEMS);
    lv_obj_set_style_text_color(kb, bw_fg(), LV_PART_ITEMS);
    lv_obj_set_style_border_color(kb, bw_fg(), LV_PART_ITEMS);
    lv_obj_set_style_border_width(kb, 1, LV_PART_ITEMS);

    lv_obj_add_event_cb(ta_ssid, [](lv_event_t* e) {
        lv_keyboard_set_textarea((lv_obj_t*)lv_event_get_user_data(e), ta_ssid);
    }, LV_EVENT_FOCUSED, kb);

    lv_obj_add_event_cb(ta_pass, [](lv_event_t* e) {
        lv_keyboard_set_textarea((lv_obj_t*)lv_event_get_user_data(e), ta_pass);
    }, LV_EVENT_FOCUSED, kb);

    lv_obj_add_event_cb(kb, [](lv_event_t*) {
        Preferences np;
        np.begin("cyd_net", false);
        np.putString("ssid", lv_textarea_get_text(ta_ssid));
        np.putString("pass", lv_textarea_get_text(ta_pass));
        np.end();
        sys_state.wifi_enabled = true;
        prefs.putBool("wifi", true);
        net_init();
        hw_play_tone(850, 40);
        ui_load_settings();
    }, LV_EVENT_READY, NULL);

    ui_load_screen(scr);
}
// ── INTERACTIVE SETTINGS ──
void ui_load_settings() {
    lv_obj_t* scr = make_bw_screen("SETTINGS", true);

    lv_obj_t* btn_theme = make_bw_btn(
        scr,
        sys_state.light_mode ? "THEME: PURE WHITE (3.3V MAX)" : "THEME: PURE BLACK",
        12, 38, 296, 32
    );
    lv_obj_add_event_cb(btn_theme, [](lv_event_t*) {
        sys_state.light_mode = !sys_state.light_mode;
        prefs.putBool("light", sys_state.light_mode);
        hw_apply_backlight();
        hw_play_tone(800, 25);
        ui_load_settings();
    }, LV_EVENT_CLICKED, NULL);

    lv_obj_t* btn_snd = make_bw_btn(scr, sys_state.sound_enabled ? "SOUND: ON" : "SOUND: OFF", 12, 76, 144, 32);
    lv_obj_add_event_cb(btn_snd, [](lv_event_t*) {
        sys_state.sound_enabled = !sys_state.sound_enabled;
        prefs.putBool("snd", sys_state.sound_enabled);
        hw_play_tone(600, 30);
        ui_load_settings();
    }, LV_EVENT_CLICKED, NULL);

    lv_obj_t* btn_out = make_bw_btn(scr, sys_state.use_speaker ? "OUT: SPEAKER (26)" : "OUT: BUZZER (22)", 164, 76, 144, 32);
    lv_obj_add_event_cb(btn_out, [](lv_event_t*) {
        sys_state.use_speaker = !sys_state.use_speaker;
        prefs.putBool("spk", sys_state.use_speaker);
        hw_play_tone(900, 40);
        ui_load_settings();
    }, LV_EVENT_CLICKED, NULL);

    lv_obj_t* btn_wifi = make_bw_btn(scr, sys_state.wifi_enabled ? "WIFI: ON" : "WIFI: OFF", 12, 114, 110, 32);
    lv_obj_add_event_cb(btn_wifi, [](lv_event_t*) {
        sys_state.wifi_enabled = !sys_state.wifi_enabled;
        prefs.putBool("wifi", sys_state.wifi_enabled);
        net_init();
        ui_load_settings();
    }, LV_EVENT_CLICKED, NULL);

    lv_obj_t* btn_wcfg = make_bw_btn(scr, "WIFI / OTA SETUP >", 128, 114, 180, 32);
    lv_obj_add_event_cb(btn_wcfg, [](lv_event_t*) { ui_load_wifi_setup(); }, LV_EVENT_CLICKED, NULL);

    lv_obj_t* btn_bckl = make_bw_btn(
        scr,
        sys_state.dark_bckl_on ? "DARK BCKL: ON (3.3V)" : "DARK BCKL: OFF (0V)",
        12, 152, 296, 32
    );
    lv_obj_add_event_cb(btn_bckl, [](lv_event_t*) {
        sys_state.dark_bckl_on = !sys_state.dark_bckl_on;
        prefs.putBool("dbkl", sys_state.dark_bckl_on);
        hw_apply_backlight();
        ui_load_settings();
    }, LV_EVENT_CLICKED, NULL);

    lv_obj_t* lbl_net = lv_label_create(scr);
    lv_label_set_text(lbl_net, net_get_status().c_str());
    lv_obj_set_style_text_color(lbl_net, bw_fg(), 0);
    lv_obj_set_style_text_font(lbl_net, &lv_font_montserrat_12, 0);
    lv_obj_align(lbl_net, LV_ALIGN_BOTTOM_MID, 0, -10);

    ui_load_screen(scr);
}

// ── LUA BROWSER (internal flash + SD) ──
#define MAX_GAMES 16
static char lua_paths[MAX_GAMES][64];   // flash entries start with 'F'

static void add_games(fs::FS& fs, bool on_flash, lv_obj_t* list, int& count) {
    File dir = fs.open("/games");
    if (!dir) return;
    while (dir.isDirectory() && count < MAX_GAMES) {
        File entry = dir.openNextFile();
        if (!entry) break;
        String name = entry.name();
        name = name.substring(name.lastIndexOf('/') + 1);
        if (!entry.isDirectory() && name.endsWith(".lua")) {
            snprintf(lua_paths[count], sizeof(lua_paths[count]), "%s/games/%s", on_flash ? "F" : "", name.c_str());
            String label = String(on_flash ? "FLASH: " : "SD: ") + name;
            lv_obj_t* b = make_bw_btn(list, label.c_str(), 8, count * 38, 288, 32);
            lv_obj_add_event_cb(b, [](lv_event_t* e) {
                lua_run_script(lua_paths[(int)(intptr_t)lv_event_get_user_data(e)]);
            }, LV_EVENT_CLICKED, (void*)(intptr_t)count);
            count++;
        }
        entry.close();
    }
    dir.close();
}

void ui_load_sd_browser() {
    lv_obj_t* scr = make_bw_screen("LUA GAMES", true);

    lv_obj_t* list = lv_obj_create(scr);
    lv_obj_remove_style_all(list);
    lv_obj_set_pos(list, 0, 38);
    lv_obj_set_size(list, 320, 198);
    lv_obj_set_scroll_dir(list, LV_DIR_VER);
    lv_obj_set_style_width(list, 6, LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_color(list, bw_fg(), LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_opa(list, LV_OPA_COVER, LV_PART_SCROLLBAR);

    int count = 0;
    add_games(LittleFS, true, list, count);
    if (sd_bus_begin()) add_games(SD, false, list, count);
    sd_bus_end();

    if (count == 0) {
        lv_obj_t* empty = lv_label_create(list);
        String msg = "No games yet.\nUpload at http://<board IP>/games\nor put them in /games on the SD card.";
        lv_label_set_text(empty, msg.c_str());
        lv_obj_set_style_text_color(empty, bw_fg(), 0);
        lv_obj_center(empty);
    }
    ui_load_screen(scr);
}

void setup() {
    pinMode(BOOT_BTN_PIN, INPUT_PULLUP);
    prefs.begin("cyd_bw", false);
    sys_state.light_mode    = prefs.getBool("light", false);
    sys_state.dark_bckl_on  = prefs.getBool("dbkl", true);
    sys_state.sound_enabled = prefs.getBool("snd", true);
    sys_state.use_speaker   = prefs.getBool("spk", true);
    sys_state.wifi_enabled  = prefs.getBool("wifi", true);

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

    LittleFS.begin(true);   // formats the partition on first boot
    LittleFS.mkdir("/games");

    net_init();
    ui_load_menu();
}

void loop() {
    lv_timer_handler();
    net_loop();
    lua_poll();
    delay(5);
}
