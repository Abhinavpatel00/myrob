#ifndef PATCH_CHAPTERS_H
#define PATCH_CHAPTERS_H

/* 10 Handmade Plush Cosmos biomes & chapter progression (plan.md §8.1, §9.1). */

#include <stdbool.h>
#include <stdint.h>

#define PATCH_NUM_CHAPTERS 10u
#define PATCH_CH_LEVELS    24u

typedef struct BiomePalette {
    uint32_t bg_top;
    uint32_t bg_bot;
    uint32_t hill_far;
    uint32_t hill_near;
    uint32_t sun_moon;
    uint32_t accent;
    uint32_t panel_bg;
    uint32_t panel_border;
    uint32_t ink;
    uint32_t mote;
    uint8_t  mote_kind; /* 0=lint, 1=petals, 2=lanterns, 3=sparkles, 4=snow, 5=pins, 6=sparks, 7=dust, 8=gears, 9=stars */
} BiomePalette;

typedef struct ChapterDef {
    uint8_t      id;
    const char  *name;
    const char  *theme;
    const char  *comic_line; /* wordless/short intro panel line */
    const char  *boss_name;
    uint8_t      scale_root_midi; /* adaptive music root per biome */
    BiomePalette pal;
} ChapterDef;

const ChapterDef *chapter_def(uint8_t chapter);
const BiomePalette *chapter_palette(uint8_t chapter);
uint8_t           chapter_unlock_stars(uint8_t chapter);

/* Colorblind-safe OkLab-inspired high-contrast accent helper via mu_color. */
uint32_t          chapter_accent_cb(uint32_t hex, bool colorblind);

#endif
