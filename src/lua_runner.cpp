#include "config.h"
#include <SD.h>
#include <LittleFS.h>

extern "C" {
#include <lua.h>
#include <lualib.h>
#include <lauxlib.h>
}

static bool lua_abort_requested = false;
static const char* pending_script = nullptr;

static int l_clear(lua_State* L) {
    tft.fillRect(0, 34, 320, 206, tft_bg());
    return 0;
}

// Optional colour name: "red", "blue", "bg"; anything else is the foreground
static uint16_t lua_color(lua_State* L, int idx) {
    const char* n = luaL_optstring(L, idx, "");
    if (!strcmp(n, "red")) return TFT_RED;
    if (!strcmp(n, "blue")) return TFT_BLUE;
    if (!strcmp(n, "bg")) return tft_bg();
    return tft_fg();
}

static int l_circle(lua_State* L) {
    int x = luaL_checkinteger(L, 1);
    int y = luaL_checkinteger(L, 2);
    int r = luaL_checkinteger(L, 3);
    bool fill = lua_toboolean(L, 4);
    uint16_t color = lua_color(L, 5);
    if (fill) tft.fillCircle(x, y, r, color);
    else tft.drawCircle(x, y, r, color);
    return 0;
}

static int l_rect(lua_State* L) {
    int x = luaL_checkinteger(L, 1);
    int y = luaL_checkinteger(L, 2);
    int w = luaL_checkinteger(L, 3);
    int h = luaL_checkinteger(L, 4);
    bool fill = lua_toboolean(L, 5);
    uint16_t color = lua_color(L, 6);
    if (fill) tft.fillRect(x, y, w, h, color);
    else tft.drawRect(x, y, w, h, color);
    return 0;
}

static int l_text(lua_State* L) {
    int x = luaL_checkinteger(L, 1);
    int y = luaL_checkinteger(L, 2);
    const char* s = luaL_checkstring(L, 3);
    tft.setTextColor(tft_fg(), tft_bg());
    tft.drawString(s, x, y, 2);
    return 0;
}

static int l_tone(lua_State* L) {
    hw_play_tone(luaL_checkinteger(L, 1), luaL_checkinteger(L, 2));
    return 0;
}

static int l_touch(lua_State* L) {
    lv_indev_t* indev = lv_indev_get_next(NULL);
    lv_point_t p = {0, 0};
    bool pressed = false;
    if (indev) {
        lv_indev_get_point(indev, &p);
        pressed = (indev->proc.state == LV_INDEV_STATE_PR);
    }
    lua_pushboolean(L, pressed);
    lua_pushinteger(L, p.x);
    lua_pushinteger(L, p.y);
    return 3;
}


static int l_sleep(lua_State* L) {
    int ms = luaL_checkinteger(L, 1);
    uint32_t start = millis();
    while (millis() - start < (uint32_t)ms) {
        lv_timer_handler();
        if (digitalRead(BOOT_BTN_PIN) == LOW || lua_abort_requested) {
            luaL_error(L, "EXIT");
        }
        delay(2);
    }
    return 0;
}

// Called from a button event: only remember the file. Running it here would
// block LVGL, so touch and EXIT would never update.
void lua_run_script(const char* filepath) {
    pending_script = filepath;
}

void lua_poll() {
    if (!pending_script) return;
    const char* filepath = pending_script;
    pending_script = nullptr;
    bool on_flash = filepath[0] == 'F';
    if (!on_flash) sd_bus_begin();
    File f = on_flash ? LittleFS.open(filepath + 1) : SD.open(filepath);
    bool opened = f;
    String code;
    if (opened) {
        code = f.readString();
        f.close();
    }
    if (!on_flash) sd_bus_end();   // give the bus back to touch
    if (!opened) return;

    lua_abort_requested = false;
    lv_obj_t* scr = ui_create_game_header("LUA GAME");
    lv_obj_t* exit_btn = lv_obj_get_child(scr, 0);
    lv_obj_add_event_cb(exit_btn, [](lv_event_t*) { lua_abort_requested = true; }, LV_EVENT_PRESSED, NULL);

    ui_load_screen(scr);
    lv_refr_now(NULL);
    tft.fillRect(0, 34, 320, 206, tft_bg());

    lua_State* L = luaL_newstate();
    luaL_openlibs(L);
    lua_register(L, "clear", l_clear);
    lua_register(L, "rect", l_rect);
    lua_register(L, "circle", l_circle);
    lua_register(L, "text", l_text);
    lua_register(L, "tone", l_tone);
    lua_register(L, "touch", l_touch);
    lua_register(L, "sleep", l_sleep);

    if (luaL_dostring(L, code.c_str()) != 0) {
        const char* err = lua_tostring(L, -1);
        if (err && strstr(err, "EXIT") == nullptr) {
            tft.setTextColor(tft_fg(), tft_bg());
            tft.drawString("LUA ERROR:", 10, 45, 2);
            tft.drawString(err, 10, 70, 2);
            delay(3000);
        }
    }

    lua_close(L);
    ui_load_menu();
}
