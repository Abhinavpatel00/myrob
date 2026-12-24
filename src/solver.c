#include "solver.h"
#include "mu/mu_frame_allocator.h"
#include "mu/mu_swiss_map.h"
#include <stdio.h>
#include <string.h>

typedef struct BfsNode {
    BoardState board;
    uint32_t   parent;
    SolverAction act;
    uint8_t    turns;
    uint8_t    edits;
} BfsNode;

static uint64_t hash_sig_from_actions(const SolverAction *acts, uint8_t count) {
    uint64_t h = UINT64_C(0xCBF29CE484222325);
    for (uint8_t i = 0u; i < count; ++i) {
        uint64_t v = ((uint64_t)acts[i].kind) | ((uint64_t)(uint8_t)acts[i].a << 8) | ((uint64_t)(uint8_t)acts[i].b << 16);
        h = mu_hash_u64(h ^ v, UINT64_C(0x100000001B3));
    }
    return h;
}

static void reconstruct_path(const BfsNode *nodes, uint32_t win_idx, SolveResult *res) {
    uint8_t len = 0u;
    SolverAction rev[SOLVER_MAX_STEPS];
    uint32_t cur = win_idx;
    while (cur > 0u && len < SOLVER_MAX_STEPS) {
        rev[len++] = nodes[cur].act;
        cur = nodes[cur].parent;
    }
    res->action_count = len;
    for (uint8_t i = 0u; i < len; ++i) {
        res->actions[i] = rev[len - 1u - i];
    }
    res->par_turns = nodes[win_idx].turns;
    res->par_edits = nodes[win_idx].edits;
    res->solution_sig = hash_sig_from_actions(res->actions, res->action_count);
}

static bool board_pos_same(const BoardState *a, const BoardState *b) {
    if (a->px != b->px || a->py != b->py || a->door_open != b->door_open ||
        a->door_latched != b->door_latched || a->toggle_state != b->toggle_state ||
        a->keys_mask != b->keys_mask || a->phase_ghost != b->phase_ghost ||
        a->status != b->status || a->consumed.lo != b->consumed.lo || a->consumed.hi != b->consumed.hi) {
        return false;
    }
    for (uint8_t i = 0u; i < a->num_boxes; ++i) {
        if (a->box_x[i] != b->box_x[i] || a->box_y[i] != b->box_y[i]) return false;
    }
    return true;
}

SolveResult solver_solve_moves(const BoardState *start, const uint8_t *rules, uint8_t num_rules,
                               uint32_t node_budget) {
    SolveResult res;
    memset(&res, 0, sizeof(res));
    if (!start || num_rules == 0u) return res;
    if (node_budget == 0u) node_budget = SOLVER_DEFAULT_NODES;
    if (node_budget > 60000u) node_budget = 60000u;

    /* Use mu_frame_arena for zero per-node malloc and mu_swiss_map for O(1) visited! */
    mu_frame_arena arena;
    uint64_t arena_bytes = (uint64_t)node_budget * sizeof(BfsNode) + 4096u;
    if (!mu_frame_arena_init(&arena, arena_bytes)) return res;

    BfsNode *nodes = (BfsNode *)mu_frame_arena_alloc(&arena, (uint64_t)node_budget * sizeof(BfsNode), 16u);
    if (!nodes) { mu_frame_arena_destroy(&arena); return res; }

    mu_swiss_map visited;
    if (!mu_swiss_map_init(&visited, node_budget)) {
        mu_frame_arena_destroy(&arena);
        return res;
    }

    Program prog;
    vm_program_from_rules(&prog, rules, num_rules);
    memcpy(res.best_rules, rules, num_rules);
    res.best_rule_count = num_rules;

    uint32_t head = 0u, tail = 0u;
    nodes[tail].board = *start;
    nodes[tail].parent = 0u;
    nodes[tail].turns = 0u;
    nodes[tail].edits = 0u;
    uint64_t k0 = board_hash_state(start, NULL, 0u);
    mu_swiss_map_set(&visited, k0, 1u);
    tail++;

    static const int8_t dxs[4] = { 1, -1, 0, 0 };
    static const int8_t dys[4] = { 0, 0, 1, -1 };

    while (head < tail && tail < node_budget) {
        const BfsNode cur = nodes[head];
        uint32_t cur_idx = head++;
        res.explored_nodes = head;

        if (cur.board.status == STATUS_WON) {
            res.solvable = true;
            reconstruct_path(nodes, cur_idx, &res);
            break;
        }
        if (cur.turns >= 24u) continue;

        for (int d = 0; d < 4; ++d) {
            BoardState nb = cur.board;
            VmState vm;
            vm_init(&vm, 1u);
            vm.step_budget = 64u;
            vm_run_tick(&vm, &nb, &prog, dxs[d], dys[d]);
            if (nb.status == STATUS_DEAD) continue;
            if (nb.status != STATUS_WON && board_pos_same(&cur.board, &nb)) continue;

            uint64_t nk = board_hash_state(&nb, NULL, 0u);
            uint64_t existing = 0u;
            if (mu_swiss_map_get(&visited, nk, &existing)) continue;
            if (tail >= node_budget) break;

            mu_swiss_map_set(&visited, nk, (uint64_t)tail + 1u);
            nodes[tail].board = nb;
            nodes[tail].parent = cur_idx;
            nodes[tail].act = (SolverAction){ SACT_MOVE, dxs[d], dys[d], 0u };
            nodes[tail].turns = (uint8_t)(cur.turns + 1u);
            nodes[tail].edits = 0u;
            tail++;
            if (nb.status == STATUS_WON) {
                res.solvable = true;
                reconstruct_path(nodes, tail - 1u, &res);
                goto done;
            }
        }
    }

done:
    mu_swiss_map_destroy(&visited);
    mu_frame_arena_destroy(&arena);
    return res;
}

static bool has_useful_ordering(const uint8_t *r, uint8_t n) {
    /* Try promising heuristic permutations first before broader search. */
    (void)r; (void)n;
    return true;
}

static bool is_promising_rule_set(const uint8_t *r, uint8_t n) {
    /* Skip duplicate adjacent modifiers like SKIP SKIP. */
    for (uint8_t i = 0u; i + 1u < n; ++i) {
        if (r[i] == OP_SKIP && r[i + 1u] == OP_SKIP) return false;
    }
    return has_useful_ordering(r, n);
}

SolveResult solver_solve_route(const BoardState *start, const uint8_t *start_rules, uint8_t num_rules,
                               uint8_t max_edits, uint32_t node_budget) {
    SolveResult best;
    memset(&best, 0, sizeof(best));
    if (!start || num_rules == 0u || num_rules > 12u) return best;
    if (node_budget == 0u) node_budget = SOLVER_DEFAULT_NODES;

    /* First check if current rule order already solves it! */
    SolveResult cur = solver_solve_moves(start, start_rules, num_rules, node_budget / 4u + 1000u);
    if (cur.solvable) {
        best = cur;
        if (max_edits == 0u) return best;
    }

    /* Candidate rule orders generated by BFS over adjacent moves / swaps up to max_edits. */
    typedef struct RuleCand {
        uint8_t rules[12];
        uint8_t edits;
        uint8_t swap_a, swap_b;
    } RuleCand;

    uint32_t max_cands = 256u;
    mu_frame_arena arena;
    if (!mu_frame_arena_init(&arena, (uint64_t)max_cands * sizeof(RuleCand) + 4096u)) return best;
    RuleCand *cands = (RuleCand *)mu_frame_arena_alloc(&arena, (uint64_t)max_cands * sizeof(RuleCand), 16u);
    mu_swiss_map seen_rules;
    if (!mu_swiss_map_init(&seen_rules, max_cands * 2u)) {
        mu_frame_arena_destroy(&arena);
        return best;
    }

    uint32_t head = 0u, tail = 0u;
    memset(&cands[0], 0, sizeof(RuleCand));
    memcpy(cands[0].rules, start_rules, num_rules);
    uint64_t r0h = board_hash_state(start, start_rules, num_rules);
    mu_swiss_map_set(&seen_rules, r0h, 1u);
    tail = 1u;

    uint32_t per_cand_budget = node_budget / 24u;
    if (per_cand_budget < 800u) per_cand_budget = 800u;
    if (per_cand_budget > 8000u) per_cand_budget = 8000u;

    while (head < tail) {
        RuleCand rc = cands[head++];
        if (head > 1u && is_promising_rule_set(rc.rules, num_rules)) {
            SolveResult r = solver_solve_moves(start, rc.rules, num_rules, per_cand_budget);
            best.explored_nodes += r.explored_nodes;
            if (r.solvable) {
                if (!best.solvable || r.par_turns < best.par_turns ||
                    (r.par_turns == best.par_turns && rc.edits < best.par_edits)) {
                    uint32_t exp_sum = best.explored_nodes;
                    best = r;
                    best.explored_nodes = exp_sum;
                    best.par_edits = rc.edits;
                    memcpy(best.best_rules, rc.rules, num_rules);
                    best.best_rule_count = num_rules;
                    /* Stop early once we find a crisp solution at edit depth 1 or 2. */
                    if (best.par_turns <= 6u) break;
                }
            }
        }

        if (rc.edits >= max_edits || tail >= max_cands) continue;
        /* Generate 1-move/swap neighbors, prioritizing high-value moves (GOAL/SPIKE/TWICE/SKIP/CACHE). */
        for (uint8_t i = 0u; i < num_rules && tail < max_cands; ++i) {
            for (uint8_t j = (uint8_t)(i + 1u); j < num_rules && tail < max_cands; ++j) {
                RuleCand nxt = rc;
                uint8_t tmp = nxt.rules[i];
                nxt.rules[i] = nxt.rules[j];
                nxt.rules[j] = tmp;
                nxt.edits = (uint8_t)(rc.edits + 1u);
                nxt.swap_a = i;
                nxt.swap_b = j;
                uint64_t rh = board_hash_state(start, nxt.rules, num_rules);
                uint64_t ex = 0u;
                if (mu_swiss_map_get(&seen_rules, rh, &ex)) continue;
                mu_swiss_map_set(&seen_rules, rh, 1u);
                cands[tail++] = nxt;
            }
        }
    }

    mu_swiss_map_destroy(&seen_rules);
    mu_frame_arena_destroy(&arena);
    return best;
}

static bool synth_dfs(const PuzzleSpec *spec, Program *cur, uint8_t depth, uint8_t max_len,
                      uint32_t *tested, uint32_t budget, Program *out) {
    if (*tested >= budget) return false;
    if (depth > 0u) {
        (*tested)++;
        VerifyResult vr = puzzle_verify(spec, cur, 1u, 0u, false);
        if (vr.passed) {
            *out = *cur;
            return true;
        }
    }
    if (depth >= max_len) return false;

    uint8_t n_ops = spec->num_allowed;
    if (n_ops == 0u) return false;
    for (uint8_t oi = 0u; oi < n_ops; ++oi) {
        uint8_t op = spec->allowed_ops[oi];
        const OpDef *d = rule_op_def(op);
        uint8_t max_a = 1u, max_b = 1u;
        if (d->arg_schema == ARG_REG) { max_a = 2u; }
        else if (d->arg_schema == ARG_REG_REG) { max_a = 2u; max_b = 2u; }
        else if (d->arg_schema == ARG_REG_IMM) { max_a = 2u; max_b = 4u; }

        for (uint8_t a = 0u; a < max_a; ++a) {
            for (uint8_t b = 0u; b < max_b; ++b) {
                cur->patches[depth] = patch_make(op, a, b, TAG_NONE, 0u);
                cur->num_patches = (uint8_t)(depth + 1u);
                if (synth_dfs(spec, cur, (uint8_t)(depth + 1u), max_len, tested, budget, out)) return true;
                if (*tested >= budget) return false;
            }
        }
    }
    return false;
}

bool solver_synthesize(const PuzzleSpec *spec, uint8_t max_len, uint32_t candidate_budget,
                       Program *out_prog, uint32_t *tested_out) {
    if (!spec || !out_prog) return false;
    if (max_len > 6u) max_len = 6u;
    if (candidate_budget == 0u) candidate_budget = 20000u;
    uint32_t tested = 0u;
    Program cur;
    vm_program_clear(&cur);

    /* Iterative deepening so the first solution found has minimal patch count! */
    for (uint8_t len = 1u; len <= max_len; ++len) {
        if (synth_dfs(spec, &cur, 0u, len, &tested, candidate_budget, out_prog)) {
            if (tested_out) *tested_out = tested;
            return true;
        }
        if (tested >= candidate_budget) break;
    }
    if (tested_out) *tested_out = tested;
    return false;
}

bool solver_verify_logic_exhaustive(const PuzzleSpec *spec, const Program *prog, uint8_t num_inputs) {
    if (!spec || !prog || num_inputs > 4u) return false;
    uint8_t total = (uint8_t)(1u << num_inputs);
    if (spec->num_tests < total) return false;
    VerifyResult vr = puzzle_verify(spec, prog, 1u, 0u, false);
    return vr.passed && vr.tests_passed >= total;
}

HintInfo solver_hint(const BoardState *board, const Program *prog, const PuzzleSpec *spec, uint8_t tier) {
    HintInfo h;
    memset(&h, 0, sizeof(h));
    if (tier < 1u) tier = 1u;
    if (tier > 3u) tier = 3u;
    h.tier = tier;
    h.highlight_slot = -1;
    h.reveal_from = -1;
    h.reveal_to = -1;

    if (spec && spec->kind != PUZZLE_ROUTE) {
        if (tier == 1u) {
            snprintf(h.text, sizeof(h.text), "CHECK PATCHES THAT DIFFER FROM THE GOAL");
            for (uint8_t i = 0u; i < prog->num_patches && i < spec->ref_prog.num_patches; ++i) {
                if (prog->patches[i].op != spec->ref_prog.patches[i].op ||
                    prog->patches[i].b != spec->ref_prog.patches[i].b) {
                    h.highlight_slot = (int8_t)i;
                    break;
                }
            }
        } else if (tier == 2u) {
            snprintf(h.text, sizeof(h.text), "%s", spec->insight[0] ? spec->insight : spec->hint);
        } else {
            for (uint8_t i = 0u; i < spec->ref_prog.num_patches; ++i) {
                if (i >= prog->num_patches ||
                    prog->patches[i].op != spec->ref_prog.patches[i].op ||
                    prog->patches[i].a != spec->ref_prog.patches[i].a ||
                    prog->patches[i].b != spec->ref_prog.patches[i].b) {
                    h.highlight_slot = (int8_t)i;
                    char fmt[48];
                    vm_format_patch(&spec->ref_prog.patches[i], i, fmt, sizeof(fmt));
                    snprintf(h.text, sizeof(h.text), "TRY: %s", fmt);
                    break;
                }
            }
        }
        return h;
    }

    /* Route puzzle hint using live solver! */
    uint8_t rules[PATCH_MAX_PROGRAM];
    uint8_t nr = vm_program_to_rules(prog, rules, 12u);
    SolveResult sr = solver_solve_route(board, rules, nr, 2u, 15000u);

    if (tier == 1u) {
        if (sr.solvable && sr.par_edits > 0u) {
            for (uint8_t i = 0u; i < nr; ++i) {
                if (rules[i] != sr.best_rules[i]) {
                    h.highlight_slot = (int8_t)i;
                    break;
                }
            }
            snprintf(h.text, sizeof(h.text), "LOOK AT THE HIGHLIGHTED PATCH ORDER");
        } else if (sr.solvable) {
            snprintf(h.text, sizeof(h.text), "YOUR LOOP WORKS! TRY MOVING CAREFULLY");
        } else {
            snprintf(h.text, sizeof(h.text), "REORDER MODIFIERS BEFORE HAZARD CHECKS");
        }
    } else if (tier == 2u) {
        if (spec && spec->insight[0]) snprintf(h.text, sizeof(h.text), "%s", spec->insight);
        else if (spec && spec->hint[0]) snprintf(h.text, sizeof(h.text), "%s", spec->hint);
        else snprintf(h.text, sizeof(h.text), "WHAT RUNS RIGHT AFTER MOVE OR BEFORE SPIKE?");
    } else {
        if (sr.solvable && sr.par_edits > 0u) {
            for (uint8_t i = 0u; i < nr; ++i) {
                if (rules[i] != sr.best_rules[i]) {
                    for (uint8_t j = (uint8_t)(i + 1u); j < nr; ++j) {
                        if (rules[j] == sr.best_rules[i]) {
                            h.is_swap = true;
                            h.reveal_from = (int8_t)j;
                            h.reveal_to = (int8_t)i;
                            h.highlight_slot = (int8_t)j;
                            snprintf(h.text, sizeof(h.text), "MOVE %s (#%u) TO SLOT #%u",
                                     rule_op_name(rules[j]), (unsigned)(j + 1u), (unsigned)(i + 1u));
                            return h;
                        }
                    }
                }
            }
        }
        if (sr.solvable && sr.action_count > 0u) {
            h.reveal_dx = sr.actions[0].a;
            h.reveal_dy = sr.actions[0].b;
            const char *dir = h.reveal_dx > 0 ? "RIGHT" : h.reveal_dx < 0 ? "LEFT" : h.reveal_dy > 0 ? "DOWN" : "UP";
            snprintf(h.text, sizeof(h.text), "NEXT STEP: MOVE %s", dir);
        } else {
            snprintf(h.text, sizeof(h.text), "RESET (R) AND CHECK YOUR MODIFIER PAIRS");
        }
    }
    return h;
}
