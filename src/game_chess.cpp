#include "config.h"
#include <ctype.h>

// Change this number to adjust AI difficulty:
// 1 = ~500 Elo (instant)
// 2 = ~950 Elo (instant)
// 3 = ~1250 Elo (~0.5 - 2s on ESP32)
#define AI_SEARCH_DEPTH 3

// Castling bitmasks
#define CASTLE_WK 1
#define CASTLE_WQ 2
#define CASTLE_BK 4
#define CASTLE_BQ 8

struct ChessState {
    char b[64];
    uint8_t castle;     // Bitmask of CASTLE_* rights
    int8_t ep_sq;       // En passant target square (-1 if none)
    uint8_t halfmoves;  // Half-moves since last capture or pawn advance (for 50-move rule)
};

static ChessState game_state;
static int chess_sel = -1;
static bool chess_2p = false;
static bool chess_white_turn = true;
static bool chess_game_over = false;

static lv_obj_t* chess_canvas = nullptr;
static lv_obj_t* chess_status = nullptr;
static lv_obj_t* chess_bar_fill = nullptr;
static lv_obj_t* chess_bar_lbl = nullptr;
static lv_obj_t* promo_popup = nullptr;
static int promo_sq = -1;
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

    char p = game_state.b[idx];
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

static int chess_material(const char b[64]) {
    int score = 0;
    for (int i = 0; i < 64; i++) {
        if (isupper(b[i])) score += piece_value(b[i]);
        else if (islower(b[i])) score -= piece_value(b[i]);
    }
    return score;
}

static void chess_update_bar() {
    int pawns = chess_material(game_state.b) / 10;
    int h = constrain(90 + pawns * 6, 4, 176);
    lv_obj_set_size(chess_bar_fill, 14, h);
    lv_obj_set_pos(chess_bar_fill, 285, 216 - h);
    lv_label_set_text_fmt(chess_bar_lbl, "%+d", pawns);
}
static bool chess_is_sq_attacked(const char b[64], int sq, bool by_white) {
    int r2 = sq / 8, c2 = sq % 8;
    for (int f = 0; f < 64; f++) {
        char p = b[f];
        if (p == '.') continue;
        if (by_white && !isupper(p)) continue;
        if (!by_white && !islower(p)) continue;

        int r1 = f / 8, c1 = f % 8;
        int dr = r2 - r1, dc = c2 - c1;
        char up = toupper(p);

        if (up == 'P') {
            int dir = by_white ? -1 : 1;
            if (dr == dir && abs(dc) == 1) return true;
        } else if (up == 'N') {
            if ((abs(dr) == 2 && abs(dc) == 1) || (abs(dr) == 1 && abs(dc) == 2)) return true;
        } else if (up == 'K') {
            if (abs(dr) <= 1 && abs(dc) <= 1 && (dr != 0 || dc != 0)) return true;
        } else if (up == 'R' || up == 'B' || up == 'Q') {
            if (up == 'R' && dr != 0 && dc != 0) continue;
            if (up == 'B' && abs(dr) != abs(dc)) continue;
            if (up == 'Q' && dr != 0 && dc != 0 && abs(dr) != abs(dc)) continue;
            int sr = (dr == 0) ? 0 : (dr > 0 ? 1 : -1);
            int sc = (dc == 0) ? 0 : (dc > 0 ? 1 : -1);
            int cr = r1 + sr, cc = c1 + sc;
            bool blocked = false;
            while (cr != r2 || cc != c2) {
                if (b[cr * 8 + cc] != '.') { blocked = true; break; }
                cr += sr; cc += sc;
            }
            if (!blocked) return true;
        }
    }
    return false;
}

static bool chess_is_in_check(const char b[64], bool white) {
    char king_char = white ? 'K' : 'k';
    for (int i = 0; i < 64; i++) {
        if (b[i] == king_char) return chess_is_sq_attacked(b, i, !white);
    }
    return true;
}

static bool chess_pseudo_valid(const ChessState& st, int from, int to, bool white) {
    if (from == to) return false;
    char p = st.b[from], t = st.b[to];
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
            t == '.' && st.b[from + dir * 8] == '.') return true;
        if (abs(dc) == 1 && dr == dir && t != '.') return true;
        if (abs(dc) == 1 && dr == dir && t == '.' && to == st.ep_sq) return true;
        return false;
    }
    if (up == 'N') return (abs(dr) == 2 && abs(dc) == 1) || (abs(dr) == 1 && abs(dc) == 2);
    if (up == 'K') {
        if (abs(dr) <= 1 && abs(dc) <= 1) return true;
        if (dr == 0 && abs(dc) == 2) {
            if (white && from == 60) {
                if (to == 62 && (st.castle & CASTLE_WK) && st.b[61] == '.' && st.b[62] == '.' && st.b[63] == 'R') {
                    return !chess_is_sq_attacked(st.b, 60, false) &&
                           !chess_is_sq_attacked(st.b, 61, false) &&
                           !chess_is_sq_attacked(st.b, 62, false);
                }
                if (to == 58 && (st.castle & CASTLE_WQ) && st.b[59] == '.' && st.b[58] == '.' && st.b[57] == '.' && st.b[56] == 'R') {
                    return !chess_is_sq_attacked(st.b, 60, false) &&
                           !chess_is_sq_attacked(st.b, 59, false) &&
                           !chess_is_sq_attacked(st.b, 58, false);
                }
            } else if (!white && from == 4) {
                if (to == 6 && (st.castle & CASTLE_BK) && st.b[5] == '.' && st.b[6] == '.' && st.b[7] == 'r') {
                    return !chess_is_sq_attacked(st.b, 4, true) &&
                           !chess_is_sq_attacked(st.b, 5, true) &&
                           !chess_is_sq_attacked(st.b, 6, true);
                }
                if (to == 2 && (st.castle & CASTLE_BQ) && st.b[3] == '.' && st.b[2] == '.' && st.b[1] == '.' && st.b[0] == 'r') {
                    return !chess_is_sq_attacked(st.b, 4, true) &&
                           !chess_is_sq_attacked(st.b, 3, true) &&
                           !chess_is_sq_attacked(st.b, 2, true);
                }
            }
        }
        return false;
    }
    if (up == 'R' || up == 'B' || up == 'Q') {
        if (up == 'R' && dr != 0 && dc != 0) return false;
        if (up == 'B' && abs(dr) != abs(dc)) return false;
        if (up == 'Q' && dr != 0 && dc != 0 && abs(dr) != abs(dc)) return false;
        int sr = (dr == 0) ? 0 : (dr > 0 ? 1 : -1);
        int sc = (dc == 0) ? 0 : (dc > 0 ? 1 : -1);
        int cr = r1 + sr, cc = c1 + sc;
        while (cr != r2 || cc != c2) {
            if (st.b[cr * 8 + cc] != '.') return false;
            cr += sr; cc += sc;
        }
        return true;
    }
    return false;
}
static void chess_apply(ChessState& st, int from, int to, char promo_choice = 'Q') {
    char p = st.b[from];
    char captured = st.b[to];
    char up = toupper(p);

    if (up == 'P' || captured != '.') st.halfmoves = 0;
    else st.halfmoves++;

    if (up == 'P' && to == st.ep_sq) {
        int cap_sq = isupper(p) ? (to + 8) : (to - 8);
        st.b[cap_sq] = '.';
    }

    st.ep_sq = -1;
    if (up == 'P' && abs(to - from) == 16) {
        st.ep_sq = (from + to) / 2;
    }

    if (up == 'K' && abs(to - from) == 2) {
        if (to == 62) { st.b[61] = 'R'; st.b[63] = '.'; }
        else if (to == 58) { st.b[59] = 'R'; st.b[56] = '.'; }
        else if (to == 6) { st.b[5] = 'r'; st.b[7] = '.'; }
        else if (to == 2) { st.b[3] = 'r'; st.b[0] = '.'; }
    }

    if (from == 60) st.castle &= ~(CASTLE_WK | CASTLE_WQ);
    if (from == 4)  st.castle &= ~(CASTLE_BK | CASTLE_BQ);
    if (from == 63 || to == 63) st.castle &= ~CASTLE_WK;
    if (from == 56 || to == 56) st.castle &= ~CASTLE_WQ;
    if (from == 7  || to == 7)  st.castle &= ~CASTLE_BK;
    if (from == 0  || to == 0)  st.castle &= ~CASTLE_BQ;

    st.b[to] = p;
    st.b[from] = '.';
    if (st.b[to] == 'P' && to / 8 == 0) st.b[to] = toupper(promo_choice);
    if (st.b[to] == 'p' && to / 8 == 7) st.b[to] = tolower(promo_choice);
}

static bool chess_is_legal_move(const ChessState& st, int from, int to, bool white) {
    if (!chess_pseudo_valid(st, from, to, white)) return false;
    ChessState sim = st;
    chess_apply(sim, from, to);
    return !chess_is_in_check(sim.b, white);
}

static bool chess_has_any_legal_move(const ChessState& st, bool white) {
    for (int f = 0; f < 64; f++) {
        if (white && !isupper(st.b[f])) continue;
        if (!white && !islower(st.b[f])) continue;
        for (int t = 0; t < 64; t++) {
            if (chess_is_legal_move(st, f, t, white)) return true;
        }
    }
    return false;
}

static bool chess_is_insufficient_material(const char b[64]) {
    int knights = 0, bishops = 0;
    for (int i = 0; i < 64; i++) {
        char up = toupper(b[i]);
        if (up == 'P' || up == 'R' || up == 'Q') return false;
        if (up == 'N') knights++;
        if (up == 'B') bishops++;
    }
    return (knights + bishops) <= 1;
}

static void chess_update_turn_status() {
    chess_update_bar();
    bool in_chk = chess_is_in_check(game_state.b, chess_white_turn);
    bool has_mv = chess_has_any_legal_move(game_state, chess_white_turn);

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

    if (game_state.halfmoves >= 100) {
        chess_game_over = true;
        lv_label_set_text(chess_status, "50-MOVE\nRULE!\nDRAW");
        return;
    }

    if (chess_is_insufficient_material(game_state.b)) {
        chess_game_over = true;
        lv_label_set_text(chess_status, "INSUFF\nMATRL!\nDRAW");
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

static int chess_negamax(const ChessState& st, int depth, int alpha, int beta, bool white_turn) {
    if (st.halfmoves >= 100 || chess_is_insufficient_material(st.b)) return 0;

    if (depth == 0) {
        int mat = chess_material(st.b) * 10;
        return white_turn ? mat : -mat;
    }

    int best_val = -1000000;
    bool has_move = false;

    for (int f = 0; f < 64; f++) {
        if (white_turn && !isupper(st.b[f])) continue;
        if (!white_turn && !islower(st.b[f])) continue;

        for (int t = 0; t < 64; t++) {
            if (!chess_is_legal_move(st, f, t, white_turn)) continue;
            has_move = true;

            ChessState sim = st;
            chess_apply(sim, f, t);

            int val = -chess_negamax(sim, depth - 1, -beta, -alpha, !white_turn);
            if (val > best_val) best_val = val;
            if (val > alpha) alpha = val;
            if (alpha >= beta) return alpha;
        }
    }

    if (!has_move) {
        return chess_is_in_check(st.b, white_turn) ? (-100000 - depth) : 0;
    }
    return best_val;
}
static void chess_ai_move() {
    int best_score = -1000000, best_from = -1, best_to = -1;

    for (int f = 0; f < 64; f++) {
        if (!islower(game_state.b[f])) continue;
        for (int t = 0; t < 64; t++) {
            if (!chess_is_legal_move(game_state, f, t, false)) continue;

            ChessState sim = game_state;
            chess_apply(sim, f, t);

            int bonus = random(0, 3);
            if (t / 8 >= 3 && t / 8 <= 4) bonus += 2;

            int score = -chess_negamax(sim, AI_SEARCH_DEPTH - 1, -1000000, 1000000, true) + bonus;

            if (score > best_score) {
                best_score = score;
                best_from = f;
                best_to = t;
            }
        }
    }

    if (best_from != -1) chess_apply(game_state, best_from, best_to);
    chess_white_turn = true;
    chess_update_turn_status();
}

static void chess_finish_human_turn() {
    chess_white_turn = !chess_white_turn;
    chess_update_turn_status();
    chess_redraw_all();

    if (!chess_2p && !chess_white_turn && !chess_game_over) {
        lv_refr_now(NULL);
        delay(120);
        chess_ai_move();
        chess_redraw_all();
    }
}

static void chess_promo_btn_cb(lv_event_t* e) {
    char chosen = (char)(intptr_t)lv_event_get_user_data(e);
    if (promo_sq >= 0 && promo_sq < 64) {
        game_state.b[promo_sq] = chess_white_turn ? toupper(chosen) : tolower(chosen);
    }
    if (promo_popup) {
        lv_obj_del(promo_popup);
        promo_popup = nullptr;
    }
    promo_sq = -1;
    hw_play_tone(800, 30);
    chess_finish_human_turn();
}

static void chess_show_promo_popup(lv_obj_t* parent, int target_sq) {
    promo_sq = target_sq;
    lv_color_t bg = bw_bg();
    lv_color_t fg = bw_fg();
    lv_color_t pr = bw_pr();

    promo_popup = lv_obj_create(parent);
    lv_obj_remove_style_all(promo_popup);
    lv_obj_set_size(promo_popup, 184, 54);
    lv_obj_set_pos(promo_popup, 72, 109);
    lv_obj_set_style_bg_color(promo_popup, bg, 0);
    lv_obj_set_style_bg_opa(promo_popup, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(promo_popup, fg, 0);
    lv_obj_set_style_border_width(promo_popup, 2, 0);
    lv_obj_set_style_radius(promo_popup, 4, 0);

    const char pieces[4] = {'Q', 'R', 'B', 'N'};
    const char* labels[4] = {"Q", "R", "B", "N"};

    for (int i = 0; i < 4; i++) {
        lv_obj_t* btn = lv_btn_create(promo_popup);
        lv_obj_remove_style_all(btn);
        lv_obj_set_size(btn, 38, 38);
        lv_obj_set_pos(btn, 8 + i * 43, 6);
        lv_obj_set_style_bg_color(btn, bg, 0);
        lv_obj_set_style_bg_color(btn, pr, LV_STATE_PRESSED);
        lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, 0);
        lv_obj_set_style_border_color(btn, fg, 0);
        lv_obj_set_style_border_width(btn, 1, 0);
        lv_obj_set_style_radius(btn, 3, 0);
        lv_obj_add_event_cb(btn, chess_promo_btn_cb, LV_EVENT_CLICKED, (void*)(intptr_t)pieces[i]);

        lv_obj_t* lbl = lv_label_create(btn);
        lv_label_set_text(lbl, labels[i]);
        lv_obj_set_style_text_color(lbl, fg, 0);
        lv_obj_set_style_text_font(lbl, &lv_font_montserrat_14, 0);
        lv_obj_center(lbl);
    }
}

static void chess_canvas_click_cb(lv_event_t*) {
    if (chess_game_over || promo_popup != nullptr) return;
    lv_indev_t* indev = lv_indev_get_act();
    if (!indev) return;
    lv_point_t p;
    lv_indev_get_point(indev, &p);

    int c = (p.x - 64) / 25;
    int r = (p.y - 36) / 25;
    if (c < 0 || c >= 8 || r < 0 || r >= 8) return;
    int idx = r * 8 + c;

    bool own_piece = chess_white_turn ? isupper(game_state.b[idx]) : islower(game_state.b[idx]);

    if (chess_sel == -1) {
        if (own_piece) {
            chess_sel = idx;
            chess_redraw_all();
        }
    } else {
        if (chess_is_legal_move(game_state, chess_sel, idx, chess_white_turn)) {
            bool is_pawn_promo = (toupper(game_state.b[chess_sel]) == 'P') && (idx / 8 == 0 || idx / 8 == 7);
            chess_apply(game_state, chess_sel, idx);
            chess_sel = -1;
            hw_play_tone(650, 25);

            if (is_pawn_promo) {
                chess_redraw_all();
                chess_show_promo_popup(lv_obj_get_parent(chess_canvas), idx);
            } else {
                chess_finish_human_turn();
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
    promo_popup = nullptr;
    promo_sq = -1;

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
    memcpy(game_state.b, init_layout, 64);
    game_state.castle = CASTLE_WK | CASTLE_WQ | CASTLE_BK | CASTLE_BQ;
    game_state.ep_sq = -1;
    game_state.halfmoves = 0;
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
