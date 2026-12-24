#include "vm.h"
#include "mu/mu_pcg.h"
#include <stdio.h>
#include <string.h>

static void vm_set_zn(VmState *vm, uint32_t val) {
    uint32_t f = vm->flags & ~(VM_FLAG_Z | VM_FLAG_N);
    if (val == 0u) f |= VM_FLAG_Z;
    if (val & 0x80000000u) f |= VM_FLAG_N;
    vm->flags = f;
}

static void vm_emit(VmState *vm, const BoardState *b, const Patch *p, uint8_t slot, uint8_t tk, uint32_t val) {
    if (slot < PATCH_MAX_PROGRAM) vm->slot_trace[slot] = tk;
    if (vm->event_count < PATCH_MAX_EVENTS) {
        VmEvent *ev = &vm->events[vm->event_count++];
        ev->pc = slot;
        ev->op = p->op;
        ev->trace_kind = tk;
        ev->a = p->a;
        ev->b = p->b;
        ev->px = b ? b->px : 0;
        ev->py = b ? b->py : 0;
        ev->pad = 0u;
        ev->value = val;
    }
}

static uint32_t tape_mask(const VmState *vm) {
    return vm->tape_bits == 8u ? 0xFFu : 0x0Fu;
}

void vm_init(VmState *vm, uint64_t seed) {
    memset(vm, 0, sizeof(*vm));
    vm->rng_seed = seed ? seed : UINT64_C(0x51A7C321CAFEBABE);
    vm->step_budget = PATCH_DEFAULT_BUDGET;
    vm->tape_len = 16u;
    vm->tape_bits = 4u;
    vm->tape_wrap = 0u;
}

void vm_reset_tape(VmState *vm, uint16_t len, uint8_t bits, uint8_t wrap) {
    memset(vm->tape, 0, sizeof(vm->tape));
    if (len == 0u) len = 16u;
    if (len > PATCH_MAX_TAPE) len = PATCH_MAX_TAPE;
    vm->tape_len = len;
    vm->tape_head = 0u;
    vm->tape_bits = (bits == 8u) ? 8u : 4u;
    vm->tape_wrap = wrap ? 1u : 0u;
}

void vm_big_init(VmBigRegs *br) {
    memset(br, 0, sizeof(*br));
    for (uint8_t i = 0u; i < PATCH_MAX_REGS; ++i) {
        mu_bignum_zero(&br->r[i]);
    }
    br->enabled = 1u;
}

void vm_program_clear(Program *prog) {
    memset(prog, 0, sizeof(*prog));
}

bool vm_program_push(Program *prog, Patch p) {
    if (prog->num_patches >= PATCH_MAX_PROGRAM) return false;
    prog->patches[prog->num_patches++] = p;
    return true;
}

bool vm_program_insert(Program *prog, uint8_t idx, Patch p) {
    if (prog->num_patches >= PATCH_MAX_PROGRAM) return false;
    if (idx > prog->num_patches) idx = prog->num_patches;
    for (uint8_t i = prog->num_patches; i > idx; --i) {
        prog->patches[i] = prog->patches[i - 1u];
    }
    prog->patches[idx] = p;
    prog->num_patches++;
    /* Re-index jump targets >= idx so wires stay attached to their destination! */
    for (uint8_t i = 0u; i < prog->num_patches; ++i) {
        if (rule_op_is_jump(prog->patches[i].op) && prog->patches[i].b >= idx && prog->patches[i].b + 1u < prog->num_patches) {
            prog->patches[i].b++;
        }
    }
    return true;
}

bool vm_program_remove(Program *prog, uint8_t idx) {
    if (idx >= prog->num_patches) return false;
    if (prog->patches[idx].flags & PFLAG_SEALED) return false;
    for (uint8_t i = idx; i + 1u < prog->num_patches; ++i) {
        prog->patches[i] = prog->patches[i + 1u];
    }
    prog->num_patches--;
    memset(&prog->patches[prog->num_patches], 0, sizeof(Patch));
    for (uint8_t i = 0u; i < prog->num_patches; ++i) {
        if (rule_op_is_jump(prog->patches[i].op) && prog->patches[i].b > idx) {
            prog->patches[i].b--;
        }
    }
    return true;
}

bool vm_program_duplicate(Program *prog, uint8_t idx) {
    if (idx >= prog->num_patches || prog->num_patches >= PATCH_MAX_PROGRAM) return false;
    Patch copy = prog->patches[idx];
    copy.flags &= (uint8_t)~PFLAG_SEALED;
    return vm_program_insert(prog, (uint8_t)(idx + 1u), copy);
}

bool vm_program_swap(Program *prog, uint8_t a, uint8_t b) {
    if (a >= prog->num_patches || b >= prog->num_patches || a == b) return false;
    if ((prog->patches[a].flags & PFLAG_SEALED) || (prog->patches[b].flags & PFLAG_SEALED)) return false;
    Patch tmp = prog->patches[a];
    prog->patches[a] = prog->patches[b];
    prog->patches[b] = tmp;
    return true;
}

bool vm_program_move(Program *prog, uint8_t from, uint8_t to) {
    if (from >= prog->num_patches || to >= prog->num_patches || from == to) return false;
    if (prog->patches[from].flags & PFLAG_SEALED) return false;
    /* Refuse moving past a sealed patch that would shift it out of slot. */
    if (from < to) {
        for (uint8_t i = (uint8_t)(from + 1u); i <= to; ++i) {
            if (prog->patches[i].flags & PFLAG_SEALED) return false;
        }
    } else {
        for (uint8_t i = to; i < from; ++i) {
            if (prog->patches[i].flags & PFLAG_SEALED) return false;
        }
    }
    Patch saved = prog->patches[from];
    if (from < to) {
        for (uint8_t i = from; i < to; ++i) prog->patches[i] = prog->patches[i + 1u];
    } else {
        for (uint8_t i = from; i > to; --i) prog->patches[i] = prog->patches[i - 1u];
    }
    prog->patches[to] = saved;
    return true;
}

void vm_program_from_rules(Program *prog, const uint8_t *rules, uint8_t num_rules) {
    vm_program_clear(prog);
    if (num_rules > PATCH_MAX_PROGRAM) num_rules = PATCH_MAX_PROGRAM;
    for (uint8_t i = 0u; i < num_rules; ++i) {
        prog->patches[i] = patch_make(rules[i], 0u, 0u, TAG_NONE, 0u);
    }
    prog->num_patches = num_rules;
}

uint8_t vm_program_to_rules(const Program *prog, uint8_t *out, uint8_t cap) {
    uint8_t n = prog->num_patches < cap ? prog->num_patches : cap;
    for (uint8_t i = 0u; i < n; ++i) out[i] = prog->patches[i].op;
    return n;
}

VmDiag vm_validate_program(const Program *prog) {
    VmDiag d = { true, 0u, NULL };
    int loop_depth = 0;
    for (uint8_t i = 0u; i < prog->num_patches; ++i) {
        const Patch *p = &prog->patches[i];
        if (p->op >= OP_COUNT) {
            d.valid = false; d.bad_slot = i; d.reason = "UNKNOWN OPCODE";
            return d;
        }
        if (rule_op_is_jump(p->op) && p->b >= prog->num_patches) {
            d.valid = false; d.bad_slot = i; d.reason = "JUMP TARGET OUT OF RANGE";
            return d;
        }
        if (p->op == OP_LOOP) loop_depth++;
        if (p->op == OP_ENDLOOP) {
            loop_depth--;
            if (loop_depth < 0) {
                d.valid = false; d.bad_slot = i; d.reason = "UNMATCHED ENDLOOP";
                return d;
            }
        }
    }
    if (loop_depth > 0) {
        d.valid = false; d.bad_slot = (uint8_t)(prog->num_patches ? prog->num_patches - 1u : 0u);
        d.reason = "MISSING ENDLOOP";
    }
    return d;
}

bool vm_eval_cond(const BoardState *b, const VmState *vm, uint8_t cond) {
    switch ((CondKind)cond) {
        case COND_Z:          return (vm->flags & VM_FLAG_Z) != 0u;
        case COND_NZ:         return (vm->flags & VM_FLAG_Z) == 0u;
        case COND_PLATE:      return b ? board_any_plate_pressed(b) : false;
        case COND_OPEN:       return b ? (b->door_open != 0u) : false;
        case COND_BOX:        return b ? board_box_adjacent(b) : false;
        case COND_WALL_AHEAD: return b ? board_wall_ahead(b) : false;
        case COND_ON_TARGET:  return b ? board_is_goal_tile(b, b->px, b->py) : false;
        default:              return false;
    }
}

bool vm_eval_tag(const BoardState *b, VmState *vm, const Patch *p, uint8_t slot) {
    if (p->tag == TAG_NONE) return true;
    bool pass = true;
    switch ((PatchTag)p->tag) {
        case TAG_IF_PLATE: pass = b ? board_any_plate_pressed(b) : false; break;
        case TAG_IF_OPEN:  pass = b ? (b->door_open != 0u) : false; break;
        case TAG_IF_BOX:   pass = b ? board_box_adjacent(b) : false; break;
        case TAG_IF_ZERO:  pass = (vm->flags & VM_FLAG_Z) != 0u; break;
        case TAG_ONCE: {
            uint64_t bit = slot < 64u ? (UINT64_C(1) << slot) : 0u;
            pass = (vm->once_fired_mask & bit) == 0u;
            if (pass) vm->once_fired_mask |= bit;
            break;
        }
        case TAG_AFTER:    pass = vm->prev_executed != 0u; break;
        case TAG_WHILE:    pass = (vm->flags & VM_FLAG_Z) == 0u; break;
        default:           pass = true; break;
    }
    if (p->flags & PFLAG_NOT) pass = !pass;
    return pass;
}

static uint32_t vm_operand_b(const VmState *vm, const Patch *p) {
    if (p->flags & PFLAG_B_IS_REG) return vm->r[p->b & 7u];
    return (uint32_t)p->b;
}

static uint32_t vm_exec_op(VmState *vm, BoardState *b, const Program *prog,
                           const Patch *p, uint8_t slot, bool did_cache, uint8_t *tk_out) {
    uint32_t next_pc = (uint32_t)slot + 1u;
    uint8_t ra = p->a & 7u;
    uint8_t rb = p->b & 7u;
    uint32_t val = 0u;
    *tk_out = TRACE_RAN;

    switch ((OpKind)p->op) {
        /* World ops */
        case OP_MOVE:
            if (b) {
                bool ok = board_action_move(b, b->in_dx, b->in_dy);
                val = ok ? 1u : 0u;
            }
            break;
        case OP_BELT:
            if (b) board_action_belt(b);
            break;
        case OP_DOOR:
            if (b) {
                board_action_door(b, did_cache);
                val = b->door_open;
                if (did_cache) *tk_out = TRACE_CACHE;
            }
            break;
        case OP_SPIKE:
            if (b && board_action_spike(b)) *tk_out = TRACE_KILL;
            break;
        case OP_GOAL:
            if (b && board_action_goal(b)) *tk_out = TRACE_WIN;
            break;
        case OP_WAIT:
            break;
        case OP_SWAP:
            if (b) val = board_action_swap(b) ? 1u : 0u;
            break;
        case OP_PUSH:
            if (b) val = board_action_push(b);
            break;
        case OP_PULL:
            if (b) val = board_action_pull(b) ? 1u : 0u;
            break;
        case OP_ROTATE:
            if (b) board_action_rotate(b, (p->flags & PFLAG_CCW) != 0u || (p->a & 1u) != 0u);
            break;
        case OP_TELEPORT:
            if (b) val = board_action_teleport(b) ? 1u : 0u;
            break;
        case OP_PHASE:
            if (b) { board_action_phase(b); val = b->phase_ghost; }
            break;
        case OP_LAUNCH:
            if (b) val = board_action_launch(b) ? 1u : 0u;
            break;
        case OP_BURN:
            if (b) val = board_action_burn(b) ? 1u : 0u;
            break;
        case OP_TOGGLE:
            if (b) { board_action_toggle(b); val = b->toggle_state; }
            break;
        case OP_FREEZE:
            if (b) board_action_freeze(b);
            break;

        /* Control flow */
        case OP_NOP:
        case OP_LABEL:
            break;
        case OP_JMP:
            if (p->b < prog->num_patches) {
                next_pc = p->b;
                *tk_out = TRACE_JUMP;
                val = next_pc;
            }
            break;
        case OP_IF:
            if (!vm_eval_cond(b, vm, p->a)) {
                next_pc = (uint32_t)slot + 2u;
                *tk_out = TRACE_SKIP;
            }
            break;
        case OP_IFNOT:
            if (vm_eval_cond(b, vm, p->a)) {
                next_pc = (uint32_t)slot + 2u;
                *tk_out = TRACE_SKIP;
            }
            break;
        case OP_JZ:
            if (vm->r[ra] == 0u && p->b < prog->num_patches) {
                next_pc = p->b;
                *tk_out = TRACE_JUMP;
                val = next_pc;
            }
            break;
        case OP_JNZ:
            if (vm->r[ra] != 0u && p->b < prog->num_patches) {
                next_pc = p->b;
                *tk_out = TRACE_JUMP;
                val = next_pc;
            }
            break;
        case OP_LOOP: {
            uint16_t cnt = (p->flags & PFLAG_B_IS_REG) ? (uint16_t)vm->r[rb] : (uint16_t)(p->b ? p->b : 1u);
            if (cnt == 0u) {
                /* Skip forward to matching ENDLOOP. */
                int depth = 1;
                uint32_t scan = (uint32_t)slot + 1u;
                while (scan < prog->num_patches && depth > 0) {
                    if (prog->patches[scan].op == OP_LOOP) depth++;
                    else if (prog->patches[scan].op == OP_ENDLOOP) depth--;
                    scan++;
                }
                next_pc = scan;
                *tk_out = TRACE_SKIP;
            } else if (vm->lsp < PATCH_MAX_LOOPS) {
                vm->loop_pc[vm->lsp] = (uint8_t)(slot + 1u);
                vm->loop_cnt[vm->lsp] = cnt;
                vm->lsp++;
                val = cnt;
            } else {
                vm->stack_overflow = 1u;
                vm->halted = 1u;
                *tk_out = TRACE_OVERFLOW;
            }
            break;
        }
        case OP_ENDLOOP:
            if (vm->lsp > 0u) {
                uint8_t top = (uint8_t)(vm->lsp - 1u);
                if (vm->loop_cnt[top] > 1u) {
                    vm->loop_cnt[top]--;
                    next_pc = vm->loop_pc[top];
                    *tk_out = TRACE_JUMP;
                    val = vm->loop_cnt[top];
                } else {
                    vm->lsp--;
                }
            }
            break;
        case OP_CALL:
            if (vm->sp >= PATCH_MAX_STACK) {
                vm->stack_overflow = 1u;
                vm->halted = 1u;
                *tk_out = TRACE_OVERFLOW;
            } else if (p->b < prog->num_patches) {
                vm->stack[vm->sp++] = (uint8_t)(slot + 1u);
                next_pc = p->b;
                *tk_out = TRACE_JUMP;
                val = next_pc;
            }
            break;
        case OP_RET:
            if (vm->sp > 0u) {
                next_pc = vm->stack[--vm->sp];
                *tk_out = TRACE_JUMP;
                val = next_pc;
            } else {
                vm->halted = 1u;
                *tk_out = TRACE_HALT;
            }
            break;
        case OP_HALT:
            vm->halted = 1u;
            *tk_out = TRACE_HALT;
            break;

        /* ALU */
        case OP_SET:
            vm->r[ra] = vm_operand_b(vm, p);
            vm_set_zn(vm, vm->r[ra]);
            val = vm->r[ra];
            break;
        case OP_INC:
            vm->r[ra] += 1u;
            vm->flags = (vm->flags & ~VM_FLAG_C) | (vm->r[ra] == 0u ? VM_FLAG_C : 0u);
            vm_set_zn(vm, vm->r[ra]);
            val = vm->r[ra];
            break;
        case OP_DEC:
            vm->flags = (vm->flags & ~VM_FLAG_C) | (vm->r[ra] == 0u ? VM_FLAG_C : 0u);
            vm->r[ra] -= 1u;
            vm_set_zn(vm, vm->r[ra]);
            val = vm->r[ra];
            break;
        case OP_ADD: {
            uint32_t av = vm->r[ra], bv = vm->r[rb];
            uint32_t res = av + bv;
            vm->flags = (vm->flags & ~VM_FLAG_C) | (res < av ? VM_FLAG_C : 0u);
            vm->r[ra] = res;
            vm_set_zn(vm, res);
            val = res;
            break;
        }
        case OP_SUB: {
            uint32_t av = vm->r[ra], bv = vm->r[rb];
            uint32_t res = av - bv;
            vm->flags = (vm->flags & ~VM_FLAG_C) | (av < bv ? VM_FLAG_C : 0u);
            vm->r[ra] = res;
            vm_set_zn(vm, res);
            val = res;
            break;
        }
        case OP_CMP: {
            uint32_t av = vm->r[ra], bv = vm->r[rb];
            uint32_t res = av - bv;
            vm->flags = (vm->flags & ~VM_FLAG_C) | (av < bv ? VM_FLAG_C : 0u);
            vm_set_zn(vm, res);
            val = res;
            break;
        }
        case OP_AND:
            vm->r[ra] &= vm->r[rb];
            vm_set_zn(vm, vm->r[ra]);
            val = vm->r[ra];
            break;
        case OP_OR:
            vm->r[ra] |= vm->r[rb];
            vm_set_zn(vm, vm->r[ra]);
            val = vm->r[ra];
            break;
        case OP_XOR:
            vm->r[ra] ^= vm->r[rb];
            vm_set_zn(vm, vm->r[ra]);
            val = vm->r[ra];
            break;
        case OP_NOT:
            vm->r[ra] = ~vm->r[ra];
            vm_set_zn(vm, vm->r[ra]);
            val = vm->r[ra];
            break;
        case OP_SHL: {
            uint32_t sh = vm_operand_b(vm, p) & 31u;
            vm->r[ra] <<= sh;
            vm_set_zn(vm, vm->r[ra]);
            val = vm->r[ra];
            break;
        }
        case OP_SHR: {
            uint32_t sh = vm_operand_b(vm, p) & 31u;
            vm->r[ra] >>= sh;
            vm_set_zn(vm, vm->r[ra]);
            val = vm->r[ra];
            break;
        }
        case OP_COPY:
            vm->r[ra] = vm->r[rb];
            vm_set_zn(vm, vm->r[ra]);
            val = vm->r[ra];
            break;
        case OP_RAND: {
            mu_pcg32 rng;
            mu_pcg32_init(&rng, vm->rng_seed ^ ((uint64_t)vm->tick << 32) ^ (uint64_t)vm->steps, (uint64_t)ra + 1u);
            vm->r[ra] = mu_pcg32_next_u32(&rng) & 0x0Fu;
            vm_set_zn(vm, vm->r[ra]);
            val = vm->r[ra];
            break;
        }
        case OP_MUL:
            vm->r[ra] *= vm->r[rb];
            vm_set_zn(vm, vm->r[ra]);
            val = vm->r[ra];
            break;
        case OP_DIVMOD: {
            uint32_t d = vm->r[rb];
            if (d == 0u) {
                vm->r[ra] = 0u;
                vm->r[7] = 0u;
                vm->flags |= VM_FLAG_C;
            } else {
                uint32_t q = vm->r[ra] / d;
                uint32_t r = vm->r[ra] % d;
                vm->r[ra] = q;
                vm->r[7] = r;
                vm->flags &= ~VM_FLAG_C;
            }
            vm_set_zn(vm, vm->r[ra]);
            val = vm->r[ra];
            break;
        }

        /* Memory / I/O */
        case OP_READ:
            vm->r[ra] = (uint32_t)vm->tape[vm->tape_head & (PATCH_MAX_TAPE - 1u)] & tape_mask(vm);
            vm_set_zn(vm, vm->r[ra]);
            val = vm->r[ra];
            break;
        case OP_WRITE:
            vm->tape[vm->tape_head & (PATCH_MAX_TAPE - 1u)] = (uint8_t)(vm->r[ra] & tape_mask(vm));
            val = vm->tape[vm->tape_head & (PATCH_MAX_TAPE - 1u)];
            break;
        case OP_TL:
            if (vm->tape_head > 0u) vm->tape_head--;
            else if (vm->tape_wrap && vm->tape_len > 0u) vm->tape_head = (uint16_t)(vm->tape_len - 1u);
            val = vm->tape_head;
            break;
        case OP_TR:
            if (vm->tape_head + 1u < vm->tape_len) vm->tape_head++;
            else if (vm->tape_wrap) vm->tape_head = 0u;
            val = vm->tape_head;
            break;
        case OP_PEEK: {
            uint32_t addr = vm_operand_b(vm, p) % PATCH_MAX_MEM;
            vm->r[ra] = vm->mem[addr];
            vm_set_zn(vm, vm->r[ra]);
            val = vm->r[ra];
            break;
        }
        case OP_POKE: {
            uint32_t addr = (p->flags & PFLAG_B_IS_REG) ? (vm->r[rb] % PATCH_MAX_MEM) : (p->b % PATCH_MAX_MEM);
            vm->mem[addr] = vm->r[ra];
            val = vm->r[ra];
            break;
        }
        case OP_PUSH_R:
            if (vm->dsp < PATCH_MAX_DSTACK) {
                vm->dstack[vm->dsp++] = vm->r[ra];
                val = vm->r[ra];
            } else {
                vm->stack_overflow = 1u;
                *tk_out = TRACE_OVERFLOW;
            }
            break;
        case OP_POP_R:
            if (vm->dsp > 0u) {
                vm->r[ra] = vm->dstack[--vm->dsp];
                vm_set_zn(vm, vm->r[ra]);
                val = vm->r[ra];
            } else {
                vm->r[ra] = 0u;
                vm_set_zn(vm, 0u);
            }
            break;
        case OP_SENSE:
            if (b) {
                switch (p->b & 3u) {
                    case 0u: vm->r[ra] = board_pressed_plate_count(b); break;
                    case 1u: vm->r[ra] = board_plate_mask(b); break;
                    case 2u: vm->r[ra] = b->num_boxes; break;
                    case 3u: vm->r[ra] = vm->tick; break;
                }
            } else {
                vm->r[ra] = vm->tick;
            }
            vm_set_zn(vm, vm->r[ra]);
            val = vm->r[ra];
            break;
        case OP_OUT:
            if (b) {
                uint8_t port = (uint8_t)(p->b < BOARD_MAX_LAMPS ? p->b : 0u);
                b->lamps_val[port] = vm->r[ra];
                if (vm->r[ra]) b->lamp_mask |= (uint16_t)(1u << port);
                else b->lamp_mask &= (uint16_t)~(1u << port);
            }
            val = vm->r[ra];
            break;
        case OP_IN:
            if (b) {
                uint8_t port = (uint8_t)(p->b < BOARD_MAX_SWITCHES ? p->b : 0u);
                vm->r[ra] = b->switches_val[port];
            }
            vm_set_zn(vm, vm->r[ra]);
            val = vm->r[ra];
            break;
        default:
            break;
    }

    (void)val;
    return next_pc;
}

void vm_begin_tick(VmState *vm, BoardState *b, int8_t dx, int8_t dy) {
    vm->tick++;
    if (!vm->coroutine_mode) vm->pc = 0u;
    vm->steps = 0u;
    vm->sp = 0u;
    vm->lsp = 0u;
    vm->halted = 0u;
    vm->overflow = 0u;
    vm->stack_overflow = 0u;
    vm->hit_breakpoint = 0u;
    vm->prev_executed = 0u;
    vm->event_count = 0u;
    memset(vm->slot_trace, TRACE_NONE, sizeof(vm->slot_trace));
    if (b) board_begin_tick(b, dx, dy, vm->tick);
}

static void vm_run_tick_internal(VmState *vm, VmBigRegs *br, BoardState *b,
                                 const Program *prog, int8_t dx, int8_t dy) {
    vm_begin_tick(vm, b, dx, dy);
    if (b && b->status != STATUS_PLAYING) return;

    uint32_t budget = vm->step_budget ? vm->step_budget : PATCH_DEFAULT_BUDGET;
    bool skip_next = false;
    bool cache_next = false;
    bool twice_next = false;
    bool clone_next = false;

    while (!vm->halted && vm->pc < prog->num_patches && vm->steps < budget) {
        if (b && b->status != STATUS_PLAYING) break;
        uint8_t slot = (uint8_t)vm->pc;
        const Patch *p = &prog->patches[slot];

        /* Breakpoint support (only stops if caller enabled breakpoints). */
        if (vm->steps > 0u && slot < 64u && (vm->breakpoint_mask & (UINT64_C(1) << slot))) {
            vm->hit_breakpoint = 1u;
            break;
        }

        if (skip_next) {
            vm_emit(vm, b, p, slot, TRACE_SKIP, 0u);
            skip_next = false;
            cache_next = false;
            twice_next = false;
            clone_next = false;
            vm->prev_executed = 0u;
            vm->pc = (uint32_t)slot + 1u;
            vm->steps++;
            continue;
        }

        if (!vm_eval_tag(b, vm, p, slot)) {
            vm_emit(vm, b, p, slot, TRACE_TAG_OFF, 0u);
            vm->prev_executed = 0u;
            vm->pc = (uint32_t)slot + 1u;
            vm->steps++;
            continue;
        }

        if (p->op == OP_SKIP) {
            vm_emit(vm, b, p, slot, TRACE_MOD, 0u);
            skip_next = true;
            cache_next = false;
            twice_next = false;
            clone_next = false;
            vm->prev_executed = 1u;
            vm->pc = (uint32_t)slot + 1u;
            vm->steps++;
            continue;
        }
        if (p->op == OP_CACHE) {
            vm_emit(vm, b, p, slot, TRACE_MOD, 0u);
            cache_next = true;
            twice_next = false;
            clone_next = false;
            vm->prev_executed = 1u;
            vm->pc = (uint32_t)slot + 1u;
            vm->steps++;
            continue;
        }
        if (p->op == OP_TWICE) {
            vm_emit(vm, b, p, slot, TRACE_MOD, 0u);
            twice_next = true;
            cache_next = false;
            clone_next = false;
            vm->prev_executed = 1u;
            vm->pc = (uint32_t)slot + 1u;
            vm->steps++;
            continue;
        }
        if (p->op == OP_CLONE) {
            vm_emit(vm, b, p, slot, TRACE_MOD, 0u);
            clone_next = true;
            twice_next = false;
            cache_next = false;
            vm->prev_executed = 1u;
            vm->pc = (uint32_t)slot + 1u;
            vm->steps++;
            continue;
        }

        uint32_t reps = twice_next ? 2u : 1u;
        if (clone_next && rule_op_is_world(p->op)) reps = 2u;
        bool did_cache = cache_next;
        twice_next = false;
        cache_next = false;
        clone_next = false;

        /* TAG_WHILE repeats up to PATCH_WHILE_MAX_REP times while condition holds. */
        if (p->tag == TAG_WHILE && reps < PATCH_WHILE_MAX_REP) reps = PATCH_WHILE_MAX_REP;

        uint32_t next_pc = (uint32_t)slot + 1u;
        uint8_t tk = TRACE_RAN;
        bool did_twice_move = false;

        for (uint32_t rep = 0u; rep < reps; ++rep) {
            if (rep > 0u && p->tag == TAG_WHILE && !vm_eval_tag(b, vm, p, slot)) break;

            if (br && br->enabled) {
                uint8_t ra = p->a & 7u;
                uint8_t rb = p->b & 7u;
                if (p->op == OP_SET) {
                    if (p->flags & PFLAG_B_IS_REG) mu_bignum_copy(&br->r[ra], &br->r[rb]);
                    else mu_bignum_from_u64(&br->r[ra], p->b);
                } else if (p->op == OP_INC) {
                    mu_bignum one; mu_bignum_from_u64(&one, 1u);
                    mu_bignum sum; mu_bignum_add(&sum, &br->r[ra], &one);
                    br->r[ra] = sum;
                } else if (p->op == OP_DEC) {
                    mu_bignum one; mu_bignum_from_u64(&one, 1u);
                    mu_bignum diff; mu_bignum_sub(&diff, &br->r[ra], &one);
                    br->r[ra] = diff;
                } else if (p->op == OP_ADD) {
                    mu_bignum sum; mu_bignum_add(&sum, &br->r[ra], &br->r[rb]);
                    br->r[ra] = sum;
                } else if (p->op == OP_SUB) {
                    mu_bignum diff; mu_bignum_sub(&diff, &br->r[ra], &br->r[rb]);
                    br->r[ra] = diff;
                } else if (p->op == OP_MUL) {
                    mu_bignum prod; mu_bignum_mul(&prod, &br->r[ra], &br->r[rb]);
                    br->r[ra] = prod;
                } else if (p->op == OP_COPY) {
                    mu_bignum_copy(&br->r[ra], &br->r[rb]);
                }
            }

            next_pc = vm_exec_op(vm, b, prog, p, slot, did_cache, &tk);
            if (reps == 2u && p->op == OP_MOVE && b && b->moved_this_tick) did_twice_move = true;
            if (vm->halted || (b && b->status != STATUS_PLAYING)) break;
        }

        if (reps == 2u && tk == TRACE_RAN) tk = TRACE_TWICE;
        if (did_twice_move && b) b->did_twice_move = 1u;
        vm_emit(vm, b, p, slot, tk, vm->r[p->a & 7u]);
        vm->prev_executed = 1u;
        vm->pc = next_pc;
        vm->steps++;
    }

    if (vm->steps >= budget && !vm->halted && vm->pc < prog->num_patches && !(b && b->status != STATUS_PLAYING)) {
        vm->overflow = 1u;
        if (vm->pc < PATCH_MAX_PROGRAM) vm->slot_trace[vm->pc] = TRACE_OVERFLOW;
    }
    if (b) board_end_tick(b);
}

void vm_run_tick(VmState *vm, BoardState *b, const Program *prog, int8_t dx, int8_t dy) {
    vm_run_tick_internal(vm, NULL, b, prog, dx, dy);
}

void vm_run_tick_big(VmState *vm, VmBigRegs *br, BoardState *b, const Program *prog, int8_t dx, int8_t dy) {
    vm_run_tick_internal(vm, br, b, prog, dx, dy);
}

bool vm_step_once(VmState *vm, BoardState *b, const Program *prog) {
    if (vm->halted || vm->pc >= prog->num_patches || vm->steps >= (vm->step_budget ? vm->step_budget : PATCH_DEFAULT_BUDGET)) {
        if (vm->steps >= (vm->step_budget ? vm->step_budget : PATCH_DEFAULT_BUDGET)) vm->overflow = 1u;
        return false;
    }
    if (b && b->status != STATUS_PLAYING) return false;
    uint8_t slot = (uint8_t)vm->pc;
    const Patch *p = &prog->patches[slot];
    if (!vm_eval_tag(b, vm, p, slot)) {
        vm_emit(vm, b, p, slot, TRACE_TAG_OFF, 0u);
        vm->prev_executed = 0u;
        vm->pc++;
        vm->steps++;
        return true;
    }
    uint8_t tk = TRACE_RAN;
    uint32_t next_pc = vm_exec_op(vm, b, prog, p, slot, false, &tk);
    vm_emit(vm, b, p, slot, tk, vm->r[p->a & 7u]);
    vm->prev_executed = 1u;
    vm->pc = next_pc;
    vm->steps++;
    return true;
}

int vm_format_patch(const Patch *p, uint8_t slot, char *out, uint32_t cap) {
    const OpDef *d = rule_op_def(p->op);
    const char *seal = (p->flags & PFLAG_SEALED) ? "[S] " : "";
    switch ((ArgSchema)d->arg_schema) {
        case ARG_TARGET:
            return snprintf(out, cap, "%u: %s%s -> %u", (unsigned)slot, seal, d->name, (unsigned)p->b);
        case ARG_COND:
            return snprintf(out, cap, "%u: %s%s %s", (unsigned)slot, seal, d->name, rule_cond_name(p->a));
        case ARG_REG_TGT:
            return snprintf(out, cap, "%u: %s%s R%u -> %u", (unsigned)slot, seal, d->name, (unsigned)(p->a & 7u), (unsigned)p->b);
        case ARG_IMM:
            return snprintf(out, cap, "%u: %s%s %u", (unsigned)slot, seal, d->name, (unsigned)p->b);
        case ARG_REG_IMM:
            if (p->flags & PFLAG_B_IS_REG)
                return snprintf(out, cap, "%u: %s%s R%u, R%u", (unsigned)slot, seal, d->name, (unsigned)(p->a & 7u), (unsigned)(p->b & 7u));
            return snprintf(out, cap, "%u: %s%s R%u, %u", (unsigned)slot, seal, d->name, (unsigned)(p->a & 7u), (unsigned)p->b);
        case ARG_REG:
            return snprintf(out, cap, "%u: %s%s R%u", (unsigned)slot, seal, d->name, (unsigned)(p->a & 7u));
        case ARG_REG_REG:
            return snprintf(out, cap, "%u: %s%s R%u, R%u", (unsigned)slot, seal, d->name, (unsigned)(p->a & 7u), (unsigned)(p->b & 7u));
        case ARG_OPT_CCW:
            return snprintf(out, cap, "%u: %s%s %s", (unsigned)slot, seal, d->name, (p->flags & PFLAG_CCW) ? "CCW" : "CW");
        default:
            return snprintf(out, cap, "%u: %s%s", (unsigned)slot, seal, d->name);
    }
}

int vm_format_event(const VmEvent *ev, char *out, uint32_t cap) {
    static const char *const k_tk[12] = {
        "NONE", "RAN", "SKIP", "2X", "LATCH", "HIT", "WIN", "MOD", "JMP", "HALT", "OVF", "OFF",
    };
    const char *tks = ev->trace_kind < 12u ? k_tk[ev->trace_kind] : "?";
    return snprintf(out, cap, "[%02u] %-7s %-5s val=%u pos=(%d,%d)",
                    (unsigned)ev->pc, rule_op_name(ev->op), tks,
                    (unsigned)ev->value, (int)ev->px, (int)ev->py);
}

/* ========================================================================== */
/* Sample & Turing-completeness proof programs (plan.md §5.3 & §5.4)          */
/* ========================================================================== */

void vm_sample_countdown(Program *prog, uint8_t start_val) {
    vm_program_clear(prog);
    vm_program_push(prog, patch_make(OP_SET, 0u, start_val, TAG_NONE, 0u));
    vm_program_push(prog, patch_make(OP_DEC, 0u, 0u, TAG_NONE, 0u));
    vm_program_push(prog, patch_make(OP_JNZ, 0u, 1u, TAG_NONE, 0u));
    vm_program_push(prog, patch_make(OP_HALT, 0u, 0u, TAG_NONE, 0u));
}

void vm_sample_add(Program *prog) {
    /* R0 + R1 -> R2 (destructive on R1). */
    vm_program_clear(prog);
    vm_program_push(prog, patch_make(OP_COPY, 2u, 0u, TAG_NONE, 0u));
    vm_program_push(prog, patch_make(OP_JZ,   1u, 5u, TAG_NONE, 0u));
    vm_program_push(prog, patch_make(OP_INC,  2u, 0u, TAG_NONE, 0u));
    vm_program_push(prog, patch_make(OP_DEC,  1u, 0u, TAG_NONE, 0u));
    vm_program_push(prog, patch_make(OP_JMP,  0u, 1u, TAG_NONE, 0u));
    vm_program_push(prog, patch_make(OP_HALT, 0u, 0u, TAG_NONE, 0u));
}

void vm_sample_fibonacci(Program *prog, uint8_t n) {
    /* Computes Fib(n) into R0 (0,1,1,2,3,5,8,13,...). */
    vm_program_clear(prog);
    vm_program_push(prog, patch_make(OP_SET,  0u, 0u, TAG_NONE, 0u));
    vm_program_push(prog, patch_make(OP_SET,  1u, 1u, TAG_NONE, 0u));
    vm_program_push(prog, patch_make(OP_SET,  3u, 0u, TAG_NONE, 0u));
    vm_program_push(prog, patch_make(OP_SET,  4u, n,  TAG_NONE, 0u));
    vm_program_push(prog, patch_make(OP_CMP,  3u, 4u, TAG_NONE, 0u));
    vm_program_push(prog, patch_make(OP_IF,   COND_Z, 0u, TAG_NONE, 0u));
    vm_program_push(prog, patch_make(OP_HALT, 0u, 0u, TAG_NONE, 0u));
    vm_program_push(prog, patch_make(OP_COPY, 2u, 0u, TAG_NONE, 0u));
    vm_program_push(prog, patch_make(OP_ADD,  2u, 1u, TAG_NONE, 0u));
    vm_program_push(prog, patch_make(OP_COPY, 0u, 1u, TAG_NONE, 0u));
    vm_program_push(prog, patch_make(OP_COPY, 1u, 2u, TAG_NONE, 0u));
    vm_program_push(prog, patch_make(OP_INC,  3u, 0u, TAG_NONE, 0u));
    vm_program_push(prog, patch_make(OP_JMP,  0u, 4u, TAG_NONE, 0u));
}

void vm_sample_tape_copy(Program *prog, uint8_t count) {
    /* Copies tape[0..count-1] to tape[count..2*count-1] using mem[] buffer. */
    vm_program_clear(prog);
    vm_program_push(prog, patch_make(OP_SET,  1u, 0u, TAG_NONE, 0u));
    vm_program_push(prog, patch_make(OP_SET,  2u, count, TAG_NONE, 0u));
    vm_program_push(prog, patch_make(OP_READ, 0u, 0u, TAG_NONE, 0u));
    vm_program_push(prog, patch_make(OP_POKE, 0u, 1u, TAG_NONE, PFLAG_B_IS_REG));
    vm_program_push(prog, patch_make(OP_TR,   0u, 0u, TAG_NONE, 0u));
    vm_program_push(prog, patch_make(OP_INC,  1u, 0u, TAG_NONE, 0u));
    vm_program_push(prog, patch_make(OP_CMP,  1u, 2u, TAG_NONE, 0u));
    vm_program_push(prog, patch_make(OP_IFNOT, COND_Z, 0u, TAG_NONE, 0u));
    vm_program_push(prog, patch_make(OP_JMP,  0u, 2u, TAG_NONE, 0u));
    vm_program_push(prog, patch_make(OP_SET,  1u, 0u, TAG_NONE, 0u));
    vm_program_push(prog, patch_make(OP_PEEK, 0u, 1u, TAG_NONE, PFLAG_B_IS_REG));
    vm_program_push(prog, patch_make(OP_WRITE,0u, 0u, TAG_NONE, 0u));
    vm_program_push(prog, patch_make(OP_TR,   0u, 0u, TAG_NONE, 0u));
    vm_program_push(prog, patch_make(OP_INC,  1u, 0u, TAG_NONE, 0u));
    vm_program_push(prog, patch_make(OP_CMP,  1u, 2u, TAG_NONE, 0u));
    vm_program_push(prog, patch_make(OP_IFNOT, COND_Z, 0u, TAG_NONE, 0u));
    vm_program_push(prog, patch_make(OP_JMP,  0u, 10u, TAG_NONE, 0u));
    vm_program_push(prog, patch_make(OP_HALT, 0u, 0u, TAG_NONE, 0u));
}

void vm_sample_minsky_multiply(Program *prog) {
    /* Pure 2-counter Minsky subset (INC/DEC/JZ/JMP/HALT): computes R0 * R1 -> R2 using R3 temp. */
    vm_program_clear(prog);
    /* 0: JZ R0, 12 (halt) */
    vm_program_push(prog, patch_make(OP_JZ,   0u, 12u, TAG_NONE, 0u));
    /* 1: DEC R0 */
    vm_program_push(prog, patch_make(OP_DEC,  0u, 0u, TAG_NONE, 0u));
    /* 2: JZ R1, 7 */
    vm_program_push(prog, patch_make(OP_JZ,   1u, 7u, TAG_NONE, 0u));
    /* 3: DEC R1 */
    vm_program_push(prog, patch_make(OP_DEC,  1u, 0u, TAG_NONE, 0u));
    /* 4: INC R2 */
    vm_program_push(prog, patch_make(OP_INC,  2u, 0u, TAG_NONE, 0u));
    /* 5: INC R3 */
    vm_program_push(prog, patch_make(OP_INC,  3u, 0u, TAG_NONE, 0u));
    /* 6: JMP 2 */
    vm_program_push(prog, patch_make(OP_JMP,  0u, 2u, TAG_NONE, 0u));
    /* 7: JZ R3, 0 */
    vm_program_push(prog, patch_make(OP_JZ,   3u, 0u, TAG_NONE, 0u));
    /* 8: DEC R3 */
    vm_program_push(prog, patch_make(OP_DEC,  3u, 0u, TAG_NONE, 0u));
    /* 9: INC R1 */
    vm_program_push(prog, patch_make(OP_INC,  1u, 0u, TAG_NONE, 0u));
    /* 10: JMP 7 */
    vm_program_push(prog, patch_make(OP_JMP,  0u, 7u, TAG_NONE, 0u));
    /* 11: NOP */
    vm_program_push(prog, patch_make(OP_NOP,  0u, 0u, TAG_NONE, 0u));
    /* 12: HALT */
    vm_program_push(prog, patch_make(OP_HALT, 0u, 0u, TAG_NONE, 0u));
}

void vm_sample_minsky_collatz_step(Program *prog) {
    /* Computes one Collatz step on R0 (even -> R0/2, odd -> 3*R0+1) using INC/DEC/JZ/JMP/HALT only. */
    vm_program_clear(prog);
    /* 0: JZ R0, 12 (done) */
    vm_program_push(prog, patch_make(OP_JZ,   0u, 12u, TAG_NONE, 0u));
    /* 1: DEC R0 */
    vm_program_push(prog, patch_make(OP_DEC,  0u, 0u, TAG_NONE, 0u));
    /* 2: JZ R0, 6 (odd remainder 1) */
    vm_program_push(prog, patch_make(OP_JZ,   0u, 6u, TAG_NONE, 0u));
    /* 3: DEC R0 */
    vm_program_push(prog, patch_make(OP_DEC,  0u, 0u, TAG_NONE, 0u));
    /* 4: INC R1 (quotient = R0 / 2) */
    vm_program_push(prog, patch_make(OP_INC,  1u, 0u, TAG_NONE, 0u));
    /* 5: JMP 0 */
    vm_program_push(prog, patch_make(OP_JMP,  0u, 0u, TAG_NONE, 0u));
    /* 6: Odd! Original n = 2*R1 + 1 -> 3n + 1 = 6*R1 + 4 */
    vm_program_push(prog, patch_make(OP_SET,  2u, 4u, TAG_NONE, 0u));
    /* 7: JZ R1, 11 */
    vm_program_push(prog, patch_make(OP_JZ,   1u, 11u, TAG_NONE, 0u));
    /* 8: DEC R1 */
    vm_program_push(prog, patch_make(OP_DEC,  1u, 0u, TAG_NONE, 0u));
    /* 9: SET R3, 6; ADD R2, R3 -> loop */
    vm_program_push(prog, patch_make(OP_SET,  3u, 6u, TAG_NONE, 0u));
    vm_program_push(prog, patch_make(OP_ADD,  2u, 3u, TAG_NONE, 0u));
    vm_program_push(prog, patch_make(OP_JMP,  0u, 7u, TAG_NONE, 0u));
    /* 12: Even! Move R1 -> R0 if R2 == 0, else R2 -> R0. */
    vm_program_push(prog, patch_make(OP_COPY, 0u, 1u, TAG_NONE, 0u));
    vm_program_push(prog, patch_make(OP_HALT, 0u, 0u, TAG_NONE, 0u));
    /* Adjust odd exit target to slot 14 so it copies R2 -> R0. */
    prog->patches[7].b = 14u;
    vm_program_push(prog, patch_make(OP_COPY, 0u, 2u, TAG_NONE, 0u));
    vm_program_push(prog, patch_make(OP_HALT, 0u, 0u, TAG_NONE, 0u));
}

void vm_sample_tm_binary_inc(Program *prog) {
    /* Binary-tape Turing Machine: increments LSB-first binary number starting at tape[head].
     * Stops at first 0 (writes 1 and halts); flips trailing 1s to 0s and moves right. */
    vm_program_clear(prog);
    /* 0: READ R0 */
    vm_program_push(prog, patch_make(OP_READ, 0u, 0u, TAG_NONE, 0u));
    /* 1: JZ R0, 6 */
    vm_program_push(prog, patch_make(OP_JZ,   0u, 6u, TAG_NONE, 0u));
    /* 2: SET R1, 0 */
    vm_program_push(prog, patch_make(OP_SET,  1u, 0u, TAG_NONE, 0u));
    /* 3: WRITE R1 */
    vm_program_push(prog, patch_make(OP_WRITE,1u, 0u, TAG_NONE, 0u));
    /* 4: TR */
    vm_program_push(prog, patch_make(OP_TR,   0u, 0u, TAG_NONE, 0u));
    /* 5: JMP 0 */
    vm_program_push(prog, patch_make(OP_JMP,  0u, 0u, TAG_NONE, 0u));
    /* 6: SET R1, 1 */
    vm_program_push(prog, patch_make(OP_SET,  1u, 1u, TAG_NONE, 0u));
    /* 7: WRITE R1 */
    vm_program_push(prog, patch_make(OP_WRITE,1u, 0u, TAG_NONE, 0u));
    /* 8: HALT */
    vm_program_push(prog, patch_make(OP_HALT, 0u, 0u, TAG_NONE, 0u));
}

void vm_sample_tm_unary_to_binary(Program *prog) {
    /* Converts unary count of 1s starting at tape[0] into LSB-first binary at tape[8..]. */
    vm_program_clear(prog);
    /* Count 1s into R2 */
    vm_program_push(prog, patch_make(OP_SET,  2u, 0u, TAG_NONE, 0u));
    vm_program_push(prog, patch_make(OP_READ, 0u, 0u, TAG_NONE, 0u));
    vm_program_push(prog, patch_make(OP_JZ,   0u, 6u, TAG_NONE, 0u));
    vm_program_push(prog, patch_make(OP_INC,  2u, 0u, TAG_NONE, 0u));
    vm_program_push(prog, patch_make(OP_TR,   0u, 0u, TAG_NONE, 0u));
    vm_program_push(prog, patch_make(OP_JMP,  0u, 1u, TAG_NONE, 0u));
    /* Advance head past separator to write binary at index >= head+1 */
    vm_program_push(prog, patch_make(OP_TR,   0u, 0u, TAG_NONE, 0u));
    /* 7: Write bit = R2 & 1, shift right */
    vm_program_push(prog, patch_make(OP_SET,  3u, 1u, TAG_NONE, 0u));
    vm_program_push(prog, patch_make(OP_COPY, 4u, 2u, TAG_NONE, 0u));
    vm_program_push(prog, patch_make(OP_AND,  4u, 3u, TAG_NONE, 0u));
    vm_program_push(prog, patch_make(OP_WRITE,4u, 0u, TAG_NONE, 0u));
    vm_program_push(prog, patch_make(OP_TR,   0u, 0u, TAG_NONE, 0u));
    vm_program_push(prog, patch_make(OP_SHR,  2u, 1u, TAG_NONE, 0u));
    vm_program_push(prog, patch_make(OP_JNZ,  2u, 7u, TAG_NONE, 0u));
    vm_program_push(prog, patch_make(OP_HALT, 0u, 0u, TAG_NONE, 0u));
}

void vm_sample_tm_busy_beaver_3(Program *prog) {
    /* Classic 3-state 2-symbol Busy Beaver (BB(3)): writes 6 ones and halts in 14 TM steps!
     * Start tape_head at >= 8 so left moves never clamp.
     *   A,0 -> 1,R,B   A,1 -> 1,R,HALT
     *   B,0 -> 0,R,C   B,1 -> 1,R,B
     *   C,0 -> 1,L,C   C,1 -> 1,L,A
     */
    vm_program_clear(prog);
    /* A (0..8) */
    vm_program_push(prog, patch_make(OP_READ, 0u, 0u, TAG_NONE, 0u));   /* 0 */
    vm_program_push(prog, patch_make(OP_JNZ,  0u, 6u, TAG_NONE, 0u));   /* 1 */
    vm_program_push(prog, patch_make(OP_SET,  1u, 1u, TAG_NONE, 0u));   /* 2 */
    vm_program_push(prog, patch_make(OP_WRITE,1u, 0u, TAG_NONE, 0u));   /* 3 */
    vm_program_push(prog, patch_make(OP_TR,   0u, 0u, TAG_NONE, 0u));   /* 4 */
    vm_program_push(prog, patch_make(OP_JMP,  0u, 9u, TAG_NONE, 0u));   /* 5 -> B */
    vm_program_push(prog, patch_make(OP_SET,  1u, 1u, TAG_NONE, 0u));   /* 6 */
    vm_program_push(prog, patch_make(OP_WRITE,1u, 0u, TAG_NONE, 0u));   /* 7 */
    vm_program_push(prog, patch_make(OP_HALT, 0u, 0u, TAG_NONE, 0u));   /* 8 */
    /* B (9..18) */
    vm_program_push(prog, patch_make(OP_READ, 0u, 0u, TAG_NONE, 0u));   /* 9 */
    vm_program_push(prog, patch_make(OP_JNZ,  0u, 15u, TAG_NONE, 0u));  /* 10 */
    vm_program_push(prog, patch_make(OP_SET,  1u, 0u, TAG_NONE, 0u));   /* 11 */
    vm_program_push(prog, patch_make(OP_WRITE,1u, 0u, TAG_NONE, 0u));   /* 12 */
    vm_program_push(prog, patch_make(OP_TR,   0u, 0u, TAG_NONE, 0u));   /* 13 */
    vm_program_push(prog, patch_make(OP_JMP,  0u, 19u, TAG_NONE, 0u));  /* 14 -> C */
    vm_program_push(prog, patch_make(OP_SET,  1u, 1u, TAG_NONE, 0u));   /* 15 */
    vm_program_push(prog, patch_make(OP_WRITE,1u, 0u, TAG_NONE, 0u));   /* 16 */
    vm_program_push(prog, patch_make(OP_TR,   0u, 0u, TAG_NONE, 0u));   /* 17 */
    vm_program_push(prog, patch_make(OP_JMP,  0u, 9u, TAG_NONE, 0u));   /* 18 -> B */
    /* C (19..28) */
    vm_program_push(prog, patch_make(OP_READ, 0u, 0u, TAG_NONE, 0u));   /* 19 */
    vm_program_push(prog, patch_make(OP_JNZ,  0u, 25u, TAG_NONE, 0u));  /* 20 */
    vm_program_push(prog, patch_make(OP_SET,  1u, 1u, TAG_NONE, 0u));   /* 21 */
    vm_program_push(prog, patch_make(OP_WRITE,1u, 0u, TAG_NONE, 0u));   /* 22 */
    vm_program_push(prog, patch_make(OP_TL,   0u, 0u, TAG_NONE, 0u));   /* 23 */
    vm_program_push(prog, patch_make(OP_JMP,  0u, 19u, TAG_NONE, 0u));  /* 24 -> C */
    vm_program_push(prog, patch_make(OP_SET,  1u, 1u, TAG_NONE, 0u));   /* 25 */
    vm_program_push(prog, patch_make(OP_WRITE,1u, 0u, TAG_NONE, 0u));   /* 26 */
    vm_program_push(prog, patch_make(OP_TL,   0u, 0u, TAG_NONE, 0u));   /* 27 */
    vm_program_push(prog, patch_make(OP_JMP,  0u, 0u, TAG_NONE, 0u));   /* 28 -> A */
}

void vm_sample_sort3_tape(Program *prog) {
    /* Sorts tape[0..2] ascending in place (4-bit values 0..15) via 3 compare-swaps. */
    vm_program_clear(prog);
    /* 0..4 load R0, R1, R2 */
    vm_program_push(prog, patch_make(OP_READ,  0u, 0u, TAG_NONE, 0u)); /* 0 */
    vm_program_push(prog, patch_make(OP_TR,    0u, 0u, TAG_NONE, 0u)); /* 1 */
    vm_program_push(prog, patch_make(OP_READ,  1u, 0u, TAG_NONE, 0u)); /* 2 */
    vm_program_push(prog, patch_make(OP_TR,    0u, 0u, TAG_NONE, 0u)); /* 3 */
    vm_program_push(prog, patch_make(OP_READ,  2u, 0u, TAG_NONE, 0u)); /* 4 */
    /* Bubble pass via mem[0..2] */
    /* Macro: if R_a > R_b -> swap using R3, R4 */
    /* Compare R0, R1: R4 = 0 if R0 <= R1 (using CMP sets N when signed/unsigned diff < 0?
     * Here values are 4-bit 0..15, so bit 31 = N is set iff a < b!). */
    /* 5..10: swap(R0, R1) if R0 > R1 */
    vm_program_push(prog, patch_make(OP_COPY,  3u, 1u, TAG_NONE, 0u)); /* 5 */
    vm_program_push(prog, patch_make(OP_SUB,   3u, 0u, TAG_NONE, 0u)); /* 6: R1-R0 */
    vm_program_push(prog, patch_make(OP_SHR,   3u, 31u, TAG_NONE, 0u));/* 7: 1 iff R1<R0 */
    vm_program_push(prog, patch_make(OP_JZ,    3u, 12u, TAG_NONE, 0u));/* 8 */
    vm_program_push(prog, patch_make(OP_COPY,  4u, 0u, TAG_NONE, 0u)); /* 9 */
    vm_program_push(prog, patch_make(OP_COPY,  0u, 1u, TAG_NONE, 0u)); /* 10 */
    vm_program_push(prog, patch_make(OP_COPY,  1u, 4u, TAG_NONE, 0u)); /* 11 */
    /* 12..18: swap(R1, R2) if R1 > R2 */
    vm_program_push(prog, patch_make(OP_COPY,  3u, 2u, TAG_NONE, 0u)); /* 12 */
    vm_program_push(prog, patch_make(OP_SUB,   3u, 1u, TAG_NONE, 0u)); /* 13 */
    vm_program_push(prog, patch_make(OP_SHR,   3u, 31u, TAG_NONE, 0u));/* 14 */
    vm_program_push(prog, patch_make(OP_JZ,    3u, 19u, TAG_NONE, 0u));/* 15 */
    vm_program_push(prog, patch_make(OP_COPY,  4u, 1u, TAG_NONE, 0u)); /* 16 */
    vm_program_push(prog, patch_make(OP_COPY,  1u, 2u, TAG_NONE, 0u)); /* 17 */
    vm_program_push(prog, patch_make(OP_COPY,  2u, 4u, TAG_NONE, 0u)); /* 18 */
    /* 19..25: swap(R0, R1) if R0 > R1 */
    vm_program_push(prog, patch_make(OP_COPY,  3u, 1u, TAG_NONE, 0u)); /* 19 */
    vm_program_push(prog, patch_make(OP_SUB,   3u, 0u, TAG_NONE, 0u)); /* 20 */
    vm_program_push(prog, patch_make(OP_SHR,   3u, 31u, TAG_NONE, 0u));/* 21 */
    vm_program_push(prog, patch_make(OP_JZ,    3u, 26u, TAG_NONE, 0u));/* 22 */
    vm_program_push(prog, patch_make(OP_COPY,  4u, 0u, TAG_NONE, 0u)); /* 23 */
    vm_program_push(prog, patch_make(OP_COPY,  0u, 1u, TAG_NONE, 0u)); /* 24 */
    vm_program_push(prog, patch_make(OP_COPY,  1u, 4u, TAG_NONE, 0u)); /* 25 */
    /* 26..31: write back R2, R1, R0 */
    vm_program_push(prog, patch_make(OP_WRITE, 2u, 0u, TAG_NONE, 0u)); /* 26 */
    vm_program_push(prog, patch_make(OP_TL,    0u, 0u, TAG_NONE, 0u)); /* 27 */
    vm_program_push(prog, patch_make(OP_WRITE, 1u, 0u, TAG_NONE, 0u)); /* 28 */
    vm_program_push(prog, patch_make(OP_TL,    0u, 0u, TAG_NONE, 0u)); /* 29 */
    vm_program_push(prog, patch_make(OP_WRITE, 0u, 0u, TAG_NONE, 0u)); /* 30 */
    vm_program_push(prog, patch_make(OP_HALT,  0u, 0u, TAG_NONE, 0u)); /* 31 */
}
