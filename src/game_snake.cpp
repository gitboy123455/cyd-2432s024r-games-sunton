#include "config.h"

static int snake_x[120];
static int snake_y[120];
static int snake_len = 4;
static int snake_dir = 0;
static int food_x = 10;
static int food_y = 10;

static void snake_spawn_food() {
    food_x = random(1, 29);
    food_y = random(1, 18);
}

static void snake_touch_cb(lv_event_t*) {
    lv_indev_t* indev = lv_indev_get_act();
    if (!indev) return;
    lv_point_t p;
    lv_indev_get_point(indev, &p);

    int dx = p.x - 160;
    int dy = p.y - 135;
    if (abs(dx) > abs(dy)) {
        if (dx < 0 && snake_dir != 0) snake_dir = 2;
        else if (dx > 0 && snake_dir != 2) snake_dir = 0;
    } else {
        if (dy < 0 && snake_dir != 1) snake_dir = 3;
        else if (dy > 0 && snake_dir != 3) snake_dir = 1;
    }
}

static void snake_tick(lv_timer_t*) {
    for (int i = snake_len - 1; i > 0; i--) {
        snake_x[i] = snake_x[i - 1];
        snake_y[i] = snake_y[i - 1];
    }

    if (snake_dir == 0) snake_x[0]++;
    if (snake_dir == 1) snake_y[0]++;
    if (snake_dir == 2) snake_x[0]--;
    if (snake_dir == 3) snake_y[0]--;

    // Check Wall Collision
    if (snake_x[0] < 0 || snake_x[0] >= 30 || snake_y[0] < 0 || snake_y[0] >= 19) {
        hw_play_tone(180, 200);
        snake_len = 4;
        snake_dir = 0;
        for (int i = 0; i < 4; i++) {
            snake_x[i] = 15 - i;
            snake_y[i] = 9;
        }
    }

    // Check Food Collision
    if (snake_x[0] == food_x && snake_y[0] == food_y) {
        if (snake_len < 115) snake_len++;
        hw_play_tone(850, 30);
        snake_spawn_food();
    }

    // Direct Fast Two-Tone TFT Render
    tft.fillRect(10, 40, 300, 190, tft_bg());
    tft.drawRect(8, 38, 304, 194, tft_fg());
    tft.drawRect(10 + food_x * 10, 40 + food_y * 10, 9, 9, tft_fg());

    for (int i = 0; i < snake_len; i++) {
        tft.fillRect(10 + snake_x[i] * 10, 40 + snake_y[i] * 10, 9, 9, tft_fg());
    }
}

void start_snake() {
    lv_obj_t* scr = ui_create_game_header("SNAKE");
    snake_len = 4;
    snake_dir = 0;
    for (int i = 0; i < 4; i++) {
        snake_x[i] = 15 - i;
        snake_y[i] = 9;
    }
    snake_spawn_food();

    lv_obj_add_event_cb(scr, snake_touch_cb, LV_EVENT_PRESSED, NULL);
    lv_scr_load(scr);
    lv_timer_handler();
    hw_register_game_timer(lv_timer_create(snake_tick, 130, NULL));
}
