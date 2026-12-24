#ifndef PATCH_SOLVER_H
#define PATCH_SOLVER_H

/* Route BFS/A* solver (using mu_swiss_map + mu_frame_allocator, zero per-node
 * malloc), bounded program synthesizer, and 3-tier hint extraction (plan.md §7.1, §8.3). */

#include "puzzles.h"

#define SOLVER_MAX_STEPS     32u
#define SOLVER_DEFAULT_NODES 30000u

typedef enum SolverActionKind {
    SACT_MOVE = 0,
    SACT_SWAP = 1
} SolverActionKind;

typedef struct SolverAction {
    uint8_t kind; /* SolverActionKind */
    int8_t  a;    /* dx or slot_a */
    int8_t  b;    /* dy or slot_b */
    uint8_t pad;
} SolverAction;

typedef struct SolveResult {
    bool         solvable;
    uint8_t      par_turns;
    uint8_t      par_edits;
    uint8_t      action_count;
    uint8_t      best_rule_count;
    uint8_t      best_rules[PATCH_MAX_PROGRAM];
    SolverAction actions[SOLVER_MAX_STEPS];
    uint32_t     explored_nodes;
    uint64_t     solution_sig;
} SolveResult;

typedef struct HintInfo {
    uint8_t tier;           /* 1=Nudge, 2=Insight, 3=Reveal */
    int8_t  highlight_slot; /* -1 if none */
    int8_t  reveal_from;
    int8_t  reveal_to;
    int8_t  reveal_dx, reveal_dy;
    bool    is_swap;
    char    text[128];
} HintInfo;

/* Solve a route/world board with fixed program rules (BFS on BoardState). */
SolveResult solver_solve_moves(const BoardState *start, const uint8_t *rules, uint8_t num_rules,
                               uint32_t node_budget);

/* Solve allowing up to `max_edits` rule reorderings (swaps/moves) + movement. */
SolveResult solver_solve_route(const BoardState *start, const uint8_t *start_rules, uint8_t num_rules,
                               uint8_t max_edits, uint32_t node_budget);

/* Bounded program synthesizer for small computation/logic puzzles (up to 4 patches). */
bool        solver_synthesize(const PuzzleSpec *spec, uint8_t max_len, uint32_t candidate_budget,
                              Program *out_prog, uint32_t *tested_out);

/* Exhaustive truth-table checker for logic puzzles. */
bool        solver_verify_logic_exhaustive(const PuzzleSpec *spec, const Program *prog, uint8_t num_inputs);

/* 3-tier hint extraction from the solver / reference solution (plan.md §8.3). */
HintInfo    solver_hint(const BoardState *board, const Program *prog, const PuzzleSpec *spec, uint8_t tier);

#endif
