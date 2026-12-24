#include "board.h"
#include "mu/mu_hash_table.h"
#include <string.h>

static const char *const k_tile_names[TILE_COUNT] = {
    "VOID", "FLOOR", "WALL", "SPIKE", "GOAL", "SPIKE+GOAL",
    "PLATE", "DOOR", "BELT R", "BELT L", "BELT U", "BELT D",
    "PORTAL A", "PORTAL B", "ICE",
    "GATE R", "GATE L", "GATE U", "GATE D", "SPRING",
    "KEY A", "LOCK A", "KEY B", "LOCK B",
    "TOG SPIKE", "TOG DOOR", "CRATE", "JAM",
    "LAMP", "SWITCH", "TAPE", "FUSE", "TIMED DOOR",
};

static const char *const k_tile_descs[TILE_COUNT] = {
    "EMPTY SPACE", "SOFT LINEN FLOOR", "STITCHED BLOCK WALL",
    "SHARP PIN HAZARD", "PATCHWORK EXIT GOAL", "HAZARD + GOAL OVERLAP",
    "PRESSURE BUTTON PLATE", "GATE CONTROLLED BY DOOR",
    "PUSHES RIGHT ON BELT", "PUSHES LEFT ON BELT",
    "PUSHES UP ON BELT", "PUSHES DOWN ON BELT",
    "WARPS TO MATCHING A", "WARPS TO MATCHING B",
    "SLIDE UNTIL STOPPED",
    "ALLOWS MOVING RIGHT", "ALLOWS MOVING LEFT",
    "ALLOWS MOVING UP", "ALLOWS MOVING DOWN",
    "BOUNCES 2 TILES FORWARD",
    "UNLOCKS CORAL LOCK A", "NEEDS KEY A OR BURN",
    "UNLOCKS TEAL LOCK B", "NEEDS KEY B OR BURN",
    "SPIKE FLIPS ON TOGGLE", "DOOR FLIPS ON TOGGLE",
    "BREAKS ON PUSH OR BURN", "STICKS PLAYER 1 STEP",
    "DISPLAYS OUTPUT BIT/VAL", "TOGGLES INPUT VALUE",
    "DATA RIBBON MARKER", "BURNABLE SPARK THREAD",
    "OPENS ON TICK CYCLE",
};

char board_tile_ascii(TileKind t) {
    switch (t) {
        case TILE_VOID:         return ' ';
        case TILE_FLOOR:        return '.';
        case TILE_WALL:         return '#';
        case TILE_SPIKE:        return '^';
        case TILE_GOAL:         return 'G';
        case TILE_SPIKE_GOAL:   return 'X';
        case TILE_PLATE:        return 'o';
        case TILE_DOOR:         return 'D';
        case TILE_BELT_R:       return '>';
        case TILE_BELT_L:       return '<';
        case TILE_BELT_U:       return 'U';
        case TILE_BELT_D:       return 'V';
        case TILE_PORTAL_A:     return 'a';
        case TILE_PORTAL_B:     return 'b';
        case TILE_ICE:          return 'I';
        case TILE_ONEWAY_R:     return 'r';
        case TILE_ONEWAY_L:     return 'l';
        case TILE_ONEWAY_U:     return 'u';
        case TILE_ONEWAY_D:     return 'd';
        case TILE_SPRING:       return 'S';
        case TILE_KEY_A:        return 'k';
        case TILE_LOCK_A:       return 'L';
        case TILE_KEY_B:        return 'q';
        case TILE_LOCK_B:       return 'Q';
        case TILE_TOGGLE_SPIKE: return 't';
        case TILE_TOGGLE_DOOR:  return 'T';
        case TILE_CRATE:        return 'C';
        case TILE_JAM:          return 'J';
        case TILE_LAMP:         return '*';
        case TILE_SWITCH:       return '?';
        case TILE_TAPE_TILE:    return '=';
        case TILE_FUSE:         return 'f';
        case TILE_TIMED_DOOR:   return 'M';
        default:                return '.';
    }
}

const char *board_tile_name(TileKind t) {
    return (uint32_t)t < TILE_COUNT ? k_tile_names[t] : "?";
}

const char *board_tile_desc(TileKind t) {
    return (uint32_t)t < TILE_COUNT ? k_tile_descs[t] : "";
}

void board_clear(BoardState *b, uint8_t w, uint8_t h) {
    memset(b, 0, sizeof(*b));
    if (w > BOARD_MAX_W) w = BOARD_MAX_W;
    if (h > BOARD_MAX_H) h = BOARD_MAX_H;
    b->w = w;
    b->h = h;
    b->face_x = 1;
    b->face_y = 0;
    b->status = STATUS_PLAYING;
    for (uint32_t i = 0u; i < (uint32_t)w * (uint32_t)h; ++i) {
        b->tiles[i] = TILE_VOID;
    }
}

void board_rebuild_bitboards(BoardState *b) {
    b->bb_wall   = bbits_zero();
    b->bb_spike  = bbits_zero();
    b->bb_goal   = bbits_zero();
    b->bb_plate  = bbits_zero();
    b->bb_door   = bbits_zero();
    b->bb_portal = bbits_zero();
    b->bb_lamp   = bbits_zero();
    b->bb_toggle = bbits_zero();
    b->bb_ice    = bbits_zero();
    b->bb_jam    = bbits_zero();
    b->num_lamps = 0u;
    b->num_switches = 0u;

    uint32_t n = (uint32_t)b->w * (uint32_t)b->h;
    for (uint32_t i = 0u; i < n; ++i) {
        switch ((TileKind)b->tiles[i]) {
            case TILE_WALL:         bbits_set(&b->bb_wall, i); break;
            case TILE_SPIKE:        bbits_set(&b->bb_spike, i); break;
            case TILE_GOAL:         bbits_set(&b->bb_goal, i); break;
            case TILE_SPIKE_GOAL:   bbits_set(&b->bb_spike, i); bbits_set(&b->bb_goal, i); break;
            case TILE_PLATE:        bbits_set(&b->bb_plate, i); break;
            case TILE_DOOR:
            case TILE_TIMED_DOOR:   bbits_set(&b->bb_door, i); break;
            case TILE_PORTAL_A:
            case TILE_PORTAL_B:     bbits_set(&b->bb_portal, i); break;
            case TILE_LAMP:
                bbits_set(&b->bb_lamp, i);
                if (b->num_lamps < BOARD_MAX_LAMPS) b->num_lamps++;
                break;
            case TILE_SWITCH:
                if (b->num_switches < BOARD_MAX_SWITCHES) b->num_switches++;
                break;
            case TILE_TOGGLE_SPIKE:
            case TILE_TOGGLE_DOOR:  bbits_set(&b->bb_toggle, i); break;
            case TILE_ICE:          bbits_set(&b->bb_ice, i); break;
            case TILE_JAM:          bbits_set(&b->bb_jam, i); break;
            default: break;
        }
    }
}

bool board_load_ascii(BoardState *b, uint8_t w, uint8_t h, const char *const *rows) {
    if (!b || !rows || w == 0u || h == 0u || w > BOARD_MAX_W || h > BOARD_MAX_H) return false;
    board_clear(b, w, h);

    for (uint8_t y = 0u; y < h; ++y) {
        const char *row = rows[y];
        if (!row) continue;
        for (uint8_t x = 0u; x < w; ++x) {
            char c = row[x];
            if (!c) break;
            uint8_t t = TILE_FLOOR;
            switch (c) {
                case ' ': t = TILE_VOID; break;
                case '.': t = TILE_FLOOR; break;
                case '#': t = TILE_WALL; break;
                case '^': t = TILE_SPIKE; break;
                case 'G': t = TILE_GOAL; break;
                case 'X': t = TILE_SPIKE_GOAL; break;
                case 'o': t = TILE_PLATE; break;
                case 'D': t = TILE_DOOR; break;
                case '>': t = TILE_BELT_R; break;
                case '<': t = TILE_BELT_L; break;
                case 'U': t = TILE_BELT_U; break;
                case 'V': t = TILE_BELT_D; break;
                case 'a': t = TILE_PORTAL_A; break;
                case 'b': t = TILE_PORTAL_B; break;
                case 'I': t = TILE_ICE; break;
                case 'r': t = TILE_ONEWAY_R; break;
                case 'l': t = TILE_ONEWAY_L; break;
                case 'u': t = TILE_ONEWAY_U; break;
                case 'd': t = TILE_ONEWAY_D; break;
                case 'S': t = TILE_SPRING; break;
                case 'k': t = TILE_KEY_A; break;
                case 'L': t = TILE_LOCK_A; break;
                case 'q': t = TILE_KEY_B; break;
                case 'Q': t = TILE_LOCK_B; break;
                case 't': t = TILE_TOGGLE_SPIKE; break;
                case 'T': t = TILE_TOGGLE_DOOR; break;
                case 'C': t = TILE_CRATE; break;
                case 'J': t = TILE_JAM; break;
                case '*': t = TILE_LAMP; break;
                case '?': t = TILE_SWITCH; break;
                case '=': t = TILE_TAPE_TILE; break;
                case 'f': t = TILE_FUSE; break;
                case 'M': t = TILE_TIMED_DOOR; break;
                case 'P':
                    t = TILE_FLOOR;
                    b->px = (int8_t)x;
                    b->py = (int8_t)y;
                    break;
                case 'B':
                    t = TILE_FLOOR;
                    if (b->num_boxes < BOARD_MAX_BOXES) {
                        b->box_x[b->num_boxes] = (int8_t)x;
                        b->box_y[b->num_boxes] = (int8_t)y;
                        b->box_val[b->num_boxes] = (uint8_t)(b->num_boxes + 1u);
                        b->num_boxes++;
                    }
                    break;
                default:
                    if (c >= '1' && c <= '8') {
                        t = TILE_FLOOR;
                        if (b->num_boxes < BOARD_MAX_BOXES) {
                            b->box_x[b->num_boxes] = (int8_t)x;
                            b->box_y[b->num_boxes] = (int8_t)y;
                            b->box_val[b->num_boxes] = (uint8_t)(c - '0');
                            b->num_boxes++;
                        }
                    } else {
                        t = TILE_FLOOR;
                    }
                    break;
            }
            b->tiles[y * w + x] = t;
        }
    }
    board_rebuild_bitboards(b);
    return true;
}

uint8_t board_tile_at(const BoardState *b, int x, int y) {
    if (x < 0 || y < 0 || x >= (int)b->w || y >= (int)b->h) return TILE_WALL;
    uint32_t idx = (uint32_t)y * (uint32_t)b->w + (uint32_t)x;
    uint8_t t = b->tiles[idx];
    if (bbits_test(b->consumed, idx)) {
        if (t == TILE_CRATE || t == TILE_KEY_A || t == TILE_KEY_B ||
            t == TILE_LOCK_A || t == TILE_LOCK_B || t == TILE_FUSE) {
            return TILE_FLOOR;
        }
    }
    return t;
}

int board_box_at(const BoardState *b, int x, int y) {
    for (uint8_t i = 0u; i < b->num_boxes; ++i) {
        if (b->box_x[i] == x && b->box_y[i] == y) return (int)i;
    }
    return -1;
}

static bool oneway_blocks(uint8_t t, int8_t dx, int8_t dy) {
    if (t == TILE_ONEWAY_R && dx < 0) return true;
    if (t == TILE_ONEWAY_L && dx > 0) return true;
    if (t == TILE_ONEWAY_U && dy > 0) return true;
    if (t == TILE_ONEWAY_D && dy < 0) return true;
    return false;
}

bool board_is_solid_for_box(const BoardState *b, int x, int y) {
    uint8_t t = board_tile_at(b, x, y);
    if (t == TILE_VOID || t == TILE_WALL || t == TILE_CRATE) return true;
    if (t == TILE_DOOR && !b->door_open) return true;
    if (t == TILE_TOGGLE_DOOR && !b->toggle_state) return true;
    if (t == TILE_TIMED_DOOR && !b->timed_open) return true;
    if (t == TILE_LOCK_A || t == TILE_LOCK_B) return true;
    return false;
}

bool board_is_solid(const BoardState *b, int x, int y) {
    uint8_t t = board_tile_at(b, x, y);
    if (x < 0 || y < 0 || x >= (int)b->w || y >= (int)b->h) return true;
    if (t == TILE_VOID) return true;
    if (b->phase_ghost) return false; /* PHASE lets Pip walk through walls/doors/crates! */
    if (t == TILE_WALL || t == TILE_CRATE) return true;
    if (t == TILE_DOOR && !b->door_open) return true;
    if (t == TILE_TOGGLE_DOOR && !b->toggle_state) return true;
    if (t == TILE_TIMED_DOOR && !b->timed_open) return true;
    if (t == TILE_LOCK_A && !(b->keys_mask & 1u)) return true;
    if (t == TILE_LOCK_B && !(b->keys_mask & 2u)) return true;
    return false;
}

bool board_is_spike_active(const BoardState *b, int x, int y) {
    uint8_t t = board_tile_at(b, x, y);
    if (t == TILE_SPIKE || t == TILE_SPIKE_GOAL) return true;
    if (t == TILE_TOGGLE_SPIKE && !b->toggle_state) return true;
    return false;
}

bool board_is_goal_tile(const BoardState *b, int x, int y) {
    uint8_t t = board_tile_at(b, x, y);
    return t == TILE_GOAL || t == TILE_SPIKE_GOAL;
}

bool board_any_plate_pressed(const BoardState *b) {
    if (board_tile_at(b, b->px, b->py) == TILE_PLATE) return true;
    for (uint8_t i = 0u; i < b->num_boxes; ++i) {
        if (board_tile_at(b, b->box_x[i], b->box_y[i]) == TILE_PLATE) return true;
    }
    return false;
}

uint32_t board_plate_mask(const BoardState *b) {
    uint32_t mask = 0u;
    uint32_t bit = 0u;
    for (uint8_t y = 0u; y < b->h; ++y) {
        for (uint8_t x = 0u; x < b->w; ++x) {
            if (b->tiles[y * b->w + x] == TILE_PLATE) {
                bool on = (b->px == (int8_t)x && b->py == (int8_t)y) || board_box_at(b, x, y) >= 0;
                if (on && bit < 32u) mask |= (1u << bit);
                bit++;
            }
        }
    }
    return mask;
}

uint32_t board_pressed_plate_count(const BoardState *b) {
    uint32_t m = board_plate_mask(b);
    uint32_t c = 0u;
    while (m) { c += (m & 1u); m >>= 1u; }
    return c;
}

bool board_box_adjacent(const BoardState *b) {
    static const int8_t dx[4] = { 1, -1, 0, 0 };
    static const int8_t dy[4] = { 0, 0, 1, -1 };
    for (int i = 0; i < 4; ++i) {
        if (board_box_at(b, b->px + dx[i], b->py + dy[i]) >= 0) return true;
    }
    return false;
}

bool board_wall_ahead(const BoardState *b) {
    return board_is_solid(b, b->px + b->face_x, b->py + b->face_y);
}

void board_begin_tick(BoardState *b, int8_t dx, int8_t dy, uint32_t tick_num) {
    b->in_dx = dx;
    b->in_dy = dy;
    if (dx || dy) {
        b->face_x = dx;
        b->face_y = dy;
    }
    b->tick_parity ^= 1u;
    b->freeze_next = 0u;
    b->clone_next = 0u;
    b->moved_this_tick = 0u;
    b->pushed_this_tick = 0u;
    b->bumped_this_tick = 0u;
    b->did_twice_move = 0u;
    b->hit_hazard_this_tick = 0u;
    b->box_moved_this_tick = 0u;
    b->door_opened_this_tick = 0u;
    b->teleported_this_tick = 0u;
    b->spring_used_this_tick = 0u;
    b->burned_this_tick = 0u;
    if (b->timed_period > 0u) {
        b->timed_open = ((tick_num / b->timed_period) & 1u) ? 1u : 0u;
    }
}

void board_end_tick(BoardState *b) {
    b->clone_next = 0u;
    b->freeze_next = 0u;
}

static void on_enter_tile(BoardState *b, int x, int y) {
    uint32_t idx = (uint32_t)y * (uint32_t)b->w + (uint32_t)x;
    uint8_t t = board_tile_at(b, x, y);
    if (t == TILE_KEY_A) {
        b->keys_mask |= 1u;
        bbits_set(&b->consumed, idx);
    } else if (t == TILE_KEY_B) {
        b->keys_mask |= 2u;
        bbits_set(&b->consumed, idx);
    } else if (t == TILE_LOCK_A && (b->keys_mask & 1u)) {
        b->keys_mask &= (uint8_t)~1u;
        bbits_set(&b->consumed, idx);
    } else if (t == TILE_LOCK_B && (b->keys_mask & 2u)) {
        b->keys_mask &= (uint8_t)~2u;
        bbits_set(&b->consumed, idx);
    } else if (t == TILE_SWITCH) {
        /* Flip switch bit corresponding to its scan order. */
        uint32_t sidx = 0u;
        for (uint8_t yy = 0u; yy < b->h; ++yy) {
            for (uint8_t xx = 0u; xx < b->w; ++xx) {
                if (b->tiles[yy * b->w + xx] == TILE_SWITCH) {
                    if (xx == (uint8_t)x && yy == (uint8_t)y && sidx < BOARD_MAX_SWITCHES) {
                        b->switch_mask ^= (uint16_t)(1u << sidx);
                        b->switches_val[sidx] ^= 1u;
                    }
                    sidx++;
                }
            }
        }
    }
}

bool board_action_move(BoardState *b, int8_t dx, int8_t dy) {
    if (dx == 0 && dy == 0) return false;
    uint8_t cur_t = board_tile_at(b, b->px, b->py);
    if (cur_t == TILE_JAM && !b->moved_this_tick) {
        /* Sticky jam absorbs first move attempt, then lets next tick pull free. */
        b->bumped_this_tick = 1u;
        b->bumped_dx = (uint8_t)(int8_t)dx;
        b->bumped_dy = (uint8_t)(int8_t)dy;
        b->moved_this_tick = 1u;
        return false;
    }

    int nx = b->px + dx;
    int ny = b->py + dy;
    uint8_t dst_t = board_tile_at(b, nx, ny);
    if (oneway_blocks(dst_t, dx, dy) && !b->phase_ghost) {
        b->bumped_this_tick = 1u;
        b->bumped_dx = (uint8_t)dx;
        b->bumped_dy = (uint8_t)dy;
        return false;
    }
    if (board_is_solid(b, nx, ny)) {
        b->bumped_this_tick = 1u;
        b->bumped_dx = (uint8_t)dx;
        b->bumped_dy = (uint8_t)dy;
        return false;
    }
    int bi = board_box_at(b, nx, ny);
    if (bi >= 0 && !b->phase_ghost) {
        int bx = nx + dx;
        int by = ny + dy;
        if (board_is_solid_for_box(b, bx, by) || board_box_at(b, bx, by) >= 0) {
            /* Breakable crate? Not a box; normal box is blocked. */
            b->bumped_this_tick = 1u;
            b->bumped_dx = (uint8_t)dx;
            b->bumped_dy = (uint8_t)dy;
            return false;
        }
        b->box_x[bi] = (int8_t)bx;
        b->box_y[bi] = (int8_t)by;
        b->pushed_this_tick = 1u;
        b->box_moved_this_tick = 1u;
    }

    b->px = (int8_t)nx;
    b->py = (int8_t)ny;
    b->moved_this_tick = 1u;
    on_enter_tile(b, b->px, b->py);

    /* Ice slides until non-ice or obstacle (bounded to max board dim). */
    for (int step = 0; step < (int)(BOARD_MAX_W + BOARD_MAX_H); ++step) {
        if (board_tile_at(b, b->px, b->py) != TILE_ICE) break;
        int sx = b->px + dx;
        int sy = b->py + dy;
        if (board_is_solid(b, sx, sy) || (board_box_at(b, sx, sy) >= 0 && !b->phase_ghost)) break;
        b->px = (int8_t)sx;
        b->py = (int8_t)sy;
        on_enter_tile(b, b->px, b->py);
    }

    /* Spring bounces 1 extra tile in facing direction. */
    if (board_tile_at(b, b->px, b->py) == TILE_SPRING) {
        int sx = b->px + dx;
        int sy = b->py + dy;
        if (!board_is_solid(b, sx, sy) && (board_box_at(b, sx, sy) < 0 || b->phase_ghost)) {
            b->px = (int8_t)sx;
            b->py = (int8_t)sy;
            b->spring_used_this_tick = 1u;
            on_enter_tile(b, b->px, b->py);
        }
    }
    return true;
}

void board_action_belt(BoardState *b) {
    if (b->freeze_next) {
        b->freeze_next = 0u;
        return;
    }
    uint8_t t = board_tile_at(b, b->px, b->py);
    int8_t bdx = 0, bdy = 0;
    if (t == TILE_BELT_R) bdx = 1;
    else if (t == TILE_BELT_L) bdx = -1;
    else if (t == TILE_BELT_U) bdy = -1;
    else if (t == TILE_BELT_D) bdy = 1;
    if (bdx || bdy) {
        int nx = b->px + bdx;
        int ny = b->py + bdy;
        if (!board_is_solid(b, nx, ny) && (board_box_at(b, nx, ny) < 0 || b->phase_ghost)) {
            b->px = (int8_t)nx;
            b->py = (int8_t)ny;
            b->moved_this_tick = 1u;
            on_enter_tile(b, b->px, b->py);
        }
    }
    for (uint8_t i = 0u; i < b->num_boxes; ++i) {
        uint8_t bt = board_tile_at(b, b->box_x[i], b->box_y[i]);
        int8_t x = 0, y = 0;
        if (bt == TILE_BELT_R) x = 1;
        else if (bt == TILE_BELT_L) x = -1;
        else if (bt == TILE_BELT_U) y = -1;
        else if (bt == TILE_BELT_D) y = 1;
        if (x || y) {
            int nx = b->box_x[i] + x;
            int ny = b->box_y[i] + y;
            if (!board_is_solid_for_box(b, nx, ny) &&
                board_box_at(b, nx, ny) < 0 &&
                !(b->px == nx && b->py == ny)) {
                b->box_x[i] = (int8_t)nx;
                b->box_y[i] = (int8_t)ny;
                b->box_moved_this_tick = 1u;
            }
        }
    }
}

void board_action_door(BoardState *b, bool latch_cache) {
    bool prev = b->door_open != 0u;
    bool pressed = board_any_plate_pressed(b);
    if (latch_cache) {
        b->door_open = (b->door_open || pressed) ? 1u : 0u;
        if (b->door_open) b->door_latched = 1u;
    } else {
        b->door_open = pressed ? 1u : 0u;
        b->door_latched = 0u;
    }
    if (b->door_open && !prev) b->door_opened_this_tick = 1u;
}

bool board_action_spike(BoardState *b) {
    if (b->freeze_next) {
        b->freeze_next = 0u;
        return false;
    }
    if (board_is_spike_active(b, b->px, b->py)) {
        b->status = STATUS_DEAD;
        b->hit_hazard_this_tick = 1u;
        return true;
    }
    return false;
}

bool board_action_goal(BoardState *b) {
    if (board_is_goal_tile(b, b->px, b->py)) {
        b->status = STATUS_WON;
        return true;
    }
    return false;
}

bool board_action_swap(BoardState *b) {
    static const int8_t dxs[4] = { 1, 0, -1, 0 };
    static const int8_t dys[4] = { 0, 1, 0, -1 };
    /* Prefer facing direction first. */
    int bi = board_box_at(b, b->px + b->face_x, b->py + b->face_y);
    if (bi < 0) {
        for (int i = 0; i < 4; ++i) {
            bi = board_box_at(b, b->px + dxs[i], b->py + dys[i]);
            if (bi >= 0) break;
        }
    }
    if (bi < 0) return false;
    int8_t tx = b->px, ty = b->py;
    b->px = b->box_x[bi];
    b->py = b->box_y[bi];
    b->box_x[bi] = tx;
    b->box_y[bi] = ty;
    b->moved_this_tick = 1u;
    b->box_moved_this_tick = 1u;
    return true;
}

uint8_t board_action_push(BoardState *b) {
    static const int8_t dxs[4] = { 1, -1, 0, 0 };
    static const int8_t dys[4] = { 0, 0, 1, -1 };
    uint8_t moved = 0u;
    for (int i = 0; i < 4; ++i) {
        int bi = board_box_at(b, b->px + dxs[i], b->py + dys[i]);
        if (bi >= 0) {
            int nx = b->box_x[bi] + dxs[i];
            int ny = b->box_y[bi] + dys[i];
            if (!board_is_solid_for_box(b, nx, ny) && board_box_at(b, nx, ny) < 0) {
                b->box_x[bi] = (int8_t)nx;
                b->box_y[bi] = (int8_t)ny;
                b->box_moved_this_tick = 1u;
                moved++;
            }
        }
    }
    return moved;
}

bool board_action_pull(BoardState *b) {
    /* Pull the box in front of the player 1 tile towards player (player steps back if clear). */
    int fx = b->px + b->face_x;
    int fy = b->py + b->face_y;
    int bi = board_box_at(b, fx, fy);
    if (bi < 0) return false;
    int bx = b->px - b->face_x;
    int by = b->py - b->face_y;
    if (board_is_solid(b, bx, by) || board_box_at(b, bx, by) >= 0) return false;
    int8_t old_px = b->px, old_py = b->py;
    b->px = (int8_t)bx;
    b->py = (int8_t)by;
    b->box_x[bi] = old_px;
    b->box_y[bi] = old_py;
    b->moved_this_tick = 1u;
    b->box_moved_this_tick = 1u;
    return true;
}

void board_action_rotate(BoardState *b, bool ccw) {
    int8_t fx = b->face_x, fy = b->face_y;
    if (ccw) {
        b->face_x = fy;
        b->face_y = (int8_t)(-fx);
    } else {
        b->face_x = (int8_t)(-fy);
        b->face_y = fx;
    }
}

bool board_action_teleport(BoardState *b) {
    uint8_t cur = board_tile_at(b, b->px, b->py);
    if (cur != TILE_PORTAL_A && cur != TILE_PORTAL_B) return false;
    for (uint8_t y = 0u; y < b->h; ++y) {
        for (uint8_t x = 0u; x < b->w; ++x) {
            if (x == (uint8_t)b->px && y == (uint8_t)b->py) continue;
            if (board_tile_at(b, x, y) == cur && board_box_at(b, x, y) < 0) {
                b->px = (int8_t)x;
                b->py = (int8_t)y;
                b->teleported_this_tick = 1u;
                b->moved_this_tick = 1u;
                return true;
            }
        }
    }
    return false;
}

void board_action_phase(BoardState *b) {
    b->phase_ghost ^= 1u;
}

bool board_action_launch(BoardState *b) {
    int8_t dx = b->face_x, dy = b->face_y;
    if (dx == 0 && dy == 0) dx = 1;
    int tx = b->px + dx * 2;
    int ty = b->py + dy * 2;
    if (!board_is_solid(b, tx, ty) && (board_box_at(b, tx, ty) < 0 || b->phase_ghost)) {
        b->px = (int8_t)tx;
        b->py = (int8_t)ty;
        b->spring_used_this_tick = 1u;
        b->moved_this_tick = 1u;
        on_enter_tile(b, b->px, b->py);
        return true;
    }
    /* Fallback 1 tile if 2 tiles is blocked */
    int tx1 = b->px + dx;
    int ty1 = b->py + dy;
    if (!board_is_solid(b, tx1, ty1) && (board_box_at(b, tx1, ty1) < 0 || b->phase_ghost)) {
        b->px = (int8_t)tx1;
        b->py = (int8_t)ty1;
        b->spring_used_this_tick = 1u;
        b->moved_this_tick = 1u;
        on_enter_tile(b, b->px, b->py);
        return true;
    }
    return false;
}

bool board_action_burn(BoardState *b) {
    static const int8_t dxs[5] = { 0, 1, -1, 0, 0 };
    static const int8_t dys[5] = { 0, 0, 0, 1, -1 };
    for (int i = 0; i < 5; ++i) {
        int x = b->px + dxs[i];
        int y = b->py + dys[i];
        if (x < 0 || y < 0 || x >= (int)b->w || y >= (int)b->h) continue;
        uint8_t t = board_tile_at(b, x, y);
        if (t == TILE_FUSE || t == TILE_CRATE || t == TILE_LOCK_A || t == TILE_LOCK_B) {
            uint32_t idx = (uint32_t)y * (uint32_t)b->w + (uint32_t)x;
            bbits_set(&b->consumed, idx);
            b->burned_this_tick = 1u;
            return true;
        }
    }
    return false;
}

void board_action_toggle(BoardState *b) {
    b->toggle_state ^= 1u;
}

void board_action_freeze(BoardState *b) {
    b->freeze_next = 1u;
}

BoardKey board_pack_key(const BoardState *b, const uint8_t *rules, uint8_t num_rules) {
    /* Mix exact dynamic board state + program order into a 128-bit collision-free key. */
    uint64_t h1 = UINT64_C(0xCBF29CE484222325);
    uint64_t h2 = UINT64_C(0x9E3779B97F4A7C15);

    uint64_t s0 = ((uint64_t)(uint8_t)b->px)
                | ((uint64_t)(uint8_t)b->py << 8)
                | ((uint64_t)(b->door_open & 1u) << 16)
                | ((uint64_t)(b->door_latched & 1u) << 17)
                | ((uint64_t)(b->toggle_state & 1u) << 18)
                | ((uint64_t)(b->phase_ghost & 1u) << 19)
                | ((uint64_t)(b->keys_mask & 3u) << 20)
                | ((uint64_t)(b->timed_open & 1u) << 22)
                | ((uint64_t)(b->status & 3u) << 24)
                | ((uint64_t)b->num_boxes << 28)
                | ((uint64_t)(uint8_t)(b->face_x + 2) << 32)
                | ((uint64_t)(uint8_t)(b->face_y + 2) << 36);
    h1 = mu_hash_u64(h1 ^ s0, UINT64_C(0xA0761D6478BD642F));
    h2 = mu_hash_u64(h2 ^ s0, UINT64_C(0xE7037ED1A0B428DB));

    for (uint8_t i = 0u; i < b->num_boxes; ++i) {
        uint64_t bx = ((uint64_t)(uint8_t)b->box_x[i]) | ((uint64_t)(uint8_t)b->box_y[i] << 8) | ((uint64_t)i << 16);
        h1 = mu_hash_u64(h1 ^ bx, UINT64_C(0x8EBC6AF09C88C6E3));
        h2 = mu_hash_u64(h2 ^ (bx * 31u), UINT64_C(0x589965CC75374CC3));
    }

    h1 ^= b->consumed.lo;
    h2 ^= b->consumed.hi;

    if (rules && num_rules > 0u) {
        uint64_t rpack = 0u;
        for (uint8_t i = 0u; i < num_rules; ++i) {
            rpack = rpack * 131u + (uint64_t)(rules[i] + 1u);
            if ((i & 7u) == 7u || i + 1u == num_rules) {
                h1 = mu_hash_u64(h1 ^ rpack, UINT64_C(0x1D8E4E27C47D124F));
                h2 = mu_hash_u64(h2 ^ (rpack + i), UINT64_C(0x517CC1B727220A95));
                rpack = 0u;
            }
        }
    }

    BoardKey k = { h1, h2 };
    return k;
}

uint64_t board_hash_state(const BoardState *b, const uint8_t *rules, uint8_t num_rules) {
    BoardKey k = board_pack_key(b, rules, num_rules);
    return mu_hash_u64(k.lo ^ (k.hi * UINT64_C(0x9E3779B97F4A7C15)), UINT64_C(0xBF58476D1CE4E5B9));
}
