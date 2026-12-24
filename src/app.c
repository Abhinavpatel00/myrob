#include "app.h"
#include "sfx.h"
#include "mu/mu_easing.h"
#include "mu/mu_noise_math.h"
#include "mu/mu_pcg.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

/* All 18 handcrafted core levels (original 10 preserved verbatim + 8 new Ch.0-4 teaching levels). */
static const LevelDef k_levels[PATCH_TOTAL_CORE] = {
    { "ORDER",     "PUT GOAL ABOVE SPIKE",                 "WHICH CHECK SHOULD RUN FIRST?",         2u, 0u, 5u, 3u,
      { "#####", "#P.X#", "#####" }, 3u, { OP_MOVE, OP_SPIKE, OP_GOAL } },
    { "TWICE",     "PUT TWICE ABOVE MOVE",                 "VAULT OVER ALTERNATING PINS!",          2u, 0u, 7u, 3u,
      { "#######", "#P^.^G#", "#######" }, 4u, { OP_MOVE, OP_SPIKE, OP_GOAL, OP_TWICE } },
    { "SKIP",      "PUT SKIP ABOVE SPIKE",                 "OMIT THE HAZARD CHECK ENTIRELY",        4u, 0u, 7u, 5u,
      { "#######", "#..#..#", "#P^^^G#", "#..#..#", "#######" }, 4u, { OP_SKIP, OP_GOAL, OP_MOVE, OP_SPIKE } },
    { "CACHE",     "PUT CACHE ABOVE DOOR",                 "LATCH THE DOOR OPEN PERMANENTLY",       4u, 1u, 7u, 5u,
      { "#######", "#...#.#", "#Po.DG#", "#...#.#", "#######" }, 4u, { OP_MOVE, OP_DOOR, OP_CACHE, OP_GOAL } },
    { "COURIER",   "RUN BELT FOR THE BOX, SKIP THE SPIKE", "LET THE CONVEYOR CARRY THE BOX",        9u, 1u, 8u, 5u,
      { "########", "#PB>>o##", "#.######", "#...D^G#", "########" }, 6u, { OP_SKIP, OP_BELT, OP_MOVE, OP_DOOR, OP_SPIKE, OP_GOAL } },
    { "LEAP",      "CACHE DOOR FIRST, THEN TWICE MOVE",    "YOU CAN HOT-PATCH MID-LEVEL!",          4u, 1u, 8u, 5u,
      { "########", "####.###", "#oP^.DG#", "####.###", "########" }, 6u, { OP_MOVE, OP_DOOR, OP_SPIKE, OP_GOAL, OP_CACHE, OP_TWICE } },
    { "BRIDGE",    "TWICE MOVE, BELT ON, GOAL > SPIKE",    "COMBINE VAULT + BELT + PRIORITY",       3u, 2u, 9u, 5u,
      { "#########", "####.####", "#P^.^>.X#", "####.####", "#########" }, 5u, { OP_MOVE, OP_BELT, OP_SPIKE, OP_GOAL, OP_TWICE } },
    { "KERNEL",    "CACHE DOOR, BELT > MOVE, GOAL > SPIKE","SURF THE BELT RIGHT OVER A PIN",        6u, 2u, 9u, 5u,
      { "#########", "####.####", "#oP>^.DX#", "####.####", "#########" }, 6u, { OP_MOVE, OP_BELT, OP_DOOR, OP_SPIKE, OP_GOAL, OP_CACHE } },
    { "CORNER",    "TURN BOX ON TWO BELTS, SKIP SPIKE",    "PERPENDICULAR BELTS TURN BOXES",        9u, 2u, 8u, 5u,
      { "########", "#PB>V###", "#.##o###", "#...^DG#", "########" }, 6u, { OP_SKIP, OP_BELT, OP_MOVE, OP_DOOR, OP_SPIKE, OP_GOAL } },
    { "REBOOT",    "CACHE, BELT > MOVE, THEN TWICE, GOAL > SPIKE", "HOT-PATCH TWICE AFTER THE BELT", 6u, 2u, 10u, 5u,
      { "##########", "#####.####", "#oP>^.^DX#", "#####.####", "##########" }, 7u, { OP_MOVE, OP_BELT, OP_DOOR, OP_SPIKE, OP_GOAL, OP_CACHE, OP_TWICE } },
    /* 8 new teaching levels covering Ch.3-4 expanded tiles & chips! */
    { "SPARK",     "PUT BURN BEFORE MOVE TO BREAK CRATE",  "BURN CUTS CRATES, FUSES & LOCKS",       3u, 3u, 6u, 3u,
      { "######", "#P.CG#", "######" }, 4u, { OP_MOVE, OP_BURN, OP_GOAL, OP_SPIKE } },
    { "SWITCH",    "TOGGLE FLIPS SPIKES & DOORS",          "ONE TOGGLE MAKES THE HALL SAFE",        5u, 3u, 7u, 3u,
      { "#######", "#P.tTG#", "#######" }, 4u, { OP_MOVE, OP_TOGGLE, OP_SPIKE, OP_GOAL } },
    { "KEYRING",   "COLLECT KEY A TO UNLOCK LOCK A",       "BRASS KEY OPENS MATCHING LOCK",         5u, 3u, 7u, 3u,
      { "#######", "#Pk.LG#", "#######" }, 3u, { OP_MOVE, OP_SPIKE, OP_GOAL } },
    { "WARP SEAM", "PUT PORTAL AFTER MOVE",                "STEP ONTO A PORTAL TO WARP",            4u, 4u, 8u, 3u,
      { "########", "#Pa.#aG#", "########" }, 4u, { OP_TELEPORT, OP_MOVE, OP_SPIKE, OP_GOAL } },
    { "GLIDE",     "ICE SLIDES UNTIL A WALL OR FLOOR",     "SLIDE OVER THE FROZEN PATCH",           3u, 4u, 8u, 3u,
      { "########", "#P.II.G#", "########" }, 3u, { OP_MOVE, OP_SPIKE, OP_GOAL } },
    { "BOUNCE",    "LAUNCH JUMPS TWO TILES FORWARD",       "VAULT OVER THE GAP WITH LAUNCH",        2u, 4u, 9u, 3u,
      { "#########", "#P^..^.G#", "#########" }, 4u, { OP_MOVE, OP_SPIKE, OP_GOAL, OP_LAUNCH } },
    { "GHOST",     "PHASE LETS PIP WALK THROUGH WALLS",    "TOGGLE PHASE TO CROSS THE SEAM",        4u, 4u, 7u, 3u,
      { "#######", "#P.#.G#", "#######" }, 4u, { OP_MOVE, OP_PHASE, OP_SPIKE, OP_GOAL } },
    { "SWAP BOX",  "PUT SWAP BEFORE MOVE",                 "TRADE PLACES WITH THE OAK BOX",         3u, 4u, 6u, 3u,
      { "######", "#PB.G#", "######" }, 4u, { OP_MOVE, OP_SWAP, OP_GOAL, OP_SPIKE } },
};

static const char *const k_mode_names[MODE_COUNT] = {
    "PLAY", "QUILT", "BOOK", "MODES", "LOOM", "EDIT", "OPTS",
};

const char *app_mode_name(AppMode mode) {
    return (uint32_t)mode < MODE_COUNT ? k_mode_names[mode] : "?";
}

static float randf(AppState *app) {
    mu_pcg32 rng;
    mu_pcg32_init(&rng, app->rng_state, 1u);
    uint32_t v = mu_pcg32_next_u32(&rng);
    app->rng_state = rng.state;
    return (float)(v & 0x00FFFFFFu) / (float)0x01000000u;
}

static void show_toast(AppState *app, const char *msg) {
    snprintf(app->toast, sizeof(app->toast), "%s", msg ? msg : "");
    app->toast_t = 2.4f;
}

static bool point_in_rect(float px, float py, Rect r) {
    return px >= r.x && px <= r.x + r.w && py >= r.y && py <= r.y + r.h;
}

const LevelDef *app_level_def(uint8_t level_idx) {
    if (level_idx >= PATCH_TOTAL_CORE) level_idx = 0u;
    return &k_levels[level_idx];
}

const char *app_rule_label(RuleKind kind) { return rule_op_name((uint8_t)kind); }
const char *app_rule_desc(RuleKind kind)  { return rule_op_desc((uint8_t)kind); }
bool        app_rule_is_modifier(RuleKind kind) { return rule_op_is_modifier((uint8_t)kind); }

uint8_t app_count_cleared(const AppState *app) {
    uint8_t n = 0u;
    for (uint8_t i = 0u; i < PATCH_MAX_LEVELS; ++i) {
        if (app->cleared_mask & (1u << i)) n++;
    }
    return n;
}

uint8_t app_count_stars(const AppState *app) {
    uint8_t n = 0u;
    for (uint8_t i = 0u; i < PATCH_MAX_LEVELS; ++i) {
        if (app->star_mask & (1u << i)) n++;
    }
    return n;
}

bool app_all_cleared(const AppState *app) {
    return app_count_cleared(app) == PATCH_MAX_LEVELS;
}

/* Keep legacy mirrored fields synced cleanly from authoritative BoardState + Program. */
static void sync_mirrors(AppState *app) {
    app->w = app->board.w;
    app->h = app->board.h;
    memset(app->tiles, TILE_VOID, sizeof(app->tiles));
    uint32_t n = (uint32_t)app->w * (uint32_t)app->h;
    for (uint32_t i = 0u; i < n && i < PATCH_MAX_H * PATCH_MAX_W; ++i) {
        app->tiles[i] = app->board.tiles[i];
    }
    app->px = app->board.px;
    app->py = app->board.py;
    app->face_x = app->board.face_x;
    app->face_y = app->board.face_y;
    app->num_boxes = app->board.num_boxes;
    for (uint8_t i = 0u; i < app->board.num_boxes; ++i) {
        app->box_x[i] = app->board.box_x[i];
        app->box_y[i] = app->board.box_y[i];
    }
    app->door_open = app->board.door_open != 0u;
    app->door_latched = app->board.door_latched != 0u;
    app->status = app->board.status;

    app->num_rules = app->prog.num_patches;
    for (uint8_t i = 0u; i < app->prog.num_patches && i < PATCH_MAX_RULES; ++i) {
        app->rules[i] = app->prog.patches[i].op;
        app->trace[i] = app->vm.slot_trace[i];
    }
}

static void init_motes(AppState *app) {
    for (uint32_t i = 0u; i < PATCH_MAX_MOTES; ++i) {
        app->motes[i].x = randf(app);
        app->motes[i].y = randf(app);
        app->motes[i].vx = (randf(app) - 0.5f) * 0.015f;
        app->motes[i].vy = -0.008f - randf(app) * 0.018f;
        app->motes[i].phase = randf(app) * 6.2831853f;
        app->motes[i].size = 2.0f + randf(app) * 3.8f;
    }
}

static void spawn_burst(AppState *app, float x, float y, uint32_t count,
                        float r, float g, float b, float speed, float life, float sz) {
    if (app->progress.opts.reduced_motion) count = count / 3u + 1u;
    for (uint32_t i = 0u; i < count; ++i) {
        if (app->particle_count >= PATCH_MAX_PARTICLES) break;
        float ang = randf(app) * 6.2831853f;
        float spd = speed * (0.35f + 0.85f * randf(app));
        Particle *pt = &app->particles[app->particle_count++];
        pt->x = x; pt->y = y;
        pt->vx = cosf(ang) * spd;
        pt->vy = sinf(ang) * spd - speed * 0.28f;
        pt->life = life * (0.6f + 0.6f * randf(app));
        pt->max_life = pt->life;
        pt->size = sz * (0.6f + 0.65f * randf(app));
        pt->r = r; pt->g = g; pt->b = b;
    }
}

static void entity_screen_center(const AppState *app, float gx, float gy, float *ox, float *oy) {
    Layout lay = app_compute_layout(app, app->last_w, app->last_h);
    *ox = lay.board_inner.x + (gx + 0.5f) * lay.tile_sz;
    *oy = lay.board_inner.y + (gy + 0.5f) * lay.tile_sz;
}

static void push_undo(AppState *app) {
    if (app->is_gauntlet && app->gauntlet_kind == GAUNTLET_NO_UNDO) return;
    if (app->undo_len >= PATCH_MAX_UNDO) {
        memmove(&app->undo[0], &app->undo[1], (PATCH_MAX_UNDO - 1u) * sizeof(UndoEntry));
        app->undo_len = PATCH_MAX_UNDO - 1u;
    }
    UndoEntry *u = &app->undo[app->undo_len++];
    u->board = app->board;
    u->prog  = app->prog;
    u->vm    = app->vm;
    u->turns = app->turns;
    u->edits = app->edits;
    app->redo_len = 0u;
}

static void reset_visuals_to_board(AppState *app) {
    app->vis_px = (float)app->board.px;
    app->vis_py = (float)app->board.py;
    for (uint8_t i = 0u; i < app->board.num_boxes; ++i) {
        app->vis_bx[i] = (float)app->board.box_x[i];
        app->vis_by[i] = (float)app->board.box_y[i];
    }
    for (uint8_t i = 0u; i < app->prog.num_patches; ++i) {
        app->rule_vis_y[i] = (float)i;
        app->rule_swap_flash[i] = 0.0f;
    }
    app->hop_t = 0.0f;
    app->bump_t = 0.0f;
    app->shake_t = 0.0f;
    app->status_t = 0.0f;
    app->win_hitstop_t = 0.0f;
    app->trace_timer = 0.0f;
    app->trace_seq_count = 0u;
    app->selected_rule = -1;
    app->drag_rule = -1;
    app->dragging = false;
    app->popover_open = false;
    app->pick_target_mode = false;
    app->replaying = false;
    app->particle_count = 0u;
    app->transition_t = 1.0f;
}

void app_init(AppState *app, uint32_t seed) {
    memset(app, 0, sizeof(*app));
    app->rng_state = seed ? (uint64_t)seed : UINT64_C(0x51A7C321CAFEBABE);
    app->last_w = 1280.0f;
    app->last_h = 720.0f;
    app->selected_rule = -1;
    app->hover_rule = -1;
    app->drag_rule = -1;
    app->show_hint = true;
    app->hint_tier = 2u;
    app->editor_brush = TILE_SPIKE;
    progress_init_defaults(&app->progress);
    gen_history_init(&app->gen_hist);
    init_motes(app);
    app_load_level(app, 0u);
}

void app_shutdown(AppState *app) {
    if (app && app->prefetch) {
        gen_prefetch_destroy(app->prefetch);
        app->prefetch = NULL;
    }
}

void app_load_spec(AppState *app, const PuzzleSpec *spec) {
    if (!spec) return;
    app->spec = *spec;
    app->board = spec->board;
    app->prog = spec->start_prog;
    app->chapter = spec->chapter;
    app->in_custom_spec = 1u;
    vm_init(&app->vm, spec->seed ? spec->seed : app->rng_state);
    app->vm.step_budget = spec->step_budget ? spec->step_budget : PATCH_DEFAULT_BUDGET;
    app->vm.coroutine_mode = spec->coroutine_mode;
    vm_big_init(&app->big_regs);
    if (spec->num_tests > 0u) {
        const TestCase *tc = &spec->tests[0];
        for (int k = 0; k < 4; ++k) app->vm.r[k] = tc->in_regs[k];
        if (tc->tape_len > 0u) {
            vm_reset_tape(&app->vm, tc->tape_len < 16u ? 16u : tc->tape_len, 4u, 0u);
            memcpy(app->vm.tape, tc->in_tape, tc->tape_len < PUZZLE_MAX_IO ? tc->tape_len : PUZZLE_MAX_IO);
        }
        if (spec->kind == PUZZLE_LOGIC) {
            app->board.switch_mask = tc->switches;
            for (uint8_t s = 0u; s < 8u; ++s) app->board.switches_val[s] = (tc->switches >> s) & 1u;
        }
    }
    app->turns = 0u;
    app->edits = 0u;
    app->undo_len = 0u;
    app->redo_len = 0u;
    app->used_hint = false;
    app->active_test_tab = 0u;
    memset(&app->last_verify, 0, sizeof(app->last_verify));
    app->last_verify_passed = 0u;
    app->last_verify_total = spec->num_tests;
    app->last_stars = 0u;
    reset_visuals_to_board(app);
    sync_mirrors(app);
}

void app_load_level(AppState *app, uint8_t level_idx) {
    if (level_idx >= PATCH_TOTAL_CORE) level_idx = 0u;
    const LevelDef *lv = &k_levels[level_idx];

    app->level_idx = level_idx;
    app->in_custom_spec = 0u;
    app->is_endless = 0u;
    app->is_daily = 0u;
    app->is_gauntlet = 0u;
    app->chapter = lv->chapter;

    memset(&app->spec, 0, sizeof(app->spec));
    app->spec.kind = PUZZLE_ROUTE;
    app->spec.chapter = lv->chapter;
    app->spec.level_num = level_idx;
    app->spec.par_turns = lv->par;
    app->spec.step_budget = PATCH_DEFAULT_BUDGET;
    strncpy(app->spec.name, lv->name, sizeof(app->spec.name) - 1);
    strncpy(app->spec.hint, lv->hint, sizeof(app->spec.hint) - 1);
    strncpy(app->spec.insight, lv->insight, sizeof(app->spec.insight) - 1);
    puzzle_format_seed_code(0xC0DE0000ULL + level_idx, lv->chapter, PUZZLE_ROUTE,
                            app->spec.seed_code, sizeof(app->spec.seed_code));

    board_load_ascii(&app->board, lv->w, lv->h, lv->rows);
    vm_program_from_rules(&app->prog, lv->rules, lv->num_rules);
    app->spec.board = app->board;
    app->spec.start_prog = app->prog;
    app->spec.ref_prog = app->prog;

    vm_init(&app->vm, app->rng_state ^ (uint64_t)(level_idx + 1u));
    vm_big_init(&app->big_regs);
    app->turns = 0u;
    app->edits = 0u;
    app->undo_len = 0u;
    app->redo_len = 0u;
    app->used_hint = false;
    app->last_stars = 0u;
    reset_visuals_to_board(app);
    sync_mirrors(app);
}

void app_start_endless(AppState *app, uint64_t seed) {
    app->is_endless = 1u;
    app->is_daily = 0u;
    app->is_gauntlet = 0u;
    app->endless_seed = seed ? seed : app->rng_state;
    app->endless_floor = 0u;
    PuzzleSpec sp;
    gen_endless_level(app->endless_seed, 0u, app->active_mutators, &app->gen_hist, &sp);
    app_load_spec(app, &sp);
    app->mode = MODE_PLAY;
    /* Kick off background prefetch for floor 1! */
    if (!app->prefetch) app->prefetch = gen_prefetch_create();
    if (app->prefetch) {
        GenRecipe rec;
        memset(&rec, 0, sizeof(rec));
        rec.seed = app->endless_seed + 1u;
        rec.chapter = (uint8_t)((1u / 3u) % 10u);
        rec.level_num = 1u;
        rec.puzzle_kind = PUZZLE_ROUTE;
        rec.mutators = app->active_mutators;
        gen_prefetch_request(app->prefetch, &rec);
    }
    show_toast(app, "ENDLESS QUILT STARTED");
}

void app_start_daily(AppState *app, int64_t unix_s) {
    gen_daily_pattern(unix_s, &app->daily);
    app->is_daily = 1u;
    app->is_endless = 0u;
    app->is_gauntlet = 0u;
    app->daily_idx = 0u;
    progress_daily_checkin(&app->progress, unix_s);
    app_load_spec(app, &app->daily.levels[0]);
    app->mode = MODE_PLAY;
    show_toast(app, "DAILY PATTERN LOADED");
}

void app_start_gauntlet(AppState *app, GauntletKind g) {
    app->is_gauntlet = 1u;
    app->gauntlet_kind = (uint8_t)g;
    app->is_endless = 0u;
    app->is_daily = 0u;
    app->endless_floor = 0u;
    PuzzleSpec sp;
    gen_gauntlet_level(app->rng_state, g, 0u, &sp);
    app_load_spec(app, &sp);
    app->mode = MODE_PLAY;
    show_toast(app, gen_gauntlet_name(g));
}

void app_start_custom_seed(AppState *app, const char *code) {
    uint64_t sd = 0u; uint8_t ch = 0u, kd = 0u;
    if (!puzzle_parse_seed_code(code, &sd, &ch, &kd)) {
        show_toast(app, "INVALID SEED CODE");
        return;
    }
    GenRecipe rec;
    memset(&rec, 0, sizeof(rec));
    rec.seed = sd; rec.chapter = ch; rec.puzzle_kind = kd; rec.mutators = app->active_mutators;
    PuzzleSpec sp;
    gen_generate(&rec, NULL, &sp);
    app_load_spec(app, &sp);
    app->mode = MODE_PLAY;
    show_toast(app, sp.seed_code);
}

void app_start_sandbox(AppState *app, uint8_t preset) {
    app->sandbox_preset = preset % 6u;
    memset(&app->spec, 0, sizeof(app->spec));
    app->spec.kind = PUZZLE_SANDBOX;
    app->spec.chapter = 9u;
    app->spec.step_budget = PATCH_SANDBOX_BUDGET;
    static const char *rows[] = { "#########", "#P=*=.^*#", "#.B.o.DG#", "#########" };
    board_load_ascii(&app->spec.board, 9u, 4u, rows);
    switch (app->sandbox_preset) {
        case 0u: vm_sample_fibonacci(&app->spec.start_prog, app->theory_mode ? 50u : 7u); strcpy(app->spec.name, "LOOM: FIBONACCI"); break;
        case 1u: vm_sample_countdown(&app->spec.start_prog, 8u); strcpy(app->spec.name, "LOOM: COUNTDOWN"); break;
        case 2u: vm_sample_tm_binary_inc(&app->spec.start_prog); strcpy(app->spec.name, "LOOM: TM BIN INC"); break;
        case 3u: vm_sample_tm_busy_beaver_3(&app->spec.start_prog); strcpy(app->spec.name, "LOOM: BUSY BEAVER 3"); break;
        case 4u: vm_sample_minsky_multiply(&app->spec.start_prog); strcpy(app->spec.name, "LOOM: MINSKY MUL"); break;
        default: vm_sample_sort3_tape(&app->spec.start_prog); strcpy(app->spec.name, "LOOM: SORT 3 TAPE"); break;
    }
    strcpy(app->spec.hint, "FREE PLAY: EDIT, STEP, OR RUN PROGRAM");
    app_load_spec(app, &app->spec);
    if (app->sandbox_preset == 2u) { app->vm.tape[0] = 1u; app->vm.tape[1] = 1u; app->vm.tape[2] = 1u; }
    if (app->sandbox_preset == 3u) { vm_reset_tape(&app->vm, 32u, 4u, 0u); app->vm.tape_head = 12u; }
    if (app->sandbox_preset == 4u) { app->vm.r[0] = 6u; app->vm.r[1] = 7u; }
    if (app->sandbox_preset == 5u) { app->vm.tape[0] = 9u; app->vm.tape[1] = 2u; app->vm.tape[2] = 7u; }
    app->mode = MODE_SANDBOX;
}

void app_start_showcase(AppState *app, uint8_t which) {
    PuzzleSpec sp;
    switch (which % 5u) {
        case 0u: puzzle_build_fib_boss(&sp); break;
        case 1u: puzzle_build_logic_xor(&sp); break;
        case 2u: puzzle_build_debug_countdown(&sp); break;
        case 3u: puzzle_build_optimize_add2(&sp); break;
        default: puzzle_build_quilt_four_corners(&sp); break;
    }
    app_load_spec(app, &sp);
    app->mode = MODE_PLAY;
}

void app_reset_level(AppState *app) {
    if (app->in_custom_spec) {
        PuzzleSpec copy = app->spec;
        app_load_spec(app, &copy);
    } else {
        app_load_level(app, app->level_idx);
    }
    app->sfx_pending |= (1u << SFX_RESET);
}

void app_next_level(AppState *app) {
    if (app->is_endless) {
        app->endless_floor++;
        PuzzleSpec sp;
        if (!app->prefetch || !gen_prefetch_take(app->prefetch, app->endless_seed + app->endless_floor, &sp)) {
            gen_endless_level(app->endless_seed, app->endless_floor, app->active_mutators, &app->gen_hist, &sp);
        }
        app_load_spec(app, &sp);
        return;
    }
    if (app->is_daily) {
        app->daily_idx = (uint8_t)((app->daily_idx + 1u) % GEN_DAILY_COUNT);
        app_load_spec(app, &app->daily.levels[app->daily_idx]);
        return;
    }
    if (app->is_gauntlet) {
        app->endless_floor++;
        PuzzleSpec sp;
        gen_gauntlet_level(app->rng_state, (GauntletKind)app->gauntlet_kind, app->endless_floor, &sp);
        app_load_spec(app, &sp);
        return;
    }
    uint8_t next = (uint8_t)((app->level_idx + 1u) % PATCH_TOTAL_CORE);
    app_load_level(app, next);
}

void app_set_mode(AppState *app, AppMode mode) {
    if ((uint32_t)mode >= MODE_COUNT) return;
    app->mode = (uint8_t)mode;
    app->transition_t = 1.0f;
    app->popover_open = false;
    if (mode == MODE_SANDBOX && app->spec.kind != PUZZLE_SANDBOX) {
        app_start_sandbox(app, app->sandbox_preset);
    }
}

bool app_undo(AppState *app) {
    if (app->undo_len == 0u) return false;
    if (app->redo_len < PATCH_MAX_UNDO) {
        UndoEntry *rd = &app->redo[app->redo_len++];
        rd->board = app->board; rd->prog = app->prog; rd->vm = app->vm;
        rd->turns = app->turns; rd->edits = app->edits;
    }
    UndoEntry *u = &app->undo[--app->undo_len];
    app->board = u->board;
    app->prog  = u->prog;
    app->vm    = u->vm;
    app->turns = u->turns;
    app->edits = u->edits;
    memset(app->vm.slot_trace, TRACE_NONE, sizeof(app->vm.slot_trace));
    app->trace_timer = 0.0f;
    app->status_t = 0.0f;
    app->selected_rule = -1;
    app->drag_rule = -1;
    app->dragging = false;
    app->sfx_pending |= (1u << SFX_UNDO);
    sync_mirrors(app);
    return true;
}

bool app_redo(AppState *app) {
    if (app->redo_len == 0u) return false;
    if (app->undo_len < PATCH_MAX_UNDO) {
        UndoEntry *un = &app->undo[app->undo_len++];
        un->board = app->board; un->prog = app->prog; un->vm = app->vm;
        un->turns = app->turns; un->edits = app->edits;
    }
    UndoEntry *r = &app->redo[--app->redo_len];
    app->board = r->board;
    app->prog  = r->prog;
    app->vm    = r->vm;
    app->turns = r->turns;
    app->edits = r->edits;
    app->sfx_pending |= (1u << SFX_SWAP);
    sync_mirrors(app);
    return true;
}

bool app_swap_rules(AppState *app, uint8_t a, uint8_t b) {
    if (a >= app->prog.num_patches || b >= app->prog.num_patches || a == b) return false;
    push_undo(app);
    if (!vm_program_swap(&app->prog, a, b)) {
        if (app->undo_len > 0u) app->undo_len--;
        show_toast(app, "PATCH IS SEALED");
        return false;
    }
    float vy = app->rule_vis_y[a];
    app->rule_vis_y[a] = app->rule_vis_y[b];
    app->rule_vis_y[b] = vy;
    app->rule_swap_flash[a] = 1.0f;
    app->rule_swap_flash[b] = 1.0f;
    app->edits++;
    memset(app->vm.slot_trace, TRACE_NONE, sizeof(app->vm.slot_trace));
    app->trace_timer = 0.0f;
    app->sfx_pending |= (1u << SFX_SWAP);
    sync_mirrors(app);
    return true;
}

bool app_move_rule(AppState *app, uint8_t from, uint8_t to) {
    if (from >= app->prog.num_patches || to >= app->prog.num_patches || from == to) return false;
    push_undo(app);
    if (!vm_program_move(&app->prog, from, to)) {
        if (app->undo_len > 0u) app->undo_len--;
        show_toast(app, "BLOCKED BY SEALED PATCH");
        return false;
    }
    float saved_y = app->rule_vis_y[from];
    if (from < to) {
        for (uint8_t i = from; i < to; ++i) app->rule_vis_y[i] = app->rule_vis_y[i + 1u];
    } else {
        for (uint8_t i = from; i > to; --i) app->rule_vis_y[i] = app->rule_vis_y[i - 1u];
    }
    app->rule_vis_y[to] = saved_y;
    app->rule_swap_flash[to] = 1.0f;
    app->edits++;
    memset(app->vm.slot_trace, TRACE_NONE, sizeof(app->vm.slot_trace));
    app->trace_timer = 0.0f;
    app->sfx_pending |= (1u << SFX_SWAP);
    sync_mirrors(app);
    return true;
}

bool app_move_selected(AppState *app, int dir) {
    if (app->selected_rule < 0 || app->selected_rule >= (int8_t)app->prog.num_patches) return false;
    int target = (int)app->selected_rule + dir;
    if (target < 0 || target >= (int)app->prog.num_patches) return false;
    bool ok = app_move_rule(app, (uint8_t)app->selected_rule, (uint8_t)target);
    if (ok) app->selected_rule = (int8_t)target;
    return ok;
}

bool app_insert_patch(AppState *app, uint8_t idx, Patch p) {
    if (app->spec.max_patches > 0u && app->prog.num_patches >= app->spec.max_patches) {
        show_toast(app, "PATCH LIMIT REACHED");
        return false;
    }
    push_undo(app);
    if (!vm_program_insert(&app->prog, idx, p)) { if (app->undo_len) app->undo_len--; return false; }
    app->edits++;
    for (uint8_t i = 0u; i < app->prog.num_patches; ++i) app->rule_vis_y[i] = (float)i;
    app->sfx_pending |= (1u << SFX_SWAP);
    sync_mirrors(app);
    return true;
}

bool app_delete_patch(AppState *app, uint8_t idx) {
    if (app->prog.num_patches <= 1u) return false;
    push_undo(app);
    if (!vm_program_remove(&app->prog, idx)) {
        if (app->undo_len) app->undo_len--;
        show_toast(app, "PATCH IS SEALED");
        return false;
    }
    app->edits++;
    for (uint8_t i = 0u; i < app->prog.num_patches; ++i) app->rule_vis_y[i] = (float)i;
    if (app->selected_rule >= (int8_t)app->prog.num_patches) app->selected_rule = (int8_t)(app->prog.num_patches - 1u);
    app->sfx_pending |= (1u << SFX_UNDO);
    sync_mirrors(app);
    return true;
}

bool app_duplicate_patch(AppState *app, uint8_t idx) {
    if (app->spec.max_patches > 0u && app->prog.num_patches >= app->spec.max_patches) {
        show_toast(app, "PATCH LIMIT REACHED");
        return false;
    }
    push_undo(app);
    if (!vm_program_duplicate(&app->prog, idx)) { if (app->undo_len) app->undo_len--; return false; }
    app->edits++;
    for (uint8_t i = 0u; i < app->prog.num_patches; ++i) app->rule_vis_y[i] = (float)i;
    app->sfx_pending |= (1u << SFX_SWAP);
    sync_mirrors(app);
    return true;
}

void app_edit_patch_op(AppState *app, uint8_t idx, int dir) {
    if (idx >= app->prog.num_patches || (app->prog.patches[idx].flags & PFLAG_SEALED)) return;
    push_undo(app);
    int nxt = ((int)app->prog.patches[idx].op + dir + (int)OP_COUNT) % (int)OP_COUNT;
    app->prog.patches[idx].op = (uint8_t)nxt;
    app->edits++;
    app->sfx_pending |= (1u << SFX_SWAP);
    sync_mirrors(app);
}

void app_edit_patch_arg_a(AppState *app, uint8_t idx, int dir) {
    if (idx >= app->prog.num_patches || (app->prog.patches[idx].flags & PFLAG_SEALED)) return;
    push_undo(app);
    int nxt = ((int)app->prog.patches[idx].a + dir + 8) % 8;
    app->prog.patches[idx].a = (uint8_t)nxt;
    app->edits++;
    sync_mirrors(app);
}

void app_edit_patch_arg_b(AppState *app, uint8_t idx, int dir) {
    if (idx >= app->prog.num_patches || (app->prog.patches[idx].flags & PFLAG_SEALED)) return;
    push_undo(app);
    uint8_t lim = rule_op_is_jump(app->prog.patches[idx].op) ? app->prog.num_patches : 16u;
    if (lim == 0u) lim = 1u;
    int nxt = ((int)app->prog.patches[idx].b + dir + (int)lim) % (int)lim;
    app->prog.patches[idx].b = (uint8_t)nxt;
    app->edits++;
    sync_mirrors(app);
}

void app_edit_patch_tag(AppState *app, uint8_t idx, int dir) {
    if (idx >= app->prog.num_patches || (app->prog.patches[idx].flags & PFLAG_SEALED)) return;
    push_undo(app);
    int nxt = ((int)app->prog.patches[idx].tag + dir + (int)TAG_COUNT) % (int)TAG_COUNT;
    app->prog.patches[idx].tag = (uint8_t)nxt;
    app->edits++;
    sync_mirrors(app);
}

void app_toggle_patch_not(AppState *app, uint8_t idx) {
    if (idx >= app->prog.num_patches || (app->prog.patches[idx].flags & PFLAG_SEALED)) return;
    push_undo(app);
    app->prog.patches[idx].flags ^= PFLAG_NOT;
    app->edits++;
    sync_mirrors(app);
}

void app_toggle_patch_bp(AppState *app, uint8_t idx) {
    if (idx >= 64u) return;
    app->vm.breakpoint_mask ^= (UINT64_C(1) << idx);
    show_toast(app, (app->vm.breakpoint_mask & (UINT64_C(1) << idx)) ? "BREAKPOINT SET" : "BREAKPOINT CLEARED");
}

static void record_win_rewards(AppState *app) {
    uint8_t stars = puzzle_rate_stars(&app->spec, &app->prog, app->turns, app->edits, app->used_hint);
    app->last_stars = stars;
    if (!app->in_custom_spec) {
        if (app->level_idx < PATCH_MAX_LEVELS) {
            app->cleared_mask |= (uint16_t)(1u << app->level_idx);
            uint16_t prev_best = app->best_turns[app->level_idx];
            if (prev_best == 0u || app->turns < prev_best) app->best_turns[app->level_idx] = app->turns;
            if (app->turns <= k_levels[app->level_idx].par) app->star_mask |= (uint16_t)(1u << app->level_idx);
        }
        progress_record_win(&app->progress, app->chapter, app->level_idx, stars, app->turns);
    } else if (app->is_endless) {
        app->progress.endless_total_clears++;
        if (app->endless_floor + 1u > app->progress.endless_best_floor) {
            app->progress.endless_best_floor = (uint16_t)(app->endless_floor + 1u);
        }
        if (app->progress.endless_best_floor >= 5u) app->progress.achievements |= (1u << 3);
        progress_record_win(&app->progress, app->chapter, (uint8_t)(app->endless_floor % PATCH_CH_LEVELS), stars, app->turns);
    } else if (app->is_daily) {
        app->progress.daily_last_day = app->daily.day_index;
        app->progress.daily_last_stars += stars;
        app->progress.achievements |= (1u << 4);
    } else {
        if (app->spec.kind == PUZZLE_LOGIC) app->progress.achievements |= (1u << 7);
        if (app->spec.kind == PUZZLE_QUILT) app->progress.achievements |= (1u << 8);
        if (app->spec.kind == PUZZLE_COMPUTATION && app->spec.is_boss) app->progress.achievements |= (1u << 5);
        progress_record_win(&app->progress, app->chapter, app->spec.level_num, stars, app->turns);
    }
    app->sfx_pending |= (1u << SFX_BLOOM);
}

void app_turn(AppState *app, int8_t dx, int8_t dy) {
    if (app->board.status != STATUS_PLAYING) return;
    if (dx == 0 && dy == 0) return;

    if (app->active_mutators & MUT_MIRROR_CTRL) { dx = (int8_t)(-dx); dy = (int8_t)(-dy); }

    push_undo(app);
    app->idle_s = 0.0f;
    app->turns += 1u;

    int8_t prev_px = app->board.px, prev_py = app->board.py;
    bool prev_door = app->board.door_open != 0u;

    if (app->theory_mode) vm_run_tick_big(&app->vm, &app->big_regs, &app->board, &app->prog, dx, dy);
    else vm_run_tick(&app->vm, &app->board, &app->prog, dx, dy);

    /* Double-belt mutator! */
    if ((app->active_mutators & MUT_DOUBLE_BELTS) && app->board.status == STATUS_PLAYING) {
        board_action_belt(&app->board);
    }

    app->trace_seq_count = app->prog.num_patches;
    app->trace_timer = 0.72f;
    sync_mirrors(app);

    float sx, sy;
    entity_screen_center(app, (float)app->px, (float)app->py, &sx, &sy);
    if (app->board.box_moved_this_tick) {
        app->sfx_pending |= (1u << SFX_BOX);
        spawn_burst(app, sx, sy + 12.0f, 5u, 0.88f, 0.62f, 0.24f, 60.0f, 0.30f, 4.5f);
    }
    if (app->board.teleported_this_tick) app->sfx_pending |= (1u << SFX_PORTAL);
    if (app->board.spring_used_this_tick) app->sfx_pending |= (1u << SFX_SPRING);
    if (app->board.burned_this_tick) app->sfx_pending |= (1u << SFX_BURN);
    if (app->vm.overflow || app->vm.stack_overflow) {
        app->sfx_pending |= (1u << SFX_OVERFLOW);
        show_toast(app, "TANGLED THREAD! (STEP BUDGET HIT)");
    }

    if (app->board.moved_this_tick || app->px != prev_px || app->py != prev_py) {
        app->hop_t = 1.0f;
        app->sfx_pending |= (1u << (app->board.did_twice_move ? SFX_DOUBLE : SFX_STEP));
        float ox, oy;
        entity_screen_center(app, (float)prev_px, (float)prev_py, &ox, &oy);
        spawn_burst(app, ox, oy + 12.0f, 6u, 0.85f, 0.78f, 0.66f, 65.0f, 0.35f, 5.0f);
    } else if (app->board.bumped_this_tick) {
        app->bump_t = 1.0f;
        app->bump_dx = (float)(int8_t)app->board.bumped_dx;
        app->bump_dy = (float)(int8_t)app->board.bumped_dy;
        app->sfx_pending |= (1u << SFX_BUMP);
    }
    if (app->door_open && !prev_door) {
        app->sfx_pending |= (1u << SFX_LATCH);
        for (uint8_t y = 0u; y < app->h; ++y) {
            for (uint8_t x = 0u; x < app->w; ++x) {
                if (app->tiles[y * app->w + x] == TILE_DOOR) {
                    float dcx, dcy;
                    entity_screen_center(app, (float)x, (float)y, &dcx, &dcy);
                    spawn_burst(app, dcx, dcy, 14u, 0.96f, 0.72f, 0.25f, 130.0f, 0.55f, 5.5f);
                }
            }
        }
    }
    if (app->status == STATUS_DEAD) {
        app->status_t = 0.0f;
        app->shake_t = 1.0f;
        app->sfx_pending |= (1u << SFX_DEAD);
        spawn_burst(app, sx, sy, 28u, 0.88f, 0.24f, 0.29f, 240.0f, 0.65f, 7.0f);
    } else if (app->status == STATUS_WON) {
        app->status_t = 0.0f;
        app->win_hitstop_t = app->progress.opts.reduced_motion ? 0.0f : 0.08f;
        record_win_rewards(app);
        app->sfx_pending |= (1u << SFX_WIN);
        spawn_burst(app, sx, sy, 28u, 0.19f, 0.74f, 0.48f, 290.0f, 1.05f, 8.0f);
        spawn_burst(app, sx, sy, 22u, 0.96f, 0.75f, 0.26f, 240.0f, 0.92f, 7.0f);
        spawn_burst(app, sx, sy, 16u, 0.94f, 0.38f, 0.30f, 210.0f, 0.88f, 6.0f);
    }
}

void app_run_verify(AppState *app) {
    if (app->spec.kind == PUZZLE_ROUTE) {
        app_turn(app, app->board.face_x ? app->board.face_x : 1, app->board.face_y);
        return;
    }
    if (app->spec.kind == PUZZLE_SANDBOX) {
        if (app->theory_mode) vm_run_tick_big(&app->vm, &app->big_regs, &app->board, &app->prog, 1, 0);
        else vm_run_tick(&app->vm, &app->board, &app->prog, 1, 0);
        app->trace_timer = 0.85f;
        app->trace_seq_count = app->prog.num_patches;
        sync_mirrors(app);
        show_toast(app, app->vm.overflow ? "OVERFLOW (TANGLED)" : "TICK COMPLETE");
        return;
    }
    VerifyResult vr = puzzle_verify(&app->spec, &app->prog, app->turns ? app->turns : 1u, app->edits, app->used_hint);
    app->last_verify = vr;
    app->last_verify_passed = vr.tests_passed;
    app->last_verify_total = vr.tests_total;
    if (vr.passed) {
        app->board.status = STATUS_WON;
        record_win_rewards(app);
        app->sfx_pending |= (1u << SFX_WIN);
        show_toast(app, vr.summary);
        sync_mirrors(app);
    } else {
        app->sfx_pending |= (1u << SFX_BUMP);
        show_toast(app, vr.summary);
    }
}

void app_debug_step(AppState *app) {
    if (app->vm.steps == 0u && app->vm.pc == 0u) {
        vm_begin_tick(&app->vm, &app->board, app->board.face_x ? app->board.face_x : 1, app->board.face_y);
    }
    if (!vm_step_once(&app->vm, &app->board, &app->prog)) {
        vm_begin_tick(&app->vm, &app->board, app->board.face_x ? app->board.face_x : 1, app->board.face_y);
        show_toast(app, "DEBUG RESET TO SLOT 0");
    }
    app->trace_timer = 0.65f;
    app->trace_seq_count = app->prog.num_patches;
    sync_mirrors(app);
}

void app_cycle_hint(AppState *app) {
    if (!app->show_hint) { app->show_hint = true; app->hint_tier = 1u; }
    else if (app->hint_tier < 3u) app->hint_tier++;
    else { app->show_hint = false; app->hint_tier = 0u; return; }
    app->used_hint = true;
    app->cur_hint = solver_hint(&app->board, &app->prog, &app->spec, app->hint_tier);
    app->sfx_pending |= (1u << SFX_HINT);
    show_toast(app, app->cur_hint.text);
}

void app_start_replay(AppState *app) {
    uint8_t rules[PATCH_MAX_PROGRAM];
    uint8_t nr = vm_program_to_rules(&app->spec.start_prog, rules, 12u);
    app->replay_sol = solver_solve_route(&app->spec.board, rules, nr, 2u, 15000u);
    if (!app->replay_sol.solvable) { show_toast(app, "NO AUTO-REPLAY FOR THIS LEVEL"); return; }
    app_reset_level(app);
    vm_program_from_rules(&app->prog, app->replay_sol.best_rules, app->replay_sol.best_rule_count);
    sync_mirrors(app);
    app->replaying = true;
    app->replay_step = 0u;
    app->replay_timer = 0.25f;
    show_toast(app, "OPTIMAL GHOST REPLAY");
}

void app_step(AppState *app, float dt) {
    if (dt < 0.0f) dt = 0.0f;
    if (dt > 0.05f) dt = 0.05f;
    app->frame += 1u;
    app->elapsed_s += dt;
    app->idle_s += dt;

    if (app->transition_t > 0.0f) {
        app->transition_t -= dt * 4.5f;
        if (app->transition_t < 0.0f) app->transition_t = 0.0f;
    }
    if (app->toast_t > 0.0f) {
        app->toast_t -= dt;
        if (app->toast_t < 0.0f) app->toast_t = 0.0f;
    }

    if (app->win_hitstop_t > 0.0f) {
        app->win_hitstop_t -= dt;
        if (app->win_hitstop_t < 0.0f) app->win_hitstop_t = 0.0f;
        return;
    }

    if (app->replaying) {
        app->replay_timer -= dt;
        if (app->replay_timer <= 0.0f) {
            if (app->replay_step < app->replay_sol.action_count && app->status == STATUS_PLAYING) {
                SolverAction a = app->replay_sol.actions[app->replay_step++];
                if (a.kind == SACT_MOVE) app_turn(app, a.a, a.b);
                app->replay_timer = 0.28f;
            } else {
                app->replaying = false;
            }
        }
    }

    float lerp = 1.0f - expf(-22.0f * dt);
    float ease_boost = app->progress.opts.reduced_motion ? 1.0f : (0.85f + 0.15f * mu_ease_out_back(1.0f - app->hop_t));
    (void)ease_boost;
    app->vis_px += ((float)app->board.px - app->vis_px) * lerp;
    app->vis_py += ((float)app->board.py - app->vis_py) * lerp;
    for (uint8_t i = 0u; i < app->board.num_boxes; ++i) {
        app->vis_bx[i] += ((float)app->board.box_x[i] - app->vis_bx[i]) * lerp;
        app->vis_by[i] += ((float)app->board.box_y[i] - app->vis_by[i]) * lerp;
    }

    float rule_lerp = 1.0f - expf(-20.0f * dt);
    for (uint8_t i = 0u; i < app->prog.num_patches; ++i) {
        app->rule_vis_y[i] += ((float)i - app->rule_vis_y[i]) * rule_lerp;
        if (app->rule_swap_flash[i] > 0.0f) {
            app->rule_swap_flash[i] -= dt * 4.5f;
            if (app->rule_swap_flash[i] < 0.0f) app->rule_swap_flash[i] = 0.0f;
        }
    }

    if (app->hop_t > 0.0f)       { app->hop_t -= dt * 7.5f; if (app->hop_t < 0.0f) app->hop_t = 0.0f; }
    if (app->bump_t > 0.0f)      { app->bump_t -= dt * 8.0f; if (app->bump_t < 0.0f) app->bump_t = 0.0f; }
    if (app->shake_t > 0.0f)     { app->shake_t -= dt * 3.8f; if (app->shake_t < 0.0f) app->shake_t = 0.0f; }
    if (app->trace_timer > 0.0f) { app->trace_timer -= dt; if (app->trace_timer < 0.0f) app->trace_timer = 0.0f; }
    if (app->status != STATUS_PLAYING) app->status_t += dt;

    /* Drift ambient biome motes with gentle mu_noise_math wobble */
    if (!app->progress.opts.reduced_motion) {
        for (uint32_t i = 0u; i < PATCH_MAX_MOTES; ++i) {
            AmbientMote *m = &app->motes[i];
            float n = mu_noise_value2(m->x * 4.0f, app->elapsed_s * 0.2f + m->phase, 42u);
            m->x += (m->vx + n * 0.008f) * dt;
            m->y += m->vy * dt;
            if (m->y < -0.05f) m->y = 1.05f;
            if (m->x < -0.05f) m->x = 1.05f;
            if (m->x > 1.05f)  m->x = -0.05f;
        }
    }

    uint32_t write = 0u;
    for (uint32_t i = 0u; i < app->particle_count; ++i) {
        Particle pt = app->particles[i];
        pt.life -= dt;
        if (pt.life <= 0.0f) continue;
        pt.x += pt.vx * dt;
        pt.y += pt.vy * dt;
        pt.vy += 320.0f * dt;
        pt.vx *= (1.0f - 2.2f * dt);
        app->particles[write++] = pt;
    }
    app->particle_count = write;
}

Layout app_compute_layout(const AppState *app, float win_w, float win_h) {
    Layout l;
    memset(&l, 0, sizeof(l));
    if (win_w < 320.0f) win_w = 320.0f;
    if (win_h < 240.0f) win_h = 240.0f;
    l.win_w = win_w;
    l.win_h = win_h;

    float pad = fminf(win_w, win_h) * 0.036f;
    float header_h = 68.0f;
    float footer_h = 44.0f;
    float panel_w = fminf(406.0f, fmaxf(296.0f, win_w * 0.318f));
    bool left_hand = app->progress.opts.left_handed != 0u;

    if (left_hand) {
        l.panel_box.x = pad;
    } else {
        l.panel_box.x = win_w - pad - panel_w;
    }
    l.panel_box.y = header_h + pad * 0.35f;
    l.panel_box.w = panel_w;
    l.panel_box.h = win_h - header_h - footer_h - pad * 0.7f;

    float p_pad = 20.0f;
    float chip_top = l.panel_box.y + 66.0f;
    float chip_bot = l.panel_box.y + l.panel_box.h - 94.0f;
    float avail_h = fmaxf(120.0f, chip_bot - chip_top);
    uint8_t nr = app->prog.num_patches ? app->prog.num_patches : 1u;
    if (nr > 12u) nr = 12u; /* visible scrollable window capped at 12 slots */
    float gap = nr > 8u ? 5.0f : 9.0f;
    float chip_h = fminf(64.0f, fmaxf(28.0f, (avail_h - gap * (float)(nr - 1u)) / (float)nr));
    float total_chips_h = chip_h * (float)nr + gap * (float)(nr - 1u);
    float start_y = chip_top + (avail_h - total_chips_h) * 0.30f;

    for (uint8_t i = 0u; i < app->prog.num_patches && i < PATCH_MAX_RULES; ++i) {
        float row = i < 12u ? (float)i : 11.5f;
        l.rule_rects[i] = (Rect){
            .x = l.panel_box.x + p_pad + 6.0f,
            .y = start_y + row * (chip_h + gap),
            .w = l.panel_box.w - p_pad * 2.0f - 6.0f,
            .h = chip_h,
        };
    }

    float bw3 = (l.panel_box.w - p_pad * 2.0f - 16.0f) / 3.0f;
    float by2 = l.panel_box.y + l.panel_box.h - 82.0f;
    float by1 = l.panel_box.y + l.panel_box.h - 44.0f;
    l.btn_run       = (Rect){ l.panel_box.x + p_pad, by2, bw3, 30.0f };
    l.btn_step      = (Rect){ l.panel_box.x + p_pad + bw3 + 8.0f, by2, bw3, 30.0f };
    l.btn_add_patch = (Rect){ l.panel_box.x + p_pad + (bw3 + 8.0f) * 2.0f, by2, bw3, 30.0f };

    l.btn_undo  = (Rect){ l.panel_box.x + p_pad, by1, bw3, 30.0f };
    l.btn_redo  = (Rect){ l.panel_box.x + p_pad + bw3 + 8.0f, by1, bw3, 30.0f };
    l.btn_reset = (Rect){ l.panel_box.x + p_pad + (bw3 + 8.0f) * 2.0f, by1, bw3, 30.0f };

    float left_area_x = left_hand ? (l.panel_box.x + l.panel_box.w + pad * 0.75f) : pad;
    float left_area_w = win_w - panel_w - pad * 2.75f;
    float left_area_y = header_h + pad * 0.35f;
    float left_area_h = win_h - header_h - footer_h - pad * 0.7f;

    float tray_pad = 22.0f;
    float max_tw = (left_area_w - tray_pad * 2.0f) / (float)(app->board.w ? app->board.w : 1u);
    float max_th = (left_area_h - 102.0f - tray_pad * 2.0f) / (float)(app->board.h ? app->board.h : 1u);
    l.tile_sz = floorf(fminf(82.0f, fmaxf(32.0f, fminf(max_tw, max_th))));

    float inner_w = l.tile_sz * (float)app->board.w;
    float inner_h = l.tile_sz * (float)app->board.h;
    l.board_inner = (Rect){
        .x = floorf(left_area_x + (left_area_w - inner_w) * 0.5f),
        .y = floorf(left_area_y + (left_area_h - 74.0f - inner_h) * 0.5f),
        .w = inner_w,
        .h = inner_h,
    };
    l.board_box = (Rect){
        .x = l.board_inner.x - tray_pad,
        .y = l.board_inner.y - tray_pad,
        .w = inner_w + tray_pad * 2.0f,
        .h = inner_h + tray_pad * 2.0f,
    };

    /* Level dots in header center */
    float dot_sz = 24.0f;
    float dot_gap = 6.0f;
    float dots_w = (float)PATCH_MAX_LEVELS * dot_sz + (float)(PATCH_MAX_LEVELS - 1u) * dot_gap;
    float dots_x = (win_w - dots_w) * 0.5f;
    for (uint8_t i = 0u; i < PATCH_MAX_LEVELS; ++i) {
        l.level_dots[i] = (Rect){ dots_x + (float)i * (dot_sz + dot_gap), 22.0f, dot_sz, dot_sz };
    }

    /* Compact mode tabs top-left next to logo */
    float tab_x = 176.0f;
    float tab_w = 50.0f;
    for (uint8_t i = 0u; i < MODE_COUNT; ++i) {
        l.mode_tabs[i] = (Rect){ tab_x + (float)i * (tab_w + 4.0f), 22.0f, tab_w, 24.0f };
    }

    l.btn_next = (Rect){
        .x = l.board_box.x + (l.board_box.w - 236.0f) * 0.5f,
        .y = l.board_box.y + l.board_box.h + 22.0f,
        .w = 236.0f,
        .h = 40.0f,
    };
    l.btn_hint = (Rect){
        .x = l.board_box.x + l.board_box.w - 86.0f,
        .y = l.board_box.y + l.board_box.h + 16.0f,
        .w = 86.0f,
        .h = 26.0f,
    };
    l.btn_replay = (Rect){
        .x = l.board_box.x,
        .y = l.board_box.y + l.board_box.h + 16.0f,
        .w = 86.0f,
        .h = 26.0f,
    };
    l.btn_mute = (Rect){ win_w - 28.0f - 158.0f - 76.0f, 20.0f, 66.0f, 30.0f };
    l.btn_del_patch = (Rect){ l.panel_box.x + l.panel_box.w - 58.0f, l.panel_box.y + 18.0f, 38.0f, 24.0f };
    l.popover_box = (Rect){ l.panel_box.x - 216.0f, l.panel_box.y + 72.0f, 204.0f, 198.0f };
    return l;
}

void app_editor_paint(AppState *app, int gx, int gy) {
    if (gx < 0 || gy < 0 || gx >= (int)app->board.w || gy >= (int)app->board.h) return;
    if (app->editor_brush >= TILE_COUNT) return;
    app->board.tiles[gy * app->board.w + gx] = app->editor_brush;
    board_rebuild_bitboards(&app->board);
    sync_mirrors(app);
}

bool app_editor_validate(AppState *app, char *out_msg, uint32_t cap) {
    uint8_t rules[PATCH_MAX_PROGRAM];
    uint8_t nr = vm_program_to_rules(&app->prog, rules, 12u);
    SolveResult sr = solver_solve_route(&app->board, rules, nr, 2u, 15000u);
    puzzle_format_seed_code(board_hash_state(&app->board, rules, nr), app->chapter, PUZZLE_ROUTE,
                            app->share_buf, sizeof(app->share_buf));
    if (sr.solvable) {
        snprintf(out_msg, cap, "SOLVABLE! PAR %uT / %uE  (%s)", (unsigned)sr.par_turns, (unsigned)sr.par_edits, app->share_buf);
        return true;
    }
    snprintf(out_msg, cap, "NOT SOLVABLE WITH CURRENT RULES");
    return false;
}

void app_pointer_down(AppState *app, float x, float y, float win_w, float win_h) {
    app->last_w = win_w;
    app->last_h = win_h;
    app->mouse_x = x;
    app->mouse_y = y;
    app->idle_s = 0.0f;
    Layout lay = app_compute_layout(app, win_w, win_h);

    /* Mode tabs */
    for (uint8_t i = 0u; i < MODE_COUNT; ++i) {
        if (point_in_rect(x, y, lay.mode_tabs[i])) {
            app_set_mode(app, (AppMode)i);
            return;
        }
    }

    if (app->mode == MODE_EDITOR && point_in_rect(x, y, lay.board_inner)) {
        int gx = (int)((x - lay.board_inner.x) / lay.tile_sz);
        int gy = (int)((y - lay.board_inner.y) / lay.tile_sz);
        app_editor_paint(app, gx, gy);
        return;
    }

    if (app->mode == MODE_PLAY || app->mode == MODE_SANDBOX || app->mode == MODE_EDITOR) {
        for (uint8_t i = 0u; i < PATCH_MAX_LEVELS; ++i) {
            if (point_in_rect(x, y, lay.level_dots[i])) {
                app_load_level(app, i);
                return;
            }
        }
        if (point_in_rect(x, y, lay.btn_undo))      { app_undo(app); return; }
        if (point_in_rect(x, y, lay.btn_redo))      { app_redo(app); return; }
        if (point_in_rect(x, y, lay.btn_reset))     { app_reset_level(app); return; }
        if (point_in_rect(x, y, lay.btn_run))       { app_run_verify(app); return; }
        if (point_in_rect(x, y, lay.btn_step))      { app_debug_step(app); return; }
        if (point_in_rect(x, y, lay.btn_add_patch)) {
            app_insert_patch(app, app->prog.num_patches, patch_make(OP_NOP, 0u, 0u, TAG_NONE, 0u));
            return;
        }
        if (app->selected_rule >= 0 && point_in_rect(x, y, lay.btn_del_patch)) {
            app_delete_patch(app, (uint8_t)app->selected_rule);
            return;
        }
        if (app->status == STATUS_WON && point_in_rect(x, y, lay.btn_next)) { app_next_level(app); return; }
        if (app->status == STATUS_PLAYING && point_in_rect(x, y, lay.btn_hint)) { app_cycle_hint(app); return; }
        if (app->status == STATUS_PLAYING && point_in_rect(x, y, lay.btn_replay)) { app_start_replay(app); return; }

        for (uint8_t i = 0u; i < app->prog.num_patches && i < 12u; ++i) {
            if (point_in_rect(x, y, lay.rule_rects[i])) {
                if (app->pick_target_mode && app->selected_rule >= 0) {
                    app->prog.patches[app->selected_rule].b = i;
                    app->pick_target_mode = false;
                    sync_mirrors(app);
                    show_toast(app, "WIRE CONNECTED!");
                    return;
                }
                app->drag_rule = (int8_t)i;
                app->drag_y = y;
                app->drag_start_y = y;
                app->drag_offset_y = y - lay.rule_rects[i].y;
                app->dragging = false;
                return;
            }
        }
        app->selected_rule = -1;
        app->popover_open = false;
    }
}

void app_pointer_move(AppState *app, float x, float y, float win_w, float win_h) {
    app->last_w = win_w;
    app->last_h = win_h;
    app->mouse_x = x;
    app->mouse_y = y;
    Layout lay = app_compute_layout(app, win_w, win_h);

    app->hover_rule = -1;
    for (uint8_t i = 0u; i < app->prog.num_patches && i < 12u; ++i) {
        if (point_in_rect(x, y, lay.rule_rects[i])) {
            app->hover_rule = (int8_t)i;
            break;
        }
    }

    app->hover_btn = 0;
    if (point_in_rect(x, y, lay.btn_undo)) app->hover_btn = 1;
    else if (point_in_rect(x, y, lay.btn_reset)) app->hover_btn = 2;
    else if (app->status == STATUS_WON && point_in_rect(x, y, lay.btn_next)) app->hover_btn = 3;
    else if (app->status == STATUS_PLAYING && point_in_rect(x, y, lay.btn_hint)) app->hover_btn = 4;
    else if (point_in_rect(x, y, lay.btn_mute)) app->hover_btn = 5;
    else if (point_in_rect(x, y, lay.btn_run)) app->hover_btn = 6;
    else if (point_in_rect(x, y, lay.btn_step)) app->hover_btn = 7;
    else if (point_in_rect(x, y, lay.btn_redo)) app->hover_btn = 8;
    else if (point_in_rect(x, y, lay.btn_replay)) app->hover_btn = 9;
    else {
        for (uint8_t i = 0u; i < PATCH_MAX_LEVELS; ++i) {
            if (point_in_rect(x, y, lay.level_dots[i])) { app->hover_btn = (int8_t)(10 + i); break; }
        }
    }

    if (app->drag_rule >= 0) {
        app->drag_y = y;
        if (fabsf(y - app->drag_start_y) > 8.0f) {
            app->dragging = true;
            app->selected_rule = app->drag_rule;
        }
        if (app->dragging && app->prog.num_patches > 1u) {
            float chip_center_y = y - app->drag_offset_y + lay.rule_rects[0].h * 0.5f;
            int8_t target = app->drag_rule;
            float best = 1e9f;
            uint8_t lim = app->prog.num_patches < 12u ? app->prog.num_patches : 12u;
            for (uint8_t i = 0u; i < lim; ++i) {
                float cy = lay.rule_rects[i].y + lay.rule_rects[i].h * 0.5f;
                float d = fabsf(chip_center_y - cy);
                if (d < best) { best = d; target = (int8_t)i; }
            }
            if (target != app->drag_rule) {
                app_move_rule(app, (uint8_t)app->drag_rule, (uint8_t)target);
                app->drag_rule = target;
                app->selected_rule = target;
            }
        }
    }
}

void app_pointer_up(AppState *app, float x, float y, float win_w, float win_h) {
    app->last_w = win_w;
    app->last_h = win_h;
    (void)x; (void)y;
    if (app->drag_rule >= 0) {
        if (!app->dragging) {
            if (app->selected_rule < 0) {
                app->selected_rule = app->drag_rule;
            } else if (app->selected_rule == app->drag_rule) {
                app->popover_open = !app->popover_open;
            } else {
                app_swap_rules(app, (uint8_t)app->selected_rule, (uint8_t)app->drag_rule);
                app->selected_rule = -1;
                app->popover_open = false;
            }
        }
        app->drag_rule = -1;
        app->dragging = false;
    }
}
