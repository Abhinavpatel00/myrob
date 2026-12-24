#include "board.h"
#include "rules.h"
#include "vm.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void test_all_op_defs_and_tiles(void) {
    assert(OP_COUNT == 59);
    assert(TILE_COUNT == 33);
    assert(TAG_COUNT == 8);
    for (uint8_t i = 0u; i < OP_COUNT; ++i) {
        const OpDef *d = rule_op_def(i);
        assert(d->id == i);
        assert(d->name && d->name[0]);
        assert(d->desc && d->desc[0]);
        assert(d->chapter <= 9u);
    }
    for (uint8_t t = 0u; t < TILE_COUNT; ++t) {
        assert(board_tile_name((TileKind)t)[0]);
        assert(board_tile_desc((TileKind)t)[0]);
    }
    assert(rule_count_for_chapter(0u) >= 3u);
    assert(rule_count_for_chapter(9u) == OP_COUNT);
}

static void test_alu_and_flags(void) {
    VmState vm;
    vm_init(&vm, 123u);
    Program p;
    vm_program_clear(&p);

    vm_program_push(&p, patch_make(OP_SET, 0u, 7u, TAG_NONE, 0u));
    vm_program_push(&p, patch_make(OP_SET, 1u, 3u, TAG_NONE, 0u));
    vm_program_push(&p, patch_make(OP_ADD, 0u, 1u, TAG_NONE, 0u));     /* R0 = 10 */
    vm_program_push(&p, patch_make(OP_SUB, 0u, 1u, TAG_NONE, 0u));     /* R0 = 7 */
    vm_program_push(&p, patch_make(OP_MUL, 0u, 1u, TAG_NONE, 0u));     /* R0 = 21 */
    vm_program_push(&p, patch_make(OP_COPY, 2u, 0u, TAG_NONE, 0u));    /* R2 = 21 */
    vm_program_push(&p, patch_make(OP_SET, 3u, 4u, TAG_NONE, 0u));
    vm_program_push(&p, patch_make(OP_DIVMOD, 2u, 3u, TAG_NONE, 0u));  /* R2=5, R7=1 */
    vm_program_push(&p, patch_make(OP_AND, 2u, 3u, TAG_NONE, 0u));     /* 5 & 4 = 4 */
    vm_program_push(&p, patch_make(OP_OR,  2u, 1u, TAG_NONE, 0u));     /* 4 | 3 = 7 */
    vm_program_push(&p, patch_make(OP_XOR, 2u, 3u, TAG_NONE, 0u));     /* 7 ^ 4 = 3 */
    vm_program_push(&p, patch_make(OP_SHL, 2u, 2u, TAG_NONE, 0u));     /* 3 << 2 = 12 */
    vm_program_push(&p, patch_make(OP_SHR, 2u, 1u, TAG_NONE, 0u));     /* 12 >> 1 = 6 */
    vm_program_push(&p, patch_make(OP_NOT, 4u, 0u, TAG_NONE, 0u));     /* ~0 = 0xFFFFFFFF */
    vm_program_push(&p, patch_make(OP_RAND, 5u, 0u, TAG_NONE, 0u));    /* deterministic PRNG */
    vm_program_push(&p, patch_make(OP_PUSH_R, 2u, 0u, TAG_NONE, 0u));
    vm_program_push(&p, patch_make(OP_POP_R,  6u, 0u, TAG_NONE, 0u));
    vm_program_push(&p, patch_make(OP_HALT, 0u, 0u, TAG_NONE, 0u));

    assert(vm_validate_program(&p).valid);
    vm_run_tick(&vm, NULL, &p, 0, 0);
    assert(vm.halted);
    assert(!vm.overflow);
    assert(vm.r[0] == 21u);
    assert(vm.r[2] == 6u);
    assert(vm.r[6] == 6u);
    assert(vm.r[7] == 1u);
    assert(vm.r[4] == 0xFFFFFFFFu);

    /* Determinism check for RAND */
    VmState vm2;
    vm_init(&vm2, 123u);
    vm_run_tick(&vm2, NULL, &p, 0, 0);
    assert(vm2.r[5] == vm.r[5]);
}

static void test_call_ret_loop_and_tags(void) {
    VmState vm;
    vm_init(&vm, 7u);
    Program p;
    vm_program_clear(&p);

    /* Loop 4 times calling subroutine at slot 5 that increments R0 by 2. */
    vm_program_push(&p, patch_make(OP_SET,     0u, 0u, TAG_NONE, 0u)); /* 0 */
    vm_program_push(&p, patch_make(OP_LOOP,    0u, 4u, TAG_NONE, 0u)); /* 1 */
    vm_program_push(&p, patch_make(OP_CALL,    0u, 5u, TAG_NONE, 0u)); /* 2 */
    vm_program_push(&p, patch_make(OP_ENDLOOP, 0u, 0u, TAG_NONE, 0u)); /* 3 */
    vm_program_push(&p, patch_make(OP_HALT,    0u, 0u, TAG_NONE, 0u)); /* 4 */
    vm_program_push(&p, patch_make(OP_INC,     0u, 0u, TAG_NONE, 0u)); /* 5 */
    vm_program_push(&p, patch_make(OP_INC,     0u, 0u, TAG_NONE, 0u)); /* 6 */
    vm_program_push(&p, patch_make(OP_RET,     0u, 0u, TAG_NONE, 0u)); /* 7 */

    assert(vm_validate_program(&p).valid);
    vm_run_tick(&vm, NULL, &p, 0, 0);
    assert(vm.halted && !vm.overflow && !vm.stack_overflow);
    assert(vm.r[0] == 8u);

    /* TAG_ONCE fires only on first tick */
    vm_init(&vm, 9u);
    vm_program_clear(&p);
    vm_program_push(&p, patch_make(OP_INC, 0u, 0u, TAG_ONCE, 0u));
    vm_program_push(&p, patch_make(OP_INC, 1u, 0u, TAG_NONE, 0u));
    vm_run_tick(&vm, NULL, &p, 0, 0);
    vm_run_tick(&vm, NULL, &p, 0, 0);
    vm_run_tick(&vm, NULL, &p, 0, 0);
    assert(vm.r[0] == 1u);
    assert(vm.r[1] == 3u);

    /* TAG_AFTER + PFLAG_NOT + PFLAG_SEALED */
    vm_init(&vm, 11u);
    vm_program_clear(&p);
    vm_program_push(&p, patch_make(OP_INC, 0u, 0u, TAG_ONCE, 0u));
    vm_program_push(&p, patch_make(OP_INC, 1u, 0u, TAG_AFTER, PFLAG_SEALED));
    assert(!vm_program_remove(&p, 1u));
    assert(!vm_program_swap(&p, 0u, 1u));
    vm_run_tick(&vm, NULL, &p, 0, 0); /* both run */
    vm_run_tick(&vm, NULL, &p, 0, 0); /* slot 0 blocked by ONCE, slot 1 blocked by AFTER */
    assert(vm.r[0] == 1u && vm.r[1] == 1u);
}

static void test_overflow_and_bignum_theory(void) {
    /* Step budget overflow is soft fail */
    VmState vm;
    vm_init(&vm, 1u);
    vm.step_budget = 64u;
    Program p;
    vm_program_clear(&p);
    vm_program_push(&p, patch_make(OP_JMP, 0u, 0u, TAG_NONE, 0u));
    vm_run_tick(&vm, NULL, &p, 0, 0);
    assert(vm.overflow == 1u);

    /* Call stack overflow */
    vm_init(&vm, 1u);
    vm_program_clear(&p);
    vm_program_push(&p, patch_make(OP_CALL, 0u, 0u, TAG_NONE, 0u));
    vm_run_tick(&vm, NULL, &p, 0, 0);
    assert(vm.stack_overflow == 1u);

    /* Theory mode with mu_bignum computes Fib(100) cleanly with ZERO overflow! */
    VmState vm_b;
    VmBigRegs br;
    vm_init(&vm_b, 1u);
    vm_b.step_budget = PATCH_SANDBOX_BUDGET;
    vm_big_init(&br);
    vm_sample_fibonacci(&p, 100u);
    vm_run_tick_big(&vm_b, &br, NULL, &p, 0, 0);
    assert(vm_b.halted && !vm_b.overflow);
    char dec[MU_BIGNUM_DEC_CAP];
    mu_bignum_to_dec(&br.r[0], dec, sizeof(dec));
    assert(strcmp(dec, "354224848179261915075") == 0);
}

static void test_sample_programs_and_turing_completeness(void) {
    VmState vm;
    Program p;

    /* Countdown 5 -> 0 */
    vm_init(&vm, 1u);
    vm_sample_countdown(&p, 5u);
    vm_run_tick(&vm, NULL, &p, 0, 0);
    assert(vm.halted && vm.r[0] == 0u);

    /* Add 14 + 28 -> 42 */
    vm_init(&vm, 1u);
    vm.r[0] = 14u;
    vm.r[1] = 28u;
    vm_sample_add(&p);
    vm_run_tick(&vm, NULL, &p, 0, 0);
    assert(vm.halted && vm.r[2] == 42u);

    /* Fibonacci(7) = 13 */
    vm_init(&vm, 1u);
    vm_sample_fibonacci(&p, 7u);
    vm_run_tick(&vm, NULL, &p, 0, 0);
    assert(vm.halted && vm.r[0] == 13u);

    /* Tape copy 5 cells */
    vm_init(&vm, 1u);
    vm_reset_tape(&vm, 16u, 4u, 0u);
    for (int i = 0; i < 5; ++i) vm.tape[i] = (uint8_t)(i + 3);
    vm_sample_tape_copy(&p, 5u);
    vm_run_tick(&vm, NULL, &p, 0, 0);
    assert(vm.halted);
    for (int i = 0; i < 5; ++i) assert(vm.tape[5 + i] == (uint8_t)(i + 3));

    /* Minsky 2-counter multiply: 6 * 7 = 42 */
    vm_init(&vm, 1u);
    vm.step_budget = 4096u;
    vm.r[0] = 6u;
    vm.r[1] = 7u;
    vm_sample_minsky_multiply(&p);
    vm_run_tick(&vm, NULL, &p, 0, 0);
    assert(vm.halted && !vm.overflow && vm.r[2] == 42u);

    /* Minsky Collatz step: 6 -> 3, 7 -> 22 */
    vm_init(&vm, 1u);
    vm.r[0] = 6u;
    vm_sample_minsky_collatz_step(&p);
    vm_run_tick(&vm, NULL, &p, 0, 0);
    assert(vm.halted && vm.r[0] == 3u);

    vm_init(&vm, 1u);
    vm.r[0] = 7u;
    vm_sample_minsky_collatz_step(&p);
    vm_run_tick(&vm, NULL, &p, 0, 0);
    assert(vm.halted && vm.r[0] == 22u);

    /* Binary-tape TM: increment LSB-first 0b0111 (7) -> 0b1000 (8) */
    vm_init(&vm, 1u);
    vm_reset_tape(&vm, 16u, 4u, 0u);
    vm.tape[0] = 1u; vm.tape[1] = 1u; vm.tape[2] = 1u; vm.tape[3] = 0u;
    vm_sample_tm_binary_inc(&p);
    vm_run_tick(&vm, NULL, &p, 0, 0);
    assert(vm.halted);
    assert(vm.tape[0] == 0u && vm.tape[1] == 0u && vm.tape[2] == 0u && vm.tape[3] == 1u);

    /* Unary -> Binary TM: 11111 (5) -> 101 (LSB-first: 1,0,1) */
    vm_init(&vm, 1u);
    vm_reset_tape(&vm, 32u, 4u, 0u);
    for (int i = 0; i < 5; ++i) vm.tape[i] = 1u;
    vm_sample_tm_unary_to_binary(&p);
    vm_run_tick(&vm, NULL, &p, 0, 0);
    assert(vm.halted);
    assert(vm.tape[6] == 1u && vm.tape[7] == 0u && vm.tape[8] == 1u && vm.tape[9] == 0u);

    /* 3-state Busy Beaver TM: writes exactly 6 ones and halts! */
    vm_init(&vm, 1u);
    vm.step_budget = 4096u;
    vm_reset_tape(&vm, 32u, 4u, 0u);
    vm.tape_head = 12u;
    vm_sample_tm_busy_beaver_3(&p);
    vm_run_tick(&vm, NULL, &p, 0, 0);
    assert(vm.halted && !vm.overflow);
    int ones = 0;
    for (int i = 0; i < 32; ++i) ones += (vm.tape[i] != 0u);
    assert(ones == 6);

    /* Sort 3 tape cells: [9, 2, 7] -> [2, 7, 9] */
    vm_init(&vm, 1u);
    vm_reset_tape(&vm, 16u, 4u, 0u);
    vm.tape[0] = 9u; vm.tape[1] = 2u; vm.tape[2] = 7u;
    vm_sample_sort3_tape(&p);
    vm_run_tick(&vm, NULL, &p, 0, 0);
    assert(vm.halted);
    assert(vm.tape[0] == 2u && vm.tape[1] == 7u && vm.tape[2] == 9u);
}

static void test_world_chips_and_tiles(void) {
    /* Portals, ice, one-way, spring, keys/locks, toggle, crate, burn, phase, swap, push, pull, launch, rotate */
    BoardState b;
    static const char *rows[] = {
        "#########",
        "#P.a.kL.#",
        "#.aI.tTG#",
        "#.B.S.C.#",
        "#########",
    };
    assert(board_load_ascii(&b, 9u, 5u, rows));
    assert(board_action_move(&b, 1, 0)); /* (2,1) */
    assert(board_action_move(&b, 1, 0)); /* (3,1) portal A */
    assert(board_action_teleport(&b));   /* -> (2,2) portal B */
    assert(b.px == 2 && b.py == 2);

    board_action_toggle(&b);
    assert(b.toggle_state == 1u);
    assert(!board_is_spike_active(&b, 5, 2));
    assert(!board_is_solid(&b, 6, 2));

    board_action_rotate(&b, false);
    assert(b.face_x == 0 && b.face_y == 1);
    board_action_rotate(&b, true);
    assert(b.face_x == 1 && b.face_y == 0);

    board_action_phase(&b);
    assert(b.phase_ghost == 1u);
    assert(!board_is_solid(&b, 0, 0)); /* wall passable in ghost mode */
    board_action_phase(&b);

    /* Key + Lock */
    b.px = 4; b.py = 1;
    assert(board_action_move(&b, 1, 0)); /* picks up key A */
    assert(b.keys_mask & 1u);
    assert(board_action_move(&b, 1, 0)); /* unlocks lock A */
    assert(b.px == 6 && b.py == 1);

    /* Burn adjacent crate */
    b.px = 5; b.py = 3;
    assert(board_action_burn(&b));
    assert(board_tile_at(&b, 6, 3) == TILE_FLOOR);
}

static void test_fuzz_random_programs(void) {
    uint64_t s = 0xDEADBEEFCAFEBABEULL;
    BoardState b;
    static const char *rows[] = {
        "#######",
        "#P.B.G#",
        "#.#oD^#",
        "#######",
    };
    for (int trial = 0; trial < 250; ++trial) {
        board_load_ascii(&b, 7u, 4u, rows);
        VmState vm;
        vm_init(&vm, s);
        vm.step_budget = 64u;
        Program p;
        vm_program_clear(&p);
        uint8_t n = (uint8_t)(4u + (s % 16u));
        for (uint8_t i = 0u; i < n; ++i) {
            s = s * 6364136223846793005ULL + 1442695040888963407ULL;
            uint8_t op = (uint8_t)((s >> 16) % OP_COUNT);
            uint8_t a  = (uint8_t)((s >> 24) & 7u);
            uint8_t bv = (uint8_t)((s >> 32) % (n ? n : 1u));
            uint8_t tg = (uint8_t)((s >> 40) % TAG_COUNT);
            uint8_t fl = (uint8_t)((s >> 48) & 0x05u);
            vm_program_push(&p, patch_make(op, a, bv, tg, fl));
        }
        vm_run_tick(&vm, &b, &p, (int8_t)((trial & 1) ? 1 : -1), 0);
        assert(b.px >= 0 && b.px < (int)b.w && b.py >= 0 && b.py < (int)b.h);
        assert(vm.steps <= 64u);
    }
}

int main(void) {
    test_all_op_defs_and_tiles();
    test_alu_and_flags();
    test_call_ret_loop_and_tags();
    test_overflow_and_bignum_theory();
    test_sample_programs_and_turing_completeness();
    test_world_chips_and_tiles();
    test_fuzz_random_programs();
    puts("test_vm: ALL 59 OPS, 33 TILES, 8 TAGS, BIGNUM FIB(100), TM/BB3/MINSKY + FUZZ OK");
    return 0;
}
