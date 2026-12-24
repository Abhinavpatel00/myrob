#ifndef PATCH_GEN_H
#define PATCH_GEN_H

/* Seeded procedural generator across all puzzle families (plan.md §7).
 * Uses mu_pcg32 + mu_daily_seed, solver/verifier gated, anti-repetition ring,
 * fallback verified pool, remix mutators, Daily Pattern, and async prefetch. */

#include "puzzles.h"
#include "solver.h"

#define GEN_VERSION        1u
#define GEN_HISTORY_CAP    20u
#define GEN_DAILY_COUNT    5u
#define GEN_HARD_CAP_MS    40.0

typedef enum GauntletKind {
    GAUNTLET_NONE      = 0,
    GAUNTLET_BLITZ     = 1,
    GAUNTLET_NO_UNDO   = 2,
    GAUNTLET_ONE_CHIP  = 3,
    GAUNTLET_MINIMAL   = 4,
    GAUNTLET_TURING    = 5,
    GAUNTLET_COUNT     = 6
} GauntletKind;

typedef struct GenHistory {
    uint64_t sigs[GEN_HISTORY_CAP];
    uint8_t  head;
    uint8_t  count;
} GenHistory;

typedef struct GenRecipe {
    uint64_t seed;
    uint8_t  chapter;     /* 0..9 */
    uint8_t  level_num;   /* 0..23 */
    uint8_t  puzzle_kind; /* PuzzleKind */
    uint8_t  mutators;    /* MUT_* */
    uint8_t  target_diff; /* 1..100 */
    uint8_t  gauntlet;    /* GauntletKind */
} GenRecipe;

typedef struct DailyPattern {
    uint32_t   day_index;
    uint64_t   base_seed;
    uint32_t   mutator_mask;
    PuzzleSpec levels[GEN_DAILY_COUNT];
} DailyPattern;

void        gen_history_init(GenHistory *h);
bool        gen_history_seen(const GenHistory *h, uint64_t sig);
void        gen_history_push(GenHistory *h, uint64_t sig);

/* Generate a verified, deterministic PuzzleSpec for any recipe. Never fails. */
bool        gen_generate(const GenRecipe *recipe, GenHistory *hist, PuzzleSpec *out);

/* Convenience generator for Endless Quilt climb. */
bool        gen_endless_level(uint64_t base_seed, uint32_t floor_idx, uint8_t mutators,
                              GenHistory *hist, PuzzleSpec *out);

/* Deterministic UTC-day 5-level Daily Pattern using mu_daily_seed.h. */
void        gen_daily_pattern(int64_t unix_s, DailyPattern *out);

/* Challenge gauntlet generator (Blitz, No-Undo, One-Chip, Minimalist, Turing Tuesday). */
bool        gen_gauntlet_level(uint64_t seed, GauntletKind g, uint32_t idx, PuzzleSpec *out);
const char *gen_gauntlet_name(GauntletKind g);

/* Background pre-generator (publishes next-2 verified levels without blocking gameplay). */
typedef struct GenPrefetch GenPrefetch;
GenPrefetch *gen_prefetch_create(void);
void         gen_prefetch_destroy(GenPrefetch *pf);
void         gen_prefetch_request(GenPrefetch *pf, const GenRecipe *recipe);
bool         gen_prefetch_take(GenPrefetch *pf, uint64_t seed, PuzzleSpec *out);

#endif
