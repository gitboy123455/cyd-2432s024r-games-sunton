#include "config.h"
#include <ctype.h>

static char chess_board[64];
static int chess_sel = -1;
static lv_obj_t* chess_cells[64];
static lv_obj_t* chess_status = nullptr;

static int piece_value(char p) {
    switch (toupper(p)) {
        case 'P': return 10;
        case 'N': case 'B': return 30;
        case 'R': return 50;
        case 'Q': return 90;
        case 'K': return 900;
        default:  return 0;
    }
}

static void chess_redraw() {
    for (int i = 0; i < 64; i++) {
        int r = i / 8, c = i % 8;
        bool dark_sq = ((r + c) % 2) == 1;
        lv_color_t sq_bg = dark_sq ? bw_fg() : bw_bg();
        lv_color_t sq_fg = dark_sq ? bw_bg() : bw_fg();

        lv_obj_set_style_bg_color(chess_cells[i], sq_bg, 0);
        lv_obj_set_style_border_color(chess_cells[i], bw_fg(), 0);
        lv_obj_set_style_border_width(chess_cells[i], (i == chess_sel) ? 3 : 1, 0);

        lv_obj_t* lbl = lv_obj_get_child(chess_cells[i], 0);
        char txt[2] = { (chess_board[i] == '.') ? '\0' : chess_board[i], '\0' };
        lv_label_set_text(lbl, txt);
        lv_obj_set_style_text_color(lbl, sq_fg, 0);
    }
}

static bool chess_is_valid_move(int from, int to, bool white) {
    char p = chess_board[from];
    char t = chess_board[to];
    if (p == '.') return false;
    if (white && !isupper(p)) return false;
    if (!white && !islower(p)) return false;
    if (t != '.' && ((white && isupper(t)) || (!white && islower(t)))) return false;

    int r1 = from / 8, c1 = from % 8;
    int r2 = to / 8,   c2 = to % 8;
    int dr = r2 - r1,  dc = c2 - c1;
    char up = toupper(p);

    if (up == 'P') {
        int dir = white ? -1 : 1;
        if (dc == 0 && dr == dir && t == '.') return true;
        if (dc == 0 && dr == 2 * dir && ((white && r1 == 6) || (!white && r1 == 1)) &&
            t == '.' && chess_board[from + dir * 8] == '.') return true;
        if (abs(dc) == 1 && dr == dir && t != '.') return true;
        return false;
    }
    if (up == 'N') return (abs(dr) == 2 && abs(dc) == 1) || (abs(dr) == 1 && abs(dc) == 2);
    if (up == 'K') return abs(dr) <= 1 && abs(dc) <= 1;

    if (up == 'R' || up == 'B' || up == 'Q') {
        if (up == 'R' && dr != 0 && dc != 0) return false;
        if (up == 'B' && abs(dr) != abs(dc)) return false;
        if (up == 'Q' && dr != 0 && dc != 0 && abs(dr) != abs(dc)) return false;

        int sr = (dr == 0) ? 0 : (dr > 0 ? 1 : -1);
        int sc = (dc == 0) ? 0 : (dc > 0 ? 1 : -1);
        int cr = r1 + sr, cc = c1 + sc;
        while (cr != r2 || cc != c2) {
            if (chess_board[cr * 8 + cc] != '.') return false;
            cr += sr;
            cc += sc;
        }
        return true;
    }
    return false;
}

static void chess_ai_move() {
    int best_score = -9999, best_from = -1, best_to = -1;
    for (int f = 0; f < 64; f++) {
        if (!islower(chess_board[f])) continue;
        for (int t = 0; t < 64; t++) {
            if (chess_is_valid_move(f, t, false)) {
                int sc = piece_value(chess_board[t]) * 10 + random(0, 8);
                if (t / 8 >= 3 && t / 8 <= 4) sc += 3;
                if (sc > best_score) {
                    best_score = sc;
                    best_from = f;
                    best_to = t;
                }
            }
        }
    }
    if (best_from != -1) {
        if (toupper(chess_board[best_to]) == 'K') {
            lv_label_set_text(chess_status, "CPU WINS!");
            hw_play_tone(200, 200);
        }
        chess_board[best_to] = chess_board[best_from];
        if (chess_board[best_to] == 'p' && best_to / 8 == 7) chess_board[best_to] = 'q';
        chess_board[best_from] = '.';
    }
}

static void chess_cell_cb(lv_event_t* e) {
    int idx = (int)(intptr_t)lv_event_get_user_data(e);
    if (chess_sel == -1) {
        if (isupper(chess_board[idx])) {
            chess_sel = idx;
            chess_redraw();
        }
    } else {
        if (chess_is_valid_move(chess_sel, idx, true)) {
            bool won = (chess_board[idx] == 'k');
            chess_board[idx] = chess_board[chess_sel];
            if (chess_board[idx] == 'P' && idx / 8 == 0) chess_board[idx] = 'Q';
            chess_board[chess_sel] = '.';
            chess_sel = -1;
            hw_play_tone(650, 25);

            if (won) {
                lv_label_set_text(chess_status, "YOU WIN!");
                hw_play_tone(900, 150);
            } else {
                chess_ai_move();
            }
        } else {
            chess_sel = isupper(chess_board[idx]) ? idx : -1;
        }
        chess_redraw();
    }
}

void start_chess() {
    lv_obj_t* scr = ui_create_game_header("CHESS (UPPER=YOU)");
    const char* init_layout =
        "rnbqkbnr"
        "pppppppp"
        "........"
        "........"
        "........"
        "........"
        "PPPPPPPP"
        "RNBQKBNR";
    memcpy(chess_board, init_layout, 64);
    chess_sel = -1;

    chess_status = lv_label_create(scr);
    lv_label_set_text(chess_status, "YOUR\nTURN");
    lv_obj_set_style_text_color(chess_status, bw_fg(), 0);
    lv_obj_set_style_text_font(chess_status, &lv_font_montserrat_12, 0);
    lv_obj_set_pos(chess_status, 8, 90);

    for (int i = 0; i < 64; i++) {
        int r = i / 8, c = i % 8;
        lv_obj_t* cell = lv_btn_create(scr);
        lv_obj_remove_style_all(cell);
        lv_obj_set_size(cell, 25, 25);
        lv_obj_set_pos(cell, 64 + c * 25, 36 + r * 25);
        lv_obj_set_style_bg_opa(cell, LV_OPA_COVER, 0);
        lv_obj_add_event_cb(cell, chess_cell_cb, LV_EVENT_CLICKED, (void*)(intptr_t)i);

        lv_obj_t* lbl = lv_label_create(cell);
        lv_obj_set_style_text_font(lbl, &lv_font_montserrat_14, 0);
        lv_obj_center(lbl);
        chess_cells[i] = cell;
    }

    chess_redraw();
    lv_scr_load(scr);
}
