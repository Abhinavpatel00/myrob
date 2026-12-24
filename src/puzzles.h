#ifndef PATCH_PUZZLES_H
#define PATCH_PUZZLES_H

/* All 8 puzzle families from plan.md §6 + test-vector runner, verifier,
 * 3-star rating (§8.2), and shareable PATCH-XXXX-XXXX seed/program codec. */

#include "board.h"
#include "vm.h"

#define PUZZLE_MAX_TESTS     8u
#define PUZZLE_MAX_QUILT     4u
#define PUZZLE_MAX_ALLOWED   16u
#define PUZZLE_MAX_IO        8u

typedef enum PuzzleKind {
    PUZZLE_ROUTE       = 0, /* original PATCH: reorder rules + move Pip to goal */
    PUZZLE_PROGRAM     = 1, /* write a loop/program to satisfy board goal/lamps */
    PUZZLE_COMPUTATION = 2, /* input tape/regs -> output tape/regs across test cases */
    PUZZLE_LOGIC       = 3, /* combinational truth-table circuit puzzle */
    PUZZLE_DEBUG       = 4, /* fix a seeded bug in a nearly-working program */
    PUZZLE_OPTIMIZE    = 5, /* shrink a working bloated program to hit par */
    PUZZLE_QUILT       = 6, /* one shared program must solve 2-4 rooms */
    PUZZLE_SANDBOX     = 7, /* free-play "The Loom" */
    PUZZLE_COUNT       = 8
} PuzzleKind;

/* Remix mutators (§7.2) */
#define MUT_DOUBLE_BELTS   0x01u
#define MUT_NO_CACHE       0x02u
#define MUT_RED_HERRINGS   0x04u
#define MUT_MYSTERY_CHIP   0x08u
#define MUT_MIRROR_CTRL    0x10u
#define MUT_SEALED_PATCH   0x20u
#define MUT_TINY_LIMIT     0x40u
#define MUT_RANDOM_INPUTS  0x80u

typedef struct TestCase {
    uint32_t in_regs[4];
    uint32_t out_regs[4];
    uint8_t  in_tape[PUZZLE_MAX_IO];
    uint8_t  out_tape[PUZZLE_MAX_IO];
    uint8_t  tape_len;
    uint8_t  check_mode; /* 0 = check R0..out_reg_count, 1 = check tape[0..tape_len], 2 = both */
    uint8_t  out_reg_count;
    uint8_t  switches;   /* bitmask for logic circuits */
    uint8_t  lamps_want; /* expected lamp bitmask for logic circuits */
} TestCase;

typedef struct PuzzleSpec {
    uint64_t    seed;
    uint32_t    gen_version;
    uint8_t     kind;        /* PuzzleKind */
    uint8_t     chapter;     /* 0..9 */
    uint8_t     level_num;   /* 0..23 in chapter */
    uint8_t     mutators;    /* MUT_* */
    uint8_t     is_boss;
    uint8_t     is_breather;
    uint8_t     par_turns;
    uint8_t     par_edits;
    uint8_t     par_patches;
    uint8_t     max_patches; /* budget for program/comp/opt puzzles */
    uint32_t    step_budget;
    uint8_t     coroutine_mode;
    uint8_t     theory_mode;
    uint8_t     difficulty;  /* 1..100 score */

    char        name[28];
    char        hint[96];
    char        insight[96];
    char        goal_text[64];
    char        seed_code[24];

    BoardState  board;
    Program     start_prog;
    Program     ref_prog;

    /* Allowed chip palette subset (for program/comp/logic/debug/opt) */
    uint8_t     num_allowed;
    uint8_t     allowed_ops[PUZZLE_MAX_ALLOWED];

    /* Test cases for COMPUTATION / LOGIC / DEBUG / OPTIMIZE / PROGRAM */
    uint8_t     num_tests;
    TestCase    tests[PUZZLE_MAX_TESTS];

    /* Multi-room Quilt boards (shared program) */
    uint8_t     num_rooms;
    BoardState  rooms[PUZZLE_MAX_QUILT];
} PuzzleSpec;

typedef struct VerifyResult {
    bool     passed;
    uint8_t  tests_passed;
    uint8_t  tests_total;
    uint8_t  first_fail_idx;
    uint32_t max_steps_used;
    uint8_t  patch_count;
    uint8_t  stars;         /* 0..3 per plan.md §8.2 */
    uint8_t  overflow;
    const char *summary;
} VerifyResult;

const char   *puzzle_kind_name(uint8_t kind);
const char   *puzzle_mutator_name(uint8_t bit);

/* Verify a player program against all test cases / quilt rooms / logic table. */
VerifyResult  puzzle_verify(const PuzzleSpec *spec, const Program *prog,
                            uint16_t turns_used, uint16_t edits_used, bool used_hint);

/* Compute 1..3 star rating per §8.2 (clear / elegance / perfection). */
uint8_t       puzzle_rate_stars(const PuzzleSpec *spec, const Program *prog,
                                uint16_t turns_used, uint16_t edits_used, bool used_hint);

/* Edit distance (simple Levenshtein-style mismatch count) between two programs. */
uint8_t       puzzle_program_edits(const Program *a, const Program *b);

/* Shareable seed string codec: "PATCH-XXXX-XXXX" (deterministic, versioned). */
void          puzzle_format_seed_code(uint64_t seed, uint8_t chapter, uint8_t kind, char *out, uint32_t cap);
bool          puzzle_parse_seed_code(const char *code, uint64_t *seed_out, uint8_t *chapter_out, uint8_t *kind_out);

/* Shareable base32 program export/import (compact, safe characters). */
uint32_t      puzzle_export_program(const Program *prog, char *out, uint32_t cap);
bool          puzzle_import_program(const char *str, Program *out);

/* Handcrafted showcase puzzles for Computation, Logic, Debug, Optimize, Quilt. */
void          puzzle_build_fib_boss(PuzzleSpec *out);
void          puzzle_build_logic_xor(PuzzleSpec *out);
void          puzzle_build_debug_countdown(PuzzleSpec *out);
void          puzzle_build_optimize_add2(PuzzleSpec *out);
void          puzzle_build_quilt_four_corners(PuzzleSpec *out);
void          puzzle_build_stack_reverse(PuzzleSpec *out);

#endif
