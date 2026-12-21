#include "config.h"

static char ttt_board[9];
static lv_obj_t* ttt_btns[9];
static lv_obj_t* ttt_status = nullptr;

static int ttt_check_win(char b[9]) {
    const int wins[8][3] = {
        {0,1,2},{3,4,5},{6,7,8},
        {0,3,6},{1,4,7},{2,5,8},
        {0,4,8},{2,4,6}
    };
    for (auto& w : wins) {
        if (b[w[0]] != ' ' && b[w[0]] == b[w[1]] && b[w[1]] == b[w[2]]) {
            return (b[w[0]] == 'O') ? 10 : -10;
        }
    }
    return 0;
}

static int ttt_minimax(char b[9], int depth, bool isMax) {
    int score = ttt_check_win(b);
    if (score == 10) return score - depth;
    if (score == -10) return score + depth;

    bool moves_left = false;
    for (int i = 0; i < 9; i++) if (b[i] == ' ') moves_left = true;
    if (!moves_left) return 0;

    int best = isMax ? -1000 : 1000;
    for (int i = 0; i < 9; i++) {
        if (b[i] == ' ') {
            b[i] = isMax ? 'O' : 'X';
            int val = ttt_minimax(b, depth + 1, !isMax);
            best = isMax ? max(best, val) : min(best, val);
            b[i] = ' ';
        }
    }
    return best;
}

static void ttt_ai_move() {
    int bestVal = -1000, bestMove = -1;
    for (int i = 0; i < 9; i++) {
        if (ttt_board[i] == ' ') {
            ttt_board[i] = 'O';
            int moveVal = ttt_minimax(ttt_board, 0, false);
            ttt_board[i] = ' ';
            if (moveVal > bestVal) {
                bestMove = i;
                bestVal = moveVal;
            }
        }
    }
    if (bestMove != -1) {
        ttt_board[bestMove] = 'O';
        lv_label_set_text(lv_obj_get_child(ttt_btns[bestMove], 0), "O");
    }
}

static void ttt_click_cb(lv_event_t* e) {
    int idx = (int)(intptr_t)lv_event_get_user_data(e);
    if (ttt_board[idx] != ' ' || ttt_check_win(ttt_board) != 0) return;

    ttt_board[idx] = 'X';
    lv_label_set_text(lv_obj_get_child(ttt_btns[idx], 0), "X");
    hw_play_tone(600, 30);

    if (ttt_check_win(ttt_board) == -10) {
        lv_label_set_text(ttt_status, "YOU WIN!");
        return;
    }

    ttt_ai_move();
    if (ttt_check_win(ttt_board) == 10) {
        lv_label_set_text(ttt_status, "CPU WINS!");
        hw_play_tone(250, 150);
        return;
    }

    bool full = true;
    for (int i = 0; i < 9; i++) if (ttt_board[i] == ' ') full = false;
    if (full) lv_label_set_text(ttt_status, "DRAW!");
}

void start_tictactoe() {
    lv_obj_t* scr = ui_create_game_header("TIC-TAC-TOE");
    for (int i = 0; i < 9; i++) ttt_board[i] = ' ';

    ttt_status = lv_label_create(scr);
    lv_label_set_text(ttt_status, "YOUR TURN (X)");
    lv_obj_set_style_text_color(ttt_status, bw_fg(), 0);
    lv_obj_align(ttt_status, LV_ALIGN_TOP_MID, 0, 36);

    for (int i = 0; i < 9; i++) {
        int r = i / 3, c = i % 3;
        lv_obj_t* b = lv_btn_create(scr);
        lv_obj_remove_style_all(b);
        lv_obj_set_size(b, 56, 52);
        lv_obj_set_pos(b, 70 + c * 60, 58 + r * 56);
        lv_obj_set_style_bg_color(b, bw_bg(), 0);
        lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
        lv_obj_set_style_border_color(b, bw_fg(), 0);
        lv_obj_set_style_border_width(b, 2, 0);
        lv_obj_add_event_cb(b, ttt_click_cb, LV_EVENT_CLICKED, (void*)(intptr_t)i);

        lv_obj_t* l = lv_label_create(b);
        lv_label_set_text(l, "");
        lv_obj_set_style_text_color(l, bw_fg(), 0);
        lv_obj_set_style_text_font(l, &lv_font_montserrat_20, 0);
        lv_obj_center(l);
        ttt_btns[i] = b;
    }
    lv_scr_load(scr);
}
