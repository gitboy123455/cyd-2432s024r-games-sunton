#include "config.h"
#include <Preferences.h>

#define MAX_SNAKE_LEN 80

static int snake_x[MAX_SNAKE_LEN];
static int snake_y[MAX_SNAKE_LEN];
static int snake_len = 4;
static int snake_dir = 0; // 0=Right, 1=Down, 2=Left, 3=Up
static int food_x = 10;
static int food_y = 10;
static int moved_dir = 0;   // direction of the last step
static int snake_best = 0;

static lv_obj_t* snake_segs[MAX_SNAKE_LEN];
static lv_obj_t* snake_food_obj = nullptr;
static lv_obj_t* snake_score_lbl = nullptr;

static void snake_spawn_food() {
    bool on_snake;
    do {
        food_x = random(1, 29);
        food_y = random(1, 18);
        on_snake = false;
        for (int i = 0; i < snake_len; i++)
            if (snake_x[i] == food_x && snake_y[i] == food_y) on_snake = true;
    } while (on_snake);
    if (snake_food_obj) {
        lv_obj_set_pos(snake_food_obj, 10 + food_x * 10, 40 + food_y * 10);
    }
}

static void snake_sync_visuals() {
    for (int i = 0; i < MAX_SNAKE_LEN; i++) {
        if (!snake_segs[i]) continue;
        if (i < snake_len) {
            lv_obj_clear_flag(snake_segs[i], LV_OBJ_FLAG_HIDDEN);
            lv_obj_set_pos(snake_segs[i], 10 + snake_x[i] * 10, 40 + snake_y[i] * 10);
        } else {
            lv_obj_add_flag(snake_segs[i], LV_OBJ_FLAG_HIDDEN);
        }
    }
    if (snake_score_lbl) {
        char buf[24];
        snprintf(buf, sizeof(buf), "%d  BEST %d", snake_len, snake_best);
        lv_label_set_text(snake_score_lbl, buf);
    }
}

static void snake_reset() {
    snake_len = 4;
    snake_dir = 0;
    moved_dir = 0;
    for (int i = 0; i < 4; i++) {
        snake_x[i] = 15 - i;
        snake_y[i] = 9;
    }
    snake_spawn_food();
    snake_sync_visuals();
}

static void snake_touch_cb(lv_event_t*) {
    lv_indev_t* indev = lv_indev_get_act();
    if (!indev) return;
    lv_point_t p;
    lv_indev_get_point(indev, &p);

    // Quadrant touch steering relative to arena center (160, 135)
    int dx = p.x - 160;
    int dy = p.y - 135;
    if (abs(dx) > abs(dy)) {
        if (dx < 0 && moved_dir != 0) snake_dir = 2;      // Left
        else if (dx > 0 && moved_dir != 2) snake_dir = 0; // Right
    } else {
        if (dy < 0 && moved_dir != 1) snake_dir = 3;      // Up
        else if (dy > 0 && moved_dir != 3) snake_dir = 1; // Down
    }
}

static void snake_tick(lv_timer_t*) {
    moved_dir = snake_dir;
    for (int i = snake_len; i > 0; i--) {
        snake_x[i] = snake_x[i - 1];
        snake_y[i] = snake_y[i - 1];
    }

    if (snake_dir == 0) snake_x[0]++;
    else if (snake_dir == 1) snake_y[0]++;
    else if (snake_dir == 2) snake_x[0]--;
    else if (snake_dir == 3) snake_y[0]--;

    bool hit = (snake_x[0] < 0 || snake_x[0] >= 30 || snake_y[0] < 0 || snake_y[0] >= 19);
    for (int i = 1; i < snake_len; i++) {
        if (snake_x[0] == snake_x[i] && snake_y[0] == snake_y[i]) {
            hit = true;
            break;
        }
    }

    if (hit) {
        hw_play_tone(180, 180);
        snake_reset();
        return;
    }

    if (snake_x[0] == food_x && snake_y[0] == food_y) {
        if (snake_len < MAX_SNAKE_LEN - 1) snake_len++;
        if (snake_len > snake_best) {
            snake_best = snake_len;
            Preferences hs;
            hs.begin("cyd_hs", false);
            hs.putInt("snake", snake_best);
            hs.end();
        }
        hw_play_tone(850, 30);
        snake_spawn_food();
    }

    snake_sync_visuals();
}

void start_snake() {
    lv_obj_t* scr = ui_create_game_header("SNAKE");

    Preferences hs;
    hs.begin("cyd_hs", false);
    snake_best = hs.getInt("snake", 0);
    hs.end();

    snake_score_lbl = lv_label_create(scr);
    lv_label_set_text(snake_score_lbl, "LEN: 4");
    lv_obj_set_style_text_color(snake_score_lbl, bw_fg(), 0);
    lv_obj_align(snake_score_lbl, LV_ALIGN_TOP_RIGHT, -10, 8);

    // Clickable Arena Box (receives all touch taps cleanly)
    lv_obj_t* arena = lv_obj_create(scr);
    lv_obj_remove_style_all(arena);
    lv_obj_set_size(arena, 304, 194);
    lv_obj_set_pos(arena, 8, 38);
    lv_obj_set_style_border_color(arena, bw_fg(), 0);
    lv_obj_set_style_border_width(arena, 2, 0);
    lv_obj_add_flag(arena, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(arena, snake_touch_cb, LV_EVENT_PRESSED, NULL);

    // Food Object
    snake_food_obj = lv_obj_create(scr);
    lv_obj_remove_style_all(snake_food_obj);
    lv_obj_set_size(snake_food_obj, 9, 9);
    lv_obj_set_style_border_color(snake_food_obj, bw_fg(), 0);
    lv_obj_set_style_border_width(snake_food_obj, 2, 0);
    lv_obj_set_style_radius(snake_food_obj, 4, 0);
    lv_obj_clear_flag(snake_food_obj, LV_OBJ_FLAG_CLICKABLE);

    // Pre-allocate Snake Segment Pool
    for (int i = 0; i < MAX_SNAKE_LEN; i++) {
        snake_segs[i] = lv_obj_create(scr);
        lv_obj_remove_style_all(snake_segs[i]);
        lv_obj_set_size(snake_segs[i], 9, 9);
        lv_obj_set_style_bg_color(snake_segs[i], bw_fg(), 0);
        lv_obj_set_style_bg_opa(snake_segs[i], LV_OPA_COVER, 0);
        lv_obj_clear_flag(snake_segs[i], LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_flag(snake_segs[i], LV_OBJ_FLAG_HIDDEN);
    }

    snake_reset();
    ui_load_screen(scr);
    hw_register_game_timer(lv_timer_create(snake_tick, 140, NULL));
}
