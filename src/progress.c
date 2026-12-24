#define MU_SAVE_IMPLEMENTATION
#define MU_SAVE_WANT_STDIO
#include "mu/mu_save.h"
#include "progress.h"
#include <string.h>

#define CHUNK_CORE   0x434F5245u /* "CORE" */
#define CHUNK_STARS  0x53544152u /* "STAR" */
#define CHUNK_OPTS   0x4F505453u /* "OPTS" */
#define CHUNK_RET    0x5245544Eu /* "RETN" */

static const char *const k_outfit_names[PROG_MAX_OUTFITS] = {
    "CLASSIC", "THIMBLE", "STRAWBERRY", "LOOM MAGE", "AVIATOR", "STARLIGHT",
};

static const char *const k_ach_names[PROG_MAX_ACHIEVEMENTS] = {
    "FIRST PATCH", "PAR MASTER", "10 STARS", "ENDLESS 5", "DAILY STITCH",
    "FIBONACCI!", "BUSY BEAVER", "LOGIC SPARK", "QUILT WEAVER", "ARCHITECT",
};

const char *progress_outfit_name(uint8_t outfit) {
    return outfit < PROG_MAX_OUTFITS ? k_outfit_names[outfit] : "CLASSIC";
}

const char *progress_achievement_name(uint8_t idx) {
    return idx < PROG_MAX_ACHIEVEMENTS ? k_ach_names[idx] : "?";
}

void progress_init_defaults(ProgressData *p) {
    memset(p, 0, sizeof(*p));
    p->unlocked_outfits = 1u; /* Classic always unlocked */
    mu_retention_init(&p->retention);
    p->opts.tick_speed = 1u;
    p->opts.show_trace_log = 1u;
    p->opts.sfx_volume = 0.85f;
    p->opts.music_volume = 0.45f;
}

uint16_t progress_total_stars(const ProgressData *p) {
    uint16_t sum = 0u;
    for (uint32_t i = 0u; i < PROG_MAX_CAMPAIGN; ++i) {
        sum = (uint16_t)(sum + p->level_stars[i]);
    }
    return sum;
}

uint8_t progress_chapter_cleared(const ProgressData *p, uint8_t chapter) {
    if (chapter >= PATCH_NUM_CHAPTERS) return 0u;
    uint32_t base = (uint32_t)chapter * PATCH_CH_LEVELS;
    uint8_t c = 0u;
    for (uint32_t i = 0u; i < PATCH_CH_LEVELS; ++i) {
        if (p->level_stars[base + i] > 0u) c++;
    }
    return c;
}

void progress_unlock_check(ProgressData *p) {
    uint16_t st = progress_total_stars(p);
    if (st >= 1u)  p->achievements |= (1u << 0);
    if (st >= 10u) { p->achievements |= (1u << 2); p->unlocked_outfits |= (1u << 1); }
    if (st >= 20u) p->unlocked_outfits |= (1u << 2);
    if (st >= 35u) p->unlocked_outfits |= (1u << 3);
    if (st >= 50u) p->unlocked_outfits |= (1u << 4);
    if (st >= 75u) p->unlocked_outfits |= (1u << 5);
    p->garden_blooms = (uint8_t)(st > 99u ? 99u : st);
}

void progress_record_win(ProgressData *p, uint8_t chapter, uint8_t level_idx, uint8_t stars, uint16_t turns) {
    if (chapter >= PATCH_NUM_CHAPTERS || level_idx >= PATCH_CH_LEVELS) return;
    uint32_t slot = (uint32_t)chapter * PATCH_CH_LEVELS + level_idx;
    if (stars > 3u) stars = 3u;
    if (stars > p->level_stars[slot]) p->level_stars[slot] = stars;
    if (chapter == 0u && level_idx < 18u) {
        p->cleared_core_mask |= (1u << level_idx);
        if (p->best_turns[level_idx] == 0u || turns < p->best_turns[level_idx]) {
            p->best_turns[level_idx] = turns;
        }
    }
    if (stars == 3u) p->achievements |= (1u << 1);
    progress_unlock_check(p);
}

void progress_daily_checkin(ProgressData *p, int64_t unix_s) {
    mu_retention_config cfg = mu_retention_default_config();
    cfg.reset_on_miss = 0u; /* Forgiving pause — no punishing loss streaks! */
    mu_retention_checkin(&p->retention, &cfg, unix_s);
}

bool progress_encode(const ProgressData *p, uint8_t *buf, uint32_t cap, uint32_t *out_bytes) {
    mu_save_writer w;
    if (mu_save_writer_begin(&w, buf, cap, PROG_SAVE_FORMAT_ID) != MU_SAVE_OK) return false;

    /* CHUNK_CORE v1 */
    if (mu_save_chunk_begin(&w, CHUNK_CORE, 1u) != MU_SAVE_OK) return false;
    mu_save_u32(&w, p->cleared_core_mask);
    mu_save_u16(&w, p->endless_best_floor);
    mu_save_u16(&w, p->endless_total_clears);
    mu_save_u32(&w, p->daily_last_day);
    mu_save_u8(&w, p->daily_last_stars);
    mu_save_u8(&w, p->pip_outfit);
    mu_save_u8(&w, p->unlocked_outfits);
    mu_save_u8(&w, p->garden_blooms);
    mu_save_u32(&w, p->achievements);
    mu_save_u64(&w, p->saved_sandbox_seed);
    for (int i = 0; i < 18; ++i) mu_save_u16(&w, p->best_turns[i]);
    if (mu_save_chunk_end(&w) != MU_SAVE_OK) return false;

    /* CHUNK_STARS v1 */
    if (mu_save_chunk_begin(&w, CHUNK_STARS, 1u) != MU_SAVE_OK) return false;
    mu_save_bytes(&w, p->level_stars, PROG_MAX_CAMPAIGN);
    if (mu_save_chunk_end(&w) != MU_SAVE_OK) return false;

    /* CHUNK_OPTS v1 */
    if (mu_save_chunk_begin(&w, CHUNK_OPTS, 1u) != MU_SAVE_OK) return false;
    mu_save_u8(&w, p->opts.colorblind_mode);
    mu_save_u8(&w, p->opts.reduced_motion);
    mu_save_u8(&w, p->opts.high_contrast);
    mu_save_u8(&w, p->opts.large_text);
    mu_save_u8(&w, p->opts.left_handed);
    mu_save_u8(&w, p->opts.tick_speed);
    mu_save_u8(&w, p->opts.show_trace_log);
    mu_save_u8(&w, p->opts.simple_mode);
    mu_save_f32(&w, p->opts.sfx_volume);
    mu_save_f32(&w, p->opts.music_volume);
    if (mu_save_chunk_end(&w) != MU_SAVE_OK) return false;

    /* CHUNK_RET v1 */
    if (mu_save_chunk_begin(&w, CHUNK_RET, 1u) != MU_SAVE_OK) return false;
    mu_save_u64(&w, (uint64_t)p->retention.last_visit_unix_s);
    mu_save_u32(&w, p->retention.last_day_index);
    mu_save_u32(&w, p->retention.streak);
    mu_save_u32(&w, p->retention.best_streak);
    mu_save_u8(&w, p->retention.cycle_day);
    mu_save_u8(&w, p->retention.freezes);
    if (mu_save_chunk_end(&w) != MU_SAVE_OK) return false;

    uint32_t total = mu_save_writer_commit(&w);
    if (total == 0u || !mu_save_writer_ok(&w)) return false;
    if (out_bytes) *out_bytes = total;
    return true;
}

bool progress_decode(ProgressData *p, const uint8_t *buf, uint32_t len_bytes) {
    mu_save_reader r;
    if (mu_save_open(&r, buf, len_bytes, PROG_SAVE_FORMAT_ID) != MU_SAVE_OK) return false;
    progress_init_defaults(p);

    mu_save_status st;
    while ((st = mu_save_next(&r)) == MU_SAVE_OK) {
        if (r.chunk_id == CHUNK_CORE && r.chunk_version <= 1u) {
            p->cleared_core_mask = mu_save_read_u32(&r);
            p->endless_best_floor = mu_save_read_u16(&r);
            p->endless_total_clears = mu_save_read_u16(&r);
            p->daily_last_day = mu_save_read_u32(&r);
            p->daily_last_stars = mu_save_read_u8(&r);
            p->pip_outfit = mu_save_read_u8(&r);
            p->unlocked_outfits = mu_save_read_u8(&r);
            p->garden_blooms = mu_save_read_u8(&r);
            p->achievements = mu_save_read_u32(&r);
            p->saved_sandbox_seed = mu_save_read_u64(&r);
            for (int i = 0; i < 18; ++i) p->best_turns[i] = mu_save_read_u16(&r);
        } else if (r.chunk_id == CHUNK_STARS && r.chunk_version <= 1u) {
            mu_save_read_bytes(&r, p->level_stars, PROG_MAX_CAMPAIGN);
        } else if (r.chunk_id == CHUNK_OPTS && r.chunk_version <= 1u) {
            p->opts.colorblind_mode = mu_save_read_u8(&r);
            p->opts.reduced_motion = mu_save_read_u8(&r);
            p->opts.high_contrast = mu_save_read_u8(&r);
            p->opts.large_text = mu_save_read_u8(&r);
            p->opts.left_handed = mu_save_read_u8(&r);
            p->opts.tick_speed = mu_save_read_u8(&r);
            p->opts.show_trace_log = mu_save_read_u8(&r);
            p->opts.simple_mode = mu_save_read_u8(&r);
            p->opts.sfx_volume = mu_save_read_f32(&r);
            p->opts.music_volume = mu_save_read_f32(&r);
        } else if (r.chunk_id == CHUNK_RET && r.chunk_version <= 1u) {
            p->retention.last_visit_unix_s = (int64_t)mu_save_read_u64(&r);
            p->retention.last_day_index = mu_save_read_u32(&r);
            p->retention.streak = mu_save_read_u32(&r);
            p->retention.best_streak = mu_save_read_u32(&r);
            p->retention.cycle_day = mu_save_read_u8(&r);
            p->retention.freezes = mu_save_read_u8(&r);
        } else {
            /* Unknown chunk skipped cleanly per mu_save forward-compat contract! */
            mu_save_skip_chunk(&r);
        }
    }
    if (p->pip_outfit >= PROG_MAX_OUTFITS) p->pip_outfit = 0u;
    if (p->unlocked_outfits == 0u) p->unlocked_outfits = 1u;
    return st == MU_SAVE_END;
}

bool progress_save_file(const ProgressData *p, const char *path) {
    if (!p || !path || !path[0]) return false;
    uint8_t buf[4096];
    uint32_t bytes = 0u;
    if (!progress_encode(p, buf, sizeof(buf), &bytes)) return false;
    return mu_save_write_file_atomic(path, buf, bytes) == MU_SAVE_OK;
}

bool progress_load_file(ProgressData *p, const char *path) {
    if (!p || !path || !path[0]) return false;
    uint8_t buf[4096];
    uint32_t got = 0u;
    if (mu_save_read_file(path, buf, sizeof(buf), &got) != MU_SAVE_OK) return false;
    return progress_decode(p, buf, got);
}
