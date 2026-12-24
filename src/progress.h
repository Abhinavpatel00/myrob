#ifndef PATCH_PROGRESS_H
#define PATCH_PROGRESS_H

/* Versioned save/load backed by mu_save.h (CRC32C per chunk + atomic write +
 * migration chain) and daily streak tracking via mu_retention.h (plan.md §8.2, §10.2). */

#include "chapters.h"
#include "mu/mu_retention.h"
#include <stdbool.h>
#include <stdint.h>

#define PROG_SAVE_FORMAT_ID  0x50415443u /* "PATC" */
#define PROG_MAX_CAMPAIGN    240u        /* 10 chapters * 24 levels */
#define PROG_MAX_OUTFITS     6u
#define PROG_MAX_ACHIEVEMENTS 10u

typedef struct AccessibilityOpts {
    uint8_t  colorblind_mode;
    uint8_t  reduced_motion;
    uint8_t  high_contrast;
    uint8_t  large_text;
    uint8_t  left_handed;
    uint8_t  tick_speed;     /* 0=step, 1=1x, 2=4x, 3=instant */
    uint8_t  show_trace_log;
    uint8_t  simple_mode;
    float    sfx_volume;     /* 0..1 */
    float    music_volume;   /* 0..1 */
} AccessibilityOpts;

typedef struct ProgressData {
    uint32_t cleared_core_mask; /* bits 0..17 handcrafted */
    uint8_t  level_stars[PROG_MAX_CAMPAIGN]; /* 0..3 stars per level */
    uint16_t best_turns[18];
    uint16_t endless_best_floor;
    uint16_t endless_total_clears;
    uint32_t daily_last_day;
    uint8_t  daily_last_stars;
    uint8_t  pip_outfit;        /* 0..5 (none, thimble, berry, wizard, aviator, star) */
    uint8_t  unlocked_outfits;  /* bitmask */
    uint8_t  garden_blooms;     /* Logic Garden flowers earned */
    uint32_t achievements;      /* bitmask */
    uint64_t saved_sandbox_seed;
    mu_retention_state retention;
    AccessibilityOpts  opts;
} ProgressData;

void     progress_init_defaults(ProgressData *p);
uint16_t progress_total_stars(const ProgressData *p);
uint8_t  progress_chapter_cleared(const ProgressData *p, uint8_t chapter);
void     progress_record_win(ProgressData *p, uint8_t chapter, uint8_t level_idx, uint8_t stars, uint16_t turns);
void     progress_unlock_check(ProgressData *p);
void     progress_daily_checkin(ProgressData *p, int64_t unix_s);
const char *progress_outfit_name(uint8_t outfit);
const char *progress_achievement_name(uint8_t idx);

/* Buffer-based mu_save encode/decode (testable with zero filesystem I/O). */
bool     progress_encode(const ProgressData *p, uint8_t *buf, uint32_t cap, uint32_t *out_bytes);
bool     progress_decode(ProgressData *p, const uint8_t *buf, uint32_t len_bytes);

/* Atomic file save/load using mu_save_write_file_atomic. */
bool     progress_save_file(const ProgressData *p, const char *path);
bool     progress_load_file(ProgressData *p, const char *path);

#endif
