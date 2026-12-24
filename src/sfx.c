#include "sfx.h"
#include "mu/mu_pcg.h"

#include <dlfcn.h>
#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

typedef struct snd_pcm snd_pcm_t;
typedef long snd_pcm_sframes_t;
typedef unsigned long snd_pcm_uframes_t;

typedef int (*fn_pcm_open)(snd_pcm_t **, const char *, int, int);
typedef int (*fn_pcm_close)(snd_pcm_t *);
typedef int (*fn_pcm_set_params)(snd_pcm_t *, int, int, unsigned int, unsigned int, int, unsigned int);
typedef snd_pcm_sframes_t (*fn_pcm_writei)(snd_pcm_t *, const void *, snd_pcm_uframes_t);
typedef int (*fn_pcm_recover)(snd_pcm_t *, int, int);

#define SFX_RATE        44100
#define SFX_CHUNK       512
#define SFX_MAX_VOICES  12
#define SFX_MAX_FRAMES  (SFX_RATE * 3 / 4)

typedef struct Voice {
    uint8_t  sfx_id;
    uint32_t pos;
    float    gain;
    float    rate; /* playback pitch multiplier for tick-loop melodies */
} Voice;

struct SfxEngine {
    void             *dl;
    snd_pcm_t        *pcm;
    fn_pcm_close      pcm_close;
    fn_pcm_writei     pcm_writei;
    fn_pcm_recover    pcm_recover;

    pthread_t         thread;
    atomic_bool       running;
    atomic_bool       muted;
    pthread_mutex_t   lock;

    float             sfx_vol;
    float             music_vol;
    float             intensity;   /* 0..1 fades in arpeggio & percussion */
    uint8_t           root_midi;
    uint8_t           biome;
    uint32_t          seed;
    uint64_t          sample_pos;
    float             pad_phase[3];
    float             arp_phase;
    float             arp_env;
    float             arp_freq;
    uint32_t          last_beat;
    mu_pcg32          music_rng;

    Voice             voices[SFX_MAX_VOICES];
    uint32_t          next_voice;

    float            *clips[SFX_COUNT];
    uint32_t          clip_len[SFX_COUNT];
};

static float midi_to_hz(float midi) {
    return 440.0f * powf(2.0f, (midi - 69.0f) / 12.0f);
}

static float env_decay(float t, float atk, float dec) {
    float a = atk > 0.0001f ? fminf(1.0f, t / atk) : 1.0f;
    return a * expf(-t * dec);
}

static void add_tone(float *buf, uint32_t len, float start_s, float freq, float dur_dec, float amp, float harm2) {
    uint32_t start = (uint32_t)(start_s * (float)SFX_RATE);
    for (uint32_t i = start; i < len; ++i) {
        float t = (float)(i - start) / (float)SFX_RATE;
        float e = env_decay(t, 0.003f, dur_dec);
        if (e < 0.0008f) break;
        float w = 6.2831853f * freq * t;
        buf[i] += (sinf(w) + harm2 * sinf(w * 2.0f)) * e * amp;
    }
}

static void synth_clip(SfxEngine *s, SfxId id, float dur_s) {
    uint32_t n = (uint32_t)(dur_s * (float)SFX_RATE);
    if (n > SFX_MAX_FRAMES) n = SFX_MAX_FRAMES;
    float *buf = (float *)calloc(n, sizeof(float));
    if (!buf) return;

    switch (id) {
        case SFX_STEP:
            add_tone(buf, n, 0.0f, 340.0f, 38.0f, 0.22f, 0.22f);
            add_tone(buf, n, 0.0f, 680.0f, 60.0f, 0.08f, 0.0f);
            break;
        case SFX_DOUBLE:
            add_tone(buf, n, 0.00f, 410.0f, 38.0f, 0.20f, 0.20f);
            add_tone(buf, n, 0.065f, 548.0f, 34.0f, 0.22f, 0.20f);
            break;
        case SFX_BUMP:
            add_tone(buf, n, 0.0f, 128.0f, 30.0f, 0.26f, 0.14f);
            add_tone(buf, n, 0.0f, 86.0f,  26.0f, 0.18f, 0.0f);
            break;
        case SFX_BOX:
            add_tone(buf, n, 0.00f, 195.0f, 28.0f, 0.20f, 0.28f);
            add_tone(buf, n, 0.02f, 260.0f, 40.0f, 0.11f, 0.0f);
            break;
        case SFX_SWAP:
            add_tone(buf, n, 0.00f, 587.33f, 42.0f, 0.16f, 0.15f);
            add_tone(buf, n, 0.025f, 880.00f, 48.0f, 0.12f, 0.0f);
            break;
        case SFX_LATCH:
            add_tone(buf, n, 0.00f, 523.25f, 10.0f, 0.16f, 0.22f);
            add_tone(buf, n, 0.05f, 659.25f, 9.0f,  0.16f, 0.18f);
            add_tone(buf, n, 0.10f, 783.99f, 7.5f,  0.18f, 0.14f);
            break;
        case SFX_DEAD:
            for (uint32_t i = 0u; i < n; ++i) {
                float t = (float)i / (float)SFX_RATE;
                float f = 260.0f - t * 380.0f;
                if (f < 82.0f) f = 82.0f;
                float e = env_decay(t, 0.005f, 9.5f);
                buf[i] = (sinf(6.2831853f * f * t) + 0.25f * sinf(6.2831853f * f * 2.0f * t)) * e * 0.20f;
            }
            break;
        case SFX_WIN:
            add_tone(buf, n, 0.00f, 523.25f, 7.0f, 0.17f, 0.20f);
            add_tone(buf, n, 0.07f, 659.25f, 6.5f, 0.17f, 0.18f);
            add_tone(buf, n, 0.14f, 783.99f, 6.0f, 0.18f, 0.16f);
            add_tone(buf, n, 0.21f, 1046.5f, 4.2f, 0.21f, 0.12f);
            add_tone(buf, n, 0.28f, 1318.5f, 3.8f, 0.14f, 0.08f);
            break;
        case SFX_UNDO:
            add_tone(buf, n, 0.00f, 460.0f, 42.0f, 0.13f, 0.10f);
            add_tone(buf, n, 0.03f, 320.0f, 44.0f, 0.11f, 0.10f);
            break;
        case SFX_RESET:
            add_tone(buf, n, 0.00f, 300.0f, 26.0f, 0.13f, 0.10f);
            add_tone(buf, n, 0.04f, 420.0f, 28.0f, 0.11f, 0.10f);
            break;
        case SFX_PORTAL:
            for (uint32_t i = 0u; i < n; ++i) {
                float t = (float)i / (float)SFX_RATE;
                float f = 320.0f + sinf(t * 28.0f) * 90.0f + t * 520.0f;
                buf[i] = sinf(6.2831853f * f * t) * env_decay(t, 0.01f, 10.0f) * 0.18f;
            }
            break;
        case SFX_SPRING:
            for (uint32_t i = 0u; i < n; ++i) {
                float t = (float)i / (float)SFX_RATE;
                float f = 220.0f + t * 900.0f;
                buf[i] = sinf(6.2831853f * f * t) * env_decay(t, 0.004f, 15.0f) * 0.20f;
            }
            break;
        case SFX_KEY:
            add_tone(buf, n, 0.00f, 987.77f, 16.0f, 0.16f, 0.30f);
            add_tone(buf, n, 0.05f, 1318.5f, 14.0f, 0.15f, 0.22f);
            break;
        case SFX_BURN:
            for (uint32_t i = 0u; i < n; ++i) {
                float t = (float)i / (float)SFX_RATE;
                float nz = (float)((int)((i * 1103515245u + 12345u) >> 16) & 0x7FFF) / 16384.0f - 1.0f;
                buf[i] = nz * env_decay(t, 0.008f, 14.0f) * 0.16f;
            }
            break;
        case SFX_TOGGLE:
            add_tone(buf, n, 0.00f, 440.0f, 36.0f, 0.16f, 0.15f);
            add_tone(buf, n, 0.03f, 660.0f, 36.0f, 0.14f, 0.10f);
            break;
        case SFX_OVERFLOW:
            add_tone(buf, n, 0.00f, 220.0f, 18.0f, 0.15f, 0.35f);
            add_tone(buf, n, 0.06f, 207.65f, 16.0f, 0.14f, 0.30f);
            break;
        case SFX_BLOOM:
            add_tone(buf, n, 0.00f, 783.99f, 9.0f, 0.15f, 0.15f);
            add_tone(buf, n, 0.06f, 1046.5f, 7.0f, 0.14f, 0.12f);
            break;
        case SFX_HINT:
            add_tone(buf, n, 0.00f, 659.25f, 20.0f, 0.13f, 0.18f);
            add_tone(buf, n, 0.05f, 880.00f, 16.0f, 0.12f, 0.14f);
            break;
        case SFX_OP_WORLD:
            add_tone(buf, n, 0.0f, 392.00f, 32.0f, 0.13f, 0.22f); /* warm marimba */
            break;
        case SFX_OP_FLOW:
            add_tone(buf, n, 0.0f, 523.25f, 28.0f, 0.12f, 0.30f); /* bright kalimba */
            break;
        case SFX_OP_ALU:
            add_tone(buf, n, 0.0f, 659.25f, 34.0f, 0.11f, 0.15f); /* crisp bell */
            break;
        case SFX_OP_MEM:
            add_tone(buf, n, 0.0f, 293.66f, 26.0f, 0.13f, 0.18f); /* soft woodblock */
            break;
        default:
            break;
    }

    s->clips[id] = buf;
    s->clip_len[id] = n;
}

static void mix_adaptive_music(SfxEngine *s, float *mix, int count) {
    float mvol = s->music_vol;
    if (mvol <= 0.001f) return;

    /* Pentatonic cozy intervals (major pentatonic: 0, 2, 4, 7, 9, 12, 14, 16). */
    static const int8_t k_pent[8] = { 0, 2, 4, 7, 9, 12, 14, 16 };
    static const int8_t k_chords[4][3] = {
        { 0, 4, 7 }, { -3, 0, 4 }, { -5, -1, 2 }, { -7, -3, 0 },
    };
    const uint32_t beat_frames = (uint32_t)(SFX_RATE * 0.42f); /* ~142 eighth-note BPM cozy pulse */

    for (int i = 0; i < count; ++i) {
        uint64_t sp = s->sample_pos++;
        uint32_t beat = (uint32_t)(sp / beat_frames);
        uint32_t bar  = (beat / 8u) & 3u;
        float dt = 1.0f / (float)SFX_RATE;

        /* Layer 1: Warm plush felt pad */
        float pad = 0.0f;
        for (int v = 0; v < 3; ++v) {
            float hz = midi_to_hz((float)(s->root_midi - 12 + k_chords[bar][v]));
            s->pad_phase[v] += hz * dt;
            if (s->pad_phase[v] >= 1.0f) s->pad_phase[v] -= 1.0f;
            pad += sinf(s->pad_phase[v] * 6.2831853f) * 0.018f;
        }

        /* Trigger Layer 2 (kalimba pluck arpeggio) & Layer 3 (soft brush) on beat boundary */
        if (beat != s->last_beat) {
            s->last_beat = beat;
            uint32_t r = mu_pcg32_next_u32(&s->music_rng);
            if ((beat & 1u) == 0u || s->intensity > 0.35f) {
                int note = k_pent[r & 7u];
                s->arp_freq = midi_to_hz((float)(s->root_midi + note));
                s->arp_env = 0.040f + 0.032f * s->intensity;
            }
        }

        float arp = 0.0f;
        if (s->arp_env > 0.0005f) {
            s->arp_phase += s->arp_freq * dt;
            if (s->arp_phase >= 1.0f) s->arp_phase -= 1.0f;
            arp = (sinf(s->arp_phase * 6.2831853f) + 0.2f * sinf(s->arp_phase * 12.56637f)) * s->arp_env;
            s->arp_env *= 0.99972f;
        }

        /* Gentle brush pulse when intensity >= 0.6 (zero ticking stress — just cozy motion!) */
        float brush = 0.0f;
        if (s->intensity >= 0.60f) {
            uint32_t into = (uint32_t)(sp % beat_frames);
            if (into < 900u && (beat & 1u) == 1u) {
                float e = 1.0f - (float)into / 900.0f;
                float nz = (float)((int)((sp * 1103515245u) >> 16) & 0x7FFF) / 16384.0f - 1.0f;
                brush = nz * e * e * 0.012f * s->intensity;
            }
        }

        mix[i] += (pad + arp + brush) * mvol;
    }
}

static void *sfx_thread_main(void *arg) {
    SfxEngine *s = (SfxEngine *)arg;
    int16_t out[SFX_CHUNK];
    while (atomic_load(&s->running)) {
        float mix[SFX_CHUNK];
        memset(mix, 0, sizeof(mix));

        bool is_muted = atomic_load(&s->muted);
        pthread_mutex_lock(&s->lock);
        if (!is_muted) {
            mix_adaptive_music(s, mix, SFX_CHUNK);
            float svol = s->sfx_vol;
            for (int v = 0; v < SFX_MAX_VOICES; ++v) {
                Voice *vc = &s->voices[v];
                if (vc->gain <= 0.0f) continue;
                uint32_t len = s->clip_len[vc->sfx_id];
                const float *clip = s->clips[vc->sfx_id];
                if (!clip || vc->pos >= len) { vc->gain = 0.0f; continue; }
                for (int i = 0; i < SFX_CHUNK && vc->pos < len; ++i) {
                    mix[i] += clip[vc->pos] * vc->gain * svol;
                    vc->pos++;
                }
                if (vc->pos >= len) vc->gain = 0.0f;
            }
        }
        pthread_mutex_unlock(&s->lock);

        for (int i = 0; i < SFX_CHUNK; ++i) {
            float v = mix[i];
            if (v > 0.95f) v = 0.95f;
            if (v < -0.95f) v = -0.95f;
            out[i] = (int16_t)(v * 32767.0f);
        }

        snd_pcm_sframes_t written = s->pcm_writei(s->pcm, out, SFX_CHUNK);
        if (written < 0) s->pcm_recover(s->pcm, (int)written, 1);
    }
    return NULL;
}

SfxEngine *sfx_create(bool disabled) {
    SfxEngine *s = (SfxEngine *)calloc(1, sizeof(SfxEngine));
    if (!s) return NULL;
    pthread_mutex_init(&s->lock, NULL);
    atomic_init(&s->running, false);
    atomic_init(&s->muted, false);
    s->sfx_vol = 0.85f;
    s->music_vol = 0.40f;
    s->intensity = 0.35f;
    s->root_midi = 60u;
    mu_pcg32_init(&s->music_rng, 0xC0270001ULL, 1u);
    if (disabled) return s;

    void *dl = dlopen("libasound.so.2", RTLD_LAZY);
    if (!dl) return s;

    fn_pcm_open       p_open    = (fn_pcm_open)(uintptr_t)dlsym(dl, "snd_pcm_open");
    fn_pcm_close      p_close   = (fn_pcm_close)(uintptr_t)dlsym(dl, "snd_pcm_close");
    fn_pcm_set_params p_params  = (fn_pcm_set_params)(uintptr_t)dlsym(dl, "snd_pcm_set_params");
    fn_pcm_writei     p_writei  = (fn_pcm_writei)(uintptr_t)dlsym(dl, "snd_pcm_writei");
    fn_pcm_recover    p_recover = (fn_pcm_recover)(uintptr_t)dlsym(dl, "snd_pcm_recover");
    if (!p_open || !p_close || !p_params || !p_writei || !p_recover) {
        dlclose(dl);
        return s;
    }

    snd_pcm_t *pcm = NULL;
    if (p_open(&pcm, "default", 0, 0) < 0 || !pcm) {
        dlclose(dl);
        return s;
    }
    if (p_params(pcm, 2, 3, 1u, SFX_RATE, 1, 40000u) < 0) {
        p_close(pcm);
        dlclose(dl);
        return s;
    }

    s->dl = dl;
    s->pcm = pcm;
    s->pcm_close = p_close;
    s->pcm_writei = p_writei;
    s->pcm_recover = p_recover;

    synth_clip(s, SFX_STEP,     0.14f);
    synth_clip(s, SFX_DOUBLE,   0.22f);
    synth_clip(s, SFX_BUMP,     0.15f);
    synth_clip(s, SFX_BOX,      0.16f);
    synth_clip(s, SFX_SWAP,     0.14f);
    synth_clip(s, SFX_LATCH,    0.42f);
    synth_clip(s, SFX_DEAD,     0.32f);
    synth_clip(s, SFX_WIN,      0.68f);
    synth_clip(s, SFX_UNDO,     0.14f);
    synth_clip(s, SFX_RESET,    0.18f);
    synth_clip(s, SFX_PORTAL,   0.28f);
    synth_clip(s, SFX_SPRING,   0.22f);
    synth_clip(s, SFX_KEY,      0.26f);
    synth_clip(s, SFX_BURN,     0.22f);
    synth_clip(s, SFX_TOGGLE,   0.18f);
    synth_clip(s, SFX_OVERFLOW, 0.28f);
    synth_clip(s, SFX_BLOOM,    0.34f);
    synth_clip(s, SFX_HINT,     0.24f);
    synth_clip(s, SFX_OP_WORLD, 0.14f);
    synth_clip(s, SFX_OP_FLOW,  0.14f);
    synth_clip(s, SFX_OP_ALU,   0.14f);
    synth_clip(s, SFX_OP_MEM,   0.14f);

    atomic_store(&s->running, true);
    if (pthread_create(&s->thread, NULL, sfx_thread_main, s) != 0) {
        atomic_store(&s->running, false);
        p_close(pcm);
        s->pcm = NULL;
        dlclose(dl);
        s->dl = NULL;
    }
    return s;
}

void sfx_destroy(SfxEngine *s) {
    if (!s) return;
    if (atomic_load(&s->running)) {
        atomic_store(&s->running, false);
        pthread_join(s->thread, NULL);
    }
    if (s->pcm && s->pcm_close) s->pcm_close(s->pcm);
    if (s->dl) dlclose(s->dl);
    for (int i = 0; i < SFX_COUNT; ++i) free(s->clips[i]);
    pthread_mutex_destroy(&s->lock);
    free(s);
}

void sfx_play(SfxEngine *s, SfxId id) {
    if (!s || !s->pcm || (uint32_t)id >= SFX_COUNT) return;
    pthread_mutex_lock(&s->lock);
    Voice *vc = &s->voices[s->next_voice % SFX_MAX_VOICES];
    s->next_voice++;
    vc->sfx_id = (uint8_t)id;
    vc->pos = 0u;
    vc->gain = 0.85f;
    vc->rate = 1.0f;
    pthread_mutex_unlock(&s->lock);
}

void sfx_play_mask(SfxEngine *s, uint32_t mask) {
    if (!s || !mask) return;
    for (uint32_t i = 0u; i < SFX_COUNT; ++i) {
        if (mask & (1u << i)) sfx_play(s, (SfxId)i);
    }
}

void sfx_play_note(SfxEngine *s, uint8_t step_idx, uint8_t op_category) {
    if (!s || !s->pcm) return;
    (void)step_idx;
    SfxId id = (op_category == 0u) ? SFX_OP_WORLD
             : (op_category == 1u) ? SFX_OP_FLOW
             : (op_category == 2u) ? SFX_OP_ALU : SFX_OP_MEM;
    sfx_play(s, id);
}

void sfx_set_muted(SfxEngine *s, bool muted) {
    if (s) atomic_store(&s->muted, muted);
}

bool sfx_is_muted(const SfxEngine *s) {
    return s ? atomic_load(&s->muted) : true;
}

void sfx_set_sfx_volume(SfxEngine *s, float vol) {
    if (!s) return;
    if (vol < 0.0f) vol = 0.0f;
    if (vol > 1.0f) vol = 1.0f;
    pthread_mutex_lock(&s->lock);
    s->sfx_vol = vol;
    pthread_mutex_unlock(&s->lock);
}

void sfx_set_music_volume(SfxEngine *s, float vol) {
    if (!s) return;
    if (vol < 0.0f) vol = 0.0f;
    if (vol > 1.0f) vol = 1.0f;
    pthread_mutex_lock(&s->lock);
    s->music_vol = vol;
    pthread_mutex_unlock(&s->lock);
}

void sfx_set_biome(SfxEngine *s, uint8_t chapter, uint8_t root_midi, uint32_t seed) {
    if (!s) return;
    pthread_mutex_lock(&s->lock);
    s->biome = chapter;
    s->root_midi = root_midi ? root_midi : 60u;
    s->seed = seed;
    mu_pcg32_init(&s->music_rng, (uint64_t)seed ^ ((uint64_t)chapter << 32), 7u);
    pthread_mutex_unlock(&s->lock);
}

void sfx_set_intensity(SfxEngine *s, float intensity_01) {
    if (!s) return;
    if (intensity_01 < 0.0f) intensity_01 = 0.0f;
    if (intensity_01 > 1.0f) intensity_01 = 1.0f;
    pthread_mutex_lock(&s->lock);
    s->intensity = intensity_01;
    pthread_mutex_unlock(&s->lock);
}

bool sfx_available(const SfxEngine *s) {
    return s && s->pcm != NULL;
}
