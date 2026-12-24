#include "config.h"
#include <SD.h>
#include <LittleFS.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <time.h>

extern "C" {
#include <lua.h>
#include <lualib.h>
#include <lauxlib.h>
}

static bool lua_abort_requested = false;
static const char* pending_script = nullptr;

// Helper: parse named colors ("red", "green", "#FF8800") or 24-bit integer (0xRRGGBB)
static uint16_t parse_color_arg(lua_State* L, int idx, uint16_t fallback) {
    if (lua_isnoneornil(L, idx)) return fallback;

    if (lua_type(L, idx) == LUA_TNUMBER) {
        uint32_t hex = (uint32_t)lua_tointeger(L, idx);
        return tft.color565((hex >> 16) & 0xFF, (hex >> 8) & 0xFF, hex & 0xFF);
    }

    const char* n = lua_tostring(L, idx);
    if (!n || !n[0]) return fallback;
    if (!strcasecmp(n, "fg"))      return tft_fg();
    if (!strcasecmp(n, "bg"))      return tft_bg();
    if (!strcasecmp(n, "black"))   return TFT_BLACK;
    if (!strcasecmp(n, "white"))   return TFT_WHITE;
    if (!strcasecmp(n, "red"))     return TFT_RED;
    if (!strcasecmp(n, "green"))   return TFT_GREEN;
    if (!strcasecmp(n, "blue"))    return TFT_BLUE;
    if (!strcasecmp(n, "yellow"))  return TFT_YELLOW;
    if (!strcasecmp(n, "cyan"))    return TFT_CYAN;
    if (!strcasecmp(n, "magenta")) return TFT_MAGENTA;
    if (!strcasecmp(n, "orange"))  return TFT_ORANGE;
    if (!strcasecmp(n, "purple"))  return TFT_PURPLE;
    if (!strcasecmp(n, "pink"))    return TFT_PINK;
    if (!strcasecmp(n, "grey") || !strcasecmp(n, "gray")) return TFT_DARKGREY;

    if (n[0] == '#') {
        uint32_t hex = (uint32_t)strtoul(n + 1, nullptr, 16);
        return tft.color565((hex >> 16) & 0xFF, (hex >> 8) & 0xFF, hex & 0xFF);
    }
    return fallback;
}

// Helper: unpack 16-bit RGB565 back into 8-bit R, G, B
static void unpack565(uint16_t c, uint8_t& r, uint8_t& g, uint8_t& b) {
    r = ((c >> 11) & 0x1F) * 255 / 31;
    g = ((c >> 5)  & 0x3F) * 255 / 63;
    b = (c & 0x1F)         * 255 / 31;
}

// rgb(r, g, b) -> 24-bit color integer (0xRRGGBB)
static int l_rgb(lua_State* L) {
    uint8_t r = constrain((int)luaL_checkinteger(L, 1), 0, 255);
    uint8_t g = constrain((int)luaL_checkinteger(L, 2), 0, 255);
    uint8_t b = constrain((int)luaL_checkinteger(L, 3), 0, 255);
    lua_pushinteger(L, ((uint32_t)r << 16) | ((uint32_t)g << 8) | b);
    return 1;
}

// mix(color1, color2, ratio) -> blends two colors (ratio 0.0 to 1.0, default 0.5)
static int l_mix(lua_State* L) {
    uint16_t c1 = parse_color_arg(L, 1, tft_fg());
    uint16_t c2 = parse_color_arg(L, 2, tft_bg());
    float ratio = (float)luaL_optnumber(L, 3, 0.5);
    if (ratio < 0.0f) ratio = 0.0f;
    if (ratio > 1.0f) ratio = 1.0f;

    uint8_t r1, g1, b1, r2, g2, b2;
    unpack565(c1, r1, g1, b1);
    unpack565(c2, r2, g2, b2);

    uint8_t r = (uint8_t)(r1 + (r2 - r1) * ratio);
    uint8_t g = (uint8_t)(g1 + (g2 - g1) * ratio);
    uint8_t b = (uint8_t)(b1 + (b2 - b1) * ratio);
    lua_pushinteger(L, ((uint32_t)r << 16) | ((uint32_t)g << 8) | b);
    return 1;
}

// clear([color])
static int l_clear(lua_State* L) {
    uint16_t color = parse_color_arg(L, 1, tft_bg());
    tft.fillRect(0, 34, 320, 206, color);
    return 0;
}

// circle(x, y, r, fill, [color])
static int l_circle(lua_State* L) {
    int x = luaL_checkinteger(L, 1);
    int y = luaL_checkinteger(L, 2);
    int r = luaL_checkinteger(L, 3);
    bool fill = lua_toboolean(L, 4);
    uint16_t color = parse_color_arg(L, 5, tft_fg());
    if (fill) tft.fillCircle(x, y, r, color);
    else tft.drawCircle(x, y, r, color);
    return 0;
}

// rect(x, y, w, h, fill, [color])
static int l_rect(lua_State* L) {
    int x = luaL_checkinteger(L, 1);
    int y = luaL_checkinteger(L, 2);
    int w = luaL_checkinteger(L, 3);
    int h = luaL_checkinteger(L, 4);
    bool fill = lua_toboolean(L, 5);
    uint16_t color = parse_color_arg(L, 6, tft_fg());
    if (fill) tft.fillRect(x, y, w, h, color);
    else tft.drawRect(x, y, w, h, color);
    return 0;
}

// text(x, y, str, [font], [fg_color], [bg_color])
static int l_text(lua_State* L) {
    int x = luaL_checkinteger(L, 1);
    int y = luaL_checkinteger(L, 2);
    const char* s = luaL_checkstring(L, 3);
    int font = luaL_optinteger(L, 4, 2);
    uint16_t fg = parse_color_arg(L, 5, tft_fg());
    uint16_t bg = parse_color_arg(L, 6, tft_bg());
    tft.setTextColor(fg, bg);
    tft.drawString(s, x, y, font);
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

// wifi_ok() -> boolean
static int l_wifi_ok(lua_State* L) {
    lua_pushboolean(L, WiFi.status() == WL_CONNECTED);
    return 1;
}

// ntp_time(gmt_offset_sec) -> "HH:MM:SS", "YYYY-MM-DD" or nil
static int l_ntp_time(lua_State* L) {
    long offset = luaL_optinteger(L, 1, 19800); // Default IST (+5:30 = 19800s)
    static bool ntp_started = false;
    if (!ntp_started && WiFi.status() == WL_CONNECTED) {
        configTime(offset, 0, "pool.ntp.org", "time.nist.gov");
        ntp_started = true;
    }
    struct tm t;
    if (!getLocalTime(&t, 50)) {
        lua_pushnil(L);
        return 1;
    }
    char time_buf[16], date_buf[16];
    snprintf(time_buf, sizeof(time_buf), "%02d:%02d:%02d", t.tm_hour, t.tm_min, t.tm_sec);
    snprintf(date_buf, sizeof(date_buf), "%04d-%02d-%02d", t.tm_year + 1900, t.tm_mon + 1, t.tm_mday);
    lua_pushstring(L, time_buf);
    lua_pushstring(L, date_buf);
    return 2;
}

// http_get(url) -> response_string or nil
static int l_http_get(lua_State* L) {
    const char* url = luaL_checkstring(L, 1);
    if (WiFi.status() != WL_CONNECTED) {
        lua_pushnil(L);
        return 1;
    }
    HTTPClient http;
    http.setTimeout(4000);
    http.begin(url);
    int code = http.GET();
    if (code == 200) {
        String payload = http.getString();
        http.end();
        lua_pushstring(L, payload.c_str());
        return 1;
    }
    http.end();
    lua_pushnil(L);
    return 1;
}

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
    if (!on_flash) sd_bus_end();
    if (!opened) return;

    lua_abort_requested = false;
    lv_obj_t* scr = ui_create_game_header("LUA APP");
    lv_obj_t* exit_btn = lv_obj_get_child(scr, 0);
    lv_obj_add_event_cb(exit_btn, [](lv_event_t*) { lua_abort_requested = true; }, LV_EVENT_PRESSED, NULL);

    ui_load_screen(scr);
    lv_refr_now(NULL);
    tft.fillRect(0, 34, 320, 206, tft_bg());

    lua_State* L = luaL_newstate();
    luaL_openlibs(L);
    lua_register(L, "rgb", l_rgb);
    lua_register(L, "mix", l_mix);
    lua_register(L, "clear", l_clear);
    lua_register(L, "rect", l_rect);
    lua_register(L, "circle", l_circle);
    lua_register(L, "text", l_text);
    lua_register(L, "tone", l_tone);
    lua_register(L, "touch", l_touch);
    lua_register(L, "sleep", l_sleep);
    lua_register(L, "wifi_ok", l_wifi_ok);
    lua_register(L, "ntp_time", l_ntp_time);
    lua_register(L, "http_get", l_http_get);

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
