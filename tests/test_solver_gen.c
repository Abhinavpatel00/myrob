#include "board.h"
#include "chapters.h"
#include "gen.h"
#include "progress.h"
#include "puzzles.h"
#include "rules.h"
#include "solver.h"
#include "vm.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void test_solver_on_originals(void) {
    /* Level 1: ORDER */
    BoardState b;
    static const char *r1[] = { "#####", "#P.X#", "#####" };
    board_load_ascii(&b, 5u, 3u, r1);
    uint8_t rules1[3] = { OP_MOVE, OP_SPIKE, OP_GOAL };
    SolveResult sr1 = solver_solve_route(&b, rules1, 3u, 1u, 10000u);
    assert(sr1.solvable);
    assert(sr1.par_turns == 2u);
    assert(sr1.par_edits == 1u);

    /* Level 2: TWICE */
    static const char *r2[] = { "#######", "#P^.^G#", "#######" };
    board_load_ascii(&b, 7u, 3u, r2);
    uint8_t rules2[4] = { OP_MOVE, OP_SPIKE, OP_GOAL, OP_TWICE };
    SolveResult sr2 = solver_solve_route(&b, rules2, 4u, 2u, 15000u);
    assert(sr2.solvable);
    assert(sr2.par_turns == 2u);

    /* Level 3: SKIP */
    static const char *r3[] = { "#######", "#..#..#", "#P^^^G#", "#..#..#", "#######" };
    board_load_ascii(&b, 7u, 5u, r3);
    uint8_t rules3[4] = { OP_SKIP, OP_GOAL, OP_MOVE, OP_SPIKE };
    SolveResult sr3 = solver_solve_route(&b, rules3, 4u, 2u, 15000u);
    assert(sr3.solvable);
    assert(sr3.par_turns == 4u);

    /* Level 4: CACHE */
    static const char *r4[] = { "#######", "#...#.#", "#Po.DG#", "#...#.#", "#######" };
    board_load_ascii(&b, 7u, 5u, r4);
    uint8_t rules4[4] = { OP_MOVE, OP_DOOR, OP_CACHE, OP_GOAL };
    SolveResult sr4 = solver_solve_route(&b, rules4, 4u, 2u, 15000u);
    assert(sr4.solvable);
    assert(sr4.par_turns == 4u);

    /* 3-tier hints */
    Program p;
    vm_program_from_rules(&p, rules1, 3u);
    HintInfo h1 = solver_hint(&b, &p, NULL, 1u);
    HintInfo h2 = solver_hint(&b, &p, NULL, 2u);
    HintInfo h3 = solver_hint(&b, &p, NULL, 3u);
    assert(h1.text[0] && h2.text[0] && h3.text[0]);
}

static void test_showcase_puzzle_families(void) {
    PuzzleSpec spec;
    VerifyResult vr;

    /* Fibonacci boss (fail before fix, pass after) */
    puzzle_build_fib_boss(&spec);
    vr = puzzle_verify(&spec, &spec.start_prog, 1u, 0u, false);
    assert(!vr.passed);
    vr = puzzle_verify(&spec, &spec.ref_prog, 1u, 1u, false);
    assert(vr.passed && vr.stars == 3u);

    /* Logic XOR (exhaustive truth table) */
    puzzle_build_logic_xor(&spec);
    assert(!solver_verify_logic_exhaustive(&spec, &spec.start_prog, 2u));
    assert(solver_verify_logic_exhaustive(&spec, &spec.ref_prog, 2u));

    /* Debug countdown (fail before fix, pass after) */
    puzzle_build_debug_countdown(&spec);
    vr = puzzle_verify(&spec, &spec.start_prog, 1u, 0u, false);
    assert(!vr.passed && vr.overflow == 1u);
    vr = puzzle_verify(&spec, &spec.ref_prog, 1u, 1u, false);
    assert(vr.passed);

    /* Optimize (both pass, shrunk earns 3 stars) */
    puzzle_build_optimize_add2(&spec);
    VerifyResult v_bloat = puzzle_verify(&spec, &spec.start_prog, 1u, 0u, false);
    VerifyResult v_opt   = puzzle_verify(&spec, &spec.ref_prog, 1u, 0u, false);
    assert(v_bloat.passed && v_bloat.stars < 3u);
    assert(v_opt.passed && v_opt.stars == 3u);

    /* Multi-room Four Corners Quilt */
    puzzle_build_quilt_four_corners(&spec);
    vr = puzzle_verify(&spec, &spec.start_prog, 1u, 0u, false);
    assert(!vr.passed);
    vr = puzzle_verify(&spec, &spec.ref_prog, 4u, 0u, false);
    assert(vr.passed && vr.tests_passed == 4u);

    /* Stack reverse */
    puzzle_build_stack_reverse(&spec);
    vr = puzzle_verify(&spec, &spec.ref_prog, 1u, 0u, false);
    assert(vr.passed && vr.tests_passed == 2u);
}

static void test_bounded_synthesizer(void) {
    /* Synthesize a 2-patch program that computes R0 = R0 + 2 */
    PuzzleSpec spec;
    memset(&spec, 0, sizeof(spec));
    spec.kind = PUZZLE_COMPUTATION;
    spec.step_budget = 32u;
    spec.num_allowed = 2u;
    spec.allowed_ops[0] = OP_INC;
    spec.allowed_ops[1] = OP_ADD;
    spec.num_tests = 3u;
    for (uint8_t i = 0u; i < 3u; ++i) {
        spec.tests[i].in_regs[0] = (uint32_t)(i + 1u);
        spec.tests[i].out_regs[0] = (uint32_t)(i + 3u);
        spec.tests[i].check_mode = 0u;
        spec.tests[i].out_reg_count = 1u;
    }
    Program synth;
    uint32_t tested = 0u;
    bool ok = solver_synthesize(&spec, 3u, 5000u, &synth, &tested);
    assert(ok);
    assert(synth.num_patches == 2u);
    assert(puzzle_verify(&spec, &synth, 1u, 0u, false).passed);
}

static void test_generator_1000_seeds(void) {
    GenHistory hist;
    gen_history_init(&hist);
    uint32_t route_ok = 0u, comp_ok = 0u, logic_ok = 0u;

    for (uint32_t i = 0u; i < 1000u; ++i) {
        GenRecipe rec;
        memset(&rec, 0, sizeof(rec));
        rec.seed = 0x10000ULL + i * 2654435761ULL;
        rec.chapter = (uint8_t)(i % 10u);
        rec.level_num = (uint8_t)(i % 24u);
        rec.puzzle_kind = (i % 10u == 7u) ? PUZZLE_COMPUTATION
                        : (i % 10u == 8u) ? PUZZLE_LOGIC
                        : (i % 10u == 9u) ? PUZZLE_DEBUG
                        : PUZZLE_ROUTE;

        PuzzleSpec sp;
        assert(gen_generate(&rec, &hist, &sp));
        assert(sp.board.w > 0u && sp.board.w <= BOARD_MAX_W);
        assert(sp.board.h > 0u && sp.board.h <= BOARD_MAX_H);
        assert(sp.board.px >= 0 && sp.board.px < (int)sp.board.w);
        assert(sp.board.py >= 0 && sp.board.py < (int)sp.board.h);
        assert(vm_validate_program(&sp.ref_prog).valid);

        /* Verify seed code round-trip! */
        uint64_t sd = 0u; uint8_t ch = 0u, kd = 0u;
        assert(puzzle_parse_seed_code(sp.seed_code, &sd, &ch, &kd));
        assert(ch == sp.chapter && kd == sp.kind);

        if (sp.kind == PUZZLE_ROUTE) {
            route_ok++;
        } else if (sp.kind == PUZZLE_COMPUTATION || sp.kind == PUZZLE_DEBUG) {
            assert(puzzle_verify(&sp, &sp.ref_prog, 1u, 0u, false).passed);
            comp_ok++;
        } else if (sp.kind == PUZZLE_LOGIC) {
            assert(solver_verify_logic_exhaustive(&sp, &sp.ref_prog, 2u));
            logic_ok++;
        }
    }
    assert(route_ok > 600u && comp_ok > 150u && logic_ok >= 100u);

    /* Determinism check */
    GenRecipe r;
    memset(&r, 0, sizeof(r));
    r.seed = 424242ULL; r.chapter = 3u; r.puzzle_kind = PUZZLE_ROUTE;
    PuzzleSpec a, b;
    gen_generate(&r, NULL, &a);
    gen_generate(&r, NULL, &b);
    assert(a.board.w == b.board.w && a.board.h == b.board.h && a.par_turns == b.par_turns);
    assert(memcmp(a.board.tiles, b.board.tiles, sizeof(a.board.tiles)) == 0);
}

static void test_daily_codecs_and_save(void) {
    /* Daily Pattern determinism */
    DailyPattern d1, d2;
    gen_daily_pattern(1700000000LL, &d1);
    gen_daily_pattern(1700000000LL, &d2);
    assert(d1.day_index == d2.day_index && d1.base_seed == d2.base_seed);
    assert(d1.mutator_mask == d2.mutator_mask);

    /* Program export/import round-trip */
    Program orig, decoded;
    vm_sample_fibonacci(&orig, 7u);
    char str[512];
    assert(puzzle_export_program(&orig, str, sizeof(str)) > 0u);
    assert(puzzle_import_program(str, &decoded));
    assert(decoded.num_patches == orig.num_patches);
    assert(puzzle_program_edits(&orig, &decoded) == 0u);

    /* Progress save/load via mu_save + corruption rejection + forgiving retention */
    ProgressData p1, p2;
    progress_init_defaults(&p1);
    progress_record_win(&p1, 0u, 0u, 3u, 2u);
    progress_record_win(&p1, 1u, 2u, 2u, 5u);
    progress_record_win(&p1, 2u, 0u, 3u, 4u);
    progress_record_win(&p1, 3u, 0u, 3u, 4u);
    p1.endless_best_floor = 12u;
    p1.opts.colorblind_mode = 1u;
    p1.opts.music_volume = 0.35f;
    progress_daily_checkin(&p1, 1700000000LL);
    progress_daily_checkin(&p1, 1700086400LL); /* next day -> streak 2 */
    assert(p1.retention.streak == 2u);
    progress_daily_checkin(&p1, 1699990000LL); /* backwards clock skew safe */
    assert(p1.retention.streak == 2u);

    uint8_t buf[4096];
    uint32_t bytes = 0u;
    assert(progress_encode(&p1, buf, sizeof(buf), &bytes));
    assert(progress_decode(&p2, buf, bytes));
    assert(progress_total_stars(&p2) == progress_total_stars(&p1));
    assert(p2.endless_best_floor == 12u);
    assert(p2.opts.colorblind_mode == 1u);
    assert(p2.retention.streak == 2u);
    assert(p2.unlocked_outfits & (1u << 1)); /* 10+ stars unlocked Thimble hat! */

    /* Flip a byte -> CRC32C MUST reject! */
    buf[bytes / 2u] ^= 0x55u;
    assert(!progress_decode(&p2, buf, bytes));

    /* Chapter palette & colorblind helper smoke */
    for (uint8_t c = 0u; c < PATCH_NUM_CHAPTERS; ++c) {
        assert(chapter_def(c)->name[0]);
        (void)chapter_accent_cb(chapter_palette(c)->accent, true);
    }

    /* Prefetch worker smoke */
    GenPrefetch *pf = gen_prefetch_create();
    assert(pf);
    GenRecipe rec;
    memset(&rec, 0, sizeof(rec));
    rec.seed = 999999ULL; rec.chapter = 1u; rec.puzzle_kind = PUZZLE_ROUTE;
    gen_prefetch_request(pf, &rec);
    PuzzleSpec pref;
    int spins = 0;
    while (!gen_prefetch_take(pf, rec.seed, &pref) && spins < 5000000) spins++;
    gen_prefetch_destroy(pf);
}

int main(void) {
    test_solver_on_originals();
    test_showcase_puzzle_families();
    test_bounded_synthesizer();
    test_generator_1000_seeds();
    test_daily_codecs_and_save();
    puts("test_solver_gen: SOLVER, SYNTH, 1000-SEED PROP, DAILY, MU_SAVE + PREFETCH OK");
    return 0;
}
