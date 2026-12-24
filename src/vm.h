#ifndef PATCH_VM_H
#define PATCH_VM_H

/* Fully Turing-complete visual programming VM (plan.md §5).
 * Pure C99, POD state, deterministic mu_pcg32 RNG, optional mu_bignum Theory
 * mode, compact event log for needle-bug animation, audio melodies, trace UI,
 * and accessibility screen-reader logging. */

#include "board.h"
#include "rules.h"
#include "mu/mu_bignum.h"

#define PATCH_MAX_PROGRAM   64u
#define PATCH_MAX_TAPE      256u
#define PATCH_MAX_MEM       64u
#define PATCH_MAX_STACK     16u
#define PATCH_MAX_DSTACK    32u
#define PATCH_MAX_LOOPS     8u
#define PATCH_MAX_REGS      8u
#define PATCH_MAX_EVENTS    128u
#define PATCH_DEFAULT_BUDGET 512u
#define PATCH_SANDBOX_BUDGET 65536u
#define PATCH_WHILE_MAX_REP 4u

/* ALU status flags */
#define VM_FLAG_Z 0x01u /* Zero */
#define VM_FLAG_N 0x02u /* Negative / sign bit */
#define VM_FLAG_C 0x04u /* Carry / borrow */

typedef enum TraceKind {
    TRACE_NONE     = 0,
    TRACE_RAN      = 1,
    TRACE_SKIP     = 2,
    TRACE_TWICE    = 3,
    TRACE_CACHE    = 4,
    TRACE_KILL     = 5,
    TRACE_WIN      = 6,
    TRACE_MOD      = 7,
    TRACE_JUMP     = 8,
    TRACE_HALT     = 9,
    TRACE_OVERFLOW = 10,
    TRACE_TAG_OFF  = 11
} TraceKind;

typedef struct Patch {
    uint8_t op;    /* OpKind */
    uint8_t a;     /* reg / cond / opt */
    uint8_t b;     /* reg2 / imm / target slot */
    uint8_t tag;   /* PatchTag */
    uint8_t flags; /* PFLAG_* */
} Patch;

typedef struct Program {
    uint8_t num_patches;
    Patch   patches[PATCH_MAX_PROGRAM];
} Program;

typedef struct VmEvent {
    uint8_t  pc;
    uint8_t  op;
    uint8_t  trace_kind;
    uint8_t  a;
    uint8_t  b;
    int8_t   px, py;
    uint8_t  pad;
    uint32_t value; /* reg value / tape value / target */
} VmEvent;

typedef struct VmState {
    uint32_t r[PATCH_MAX_REGS];
    uint32_t pc;
    uint32_t flags;      /* VM_FLAG_Z/N/C */
    uint32_t steps;
    uint32_t tick;
    uint32_t step_budget;
    uint64_t rng_seed;

    uint8_t  tape[PATCH_MAX_TAPE];
    uint16_t tape_len;
    uint16_t tape_head;
    uint8_t  tape_wrap;  /* 0 = clamp, 1 = wrap */
    uint8_t  tape_bits;  /* 4 (0..15) or 8 (0..255) */

    uint32_t mem[PATCH_MAX_MEM];

    uint8_t  stack[PATCH_MAX_STACK];
    uint8_t  sp;

    uint32_t dstack[PATCH_MAX_DSTACK];
    uint8_t  dsp;

    uint8_t  loop_pc[PATCH_MAX_LOOPS];
    uint16_t loop_cnt[PATCH_MAX_LOOPS];
    uint8_t  lsp;

    uint8_t  halted;
    uint8_t  overflow;
    uint8_t  stack_overflow;
    uint8_t  coroutine_mode; /* if 1, pc persists across ticks */
    uint8_t  prev_executed;
    uint8_t  once_fired_mask_lo; /* tracks TAG_ONCE for slots 0..7 quickly */
    uint64_t once_fired_mask;

    /* Per-slot trace status from last tick */
    uint8_t  slot_trace[PATCH_MAX_PROGRAM];

    /* Event log from last tick */
    uint16_t event_count;
    VmEvent  events[PATCH_MAX_EVENTS];

    /* Breakpoints bitmask for slots 0..63 (Sandbox / Debugger) */
    uint64_t breakpoint_mask;
    uint8_t  hit_breakpoint;
} VmState;

/* Unbounded Theory-mode register bank backed by mu_bignum (plan.md §5.1). */
typedef struct VmBigRegs {
    mu_bignum r[PATCH_MAX_REGS];
    uint8_t   enabled;
} VmBigRegs;

typedef struct VmDiag {
    bool    valid;
    uint8_t bad_slot;
    const char *reason;
} VmDiag;

static inline Patch patch_make(uint8_t op, uint8_t a, uint8_t b, uint8_t tag, uint8_t flags) {
    Patch p = { op, a, b, tag, flags };
    return p;
}

void   vm_init(VmState *vm, uint64_t seed);
void   vm_reset_tape(VmState *vm, uint16_t len, uint8_t bits, uint8_t wrap);
void   vm_big_init(VmBigRegs *br);
void   vm_program_clear(Program *prog);
bool   vm_program_push(Program *prog, Patch p);
bool   vm_program_insert(Program *prog, uint8_t idx, Patch p);
bool   vm_program_remove(Program *prog, uint8_t idx);
bool   vm_program_duplicate(Program *prog, uint8_t idx);
bool   vm_program_swap(Program *prog, uint8_t a, uint8_t b);
bool   vm_program_move(Program *prog, uint8_t from, uint8_t to);
void   vm_program_from_rules(Program *prog, const uint8_t *rules, uint8_t num_rules);
uint8_t vm_program_to_rules(const Program *prog, uint8_t *out, uint8_t cap);

VmDiag vm_validate_program(const Program *prog);
bool   vm_eval_cond(const BoardState *b, const VmState *vm, uint8_t cond);
bool   vm_eval_tag(const BoardState *b, VmState *vm, const Patch *p, uint8_t slot);

/* Execute one full tick (or one single step for debugger). */
void   vm_begin_tick(VmState *vm, BoardState *b, int8_t dx, int8_t dy);
bool   vm_step_once(VmState *vm, BoardState *b, const Program *prog);
void   vm_run_tick(VmState *vm, BoardState *b, const Program *prog, int8_t dx, int8_t dy);

/* Theory mode execution (uses mu_bignum for INC/DEC/ADD/SUB/MUL/COPY/SET). */
void   vm_run_tick_big(VmState *vm, VmBigRegs *br, BoardState *b, const Program *prog, int8_t dx, int8_t dy);

/* Format a human-readable trace line for debugger & screen-reader log. */
int    vm_format_event(const VmEvent *ev, char *out, uint32_t cap);
int    vm_format_patch(const Patch *p, uint8_t slot, char *out, uint32_t cap);

/* Sample & Turing-completeness proof programs (plan.md §5.3 & §5.4). */
void   vm_sample_countdown(Program *prog, uint8_t start_val);
void   vm_sample_add(Program *prog);
void   vm_sample_fibonacci(Program *prog, uint8_t n);
void   vm_sample_tape_copy(Program *prog, uint8_t count);
void   vm_sample_minsky_multiply(Program *prog);
void   vm_sample_minsky_collatz_step(Program *prog);
void   vm_sample_tm_binary_inc(Program *prog);
void   vm_sample_tm_unary_to_binary(Program *prog);
void   vm_sample_tm_busy_beaver_3(Program *prog);
void   vm_sample_sort3_tape(Program *prog);

#endif
