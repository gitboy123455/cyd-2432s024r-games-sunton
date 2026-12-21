#pragma once
#include <Arduino.h>
#include <lvgl.h>
#include <TFT_eSPI.h>

// ── Sunton 2432S028R Pinout + GPIO 21 Backlight ──
#define TFT_BL_PIN      21
#define SCREEN_WIDTH    320
#define SCREEN_HEIGHT   240

// Touch (Separate SPI)
#define XPT2046_CS      33
#define XPT2046_CLK     25
#define XPT2046_MOSI    32
#define XPT2046_MISO    39
#define XPT2046_IRQ     36

#define TOUCH_CAL_X_MIN 200
#define TOUCH_CAL_X_MAX 3700
#define TOUCH_CAL_Y_MIN 240
#define TOUCH_CAL_Y_MAX 3800

// SD Card (VSPI)
#define SD_CS_PIN       5
#define SD_MOSI_PIN     23
#define SD_MISO_PIN     19
#define SD_CLK_PIN      18

// Audio & Boot Button
#define BUZZER_PIN      22
#define SPEAKER_PIN     26
#define BOOT_BTN_PIN    0

// Shared System State
struct SystemState {
    bool light_mode;      // true = Pure White (#FFFFFF) + 3.3V HIGH; false = Pure Black (#000000)
    bool dark_bckl_on;    // true = 3.3V HIGH in Dark Mode; false = LOW (off)
    bool sound_enabled;
    bool use_speaker;     // true = GPIO 26, false = GPIO 22
};

extern SystemState sys_state;
extern TFT_eSPI tft;

// Pure Two-Tone Helpers
inline lv_color_t bw_bg()  { return sys_state.light_mode ? lv_color_hex(0xFFFFFF) : lv_color_hex(0x000000); }
inline lv_color_t bw_fg()  { return sys_state.light_mode ? lv_color_hex(0x000000) : lv_color_hex(0xFFFFFF); }
inline lv_color_t bw_pr()  { return sys_state.light_mode ? lv_color_hex(0xCCCCCC) : lv_color_hex(0x333333); }
inline uint16_t   tft_bg() { return sys_state.light_mode ? TFT_WHITE : TFT_BLACK; }
inline uint16_t   tft_fg() { return sys_state.light_mode ? TFT_BLACK : TFT_WHITE; }

// Hardware & Navigation
void hw_apply_backlight();
void hw_play_tone(uint16_t freq, uint16_t ms);
void hw_register_game_timer(lv_timer_t* timer);
void hw_stop_game_timer();
lv_obj_t* ui_create_game_header(const char* title_txt);

void ui_load_menu();
void ui_load_settings();
void ui_load_sd_browser();

// Individual Games & Lua Runner Entry Points
void start_chess();
void start_pong();
void start_tictactoe();
void start_snake();
void lua_run_script(const char* filepath);
