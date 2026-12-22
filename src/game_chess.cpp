#include "config.h"
#include <ctype.h>

static char chess_board[64];
static int chess_sel = -1;
static bool chess_2p = false;
static bool chess_white_turn = true;
static bool chess_game_over = false;

static lv_obj_t* chess_canvas = nullptr;
static lv_obj_t* chess_status = nullptr;
static lv_obj_t* chess_bar_fill = nullptr;
static lv_obj_t* chess_bar_lbl = nullptr;
static uint8_t chess_canvas_buf[LV_CANVAS_BUF_SIZE_INDEXED_2BIT(200, 200)];

static const uint16_t SPRITE_P[16] = {
    0x0000,0x0000,0x03C0,0x07E0,0x07E0,0x03C0,0x0180,0x07E0,
    0x03C0,0x03C0,0x07E0,0x0FF0,0x1FF8,0x1FF8,0x0000,0x0000
};
static const uint16_t SPRITE_R[16] = {
    0x0000,0x1998,0x1FF8,0x1FF8,0x0FF0,0x07E0,0x07E0,0x07E0,
    0x07E0,0x07E0,0x0FF0,0x1FF8,0x3FFC,0x3FFC,0x0000,0x0000
};
static const uint16_t SPRITE_N[16] = {
    0x0000,0x0380,0x07C0,0x0FE0,0x1FF0,0x1DF0,0x07F0,0x07E0,
    0x0FC0,0x0FE0,0x0FF0,0x1FF8,0x3FFC,0x3FFC,0x0000,0x0000
};
static const uint16_t SPRITE_B[16] = {
    0x0000,0x0180,0x03C0,0x07E0,0x0660,0x07E0,0x03C0,0x07E0,
    0x07E0,0x03C0,0x07E0,0x0FF0,0x1FF8,0x3FFC,0x0000,0x0000
};
static const uint16_t SPRITE_Q[16] = {
    0x0000,0x1188,0x599A,0x5FFA,0x3FFC,0x1FF8,0x0FF0,0x07E0,
    0x07E0,0x0FF0,0x0FF0,0x1FF8,0x3FFC,0x3FFC,0x0000,0x0000
};
static const uint16_t SPRITE_K[16] = {
    0x0180,0x07E0,0x0180,0x0FF0,0x1FF8,0x1FF8,0x0FF0,0x07E0,
    0x07E0,0x0FF0,0x0FF0,0x1FF8,0x3FFC,0x3FFC,0x0000,0x0000
};

static const uint16_t* get_piece_sprite(char p) {
    switch (toupper(p)) {
        case 'P': return SPRITE_P;
        case 'R': return SPRITE_R;
        case 'N': return SPRITE_N;
        case 'B': return SPRITE_B;
        case 'Q': return SPRITE_Q;
        case 'K': return SPRITE_K;
        default:  return nullptr;
    }
}

static inline void canvas_set_px(int x, int y, uint8_t pal_idx) {
    if (x < 0 || x >= 200 || y < 0 || y >= 200) return;
    lv_color_t c;
    c.full = pal_idx;
    lv_canvas_set_px_color(chess_canvas, x, y, c);
}

static void canvas_fill_rect(int x, int y, int w, int h, uint8_t pal_idx) {
    for (int py = y; py < y + h; py++) {
        for (int px = x; px < x + w; px++) {
            canvas_set_px(px, py, pal_idx);
        }
    }
}

static void canvas_draw_rect(int x, int y, int w, int h, uint8_t pal_idx) {
    canvas_fill_rect(x, y, w, 1, pal_idx);
    canvas_fill_rect(x, y + h - 1, w, 1, pal_idx);
    canvas_fill_rect(x, y, 1, h, pal_idx);
    canvas_fill_rect(x + w - 1, y, 1, h, pal_idx);
}

static void draw_square_on_canvas(int idx) {
    int r = idx / 8, c = idx % 8;
    int x0 = c * 25, y0 = r * 25;
    bool dark_sq = ((r + c) % 2) == 1;

    uint8_t bg_idx = sys_state.light_mode ? (dark_sq ? 0 : 1) : (dark_sq ? 1 : 0);
    uint8_t fg_idx = sys_state.light_mode ? 0 : 1;

    canvas_fill_rect(x0, y0, 25, 25, bg_idx);
    canvas_draw_rect(x0, y0, 25, 25, fg_idx);

    if (idx == chess_sel) {
        canvas_draw_rect(x0 + 1, y0 + 1, 23, 23, fg_idx);
        canvas_draw_rect(x0 + 2, y0 + 2, 21, 21, bg_idx == 0 ? 1 : 0);
    }

    char p = chess_board[idx];
    const uint16_t* spr = get_piece_sprite(p);
    if (!spr) return;

    bool is_white_piece = isupper(p);
    uint8_t fill_idx = is_white_piece ? 1 : 0;
    uint8_t out_idx  = is_white_piece ? 0 : 1;

    for (int py = 0; py < 16; py++) {
        uint16_t row_bits = spr[py];
        for (int px = 0; px < 16; px++) {
            if (row_bits & (0x8000 >> px)) {
                for (int dy = -1; dy <= 1; dy++) {
                    for (int dx = -1; dx <= 1; dx++) {
                        int nx = px + dx, ny = py + dy;
                        bool neighbor_solid = (nx >= 0 && nx < 16 && ny >= 0 && ny < 16) && (spr[ny] & (0x8000 >> nx));
                        if (!neighbor_solid) canvas_set_px(x0 + 4 + nx, y0 + 4 + ny, out_idx);
                    }
                }
            }
        }
    }
    for (int py = 0; py < 16; py++) {
        uint16_t row_bits = spr[py];
        for (int px = 0; px < 16; px++) {
            if (row_bits & (0x8000 >> px)) canvas_set_px(x0 + 4 + px, y0 + 4 + py, fill_idx);
        }
    }
}

static void chess_redraw_all() {
    for (int i = 0; i < 64; i++) draw_square_on_canvas(i);
    if (chess_canvas) lv_obj_invalidate(chess_canvas);
}

static int piece_value(char p) {
    switch (toupper(p)) {
        case 'P': return 10; case 'N': case 'B': return 30;
        case 'R': return 50; case 'Q': return 90; case 'K': return 900;
        default: return 0;
    }
}

// Material in tenths of a pawn, positive when White is ahead
static int chess_material(const char b[64]) {
    int score = 0;
    for (int i = 0; i < 64; i++) {
        if (isupper(b[i])) score += piece_value(b[i]);
        else if (islower(b[i])) score -= piece_value(b[i]);
    }
    return score;
}

// Bar fills from the bottom with White's share
static void chess_update_bar() {
    int pawns = chess_material(chess_board) / 10;
    int h = constrain(90 + pawns * 6, 4, 176);
    lv_obj_set_size(chess_bar_fill, 14, h);
    lv_obj_set_pos(chess_bar_fill, 285, 216 - h);
    lv_label_set_text_fmt(chess_bar_lbl, "%+d", pawns);
}

static bool chess_pseudo_valid(const char b[64], int from, int to, bool white) {
    if (from == to) return false;
    char p = b[from], t = b[to];
    if (p == '.') return false;
    if (white && !isupper(p)) return false;
    if (!white && !islower(p)) return false;
    if (t != '.' && ((white && isupper(t)) || (!white && islower(t)))) return false;

    int r1 = from / 8, c1 = from % 8, r2 = to / 8, c2 = to % 8;
    int dr = r2 - r1, dc = c2 - c1;
    char up = toupper(p);

    if (up == 'P') {
        int dir = white ? -1 : 1;
        if (dc == 0 && dr == dir && t == '.') return true;
        if (dc == 0 && dr == 2 * dir && ((white && r1 == 6) || (!white && r1 == 1)) &&
            t == '.' && b[from + dir * 8] == '.') return true;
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
            if (b[cr * 8 + cc] != '.') return false;
            cr += sr; cc += sc;
        }
        return true;
    }
    return false;
}

static bool chess_is_in_check(const char b[64], bool white) {
    char king_char = white ? 'K' : 'k';
    int king_sq = -1;
    for (int i = 0; i < 64; i++) {
        if (b[i] == king_char) { king_sq = i; break; }
    }
    if (king_sq == -1) return true;

    for (int f = 0; f < 64; f++) {
        if (b[f] == '.') continue;
        if (white && islower(b[f]) && chess_pseudo_valid(b, f, king_sq, false)) return true;
        if (!white && isupper(b[f]) && chess_pseudo_valid(b, f, king_sq, true)) return true;
    }
    return false;
}

static bool chess_is_legal_move(const char b[64], int from, int to, bool white) {
    if (!chess_pseudo_valid(b, from, to, white)) return false;
    char sim[64];
    memcpy(sim, b, 64);
    sim[to] = sim[from];
    sim[from] = '.';
    return !chess_is_in_check(sim, white);
}

static bool chess_has_any_legal_move(const char b[64], bool white) {
    for (int f = 0; f < 64; f++) {
        if (white && !isupper(b[f])) continue;
        if (!white && !islower(b[f])) continue;
        for (int t = 0; t < 64; t++) {
            if (chess_is_legal_move(b, f, t, white)) return true;
        }
    }
    return false;
}

static void chess_update_turn_status() {
    chess_update_bar();
    bool in_chk = chess_is_in_check(chess_board, chess_white_turn);
    bool has_mv = chess_has_any_legal_move(chess_board, chess_white_turn);

    if (!has_mv) {
        chess_game_over = true;
        if (in_chk) {
            lv_label_set_text(chess_status, chess_white_turn ? "CHECK\nMATE!\nBLK WIN" : "CHECK\nMATE!\nWHT WIN");
            hw_play_tone(220, 250);
        } else {
            lv_label_set_text(chess_status, "STALE\nMATE!\nDRAW");
        }
        return;
    }

    if (chess_2p) {
        if (in_chk) {
            lv_label_set_text(chess_status, chess_white_turn ? "WHT\nIN\nCHECK!" : "BLK\nIN\nCHECK!");
            hw_play_tone(500, 80);
        } else {
            lv_label_set_text(chess_status, chess_white_turn ? "WHITE\nTURN" : "BLACK\nTURN");
        }
    } else {
        if (in_chk && chess_white_turn) {
            lv_label_set_text(chess_status, "YOU\nARE IN\nCHECK!");
            hw_play_tone(500, 80);
        } else {
            lv_label_set_text(chess_status, "YOUR\nTURN");
        }
    }
}

static void chess_apply(char b[64], int from, int to) {
    b[to] = b[from];
    b[from] = '.';
    if (b[to] == 'P' && to / 8 == 0) b[to] = 'Q';
    if (b[to] == 'p' && to / 8 == 7) b[to] = 'q';
}

// 2-ply search: each Black move is scored by White's best reply
static void chess_ai_move() {
    int best_score = -1000000, best_from = -1, best_to = -1;

    for (int f = 0; f < 64; f++) {
        if (!islower(chess_board[f])) continue;
        for (int t = 0; t < 64; t++) {
            if (!chess_is_legal_move(chess_board, f, t, false)) continue;
            char sim[64];
            memcpy(sim, chess_board, 64);
            chess_apply(sim, f, t);

            int bonus = random(0, 3);
            if (t / 8 >= 3 && t / 8 <= 4) bonus += 2;

            int worst = 1000000;
            bool has_reply = false;
            // Stop early once this move can no longer beat the best one
            for (int wf = 0; wf < 64 && worst + bonus > best_score; wf++) {
                if (!isupper(sim[wf])) continue;
                for (int wt = 0; wt < 64 && worst + bonus > best_score; wt++) {
                    if (!chess_is_legal_move(sim, wf, wt, true)) continue;
                    has_reply = true;
                    char reply[64];
                    memcpy(reply, sim, 64);
                    chess_apply(reply, wf, wt);
                    int score = -chess_material(reply) * 10;
                    // Does this reply checkmate Black?
                    if (chess_is_in_check(reply, false) && !chess_has_any_legal_move(reply, false)) score = -100000;
                    worst = min(worst, score);
                }
            }
            if (!has_reply) worst = chess_is_in_check(sim, true) ? 100000 : 0;  // mate or stalemate

            if (worst + bonus > best_score) {
                best_score = worst + bonus;
                best_from = f;
                best_to = t;
            }
        }
    }

    if (best_from != -1) chess_apply(chess_board, best_from, best_to);
    chess_white_turn = true;
    chess_update_turn_status();
}
static void chess_canvas_click_cb(lv_event_t*) {
    if (chess_game_over) return;
    lv_indev_t* indev = lv_indev_get_act();
    if (!indev) return;
    lv_point_t p;
    lv_indev_get_point(indev, &p);

    int c = (p.x - 64) / 25;
    int r = (p.y - 36) / 25;
    if (c < 0 || c >= 8 || r < 0 || r >= 8) return;
    int idx = r * 8 + c;

    bool own_piece = chess_white_turn ? isupper(chess_board[idx]) : islower(chess_board[idx]);

    if (chess_sel == -1) {
        if (own_piece) {
            chess_sel = idx;
            chess_redraw_all();
        }
    } else {
        if (chess_is_legal_move(chess_board, chess_sel, idx, chess_white_turn)) {
            chess_board[idx] = chess_board[chess_sel];
            if (chess_board[idx] == 'P' && idx / 8 == 0) chess_board[idx] = 'Q';
            if (chess_board[idx] == 'p' && idx / 8 == 7) chess_board[idx] = 'q';
            chess_board[chess_sel] = '.';
            chess_sel = -1;
            hw_play_tone(650, 25);

            chess_white_turn = !chess_white_turn;
            chess_update_turn_status();
            chess_redraw_all();

            if (!chess_2p && !chess_white_turn && !chess_game_over) {
                lv_refr_now(NULL);  // show your move before the CPU thinks
                delay(120);
                chess_ai_move();
                chess_redraw_all();
            }
        } else {
            chess_sel = own_piece ? idx : -1;
            chess_redraw_all();
        }
    }
}

static void launch_chess_mode(bool two_player) {
    chess_2p = two_player;
    chess_white_turn = true;
    chess_game_over = false;

    lv_obj_t* scr = ui_create_game_header(two_player ? "CHESS (2P)" : "CHESS (1P)");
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
    lv_label_set_text(chess_status, two_player ? "WHITE\nTURN" : "YOUR\nTURN");
    lv_obj_set_style_text_color(chess_status, bw_fg(), 0);
    lv_obj_set_style_text_font(chess_status, &lv_font_montserrat_12, 0);
    lv_obj_set_pos(chess_status, 6, 85);

    chess_canvas = lv_canvas_create(scr);
    lv_canvas_set_buffer(chess_canvas, chess_canvas_buf, 200, 200, LV_IMG_CF_INDEXED_2BIT);
    lv_canvas_set_palette(chess_canvas, 0, lv_color_hex(0x000000));
    lv_canvas_set_palette(chess_canvas, 1, lv_color_hex(0xFFFFFF));
    lv_obj_set_pos(chess_canvas, 64, 36);
    lv_obj_add_flag(chess_canvas, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(chess_canvas, chess_canvas_click_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t* bar = lv_obj_create(scr);
    lv_obj_remove_style_all(bar);
    lv_obj_set_size(bar, 18, 180);
    lv_obj_set_pos(bar, 283, 38);
    lv_obj_set_style_border_color(bar, bw_fg(), 0);
    lv_obj_set_style_border_width(bar, 1, 0);

    chess_bar_fill = lv_obj_create(scr);
    lv_obj_remove_style_all(chess_bar_fill);
    lv_obj_set_style_bg_color(chess_bar_fill, bw_fg(), 0);
    lv_obj_set_style_bg_opa(chess_bar_fill, LV_OPA_COVER, 0);

    chess_bar_lbl = lv_label_create(scr);
    lv_obj_set_style_text_color(chess_bar_lbl, bw_fg(), 0);
    lv_obj_set_style_text_font(chess_bar_lbl, &lv_font_montserrat_12, 0);
    lv_obj_set_pos(chess_bar_lbl, 283, 222);
    chess_update_bar();

    chess_redraw_all();
    ui_load_screen(scr);
}

void start_chess() {
    ui_show_mode_select("CHESS", launch_chess_mode);
}
