#ifndef PATCH_SFX_H
#define PATCH_SFX_H

/* Adaptive cozy procedural audio & foley engine (plan.md §9.3).
 * Runtime-loads ALSA with zero link dependency; falls back silently in headless mode. */

#include <stdbool.h>
#include <stdint.h>

typedef enum SfxId {
    SFX_STEP     = 0,
    SFX_DOUBLE   = 1,
    SFX_BUMP     = 2,
    SFX_BOX      = 3,
    SFX_SWAP     = 4,
    SFX_LATCH    = 5,
    SFX_DEAD     = 6,
    SFX_WIN      = 7,
    SFX_UNDO     = 8,
    SFX_RESET    = 9,
    SFX_PORTAL   = 10,
    SFX_SPRING   = 11,
    SFX_KEY      = 12,
    SFX_BURN     = 13,
    SFX_TOGGLE   = 14,
    SFX_OVERFLOW = 15,
    SFX_BLOOM    = 16,
    SFX_HINT     = 17,
    SFX_OP_WORLD = 18,
    SFX_OP_FLOW  = 19,
    SFX_OP_ALU   = 20,
    SFX_OP_MEM   = 21,
    SFX_COUNT    = 22
} SfxId;

typedef struct SfxEngine SfxEngine;

SfxEngine *sfx_create(bool disabled);
void       sfx_destroy(SfxEngine *s);
void       sfx_play(SfxEngine *s, SfxId id);
void       sfx_play_mask(SfxEngine *s, uint32_t mask);
void       sfx_play_note(SfxEngine *s, uint8_t step_idx, uint8_t op_category);
void       sfx_set_muted(SfxEngine *s, bool muted);
bool       sfx_is_muted(const SfxEngine *s);
void       sfx_set_sfx_volume(SfxEngine *s, float vol);
void       sfx_set_music_volume(SfxEngine *s, float vol);
void       sfx_set_biome(SfxEngine *s, uint8_t chapter, uint8_t root_midi, uint32_t seed);
void       sfx_set_intensity(SfxEngine *s, float intensity_01);
bool       sfx_available(const SfxEngine *s);

#endif
