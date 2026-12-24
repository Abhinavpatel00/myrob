#include "puzzles.h"
#include <stdio.h>
#include <string.h>

static const char *const k_kind_names[PUZZLE_COUNT] = {
    "ROUTE", "PROGRAM", "COMPUTE", "LOGIC", "DEBUG", "OPTIMIZE", "QUILT", "SANDBOX",
};

static const char *const k_mut_names[8] = {
    "2X BELTS", "NO CACHE", "HERRINGS", "MYSTERY", "MIRROR", "SEALED", "TINY PROG", "RAND IN",
};

static const char k_b32[33] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";

const char *puzzle_kind_name(uint8_t kind) {
    return kind < PUZZLE_COUNT ? k_kind_names[kind] : "?";
}

const char *puzzle_mutator_name(uint8_t bit) {
    return bit < 8u ? k_mut_names[bit] : "?";
}

uint8_t puzzle_program_edits(const Program *a, const Program *b) {
    uint8_t max_n = a->num_patches > b->num_patches ? a->num_patches : b->num_patches;
    uint8_t diff = 0u;
    for (uint8_t i = 0u; i < max_n; ++i) {
        if (i >= a->num_patches || i >= b->num_patches) { diff++; continue; }
        const Patch *pa = &a->patches[i];
        const Patch *pb = &b->patches[i];
        if (pa->op != pb->op || pa->a != pb->a || pa->b != pb->b || pa->tag != pb->tag ||
            ((pa->flags ^ pb->flags) & (uint8_t)~PFLAG_ONCE_FIRED) != 0u) {
            diff++;
        }
    }
    return diff;
}

uint8_t puzzle_rate_stars(const PuzzleSpec *spec, const Program *prog,
                          uint16_t turns_used, uint16_t edits_used, bool used_hint) {
    bool has_t = spec->par_turns > 0u;
    bool has_e = spec->par_edits > 0u;
    bool has_p = spec->par_patches > 0u;
    bool ok_t = !has_t || (turns_used <= spec->par_turns);
    bool ok_e = !has_e || (edits_used <= spec->par_edits);
    bool ok_p = !has_p || (prog->num_patches <= spec->par_patches);
    if (spec->kind == PUZZLE_OPTIMIZE || spec->kind == PUZZLE_COMPUTATION || spec->kind == PUZZLE_LOGIC) {
        if (ok_p && ok_e && !used_hint) return 3u;
        if (ok_p || (has_e && ok_e)) return 2u;
        return 1u;
    }
    uint8_t stars = 1u;
    if ((has_t && ok_t) || (has_e && ok_e)) stars = 2u;
    if (ok_t && ok_e && !used_hint) stars = 3u;
    return stars;
}

VerifyResult puzzle_verify(const PuzzleSpec *spec, const Program *prog,
                           uint16_t turns_used, uint16_t edits_used, bool used_hint) {
    VerifyResult res;
    memset(&res, 0, sizeof(res));
    res.patch_count = prog->num_patches;

    VmDiag diag = vm_validate_program(prog);
    if (!diag.valid) {
        res.summary = diag.reason ? diag.reason : "INVALID PROGRAM";
        return res;
    }
    if (spec->max_patches > 0u && prog->num_patches > spec->max_patches) {
        res.summary = "TOO MANY PATCHES";
        return res;
    }

    if (spec->kind == PUZZLE_QUILT && spec->num_rooms > 0u) {
        res.tests_total = spec->num_rooms;
        for (uint8_t r = 0u; r < spec->num_rooms; ++r) {
            BoardState b = spec->rooms[r];
            VmState vm;
            vm_init(&vm, spec->seed ^ (uint64_t)(r + 1u));
            vm.step_budget = spec->step_budget ? spec->step_budget : PATCH_DEFAULT_BUDGET;
            vm.coroutine_mode = spec->coroutine_mode;
            for (int t = 0; t < 16 && b.status == STATUS_PLAYING; ++t) {
                vm_run_tick(&vm, &b, prog, 1, 0);
                if (vm.steps > res.max_steps_used) res.max_steps_used = vm.steps;
                if (vm.overflow) { res.overflow = 1u; break; }
            }
            if (b.status == STATUS_WON) {
                res.tests_passed++;
            } else if (res.tests_passed == r) {
                res.first_fail_idx = r;
            }
        }
        res.passed = (res.tests_passed == res.tests_total);
        res.summary = res.passed ? "ALL QUILT ROOMS CLEAR" : "A ROOM FAILED";
    } else if (spec->num_tests > 0u) {
        res.tests_total = spec->num_tests;
        bool any_fail = false;
        for (uint8_t i = 0u; i < spec->num_tests; ++i) {
            const TestCase *tc = &spec->tests[i];
            VmState vm;
            vm_init(&vm, spec->seed ^ (uint64_t)(i + 1u));
            vm.step_budget = spec->step_budget ? spec->step_budget : PATCH_DEFAULT_BUDGET;
            BoardState b = spec->board;
            if (spec->kind == PUZZLE_LOGIC) {
                b.switch_mask = tc->switches;
                for (uint8_t s = 0u; s < 8u; ++s) {
                    b.switches_val[s] = (tc->switches >> s) & 1u;
                }
            }
            for (int k = 0; k < 4; ++k) vm.r[k] = tc->in_regs[k];
            if (tc->tape_len > 0u) {
                vm_reset_tape(&vm, tc->tape_len < 16u ? 16u : tc->tape_len, 4u, 0u);
                memcpy(vm.tape, tc->in_tape, tc->tape_len < PUZZLE_MAX_IO ? tc->tape_len : PUZZLE_MAX_IO);
            }
            vm_run_tick(&vm, &b, prog, 1, 0);
            if (vm.steps > res.max_steps_used) res.max_steps_used = vm.steps;
            if (vm.overflow || vm.stack_overflow) res.overflow = 1u;

            bool ok = !vm.overflow && !vm.stack_overflow;
            if (spec->kind == PUZZLE_LOGIC) {
                if ((b.lamp_mask & 0xFFu) != tc->lamps_want) ok = false;
            } else {
                if (tc->check_mode == 0u || tc->check_mode == 2u) {
                    uint8_t nr = tc->out_reg_count ? tc->out_reg_count : 1u;
                    if (nr > 4u) nr = 4u;
                    for (uint8_t k = 0u; k < nr; ++k) {
                        if (vm.r[k] != tc->out_regs[k]) ok = false;
                    }
                }
                if (tc->check_mode == 1u || tc->check_mode == 2u) {
                    uint8_t tl = tc->tape_len < PUZZLE_MAX_IO ? tc->tape_len : PUZZLE_MAX_IO;
                    for (uint8_t k = 0u; k < tl; ++k) {
                        if (vm.tape[k] != tc->out_tape[k]) ok = false;
                    }
                }
            }
            if (ok) {
                res.tests_passed++;
            } else if (!any_fail) {
                any_fail = true;
                res.first_fail_idx = i;
            }
        }
        res.passed = (res.tests_passed == res.tests_total);
        if (res.passed) res.summary = "ALL TESTS PASSED";
        else if (res.overflow) res.summary = "TANGLED THREAD (OVERFLOW)";
        else res.summary = "OUTPUT MISMATCH";
    } else {
        /* Route / Program board puzzle: passed iff board reached STATUS_WON externally. */
        res.tests_total = 1u;
        res.tests_passed = (spec->board.status == STATUS_WON) ? 1u : 0u;
        res.passed = (res.tests_passed == 1u);
        res.summary = res.passed ? "GOAL REACHED" : "NOT SOLVED YET";
    }

    if (res.passed) {
        res.stars = puzzle_rate_stars(spec, prog, turns_used, edits_used, used_hint);
    }
    return res;
}

void puzzle_format_seed_code(uint64_t seed, uint8_t chapter, uint8_t kind, char *out, uint32_t cap) {
    /* Encode chapter(4b), kind(3b), seed_lo(33b) into 8 base32 chars: PATCH-XXXX-XXXX */
    uint64_t packed = ((uint64_t)(chapter & 0x0Fu) << 36)
                    | ((uint64_t)(kind & 0x07u) << 33)
                    | (seed & ((UINT64_C(1) << 33) - 1u));
    char c[8];
    for (int i = 7; i >= 0; --i) {
        c[i] = k_b32[packed & 31u];
        packed >>= 5;
    }
    snprintf(out, cap, "PATCH-%c%c%c%c-%c%c%c%c", c[0], c[1], c[2], c[3], c[4], c[5], c[6], c[7]);
}

static int b32_val(char ch) {
    if (ch >= 'a' && ch <= 'z') ch = (char)(ch - 'a' + 'A');
    for (int i = 0; i < 32; ++i) {
        if (k_b32[i] == ch) return i;
    }
    return -1;
}

bool puzzle_parse_seed_code(const char *code, uint64_t *seed_out, uint8_t *chapter_out, uint8_t *kind_out) {
    if (!code) return false;
    const char *p = code;
    if (strncmp(p, "PATCH-", 6) == 0 || strncmp(p, "patch-", 6) == 0) p += 6;
    uint64_t packed = 0u;
    int got = 0;
    while (*p && got < 8) {
        if (*p == '-' || *p == ' ') { p++; continue; }
        int v = b32_val(*p++);
        if (v < 0) return false;
        packed = (packed << 5) | (uint64_t)v;
        got++;
    }
    if (got != 8) return false;
    if (chapter_out) *chapter_out = (uint8_t)((packed >> 36) & 0x0Fu);
    if (kind_out) *kind_out = (uint8_t)((packed >> 33) & 0x07u);
    if (seed_out) *seed_out = packed & ((UINT64_C(1) << 33) - 1u);
    return true;
}

uint32_t puzzle_export_program(const Program *prog, char *out, uint32_t cap) {
    /* 1 byte count + 5 bytes per patch, encoded as 2 hex chars per byte for readability. */
    uint32_t need = 2u + (uint32_t)prog->num_patches * 10u + 1u;
    if (cap < need) { if (cap) out[0] = '\0'; return 0u; }
    static const char hx[17] = "0123456789ABCDEF";
    uint32_t pos = 0u;
    out[pos++] = hx[(prog->num_patches >> 4) & 0xFu];
    out[pos++] = hx[prog->num_patches & 0xFu];
    for (uint8_t i = 0u; i < prog->num_patches; ++i) {
        const Patch *pt = &prog->patches[i];
        uint8_t bytes[5] = { pt->op, pt->a, pt->b, pt->tag, pt->flags };
        for (int k = 0; k < 5; ++k) {
            out[pos++] = hx[(bytes[k] >> 4) & 0xFu];
            out[pos++] = hx[bytes[k] & 0xFu];
        }
    }
    out[pos] = '\0';
    return pos;
}

static int hex_val(char ch) {
    if (ch >= '0' && ch <= '9') return ch - '0';
    if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
    if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
    return -1;
}

bool puzzle_import_program(const char *str, Program *out) {
    if (!str || !out) return false;
    size_t len = strlen(str);
    if (len < 2u || (len & 1u) != 0u) return false;
    int hi = hex_val(str[0]), lo = hex_val(str[1]);
    if (hi < 0 || lo < 0) return false;
    uint8_t n = (uint8_t)((hi << 4) | lo);
    if (n > PATCH_MAX_PROGRAM || len != (size_t)(2u + n * 10u)) return false;
    vm_program_clear(out);
    out->num_patches = n;
    for (uint8_t i = 0u; i < n; ++i) {
        uint8_t bytes[5];
        for (int k = 0; k < 5; ++k) {
            int a = hex_val(str[2u + i * 10u + (size_t)k * 2u]);
            int b = hex_val(str[2u + i * 10u + (size_t)k * 2u + 1u]);
            if (a < 0 || b < 0) return false;
            bytes[k] = (uint8_t)((a << 4) | b);
        }
        if (bytes[0] >= OP_COUNT) return false;
        out->patches[i] = patch_make(bytes[0], bytes[1], bytes[2], bytes[3], bytes[4]);
    }
    return true;
}

/* ========================================================================== */
/* Signature handcrafted showcase puzzles (plan.md §6 & §8.1 bosses)          */
/* ========================================================================== */

void puzzle_build_fib_boss(PuzzleSpec *out) {
    memset(out, 0, sizeof(*out));
    out->seed = 0xF1B006ULL;
    out->gen_version = 1u;
    out->kind = PUZZLE_COMPUTATION;
    out->chapter = 6u;
    out->is_boss = 1u;
    out->par_patches = 13u;
    out->max_patches = 16u;
    out->step_budget = 1024u;
    out->difficulty = 78u;
    strncpy(out->name, "FIB-O'-LANTERN", sizeof(out->name) - 1);
    strncpy(out->hint, "COMPUTE FIB(7) = 13 INTO R0", sizeof(out->hint) - 1);
    strncpy(out->insight, "KEEP (a, b) IN R0, R1 AND LOOP N TIMES", sizeof(out->insight) - 1);
    strncpy(out->goal_text, "SET R0 = FIB(7) = 13", sizeof(out->goal_text) - 1);
    puzzle_format_seed_code(out->seed, out->chapter, out->kind, out->seed_code, sizeof(out->seed_code));

    static const char *rows[] = {
        "#######",
        "#P=*=.#",
        "#######",
    };
    board_load_ascii(&out->board, 7u, 3u, rows);
    vm_sample_fibonacci(&out->ref_prog, 7u);
    out->start_prog = out->ref_prog;
    out->start_prog.patches[3].b = 4u; /* Starter has n=4; bump to 7 or rewrite! */

    out->num_tests = 1u;
    out->tests[0].check_mode = 0u;
    out->tests[0].out_reg_count = 1u;
    out->tests[0].out_regs[0] = 13u;
    out->num_allowed = 6u;
    out->allowed_ops[0] = OP_SET;
    out->allowed_ops[1] = OP_COPY;
    out->allowed_ops[2] = OP_ADD;
    out->allowed_ops[3] = OP_INC;
    out->allowed_ops[4] = OP_CMP;
    out->allowed_ops[5] = OP_JMP;
}

void puzzle_build_logic_xor(PuzzleSpec *out) {
    memset(out, 0, sizeof(*out));
    out->seed = 0x1091C1ULL;
    out->gen_version = 1u;
    out->kind = PUZZLE_LOGIC;
    out->chapter = 7u;
    out->par_patches = 4u;
    out->max_patches = 6u;
    out->step_budget = 64u;
    out->difficulty = 55u;
    strncpy(out->name, "STITCH XOR GATE", sizeof(out->name) - 1);
    strncpy(out->hint, "LIGHT LAMP 0 WHEN SW0 != SW1", sizeof(out->hint) - 1);
    strncpy(out->insight, "USE IN R0, IN R1, XOR R0, R1, OUT R0", sizeof(out->insight) - 1);
    strncpy(out->goal_text, "LAMP0 = SW0 XOR SW1", sizeof(out->goal_text) - 1);
    puzzle_format_seed_code(out->seed, out->chapter, out->kind, out->seed_code, sizeof(out->seed_code));

    static const char *rows[] = {
        "#######",
        "#?.P.*#",
        "#?. . #",
        "#######",
    };
    board_load_ascii(&out->board, 7u, 4u, rows);

    vm_program_clear(&out->ref_prog);
    vm_program_push(&out->ref_prog, patch_make(OP_IN,  0u, 0u, TAG_NONE, 0u));
    vm_program_push(&out->ref_prog, patch_make(OP_IN,  1u, 1u, TAG_NONE, 0u));
    vm_program_push(&out->ref_prog, patch_make(OP_XOR, 0u, 1u, TAG_NONE, 0u));
    vm_program_push(&out->ref_prog, patch_make(OP_OUT, 0u, 0u, TAG_NONE, 0u));

    /* Starter has OR instead of XOR (buggy!) */
    out->start_prog = out->ref_prog;
    out->start_prog.patches[2].op = OP_OR;

    out->num_tests = 4u;
    for (uint8_t s = 0u; s < 4u; ++s) {
        out->tests[s].switches = s;
        out->tests[s].lamps_want = (uint8_t)(((s & 1u) ^ ((s >> 1) & 1u)));
    }
    out->num_allowed = 6u;
    out->allowed_ops[0] = OP_IN;
    out->allowed_ops[1] = OP_OUT;
    out->allowed_ops[2] = OP_AND;
    out->allowed_ops[3] = OP_OR;
    out->allowed_ops[4] = OP_XOR;
    out->allowed_ops[5] = OP_NOT;
}

void puzzle_build_debug_countdown(PuzzleSpec *out) {
    memset(out, 0, sizeof(*out));
    out->seed = 0xDEB061ULL;
    out->gen_version = 1u;
    out->kind = PUZZLE_DEBUG;
    out->chapter = 5u;
    out->par_edits = 1u;
    out->par_patches = 4u;
    out->max_patches = 6u;
    out->step_budget = 64u;
    out->difficulty = 40u;
    strncpy(out->name, "BROKEN STITCH", sizeof(out->name) - 1);
    strncpy(out->hint, "FIX THE JUMP TARGET TO EXIT AT 0", sizeof(out->hint) - 1);
    strncpy(out->insight, "JZ/JNZ TARGETS SLOT 1, NOT SLOT 0!", sizeof(out->insight) - 1);
    strncpy(out->goal_text, "HALT WITH R0 = 0", sizeof(out->goal_text) - 1);
    puzzle_format_seed_code(out->seed, out->chapter, out->kind, out->seed_code, sizeof(out->seed_code));

    static const char *rows[] = {
        "#####",
        "#P=*#",
        "#####",
    };
    board_load_ascii(&out->board, 5u, 3u, rows);
    vm_sample_countdown(&out->ref_prog, 5u);
    out->start_prog = out->ref_prog;
    out->start_prog.patches[2].b = 0u; /* Seeded infinite loop bug: jumps back to SET! */

    out->num_tests = 1u;
    out->tests[0].check_mode = 0u;
    out->tests[0].out_reg_count = 1u;
    out->tests[0].out_regs[0] = 0u;
}

void puzzle_build_optimize_add2(PuzzleSpec *out) {
    memset(out, 0, sizeof(*out));
    out->seed = 0x097101ULL;
    out->gen_version = 1u;
    out->kind = PUZZLE_OPTIMIZE;
    out->chapter = 9u;
    out->par_patches = 3u;
    out->max_patches = 10u;
    out->step_budget = 64u;
    out->difficulty = 62u;
    strncpy(out->name, "TRIM THE YARN", sizeof(out->name) - 1);
    strncpy(out->hint, "SHRINK TO <= 3 PATCHES: R0 = R0 + 3", sizeof(out->hint) - 1);
    strncpy(out->insight, "REPLACE 6x INC WITH SET + ADD", sizeof(out->insight) - 1);
    strncpy(out->goal_text, "R0 = IN_R0 + 3 IN 3 OPS", sizeof(out->goal_text) - 1);
    puzzle_format_seed_code(out->seed, out->chapter, out->kind, out->seed_code, sizeof(out->seed_code));

    static const char *rows[] = {
        "#####",
        "#P=*#",
        "#####",
    };
    board_load_ascii(&out->board, 5u, 3u, rows);

    /* Bloated working starter (5 patches) */
    vm_program_clear(&out->start_prog);
    vm_program_push(&out->start_prog, patch_make(OP_INC, 0u, 0u, TAG_NONE, 0u));
    vm_program_push(&out->start_prog, patch_make(OP_INC, 0u, 0u, TAG_NONE, 0u));
    vm_program_push(&out->start_prog, patch_make(OP_INC, 0u, 0u, TAG_NONE, 0u));
    vm_program_push(&out->start_prog, patch_make(OP_NOP, 0u, 0u, TAG_NONE, 0u));
    vm_program_push(&out->start_prog, patch_make(OP_HALT, 0u, 0u, TAG_NONE, 0u));

    /* Optimal reference (2 patches) */
    vm_program_clear(&out->ref_prog);
    vm_program_push(&out->ref_prog, patch_make(OP_SET, 1u, 3u, TAG_NONE, 0u));
    vm_program_push(&out->ref_prog, patch_make(OP_ADD, 0u, 1u, TAG_NONE, 0u));

    out->num_tests = 3u;
    for (uint8_t i = 0u; i < 3u; ++i) {
        out->tests[i].in_regs[0] = (uint32_t)(i * 4u + 1u);
        out->tests[i].out_regs[0] = out->tests[i].in_regs[0] + 3u;
        out->tests[i].check_mode = 0u;
        out->tests[i].out_reg_count = 1u;
    }
}

void puzzle_build_quilt_four_corners(PuzzleSpec *out) {
    memset(out, 0, sizeof(*out));
    out->seed = 0x4C0417ULL;
    out->gen_version = 1u;
    out->kind = PUZZLE_QUILT;
    out->chapter = 8u;
    out->is_boss = 1u;
    out->par_patches = 4u;
    out->par_turns = 8u;
    out->max_patches = 6u;
    out->step_budget = 64u;
    out->difficulty = 82u;
    strncpy(out->name, "FOUR CORNERS QUILT", sizeof(out->name) - 1);
    strncpy(out->hint, "ONE PROGRAM MUST CLEAR ALL 4 ROOMS", sizeof(out->hint) - 1);
    strncpy(out->insight, "PUT GOAL ABOVE SPIKE AND TWICE MOVE", sizeof(out->insight) - 1);
    strncpy(out->goal_text, "WIN ALL 4 QUILT PATCHES", sizeof(out->goal_text) - 1);
    puzzle_format_seed_code(out->seed, out->chapter, out->kind, out->seed_code, sizeof(out->seed_code));

    static const char *r0[] = { "#####", "#P.G#", "#####" };
    static const char *r1[] = { "#####", "#P.X#", "#####" };
    static const char *r2[] = { "######", "#P^.G#", "######" };
    static const char *r3[] = { "######", "#P^>X#", "######" };
    board_load_ascii(&out->rooms[0], 5u, 3u, r0);
    board_load_ascii(&out->rooms[1], 5u, 3u, r1);
    board_load_ascii(&out->rooms[2], 6u, 3u, r2);
    board_load_ascii(&out->rooms[3], 6u, 3u, r3);
    out->num_rooms = 4u;
    out->board = out->rooms[0];

    vm_program_clear(&out->start_prog);
    vm_program_push(&out->start_prog, patch_make(OP_MOVE,  0u, 0u, TAG_NONE, 0u));
    vm_program_push(&out->start_prog, patch_make(OP_SPIKE, 0u, 0u, TAG_NONE, 0u));
    vm_program_push(&out->start_prog, patch_make(OP_GOAL,  0u, 0u, TAG_NONE, 0u));
    vm_program_push(&out->start_prog, patch_make(OP_TWICE, 0u, 0u, TAG_NONE, 0u));

    vm_program_clear(&out->ref_prog);
    vm_program_push(&out->ref_prog, patch_make(OP_TWICE, 0u, 0u, TAG_NONE, 0u));
    vm_program_push(&out->ref_prog, patch_make(OP_MOVE,  0u, 0u, TAG_NONE, 0u));
    vm_program_push(&out->ref_prog, patch_make(OP_GOAL,  0u, 0u, TAG_NONE, 0u));
    vm_program_push(&out->ref_prog, patch_make(OP_SPIKE, 0u, 0u, TAG_NONE, 0u));
}

void puzzle_build_stack_reverse(PuzzleSpec *out) {
    memset(out, 0, sizeof(*out));
    out->seed = 0x57AC4DULL;
    out->gen_version = 1u;
    out->kind = PUZZLE_COMPUTATION;
    out->chapter = 7u;
    out->is_boss = 1u;
    out->par_patches = 12u;
    out->max_patches = 16u;
    out->step_budget = 256u;
    out->difficulty = 72u;
    strncpy(out->name, "STACKED!", sizeof(out->name) - 1);
    strncpy(out->hint, "REVERSE 3 TAPE CELLS USING PUSH/POP", sizeof(out->hint) - 1);
    strncpy(out->insight, "PUSH R0, TR, PUSH R0, TR, THEN POP BACK", sizeof(out->insight) - 1);
    strncpy(out->goal_text, "REVERSE [A,B,C] -> [C,B,A]", sizeof(out->goal_text) - 1);
    puzzle_format_seed_code(out->seed, out->chapter, out->kind, out->seed_code, sizeof(out->seed_code));

    static const char *rows[] = {
        "#######",
        "#P===*#",
        "#######",
    };
    board_load_ascii(&out->board, 7u, 3u, rows);

    vm_program_clear(&out->ref_prog);
    vm_program_push(&out->ref_prog, patch_make(OP_READ,   0u, 0u, TAG_NONE, 0u));
    vm_program_push(&out->ref_prog, patch_make(OP_PUSH_R, 0u, 0u, TAG_NONE, 0u));
    vm_program_push(&out->ref_prog, patch_make(OP_TR,     0u, 0u, TAG_NONE, 0u));
    vm_program_push(&out->ref_prog, patch_make(OP_READ,   0u, 0u, TAG_NONE, 0u));
    vm_program_push(&out->ref_prog, patch_make(OP_PUSH_R, 0u, 0u, TAG_NONE, 0u));
    vm_program_push(&out->ref_prog, patch_make(OP_TR,     0u, 0u, TAG_NONE, 0u));
    vm_program_push(&out->ref_prog, patch_make(OP_READ,   0u, 0u, TAG_NONE, 0u));
    vm_program_push(&out->ref_prog, patch_make(OP_PUSH_R, 0u, 0u, TAG_NONE, 0u));
    vm_program_push(&out->ref_prog, patch_make(OP_TL,     0u, 0u, TAG_NONE, 0u));
    vm_program_push(&out->ref_prog, patch_make(OP_TL,     0u, 0u, TAG_NONE, 0u));
    vm_program_push(&out->ref_prog, patch_make(OP_POP_R,  0u, 0u, TAG_NONE, 0u));
    vm_program_push(&out->ref_prog, patch_make(OP_WRITE,  0u, 0u, TAG_NONE, 0u));
    vm_program_push(&out->ref_prog, patch_make(OP_TR,     0u, 0u, TAG_NONE, 0u));
    vm_program_push(&out->ref_prog, patch_make(OP_POP_R,  0u, 0u, TAG_NONE, 0u));
    vm_program_push(&out->ref_prog, patch_make(OP_WRITE,  0u, 0u, TAG_NONE, 0u));
    vm_program_push(&out->ref_prog, patch_make(OP_TR,     0u, 0u, TAG_NONE, 0u));
    vm_program_push(&out->ref_prog, patch_make(OP_POP_R,  0u, 0u, TAG_NONE, 0u));
    vm_program_push(&out->ref_prog, patch_make(OP_WRITE,  0u, 0u, TAG_NONE, 0u));
    out->max_patches = 20u;
    out->par_patches = 18u;
    out->start_prog = out->ref_prog;

    out->num_tests = 2u;
    out->tests[0].check_mode = 1u;
    out->tests[0].tape_len = 3u;
    out->tests[0].in_tape[0] = 1u; out->tests[0].in_tape[1] = 2u; out->tests[0].in_tape[2] = 3u;
    out->tests[0].out_tape[0] = 3u; out->tests[0].out_tape[1] = 2u; out->tests[0].out_tape[2] = 1u;

    out->tests[1].check_mode = 1u;
    out->tests[1].tape_len = 3u;
    out->tests[1].in_tape[0] = 5u; out->tests[1].in_tape[1] = 8u; out->tests[1].in_tape[2] = 1u;
    out->tests[1].out_tape[0] = 1u; out->tests[1].out_tape[1] = 8u; out->tests[1].out_tape[2] = 5u;
}
