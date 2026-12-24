#ifndef PATCH_APP_H
#define PATCH_APP_H

#include "board.h"
#include "chapters.h"
#include "gen.h"
#include "progress.h"
#include "puzzles.h"
#include "rules.h"
#include "solver.h"
#include "vm.h"
#include <stdbool.h>
#include <stdint.h>

#define PATCH_MAX_W          BOARD_MAX_W
#define PATCH_MAX_H          BOARD_MAX_H
#define PATCH_MAX_RULES      PATCH_MAX_PROGRAM
#define PATCH_MAX_LEVELS     10u
#define PATCH_TOTAL_CORE     18u
#define PATCH_MAX_UNDO       256u
#define PATCH_MAX_PARTICLES  192u
#define PATCH_MAX_BOXES      BOARD_MAX_BOXES
#define PATCH_MAX_MOTES      28u

/* Legacy RuleKind aliases mapped 1:1 onto OpKind for backwards compatibility. */
typedef OpKind RuleKind;
#define RULE_MOVE  OP_MOVE
#define RULE_SPIKE OP_SPIKE
#define RULE_GOAL  OP_GOAL
#define RULE_DOOR  OP_DOOR
#define RULE_BELT  OP_BELT
#define RULE_SKIP  OP_SKIP
#define RULE_CACHE OP_CACHE
#define RULE_TWICE OP_TWICE

typedef enum AppMode {
    MODE_PLAY       = 0,
    MODE_QUILT      = 1,
    MODE_STITCHBOOK = 2,
    MODE_MODES      = 3,
    MODE_SANDBOX    = 4,
    MODE_EDITOR     = 5,
    MODE_SETTINGS   = 6,
    MODE_COUNT      = 7
} AppMode;

typedef struct Rect {
    float x, y, w, h;
} Rect;

typedef struct Layout {
    float win_w, win_h;
    float tile_sz;
    Rect  board_box;
    Rect  board_inner;
    Rect  panel_box;
    Rect  rule_rects[PATCH_MAX_RULES];
    Rect  level_dots[PATCH_MAX_LEVELS];
    Rect  mode_tabs[MODE_COUNT];
    Rect  btn_undo;
    Rect  btn_redo;
    Rect  btn_reset;
    Rect  btn_run;
    Rect  btn_step;
    Rect  btn_next;
    Rect  btn_hint;
    Rect  btn_replay;
    Rect  btn_mute;
    Rect  btn_add_patch;
    Rect  btn_del_patch;
    Rect  popover_box;
} Layout;

typedef struct Particle {
    float x, y;
    float vx, vy;
    float life;
    float max_life;
    float size;
    float r, g, b;
} Particle;

typedef struct AmbientMote {
    float x, y;     /* normalized 0..1 */
    float vx, vy;
    float phase;
    float size;
} AmbientMote;

typedef struct UndoEntry {
    BoardState board;
    Program    prog;
    VmState    vm;
    uint16_t   turns;
    uint16_t   edits;
} UndoEntry;

typedef struct LevelDef {
    const char *name;
    const char *hint;
    const char *insight;
    uint8_t     par;
    uint8_t     chapter;
    uint8_t     w, h;
    const char *rows[PATCH_MAX_H];
    uint8_t     num_rules;
    uint8_t     rules[12];
} LevelDef;

typedef struct AppState {
    uint32_t    frame;
    uint64_t    rng_state;
    float       elapsed_s;
    float       transition_t; /* <300ms room page-seam ease */

    /* Active mode & chapter */
    uint8_t     mode;         /* AppMode */
    uint8_t     chapter;      /* 0..9 */
    uint8_t     level_idx;    /* 0..17 handcrafted core levels */
    uint8_t     in_custom_spec;
    uint8_t     is_endless;
    uint8_t     is_daily;
    uint8_t     is_gauntlet;
    uint8_t     gauntlet_kind;
    uint32_t    endless_floor;
    uint64_t    endless_seed;
    uint8_t     daily_idx;
    uint8_t     active_mutators;
    DailyPattern daily;
    GenHistory  gen_hist;
    GenPrefetch *prefetch;

    /* Progress & save data (backed by mu_save + mu_retention) */
    ProgressData progress;
    uint16_t    cleared_mask;
    uint16_t    star_mask;
    uint16_t    best_turns[PATCH_MAX_LEVELS];
    uint32_t    sfx_pending;

    /* Simulation core (single source of truth: BoardState + Program + VmState) */
    PuzzleSpec  spec;
    BoardState  board;
    Program     prog;
    VmState     vm;
    VmBigRegs   big_regs;

    /* Legacy mirrored convenience fields for tests & concise UI reads */
    uint8_t     w, h;
    uint8_t     tiles[PATCH_MAX_H * PATCH_MAX_W];
    int8_t      px, py;
    int8_t      face_x, face_y;
    uint8_t     num_boxes;
    int8_t      box_x[PATCH_MAX_BOXES];
    int8_t      box_y[PATCH_MAX_BOXES];
    uint8_t     num_rules;
    uint8_t     rules[PATCH_MAX_RULES];
    uint8_t     trace[PATCH_MAX_RULES];
    float       trace_timer;
    uint8_t     trace_seq_count;
    bool        door_open;
    bool        door_latched;
    uint8_t     status;
    uint16_t    turns;
    uint16_t    edits;
    uint8_t     active_test_tab;
    uint8_t     last_verify_passed;
    uint8_t     last_verify_total;
    uint8_t     last_stars;
    VerifyResult last_verify;

    /* Hint system (3-tier free hints from solver) */
    bool        show_hint;
    uint8_t     hint_tier; /* 0 hidden, 1 nudge, 2 insight, 3 reveal */
    bool        used_hint;
    HintInfo    cur_hint;

    /* Optimal / Ghost Replay */
    bool        replaying;
    float       replay_timer;
    uint8_t     replay_step;
    SolveResult replay_sol;

    /* Stitchbook state */
    uint8_t     book_tab;    /* 0=chips, 1=tags, 2=tiles */
    uint8_t     book_cursor; /* selected card index */
    uint8_t     book_scroll;

    /* Editor state */
    uint8_t     editor_brush; /* TileKind */
    char        share_buf[64];

    /* Sandbox presets */
    uint8_t     sandbox_preset;
    bool        theory_mode;

    /* UI selection / hover / drag / popover */
    int8_t      selected_rule;
    int8_t      hover_rule;
    int8_t      drag_rule;
    int8_t      hover_btn;
    float       drag_y;
    float       drag_offset_y;
    float       drag_start_y;
    bool        dragging;
    bool        popover_open;
    bool        pick_target_mode;
    float       mouse_x, mouse_y;

    /* Juicy animation state (driven by mu_easing.h) */
    float       vis_px, vis_py;
    float       vis_bx[PATCH_MAX_BOXES], vis_by[PATCH_MAX_BOXES];
    float       hop_t;
    float       bump_t;
    float       bump_dx, bump_dy;
    float       shake_t;
    float       status_t;
    float       win_hitstop_t;
    float       idle_s;
    float       rule_swap_flash[PATCH_MAX_RULES];
    float       rule_vis_y[PATCH_MAX_RULES];

    /* 256-deep Undo / Redo snapshots */
    uint16_t    undo_len;
    uint16_t    redo_len;
    UndoEntry   undo[PATCH_MAX_UNDO];
    UndoEntry   redo[PATCH_MAX_UNDO];

    /* Particles & biome ambient motes */
    uint32_t    particle_count;
    Particle    particles[PATCH_MAX_PARTICLES];
    AmbientMote motes[PATCH_MAX_MOTES];
    float       last_w, last_h;
    char        toast[128];
    float       toast_t;
} AppState;

/* Core lifecycle & navigation */
void            app_init(AppState *app, uint32_t seed);
void            app_shutdown(AppState *app);
void            app_load_level(AppState *app, uint8_t level_idx);
void            app_load_spec(AppState *app, const PuzzleSpec *spec);
void            app_start_endless(AppState *app, uint64_t seed);
void            app_start_daily(AppState *app, int64_t unix_s);
void            app_start_gauntlet(AppState *app, GauntletKind g);
void            app_start_custom_seed(AppState *app, const char *code);
void            app_start_sandbox(AppState *app, uint8_t preset);
void            app_start_showcase(AppState *app, uint8_t which);
void            app_reset_level(AppState *app);
void            app_next_level(AppState *app);
void            app_set_mode(AppState *app, AppMode mode);

/* Undo / Redo (256-deep covering board + program + VM) */
bool            app_undo(AppState *app);
bool            app_redo(AppState *app);

/* Program / Loom editing */
bool            app_swap_rules(AppState *app, uint8_t a, uint8_t b);
bool            app_move_rule(AppState *app, uint8_t from, uint8_t to);
bool            app_move_selected(AppState *app, int dir);
bool            app_insert_patch(AppState *app, uint8_t idx, Patch p);
bool            app_delete_patch(AppState *app, uint8_t idx);
bool            app_duplicate_patch(AppState *app, uint8_t idx);
void            app_edit_patch_op(AppState *app, uint8_t idx, int dir);
void            app_edit_patch_arg_a(AppState *app, uint8_t idx, int dir);
void            app_edit_patch_arg_b(AppState *app, uint8_t idx, int dir);
void            app_edit_patch_tag(AppState *app, uint8_t idx, int dir);
void            app_toggle_patch_not(AppState *app, uint8_t idx);
void            app_toggle_patch_bp(AppState *app, uint8_t idx);

/* Execution */
void            app_turn(AppState *app, int8_t dx, int8_t dy);
void            app_run_verify(AppState *app);
void            app_debug_step(AppState *app);
void            app_cycle_hint(AppState *app);
void            app_start_replay(AppState *app);
void            app_step(AppState *app, float dt);

/* Pointer & Editor */
void            app_pointer_down(AppState *app, float x, float y, float win_w, float win_h);
void            app_pointer_move(AppState *app, float x, float y, float win_w, float win_h);
void            app_pointer_up(AppState *app, float x, float y, float win_w, float win_h);
void            app_editor_paint(AppState *app, int gx, int gy);
bool            app_editor_validate(AppState *app, char *out_msg, uint32_t cap);

/* Queries */
uint8_t         app_count_cleared(const AppState *app);
uint8_t         app_count_stars(const AppState *app);
bool            app_all_cleared(const AppState *app);
Layout          app_compute_layout(const AppState *app, float win_w, float win_h);
const LevelDef *app_level_def(uint8_t level_idx);
const char     *app_rule_label(RuleKind kind);
const char     *app_rule_desc(RuleKind kind);
bool            app_rule_is_modifier(RuleKind kind);
const char     *app_mode_name(AppMode mode);

#endif
