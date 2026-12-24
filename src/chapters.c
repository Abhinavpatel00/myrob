#include "chapters.h"
#include "mu/mu_color.h"

static const ChapterDef k_chapters[PATCH_NUM_CHAPTERS] = {
    { 0u, "THE THIMBLE",    "MOVE / SPIKE / GOAL",           "PIP WAKES IN A WARM LINEN BOX",          "FIRST STITCH",        60u,
      { 0xF6F1E6u, 0xE7DFCEu, 0xE2D7C3u, 0xD5C7B0u, 0xF4B942u, 0xE85D4Au, 0xFAF6EEu, 0xD6CCBAu, 0x2B303Au, 0xFFF4D6u, 0u } },
    { 1u, "BUTTON MEADOW",  "DOOR / BELT / BOX / TWICE",     "FELT FLOWERS & BRASS BUTTONS",           "MEADOW GATE",         62u,
      { 0xECF5E6u, 0xD4E6CBu, 0xBFD8B5u, 0xA4C698u, 0xF6C667u, 0x28A971u, 0xF8FBF5u, 0xC1D4B8u, 0x243328u, 0xF9C6D2u, 1u } },
    { 2u, "SPOOL HARBOR",   "CACHE / SKIP / NOP / PLATES",   "TEAL YARN WAVES & PAPER LANTERNS",       "HARBOR LATCH",        64u,
      { 0xE3F2F2u, 0xC7E2E3u, 0xA9CFD3u, 0x89BBC2u, 0xF59E0Bu, 0x2A9D8Fu, 0xF4FAFAu, 0xB4D3D6u, 0x1E3538u, 0xFFE5A3u, 2u } },
    { 3u, "VELVET VAULT",   "WAIT / KEYS / TOGGLE / BURN",   "PLUM VELVET & GOLD THREADS",             "LOCKED KEEPER",       57u,
      { 0xF0E6F2u, 0xDCCBE0u, 0xC8B1CEu, 0xB095B8u, 0xF5B700u, 0x9333EAu, 0xFAF5FBu, 0xCBB5D3u, 0x2E1F36u, 0xFDE68Au, 3u } },
    { 4u, "RIBBON PEAKS",   "PORTAL / ICE / SWAP / ROTATE",  "AURORA OVER FROSTED RIBBONS",            "TWIN PEAKS",          67u,
      { 0xE4F1FCu, 0xC6E0F7u, 0xA4CCEEu, 0x7FB4E0u, 0x67E8F9u, 0x3B82F6u, 0xF4F9FFu, 0xB2CEE8u, 0x1A2E44u, 0xFFFFFFu, 4u } },
    { 5u, "PIN CUSHION",    "JMP / IF / JZ / HALT / TAGS",   "CORAL CUSHIONS & GLOWING WIRES",         "THE GATEKEEPER",      65u,
      { 0xFCEBE8u, 0xF5D2CCu, 0xEBB6ADu, 0xDF988Du, 0xFB7185u, 0xE11D48u, 0xFFF7F5u, 0xE5BEB7u, 0x3B1F22u, 0xFECDD3u, 5u } },
    { 6u, "LOOM LABS",      "REGS / ALU / LOOP / TAPE",      "INDIGO THREADS HUM WITH LOGIC",          "FIB-O'-LANTERN",      59u,
      { 0xE6E9FAu, 0xCCD2F2u, 0xABB4E4u, 0x8995D6u, 0x818CF8u, 0x4F46E5u, 0xF6F7FFu, 0xBBC3EAu, 0x1F2347u, 0xC7D2FEu, 6u } },
    { 7u, "THE ARCHIVE",    "PEEK / POKE / STACK / CALL",    "PARCHMENT PAGES & BRASS SEALS",          "STACKED!",            60u,
      { 0xF4ECE0u, 0xE4D5BEu, 0xD4BFA0u, 0xC1A782u, 0xD97706u, 0xB45309u, 0xFCF8F1u, 0xD3C1A6u, 0x38281Au, 0xFDE68Au, 7u } },
    { 8u, "CLOCKWORK QUILT","QUILTS / MUL / BITWISE / TIME", "COPPER GEARS UNDER MIDNIGHT BLUE",       "FOUR CORNERS QUILT",  55u,
      { 0x1E293Bu, 0x172030u, 0x263449u, 0x334155u, 0xF59E0Bu, 0xF97316u, 0x273447u, 0x475569u, 0xF1F5F9u, 0xFDBA74u, 8u } },
    { 9u, "STAR LOOM",      "DEBUG / OPTIMIZE / THEORY",     "NIGHT SKY PATCHWORK OF INFINITY",        "THE BUSY BEAVER",     69u,
      { 0x16162Au, 0x111122u, 0x232345u, 0x312E59u, 0xFDE047u, 0xC084FCu, 0x1F1E38u, 0x4C4678u, 0xF5F3FFu, 0xFEF08Au, 9u } },
};

const ChapterDef *chapter_def(uint8_t chapter) {
    if (chapter >= PATCH_NUM_CHAPTERS) chapter = 0u;
    return &k_chapters[chapter];
}

const BiomePalette *chapter_palette(uint8_t chapter) {
    return &chapter_def(chapter)->pal;
}

uint8_t chapter_unlock_stars(uint8_t chapter) {
    /* Soft chapter gates (~40% stars of prior content, super welcoming!). */
    if (chapter <= 1u) return 0u;
    return (uint8_t)((chapter - 1u) * 3u);
}

uint32_t chapter_accent_cb(uint32_t hex, bool colorblind) {
    if (!colorblind) return hex;
    float r = (float)((hex >> 16) & 0xFFu) / 255.0f;
    float g = (float)((hex >>  8) & 0xFFu) / 255.0f;
    float b = (float)( hex        & 0xFFu) / 255.0f;
    float in[3] = { mu_srgb_to_linear_f(r), mu_srgb_to_linear_f(g), mu_srgb_to_linear_f(b) };
    float lab[3];
    mu_lin_to_oklab(in, lab);
    /* Shift red/green confusion band toward distinct orange/blue OkLab poles. */
    if (lab[1] > 0.08f && lab[2] > -0.02f) { lab[1] *= 0.65f; lab[2] += 0.10f; }
    else if (lab[1] < -0.06f) { lab[1] *= 0.45f; lab[2] -= 0.10f; }
    float rgb_l[3];
    /* Simple safe high-contrast fallback via HSV hue shift for portability. */
    float srgb[3] = { r, g, b };
    if (r > g * 1.25f && r > b * 1.25f) { srgb[0] = 0.90f; srgb[1] = 0.62f; srgb[2] = 0.00f; } /* Okabe-Ito orange */
    else if (g > r * 1.2f && g > b * 1.05f) { srgb[0] = 0.00f; srgb[1] = 0.45f; srgb[2] = 0.70f; } /* Okabe-Ito blue */
    (void)rgb_l;
    uint32_t R = (uint32_t)(srgb[0] * 255.0f + 0.5f);
    uint32_t G = (uint32_t)(srgb[1] * 255.0f + 0.5f);
    uint32_t B = (uint32_t)(srgb[2] * 255.0f + 0.5f);
    return (R << 16) | (G << 8) | B;
}
