#ifndef PATCH_BOARD_H
#define PATCH_BOARD_H

/* Pure-C99 board representation with 128-bit bitboards (12x8 = 96 tiles) and
 * compact POD packing for fast solver keys, replay snapshots, and undo. */

#include <stdbool.h>
#include <stdint.h>

#define BOARD_MAX_W          12u
#define BOARD_MAX_H          8u
#define BOARD_MAX_TILES      (BOARD_MAX_W * BOARD_MAX_H)
#define BOARD_MAX_BOXES      8u
#define BOARD_MAX_LAMPS      16u
#define BOARD_MAX_SWITCHES   16u
#define BOARD_MAX_PORTALS    4u

/* Every tile family from plan.md §4.6 — unique silhouette & sound per kind. */
typedef enum TileKind {
    /* Existing core */
    TILE_VOID        = 0,
    TILE_FLOOR       = 1,
    TILE_WALL        = 2,
    TILE_SPIKE       = 3,
    TILE_GOAL        = 4,
    TILE_SPIKE_GOAL  = 5,
    TILE_PLATE       = 6,
    TILE_DOOR        = 7,
    TILE_BELT_R      = 8,
    TILE_BELT_L      = 9,
    TILE_BELT_U      = 10,
    TILE_BELT_D      = 11,
    /* Movement */
    TILE_PORTAL_A    = 12,
    TILE_PORTAL_B    = 13,
    TILE_ICE         = 14,
    TILE_ONEWAY_R    = 15,
    TILE_ONEWAY_L    = 16,
    TILE_ONEWAY_U    = 17,
    TILE_ONEWAY_D    = 18,
    TILE_SPRING      = 19,
    /* State */
    TILE_KEY_A       = 20,
    TILE_LOCK_A      = 21,
    TILE_KEY_B       = 22,
    TILE_LOCK_B      = 23,
    TILE_TOGGLE_SPIKE= 24,
    TILE_TOGGLE_DOOR = 25,
    TILE_CRATE       = 26,
    TILE_JAM         = 27,
    /* Data */
    TILE_LAMP        = 28,
    TILE_SWITCH      = 29,
    TILE_TAPE_TILE   = 30,
    /* Time */
    TILE_FUSE        = 31,
    TILE_TIMED_DOOR  = 32,
    TILE_COUNT       = 33
} TileKind;

/* 128-bit bitset covering all 96 cells (lo: 0..63, hi: 64..95). */
typedef struct BoardBits {
    uint64_t lo;
    uint64_t hi;
} BoardBits;

static inline BoardBits bbits_zero(void) {
    BoardBits b = { 0u, 0u };
    return b;
}

static inline void bbits_set(BoardBits *b, uint32_t idx) {
    if (idx < 64u) b->lo |= (UINT64_C(1) << idx);
    else if (idx < 128u) b->hi |= (UINT64_C(1) << (idx - 64u));
}

static inline void bbits_clr(BoardBits *b, uint32_t idx) {
    if (idx < 64u) b->lo &= ~(UINT64_C(1) << idx);
    else if (idx < 128u) b->hi &= ~(UINT64_C(1) << (idx - 64u));
}

static inline bool bbits_test(BoardBits b, uint32_t idx) {
    if (idx < 64u) return (b.lo & (UINT64_C(1) << idx)) != 0u;
    if (idx < 128u) return (b.hi & (UINT64_C(1) << (idx - 64u))) != 0u;
    return false;
}

typedef enum GameStatus {
    STATUS_PLAYING = 0,
    STATUS_DEAD    = 1,
    STATUS_WON     = 2
} GameStatus;

/* POD board state — trivially copyable for undo, solver BFS, and replay. */
typedef struct BoardState {
    uint8_t   w, h;
    uint8_t   tiles[BOARD_MAX_TILES];

    /* Bitboards rebuilt on load for fast queries & solver keys. */
    BoardBits bb_wall;
    BoardBits bb_spike;
    BoardBits bb_goal;
    BoardBits bb_plate;
    BoardBits bb_door;
    BoardBits bb_portal;
    BoardBits bb_lamp;
    BoardBits bb_toggle;
    BoardBits bb_ice;
    BoardBits bb_jam;

    /* Dynamic tile overrides (broken crates, picked keys, burned fuses). */
    BoardBits consumed;

    /* Entities */
    int8_t    px, py;
    int8_t    face_x, face_y;
    int8_t    in_dx, in_dy;     /* Current tick input direction */
    uint8_t   num_boxes;
    int8_t    box_x[BOARD_MAX_BOXES];
    int8_t    box_y[BOARD_MAX_BOXES];
    uint8_t   box_val[BOARD_MAX_BOXES]; /* Numbered boxes for data puzzles */

    /* Room state flags */
    uint8_t   door_open;
    uint8_t   door_latched;
    uint8_t   keys_mask;        /* bit0=KEY_A, bit1=KEY_B */
    uint8_t   toggle_state;     /* 0/1 flips TOGGLE_SPIKE & TOGGLE_DOOR */
    uint8_t   phase_ghost;      /* 1 = walk through boxes/walls (PHASE) */
    uint8_t   freeze_next;      /* 1 = skip next BELT/hazard (FREEZE) */
    uint8_t   clone_next;       /* 1 = repeat next world chip via echo */
    uint8_t   tick_parity;      /* flips every tick */
    uint8_t   timed_period;     /* 0 = disabled, else timed door toggles every N ticks */
    uint8_t   timed_open;       /* 1 = timed doors open */
    uint8_t   status;           /* GameStatus */
    uint8_t   moved_this_tick;
    uint8_t   pushed_this_tick;
    uint8_t   bumped_this_tick;
    uint8_t   bumped_dx, bumped_dy;
    uint8_t   did_twice_move;
    uint8_t   hit_hazard_this_tick;
    uint8_t   box_moved_this_tick;
    uint8_t   door_opened_this_tick;
    uint8_t   teleported_this_tick;
    uint8_t   spring_used_this_tick;
    uint8_t   burned_this_tick;

    /* Data I/O */
    uint8_t   num_lamps;
    uint8_t   num_switches;
    uint16_t  lamp_mask;        /* lit output lamps bitmask */
    uint16_t  switch_mask;      /* active input switches bitmask */
    uint32_t  lamps_val[BOARD_MAX_LAMPS];
    uint32_t  switches_val[BOARD_MAX_SWITCHES];
} BoardState;

/* Compact 128-bit solver key (lo, hi) hashed into mu_swiss_map. */
typedef struct BoardKey {
    uint64_t lo;
    uint64_t hi;
} BoardKey;

void     board_clear(BoardState *b, uint8_t w, uint8_t h);
void     board_rebuild_bitboards(BoardState *b);
bool     board_load_ascii(BoardState *b, uint8_t w, uint8_t h, const char *const *rows);
uint8_t  board_tile_at(const BoardState *b, int x, int y);
int      board_box_at(const BoardState *b, int x, int y);
bool     board_is_solid(const BoardState *b, int x, int y);
bool     board_is_solid_for_box(const BoardState *b, int x, int y);
bool     board_is_spike_active(const BoardState *b, int x, int y);
bool     board_is_goal_tile(const BoardState *b, int x, int y);
bool     board_any_plate_pressed(const BoardState *b);
bool     board_box_adjacent(const BoardState *b);
bool     board_wall_ahead(const BoardState *b);
uint32_t board_plate_mask(const BoardState *b);
uint32_t board_pressed_plate_count(const BoardState *b);

void     board_begin_tick(BoardState *b, int8_t dx, int8_t dy, uint32_t tick_num);
void     board_end_tick(BoardState *b);

/* World chip actions (shared by VM, solver, and Stitchbook demos). */
bool     board_action_move(BoardState *b, int8_t dx, int8_t dy);
void     board_action_belt(BoardState *b);
void     board_action_door(BoardState *b, bool latch_cache);
bool     board_action_spike(BoardState *b);
bool     board_action_goal(BoardState *b);
bool     board_action_swap(BoardState *b);
uint8_t  board_action_push(BoardState *b);
bool     board_action_pull(BoardState *b);
void     board_action_rotate(BoardState *b, bool ccw);
bool     board_action_teleport(BoardState *b);
void     board_action_phase(BoardState *b);
bool     board_action_launch(BoardState *b);
bool     board_action_burn(BoardState *b);
void     board_action_toggle(BoardState *b);
void     board_action_freeze(BoardState *b);

uint64_t board_hash_state(const BoardState *b, const uint8_t *rules, uint8_t num_rules);
BoardKey board_pack_key(const BoardState *b, const uint8_t *rules, uint8_t num_rules);
char     board_tile_ascii(TileKind t);
const char *board_tile_name(TileKind t);
const char *board_tile_desc(TileKind t);

#endif
