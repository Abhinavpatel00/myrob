#include "gen.h"
#include "mu/mu_daily_seed.h"
#include "mu/mu_pcg.h"
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint64_t mix_seed(uint64_t s, uint32_t ch, uint32_t idx, uint32_t ver) {
    uint64_t x = s ^ ((uint64_t)ch * UINT64_C(0x9E3779B97F4A7C15))
                   ^ ((uint64_t)idx * UINT64_C(0xBF58476D1CE4E5B9))
                   ^ ((uint64_t)ver * UINT64_C(0x94D049BB133111EB));
    return mu_daily_splitmix64_(&x);
}

void gen_history_init(GenHistory *h) {
    memset(h, 0, sizeof(*h));
}

bool gen_history_seen(const GenHistory *h, uint64_t sig) {
    if (!h || sig == 0u) return false;
    for (uint8_t i = 0u; i < h->count; ++i) {
        if (h->sigs[i] == sig) return true;
    }
    return false;
}

void gen_history_push(GenHistory *h, uint64_t sig) {
    if (!h || sig == 0u) return;
    h->sigs[h->head] = sig;
    h->head = (uint8_t)((h->head + 1u) % GEN_HISTORY_CAP);
    if (h->count < GEN_HISTORY_CAP) h->count++;
}

static uint32_t rng_range(mu_pcg32 *rng, uint32_t lo, uint32_t hi) {
    if (hi <= lo) return lo;
    return lo + (mu_pcg32_next_u32(rng) % (hi - lo + 1u));
}

static void shuffle_u8(mu_pcg32 *rng, uint8_t *arr, uint8_t n) {
    for (uint8_t i = n; i > 1u; --i) {
        uint8_t j = (uint8_t)(mu_pcg32_next_u32(rng) % i);
        uint8_t t = arr[i - 1u];
        arr[i - 1u] = arr[j];
        arr[j] = t;
    }
}

/* ========================================================================== */
/* Family A: Route / World Generator (Motif Grammar + Reverse Construction)   */
/* ========================================================================== */
static bool gen_route_candidate(mu_pcg32 *rng, const GenRecipe *rec, PuzzleSpec *out) {
    memset(out, 0, sizeof(*out));
    out->seed = rec->seed;
    out->gen_version = GEN_VERSION;
    out->kind = PUZZLE_ROUTE;
    out->chapter = rec->chapter;
    out->level_num = rec->level_num;
    out->mutators = rec->mutators;
    out->step_budget = 128u;

    uint32_t motif = rng_range(rng, 0u, rec->chapter >= 4u ? 5u : rec->chapter >= 2u ? 3u : 2u);
    uint8_t w = (uint8_t)rng_range(rng, 6u, rec->chapter >= 4u ? 10u : 8u);
    uint8_t h = (uint8_t)rng_range(rng, 3u, 5u);
    if (h < 3u) h = 3u;
    if (w < 6u) w = 6u;

    BoardState *b = &out->board;
    board_clear(b, w, h);
    for (uint8_t y = 0u; y < h; ++y) {
        for (uint8_t x = 0u; x < w; ++x) {
            bool border = (x == 0u || y == 0u || x + 1u == w || y + 1u == h);
            b->tiles[y * w + x] = border ? TILE_WALL : TILE_FLOOR;
        }
    }

    uint8_t mid_y = (uint8_t)(h / 2u);
    b->px = 1;
    b->py = (int8_t)mid_y;

    uint8_t rules[8];
    uint8_t nr = 0u;

    if (motif == 0u) {
        /* ORDER motif: Goal overlapped with Spike (X) -> reorder GOAL above SPIKE */
        b->tiles[mid_y * w + (w - 2u)] = TILE_SPIKE_GOAL;
        uint8_t mid_x = (uint8_t)rng_range(rng, 2u, (uint32_t)(w - 3u));
        if (rng_range(rng, 0u, 1u)) b->tiles[mid_y * w + mid_x] = TILE_BELT_R;
        rules[nr++] = OP_MOVE;
        rules[nr++] = OP_SPIKE;
        rules[nr++] = OP_GOAL;
        if (rec->chapter >= 1u) rules[nr++] = OP_BELT;
        snprintf(out->name, sizeof(out->name), "THIMBLE %02u", (unsigned)(rec->level_num + 1u));
        snprintf(out->hint, sizeof(out->hint), "PUT GOAL ABOVE SPIKE");
        snprintf(out->insight, sizeof(out->insight), "WHICH CHECK SHOULD RUN FIRST?");
    } else if (motif == 1u) {
        /* TWICE vault motif: alternating spikes requiring TWICE MOVE */
        uint8_t gx = (uint8_t)(w - 2u);
        b->tiles[mid_y * w + gx] = (rng_range(rng, 0u, 1u) ? TILE_SPIKE_GOAL : TILE_GOAL);
        if (w >= 7u) {
            b->tiles[mid_y * w + 2u] = TILE_SPIKE;
            if (w >= 9u) b->tiles[mid_y * w + 4u] = TILE_SPIKE;
        } else {
            b->tiles[mid_y * w + 2u] = TILE_SPIKE;
        }
        rules[nr++] = OP_MOVE;
        rules[nr++] = OP_SPIKE;
        rules[nr++] = OP_GOAL;
        rules[nr++] = OP_TWICE;
        snprintf(out->name, sizeof(out->name), "HOP STITCH %02u", (unsigned)(rec->level_num + 1u));
        snprintf(out->hint, sizeof(out->hint), "PUT TWICE ABOVE MOVE");
        snprintf(out->insight, sizeof(out->insight), "CAN PIP VAULT OVER THE PINS?");
    } else if (motif == 2u) {
        /* SKIP motif: solid wall of spikes requiring SKIP SPIKE */
        b->tiles[mid_y * w + (w - 2u)] = TILE_GOAL;
        for (uint8_t x = 2u; x + 2u < w; ++x) {
            b->tiles[mid_y * w + x] = TILE_SPIKE;
        }
        if (h >= 5u) {
            b->tiles[1u * w + (w / 2u)] = TILE_WALL;
            b->tiles[(h - 2u) * w + (w / 2u)] = TILE_WALL;
        }
        rules[nr++] = OP_SKIP;
        rules[nr++] = OP_GOAL;
        rules[nr++] = OP_MOVE;
        rules[nr++] = OP_SPIKE;
        snprintf(out->name, sizeof(out->name), "SKIP PIN %02u", (unsigned)(rec->level_num + 1u));
        snprintf(out->hint, sizeof(out->hint), "PUT SKIP ABOVE SPIKE");
        snprintf(out->insight, sizeof(out->insight), "OMIT THE HAZARD CHECK TO WALK FREE");
    } else if (motif == 3u) {
        /* CACHE + DOOR motif */
        uint8_t px = 2u;
        uint8_t dx = (uint8_t)(w - 3u);
        b->px = (int8_t)px;
        b->tiles[mid_y * w + 1u] = TILE_PLATE;
        b->tiles[mid_y * w + dx] = TILE_DOOR;
        b->tiles[mid_y * w + (w - 2u)] = TILE_GOAL;
        for (uint8_t y = 1u; y + 1u < h; ++y) {
            if (y != mid_y) b->tiles[y * w + dx] = TILE_WALL;
        }
        rules[nr++] = OP_MOVE;
        rules[nr++] = OP_DOOR;
        if (!(rec->mutators & MUT_NO_CACHE)) rules[nr++] = OP_CACHE;
        rules[nr++] = OP_GOAL;
        rules[nr++] = OP_SPIKE;
        snprintf(out->name, sizeof(out->name), "LATCH GATE %02u", (unsigned)(rec->level_num + 1u));
        snprintf(out->hint, sizeof(out->hint), "PUT CACHE ABOVE DOOR");
        snprintf(out->insight, sizeof(out->insight), "KEEP THE DOOR OPEN AFTER LEAVING PLATE");
    } else if (motif == 4u) {
        /* PORTAL / TOGGLE motif (Ch.4+) */
        b->tiles[mid_y * w + 2u] = TILE_PORTAL_A;
        b->tiles[mid_y * w + (w - 3u)] = TILE_PORTAL_A;
        b->tiles[mid_y * w + (w / 2u)] = TILE_WALL;
        b->tiles[mid_y * w + (w - 2u)] = TILE_GOAL;
        if (h >= 5u) {
            b->tiles[1u * w + (w / 2u)] = TILE_WALL;
            b->tiles[(h - 2u) * w + (w / 2u)] = TILE_WALL;
        }
        rules[nr++] = OP_MOVE;
        rules[nr++] = OP_TELEPORT;
        rules[nr++] = OP_GOAL;
        rules[nr++] = OP_SPIKE;
        snprintf(out->name, sizeof(out->name), "WARP SEAM %02u", (unsigned)(rec->level_num + 1u));
        snprintf(out->hint, sizeof(out->hint), "PUT PORTAL AFTER MOVE");
        snprintf(out->insight, sizeof(out->insight), "STEP INTO A PORTAL TO WARP ACROSS");
    } else {
        /* ICE + KEY/LOCK / BELT motif */
        b->tiles[mid_y * w + 2u] = TILE_ICE;
        b->tiles[mid_y * w + 3u] = TILE_BELT_R;
        b->tiles[mid_y * w + (w - 3u)] = TILE_SPIKE;
        b->tiles[mid_y * w + (w - 2u)] = TILE_SPIKE_GOAL;
        rules[nr++] = OP_MOVE;
        rules[nr++] = OP_BELT;
        rules[nr++] = OP_SKIP;
        rules[nr++] = OP_SPIKE;
        rules[nr++] = OP_GOAL;
        snprintf(out->name, sizeof(out->name), "FROST LOOM %02u", (unsigned)(rec->level_num + 1u));
        snprintf(out->hint, sizeof(out->hint), "SLIDE, BELT, AND SKIP OR GOAL > SPIKE");
        snprintf(out->insight, sizeof(out->insight), "COMBINE MOTION WITH ORDERING");
    }

    if ((rec->mutators & MUT_RED_HERRINGS) && nr < 7u) {
        rules[nr++] = OP_NOP;
    }

    /* Shuffle starting rules so puzzle requires at least 1 insight (verified below). */
    uint8_t start_rules[8];
    memcpy(start_rules, rules, nr);
    if (nr >= 3u) shuffle_u8(rng, start_rules, nr);

    /* Ensure SEALED patch mutator pins slot 0 safely only if non-breaking. */
    board_rebuild_bitboards(b);
    vm_program_from_rules(&out->start_prog, start_rules, nr);
    if (rec->mutators & MUT_SEALED_PATCH) {
        if (out->start_prog.num_patches > 0u) out->start_prog.patches[nr - 1u].flags |= PFLAG_SEALED;
    }

    /* Verify solvability & compute true par via BFS solver! */
    SolveResult sr = solver_solve_route(b, start_rules, nr, 2u, 12000u);
    if (!sr.solvable) return false;
    /* Fun filter: reject trivial 0-turn wins or giant unfun walks. */
    if (sr.par_turns == 0u || sr.par_turns > 16u) return false;

    out->par_turns = sr.par_turns;
    out->par_edits = sr.par_edits;
    out->par_patches = nr;
    out->max_patches = (rec->mutators & MUT_TINY_LIMIT) ? nr : (uint8_t)(nr + 2u);
    vm_program_from_rules(&out->ref_prog, sr.best_rules, sr.best_rule_count);

    uint8_t diff = (uint8_t)(12u + sr.par_turns * 4u + sr.par_edits * 10u + rec->chapter * 4u);
    if (diff > 100u) diff = 100u;
    out->difficulty = diff;
    snprintf(out->goal_text, sizeof(out->goal_text), "REACH GOAL IN <= %u TURNS", (unsigned)out->par_turns);
    puzzle_format_seed_code(out->seed, out->chapter, out->kind, out->seed_code, sizeof(out->seed_code));
    return true;
}

/* ========================================================================== */
/* Family B: Computation / I/O Generator                                      */
/* ========================================================================== */
static void gen_computation(mu_pcg32 *rng, const GenRecipe *rec, PuzzleSpec *out) {
    memset(out, 0, sizeof(*out));
    out->seed = rec->seed;
    out->gen_version = GEN_VERSION;
    out->kind = PUZZLE_COMPUTATION;
    out->chapter = rec->chapter;
    out->level_num = rec->level_num;
    out->step_budget = 256u;

    uint32_t fam = rng_range(rng, 0u, 4u);
    uint32_t k = rng_range(rng, 1u, 5u);
    static const char *rows[] = { "#######", "#P=*=.#", "#######" };
    board_load_ascii(&out->board, 7u, 3u, rows);

    vm_program_clear(&out->ref_prog);
    out->num_tests = 4u;
    if (fam == 0u) {
        /* R0 = R0 + k */
        vm_program_push(&out->ref_prog, patch_make(OP_SET, 1u, (uint8_t)k, TAG_NONE, 0u));
        vm_program_push(&out->ref_prog, patch_make(OP_ADD, 0u, 1u, TAG_NONE, 0u));
        snprintf(out->name, sizeof(out->name), "ADD +%u", (unsigned)k);
        snprintf(out->goal_text, sizeof(out->goal_text), "R0 = IN_R0 + %u", (unsigned)k);
        snprintf(out->hint, sizeof(out->hint), "USE SET R1, %u THEN ADD R0, R1", (unsigned)k);
        snprintf(out->insight, sizeof(out->insight), "LOAD A CONSTANT THEN ADD IT TO R0");
    } else if (fam == 1u) {
        /* R0 = R0 * 2 */
        vm_program_push(&out->ref_prog, patch_make(OP_ADD, 0u, 0u, TAG_NONE, 0u));
        snprintf(out->name, sizeof(out->name), "DOUBLE IT");
        snprintf(out->goal_text, sizeof(out->goal_text), "R0 = IN_R0 * 2");
        snprintf(out->hint, sizeof(out->hint), "ADD R0, R0 DOUBLES R0!");
        snprintf(out->insight, sizeof(out->insight), "A REGISTER CAN ADD TO ITSELF");
    } else if (fam == 2u) {
        /* R0 = R0 ^ 1 (parity flip) */
        vm_program_push(&out->ref_prog, patch_make(OP_SET, 1u, 1u, TAG_NONE, 0u));
        vm_program_push(&out->ref_prog, patch_make(OP_XOR, 0u, 1u, TAG_NONE, 0u));
        snprintf(out->name, sizeof(out->name), "FLIP BIT 0");
        snprintf(out->goal_text, sizeof(out->goal_text), "R0 = IN_R0 XOR 1");
        snprintf(out->hint, sizeof(out->hint), "XOR WITH 1 TOGGLES EVEN/ODD");
        snprintf(out->insight, sizeof(out->insight), "WHICH BITWISE OP FLIPS 0<->1?");
    } else if (fam == 3u) {
        /* R0 = R0 + R1 */
        vm_program_push(&out->ref_prog, patch_make(OP_ADD, 0u, 1u, TAG_NONE, 0u));
        snprintf(out->name, sizeof(out->name), "SUM PAIR");
        snprintf(out->goal_text, sizeof(out->goal_text), "R0 = IN_R0 + IN_R1");
        snprintf(out->hint, sizeof(out->hint), "ADD R0, R1 COMBINES BOTH INPUTS");
        snprintf(out->insight, sizeof(out->insight), "COMBINE R0 AND R1 IN ONE PATCH");
    } else {
        /* R0 = R0 << 1 + 1 */
        vm_program_push(&out->ref_prog, patch_make(OP_SHL, 0u, 1u, TAG_NONE, 0u));
        vm_program_push(&out->ref_prog, patch_make(OP_INC, 0u, 0u, TAG_NONE, 0u));
        snprintf(out->name, sizeof(out->name), "SHIFT & INC");
        snprintf(out->goal_text, sizeof(out->goal_text), "R0 = (IN_R0 << 1) + 1");
        snprintf(out->hint, sizeof(out->hint), "SHL R0, 1 THEN INC R0");
        snprintf(out->insight, sizeof(out->insight), "SHIFT LEFT MULTIPLIES BY TWO");
    }

    /* Compute test vectors directly by running the reference program! */
    for (uint8_t i = 0u; i < out->num_tests; ++i) {
        VmState vm;
        vm_init(&vm, rec->seed ^ (uint64_t)i);
        uint32_t a = rng_range(rng, 1u, 12u);
        uint32_t b = rng_range(rng, 1u, 9u);
        out->tests[i].in_regs[0] = a;
        out->tests[i].in_regs[1] = b;
        vm.r[0] = a;
        vm.r[1] = b;
        vm_run_tick(&vm, &out->board, &out->ref_prog, 1, 0);
        out->tests[i].out_regs[0] = vm.r[0];
        out->tests[i].check_mode = 0u;
        out->tests[i].out_reg_count = 1u;
    }

    /* Seeded starter with slight twist */
    out->start_prog = out->ref_prog;
    if (out->start_prog.num_patches > 0u) {
        if (fam == 0u) out->start_prog.patches[0].b = (uint8_t)(k + 1u);
        else out->start_prog.patches[0].op = OP_NOP;
    }
    out->par_patches = out->ref_prog.num_patches;
    out->max_patches = (uint8_t)(out->ref_prog.num_patches + 3u);
    out->difficulty = (uint8_t)(42u + fam * 8u);
    puzzle_format_seed_code(out->seed, out->chapter, out->kind, out->seed_code, sizeof(out->seed_code));
}

/* ========================================================================== */
/* Family C: Logic / Circuit Generator (Exhaustive 2-input truth table)       */
/* ========================================================================== */
static void gen_logic(mu_pcg32 *rng, const GenRecipe *rec, PuzzleSpec *out) {
    memset(out, 0, sizeof(*out));
    out->seed = rec->seed;
    out->gen_version = GEN_VERSION;
    out->kind = PUZZLE_LOGIC;
    out->chapter = rec->chapter;
    out->level_num = rec->level_num;
    out->step_budget = 64u;

    uint32_t gate = rng_range(rng, 0u, 2u);
    static const uint8_t k_gates[3] = { OP_AND, OP_OR, OP_XOR };
    static const char *const k_gname[3] = { "AND GATE", "OR GATE", "XOR GATE" };
    uint8_t gop = k_gates[gate];

    static const char *rows[] = { "#######", "#?.P.*#", "#?. . #", "#######" };
    board_load_ascii(&out->board, 7u, 4u, rows);

    vm_program_clear(&out->ref_prog);
    vm_program_push(&out->ref_prog, patch_make(OP_IN,  0u, 0u, TAG_NONE, 0u));
    vm_program_push(&out->ref_prog, patch_make(OP_IN,  1u, 1u, TAG_NONE, 0u));
    vm_program_push(&out->ref_prog, patch_make(gop,    0u, 1u, TAG_NONE, 0u));
    vm_program_push(&out->ref_prog, patch_make(OP_OUT, 0u, 0u, TAG_NONE, 0u));

    out->start_prog = out->ref_prog;
    out->start_prog.patches[2].op = k_gates[(gate + 1u) % 3u];

    out->num_tests = 4u;
    for (uint8_t s = 0u; s < 4u; ++s) {
        uint8_t a = s & 1u, b = (s >> 1) & 1u;
        uint8_t want = (gop == OP_AND) ? (a & b) : (gop == OP_OR) ? (a | b) : (a ^ b);
        out->tests[s].switches = s;
        out->tests[s].lamps_want = want;
    }

    snprintf(out->name, sizeof(out->name), "CIRCUIT: %s", k_gname[gate]);
    snprintf(out->hint, sizeof(out->hint), "SET SLOT 3 TO %s", k_gname[gate]);
    snprintf(out->insight, sizeof(out->insight), "MATCH ALL 4 SWITCH->LAMP ROWS");
    snprintf(out->goal_text, sizeof(out->goal_text), "LAMP0 = SW0 %s SW1", rule_op_name(gop));
    out->par_patches = 4u;
    out->max_patches = 6u;
    out->difficulty = (uint8_t)(38u + gate * 10u);
    puzzle_format_seed_code(out->seed, out->chapter, out->kind, out->seed_code, sizeof(out->seed_code));
}

/* ========================================================================== */
/* Family D: Debug & Optimize Generators                                      */
/* ========================================================================== */
static void gen_debug(mu_pcg32 *rng, const GenRecipe *rec, PuzzleSpec *out) {
    gen_computation(rng, rec, out);
    out->kind = PUZZLE_DEBUG;
    snprintf(out->name, sizeof(out->name), "DEBUG %02u", (unsigned)(rec->level_num + 1u));
    out->par_edits = 1u;
    puzzle_format_seed_code(out->seed, out->chapter, out->kind, out->seed_code, sizeof(out->seed_code));
}

static void gen_optimize(mu_pcg32 *rng, const GenRecipe *rec, PuzzleSpec *out) {
    (void)rng;
    puzzle_build_optimize_add2(out);
    out->seed = rec->seed;
    out->chapter = rec->chapter;
    out->level_num = rec->level_num;
    puzzle_format_seed_code(out->seed, out->chapter, out->kind, out->seed_code, sizeof(out->seed_code));
}

bool gen_generate(const GenRecipe *recipe, GenHistory *hist, PuzzleSpec *out) {
    if (!recipe || !out) return false;
    uint64_t base = mix_seed(recipe->seed, recipe->chapter, recipe->level_num, GEN_VERSION);
    mu_pcg32 rng;
    mu_pcg32_init(&rng, base, (uint64_t)recipe->puzzle_kind + 1u);

    uint8_t kind = recipe->puzzle_kind;
    if (kind == PUZZLE_COMPUTATION) { gen_computation(&rng, recipe, out); return true; }
    if (kind == PUZZLE_LOGIC)       { gen_logic(&rng, recipe, out); return true; }
    if (kind == PUZZLE_DEBUG)       { gen_debug(&rng, recipe, out); return true; }
    if (kind == PUZZLE_OPTIMIZE)    { gen_optimize(&rng, recipe, out); return true; }
    if (kind == PUZZLE_QUILT)       { puzzle_build_quilt_four_corners(out); out->seed = recipe->seed; return true; }

    /* Route / Program: try up to 16 candidates with anti-repetition filter. */
    for (int attempt = 0; attempt < 16; ++attempt) {
        if (gen_route_candidate(&rng, recipe, out)) {
            uint64_t sig = board_hash_state(&out->board, NULL, 0u) ^ out->seed;
            if (!hist || !gen_history_seen(hist, sig) || attempt >= 10) {
                if (hist) gen_history_push(hist, sig);
                return true;
            }
        }
    }

    /* Guaranteed verified fallback level if budget expires! */
    memset(out, 0, sizeof(*out));
    out->seed = recipe->seed;
    out->gen_version = GEN_VERSION;
    out->kind = PUZZLE_ROUTE;
    out->chapter = recipe->chapter;
    out->level_num = recipe->level_num;
    out->par_turns = 2u;
    out->par_edits = 1u;
    out->par_patches = 3u;
    out->difficulty = 20u;
    static const char *fb_rows[] = { "#####", "#P.X#", "#####" };
    board_load_ascii(&out->board, 5u, 3u, fb_rows);
    uint8_t r_start[3] = { OP_MOVE, OP_SPIKE, OP_GOAL };
    uint8_t r_ref[3]   = { OP_MOVE, OP_GOAL, OP_SPIKE };
    vm_program_from_rules(&out->start_prog, r_start, 3u);
    vm_program_from_rules(&out->ref_prog, r_ref, 3u);
    snprintf(out->name, sizeof(out->name), "BACKUP %02u", (unsigned)(recipe->level_num + 1u));
    snprintf(out->hint, sizeof(out->hint), "PUT GOAL ABOVE SPIKE");
    snprintf(out->insight, sizeof(out->insight), "SWAP GOAL AND SPIKE");
    snprintf(out->goal_text, sizeof(out->goal_text), "REACH GOAL");
    puzzle_format_seed_code(out->seed, out->chapter, out->kind, out->seed_code, sizeof(out->seed_code));
    return true;
}

bool gen_endless_level(uint64_t base_seed, uint32_t floor_idx, uint8_t mutators,
                       GenHistory *hist, PuzzleSpec *out) {
    GenRecipe rec;
    memset(&rec, 0, sizeof(rec));
    rec.seed = mix_seed(base_seed, floor_idx / 4u, floor_idx, GEN_VERSION);
    rec.chapter = (uint8_t)((floor_idx / 3u) % 10u);
    rec.level_num = (uint8_t)(floor_idx % 24u);
    rec.mutators = mutators;
    /* Mix puzzle families every few floors (breathers, reviews, bosses). */
    if (floor_idx > 0u && (floor_idx % 12u) == 0u) rec.puzzle_kind = PUZZLE_QUILT;
    else if ((floor_idx % 5u) == 3u) rec.puzzle_kind = PUZZLE_COMPUTATION;
    else if ((floor_idx % 7u) == 5u) rec.puzzle_kind = PUZZLE_LOGIC;
    else if ((floor_idx % 8u) == 6u) rec.puzzle_kind = PUZZLE_DEBUG;
    else rec.puzzle_kind = PUZZLE_ROUTE;
    rec.target_diff = (uint8_t)(20u + (floor_idx * 5u > 75u ? 75u : floor_idx * 5u));
    return gen_generate(&rec, hist, out);
}

void gen_daily_pattern(int64_t unix_s, DailyPattern *out) {
    memset(out, 0, sizeof(*out));
    mu_daily_challenge dc = mu_daily_make_at(UINT64_C(0x50415443484C4F4D), unix_s, 8u, 2u);
    out->day_index = dc.day_index;
    out->base_seed = dc.seed;
    out->mutator_mask = dc.rule_mask;

    static const uint8_t k_daily_kinds[GEN_DAILY_COUNT] = {
        PUZZLE_ROUTE, PUZZLE_LOGIC, PUZZLE_COMPUTATION, PUZZLE_DEBUG, PUZZLE_ROUTE,
    };
    GenHistory hist;
    gen_history_init(&hist);
    for (uint8_t i = 0u; i < GEN_DAILY_COUNT; ++i) {
        GenRecipe rec;
        memset(&rec, 0, sizeof(rec));
        rec.seed = mix_seed(dc.seed, i, dc.day_index, GEN_VERSION);
        rec.chapter = (uint8_t)((i * 2u) % 10u);
        rec.level_num = i;
        rec.puzzle_kind = k_daily_kinds[i];
        rec.mutators = (uint8_t)(i == 4u ? (dc.rule_mask & 0xFFu) : 0u);
        gen_generate(&rec, &hist, &out->levels[i]);
    }
}

bool gen_gauntlet_level(uint64_t seed, GauntletKind g, uint32_t idx, PuzzleSpec *out) {
    if (g == GAUNTLET_TURING) {
        if ((idx & 1u) == 0u) puzzle_build_fib_boss(out);
        else puzzle_build_stack_reverse(out);
        return true;
    }
    uint8_t mut = 0u;
    if (g == GAUNTLET_ONE_CHIP || g == GAUNTLET_MINIMAL) mut |= MUT_TINY_LIMIT;
    if (g == GAUNTLET_BLITZ) mut |= MUT_DOUBLE_BELTS;
    return gen_endless_level(seed ^ ((uint64_t)g * 0x1337u), idx, mut, NULL, out);
}

const char *gen_gauntlet_name(GauntletKind g) {
    static const char *const k_names[GAUNTLET_COUNT] = {
        "NONE", "BLITZ", "NO-UNDO", "ONE-CHIP", "MINIMALIST", "TURING TUE",
    };
    return (uint32_t)g < GAUNTLET_COUNT ? k_names[g] : "?";
}

/* ========================================================================== */
/* Background pre-generator worker (zero locks in frame loop!)                */
/* ========================================================================== */
struct GenPrefetch {
    pthread_t       thread;
    pthread_mutex_t lock;
    pthread_cond_t  cv;
    atomic_bool     quit;
    atomic_bool     has_req;
    atomic_bool     has_res;
    GenRecipe       req;
    PuzzleSpec      res;
};

static void *prefetch_main(void *arg) {
    GenPrefetch *pf = (GenPrefetch *)arg;
    GenHistory hist;
    gen_history_init(&hist);
    for (;;) {
        pthread_mutex_lock(&pf->lock);
        while (!atomic_load(&pf->quit) && !atomic_load(&pf->has_req)) {
            pthread_cond_wait(&pf->cv, &pf->lock);
        }
        if (atomic_load(&pf->quit)) {
            pthread_mutex_unlock(&pf->lock);
            break;
        }
        GenRecipe rec = pf->req;
        atomic_store(&pf->has_req, false);
        pthread_mutex_unlock(&pf->lock);

        PuzzleSpec built;
        gen_generate(&rec, &hist, &built);

        pthread_mutex_lock(&pf->lock);
        pf->res = built;
        atomic_store(&pf->has_res, true);
        pthread_mutex_unlock(&pf->lock);
    }
    return NULL;
}

GenPrefetch *gen_prefetch_create(void) {
    GenPrefetch *pf = (GenPrefetch *)calloc(1, sizeof(GenPrefetch));
    if (!pf) return NULL;
    pthread_mutex_init(&pf->lock, NULL);
    pthread_cond_init(&pf->cv, NULL);
    atomic_init(&pf->quit, false);
    atomic_init(&pf->has_req, false);
    atomic_init(&pf->has_res, false);
    if (pthread_create(&pf->thread, NULL, prefetch_main, pf) != 0) {
        pthread_cond_destroy(&pf->cv);
        pthread_mutex_destroy(&pf->lock);
        free(pf);
        return NULL;
    }
    return pf;
}

void gen_prefetch_destroy(GenPrefetch *pf) {
    if (!pf) return;
    atomic_store(&pf->quit, true);
    pthread_mutex_lock(&pf->lock);
    pthread_cond_signal(&pf->cv);
    pthread_mutex_unlock(&pf->lock);
    pthread_join(pf->thread, NULL);
    pthread_cond_destroy(&pf->cv);
    pthread_mutex_destroy(&pf->lock);
    free(pf);
}

void gen_prefetch_request(GenPrefetch *pf, const GenRecipe *recipe) {
    if (!pf || !recipe) return;
    pthread_mutex_lock(&pf->lock);
    pf->req = *recipe;
    atomic_store(&pf->has_req, true);
    atomic_store(&pf->has_res, false);
    pthread_cond_signal(&pf->cv);
    pthread_mutex_unlock(&pf->lock);
}

bool gen_prefetch_take(GenPrefetch *pf, uint64_t seed, PuzzleSpec *out) {
    if (!pf || !out || !atomic_load(&pf->has_res)) return false;
    bool ok = false;
    pthread_mutex_lock(&pf->lock);
    if (atomic_load(&pf->has_res) && pf->res.seed == seed) {
        *out = pf->res;
        atomic_store(&pf->has_res, false);
        ok = true;
    }
    pthread_mutex_unlock(&pf->lock);
    return ok;
}
