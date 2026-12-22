#include "config.h"

static float ball_x, ball_y, ball_vx, ball_vy;
static int pad_p1 = 110, pad_cpu = 110, score_p1 = 0, score_cpu = 0;
static lv_obj_t *pong_ball = nullptr, *pong_p1 = nullptr, *pong_cpu = nullptr, *pong_score = nullptr;

static void pong_touch_cb(lv_event_t*) {
    lv_indev_t* indev = lv_indev_get_act();
    if (!indev) return;
    lv_point_t p;
    lv_indev_get_point(indev, &p);
    pad_p1 = constrain(p.y - 22, 36, 190);
}

static void pong_tick(lv_timer_t*) {
    ball_x += ball_vx;
    ball_y += ball_vy;
    if ((ball_y <= 36 && ball_vy < 0) || (ball_y >= 228 && ball_vy > 0)) {
        ball_vy = -ball_vy;
        hw_play_tone(420, 15);
    }

    if (pad_cpu + 22 < ball_y) pad_cpu += 3;
    else if (pad_cpu + 22 > ball_y) pad_cpu -= 3;
    pad_cpu = constrain(pad_cpu, 36, 190);

    if (ball_vx < 0 && ball_x <= 22 && ball_y >= pad_p1 - 4 && ball_y <= pad_p1 + 46) {
        ball_vx = min(fabsf(ball_vx) * 1.06f, 9.0f);
        ball_vy = (ball_y + 4 - (pad_p1 + 22)) * 0.18f;  // edge hits angle the ball
        hw_play_tone(720, 20);
    }
    if (ball_vx > 0 && ball_x >= 290 && ball_y >= pad_cpu - 4 && ball_y <= pad_cpu + 46) {
        ball_vx = -min(fabsf(ball_vx) * 1.06f, 9.0f);
        ball_vy = (ball_y + 4 - (pad_cpu + 22)) * 0.18f;  // edge hits angle the ball
        hw_play_tone(560, 20);
    }

    if (ball_x < 5 || ball_x > 315) {
        bool cpu_scored = (ball_x < 5);
        if (cpu_scored) score_cpu++; else score_p1++;
        ball_x = 160;
        ball_y = 135;
        ball_vx = cpu_scored ? 4.0f : -4.0f;
        ball_vy = 2.5f;
        hw_play_tone(200, 120);

        char buf[24];
        snprintf(buf, sizeof(buf), "%d : %d", score_p1, score_cpu);
        lv_label_set_text(pong_score, buf);

        if (score_p1 >= 7 || score_cpu >= 7) {
            lv_label_set_text(pong_score, score_p1 >= 7 ? "YOU WIN!" : "CPU WINS!");
            hw_stop_game_timer();
            return;
        }
    }

    lv_obj_set_pos(pong_ball, (int)ball_x, (int)ball_y);
    lv_obj_set_pos(pong_p1, 12, pad_p1);
    lv_obj_set_pos(pong_cpu, 300, pad_cpu);
}

void start_pong() {
    lv_obj_t* scr = ui_create_game_header("PONG");
    score_p1 = 0; score_cpu = 0;
    pad_p1 = 110; pad_cpu = 110;
    ball_x = 160; ball_y = 135;
    ball_vx = 4.0f; ball_vy = 2.5f;

    pong_score = lv_label_create(scr);
    lv_label_set_text(pong_score, "0 : 0");
    lv_obj_set_style_text_color(pong_score, bw_fg(), 0);
    lv_obj_align(pong_score, LV_ALIGN_TOP_RIGHT, -10, 8);

    lv_obj_t* arena = lv_obj_create(scr);
    lv_obj_remove_style_all(arena);
    lv_obj_set_size(arena, 312, 202);
    lv_obj_set_pos(arena, 4, 34);
    lv_obj_set_style_border_color(arena, bw_fg(), 0);
    lv_obj_set_style_border_width(arena, 2, 0);
    lv_obj_add_flag(arena, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(arena, pong_touch_cb, LV_EVENT_PRESSING, NULL);

    pong_p1 = lv_obj_create(scr);
    lv_obj_remove_style_all(pong_p1);
    lv_obj_set_size(pong_p1, 8, 44);
    lv_obj_set_style_bg_color(pong_p1, bw_fg(), 0);
    lv_obj_set_style_bg_opa(pong_p1, LV_OPA_COVER, 0);

    pong_cpu = lv_obj_create(scr);
    lv_obj_remove_style_all(pong_cpu);
    lv_obj_set_size(pong_cpu, 8, 44);
    lv_obj_set_style_bg_color(pong_cpu, bw_fg(), 0);
    lv_obj_set_style_bg_opa(pong_cpu, LV_OPA_COVER, 0);

    pong_ball = lv_obj_create(scr);
    lv_obj_remove_style_all(pong_ball);
    lv_obj_set_size(pong_ball, 8, 8);
    lv_obj_set_style_bg_color(pong_ball, bw_fg(), 0);
    lv_obj_set_style_bg_opa(pong_ball, LV_OPA_COVER, 0);

    ui_load_screen(scr);
    hw_register_game_timer(lv_timer_create(pong_tick, 20, NULL));
}
