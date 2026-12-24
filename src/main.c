#include "mu/mu_macros.h"
#include "mu/mu_input.h"
#include "mu/mu_time.h"
#include "mu/mu_easing.h"

#include "platform.h"
#include "fg.h"
#include "text.h"
#include "sfx.h"
#include "app.h"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "external/glfw/deps/stb_image_write.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#define MAX_INSTANCES 8192u

typedef struct Inst {
    float    rect[4];
    float    color[4];
    float    color2[4];
    float    params[4];
    uint32_t glyph[4];
} Inst;

PUSH(PatchPush,
    uint64_t instances;
    float    screen_w;
    float    screen_h;
    float    time;
    uint32_t count;
);

static const float SHAPE_RECT    = 0.0f;
static const float SHAPE_CIRCLE  = 1.0f;
static const float SHAPE_DIAMOND = 2.0f;
static const float SHAPE_CHEVRON = 3.0f;
static const float SHAPE_RING    = 5.0f;
static const float SHAPE_DASH_H  = 6.0f;
static const float SHAPE_SHADOW  = 7.0f;
static const float SHAPE_SPIKE   = 8.0f;

typedef struct DrawList {
    Inst    *dst;
    uint32_t count;
    uint32_t cap;
} DrawList;

typedef struct Col {
    float r, g, b, a;
} Col;

static TextRenderer *g_bold = NULL;
static TextRenderer *g_body = NULL;
static SfxEngine    *g_sfx  = NULL;

static void progress_path(char *out, size_t cap) {
    const char *xdg = getenv("XDG_DATA_HOME");
    const char *home = getenv("HOME");
    if (xdg && xdg[0]) {
        snprintf(out, cap, "%s/patch", xdg);
        mkdir(out, 0755);
        snprintf(out, cap, "%s/patch/progress.msv", xdg);
    } else if (home && home[0]) {
        snprintf(out, cap, "%s/.local/share/patch", home);
        mkdir(out, 0755);
        snprintf(out, cap, "%s/.local/share/patch/progress.msv", home);
    } else {
        out[0] = '\0';
    }
}

static Col rgba(uint32_t hex, float a) {
    return (Col){
        ((hex >> 16) & 0xFFu) / 255.0f,
        ((hex >>  8) & 0xFFu) / 255.0f,
        ( hex        & 0xFFu) / 255.0f,
        a,
    };
}

static uint32_t col_rgb(Col c) {
    uint32_t r = (uint32_t)(c.r * 255.0f + 0.5f);
    uint32_t g = (uint32_t)(c.g * 255.0f + 0.5f);
    uint32_t b = (uint32_t)(c.b * 255.0f + 0.5f);
    if (r > 255u) r = 255u;
    if (g > 255u) g = 255u;
    if (b > 255u) b = 255u;
    return (r << 16) | (g << 8) | b;
}

static Col mix_col(Col a, Col b, float t) {
    return (Col){
        a.r + (b.r - a.r) * t,
        a.g + (b.g - a.g) * t,
        a.b + (b.b - a.b) * t,
        a.a + (b.a - a.a) * t,
    };
}

static void emit_inst(DrawList *dl, float cx, float cy, float hw, float hh,
                      Col c, Col c2, float p0, float p1, float p2, float kind) {
    if (dl->count >= dl->cap) return;
    Inst *it = &dl->dst[dl->count++];
    it->rect[0] = cx; it->rect[1] = cy; it->rect[2] = hw; it->rect[3] = hh;
    it->color[0] = c.r; it->color[1] = c.g; it->color[2] = c.b; it->color[3] = c.a;
    it->color2[0] = c2.r; it->color2[1] = c2.g; it->color2[2] = c2.b; it->color2[3] = c2.a;
    it->params[0] = p0; it->params[1] = p1; it->params[2] = p2; it->params[3] = kind;
    it->glyph[0] = 0u; it->glyph[1] = 0u; it->glyph[2] = 0u; it->glyph[3] = 0u;
}

static void emit_rect(DrawList *dl, float x, float y, float w, float h, float r, Col fill) {
    emit_inst(dl, x + w * 0.5f, y + h * 0.5f, w * 0.5f, h * 0.5f, fill, fill, r, 0.0f, 1.5f, SHAPE_RECT);
}

static void emit_rect_b(DrawList *dl, float x, float y, float w, float h, float r, float bw, Col fill, Col border) {
    emit_inst(dl, x + w * 0.5f, y + h * 0.5f, w * 0.5f, h * 0.5f, fill, border, r, bw, 1.5f, SHAPE_RECT);
}

static void emit_shadow(DrawList *dl, float x, float y, float w, float h, float r, float blur, float alpha) {
    emit_inst(dl, x + w * 0.5f, y + h * 0.5f, w * 0.5f, h * 0.5f,
              rgba(0x1E1A16u, alpha), rgba(0x1E1A16u, 0.0f), r, 0.0f, blur, SHAPE_SHADOW);
}

static void emit_circle(DrawList *dl, float cx, float cy, float rx, float ry, Col c) {
    emit_inst(dl, cx, cy, rx, ry, c, c, 0.0f, 0.0f, 0.8f, SHAPE_CIRCLE);
}

static void emit_glow(DrawList *dl, float cx, float cy, float r, Col c) {
    emit_inst(dl, cx, cy, r, r, c, c, 0.0f, 0.0f, r * 0.65f, SHAPE_CIRCLE);
}

static void emit_ring(DrawList *dl, float cx, float cy, float r, float thick, Col c) {
    emit_inst(dl, cx, cy, r, r, c, c, 0.0f, thick, 1.2f, SHAPE_RING);
}

static void emit_diamond(DrawList *dl, float cx, float cy, float hw, float hh, float bw, Col c, Col c2) {
    emit_inst(dl, cx, cy, hw, hh, c, c2, 0.0f, bw, 1.2f, SHAPE_DIAMOND);
}

static void emit_spike(DrawList *dl, float cx, float cy, float r, Col c, Col c2) {
    emit_inst(dl, cx, cy, r, r, c, c2, 0.0f, 0.0f, 1.2f, SHAPE_SPIKE);
}

static void emit_chevron(DrawList *dl, float cx, float cy, float r, float ang, Col c) {
    emit_inst(dl, cx, cy, r, r, c, c, ang, 0.0f, 1.2f, SHAPE_CHEVRON);
}

static void emit_dash_h(DrawList *dl, float x, float y, float w, float h, float period, float phase, Col c) {
    emit_inst(dl, x + w * 0.5f, y + h * 0.5f, w * 0.5f, h * 0.5f, c, c, period, phase, 1.2f, SHAPE_DASH_H);
}

static Col op_accent(const AppState *app, uint8_t op) {
    uint32_t hex = chapter_accent_cb(rule_op_color(op), app->progress.opts.colorblind_mode != 0u);
    return rgba(hex, 1.0f);
}

static void emit_op_icon(DrawList *dl, uint8_t op, float cx, float cy, float s, Col c) {
    switch ((OpKind)op) {
        case OP_MOVE:
            emit_rect(dl, cx - s * 0.52f, cy - s * 0.14f, s * 0.80f, s * 0.28f, s * 0.1f, c);
            emit_chevron(dl, cx + s * 0.16f, cy, s * 0.58f, 0.0f, c);
            break;
        case OP_SPIKE:
            emit_spike(dl, cx, cy, s * 0.66f, c, rgba(0xFFE4E6u, 0.7f));
            break;
        case OP_GOAL:
            emit_diamond(dl, cx, cy, s * 0.60f, s * 0.60f, 0.0f, c, c);
            emit_diamond(dl, cx, cy, s * 0.25f, s * 0.25f, 0.0f, rgba(0xFFFDF8u, 0.92f), c);
            break;
        case OP_DOOR:
            emit_rect(dl, cx - s * 0.50f, cy - s * 0.52f, s * 1.0f, s * 1.04f, s * 0.15f, c);
            emit_rect(dl, cx - s * 0.34f, cy - s * 0.36f, s * 0.68f, s * 0.72f, s * 0.08f, rgba(0xFFFDF8u, 1.0f));
            emit_rect(dl, cx - s * 0.16f, cy - s * 0.34f, s * 0.11f, s * 0.68f, 1.0f, c);
            emit_rect(dl, cx + s * 0.06f, cy - s * 0.34f, s * 0.11f, s * 0.68f, 1.0f, c);
            break;
        case OP_BELT:
            emit_chevron(dl, cx - s * 0.22f, cy, s * 0.46f, 0.0f, c);
            emit_chevron(dl, cx + s * 0.22f, cy, s * 0.46f, 0.0f, c);
            break;
        case OP_SKIP:
            emit_rect(dl, cx - s * 0.42f, cy - s * 0.46f, s * 0.27f, s * 0.92f, 2.0f, c);
            emit_rect(dl, cx + s * 0.15f, cy - s * 0.46f, s * 0.27f, s * 0.92f, 2.0f, c);
            break;
        case OP_CACHE:
            emit_ring(dl, cx, cy - s * 0.18f, s * 0.34f, 2.4f, c);
            emit_rect(dl, cx - s * 0.43f, cy - s * 0.08f, s * 0.86f, s * 0.58f, 2.5f, c);
            emit_circle(dl, cx, cy + s * 0.20f, s * 0.09f, s * 0.09f, rgba(0xFFFDF8u, 0.95f));
            break;
        case OP_TWICE:
            text_draw_center(g_bold, cx, cy, s * 0.72f, col_rgb(c), c.a, "2X");
            break;
        case OP_TELEPORT:
            emit_ring(dl, cx, cy, s * 0.52f, 2.6f, c);
            emit_circle(dl, cx, cy, s * 0.18f, s * 0.18f, c);
            break;
        case OP_JMP: case OP_JZ: case OP_JNZ: case OP_CALL:
            emit_circle(dl, cx - s * 0.30f, cy, s * 0.16f, s * 0.16f, c);
            emit_dash_h(dl, cx - s * 0.22f, cy - 1.5f, s * 0.55f, 3.0f, 6.0f, 0.0f, c);
            emit_chevron(dl, cx + s * 0.32f, cy, s * 0.34f, 0.0f, c);
            break;
        case OP_HALT:
            emit_rect(dl, cx - s * 0.40f, cy - s * 0.40f, s * 0.80f, s * 0.80f, 3.0f, c);
            break;
        default: {
            const OpDef *d = rule_op_def(op);
            if (d->category == OPCAT_ALU) {
                emit_diamond(dl, cx, cy, s * 0.52f, s * 0.52f, 2.0f, rgba(0xFFFDF8u, 0.2f), c);
                text_draw_center(g_bold, cx, cy, s * 0.56f, col_rgb(c), c.a, "R");
            } else if (d->category == OPCAT_MEM_IO) {
                emit_rect_b(dl, cx - s * 0.52f, cy - s * 0.34f, s * 1.04f, s * 0.68f, 3.0f, 2.0f, rgba(0xFFFDF8u, 0.15f), c);
                emit_circle(dl, cx, cy, s * 0.14f, s * 0.14f, c);
            } else {
                emit_circle(dl, cx, cy, s * 0.44f, s * 0.44f, c);
                emit_circle(dl, cx, cy, s * 0.18f, s * 0.18f, rgba(0xFFFDF8u, 0.88f));
            }
            break;
        }
    }
}

static bool hit_rect(float mx, float my, Rect r) {
    return mx >= r.x && mx <= r.x + r.w && my >= r.y && my <= r.y + r.h;
}

/* ========================================================================== */
/* Biome Diorama Background (felt hills, button sun/moon, stitched motes)     */
/* ========================================================================== */
static void draw_biome_backdrop(DrawList *dl, const AppState *app, float w, float h) {
    const BiomePalette *pal = chapter_palette(app->chapter);
    float t = app->elapsed_s;

    /* Base sky wash (velvety smooth layered wash — no hard horizontal seam!) */
    emit_rect(dl, 0.0f, 0.0f, w, h, 0.0f, rgba(pal->bg_top, app->chapter == 0u ? 0.42f : 0.90f));
    emit_circle(dl, w * 0.5f, h * 1.15f, w * 0.95f, h * 0.78f, rgba(pal->bg_bot, app->chapter == 0u ? 0.34f : 0.78f));

    /* Button sun / moon with 2 tiny stitch holes */
    float sun_a = (app->mode == MODE_PLAY || app->mode == MODE_SANDBOX || app->mode == MODE_EDITOR) ? 0.90f : 0.48f;
    float sx = w * 0.085f;
    float sy = h * 0.17f + sinf(t * 0.8f) * 3.0f;
    emit_glow(dl, sx, sy, 62.0f, rgba(pal->sun_moon, 0.18f * sun_a));
    emit_circle(dl, sx, sy, 26.0f, 26.0f, rgba(pal->sun_moon, sun_a));
    emit_ring(dl, sx, sy, 20.0f, 1.8f, rgba(pal->ink, 0.18f * sun_a));
    emit_circle(dl, sx - 5.5f, sy, 2.3f, 2.3f, rgba(pal->ink, 0.26f * sun_a));
    emit_circle(dl, sx + 5.5f, sy, 2.3f, 2.3f, rgba(pal->ink, 0.26f * sun_a));

    /* Layered plush felt hills */
    emit_circle(dl, w * 0.22f, h * 1.02f, w * 0.36f, h * 0.28f, rgba(pal->hill_far, 0.80f));
    emit_circle(dl, w * 0.68f, h * 1.05f, w * 0.42f, h * 0.30f, rgba(pal->hill_far, 0.78f));
    emit_circle(dl, w * 0.46f, h * 1.08f, w * 0.38f, h * 0.24f, rgba(pal->hill_near, 0.85f));
    emit_dash_h(dl, 0.0f, h - 46.0f, w, 2.0f, 18.0f, 0.0f, rgba(pal->ink, 0.14f));

    /* Drifting ambient motes (lint, petals, lanterns, snow, stars) */
    for (uint32_t i = 0u; i < PATCH_MAX_MOTES; ++i) {
        const AmbientMote *m = &app->motes[i];
        float mx = m->x * w;
        float my = m->y * h;
        float a = 0.28f + 0.22f * sinf(t * 2.1f + m->phase);
        if (pal->mote_kind == 9u || pal->mote_kind == 3u) {
            emit_diamond(dl, mx, my, m->size, m->size, 0.0f, rgba(pal->mote, a), rgba(pal->mote, a));
        } else {
            emit_circle(dl, mx, my, m->size, m->size, rgba(pal->mote, a));
        }
    }
}

/* ========================================================================== */
/* Pip the Patchwork Mascot (yarn tuft, mismatched button eyes, outfits)      */
/* ========================================================================== */
static void draw_pip(DrawList *dl, const AppState *app, float px, float py, float ts, bool twice_move) {
    float t = app->elapsed_s;
    float hop = sinf(app->hop_t * 3.1415926f);
    float bump = sinf(app->bump_t * 3.1415926f) * 9.0f;
    float bob = app->progress.opts.reduced_motion ? 0.0f : sinf(t * 4.2f) * 1.8f;
    float fx = px + app->bump_dx * bump;
    float fy = py + app->bump_dy * bump;
    float jump_y = hop * ts * 0.20f + (app->status == STATUS_WON ? fabsf(sinf(t * 7.2f)) * 12.0f : 0.0f);
    float sx = 1.0f + hop * 0.11f;
    float sy = 1.0f - hop * 0.09f;
    if (app->status == STATUS_DEAD) { sx = 1.28f; sy = 0.62f; }

    float pw = ts * 0.64f * sx;
    float ph = ts * 0.64f * sy;
    float alpha = app->board.phase_ghost ? 0.58f : 1.0f;

    /* Ground contact shadow */
    emit_circle(dl, fx, fy + ts * 0.22f, pw * (0.48f - hop * 0.08f), pw * 0.17f, rgba(0x1D2129u, 0.30f));

    float draw_y = fy - jump_y + bob - ts * 0.04f;
    Col body_top = (app->status == STATUS_DEAD) ? rgba(0x8C3A41u, alpha)
                 : (app->status == STATUS_WON)  ? rgba(0x2FB87Au, alpha)
                 : rgba(0xEE6450u, alpha);
    Col body_side = (app->status == STATUS_DEAD) ? rgba(0x5E2228u, alpha)
                  : (app->status == STATUS_WON)  ? rgba(0x1D8556u, alpha)
                  : rgba(0xBD3D2Cu, alpha);

    /* Tiny wiggling needle tail */
    float wag = sinf(t * 8.0f + app->idle_s) * 2.5f;
    emit_rect(dl, fx - app->face_x * pw * 0.52f - 4.0f, draw_y + wag - 2.0f, 8.0f, 4.0f, 2.0f, rgba(0xCBD5E1u, alpha));

    /* Plush body + side stitch patch */
    emit_rect(dl, fx - pw * 0.5f, draw_y - ph * 0.5f + 6.0f, pw, ph, pw * 0.36f, body_side);
    emit_rect_b(dl, fx - pw * 0.5f, draw_y - ph * 0.5f, pw, ph, pw * 0.36f, 2.0f, body_top, rgba(0xFFE3DCu, 0.72f * alpha));
    emit_rect(dl, fx - pw * 0.36f, draw_y + ph * 0.08f, pw * 0.22f, ph * 0.22f, 3.0f, rgba(0xF6C667u, 0.85f * alpha));

    /* Yarn tuft on head */
    emit_circle(dl, fx - 3.0f, draw_y - ph * 0.52f, 4.0f, 4.0f, rgba(0xFFF3C4u, alpha));
    emit_circle(dl, fx + 3.0f, draw_y - ph * 0.50f, 3.2f, 3.2f, rgba(0xF6C667u, alpha));

    /* Unlockable Outfits! */
    uint8_t outfit = app->progress.pip_outfit;
    if (outfit == 1u) { /* Thimble Helmet */
        emit_rect_b(dl, fx - pw * 0.36f, draw_y - ph * 0.74f, pw * 0.72f, ph * 0.30f, 6.0f, 1.5f, rgba(0xCBD5E1u, 1.0f), rgba(0x64748Bu, 1.0f));
    } else if (outfit == 2u) { /* Strawberry Beret */
        emit_circle(dl, fx, draw_y - ph * 0.56f, pw * 0.38f, ph * 0.18f, rgba(0xE11D48u, 1.0f));
        emit_circle(dl, fx, draw_y - ph * 0.68f, 3.0f, 3.0f, rgba(0x22C55Eu, 1.0f));
    } else if (outfit == 3u) { /* Loom Mage Hat */
        emit_spike(dl, fx, draw_y - ph * 0.68f, pw * 0.34f, rgba(0x4F46E5u, 1.0f), rgba(0xFDE047u, 1.0f));
    } else if (outfit == 4u) { /* Aviator Goggles */
        emit_ring(dl, fx - pw * 0.16f, draw_y - ph * 0.44f, 6.0f, 2.0f, rgba(0xD97706u, 1.0f));
        emit_ring(dl, fx + pw * 0.16f, draw_y - ph * 0.44f, 6.0f, 2.0f, rgba(0xD97706u, 1.0f));
    } else if (outfit == 5u) { /* Starlight Crown */
        emit_diamond(dl, fx, draw_y - ph * 0.68f, 7.0f, 7.0f, 0.0f, rgba(0xFDE047u, 1.0f), rgba(0xFFFBEBu, 1.0f));
    }

    /* Mismatched button eyes tracking cursor/facing */
    float look_x = app->face_x * pw * 0.10f;
    float look_y = app->face_y * ph * 0.06f;
    float ex = fx + look_x;
    float ey = draw_y + look_y;
    emit_rect(dl, ex - pw * 0.30f, ey - ph * 0.15f, pw * 0.60f, ph * 0.30f, ph * 0.12f, rgba(0x252A34u, 0.90f));
    if (app->status == STATUS_DEAD) {
        text_draw_center(g_bold, ex - pw * 0.13f, ey, 9.5f, 0xFF9AA2u, 1.0f, "X");
        text_draw_center(g_bold, ex + pw * 0.13f, ey, 9.5f, 0xFF9AA2u, 1.0f, "X");
    } else {
        float blink = (fmodf(t, 3.7f) < 0.10f) ? 0.30f : 1.0f;
        /* Left button slightly bigger than right for signature cute asymmetry! */
        emit_circle(dl, ex - pw * 0.14f, ey, pw * 0.085f, ph * 0.085f * blink, rgba(0xFFFDF8u, 1.0f));
        emit_circle(dl, ex - pw * 0.14f, ey, pw * 0.032f, ph * 0.032f * blink, rgba(0x1E293Bu, 1.0f));
        emit_circle(dl, ex + pw * 0.14f, ey, pw * 0.065f, ph * 0.065f * blink, rgba(0xFEF08Au, 1.0f));
        emit_circle(dl, ex + pw * 0.14f, ey, pw * 0.025f, ph * 0.025f * blink, rgba(0x1E293Bu, 1.0f));
    }

    if (twice_move && app->status == STATUS_PLAYING) {
        float bx_p = fx + pw * 0.36f;
        float by_p = draw_y - ph * 0.44f + sinf(t * 6.0f) * 1.5f;
        emit_rect_b(dl, bx_p - 12.0f, by_p - 8.5f, 24.0f, 17.0f, 5.0f, 1.5f,
                    rgba(0x2A9D8Fu, 1.0f), rgba(0xFFFDF8u, 0.9f));
        text_draw_center(g_bold, bx_p, by_p, 9.5f, 0xFFFDF8u, 1.0f, "2X");
    }
}

/* ========================================================================== */
/* Shared Header Bar (logo, mode tabs, stars, SFX pill, progress hairline)    */
/* ========================================================================== */
static void draw_header(DrawList *dl, const AppState *app, const Layout *lay, float w) {
    const BiomePalette *pal = chapter_palette(app->chapter);
    uint32_t ink = pal->ink;
    emit_rect(dl, 0.0f, 0.0f, w, 66.0f, 0.0f, rgba(pal->panel_bg, 0.88f));
    emit_rect(dl, 24.0f, 19.0f, 9.0f, 28.0f, 4.0f, rgba(pal->accent, 1.0f));
    text_draw(g_bold, 41.0f, 16.0f, 26.0f, ink, 1.0f, "PATCH");

    /* Mode tabs */
    for (uint8_t i = 0u; i < MODE_COUNT; ++i) {
        Rect r = lay->mode_tabs[i];
        bool act = (app->mode == i);
        emit_rect_b(dl, r.x, r.y, r.w, r.h, 7.0f, act ? 1.8f : 1.0f,
                    act ? rgba(pal->accent, 1.0f) : rgba(pal->panel_bg, 0.85f),
                    act ? rgba(pal->accent, 1.0f) : rgba(pal->panel_border, 0.9f));
        text_draw_center(g_bold, r.x + r.w * 0.5f, r.y + r.h * 0.5f, 10.0f,
                         act ? 0xFFFDF8u : ink, 1.0f, app_mode_name((AppMode)i));
    }

    /* Stars & Streak pill top right */
    uint16_t tot_stars = progress_total_stars(&app->progress);
    char pill[48];
    if (app->mode == MODE_PLAY && !app->in_custom_spec) {
        snprintf(pill, sizeof(pill), "T%u / PAR %u  |  %u*", (unsigned)app->turns, (unsigned)app->spec.par_turns, (unsigned)tot_stars);
    } else {
        snprintf(pill, sizeof(pill), "%u STARS  |  DAY %u", (unsigned)tot_stars, (unsigned)app->progress.retention.streak);
    }
    float tp_w = 158.0f;
    emit_rect_b(dl, w - 28.0f - tp_w, 20.0f, tp_w, 30.0f, 15.0f, 1.5f,
                rgba(pal->panel_bg, 0.96f), rgba(pal->panel_border, 1.0f));
    text_draw_center(g_bold, w - 28.0f - tp_w * 0.5f, 35.0f, 11.5f, ink, 1.0f, pill);

    /* SFX mute pill */
    bool muted = sfx_is_muted(g_sfx) || !sfx_available(g_sfx);
    Rect mr = lay->btn_mute;
    emit_rect_b(dl, mr.x, mr.y, mr.w, mr.h, 15.0f, 1.5f,
                rgba(pal->panel_bg, 0.96f), rgba(pal->panel_border, 1.0f));
    text_draw_center(g_bold, mr.x + mr.w * 0.5f, mr.y + mr.h * 0.5f, 10.5f,
                     muted ? 0x9A9080u : ink, 1.0f, muted ? "SFX OFF" : "SFX ON");

    /* Progress hairline */
    float prog = fminf(1.0f, (float)tot_stars / 30.0f);
    emit_rect(dl, 0.0f, 64.0f, w, 2.0f, 0.0f, rgba(pal->panel_border, 0.55f));
    if (prog > 0.0f) emit_rect(dl, 0.0f, 64.0f, w * prog, 2.5f, 0.0f, rgba(0x28A971u, 0.95f));
}

/* ========================================================================== */
/* Secondary Views: Quilt Map, Stitchbook, Modes, Settings                    */
/* ========================================================================== */
static void draw_quilt_view(DrawList *dl, const AppState *app, float w, float h) {
    const BiomePalette *pal = chapter_palette(app->chapter);
    text_draw_center(g_bold, w * 0.5f, 102.0f, 24.0f, pal->ink, 1.0f, "WORLD QUILT & LOGIC GARDEN");
    char sub[128];
    snprintf(sub, sizeof(sub), "%u TOTAL STARS   |   %u GARDEN BLOOMS   |   OUTFIT: %s   |   [O] CYCLE",
             (unsigned)progress_total_stars(&app->progress), (unsigned)app->progress.garden_blooms,
             progress_outfit_name(app->progress.pip_outfit));
    text_draw_center(g_body, w * 0.5f, 130.0f, 12.5f, pal->ink, 0.85f, sub);

    /* 5x2 embroidered chapter quilt squares */
    float cw = fminf(205.0f, (w - 140.0f) / 5.0f);
    float ch = 165.0f;
    float gap = 16.0f;
    float sx0 = (w - (cw * 5.0f + gap * 4.0f)) * 0.5f;
    float sy0 = 160.0f;

    for (uint8_t c = 0u; c < PATCH_NUM_CHAPTERS; ++c) {
        const ChapterDef *cd = chapter_def(c);
        uint32_t col_i = c % 5u, row_i = c / 5u;
        float x = sx0 + (float)col_i * (cw + gap);
        float y = sy0 + (float)row_i * (ch + gap);
        uint8_t clr = progress_chapter_cleared(&app->progress, c);
        bool unlocked = progress_total_stars(&app->progress) >= chapter_unlock_stars(c);

        emit_shadow(dl, x, y + 6.0f, cw, ch, 14.0f, 10.0f, 0.16f);
        emit_rect_b(dl, x, y, cw, ch, 14.0f, 2.0f,
                    rgba(cd->pal.panel_bg, 0.96f), rgba(cd->pal.accent, unlocked ? 0.95f : 0.35f));
        emit_rect(dl, x + 10.0f, y + 10.0f, cw - 20.0f, 24.0f, 6.0f, rgba(cd->pal.accent, 0.92f));
        char hdr[32];
        snprintf(hdr, sizeof(hdr), "CH %u - %s", (unsigned)c, cd->name);
        text_draw_center(g_bold, x + cw * 0.5f, y + 22.0f, 10.5f, 0xFFFDF8u, 1.0f, hdr);

        text_draw_center(g_body, x + cw * 0.5f, y + 52.0f, 9.5f, cd->pal.ink, 0.85f, cd->theme);
        /* 24 embroidered quilt cells */
        float sq = 13.0f, sg = 3.0f;
        float gx0 = x + (cw - (6.0f * sq + 5.0f * sg)) * 0.5f;
        float gy0 = y + 68.0f;
        for (uint8_t li = 0u; li < 24u; ++li) {
            uint8_t st = app->progress.level_stars[c * 24u + li];
            float qx = gx0 + (float)(li % 6u) * (sq + sg);
            float qy = gy0 + (float)(li / 6u) * (sq + sg);
            Col qc = st >= 3u ? rgba(0xF59E0Bu, 1.0f)
                   : st >= 1u ? rgba(0x28A971u, 1.0f)
                   : rgba(cd->pal.panel_border, 0.45f);
            emit_rect(dl, qx, qy, sq, sq, 3.0f, qc);
        }
        char foot[32];
        snprintf(foot, sizeof(foot), unlocked ? "%u/24 - %s" : "NEED %u STARS",
                 (unsigned)clr, cd->boss_name);
        text_draw_center(g_bold, x + cw * 0.5f, y + ch - 16.0f, 8.8f, cd->pal.ink, 0.78f, foot);
    }

    /* Achievements strip at bottom */
    float ay = sy0 + 2.0f * (ch + gap) + 20.0f;
    text_draw_center(g_bold, w * 0.5f, ay, 13.0f, pal->ink, 1.0f, "ACHIEVEMENTS & PIP OUTFITS");
    float ax0 = (w - 10.0f * 108.0f) * 0.5f;
    for (uint8_t i = 0u; i < PROG_MAX_ACHIEVEMENTS; ++i) {
        bool got = (app->progress.achievements & (1u << i)) != 0u;
        float bx = ax0 + (float)i * 108.0f;
        emit_rect_b(dl, bx + 3.0f, ay + 16.0f, 102.0f, 28.0f, 8.0f, 1.2f,
                    got ? rgba(0xF59E0Bu, 0.92f) : rgba(pal->panel_bg, 0.65f), rgba(pal->panel_border, 0.9f));
        text_draw_center(g_bold, bx + 54.0f, ay + 30.0f, 8.8f, got ? 0xFFFDF8u : pal->ink, got ? 1.0f : 0.6f,
                         progress_achievement_name(i));
    }
    (void)h;
}

static void draw_stitchbook(DrawList *dl, const AppState *app, float w, float h) {
    const BiomePalette *pal = chapter_palette(app->chapter);
    text_draw_center(g_bold, w * 0.5f, 100.0f, 24.0f, pal->ink, 1.0f, "STITCHBOOK ENCYCLOPEDIA");
    char info[96];
    snprintf(info, sizeof(info), "TAB: %s   |   [T] SWITCH TAB (59 CHIPS / 8 TAGS / 33 TILES)   |   [A/D] BROWSE",
             app->book_tab == 0u ? "RULE PATCHES" : app->book_tab == 1u ? "CONDITION TAGS" : "TILE FAMILIES");
    text_draw_center(g_body, w * 0.5f, 128.0f, 12.0f, pal->ink, 0.85f, info);

    uint32_t total = app->book_tab == 0u ? OP_COUNT : app->book_tab == 1u ? TAG_COUNT : TILE_COUNT;
    float cw = 152.0f, ch = 84.0f, gap = 10.0f;
    uint32_t cols = 7u;
    float sx0 = (w - (cols * cw + (cols - 1u) * gap)) * 0.5f;
    float sy0 = 154.0f;
    uint32_t max_vis = 35u;
    uint32_t start = app->book_scroll;

    for (uint32_t vi = 0u; vi < max_vis && (start + vi) < total; ++vi) {
        uint32_t idx = start + vi;
        float x = sx0 + (float)(vi % cols) * (cw + gap);
        float y = sy0 + (float)(vi / cols) * (ch + gap);
        bool sel = (idx == app->book_cursor);

        if (app->book_tab == 0u) {
            const OpDef *d = rule_op_def((uint8_t)idx);
            Col ac = op_accent(app, (uint8_t)idx);
            emit_rect_b(dl, x, y, cw, ch, 10.0f, sel ? 2.5f : 1.2f, rgba(pal->panel_bg, 0.96f), sel ? ac : rgba(pal->panel_border, 0.9f));
            emit_op_icon(dl, (uint8_t)idx, x + 22.0f, y + 26.0f, 18.0f, ac);
            text_draw(g_bold, x + 42.0f, y + 16.0f, 12.0f, pal->ink, 1.0f, d->name);
            text_draw(g_body, x + 12.0f, y + 44.0f, 9.5f, pal->ink, 0.80f, d->desc);
            char chb[24];
            snprintf(chb, sizeof(chb), "CH %u - %s", (unsigned)d->chapter, rule_cat_name(d->category));
            text_draw(g_body, x + 12.0f, y + 63.0f, 8.8f, col_rgb(ac), 0.95f, chb);
        } else if (app->book_tab == 1u) {
            emit_rect_b(dl, x, y, cw, ch, 10.0f, sel ? 2.5f : 1.2f, rgba(pal->panel_bg, 0.96f), rgba(pal->accent, sel ? 1.0f : 0.4f));
            text_draw(g_bold, x + 12.0f, y + 18.0f, 13.0f, pal->ink, 1.0f, rule_tag_name((uint8_t)idx));
            text_draw(g_body, x + 12.0f, y + 46.0f, 10.0f, pal->ink, 0.82f, rule_tag_desc((uint8_t)idx));
        } else {
            emit_rect_b(dl, x, y, cw, ch, 10.0f, sel ? 2.5f : 1.2f, rgba(pal->panel_bg, 0.96f), rgba(pal->accent, sel ? 1.0f : 0.4f));
            text_draw(g_bold, x + 12.0f, y + 18.0f, 12.0f, pal->ink, 1.0f, board_tile_name((TileKind)idx));
            text_draw(g_body, x + 12.0f, y + 46.0f, 9.0f, pal->ink, 0.82f, board_tile_desc((TileKind)idx));
        }
    }
    (void)h;
}

static void draw_modes_hub(DrawList *dl, const AppState *app, float w, float h) {
    const BiomePalette *pal = chapter_palette(app->chapter);
    text_draw_center(g_bold, w * 0.5f, 102.0f, 24.0f, pal->ink, 1.0f, "INFINITE MODES & BOSS SHOWCASE");
    text_draw_center(g_body, w * 0.5f, 130.0f, 12.0f, pal->ink, 0.85f,
                     "KEYS: [1] ENDLESS  [2] DAILY  [3] FIB BOSS  [4] XOR LOGIC  [5] DEBUG  [6] OPTIMIZE  [7] QUILT BOSS  [8] TURING TUE  [9] SANDBOX");

    const char *cards[6][2] = {
        { "ENDLESS QUILT",     "INFINITE VERIFIED CLIMB" },
        { "DAILY PATTERN",     "5 MIXED LEVELS - UTC SEED" },
        { "FIB-O'-LANTERN",    "BOSS - COMPUTE FIB(7)" },
        { "STITCH XOR GATE",   "LOGIC - TRUTH TABLE" },
        { "FOUR CORNERS",      "QUILT - 1 PROG / 4 ROOMS" },
        { "THE LOOM SANDBOX",  "TURING-COMPLETE FREE PLAY" },
    };
    float cw = 300.0f, ch = 128.0f, gap = 22.0f;
    float sx0 = (w - (cw * 3.0f + gap * 2.0f)) * 0.5f;
    float sy0 = 178.0f;
    for (int i = 0; i < 6; ++i) {
        float x = sx0 + (float)(i % 3) * (cw + gap);
        float y = sy0 + (float)(i / 3) * (ch + gap);
        Col ac = rgba(chapter_palette((uint8_t)(i + 1))->accent, 1.0f);
        emit_shadow(dl, x, y + 6.0f, cw, ch, 16.0f, 12.0f, 0.18f);
        emit_rect_b(dl, x, y, cw, ch, 16.0f, 2.0f, rgba(pal->panel_bg, 0.97f), ac);
        emit_rect(dl, x + 16.0f, y + 18.0f, 10.0f, 36.0f, 4.0f, ac);
        text_draw(g_bold, x + 36.0f, y + 24.0f, 17.0f, pal->ink, 1.0f, cards[i][0]);
        text_draw(g_body, x + 36.0f, y + 54.0f, 11.0f, pal->ink, 0.80f, cards[i][1]);
        static const int k_card_keys[6] = { 1, 2, 3, 4, 7, 9 };
        char key[16]; snprintf(key, sizeof(key), "PRESS [%d]", k_card_keys[i]);
        text_draw(g_bold, x + 36.0f, y + 92.0f, 10.5f, col_rgb(ac), 1.0f, key);
    }

    /* Remix Mutators strip */
    float my = sy0 + 2.0f * (ch + gap) + 28.0f;
    text_draw_center(g_bold, w * 0.5f, my, 13.0f, pal->ink, 1.0f, "REMIX MUTATORS (ACTIVE FOR ENDLESS)");
    float mx0 = (w - 8.0f * 124.0f) * 0.5f;
    for (uint8_t b = 0u; b < 8u; ++b) {
        bool on = (app->active_mutators & (1u << b)) != 0u;
        float bx = mx0 + (float)b * 124.0f;
        emit_rect_b(dl, bx + 4.0f, my + 16.0f, 116.0f, 30.0f, 8.0f, 1.5f,
                    on ? rgba(0xE85D4Au, 1.0f) : rgba(pal->panel_bg, 0.85f), rgba(pal->panel_border, 1.0f));
        text_draw_center(g_bold, bx + 62.0f, my + 31.0f, 10.0f, on ? 0xFFFDF8u : pal->ink, 1.0f, puzzle_mutator_name(b));
    }
    (void)h;
}

static void draw_settings_view(DrawList *dl, const AppState *app, float w, float h) {
    const BiomePalette *pal = chapter_palette(app->chapter);
    text_draw_center(g_bold, w * 0.5f, 102.0f, 24.0f, pal->ink, 1.0f, "ACCESSIBILITY & AUDIO");
    text_draw_center(g_body, w * 0.5f, 130.0f, 12.0f, pal->ink, 0.85f,
                     "KEYS: [1] COLORBLIND  [2] REDUCED MOTION  [3] HIGH CONTRAST  [4] LEFT-HAND  [5] SIMPLE MODE  [6] THEORY BIGNUM  [7/8] VOL");

    const char *labels[8] = {
        "COLORBLIND PALETTE (OKABE-ITO)",
        "REDUCED MOTION",
        "HIGH CONTRAST BORDERS",
        "LEFT-HANDED LAYOUT",
        "SIMPLE MODE",
        "THEORY MODE (MU_BIGNUM)",
        "SFX VOLUME",
        "MUSIC VOLUME",
    };
    char vals[8][24];
    snprintf(vals[0], 24, "%s", app->progress.opts.colorblind_mode ? "ON" : "OFF");
    snprintf(vals[1], 24, "%s", app->progress.opts.reduced_motion ? "ON" : "OFF");
    snprintf(vals[2], 24, "%s", app->progress.opts.high_contrast ? "ON" : "OFF");
    snprintf(vals[3], 24, "%s", app->progress.opts.left_handed ? "LEFT" : "RIGHT");
    snprintf(vals[4], 24, "%s", app->progress.opts.simple_mode ? "ON" : "OFF");
    snprintf(vals[5], 24, "%s", app->theory_mode ? "ON" : "OFF");
    snprintf(vals[6], 24, "%d%%", (int)(app->progress.opts.sfx_volume * 100.0f + 0.5f));
    snprintf(vals[7], 24, "%d%%", (int)(app->progress.opts.music_volume * 100.0f + 0.5f));

    float bw = 540.0f, bh = 44.0f, bx = (w - bw) * 0.5f, by0 = 166.0f;
    for (int i = 0; i < 8; ++i) {
        float y = by0 + (float)i * 54.0f;
        emit_rect_b(dl, bx, y, bw, bh, 11.0f, 1.5f, rgba(pal->panel_bg, 0.96f), rgba(pal->panel_border, 1.0f));
        char ln[64];
        snprintf(ln, sizeof(ln), "[%d]  %s", i + 1, labels[i]);
        text_draw(g_bold, bx + 18.0f, y + 14.0f, 13.0f, pal->ink, 1.0f, ln);
        text_draw_right(g_bold, bx + bw - 18.0f, y + 14.0f, 13.0f, col_rgb(rgba(pal->accent, 1.0f)), 1.0f, vals[i]);
    }
    (void)h;
}

/* ========================================================================== */
/* Primary Play / Sandbox / Editor Scene                                      */
/* ========================================================================== */
static void build_scene(DrawList *dl, const AppState *app, float w, float h) {
    Layout lay = app_compute_layout(app, w, h);
    const BiomePalette *pal = chapter_palette(app->chapter);
    float t = app->elapsed_s;

    draw_biome_backdrop(dl, app, w, h);
    draw_header(dl, app, &lay, w);

    if (app->mode == MODE_QUILT)      { draw_quilt_view(dl, app, w, h); return; }
    if (app->mode == MODE_STITCHBOOK) { draw_stitchbook(dl, app, w, h); return; }
    if (app->mode == MODE_MODES)      { draw_modes_hub(dl, app, w, h); return; }
    if (app->mode == MODE_SETTINGS)   { draw_settings_view(dl, app, w, h); return; }

    float shx = 0.0f, shy = 0.0f;
    if (app->shake_t > 0.0f && !app->progress.opts.reduced_motion) {
        float mag = app->shake_t * app->shake_t * 10.0f;
        shx = sinf(t * 72.0f) * mag;
        shy = cosf(t * 59.0f) * mag * 0.7f;
    }

    /* ── Board Tray ─────────────────────────────────────────────────────── */
    Rect bb = lay.board_box;
    Rect bi = lay.board_inner;
    bb.x += shx; bb.y += shy;
    bi.x += shx; bi.y += shy;
    float ts = lay.tile_sz;

    emit_shadow(dl, bb.x + 2.0f, bb.y + 14.0f, bb.w, bb.h, 22.0f, 22.0f, 0.28f);
    emit_rect(dl, bb.x, bb.y + 7.0f, bb.w, bb.h, 20.0f, rgba(0x1D2129u, 1.0f));
    emit_rect_b(dl, bb.x, bb.y, bb.w, bb.h, 20.0f, 2.5f,
                rgba(0x2E3440u, 1.0f), rgba(pal->accent, 0.55f));
    emit_rect(dl, bi.x - 4.0f, bi.y - 4.0f, bi.w + 8.0f, bi.h + 8.0f, 10.0f, rgba(0x212630u, 1.0f));

    bool has_plate = false, has_door = false;
    float plate_cx = 0.0f, plate_cy = 0.0f, door_cx = 0.0f, door_cy = 0.0f;
    for (uint8_t y = 0u; y < app->board.h; ++y) {
        for (uint8_t x = 0u; x < app->board.w; ++x) {
            uint8_t tile = board_tile_at(&app->board, x, y);
            float cx = bi.x + (x + 0.5f) * ts;
            float cy = bi.y + (y + 0.5f) * ts;
            if (tile == TILE_PLATE) { has_plate = true; plate_cx = cx; plate_cy = cy; }
            if (tile == TILE_DOOR)  { has_door = true;  door_cx = cx;  door_cy = cy; }
            if (tile == TILE_VOID) continue;
            float tx = bi.x + x * ts;
            float ty = bi.y + y * ts;
            Col fl = (((x + y) & 1u) != 0u) ? rgba(0xEBE2D1u, 1.0f) : rgba(0xF3ECDEu, 1.0f);
            emit_rect(dl, tx + 1.5f, ty + 1.5f, ts - 3.0f, ts - 3.0f, 6.0f, fl);
        }
    }

    if (has_plate && has_door) {
        float wx0 = fminf(plate_cx, door_cx), wx1 = fmaxf(plate_cx, door_cx);
        float wy = fmaxf(plate_cy, door_cy) + ts * 0.36f;
        Col wire_col = app->door_open
            ? (app->door_latched ? rgba(0xF59E0Bu, 0.95f) : rgba(0x28A971u, 0.92f))
            : rgba(0x9C8A6Cu, 0.45f);
        emit_dash_h(dl, wx0, wy - 2.0f, wx1 - wx0, 4.0f, 16.0f, app->door_open ? -t * 44.0f : 0.0f, wire_col);
    }

    /* Live reactive loop preview queries */
    bool spike_skipped = false, twice_move = false;
    int pos_goal = 99, pos_spike = 99;
    for (uint8_t ri = 0u; ri < app->prog.num_patches; ++ri) {
        uint8_t op = app->prog.patches[ri].op;
        if (op == OP_GOAL && pos_goal == 99) pos_goal = ri;
        if (op == OP_SPIKE && pos_spike == 99) pos_spike = ri;
        if (ri + 1u < app->prog.num_patches) {
            if (op == OP_SKIP && app->prog.patches[ri + 1u].op == OP_SPIKE) spike_skipped = true;
            if (op == OP_TWICE && app->prog.patches[ri + 1u].op == OP_MOVE) twice_move = true;
        }
    }
    bool goal_beats_spike = (pos_goal < pos_spike);

    /* Render ALL 33 tile kinds with distinct silhouettes! */
    for (uint8_t y = 0u; y < app->board.h; ++y) {
        for (uint8_t x = 0u; x < app->board.w; ++x) {
            uint8_t tile = board_tile_at(&app->board, x, y);
            if (tile == TILE_VOID || tile == TILE_FLOOR) continue;
            float tx = bi.x + x * ts, ty = bi.y + y * ts;
            float cx = tx + ts * 0.5f, cy = ty + ts * 0.5f;

            if (tile == TILE_WALL) {
                float lift = ts * 0.14f;
                emit_rect(dl, tx + 2.0f, ty + 6.0f, ts - 2.0f, ts - 2.0f, 7.0f, rgba(0x1D2129u, 0.25f));
                emit_rect(dl, tx + 1.5f, ty + 1.5f, ts - 3.0f, ts - 3.0f, 7.0f, rgba(0x313744u, 1.0f));
                emit_rect_b(dl, tx + 1.5f, ty + 1.5f - lift * 0.35f, ts - 3.0f, ts - 3.0f - lift * 0.75f,
                            7.0f, 1.2f, rgba(0x475061u, 1.0f), rgba(0x5B6579u, 0.7f));
            } else if (tile == TILE_PLATE) {
                bool on = app->door_open;
                emit_circle(dl, cx, cy, ts * 0.30f, ts * 0.30f, on ? rgba(0xE09F3Eu, 1.0f) : rgba(0xB48741u, 0.9f));
                emit_circle(dl, cx, cy, ts * 0.12f, ts * 0.12f, on ? rgba(0xFFF3C4u, 1.0f) : rgba(0x7A5925u, 0.6f));
            } else if (tile == TILE_DOOR || tile == TILE_TOGGLE_DOOR || tile == TILE_TIMED_DOOR) {
                bool open = (tile == TILE_DOOR) ? app->door_open
                          : (tile == TILE_TOGGLE_DOOR) ? (app->board.toggle_state != 0u)
                          : (app->board.timed_open != 0u);
                Col rail = tile == TILE_TOGGLE_DOOR ? rgba(0xA855F7u, 0.95f)
                         : app->door_latched ? rgba(0xE59A1Au, 0.95f) : rgba(0x28A971u, 0.90f);
                if (!open) {
                    emit_rect_b(dl, tx + 5.0f, ty + 5.0f, ts - 10.0f, ts - 10.0f, 6.0f, 2.0f, rgba(0x505B6Eu, 1.0f), rail);
                } else {
                    emit_rect_b(dl, tx + 8.0f, ty + 8.0f, ts - 16.0f, ts - 16.0f, 6.0f, 2.0f, rgba(0xE3ECE6u, 0.45f), rail);
                }
            } else if (tile >= TILE_BELT_R && tile <= TILE_BELT_D) {
                emit_rect(dl, tx + 4.0f, ty + 4.0f, ts - 8.0f, ts - 8.0f, 6.0f, rgba(0x3A4F63u, 0.95f));
                float ang = (tile == TILE_BELT_R) ? 0.0f : (tile == TILE_BELT_L) ? 3.14159f : (tile == TILE_BELT_U) ? -1.5708f : 1.5708f;
                float sh = fmodf(t * 22.0f, 16.0f) - 8.0f;
                emit_chevron(dl, cx + cosf(ang) * sh * 0.4f, cy + sinf(ang) * sh * 0.4f, ts * 0.24f, ang, rgba(0xEFF6FFu, 0.94f));
            } else if (tile == TILE_PORTAL_A || tile == TILE_PORTAL_B) {
                Col pc = tile == TILE_PORTAL_A ? rgba(0x8B5CF6u, 1.0f) : rgba(0x06B6D4u, 1.0f);
                emit_glow(dl, cx, cy, ts * 0.42f, (Col){ pc.r, pc.g, pc.b, 0.28f });
                emit_ring(dl, cx, cy, ts * (0.30f + 0.04f * sinf(t * 5.0f)), 3.2f, pc);
                emit_circle(dl, cx, cy, ts * 0.12f, ts * 0.12f, rgba(0xFFFFFFu, 0.9f));
            } else if (tile == TILE_ICE) {
                emit_rect_b(dl, tx + 3.0f, ty + 3.0f, ts - 6.0f, ts - 6.0f, 6.0f, 1.8f, rgba(0xBAE6FDu, 0.90f), rgba(0x38BDF8u, 0.9f));
            } else if (tile >= TILE_ONEWAY_R && tile <= TILE_ONEWAY_D) {
                float ang = (tile == TILE_ONEWAY_R) ? 0.0f : (tile == TILE_ONEWAY_L) ? 3.14159f : (tile == TILE_ONEWAY_U) ? -1.5708f : 1.5708f;
                emit_chevron(dl, cx, cy, ts * 0.28f, ang, rgba(0xF59E0Bu, 0.95f));
            } else if (tile == TILE_SPRING) {
                emit_ring(dl, cx, cy, ts * 0.28f, 3.0f, rgba(0xEC4899u, 1.0f));
                emit_diamond(dl, cx, cy, ts * 0.14f, ts * 0.14f, 0.0f, rgba(0xFBCFE8u, 1.0f), rgba(0xEC4899u, 1.0f));
            } else if (tile == TILE_KEY_A || tile == TILE_KEY_B) {
                Col kc = tile == TILE_KEY_A ? rgba(0xE85D4Au, 1.0f) : rgba(0x14B8A6u, 1.0f);
                emit_circle(dl, cx - ts * 0.1f, cy, ts * 0.16f, ts * 0.16f, kc);
                emit_rect(dl, cx, cy - 3.0f, ts * 0.24f, 6.0f, 2.0f, kc);
            } else if (tile == TILE_LOCK_A || tile == TILE_LOCK_B) {
                Col lc = tile == TILE_LOCK_A ? rgba(0xE85D4Au, 1.0f) : rgba(0x14B8A6u, 1.0f);
                emit_rect_b(dl, tx + 6.0f, ty + 6.0f, ts - 12.0f, ts - 12.0f, 7.0f, 2.5f, rgba(0x334155u, 1.0f), lc);
                text_draw_center(g_bold, cx, cy, 10.5f, 0xFFFDF8u, 1.0f, tile == TILE_LOCK_A ? "A" : "B");
            } else if (tile == TILE_CRATE) {
                emit_rect_b(dl, tx + 6.0f, ty + 6.0f, ts - 12.0f, ts - 12.0f, 6.0f, 2.0f, rgba(0xB45309u, 1.0f), rgba(0xF59E0Bu, 0.8f));
                text_draw_center(g_bold, cx, cy, 11.0f, 0xFEF3C7u, 1.0f, "#");
            } else if (tile == TILE_JAM) {
                emit_circle(dl, cx, cy, ts * 0.34f, ts * 0.26f, rgba(0x9333EAu, 0.58f));
            } else if (tile == TILE_LAMP) {
                bool lit = (app->board.lamp_mask & 1u) != 0u;
                emit_glow(dl, cx, cy, ts * 0.38f, lit ? rgba(0xFDE047u, 0.45f) : rgba(0x64748Bu, 0.12f));
                emit_circle(dl, cx, cy, ts * 0.22f, ts * 0.22f, lit ? rgba(0xFDE047u, 1.0f) : rgba(0x475569u, 0.9f));
            } else if (tile == TILE_SWITCH) {
                bool on = (app->board.switch_mask & 1u) != 0u;
                emit_rect_b(dl, tx + 10.0f, ty + 10.0f, ts - 20.0f, ts - 20.0f, 6.0f, 2.0f,
                            on ? rgba(0x38BDF8u, 1.0f) : rgba(0x64748Bu, 1.0f), rgba(0xFFFDF8u, 0.8f));
            } else if (tile == TILE_TAPE_TILE) {
                emit_rect(dl, tx + 4.0f, cy - 6.0f, ts - 8.0f, 12.0f, 3.0f, rgba(0xF59E0Bu, 0.45f));
            } else if (tile == TILE_FUSE) {
                emit_diamond(dl, cx, cy, ts * 0.20f, ts * 0.20f, 0.0f, rgba(0xF97316u, 1.0f), rgba(0xFDE047u, 1.0f));
            }

            if (tile == TILE_SPIKE || tile == TILE_SPIKE_GOAL || tile == TILE_TOGGLE_SPIKE) {
                bool active = (tile != TILE_TOGGLE_SPIKE) || !app->board.toggle_state;
                if (spike_skipped || !active) {
                    emit_ring(dl, cx, cy, ts * 0.26f, 2.0f, rgba(0x6C5B7Bu, 0.55f));
                } else {
                    Col sc = op_accent(app, OP_SPIKE);
                    float pulse = 1.0f + 0.04f * sinf(t * 4.5f + x * 1.1f);
                    emit_spike(dl, cx, cy, (tile == TILE_SPIKE_GOAL ? ts * 0.44f : ts * 0.36f) * pulse, sc, rgba(0xFFE1E4u, 0.75f));
                }
            }
            if (tile == TILE_GOAL || tile == TILE_SPIKE_GOAL) {
                float pulse = 0.5f + 0.5f * sinf(t * 3.8f);
                float gscale = (tile == TILE_SPIKE_GOAL) ? (goal_beats_spike ? 0.90f : 0.76f) : 1.0f;
                Col gc = op_accent(app, OP_GOAL);
                emit_glow(dl, cx, cy, ts * (0.45f + 0.08f * pulse) * gscale, (Col){ gc.r, gc.g, gc.b, 0.26f });
                emit_ring(dl, cx, cy, ts * (0.36f + 0.03f * pulse) * gscale, 3.0f, gc);
                emit_diamond(dl, cx, cy, ts * 0.22f * gscale, ts * 0.22f * gscale, 0.0f, gc, gc);
                emit_diamond(dl, cx, cy, ts * 0.09f * gscale, ts * 0.09f * gscale, 0.0f, rgba(0xECFFF5u, 1.0f), rgba(0xECFFF5u, 1.0f));
            }
        }
    }

    /* Oak boxes (with optional value labels) */
    for (uint8_t i = 0u; i < app->board.num_boxes; ++i) {
        float bx = bi.x + (app->vis_bx[i] + 0.5f) * ts;
        float by = bi.y + (app->vis_by[i] + 0.5f) * ts;
        float bs = ts * 0.70f;
        emit_shadow(dl, bx - bs * 0.5f, by - bs * 0.5f + 5.0f, bs, bs, 10.0f, 8.0f, 0.28f);
        emit_rect(dl, bx - bs * 0.5f, by - bs * 0.5f + 3.0f, bs, bs, 9.0f, rgba(0xA66E1Eu, 1.0f));
        emit_rect_b(dl, bx - bs * 0.5f, by - bs * 0.5f - 2.0f, bs, bs, 9.0f, 2.0f,
                    rgba(0xE09F3Eu, 1.0f), rgba(0xF6C667u, 0.92f));
        emit_rect(dl, bx - bs * 0.24f, by - bs * 0.24f - 2.0f, bs * 0.48f, bs * 0.48f, 5.0f, rgba(0xC48326u, 0.52f));
    }

    /* Pip! */
    draw_pip(dl, app, bi.x + (app->vis_px + 0.5f) * ts, bi.y + (app->vis_py + 0.5f) * ts, ts, twice_move);

    /* Title / Hint / Win banner / Replay & Hint buttons */
    if (app->status == STATUS_PLAYING) {
        char title_buf[72];
        if (app->spec.seed_code[0]) {
            snprintf(title_buf, sizeof(title_buf), "%s  -  %s  (%s)",
                     puzzle_kind_name(app->spec.kind), app->spec.name, app->spec.seed_code);
        } else {
            snprintf(title_buf, sizeof(title_buf), "%s  -  %s",
                     puzzle_kind_name(app->spec.kind), app->spec.name);
        }
        text_draw_center(g_bold, bb.x + bb.w * 0.5f, bb.y + bb.h + 26.0f, 15.5f, pal->ink, 1.0f, title_buf);
        if (app->show_hint) {
            const char *htxt = app->cur_hint.text[0] ? app->cur_hint.text : app->spec.hint;
            text_draw_center(g_body, bb.x + bb.w * 0.5f, bb.y + bb.h + 46.0f, 11.5f, pal->ink, 0.80f, htxt);
        }
        emit_rect_b(dl, lay.btn_hint.x, lay.btn_hint.y, lay.btn_hint.w, lay.btn_hint.h, 8.0f, 1.2f,
                    rgba(pal->panel_bg, 0.92f), rgba(pal->panel_border, 1.0f));
        char hb[16]; snprintf(hb, sizeof(hb), "HINT %u/3", (unsigned)app->hint_tier);
        text_draw_center(g_bold, lay.btn_hint.x + lay.btn_hint.w * 0.5f, lay.btn_hint.y + 13.0f, 10.0f, pal->ink, 1.0f, hb);

        emit_rect_b(dl, lay.btn_replay.x, lay.btn_replay.y, lay.btn_replay.w, lay.btn_replay.h, 8.0f, 1.2f,
                    rgba(pal->panel_bg, 0.92f), rgba(pal->panel_border, 1.0f));
        text_draw_center(g_bold, lay.btn_replay.x + lay.btn_replay.w * 0.5f, lay.btn_replay.y + 13.0f, 10.0f, pal->ink, 1.0f, "GHOST");
    } else if (app->status == STATUS_DEAD) {
        Rect b = lay.btn_next;
        b.x -= 24.0f; b.w += 48.0f;
        emit_rect_b(dl, b.x, b.y, b.w, b.h, 12.0f, 2.0f, rgba(0xD63B4Bu, 1.0f), rgba(0x9E212Eu, 1.0f));
        text_draw_center(g_bold, b.x + b.w * 0.5f, b.y + b.h * 0.5f, 13.0f, 0xFFFDF8u, 1.0f, "OOPS!  Z UNDO  |  R RESET");
    } else if (app->status == STATUS_WON) {
        Rect b = lay.btn_next;
        b.x -= 30.0f; b.w += 60.0f;
        emit_rect_b(dl, b.x, b.y, b.w, b.h, 13.0f, 2.0f, rgba(0x28A971u, 1.0f), rgba(0x1B7A50u, 1.0f));
        char wb[64];
        snprintf(wb, sizeof(wb), "CLEARED!  %u/3 STARS  |  NEXT >", (unsigned)(app->last_stars ? app->last_stars : 1u));
        text_draw_center(g_bold, b.x + b.w * 0.5f, b.y + b.h * 0.5f, 13.0f, 0xFFFDF8u, 1.0f, wb);
    }

    /* ── Spool-Rack Registers + Tape Ribbon + Trace Strip below board ───── */
    {
        float rx = lay.board_box.x;
        float ry = h - 122.0f;
        float rw = lay.board_box.w;
        if (rw < 360.0f) rw = 360.0f;
        if (ry > bb.y + bb.h + 56.0f) {
            emit_rect_b(dl, rx, ry, rw, 34.0f, 9.0f, 1.2f, rgba(pal->panel_bg, 0.90f), rgba(pal->panel_border, 0.9f));
            char regs[128];
            if (app->theory_mode) {
                char dec[64];
                mu_bignum_to_short(&app->big_regs.r[0], dec, sizeof(dec));
                snprintf(regs, sizeof(regs), "BIG R0=%s  R1=%u  R2=%u  |  TAPE[%u]=%u  SP=%u  STEPS=%u",
                         dec, (unsigned)app->vm.r[1], (unsigned)app->vm.r[2],
                         (unsigned)app->vm.tape_head, (unsigned)app->vm.tape[app->vm.tape_head & 255u],
                         (unsigned)app->vm.sp, (unsigned)app->vm.steps);
            } else {
                snprintf(regs, sizeof(regs), "R0:%u R1:%u R2:%u R3:%u  |  %c%c%c  |  T[%u]=%u  DSP:%u",
                         (unsigned)app->vm.r[0], (unsigned)app->vm.r[1], (unsigned)app->vm.r[2], (unsigned)app->vm.r[3],
                         (app->vm.flags & VM_FLAG_Z) ? 'Z' : '-',
                         (app->vm.flags & VM_FLAG_N) ? 'N' : '-',
                         (app->vm.flags & VM_FLAG_C) ? 'C' : '-',
                         (unsigned)app->vm.tape_head, (unsigned)app->vm.tape[app->vm.tape_head & 255u],
                         (unsigned)app->vm.dsp);
            }
            text_draw_center(g_bold, rx + rw * 0.5f, ry + 17.0f, 10.5f, pal->ink, 0.95f, regs);

            /* Scrolling fabric tape ribbon */
            float ty_r = ry + 39.0f;
            float cell_w = fminf(34.0f, (rw - 24.0f) / 10.0f);
            float tx0 = rx + (rw - cell_w * 10.0f) * 0.5f;
            for (int i = 0; i < 10; ++i) {
                bool head = (i == (int)app->vm.tape_head);
                emit_rect_b(dl, tx0 + (float)i * cell_w + 1.0f, ty_r, cell_w - 2.0f, 24.0f, 5.0f, head ? 2.2f : 1.0f,
                            head ? rgba(pal->accent, 0.25f) : rgba(pal->panel_bg, 0.9f),
                            head ? rgba(pal->accent, 1.0f) : rgba(pal->panel_border, 0.9f));
                char cv[8]; snprintf(cv, sizeof(cv), "%u", (unsigned)app->vm.tape[i]);
                text_draw_center(g_bold, tx0 + ((float)i + 0.5f) * cell_w, ty_r + 12.0f, 10.0f, pal->ink, 1.0f, cv);
            }
        }
    }

    /* ── Right Panel: The Embroidery Loom ───────────────────────────────── */
    Rect pb = lay.panel_box;
    emit_shadow(dl, pb.x + 2.0f, pb.y + 12.0f, pb.w, pb.h, 20.0f, 18.0f, 0.16f);
    emit_rect(dl, pb.x, pb.y + 5.0f, pb.w, pb.h, 18.0f, rgba(pal->panel_border, 0.7f));
    emit_rect_b(dl, pb.x, pb.y, pb.w, pb.h, 18.0f, 2.0f, rgba(pal->panel_bg, 0.98f), rgba(pal->panel_border, 1.0f));

    Col led_c = (app->status == STATUS_DEAD) ? rgba(0xD63B4Bu, 1.0f)
              : (app->status == STATUS_WON)  ? rgba(0x28A971u, 1.0f) : rgba(0x2FB87Au, 0.75f + 0.25f * sinf(t * 5.0f));
    emit_circle(dl, pb.x + 26.0f, pb.y + 30.0f, 5.5f, 5.5f, led_c);
    text_draw(g_bold, pb.x + 40.0f, pb.y + 19.0f, 19.0f, pal->ink, 1.0f,
              app->mode == MODE_EDITOR ? "EDITOR LOOM" : "TICK LOOP");

    char steps_buf[24];
    snprintf(steps_buf, sizeof(steps_buf), "%u/%u", (unsigned)app->prog.num_patches,
             (unsigned)(app->spec.max_patches ? app->spec.max_patches : PATCH_MAX_PROGRAM));
    text_draw_right(g_body, pb.x + pb.w - 64.0f, pb.y + 24.0f, 11.5f, pal->ink, 0.72f, steps_buf);

    /* Delete selected patch button */
    emit_rect_b(dl, lay.btn_del_patch.x, lay.btn_del_patch.y, lay.btn_del_patch.w, lay.btn_del_patch.h, 6.0f, 1.2f,
                rgba(0xD63B4Bu, app->selected_rule >= 0 ? 0.9f : 0.25f), rgba(0xD63B4Bu, 0.5f));
    text_draw_center(g_bold, lay.btn_del_patch.x + 19.0f, lay.btn_del_patch.y + 12.0f, 10.0f, 0xFFFDF8u, 1.0f, "DEL");

    emit_rect(dl, pb.x + 18.0f, pb.y + 52.0f, pb.w - 36.0f, 1.5f, 0.75f, rgba(pal->panel_border, 0.9f));

    /* Jump thread-wires & modifier brackets */
    uint8_t vis_n = app->prog.num_patches < 12u ? app->prog.num_patches : 12u;
    for (uint8_t i = 0u; i < vis_n; ++i) {
        const Patch *pt = &app->prog.patches[i];
        Col ac = op_accent(app, pt->op);
        if (i + 1u < vis_n && rule_op_is_modifier(pt->op)) {
            Rect r0 = lay.rule_rects[i], r1 = lay.rule_rects[i + 1u];
            float y0 = r0.y + r0.h * 0.5f, y1 = r1.y + r1.h * 0.5f;
            emit_rect(dl, r0.x - 10.0f, y0, 3.2f, y1 - y0, 1.5f, ac);
            emit_chevron(dl, r1.x - 2.0f, y1, 5.0f, 0.0f, ac);
        } else if (rule_op_is_jump(pt->op) && pt->b < vis_n) {
            Rect r0 = lay.rule_rects[i], r1 = lay.rule_rects[pt->b];
            float y0 = r0.y + r0.h * 0.5f, y1 = r1.y + r1.h * 0.5f;
            float top = fminf(y0, y1), ht = fabsf(y1 - y0);
            float wx = (pt->b <= i) ? (r0.x - 12.0f) : (r0.x + r0.w + 7.0f);
            emit_rect(dl, wx, top, 2.8f, ht + 2.0f, 1.4f, ac);
        }
    }

    /* Needle-bug instruction pointer comet */
    int trace_slot = -1;
    if (app->trace_timer > 0.0f && app->trace_seq_count > 0u) {
        float prog_f = 1.0f - (app->trace_timer / 0.72f);
        float fslot = prog_f * (float)vis_n * 1.2f;
        trace_slot = (int)floorf(fslot);
        if (trace_slot >= 0 && trace_slot < (int)vis_n) {
            Rect rt = lay.rule_rects[trace_slot];
            emit_glow(dl, rt.x - 12.0f, rt.y + rt.h * 0.5f, 8.0f, rgba(pal->accent, 0.5f));
            emit_circle(dl, rt.x - 12.0f, rt.y + rt.h * 0.5f, 3.8f, 3.8f, rgba(pal->accent, 1.0f));
        }
    }

    /* Rule patches */
    for (int pass = 0; pass < 2; ++pass) {
        for (uint8_t i = 0u; i < vis_n; ++i) {
            bool is_drag = (app->dragging && app->drag_rule == (int8_t)i);
            if ((pass == 0) == is_drag) continue;
            const Patch *pt = &app->prog.patches[i];
            Col ac = op_accent(app, pt->op);
            Rect r = lay.rule_rects[i];
            float y_base = lay.rule_rects[0].y;
            float stride = (vis_n > 1u) ? (lay.rule_rects[1].y - lay.rule_rects[0].y) : r.h;
            r.y = is_drag ? (app->drag_y - app->drag_offset_y) : (y_base + app->rule_vis_y[i] * stride);

            bool is_sel = (app->selected_rule == (int8_t)i);
            bool is_tr = (trace_slot == (int)i);
            bool is_bp = (app->vm.breakpoint_mask & (UINT64_C(1) << i)) != 0u;
            bool sealed = (pt->flags & PFLAG_SEALED) != 0u;
            bool skipped = (i > 0u && app->prog.patches[i - 1u].op == OP_SKIP);

            emit_rect_b(dl, r.x, r.y, r.w, r.h, 10.0f, (is_sel || is_drag || is_tr) ? 2.4f : 1.3f,
                        is_sel ? mix_col(rgba(0xFFFDF8u, 1.0f), ac, 0.14f) : skipped ? rgba(0xECE5D8u, 0.9f) : rgba(0xFFFFFFu, 0.98f),
                        (is_sel || is_drag || is_tr) ? ac : rgba(pal->panel_border, 1.0f));

            float bw = 30.0f;
            emit_rect(dl, r.x + 5.0f, r.y + 5.0f, bw, r.h - 10.0f, 7.0f, skipped ? rgba(0xAEA596u, 0.6f) : ac);
            char idx_buf[4]; snprintf(idx_buf, sizeof(idx_buf), "%u", (unsigned)(i + 1u));
            text_draw_center(g_bold, r.x + 5.0f + bw * 0.5f, r.y + r.h * 0.5f, 13.0f, 0xFFFDF8u, 1.0f, idx_buf);

            emit_op_icon(dl, pt->op, r.x + 52.0f, r.y + r.h * 0.5f, fminf(20.0f, r.h * 0.42f), ac);

            char lbl[48];
            const OpDef *d = rule_op_def(pt->op);
            if (d->arg_schema == ARG_TARGET) snprintf(lbl, sizeof(lbl), "%s -> %u", d->name, (unsigned)pt->b);
            else if (d->arg_schema == ARG_REG_TGT) snprintf(lbl, sizeof(lbl), "%s R%u->%u", d->name, (unsigned)(pt->a & 7u), (unsigned)pt->b);
            else if (d->arg_schema == ARG_REG_IMM) snprintf(lbl, sizeof(lbl), "%s R%u,%u", d->name, (unsigned)(pt->a & 7u), (unsigned)pt->b);
            else if (d->arg_schema == ARG_REG_REG) snprintf(lbl, sizeof(lbl), "%s R%u,R%u", d->name, (unsigned)(pt->a & 7u), (unsigned)(pt->b & 7u));
            else if (d->arg_schema == ARG_REG) snprintf(lbl, sizeof(lbl), "%s R%u", d->name, (unsigned)(pt->a & 7u));
            else if (d->arg_schema == ARG_COND) snprintf(lbl, sizeof(lbl), "%s %s", d->name, rule_cond_name(pt->a));
            else snprintf(lbl, sizeof(lbl), "%s", d->name);

            if (r.h >= 38.0f) {
                text_draw(g_bold, r.x + 70.0f, r.y + r.h * 0.16f, fminf(15.5f, r.h * 0.34f), 0x2B303Au, 1.0f, lbl);
                text_draw(g_body, r.x + 70.0f, r.y + r.h * 0.56f, fminf(10.5f, r.h * 0.22f), 0x766D5Eu, 0.92f, d->desc);
            } else {
                text_draw(g_bold, r.x + 70.0f, r.y + (r.h - 12.0f) * 0.5f, 12.0f, 0x2B303Au, 1.0f, lbl);
            }
            if (is_bp) emit_circle(dl, r.x - 2.0f, r.y + 8.0f, 4.5f, 4.5f, rgba(0xE11D48u, 1.0f));
            if (sealed || pt->tag != TAG_NONE) {
                const char *tb = sealed ? "LOCK" : rule_tag_name(pt->tag);
                float tw = text_measure(g_bold, tb, 9.0f) + 10.0f;
                emit_rect(dl, r.x + r.w - tw - 8.0f, r.y + r.h * 0.5f - 8.0f, tw, 16.0f, 5.0f,
                          sealed ? rgba(0x475569u, 0.9f) : rgba(0xF59E0Bu, 0.95f));
                text_draw_center(g_bold, r.x + r.w - tw * 0.5f - 8.0f, r.y + r.h * 0.5f, 9.0f, 0xFFFDF8u, 1.0f, tb);
            }
        }
    }

    /* Inline Argument Popover when editing a selected patch */
    if (app->popover_open && app->selected_rule >= 0 && app->selected_rule < (int8_t)app->prog.num_patches) {
        Rect pop = lay.popover_box;
        const Patch *sp = &app->prog.patches[app->selected_rule];
        emit_shadow(dl, pop.x, pop.y + 6.0f, pop.w, pop.h, 14.0f, 12.0f, 0.22f);
        emit_rect_b(dl, pop.x, pop.y, pop.w, pop.h, 14.0f, 2.0f, rgba(pal->panel_bg, 0.98f), rgba(pal->accent, 0.95f));
        text_draw_center(g_bold, pop.x + pop.w * 0.5f, pop.y + 20.0f, 12.0f, pal->ink, 1.0f, "PATCH CONFIG");
        char ln[48];
        snprintf(ln, sizeof(ln), "[O] OP: %s", rule_op_name(sp->op));
        text_draw(g_body, pop.x + 14.0f, pop.y + 42.0f, 11.0f, pal->ink, 1.0f, ln);
        snprintf(ln, sizeof(ln), "[A] ARG A: %u (R%u)", (unsigned)sp->a, (unsigned)(sp->a & 7u));
        text_draw(g_body, pop.x + 14.0f, pop.y + 66.0f, 11.0f, pal->ink, 1.0f, ln);
        snprintf(ln, sizeof(ln), "[B] ARG B: %u", (unsigned)sp->b);
        text_draw(g_body, pop.x + 14.0f, pop.y + 90.0f, 11.0f, pal->ink, 1.0f, ln);
        snprintf(ln, sizeof(ln), "[G] TAG: %s%s", (sp->flags & PFLAG_NOT) ? "NOT " : "", rule_tag_name(sp->tag));
        text_draw(g_body, pop.x + 14.0f, pop.y + 114.0f, 11.0f, pal->ink, 1.0f, ln);
        text_draw(g_body, pop.x + 14.0f, pop.y + 138.0f, 10.5f, pal->ink, 0.85f, "[V] DUP  [X] DEL  [P] BP");
        text_draw(g_body, pop.x + 14.0f, pop.y + 162.0f, 10.5f, pal->ink, 0.85f, "[W/S] NOT  [J] WIRE TARGET");
    }

    /* Loom control buttons (Run / Step / +Add / Undo / Redo / Reset) */
    const Rect *btns[6] = { &lay.btn_run, &lay.btn_step, &lay.btn_add_patch, &lay.btn_undo, &lay.btn_redo, &lay.btn_reset };
    const char *blbl[6] = { "RUN / CHK", "STEP", "+ PATCH", "UNDO", "REDO", "RESET" };
    for (int i = 0; i < 6; ++i) {
        emit_rect_b(dl, btns[i]->x, btns[i]->y, btns[i]->w, btns[i]->h, 8.0f, 1.4f,
                    i == 0 ? rgba(0x28A971u, 0.94f) : rgba(pal->panel_bg, 0.95f),
                    i == 0 ? rgba(0x1B7A50u, 1.0f) : rgba(pal->panel_border, 1.0f));
        text_draw_center(g_bold, btns[i]->x + btns[i]->w * 0.5f, btns[i]->y + 15.0f, 10.5f,
                         i == 0 ? 0xFFFDF8u : pal->ink, 1.0f, blbl[i]);
    }

    /* Editor brush hint */
    if (app->mode == MODE_EDITOR) {
        char eb[80];
        snprintf(eb, sizeof(eb), "BRUSH: %s  ([ / ] CYCLE  |  CLICK BOARD TO PAINT  |  V VALIDATE & SEED)",
                 board_tile_name((TileKind)app->editor_brush));
        text_draw_center(g_bold, bb.x + bb.w * 0.5f, bb.y - 16.0f, 11.0f, pal->ink, 0.95f, eb);
    }

    /* Particles */
    for (uint32_t i = 0u; i < app->particle_count; ++i) {
        const Particle *pt = &app->particles[i];
        float a = pt->life / (pt->max_life > 0.001f ? pt->max_life : 1.0f);
        float sz = pt->size * (0.4f + 0.6f * a);
        emit_rect(dl, pt->x - sz * 0.5f, pt->y - sz * 0.5f, sz, sz, sz * 0.3f, (Col){ pt->r, pt->g, pt->b, a });
    }

    /* Toast feedback pill */
    if (app->toast_t > 0.0f && app->toast[0]) {
        float tw = text_measure(g_bold, app->toast, 12.0f) + 28.0f;
        float tx = (w - tw) * 0.5f;
        float ty = 78.0f;
        emit_rect_b(dl, tx, ty, tw, 30.0f, 15.0f, 1.5f, rgba(0x1E293Bu, 0.92f), rgba(pal->accent, 0.9f));
        text_draw_center(g_bold, w * 0.5f, ty + 15.0f, 11.5f, 0xFFFDF8u, 1.0f, app->toast);
    }

    /* Footer controls */
    text_draw_center(g_body, w * 0.5f, h - 22.0f, 11.5f, pal->ink, 0.85f,
                     "WASD Move  |  Drag/Click Patch Swap/Edit  |  Z Undo  Y Redo  R Reset  H Hint  F1-F7 Modes  M SFX  Esc Quit");
}

int main(int argc, char **argv) {
    const char *shot_path = NULL;
    uint32_t width = 1280u, height = 720u;
    uint32_t frame_limit = 0u;
    uint32_t start_level = 0u;
    const char *start_mode = NULL;
    bool validate = true;
    bool demo_patch = false;

    for (int a = 1; a < argc; ++a) {
        if (!strcmp(argv[a], "--shot") && a + 1 < argc)          shot_path   = argv[++a];
        else if (!strcmp(argv[a], "--width") && a + 1 < argc)    width       = (uint32_t)atoi(argv[++a]);
        else if (!strcmp(argv[a], "--height") && a + 1 < argc)   height      = (uint32_t)atoi(argv[++a]);
        else if (!strcmp(argv[a], "--frames") && a + 1 < argc)   frame_limit = (uint32_t)atoi(argv[++a]);
        else if (!strcmp(argv[a], "--level") && a + 1 < argc)    start_level = (uint32_t)atoi(argv[++a]);
        else if (!strcmp(argv[a], "--mode") && a + 1 < argc)     start_mode  = argv[++a];
        else if (!strcmp(argv[a], "--validate") && a + 1 < argc) validate    = atoi(argv[++a]) != 0;
        else if (!strcmp(argv[a], "--demo"))                     demo_patch  = true;
    }
    if (!frame_limit) frame_limit = shot_path ? 4u : UINT32_MAX;

    Gpu *g = gpu_create(&(GpuDesc){
        .name              = "patch_game",
        .width             = width,
        .height            = height,
        .enable_validation = validate,
        .vsync             = true,
    });
    Platform *win = platform_create(&(PlatformDesc){
        .title    = "PATCH — Patchwork Loom",
        .width    = width,
        .height   = height,
        .headless = shot_path != NULL,
    });
    MuInputState *input = platform_input(win);
    if (!shot_path) gpu_set_surface(g, platform_create_surface(win, gpu_raw_instance(g)));

    ShaderId bg_vs = shader_load(g, &(ShaderDesc){ .path = "shaders/main.slang", .entry = "bg_vs", .stage = STAGE_VERTEX });
    ShaderId bg_fs = shader_load(g, &(ShaderDesc){ .path = "shaders/main.slang", .entry = "bg_fs", .stage = STAGE_FRAGMENT });
    ShaderId ui_vs = shader_load(g, &(ShaderDesc){ .path = "shaders/main.slang", .entry = "ui_vs", .stage = STAGE_VERTEX });
    ShaderId ui_fs = shader_load(g, &(ShaderDesc){ .path = "shaders/main.slang", .entry = "ui_fs", .stage = STAGE_FRAGMENT });
    Pipe bg_pipe = pipe_create(g, &(PipeDesc){ .name = "bg", .vertex = bg_vs, .fragment = bg_fs });
    Pipe ui_pipe = pipe_create(g, &(PipeDesc){ .name = "ui", .vertex = ui_vs, .fragment = ui_fs });

    DrawState bg_state = {
        .samples = 1u, .blend = BLEND_OPAQUE, .depth_compare = CMP_ALWAYS,
        .depth_write = 0u, .cull = CULL_NONE, .topology = TOPO_TRI, .write_mask = 0xffffu,
    };
    DrawState ui_state = {
        .samples = 1u, .blend = BLEND_ALPHA, .depth_compare = CMP_ALWAYS,
        .depth_write = 0u, .cull = CULL_NONE, .topology = TOPO_TRI, .write_mask = 0xffffu,
    };

    Image shot_img = IMAGE_NIL;
    if (shot_path) {
        shot_img = image_create(g, &(ImageDesc){
            .name = "shot", .format = FMT_RGBA8_UNORM, .usage = IMG_ATTACH | IMG_XFER_SRC,
        });
    }

    Fg *fg = fg_create(g);
    g_bold = text_create(g, &(TextDesc){
        .ttf_path = "/usr/share/fonts/noto/NotoSans-Bold.ttf",
        .shader_path = "shaders/text.slang", .atlas_px = 48.0f, .atlas_size = 512u,
    });
    if (!g_bold) g_bold = text_create(g, NULL);
    g_body = text_create(g, &(TextDesc){
        .ttf_path = "/usr/share/fonts/noto/NotoSans-Medium.ttf",
        .shader_path = "shaders/text.slang", .atlas_px = 44.0f, .atlas_size = 512u,
    });
    if (!g_body) g_body = g_bold;

    g_sfx = sfx_create(shot_path != NULL);

    AppState app;
    app_init(&app, 42u);
    char save_path[512];
    progress_path(save_path, sizeof(save_path));
    if (!shot_path && save_path[0]) {
        progress_load_file(&app.progress, save_path);
        progress_daily_checkin(&app.progress, (int64_t)time(NULL));
        sfx_set_sfx_volume(g_sfx, app.progress.opts.sfx_volume);
        sfx_set_music_volume(g_sfx, app.progress.opts.music_volume);
    }
    if (start_level > 0u) app_load_level(&app, (uint8_t)(start_level % PATCH_TOTAL_CORE));
    if (start_mode) {
        if (!strcmp(start_mode, "quilt")) app_set_mode(&app, MODE_QUILT);
        else if (!strcmp(start_mode, "book")) app_set_mode(&app, MODE_STITCHBOOK);
        else if (!strcmp(start_mode, "modes")) app_set_mode(&app, MODE_MODES);
        else if (!strcmp(start_mode, "loom")) app_start_sandbox(&app, 0u);
        else if (!strcmp(start_mode, "edit")) app_set_mode(&app, MODE_EDITOR);
        else if (!strcmp(start_mode, "opts")) app_set_mode(&app, MODE_SETTINGS);
    }
    if (demo_patch && app.level_idx == 0u) {
        app_swap_rules(&app, 1u, 2u);
        app_turn(&app, 1, 0);
        app_turn(&app, 1, 0);
    }

    uint16_t prev_stars = progress_total_stars(&app.progress);
    uint8_t prev_ch = app.chapter;
    uint8_t *pixels = NULL;

    for (uint32_t f = 0u; f < frame_limit && platform_poll(win); ++f) {
        uint32_t ww = width, wh = height;
        if (!shot_path) {
            if (mu_input_key_pressed(input, MU_KEY_ESCAPE)) break;
            platform_size(win, &ww, &wh);
            gpu_resize(g, ww, wh);
            float fw = (float)(ww ? ww : 1u);
            float fh = (float)(wh ? wh : 1u);

            if (mu_input_key_pressed(input, MU_KEY_M)) sfx_set_muted(g_sfx, !sfx_is_muted(g_sfx));
            for (int mk = 0; mk < (int)MODE_COUNT; ++mk) {
                if (mu_input_key_pressed(input, (MuKey)(MU_KEY_F1 + mk))) app_set_mode(&app, (AppMode)mk);
            }

            if (app.mode == MODE_QUILT && mu_input_key_pressed(input, MU_KEY_O)) {
                app.progress.pip_outfit = (uint8_t)((app.progress.pip_outfit + 1u) % PROG_MAX_OUTFITS);
            } else if (app.mode == MODE_STITCHBOOK) {
                if (mu_input_key_pressed(input, MU_KEY_T)) { app.book_tab = (uint8_t)((app.book_tab + 1u) % 3u); app.book_cursor = 0u; app.book_scroll = 0u; }
                if (mu_input_key_pressed(input, MU_KEY_D) || mu_input_key_pressed(input, MU_KEY_RIGHT)) app.book_cursor++;
                if ((mu_input_key_pressed(input, MU_KEY_A) || mu_input_key_pressed(input, MU_KEY_LEFT)) && app.book_cursor > 0u) app.book_cursor--;
            } else if (app.mode == MODE_MODES) {
                if (mu_input_key_pressed(input, MU_KEY_1)) app_start_endless(&app, app.rng_state);
                if (mu_input_key_pressed(input, MU_KEY_2)) app_start_daily(&app, (int64_t)time(NULL));
                if (mu_input_key_pressed(input, MU_KEY_3)) app_start_showcase(&app, 0u);
                if (mu_input_key_pressed(input, MU_KEY_4)) app_start_showcase(&app, 1u);
                if (mu_input_key_pressed(input, MU_KEY_5)) app_start_showcase(&app, 2u);
                if (mu_input_key_pressed(input, MU_KEY_6)) app_start_showcase(&app, 3u);
                if (mu_input_key_pressed(input, MU_KEY_7)) app_start_showcase(&app, 4u);
                if (mu_input_key_pressed(input, MU_KEY_8)) app_start_gauntlet(&app, GAUNTLET_TURING);
                if (mu_input_key_pressed(input, MU_KEY_9)) app_start_sandbox(&app, 0u);
            } else if (app.mode == MODE_SETTINGS) {
                if (mu_input_key_pressed(input, MU_KEY_1)) app.progress.opts.colorblind_mode ^= 1u;
                if (mu_input_key_pressed(input, MU_KEY_2)) app.progress.opts.reduced_motion ^= 1u;
                if (mu_input_key_pressed(input, MU_KEY_3)) app.progress.opts.high_contrast ^= 1u;
                if (mu_input_key_pressed(input, MU_KEY_4)) app.progress.opts.left_handed ^= 1u;
                if (mu_input_key_pressed(input, MU_KEY_5)) app.progress.opts.simple_mode ^= 1u;
                if (mu_input_key_pressed(input, MU_KEY_6)) app.theory_mode = !app.theory_mode;
                if (mu_input_key_pressed(input, MU_KEY_7)) {
                    app.progress.opts.sfx_volume = fmodf(app.progress.opts.sfx_volume + 0.2f, 1.1f);
                    sfx_set_sfx_volume(g_sfx, app.progress.opts.sfx_volume);
                }
                if (mu_input_key_pressed(input, MU_KEY_8)) {
                    app.progress.opts.music_volume = fmodf(app.progress.opts.music_volume + 0.2f, 1.1f);
                    sfx_set_music_volume(g_sfx, app.progress.opts.music_volume);
                }
            } else {
                if (mu_input_key_pressed(input, MU_KEY_W) || mu_input_key_pressed(input, MU_KEY_UP))    app_turn(&app,  0, -1);
                if (mu_input_key_pressed(input, MU_KEY_S) || mu_input_key_pressed(input, MU_KEY_DOWN))  app_turn(&app,  0,  1);
                if (mu_input_key_pressed(input, MU_KEY_A) || mu_input_key_pressed(input, MU_KEY_LEFT))  app_turn(&app, -1,  0);
                if (mu_input_key_pressed(input, MU_KEY_D) || mu_input_key_pressed(input, MU_KEY_RIGHT)) app_turn(&app,  1,  0);

                if (mu_input_key_pressed(input, MU_KEY_Z) || mu_input_key_pressed(input, MU_KEY_BACKSPACE)) app_undo(&app);
                if (mu_input_key_pressed(input, MU_KEY_Y)) app_redo(&app);
                if (mu_input_key_pressed(input, MU_KEY_R)) app_reset_level(&app);
                if (mu_input_key_pressed(input, MU_KEY_H)) app_cycle_hint(&app);
                if (mu_input_key_pressed(input, MU_KEY_N) ||
                    (app.status == STATUS_WON && (mu_input_key_pressed(input, MU_KEY_ENTER) || mu_input_key_pressed(input, MU_KEY_SPACE)))) {
                    app_next_level(&app);
                }
                if (mu_input_key_pressed(input, MU_KEY_TAB)) {
                    app.selected_rule = (int8_t)((app.selected_rule + 1) % (int)(app.prog.num_patches ? app.prog.num_patches : 1u));
                }
                if (mu_input_key_pressed(input, MU_KEY_Q)) app_move_selected(&app, -1);
                if (mu_input_key_pressed(input, MU_KEY_E)) app_move_selected(&app,  1);

                if (app.selected_rule >= 0) {
                    if (mu_input_key_pressed(input, MU_KEY_O)) app_edit_patch_op(&app, (uint8_t)app.selected_rule, 1);
                    if (mu_input_key_pressed(input, MU_KEY_G)) app_edit_patch_tag(&app, (uint8_t)app.selected_rule, 1);
                    if (mu_input_key_pressed(input, MU_KEY_P)) app_toggle_patch_bp(&app, (uint8_t)app.selected_rule);
                    if (mu_input_key_pressed(input, MU_KEY_V)) app_duplicate_patch(&app, (uint8_t)app.selected_rule);
                    if (mu_input_key_pressed(input, MU_KEY_X)) app_delete_patch(&app, (uint8_t)app.selected_rule);
                    if (mu_input_key_pressed(input, MU_KEY_J)) app.pick_target_mode = !app.pick_target_mode;
                }
                if (app.mode == MODE_EDITOR) {
                    if (mu_input_key_pressed(input, MU_KEY_LEFT_BRACKET))  app.editor_brush = (uint8_t)((app.editor_brush + TILE_COUNT - 1u) % TILE_COUNT);
                    if (mu_input_key_pressed(input, MU_KEY_RIGHT_BRACKET)) app.editor_brush = (uint8_t)((app.editor_brush + 1u) % TILE_COUNT);
                    if (mu_input_key_pressed(input, MU_KEY_V)) {
                        char msg[76]; app_editor_validate(&app, msg, sizeof(msg));
                        snprintf(app.toast, sizeof(app.toast), "%s", msg); app.toast_t = 3.0f;
                    }
                }
                for (int k = 0; k < 9; ++k) {
                    if (mu_input_key_pressed(input, (MuKey)(MU_KEY_1 + k))) app_load_level(&app, (uint8_t)k);
                }
                if (mu_input_key_pressed(input, MU_KEY_0)) app_load_level(&app, 9u);
            }

            if (mu_input_mouse_pressed(input, MU_MOUSE_LEFT)) {
                Layout ml = app_compute_layout(&app, fw, fh);
                if (hit_rect(input->mouse_x, input->mouse_y, ml.btn_mute)) {
                    sfx_set_muted(g_sfx, !sfx_is_muted(g_sfx));
                } else {
                    app_pointer_down(&app, input->mouse_x, input->mouse_y, fw, fh);
                }
            }
            if (mu_input_mouse_down(input, MU_MOUSE_LEFT) || input->mouse_dx != 0.0f || input->mouse_dy != 0.0f) {
                app_pointer_move(&app, input->mouse_x, input->mouse_y, fw, fh);
            }
            if (mu_input_mouse_released(input, MU_MOUSE_LEFT)) {
                app_pointer_up(&app, input->mouse_x, input->mouse_y, fw, fh);
            }

            if (app.chapter != prev_ch) {
                prev_ch = app.chapter;
                sfx_set_biome(g_sfx, app.chapter, chapter_def(app.chapter)->scale_root_midi, (uint32_t)app.rng_state);
            }
            if (app.sfx_pending) {
                sfx_play_mask(g_sfx, app.sfx_pending);
                app.sfx_pending = 0u;
            }
            uint16_t cur_stars = progress_total_stars(&app.progress);
            if (cur_stars != prev_stars) {
                prev_stars = cur_stars;
                sfx_set_intensity(g_sfx, fminf(1.0f, 0.30f + (float)cur_stars * 0.04f));
                if (save_path[0]) progress_save_file(&app.progress, save_path);
            }
        }

        float dt = shot_path ? (1.0f / 60.0f) : (input->dt > 0.0f && input->dt < 0.1f ? input->dt : (1.0f / 60.0f));
        app_step(&app, dt);

        if (!frame_begin(g)) { mu_sleep_ms(16); continue; }
        GpuInfo info = gpu_info(g);
        float fw = (float)(info.width ? info.width : 1u);
        float fh = (float)(info.height ? info.height : 1u);
        app.last_w = fw; app.last_h = fh;

        Range inst_r = arena_alloc(g, ARENA_TRANSIENT, MAX_INSTANCES * sizeof(Inst), 16u);
        Inst *dst = (Inst *)((uint8_t *)buffer_info(g, inst_r.buffer).mapped + inst_r.offset);
        uint64_t inst_addr = buffer_info(g, inst_r.buffer).address + inst_r.offset;

        DrawList dl = { .dst = dst, .count = 0u, .cap = MAX_INSTANCES };
        text_begin(g_bold);
        if (g_body != g_bold) text_begin(g_body);
        build_scene(&dl, &app, fw, fh);

        PatchPush pc = {
            .instances = inst_addr, .screen_w = fw, .screen_h = fh,
            .time = app.elapsed_s, .count = dl.count,
        };

        bool capture = shot_path && (f + 1u == frame_limit);
        fg_begin(fg);
        FgImage fg_out = capture
            ? fg_import_ex(fg, shot_img, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, false)
            : fg_swapchain(fg, frame_image(g));

        FG_PASS(fg, p, .name = "patch", .pipe = bg_pipe,
                .colors = { rt_clear(fg_out, 0.92f, 0.89f, 0.84f, 1.0f) },
                .has_side_effects = true) {
            set_state(p, bg_state);
            draw_push(p, pc, 3u, 1u);
            if (dl.count > 0u) {
                bind_pipe(p, ui_pipe);
                set_state(p, ui_state);
                draw_push(p, pc, 6u, dl.count);
            }
            text_flush(g_bold, g, p, fw, fh);
            if (g_body != g_bold) text_flush(g_body, g, p, fw, fh);
        }

        if (!fg_execute(fg, NULL)) {
            fprintf(stderr, "fg_execute failed: %s\n", gpu_error(g));
            frame_end(g);
            break;
        }
        frame_end(g);

        if (capture) {
            size_t bytes = (size_t)info.width * (size_t)info.height * 4u;
            pixels = (uint8_t *)realloc(pixels, bytes);
            Readback *rb = readback_image(g, SUB(shot_img), (DataSpan){ pixels, (uint32_t)bytes });
            readback_ready(g, rb, true);
            readback_release(g, rb);
            stbi_write_png(shot_path, (int)info.width, (int)info.height, 4, pixels, (int)info.width * 4);
            printf("wrote %s (%ux%u, %u instances)\n", shot_path, info.width, info.height, dl.count);
        }
    }

    gpu_wait_idle(g);
    app_shutdown(&app);
    free(pixels);
    sfx_destroy(g_sfx);
    g_sfx = NULL;
    if (g_body && g_body != g_bold) text_destroy(g, g_body);
    text_destroy(g, g_bold);
    g_bold = g_body = NULL;
    fg_destroy(fg);
    pipe_destroy(g, ui_pipe);
    pipe_destroy(g, bg_pipe);
    if (HANDLE_VALID(shot_img)) image_destroy(g, shot_img);
    gpu_destroy(g);
    platform_destroy(win);
    return 0;
}
