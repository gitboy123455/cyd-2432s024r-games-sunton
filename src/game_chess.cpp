#include "config.h"
#include <ctype.h>

static char chess_board[64];
static int chess_sel = -1;
static lv_obj_t* chess_cells[64];
static lv_obj_t* chess_status = nullptr;

// 16x16 1-bit Chess Piece Sprites (P, R, N, B, Q, K)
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

static void draw_piece_on_tft(int idx) {
    int r = idx / 8, c = idx % 8;
    int x0 = 64 + c * 25;
    int y0 = 36 + r * 25;
    bool dark_sq = ((r + c) % 2) == 1;

    uint16_t sq_bg = dark_sq ? tft_fg() : tft_bg();
    uint16_t sq_bd = tft_fg();

    tft.fillRect(x0, y0, 25, 25, sq_bg);
    tft.drawRect(x0, y0, 25, 25, sq_bd);
    if (idx == chess_sel) {
        tft.drawRect(x0 + 1, y0 + 1, 23, 23, sq_bd);
        tft.drawRect(x0 + 2, y0 + 2, 21, 21, dark_sq ? tft_bg() : tft_fg());
    }

    char p = chess_board[idx];
    const uint16_t* spr = get_piece_sprite(p);
    if (!spr) return;

    bool is_white_piece = isupper(p);
    // White pieces = filled white with black outline; Black pieces = filled black with white outline
    uint16_t fill_col = is_white_piece ? TFT_WHITE : TFT_BLACK;
    uint16_t out_col  = is_white_piece ? TFT_BLACK : TFT_WHITE;

    for (int py = 0; py < 16; py++) {
        uint16_t row_bits = spr[py];
        for (int px = 0; px < 16; px++) {
            if (row_bits & (0x8000 >> px)) {
                // Draw 1px outline around solid pixel
                for (int dy = -1; dy <= 1; dy++) {
                    for (int dx = -1; dx <= 1; dx++) {
                        int nx = px + dx, ny = py + dy;
                        bool neighbor_solid = (nx >= 0 && nx < 16 && ny >= 0 && ny < 16) && (spr[ny] & (0x8000 >> nx));
                        if (!neighbor_solid) {
                            tft.drawPixel(x0 + 4 + nx, y0 + 4 + ny, out_col);
                        }
                    }
                }
            }
        }
    }
    for (int py = 0; py < 16; py++) {
        uint16_t row_bits = spr[py];
        for (int px = 0; px < 16; px++) {
            if (row_bits & (0x8000 >> px)) {
                tft.drawPixel(x0 + 4 + px, y0 + 4 + py, fill_col);
            }
        }
    }
}

static void chess_redraw_all() {
    for (int i = 0; i < 64; i++) draw_piece_on_tft(i);
}

static int piece_value(char p) {
    switch (toupper(p)) {
        case 'P': return 10; case 'N': case 'B': return 30;
        case 'R': return 50; case 'Q': return 90; case 'K': return 900;
        default: return 0;
    }
}

static bool chess_is_valid_move(int from, int to, bool white) {
    char p = chess_board[from], t = chess_board[to];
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
            cr += sr; cc += sc;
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
                if (sc > best_score) { best_score = sc; best_from = f; best_to = t; }
            }
        }
    }
    if (best_from != -1) {
        if (toupper(chess_board[best_to]) == 'K') {
            lv_label_set_text(chess_status, "CPU\nWINS!");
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
            chess_redraw_all();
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
                lv_label_set_text(chess_status, "YOU\nWIN!");
                hw_play_tone(900, 150);
            } else {
                chess_ai_move();
            }
        } else {
            chess_sel = isupper(chess_board[idx]) ? idx : -1;
        }
        chess_redraw_all();
    }
}

void start_chess() {
    lv_obj_t* scr = ui_create_game_header("CHESS");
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

    // Transparent touch hitboxes over the 8x8 board
    for (int i = 0; i < 64; i++) {
        int r = i / 8, c = i % 8;
        lv_obj_t* cell = lv_obj_create(scr);
        lv_obj_remove_style_all(cell);
        lv_obj_set_size(cell, 25, 25);
        lv_obj_set_pos(cell, 64 + c * 25, 36 + r * 25);
        lv_obj_add_flag(cell, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(cell, chess_cell_cb, LV_EVENT_CLICKED, (void*)(intptr_t)i);
        chess_cells[i] = cell;
    }

    lv_scr_load(scr);
    lv_timer_handler();
    chess_redraw_all();
}
