/* SPDX-License-Identifier: GPL-3.0-only */
/* The Blob. It is the sound. It floats in the middle of a small sad room, a rainy window behind it,
 * and everything you turn happens to it:
 *
 *   BODY   its outline is the wavetable (Table, Position) wrapped round it, wobbling with the live
 *          output; Detune is a ghost of itself, drifting apart; Sub makes it heavier
 *   EYES   Cutoff is how open they are (closed: stoned); Resonance shrinks the pupils until they glow,
 *          then lasers; the mod envelope lifts the eyebrows on every note
 *   MOUTH  the amp envelope: it opens with each note, stays at the sustain, closes with the release
 *          (a long one is a yawn)
 *   VIBE   the LFO: it sways, bobs, bounces, nods or twitches, at the rate, as far as the depth
 *   TEARS  the delay: one tear an echo, the next one smaller, falling as far apart as the echoes are;
 *          they pool on the floor. Chorus: more of it, out of step, around it
 *   WALLS  the reverb: waves from it hit the room's walls and come back (the walls flare where they
 *          land); a bigger room pushes the walls out and the blob gets smaller in it, then the void;
 *          Fry deep-fries it
 *   DECK   the drums: a cassette in the corner, the style on its label, reels turning at the tempo.
 *          Kicks squash it, snares make it blink, hats are rain on the window
 *   VOICES each extra note held is a small blob next to it; a stolen voice gets yeeted
 *   CLIPS  it catches fire and says nothing (this is fine)
 *   IDLE   it falls asleep; much later it wakes up and stares at you
 *
 * Under it, while you work on a part, that part's schematic: the classic drawing of it (the envelope's
 * shape, the LFO's wave, the filter's curve, the wavetable's frames, the echoes, the room's tail, the
 * drum grid), live, with each knob's name over its meter. Warm colours mean something is happening.
 *
 * Part of the unity build (ui.c includes it after px.c). Reads proj, ui, sy_tel; writes only pixels
 * and its own animation state. */

static struct {
    uint32_t last_ms;
    float t, dt;
    float vph[2];                                       /* the LFOs as drawn: their own phase once they are too fast to draw */
    float kick, snare, bass, hat;                       /* pulses, 1 on a hit, falling */
    uint32_t kick_n, snare_n, hat_n, bass_n, notes, steals, clips;
    uint8_t gates;
    float fire, blink, blink_due, shrug, tape_anim, pancake, sleep, stare, reel;
    int8_t tape_shown, tape_dir;
    float puddle, ripple, panel, panel_h, wall_flash, echo_flash;   /* (panel_h: the drawer's height now: the wavetables' pages taller) */
    struct { float x, y, vy, vx, s; uint8_t on; } tear[24];
    struct { float due, s; uint8_t on, side; } echo[10];
    struct { float r, a, dir; uint8_t on; } wave[6];
    struct { float x, y, vx, vy, life, spin; uint8_t kind, on; } p[48];
    float rain_x[30], rain_y[30];
    float zoom, focus;
    float lang, lang_to;
    float lean, wob;                                    /* the LFO's: the body's tilt, the lumps' wobble */
    float drip_x[24], drip_y[24], drip_v[24], drip_g[24];   /* the text dripping down the side walls */
    float vamt;                                         /* how big the LFO's dance is now (notes: big; idle: small) */                                /* the light's angle round it (turns) and where it goes */
    uint32_t lnotes;                                  /* the camera: how close, on what (in radii from the centre) */
    float sigh_due;
    float pw[PU_N];                                     /* each punch, how much of it shows now (0..1) */
    float rep_t, last_ph;                               /* REPEAT / STUTTER: the moment it goes back to, the slice's last phase */
    int rep_n;                                          /* REPEAT: times round so far (its copies) */
    float eye_close, grey, grain;                       /* the punches' marks on the body: shut eyes, colour gone, dissolving */
    uint32_t rng;
} bs;

enum { PK_SPLASH, PK_FIRE, PK_ZZZ, PK_STEAM, PK_YEET, PK_PUFF, PK_SWEAT, PK_SPARK };

static inline uint32_t b_rnd(void)
{
    uint32_t x = bs.rng ? bs.rng : 0x9E3779B9u;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return bs.rng = x;
}
static inline float b_rf(void) { return (float)(b_rnd() >> 8) * (1.0f / 16777216.0f); }
static inline float b_rs(void) { return b_rf() * 2.0f - 1.0f; }
static inline float pn_knob(int p) { return (float)(proj.par[p] - sy_param_info(p)->lo) /
                                            (float)(sy_param_info(p)->hi - sy_param_info(p)->lo); }
static inline float mac(int p) { return (float)(proj.par[p] - 50) * 0.02f; }   /* a macro: -1 .. 1, 0 the sound as made */
/* a setting 0..1 as it sounds: the knob, and what the macros add to it (as the engine does: sy_render), so
 * the blob and its room show EYES, BITE, NERVES and ROOM as they show the knobs themselves */
static float pn(int p)
{
    float v = pn_knob(p);
    const float me = mac(P_MEYES), mb = mac(P_MBITE), mn = mac(P_MNERVE), mr = mac(P_MROOM);
    const float mbu = mb > 0.0f ? mb : 0.0f, mnu = mn > 0.0f ? mn : 0.0f, mru = mr > 0.0f ? mr : 0.0f;
    switch (p) {
    case P_CUTOFF: v += (me < 0.0f ? me * mm_maxf(v - 0.32f, 0.0f) : me * (1.0f - v)) + mbu * 0.09f; break;   /* (a low-pass's; near enough for the rest) */
    case P_RESO: v += (me > 0.0f ? me : 0.0f) * 0.25f; break;
    case P_DRIVE: v = v * (mb < 0.0f ? 1.0f + mb : 1.0f) + mbu * 0.9f; break;
    case P_FRY: v = v * (mb < 0.0f ? 1.0f + mb : 1.0f) + mbu * 0.6f; break;
    case P_LFODEPTH: case P_LFO2DEPTH: v = v * (mn < 0.0f ? 1.0f + mn : 1.0f) + mnu * 0.7f * (1.0f - v); break;
    case P_REVERB: v = v * (mr < 0.0f ? 1.0f + mr : 1.0f) + mru * 0.65f; break;
    case P_DELAY: v = v * (mr < 0.0f ? 1.0f + mr : 1.0f) + mru * 0.45f; break;
    case P_CHORUS: v = v * (mr < 0.0f ? 1.0f + mr : 1.0f) + mru * 0.3f; break;
    case P_FEEDBACK: v += mru * 0.25f; break;
    default: return v;
    }
    return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v;
}
/* the room as it looks: its Size, and ROOM (the macro) on top, so ROOM shows while nothing rings out (its
 * reverb only shows on a sound): up, the walls go out and the blob is smaller in it; down, they close in */
static float room_seen(void) { return mm_clampf(pn(P_SIZE) + 0.3f * mac(P_MROOM), 0.0f, 1.0f); }
static inline float approach(float v, float to, float k) { return v + (to - v) * (k > 1.0f ? 1.0f : k); }
static inline float lerpf(float a, float b, float t) { return a + (b - a) * t; }

static void spawn(uint8_t kind, float x, float y, float vx, float vy, float life)
{
    int i;
    for (i = 0; i < 48; i++)
        if (!bs.p[i].on) {
            bs.p[i].on = 1;
            bs.p[i].kind = kind;
            bs.p[i].x = x;
            bs.p[i].y = y;
            bs.p[i].vx = vx;
            bs.p[i].vy = vy;
            bs.p[i].life = life;
            bs.p[i].spin = b_rf();
            return;
        }
}

/* behind the drawer's glass: each colour a darker one */
static const uint8_t GLASS[PC_N] = {
    [PC_BG0] = PC_BG0, [PC_BG1] = PC_BG0, [PC_BG2] = PC_BG1, [PC_RAIN] = PC_BG2, [PC_RAIN2] = PC_RAIN,
    [PC_WALL] = PC_BG1, [PC_WALL2] = PC_BG2, [PC_BLOB0] = PC_BLOBD, [PC_BLOB1] = PC_BLOB0, [PC_BLOB2] = PC_BLOBM,
    [PC_BLOB3] = PC_BLOB0, [PC_EYE] = PC_DIM, [PC_PUPIL] = PC_BG0, [PC_TEAR] = PC_RAIN, [PC_TEAR2] = PC_RAIN,
    [PC_MOUTH] = PC_BG0, [PC_TONGUE] = PC_EMBER, [PC_LAMP] = PC_LAMP2, [PC_LAMP2] = PC_EMBER, [PC_FIRE] = PC_EMBER,
    [PC_FIRE2] = PC_LAMP2, [PC_LASER] = PC_EMBER, [PC_FRY] = PC_EMBER, [PC_CRUST] = PC_FRY, [PC_WHITE] = PC_DIM,
    [PC_DIM] = PC_BG2, [PC_TAPE] = PC_TAPE2, [PC_TAPE2] = PC_BG1, [PC_XP] = PC_BG2, [PC_GHOST] = PC_BG2,
    [PC_PINK] = PC_EMBER, [PC_BLACK] = PC_BLACK, [PC_ORANGE] = PC_EMBER, [PC_RED] = PC_EMBER, [PC_AMBER] = PC_LAMP2,
    [PC_CORAL] = PC_EMBER, [PC_EMBER] = PC_BG1, [PC_PANEL] = PC_PANEL, [PC_GRID] = PC_BG1, [PC_BLOBD] = PC_BG0,
    [PC_BLOBM] = PC_BLOBD, [PC_SPEC] = PC_BLOB0, [PC_EYE2] = PC_BG2, [PC_SHEEN] = PC_BG1,
    [PC_SMOKE] = PC_BLACK, [PC_SMOKE2] = PC_SMOKE, [PC_SPOOL] = PC_BG0,
    [PC_COOLW] = PC_BG0, [PC_WARMW] = PC_BG0, [PC_WARMW2] = PC_BG1,
};

/* a colour seen in the puddle: much darker, a little bluer (the nearest of the palette; built at start) */
static uint8_t WET[PC_N];
static void wet_init(void)
{
    int i, j;
    for (i = 0; i < PC_N; i++) {
        const uint16_t v = PX_PAL[i];
        const int r = (int)((v >> 11) << 3) * 50 / 100, g = (int)(((v >> 5) & 63u) << 2) * 54 / 100 + 3,
                  b = (int)((v & 31u) << 3) * 60 / 100 + 8;
        int best = PC_BG0, bd = 1 << 30;
        for (j = 0; j < PC_N; j++) {
            const uint16_t w = PX_PAL[j];
            const int dr = (int)((w >> 11) << 3) - r, dg = (int)(((w >> 5) & 63u) << 2) - g, db = (int)((w & 31u) << 3) - b;
            const int d = 3 * dr * dr + 4 * dg * dg + 2 * db * db;
            if (d < bd) {
                bd = d;
                best = j;
            }
        }
        WET[i] = (uint8_t)best;
    }
}

static int tape_up(void) { return sy_tel.drums_on || sy_tel.rec || ui.page == PG_DECK || ui.page == PG_LOOP || bs.tape_anim > 0.0f; }

static void blob_init(void)
{
    int i;
    memset(&bs, 0, sizeof bs);
    bs.rng = 0x1234567u;
    wet_init();
    for (i = 0; i < 30; i++) {
        bs.rain_x[i] = b_rf();
        bs.rain_y[i] = b_rf();
    }
    bs.tape_shown = (int8_t)proj.par[P_STYLE];
    bs.tape_dir = 1;
    bs.kick_n = sy_tel.kick_n;
    bs.snare_n = sy_tel.snare_n;
    bs.hat_n = sy_tel.hat_n;
    bs.bass_n = sy_tel.bass_n;
    bs.notes = sy_tel.notes;
    bs.steals = sy_tel.steals;
    bs.clips = sy_tel.clips;
    bs.blink_due = 3.0f;
    bs.panel = ui.panel ? 1.0f : 0.0f;
    bs.lang = bs.lang_to = 0.13f;                        /* low and to the right, to begin */
    bs.lnotes = sy_tel.notes;
}

/* ------------------------------------------------------------ geometry --- */
typedef struct {
    float cx, cy, r;                                    /* the blob: centre, radius */
    float face_dy;                                      /* the nod */
    float ab;                                           /* the room's area ends here (the whole screen: the drawer is see-through) */
    float drawer;                                       /* the drawer's top (PX_H: closed) */
    float rcx, rcy;                                     /* where the blob floats */
    float vy;                                           /* the back wall's middle: above it (we look down into the room) */
    float bw, bh;                                       /* the back wall's half width, half height */
    float floor;                                        /* the floor under the blob */
    float pool, pcx;                                    /* the puddle: still, on the floor in front (it doesn't bob) */
} geo_t;

/* ------------------------------------------------------------ the room --- */
/* Text, dripping down the side walls: tiny broken pieces of the font, one step off the wall's colour,
 * sliding down. Texture more than writing; cold on the left, warm on the right. */
static float side_lx[PX_H], side_rx[PX_H];
#define NDRIP 24
static void drips_move(void)
{
    int i;
    for (i = 0; i < NDRIP; i++) {
        bs.drip_y[i] += bs.dt * bs.drip_v[i];
        bs.drip_g[i] += bs.dt * 2.5f;                    /* (the pieces flicker to other pieces) */
        if (bs.drip_y[i] > (float)PX_H + 24.0f || bs.drip_v[i] <= 0.0f) {
            const int left = i & 1;
            bs.drip_x[i] = left ? 1.0f + b_rf() * 16.0f : (float)PX_W - 5.0f - b_rf() * 16.0f;
            bs.drip_y[i] = bs.drip_v[i] <= 0.0f ? b_rf() * (float)PX_H : -b_rf() * 40.0f;   /* (at first: all over) */
            bs.drip_v[i] = 5.0f + b_rf() * 9.0f;
            bs.drip_g[i] = b_rf() * 40.0f;
        }
    }
}
static void draw_drips(void)
{
    int i, k;
    for (i = 0; i < NDRIP; i++) {
        const int left = i & 1;
        const int32_t x = (int32_t)bs.drip_x[i];
        for (k = 0; k < 8; k++) {                        /* a head and its trail, each a piece of a glyph */
            const int32_t y = (int32_t)bs.drip_y[i] - k * 4;
            const uint32_t gl = fontd((char)('A' + ((int)bs.drip_g[i] + k * 7 + i * 3) % 26));
            const int row = (int)(((uint32_t)i * 7u + (uint32_t)k * 3u) % 4u);   /* which 2 x 3 piece of it */
            const uint8_t c = k < 2 ? (left ? PC_RAIN : PC_WARMW2) : (left ? PC_WALL : PC_WARMW);
            int r, q;
            if (y < 0 || y >= PX_H)
                continue;
            for (r = 0; r < 3; r++)
                for (q = 0; q < 3; q++) {
                    const int32_t px = x + q, py = y + r;
                    if (py < 0 || py >= PX_H)
                        continue;
                    if (left ? (float)px >= side_lx[py] - 1.0f : (float)px < side_rx[py] + 1.0f)
                        continue;                        /* only on the walls */
                    if (k > 3 && px_dith(px, py, 2))     /* (the trail breaks up) */
                        continue;
                    if (gl >> ((5 - (row + r)) * 4 + (3 - q)) & 1u)
                        px_pset(px, py, c);
                }
        }
    }
}

static void draw_room(const geo_t *g)
{
    const float size = room_seen(), voidness = mm_clampf((size - 0.82f) / 0.18f, 0.0f, 1.0f);
    const int32_t ab = (int32_t)g->ab;
    const int32_t x0 = (int32_t)(g->rcx - g->bw), x1 = (int32_t)(g->rcx + g->bw);
    const int32_t y0 = (int32_t)(g->vy - g->bh), y1 = (int32_t)(g->vy + g->bh);
    const int32_t wx0 = x0 + 4, wx1 = x1 - 4, wy0 = y0 + 4, wy1 = y1 - 6;
    const int win = wx1 - wx0 > 8 && wy1 - wy0 > 6;
    int32_t x, y;
    /* the room in tones alone, no lines: the back wall lit grey-blue, the side walls darker toward
     * you, the ceiling dark, the floor taking the window's light */
    for (y = 0; y < ab; y++) {
        const float t_top = y < y0 ? (float)(y0 - y) / (float)(y0 > 0 ? y0 : 1) : 0.0f;
        const float t_bot = y > y1 ? (float)(y - y1) / (float)(ab - y1 > 0 ? ab - y1 : 1) : 0.0f;
        const float t = t_top > t_bot ? t_top : t_bot;
        const float lx = lerpf((float)x0, 0.0f, t), rx = lerpf((float)x1, (float)PX_W, t);
        for (x = 0; x < PX_W; x++) {
            uint8_t c;
            if ((float)x < lx || (float)x >= rx) {       /* a side wall: darker the nearer it is */
                const int left = (float)x < lx;
                const float near = left ? 1.0f - (float)x / (lx + 1.0f) : ((float)x - rx) / ((float)PX_W - rx + 1.0f);
                const float dv = px_dith4(x, y) + 0.5f;
                uint32_t hh = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u;
                float nz;
                hh = (hh ^ (hh >> 13)) * 1274126177u;
                hh ^= hh >> 16;
                nz = (float)(hh & 255u) / 255.0f;        /* (noise, not a grid: plaster) */
                c = dv > near * 1.07f ? PC_BG1 : PC_BG0;
                if (nz < (1.0f - near) * 0.58f)          /* left: cold from the window; right: the lamp's warmth */
                    c = left ? PC_COOLW : PC_WARMW;
            } else if (y < y0) {
                c = px_dith4(x, y) + 0.5f > t * 1.4f ? PC_BG1 : PC_BG0;   /* the ceiling */
            } else if (y > y1) {                         /* the floor: the window's light falls on it */
                const float wc = ((float)wx0 + (float)wx1) * 0.5f, ww = ((float)wx1 - (float)wx0) * 0.5f * (1.0f + t * 1.6f);
                const float lit = win ? mm_clampf(1.0f - mm_fabsf((float)x - wc) / (ww + 1.0f), 0.0f, 1.0f) * (1.0f - t * 0.8f) : 0.0f;
                c = px_dith4(x, y) + 0.5f < lit * 0.9f ? PC_SHEEN : px_dith4(x, y) + 0.5f > t ? PC_BG2 : PC_BG1;
            } else {                                     /* the back wall: lit in the middle, its edges fading */
                const float ex = mm_clampf(mm_minf((float)(x - x0), (float)(x1 - x)) / (g->bw * 0.45f + 1.0f), 0.0f, 1.0f);
                const float ey = mm_clampf(mm_minf((float)(y - y0), (float)(y1 - y)) / (g->bh * 0.4f + 1.0f), 0.0f, 1.0f);
                /* (only its lit middle grey-blue; toward its edges and its foot it goes to black) */
                const float v = ex * ey * (1.0f - 0.5f * (float)(y - y0) / (float)(y1 - y0 + 1)), d = px_dith4(x, y) + 0.5f;
                c = d < v * 0.75f ? PC_BG2 : d < 0.15f + v * 1.1f ? PC_BG1 : PC_BG0;
            }
            px_fb[y * PX_W + x] = c;
        }
        side_lx[y] = lx;                                 /* (for the drips: where the side walls are) */
        side_rx[y] = rx;
    }
    if (win) {                                           /* the window: rain outside, the lamp's glow */
        const float lx = (float)wx1 - 6.0f, ly = (float)wy0 + 4.0f;
        for (y = wy0; y < wy1; y++)
            for (x = wx0; x < wx1; x++) {
                const float dx = (float)x - lx, dy = (float)y - ly, d = dx * dx + dy * dy;
                /* no frame: the glass fades in over its last few pixels, and it is only a little darker */
                const int32_t de = mm_minf(mm_minf((float)(x - wx0), (float)(wx1 - 1 - x)), mm_minf((float)(y - wy0), (float)(wy1 - 1 - y)));
                const float alpha = mm_clampf(((float)de + 0.5f) / 4.0f, 0.0f, 1.0f);
                if (px_dith4(x, y) + 0.5f >= alpha)
                    continue;
                px_fb[y * PX_W + x] = px_dith4(x + 1, y) + 0.5f < 0.3f ? PC_BG0 : PC_BG1;
                if (d < 30.0f && px_dith4(x, y) + 0.5f < 0.7f - d / 40.0f)
                    px_fb[y * PX_W + x] = PC_LAMP2;
            }
        px_pset((int32_t)lx, (int32_t)ly, PC_LAMP);
        px_pset((int32_t)lx + 1, (int32_t)ly, PC_LAMP);
        for (x = 0; x < 30; x++) {
            const int32_t rx = wx0 + (int32_t)(bs.rain_x[x] * (float)(wx1 - wx0));
            const int32_t ry = wy0 + (int32_t)(bs.rain_y[x] * (float)(wy1 - wy0));
            if ((float)x < 30.0f * (0.15f + 0.6f * pn(P_GUNK) + 0.25f * bs.hat) && rx > wx0 && rx < wx1 && ry > wy0 && ry + 1 < wy1) {
                px_pset(rx, ry, PC_RAIN2);
                px_pset(rx - 1, ry + 1, PC_RAIN);
            }
        }
    }
    draw_drips();
    if (voidness > 0.0f) {                               /* past a certain size the room isn't there */
        const float lvl = voidness;
        int i;
        for (y = 0; y < ab; y++)
            for (x = 0; x < PX_W; x++)
                if (px_dith4(x, y) + 0.5f < lvl)
                    px_fb[y * PX_W + x] = PC_BG0;
        for (i = 0; i < 28; i++) {
            const int32_t sx = (int32_t)((i * 37 + 11) % PX_W), sy = (int32_t)((i * 53 + 7) % (ab > 4 ? ab - 2 : 2));
            if (((int)(bs.t * 2.0f) + i) % 7)
                px_pset(sx, sy, i % 5 == 0 ? PC_AMBER : i % 3 ? PC_DIM : PC_WHITE);
        }
    }
    if (voidness < 0.5f && PX_W - x1 > 24) {             /* the neon sign, right wall; its N keeps going out */
        const int n_on = ((int)(bs.t * 7.0f) % 23) > 3 && ((int)(bs.t * 3.0f) % 11) != 0;
        const int32_t sx = PX_W - 22, sy = y0 > 10 ? y0 : 10;
        px_text(sx, sy, "OPE", PC_CORAL);
        px_text(sx + 15, sy, "N", n_on ? PC_CORAL : PC_BG1);
    }
}

/* the reverb's waves: ripples on the floor, out to the walls and back (warm on the way back). Pixel rings: 2 x 2
 * blocks on a 2-pixel grid, unbroken, fading in steps of colour (not thinned out to dust) */
static void draw_waves(const geo_t *g)
{
    int i;
    for (i = 0; i < 6; i++) {
        const float rx = bs.wave[i].r, ry = bs.wave[i].r * 0.2f, a = bs.wave[i].a;
        const int back = bs.wave[i].dir < 0.0f;
        uint8_t c;
        int32_t lx = -999, ly = -999;
        int k, n;
        if (!bs.wave[i].on || a < 0.12f)
            continue;
        c = a > 0.55f ? (back ? PC_CORAL : PC_RAIN2) : a > 0.3f ? (back ? PC_EMBER : PC_RAIN) : PC_GRID;
        n = (int)(rx * 8.0f) + 16;                       /* (enough points: no gaps) */
        for (k = 0; k < n; k++) {
            const float t = (float)k / (float)n;
            const int32_t x = (int32_t)(g->cx + rx * mm_cosf(t * MM_TWO_PI)) & ~1,
                          y = (int32_t)(g->floor + ry * mm_sin_turns(t)) & ~1;
            if ((x == lx && y == ly) || y + 1 >= (int32_t)g->ab)
                continue;
            lx = x;
            ly = y;
            px_rect(x, y, 2, 2, c);
        }
    }
}

/* ------------------------------------------------------------ the blob --- */
#define NV 64
static float bvx[NV], bvy[NV];

static void body_shape(const geo_t *g, float squash_x, float squash_y, float r_scale, float lag)
{
    const float wt = sy_tel.wave_tbl;                  /* (an LFO across the tables: between two, both) */
    const int tbl = (int)wt < SY_NTABLE ? (int)wt : SY_NTABLE - 1;
    const float tf = tbl < SY_NTABLE - 1 ? wt - (float)tbl : 0.0f;
    const float pos = pn(P_POS), sub = pn(P_SUB), live = 0.14f + 0.1f * sy_tel.amp_env;
    int k;
    for (k = 0; k < NV; k++) {
        float th = (float)k / (float)NV, sh, sc, r, x, y;
        sh = sy_shape(tbl, pos, th + lag);
        if (tf > 0.01f)
            sh += (sy_shape(tbl + 1, pos, th + lag) - sh) * tf;
        sc = sy_tel.scope[k & (SY_SCOPE - 1)];
        sc = sc > 1.0f ? 1.0f : sc < -1.0f ? -1.0f : sc;
        /* lumps that drift (it is never a clean ball) */
        const float lump = 0.07f * mm_sin_turns(2.0f * th + bs.t * 0.021f) + 0.05f * mm_sin_turns(3.0f * th + 0.37f - bs.t * 0.013f) +
                           0.1f * bs.wob * mm_sin_turns(4.0f * th + 0.2f);   /* (the LFO wobbles them) */
        r = g->r * r_scale * (0.84f + 0.3f * sh + live * sc + lump);
        x = mm_cosf(th * MM_TWO_PI) * r * squash_x;
        y = mm_sin_turns(th) * r * squash_y;
        if (y > 0.0f) {                                 /* it sags a little: a softer, rounder bottom (Sub: heavier) */
            const float k2 = y / (g->r + 1.0f);
            x *= 1.0f + (0.04f + 0.22f * sub) * k2 - 0.1f * k2 * k2;   /* (and narrower at the very bottom: no jaw) */
            y *= 1.0f - 0.08f * k2;
        }
        x += y * (0.12f * mm_sin_turns(bs.t * 0.017f) + bs.lean);   /* it leans, slowly, whichever way (and with the LFO) */
        bvx[k] = g->cx + x;
        bvy[k] = g->cy + y;
    }
}

/* the angle of (x, y), in turns (0..1) */
static float atan_turns(float y, float x)
{
    const float ax = mm_fabsf(x), ay = mm_fabsf(y), mx = mm_maxf(ax, ay), mn = mm_minf(ax, ay);
    float t, s, a;
    if (mx < 1e-6f)
        return 0.0f;
    t = mn / mx;
    s = t * t;
    a = ((-0.0464964749f * s + 0.15931422f) * s - 0.327622764f) * s * t + t;
    if (ay > ax)
        a = 1.57079637f - a;
    if (x < 0.0f)
        a = 3.14159274f - a;
    if (y < 0.0f)
        a = -a;
    a *= 0.159154943f;
    return a < 0.0f ? a + 1.0f : a;
}

/* Light, for every blob-like thing: a soft volume lit from the window (up, left, toward you), the
 * floor bouncing a little blue back underneath, the lamp outside catching its right edge warm. Each
 * pixel's level picked through a 4 x 4 dither from a ramp: pixel art, but round. */
/* The light is wrong on purpose: low, from below, like a torch under a chin, and it moves. Each note
 * swings it round the blob (by pitch) and the envelope brightens it; a kick makes it flinch. Set per
 * frame by light_frame(). */
static float LX, LY, LZ, HX, HY, HZ, L_GAIN = 1.0f;
static void light_frame(void)
{
    const float a = bs.lang, el = 0.38f;                 /* its angle round the blob (turns); low */
    float hl;
    LX = mm_cosf(a * MM_TWO_PI) * (1.0f - el * el);
    LY = mm_sin_turns(a) * (1.0f - el * el);
    LZ = el;
    hl = mm_rsqrtf(LX * LX + LY * LY + (LZ + 1.0f) * (LZ + 1.0f));
    HX = LX * hl;
    HY = LY * hl;
    HZ = (LZ + 1.0f) * hl;
    L_GAIN = 0.75f + 0.35f * sy_tel.amp_env - 0.3f * bs.kick;
}
static const uint8_t RAMP_BLOB[6] = {PC_BLOBD, PC_BLOB0, PC_BLOBM, PC_BLOB1, PC_BLOB2, PC_BLOB3};
static const uint8_t RAMP_FRY[6] = {PC_BLACK, PC_EMBER, PC_EMBER, PC_FRY, PC_CRUST, PC_LAMP2};   /* burnt, not golden */
static const uint8_t RAMP_FOG[6] = {PC_BG1, PC_BLOBD, PC_BLOBD, PC_BLOB0, PC_BLOBM, PC_BLOB1};

typedef struct {
    float cx, cy;
    float rr[NV + 1];                                    /* the outline's radius by angle (wrapped) */
    float rmax;
    const uint8_t *ramp;
    float rim, fry, spec;                                /* the lamp's rim (0..1), fry mix, gleam */
    uint8_t outline;                                     /* the edge pixel's colour */
    float floor, refl;                                   /* the floor's line, and how much it reflects */
    float verb;                                          /* the walls' light, thrown back (the reverb) */
    int32_t ab;
} shade_t;

static void shade_px(const shade_t *sh, int32_t x, int32_t y)
{
    const float dx = (float)x + 0.5f - sh->cx, dy = (float)y + 0.5f - sh->cy;
    const float dist = mm_sqrtf(dx * dx + dy * dy), a = atan_turns(dy, dx) * (float)NV;
    const int k = (int)a < NV ? ((int)a < 0 ? 0 : (int)a) : NV - 1;   /* (a can be exactly NV: a full turn) */
    const float rr = sh->rr[k] + (sh->rr[k + 1] - sh->rr[k]) * (a - (float)k);
    float nx, ny, nz, d, lam, lv, sp;
    const float dith = px_dith4(x, y);
    uint8_t c;
    int idx;
    if (dist >= rr)
        return;
    if (dist > rr - 1.0f) {                              /* a dark edge, one pixel: pixel art */
        px_pset(x, y, sh->outline);
        return;
    }
    d = dist / rr;
    nz = mm_sqrtf(1.0f - d * d);
    nx = dx / rr;
    ny = dy / rr;
    lam = nx * LX + ny * LY + nz * LZ;
    lam = lam > 0.0f ? lam : 0.0f;
    lv = 0.08f + 0.8f * lam * L_GAIN + 0.12f * nz;       /* (a little from the room, head on) */
    if (sh->verb > 0.0f) {                              /* the reverb: cold light thrown back by the walls */
        const float side = (1.0f - nz) * (1.0f - nz) * sh->verb;
        lv += 0.5f * side;
    }
    idx = (int)(lv * 5.0f + dith + 0.5f);
    idx = idx < 0 ? 0 : idx > 5 ? 5 : idx;
    if (sh->fry > 0.0f) {                               /* fried: in burnt blotches, soft-edged, that spread as it fries
                                                           (a few waves across its skin, not squares) */
        const float u = dx / sh->rmax, v = dy / sh->rmax;
        const float patch = 0.5f + 0.17f * mm_sin_turns(u * 1.3f + v * 0.7f + 0.11f) + 0.15f * mm_sin_turns(v * 1.9f - u * 0.4f + 0.37f) +
                            0.12f * mm_sin_turns((u + v) * 2.7f + 0.62f) + 0.06f * mm_sin_turns(u * 4.1f - v * 3.3f);
        c = patch < sh->fry * 1.1f + (dith - 0.5f) * 0.06f ? RAMP_FRY[idx] : sh->ramp[idx];
    } else {
        c = sh->ramp[idx];
    }
    sp = nx * HX + ny * HY + nz * HZ;                     /* the sheen: wide, dull, soft */
    sp = sp * sp;
    sp = sp * sp;
    sp = sp * sp;
    if (sp * sh->spec > 0.75f + dith * 0.5f)
        c = idx >= 4 ? PC_BLOB3 : sh->ramp[idx + 1 < 6 ? idx + 1 : 5];
    if (sh->rim > 0.0f && nx > 0.25f) {                  /* the lamp's rim, from the right */
        const float rim = (1.0f - nz) * (1.0f - nz) * nx * sh->rim * 3.0f;
        if (rim > 0.55f + dith * 0.5f)
            c = rim > 0.9f ? PC_AMBER : PC_ORANGE;
    }
    if (bs.grain > 0.0f) {                               /* GRAIN: falling apart into a cloud of its own pixels */
        const uint32_t hh = ((uint32_t)x * 73856093u) ^ ((uint32_t)y * 19349663u) ^ ((uint32_t)(int32_t)(bs.t * 9.0f) * 83492791u);
        const float spread = sh->rmax * 0.6f * bs.grain;
        if ((float)(hh & 255u) < bs.grain * 170.0f)
            return;
        x += (int32_t)(((float)((hh >> 8) & 31u) - 15.5f) / 15.5f * spread);
        y += (int32_t)(((float)((hh >> 13) & 31u) - 15.5f) / 15.5f * spread);
    }
    px_pset(x, y, c);
    /* its reflection in the wet floor: mirrored, darker, broken up */
    if (sh->refl > 0.0f) {
        const int32_t ry = (int32_t)(2.0f * sh->floor - (float)y);
        if (ry > (int32_t)sh->floor && ry < sh->ab && dith + 0.5f < sh->refl * (1.0f - (float)(ry - (int32_t)sh->floor) / 14.0f))
            px_pset(x, ry, idx >= 3 ? PC_BLOB0 : PC_BLOBD);
    }
}

static void shade_body(const shade_t *sh)
{
    int32_t x, y;
    const int32_t x0 = (int32_t)(sh->cx - sh->rmax - 1.0f), x1 = (int32_t)(sh->cx + sh->rmax + 1.0f);
    const int32_t y0 = (int32_t)(sh->cy - sh->rmax - 1.0f), y1 = (int32_t)(sh->cy + sh->rmax + 1.0f);
    for (y = y0 < 0 ? 0 : y0; y <= y1 && y < sh->ab; y++)
        for (x = x0 < 0 ? 0 : x0; x <= x1 && x < PX_W; x++)
            shade_px(sh, x, y);
}

/* a round thing (a copy, a buddy): the same light; fog: how far back it is (0 near .. 1 lost) */
static void shade_ball(const geo_t *g, float cx, float cy, float rx, float ry, float fog)
{
    shade_t sh;
    int k;
    memset(&sh, 0, sizeof sh);
    sh.cx = cx;
    sh.cy = cy;
    for (k = 0; k <= NV; k++) {
        const float th = (float)k / (float)NV, c = mm_cosf(th * MM_TWO_PI), s = mm_sin_turns(th);
        sh.rr[k] = rx * ry / mm_sqrtf(ry * ry * c * c + rx * rx * s * s + 1e-6f);
    }
    sh.rmax = rx > ry ? rx : ry;
    sh.ramp = fog > 0.4f ? RAMP_FOG : RAMP_BLOB;
    sh.spec = 1.0f - fog;
    sh.outline = fog > 0.4f ? PC_BG0 : PC_BLOBD;
    sh.ab = (int32_t)g->ab;
    shade_body(&sh);
}

static void draw_shadow(const geo_t *g)
{
    /* one wide, soft darkness on the floor, from under it out to past the puddle (which lies in it) */
    const float lift = g->floor - (g->cy + g->r), w = g->r * (1.45f - mm_clampf(lift, 0.0f, 20.0f) * 0.02f);
    const float cy = mm_minf(g->pool, (float)PX_H), h = cy - (g->floor - 4.0f);   /* (the puddle in its middle) */
    const float top = cy - h, bot = cy + h;
    int32_t x, y;
    for (y = (int32_t)top; y <= (int32_t)bot; y++)
        for (x = (int32_t)(g->cx - w); x <= (int32_t)(g->cx + w); x++) {
            const float dx = ((float)x - g->cx) / w, dy = ((float)y - cy) / h, d = dx * dx + dy * dy;
            if (d < 1.0f && px_dith4(x, y) + 0.5f < (1.0f - d) * (1.0f - d) * 0.8f)   /* (never solid: no edge) */
                px_pset(x, y, PC_BG0);
        }
}

/* Chorus: copies of itself, see-through, peeking out from behind it, a beat out of step. One a side,
 * then more, further out and fainter. */
static void draw_copies(const geo_t *g, float sqx, float sqy)
{
    const int n = (int)(pn(P_CHORUS) * 6.0f + 0.4f);
    int i, k;
    for (i = n - 1; i >= 0; i--) {                      /* the far ones first */
        const int side = i & 1 ? 1 : -1, layer = i / 2;
        geo_t gg = *g;
        const float sway = 2.0f * mm_sin_turns(bs.t * (0.31f + 0.07f * (float)i) + (float)i * 0.37f);
        gg.cx = g->cx + (float)side * g->r * (0.42f + 0.3f * (float)layer) + sway;
        gg.cy = g->cy - (float)layer * 1.5f + 1.2f * mm_sin_turns(bs.t * 0.4f + (float)i * 0.3f);
        gg.r = g->r * (0.92f - 0.08f * (float)layer);
        body_shape(&gg, sqx, sqy, 1.0f, 0.05f * (float)(i + 1));   /* (a beat late: its own lag) */
        px_poly(bvx, bvy, NV, layer == 0 ? PC_BLOB0 : PC_BLOBD, layer == 0 ? 2 : 1);   /* see-through: half there */
        for (k = 0; k < NV; k += 2 + layer)
            px_pset((int32_t)bvx[k], (int32_t)bvy[k], layer == 0 ? PC_BLOBM : PC_BLOB0);
    }
}

/* the voices: one light each over its head; lit while a note is held, glowing while it rings out */
static void draw_voices(const geo_t *g)
{
    const int32_t w = SY_NVOICE * 5 - 2, x0 = (int32_t)g->cx - w / 2;
    int32_t y = (int32_t)(g->cy - g->r - 9.0f);
    int i;
    if (y < 3)
        y = 3;
    if (ui.arp) {                                        /* the arpeggiator: a staircase over its head, its step lit */
        const int st = (int)(sy_tel.arp_seq % 4u);
        for (i = 0; i < 4; i++)
            px_rect(x0 + w / 2 - 5 + i * 3, y + 3 - i, 2, 1 + i, i == st ? PC_SPEC : PC_BLOB0);
    }
    /* (no row of voice dots: the buddies and the mouth already say how many are sounding) */
}

static void draw_body(const geo_t *g, float sqx, float sqy)
{
    const float det = pn(P_DETUNE), fry = pn(P_FRY);
    const float vol = pn(P_VOLUME) * (float)plat_master() / 4096.0f;
    shade_t sh;
    int k;
    if (det > 0.02f) {                                   /* Detune: a ghost of it, drifting apart, beating */
        const float off = det * 6.0f * mm_sin_turns(bs.t * (0.2f + det * 1.5f));
        geo_t gg = *g;
        gg.cx += off;
        body_shape(&gg, sqx, sqy, 1.0f, 0.03f * det);
        for (k = 0; k < NV; k += 2)
            px_pset((int32_t)bvx[k], (int32_t)bvy[k], PC_GHOST);
        gg.cx = g->cx - off;
        body_shape(&gg, sqx, sqy, 1.0f, -0.03f * det);
        for (k = 1; k < NV; k += 2)
            px_pset((int32_t)bvx[k], (int32_t)bvy[k], PC_GHOST);
    }
    body_shape(g, sqx, sqy, 1.0f, 0.0f);
    memset(&sh, 0, sizeof sh);
    sh.cx = g->cx;
    sh.cy = g->cy;
    sh.rmax = 0.0f;
    for (k = 0; k < NV; k++) {
        const float dx = bvx[k] - g->cx, dy = bvy[k] - g->cy;
        sh.rr[k] = mm_sqrtf(dx * dx + dy * dy);
        sh.rmax = sh.rr[k] > sh.rmax ? sh.rr[k] : sh.rmax;
    }
    sh.rr[NV] = sh.rr[0];
    sh.ramp = bs.grey > 0.5f ? RAMP_FOG : RAMP_BLOB;    /* (a tape stopping: the colour goes with it) */
    sh.fry = fry < 0.2f ? 0.0f : (fry - 0.2f) * 1.6f;
    sh.spec = (fry > 0.6f ? 0.4f : 0.8f) * mm_clampf(2.4f - bs.zoom, 0.0f, 1.0f);   /* (none in a close-up) */
    sh.verb = pn(P_REVERB) * sy_tel.verb * 1.5f;
    sh.rim = 0.15f + 0.35f * vol + 0.6f * sy_tel.amp_env * vol;   /* louder: the lamp catches more of it */
    sh.outline = PC_BLOBD;
    sh.floor = g->floor;
    sh.refl = 0.0f;                                     /* (the puddle reflects it now) */
    sh.ab = (int32_t)g->ab;
    shade_body(&sh);
    if (fry > 0.55f) {                                   /* deep-fried: crust, blown-out pixels */
        const int n = (int)((fry - 0.55f) * 160.0f);
        int i;
        for (i = 0; i < n; i++) {
            const int32_t x = (int32_t)(g->cx + b_rs() * g->r * 0.8f), y = (int32_t)(g->cy + b_rs() * g->r * 0.8f);
            const uint8_t c = px_get(x, y);
            if (c != PC_BG0 && c != PC_BG1 && c != PC_BG2 && c != PC_BLOBD)
                px_pset(x, y, b_rnd() & 1u ? PC_AMBER : b_rnd() & 1u ? PC_RED : PC_WHITE);
        }
    }
}

static void draw_face(const geo_t *g)
{
    const float s = g->r / 26.0f, cut = pn(P_CUTOFF), reso = pn(P_RESO);
    /* BITE past the middle: anger, all of it in the eyes (the brows down hard at the inner ends, the lids a
     * glare, the pupils small and, near the top, red). NERVES past the middle: the face can't keep still. */
    const float mad = mac(P_MBITE) > 0.0f ? mac(P_MBITE) : 0.0f, nrv = mac(P_MNERVE) > 0.0f ? mac(P_MNERVE) : 0.0f;
    const float cx = g->cx + nrv * 1.2f * s * mm_sin_turns(bs.t * 7.3f);
    const float ey = g->cy - 6.0f * s + g->face_dy + nrv * 0.8f * s * mm_sin_turns(bs.t * 9.1f);   /* (from above: the face sits a little lower) */
    const int fine = bs.fire > 0.3f;
    /* the filter opens and shuts them all the way (and a little more than linearly, so the middle reads) */
    float open = cut < 0.04f ? 0.0f : 0.08f + 0.92f * mm_sqrtf(cut), brow = sy_tel.mod_env * pn(P_ENVAMT) * 7.0f * s + bs.shrug * 4.0f;
    float lookx = 0.0f, looky = 1.0f;                    /* sad: looking down */
    int e;
    if (sy_tel.last_note >= 0 && sy_tel.voices)
        lookx = mm_clampf((float)(sy_tel.last_note - 60) / 18.0f, -1.0f, 1.0f);
    if (bs.stare > 0.5f) {                               /* it looks at you */
        lookx = 0.0f;
        looky = 0.0f;
    }
    if (nrv > 0.0f)                                      /* (its eyes dart) */
        lookx = mm_clampf(lookx + nrv * 0.9f * mm_sin_turns(bs.t * 1.7f) * (mm_sin_turns(bs.t * 0.37f) > 0.0f ? 1.0f : -1.0f), -1.0f, 1.0f);
    if (mad > 0.0f) {                                    /* (it glares at you, the eyes narrowed) */
        looky *= 1.0f - mad;
        open *= 1.0f - 0.3f * mad;
    }
    open *= 1.0f - bs.blink;
    open *= 1.0f - bs.sleep;
    open *= 1.0f - bs.eye_close;                         /* (muffled, or a tape stopping: they close) */
    if (bs.grain > 0.6f)                                 /* (falling apart: no face left to see) */
        return;
    if (fine)
        open = 0.35f;
    for (e = -1; e <= 1; e += 2) {
        const float ex = cx + (float)e * 10.5f * s, rw = 5.8f * s, rh = 6.4f * s * open;
        if (rh < 0.9f) {                                 /* shut: a droopy line */
            px_line((int32_t)(ex - rw), (int32_t)ey, (int32_t)(ex + rw), (int32_t)(ey + (float)e * 1.5f * s), PC_PUPIL);
            px_line((int32_t)(ex - rw), (int32_t)ey + 1, (int32_t)(ex + rw), (int32_t)(ey + (float)e * 1.5f * s) + 1, PC_BLOBD);
        } else {
            float pr = (3.4f - 2.8f * reso) * s * (1.0f - 0.35f * mad);   /* resonance: the pupils shrink to pinpoints */
            uint8_t pc = reso > 0.6f || mad > 0.7f ? PC_RED : PC_PUPIL;
            px_ellipse(ex, ey, rw + 0.8f, rh + 0.8f, PC_BLOBD);   /* the socket */
            px_ellipse(ex, ey, rw, rh, PC_EYE);
            px_ellipse(ex, ey - rh * 0.55f, rw * 0.9f, rh * 0.45f, PC_EYE2);   /* the lid's shadow on it */
            if (pr < 0.6f)
                pr = 0.6f;
            px_ellipse(ex + lookx * 2.0f * s, ey + looky * (rh - pr) * 0.6f, pr, pr, pc);
            if (pr > 1.2f && reso <= 0.6f)                /* a catchlight: the window, in its eye */
                px_pset((int32_t)(ex + lookx * 2.0f * s + LX * pr * 0.5f), (int32_t)(ey + looky * (rh - pr) * 0.6f + LY * pr * 0.5f), PC_SPEC);
            if (reso > 0.6f && ((int)(bs.t * 8.0f) & 1))
                px_pset((int32_t)(ex + lookx * 2.0f * s), (int32_t)(ey + looky * (rh - pr) * 0.6f), PC_AMBER);
            {   /* the lids: heavy, sloping down at the outer corners (stoned, sad) */
                const float lid = ey - rh + (1.0f - open) * rh * 0.9f;
                int32_t x;
                for (x = (int32_t)(ex - rw - 1.0f); x <= (int32_t)(ex + rw + 1.0f); x++) {
                    float slope = ((float)x - ex) * (float)e * (0.35f - 1.0f * mad), ly = lid + slope + mad * rh * 0.25f;
                    int32_t y;
                    for (y = (int32_t)(ey - rh - 1.0f); y < (int32_t)ly; y++) {
                        const uint8_t c = px_get(x, y);
                        if (c == PC_EYE || c == PC_EYE2 || c == PC_PUPIL || c == PC_RED || c == PC_AMBER || c == PC_SPEC)
                            px_pset(x, y, PC_BLOB0);
                    }
                    if (px_get(x, (int32_t)ly) == PC_EYE || px_get(x, (int32_t)ly) == PC_EYE2)
                        px_pset(x, (int32_t)ly, PC_BLOBD);   /* the lid's edge */
                }
            }
        }
        {   /* the brows: inner ends up (sad); the mod envelope lifts them */
            const float by = ey - 8.0f * s - brow * (1.0f - mad) + mad * 2.5f * s;
            const float yin = by - 3.0f * s + mad * 7.5f * s, yout = by + 0.5f * s - mad * 4.0f * s;   /* (angry: the inner ends down) */
            const uint8_t bc = fine ? PC_BLOB0 : PC_PUPIL;
            px_line((int32_t)(ex - (float)e * 5.5f * s), (int32_t)yin, (int32_t)(ex + (float)e * 4.5f * s), (int32_t)yout, bc);
            px_line((int32_t)(ex - (float)e * 5.5f * s), (int32_t)yin + 1, (int32_t)(ex + (float)e * 4.5f * s), (int32_t)yout + 1, bc);   /* (thick: it reads from across the room) */
            if (mad > 0.4f)                              /* (and thicker still) */
                px_line((int32_t)(ex - (float)e * 5.5f * s), (int32_t)yin + 2, (int32_t)(ex + (float)e * 4.5f * s), (int32_t)yout + 2, bc);
        }
        if (reso > 0.85f && open > 0.2f && !fine) {     /* lasers */
            const int32_t x0 = (int32_t)(ex + lookx * 1.5f * s), y0 = (int32_t)ey;
            const int32_t x1 = (int32_t)(ex + (float)e * 70.0f), y1 = (int32_t)(ey + 60.0f);
            px_line(x0, y0, x1, y1, PC_RED);
            px_line(x0, y0 + 1, x1, y1 + 1, PC_RED);
            if ((int)(bs.t * 20.0f) & 1)
                px_line(x0, y0, x1, y1, PC_AMBER);
        }
    }
    {   /* the mouth: the amp envelope */
        const float a = sy_tel.amp_env, my = g->cy + 10.0f * s + g->face_dy * 0.5f;
        const int yawn = !sy_tel.gates && a > 0.05f && pn(P_RELEASE) > 0.6f;
        if (fine) {                                       /* a small calm smile */
            px_line((int32_t)(cx - 4.5f * s), (int32_t)my, (int32_t)(cx + 4.5f * s), (int32_t)my, PC_PUPIL);
            px_pset((int32_t)(cx - 4.5f * s) - 1, (int32_t)my - 1, PC_PUPIL);
            px_pset((int32_t)(cx + 4.5f * s) + 1, (int32_t)my - 1, PC_PUPIL);
        } else if (a < 0.06f) {                          /* shut: meh. Flat, a little crooked */
            const float w = 5.5f * s;
            int t;
            for (t = 0; t < 2; t++) {                    /* (two pixels thick) */
                px_line((int32_t)(cx - w), (int32_t)(my + 0.8f * s) + t, (int32_t)(cx + w * 0.5f), (int32_t)my + t, PC_PUPIL);
                px_line((int32_t)(cx + w * 0.5f), (int32_t)my + t, (int32_t)(cx + w), (int32_t)(my + 1.2f * s) + t, PC_PUPIL);
            }
        } else {
            /* open: wide with the attack, held at the sustain; a long release is a tall yawn */
            const float rx = yawn ? (3.0f + 2.0f * a) * s : (4.0f + 5.0f * a) * s, ry = (1.5f + (yawn ? 10.0f : 8.0f) * a) * s;
            px_ellipse(cx, my + ry * 0.4f, rx + 0.8f, ry + 0.8f, PC_BLOBD);   /* the lips */
            px_ellipse(cx, my + ry * 0.4f, rx, ry, PC_MOUTH);
            if (a > 0.3f)
                px_ellipse(cx, my + ry * 1.0f, rx * 0.65f, ry * 0.38f, PC_TONGUE);
        }
    }
    /* the LFO, deep: little motion marks either side (it's vibing, sadly) */
    if (pn(P_LFODEPTH) * bs.vamt > 0.3f && !bs.sleep) {
        const float ph = sy_tel.lfo_phase, side = sy_tel.lfo > 0.0f ? 1.0f : -1.0f;
        const int32_t mx = (int32_t)(cx - side * (g->r + 4.0f)), my = (int32_t)(g->cy - 2.0f);
        if (mm_fabsf(sy_tel.lfo) > 0.5f) {
            px_line(mx, my - 2, mx - (int32_t)(side * 3.0f), my - 3, PC_ORANGE);
            px_line(mx, my + 1, mx - (int32_t)(side * 4.0f), my + 1, PC_ORANGE);
            px_line(mx, my + 4, mx - (int32_t)(side * 3.0f), my + 5, PC_ORANGE);
        }
        (void)ph;
    }
}

/* what the levels give it: nothing, for now (a balloon was here: the screen is crowded enough) */
static void draw_unlocks(const geo_t *g)
{
    const uint32_t lv = xp_level(proj.xp);
    (void)lv;
    (void)g;
}

/* The drums: a cassette, smoked see-through plastic, up in the corner. Its label has the style on it,
 * rolling past; through its window, the tape winding from one spool to the other at the tempo. */
static void draw_cassette(const geo_t *g)
{
    const int on = sy_tel.drums_on;
    const float slide = bs.tape_anim;
    const int32_t x = 2, y = 2 - (int32_t)(slide * 24.0f);   /* a new one drops in from the top */
    const char *name = sy_style_name(bs.tape_shown >= 0 ? bs.tape_shown : proj.par[P_STYLE]);
    int32_t i, j;
    (void)g;
    if (!tape_up())
        return;
    /* the shell: dark smoked plastic, mostly there (what's behind shows through, darkened) */
    for (j = 0; j < 19; j++)
        for (i = 0; i < 34; i++) {
            const int32_t px = x + i, py = y + j;
            const int edge = i == 0 || j == 0 || i == 33 || j == 18;
            if (py < 0)
                continue;
            if (edge)
                px_pset(px, py, (i == 0 || j == 0) ? PC_SMOKE2 : PC_BLACK);   /* lit from the top left */
            else if (px_dith(px, py, 3))
                px_pset(px, py, PC_SMOKE);
            else
                px_pset(px, py, GLASS[px_get(px, py) < PC_N ? px_get(px, py) : 0]);
        }
    /* the label: off-white paper, a red stripe, the name rolling past */
    px_rect(x + 3, y + 2, 28, 7, PC_EYE);
    if (on && sy_tel.steps) {                            /* the stripe: the bar's four beats, the one now lit */
        const int beat = sy_tel.step * 4 / sy_tel.steps;
        int b;
        for (b = 0; b < 4; b++)
            px_rect(x + 3 + b * 7, y + 8, 6, 1, b == beat ? (sy_tel.rec ? PC_RED : PC_WHITE) : sy_tel.rec ? PC_EMBER : PC_TEAR);
    } else
        px_rect(x + 3, y + 8, 28, 1, sy_tel.rec ? PC_RED : PC_DIM);
    {
        const int32_t len = px_text_w(name), win = 26;
        const int32_t off = len > win ? ((int32_t)(bs.t * 9.0f) % (len + 14)) - 7 : -(win - len) / 2;
        const int32_t cx = x + 4 - off;
        int k;
        for (k = 0; name[k]; k++) {                       /* clipped to the label: glyph by glyph */
            const int32_t gx = cx + k * 5;
            char one[2] = {name[k], 0};
            if (gx >= x + 3 && gx + 4 <= x + 31)
                px_text(gx, y + 2, one, PC_BLACK);
        }
    }
    /* the window: the tape on its spools (one fills as the other empties), the hubs turning */
    {
        const float prog = mm_clampf(bs.reel * 0.02f - mm_floorf(bs.reel * 0.02f), 0.0f, 1.0f);
        const float rl = 2.0f + 2.5f * (1.0f - prog), rr = 2.0f + 2.5f * prog;
        int k;
        px_rect(x + 6, y + 10, 22, 7, PC_BLACK);
        px_ellipse((float)(x + 11), (float)(y + 13) + 0.5f, rl, mm_minf(rl, 3.4f), PC_SPOOL);
        px_ellipse((float)(x + 23), (float)(y + 13) + 0.5f, rr, mm_minf(rr, 3.4f), PC_SPOOL);
        px_line(x + 11, y + 16, x + 23, y + 16, PC_SPOOL);    /* the tape running between them, below */
        if (on && sy_tel.steps)                             /* where in the bar: a mark running along it */
            px_rect(x + 11 + (int32_t)sy_tel.step * 12 / sy_tel.steps, y + 16, 2, 1, PC_WHITE);
        for (k = 0; k < 2; k++) {                           /* the hubs: white teeth, turning */
            const float hx = (float)(x + 11 + k * 12), hy = (float)(y + 13), a = bs.reel + (float)k * 0.13f;
            px_pset((int32_t)hx, (int32_t)hy, PC_SMOKE);
            px_pset((int32_t)(hx + 1.6f * mm_cosf(a * MM_TWO_PI) + 0.5f), (int32_t)(hy + 1.6f * mm_sin_turns(a) + 0.5f), PC_EYE);
            px_pset((int32_t)(hx - 1.6f * mm_cosf(a * MM_TWO_PI) + 0.5f), (int32_t)(hy - 1.6f * mm_sin_turns(a) + 0.5f), PC_EYE);
        }
        px_rect(x + 6, y + 10, 22, 1, PC_SMOKE2);           /* the window's top edge, a glint */
    }
    if (sy_tel.rec == 2 && ((int)(bs.t * 3.0f) & 1))       /* recording: a red light on the shell */
        px_rect(x + 29, y + 11, 3, 3, PC_RED);
    if (sy_tel.rec == 1) {                                   /* counting in: four lights, one a beat */
        int k;
        for (k = 0; k < 4; k++)
            px_rect(x + 8 + k * 5, y + 4, 3, 3, k <= sy_tel.count ? PC_RED : PC_DIM);
    }
    px_pset(x + 2, y + 16, PC_SMOKE2);                      /* screws */
    px_pset(x + 31, y + 16, PC_SMOKE2);
    if (on && proj.par[P_BASS] > 0) {                       /* the auto-bass: a speaker, its cone thumping */
        const float c = 2.0f + 1.5f * bs.bass;
        px_rect(x + 36, y + 3, 11, 14, PC_SMOKE);
        px_rect(x + 36, y + 3, 11, 1, PC_SMOKE2);
        px_ellipse((float)(x + 41) + 0.5f, (float)(y + 10), c, c, bs.bass > 0.5f ? PC_ORANGE : PC_BLACK);
        px_pset(x + 41, y + 10, PC_SMOKE2);
    }
}

static void draw_particles(void)
{
    int i;
    for (i = 0; i < 48; i++) {
        int32_t x, y;
        if (!bs.p[i].on)
            continue;
        x = (int32_t)bs.p[i].x;
        y = (int32_t)bs.p[i].y;
        switch (bs.p[i].kind) {
        case PK_SPLASH: px_pset(x, y, PC_TEAR2); break;
        case PK_FIRE:
            px_pset(x, y, bs.p[i].life > 0.4f ? PC_AMBER : PC_RED);
            px_pset(x, y - 1, bs.p[i].life > 0.6f ? PC_WHITE : PC_ORANGE);
            px_pset(x + 1, y, PC_RED);
            break;
        case PK_ZZZ: px_text(x, y, "Z", bs.p[i].life > 0.5f ? PC_DIM : PC_RAIN); break;
        case PK_STEAM:
            if (px_dith(x, y, (int)(bs.p[i].life * 4.0f)))
                px_pset(x, y, PC_DIM);
            px_pset(x + 1, y - 1, PC_DIM);
            break;
        case PK_YEET:                                    /* a voice's light, stolen, flying off */
            px_rect(x - 1, y - 1, 3, 3, PC_RED);
            px_pset(x, y, PC_AMBER);
            px_pset(x - (int32_t)(bs.p[i].vx * 0.06f), y - (int32_t)(bs.p[i].vy * 0.06f), PC_EMBER);   /* its trail */
            px_pset(x - (int32_t)(bs.p[i].vx * 0.1f), y - (int32_t)(bs.p[i].vy * 0.1f), PC_EMBER);
            break;
        case PK_PUFF:
            px_ellipse(bs.p[i].x, bs.p[i].y, 2.0f + (1.0f - bs.p[i].life) * 3.0f, 1.5f + (1.0f - bs.p[i].life) * 2.0f,
                       bs.p[i].life > 0.5f ? PC_DIM : PC_RAIN);
            break;
        case PK_SWEAT:
            px_pset(x, y, PC_TEAR2);
            px_pset(x, y + 1, PC_TEAR);
            break;
        default: px_pset(x, y, PC_AMBER); break;
        }
    }
}

static void draw_tears(const geo_t *g)
{
    int i;
    for (i = 0; i < 24; i++) {
        if (!bs.tear[i].on)
            continue;
        px_ellipse(bs.tear[i].x, bs.tear[i].y, bs.tear[i].s * 0.7f, bs.tear[i].s, PC_TEAR);
        if (bs.tear[i].s > 1.2f)
            px_pset((int32_t)(bs.tear[i].x - 0.5f), (int32_t)(bs.tear[i].y - bs.tear[i].s * 0.4f), PC_TEAR2);
    }
}

/* where the tears end up: a pool on the floor, a little in front of it. Dark, nearly black, and a
 * mirror: the blob and the room above it, upside down, darker and bluer, rippling when a tear lands
 * (drawn after the body: it reflects what is there) */
static void draw_puddle(const geo_t *g)
{
    const float w = g->r * (0.75f + 0.45f * bs.puddle), h = mm_clampf(w * 0.24f, 3.0f, 8.0f);
    const float k = 2.3f * g->r / (2.0f * h), top = g->pool - h;   /* (seen from above: the whole blob, squeezed) */
    const float glint = g->pcx + w * 0.7f * mm_sin_turns(bs.t * 0.05f), rip = 0.6f + 1.6f * bs.ripple;
    int32_t x, y;
    if (bs.puddle < 0.02f || g->pool > (float)PX_H)
        return;
    for (y = (int32_t)(g->pool - 1.3f * h); y <= (int32_t)(g->pool + 1.3f * h); y++) {
        const int32_t sy = (int32_t)(g->cy + g->r * 1.05f - ((float)y - top) * k);   /* its feet at the far edge */
        const int32_t sx = (int32_t)(rip * mm_sin_turns((float)y * 0.31f + bs.t * 0.5f));
        for (x = (int32_t)(g->pcx - 1.2f * w); x <= (int32_t)(g->pcx + 1.2f * w); x++) {
            /* not an oval: a main pool, a lobe off its back left, a smaller one at its front right */
            const float dx = ((float)x - g->pcx) / w, dy = ((float)y - g->pool) / h;
            const float d0 = (dx - 0.1f) * (dx - 0.1f) * 1.9f + dy * dy * 1.5f;
            const float d1 = (dx + 0.62f) * (dx + 0.62f) * 2.6f + (dy + 0.55f) * (dy + 0.55f) * 2.2f;
            const float d2 = (dx - 0.72f) * (dx - 0.72f) * 3.4f + (dy - 0.5f) * (dy - 0.5f) * 2.8f;
            const float d3 = (dx + 0.25f) * (dx + 0.25f) * 7.0f + (dy - 0.8f) * (dy - 0.8f) * 6.0f;
            const float d = mm_minf(mm_minf(d0, d1), mm_minf(d2, d3));
            int32_t jx, jy;
            uint8_t c;
            if (d >= 1.0f)
                continue;
            if (y == (int32_t)g->pool + 1 && mm_fabsf((float)x - glint) < 0.6f)
                px_pset(x, y, PC_SHEEN);
            else {                                       /* blurred: each pixel from a scattered neighbour */
                jx = (int32_t)(px_dith4(x, y) * 5.0f);
                jy = (int32_t)(px_dith4(x + 2, y + 1) * 7.0f);
                c = px_get(x + sx + jx, sy + jy);
                c = px_dith4(x + 1, y + 3) + 0.5f < 0.2f ? PC_BG0 : WET[c < PC_N ? c : 0];
                px_pset(x, y, c == PC_BG0 || c == PC_BLACK ? PC_COOLW : c);   /* (dark blue, not the shadow's black) */
            }
        }
    }
}

/* ------------------------------------------------------------ the schematic --- */
/* The panel under the room: the page's name, its drawing, and the four knobs' names over their meters.
 * All in the room's cold colours, like the drum grid: blob-blue lines, tear-blue and violet for the
 * second things, a pale glint for where it is now. */
#define PANEL_H 44
#define PANEL_TALL 66                     /* (BODY, SHADOW: a wavetable needs the room) */
typedef struct {
    int32_t y0;                                         /* the panel's top */
    int32_t gx0, gx1, gy0, gy1;                         /* the drawing's box */
} drawer_t;

static int32_t gy_of(const drawer_t *p, float v)          /* 0..1 up the box */
{
    return p->gy1 - (int32_t)(mm_clampf(v, 0.0f, 1.0f) * (float)(p->gy1 - p->gy0) + 0.5f);
}

static void grid(const drawer_t *p)
{
    px_line(p->gx0, p->gy1, p->gx1, p->gy1, PC_GRID);
}

/* a curve through n points (0..1 across, 0..1 up), its area dithered warm underneath */
static void curve(const drawer_t *p, const float *v, int n, uint8_t line, uint8_t fill, int fill_lvl)
{
    int i;
    int32_t px0 = p->gx0, py0 = gy_of(p, v[0]);
    for (i = 1; i < n; i++) {
        const int32_t x = p->gx0 + (int32_t)((float)i / (float)(n - 1) * (float)(p->gx1 - p->gx0)), y = gy_of(p, v[i]);
        if (fill_lvl) {
            int32_t xx, yy;
            for (xx = px0; xx <= x; xx++)
                for (yy = y + 1; yy < p->gy1; yy++)
                    if (px_dith(xx, yy, fill_lvl))
                        px_pset(xx, yy, fill);
        }
        px_line(px0, py0, x, y, line);
        px0 = x;
        py0 = y;
    }
}

/* the LFO's shape for the drawing: the engine's own (synth.c), random places from a hash of the cycle */
static float lfo_hash(int32_t k) { const uint32_t h = (uint32_t)k * 2654435761u; return (float)((h >> 8) & 255u) / 127.5f - 1.0f; }
static float lfo_shape_at(int shape, float ph)
{
    const float whole = mm_floorf(ph);
    const int32_t k = (int32_t)whole;
    ph -= whole;
    if (shape == LFO_RANDOM)                             /* (drawn as four twitches a cycle) */
        return lfo_hash(k * 4 + (int32_t)(ph * 4.0f));
    if (shape == LFO_DRIFT) {                            /* (and a wander as two drifts a cycle) */
        const int32_t j = k * 2 + (ph >= 0.5f);
        return sy_lfo_shape(shape, ph * 2.0f - (float)(ph >= 0.5f), lfo_hash(j), lfo_hash(j + 1));
    }
    return sy_lfo_shape(shape, ph, lfo_hash(k), lfo_hash(k + 1));
}

/* A wavetable in 3D (as Serum draws one, or the OP-1 its strings): W3_N lines through the table, from its
 * first wave in front to its last at the back, each hiding what is behind and under it. The line at the
 * position is lit: turning Position lights the next line, one by one (and the LFOs and the Sigh move the
 * light as they move the position). Tall, so the highs and lows show. A new table: the lines morph into it.
 * It turns a little, slowly. Into x0..x1, y0..y1. */
#define W3_N 12
static struct {
    int8_t tab[2];                                       /* the table shown, and the one it is morphing from */
    float mix;                                           /* how far along (1: there) */
} w3[2];                                                 /* (0: the body's, 1: the shadow's) */
static float w3_at(int which, int table, float fp, float t)
{
    const float v = sy_shape(table, fp, t), m = w3[which].mix;
    return m < 1.0f ? v * m + sy_shape(w3[which].tab[1], fp, t) * (1.0f - m) : v;
}
/* Drawn at the panel's own 240 x 240 (px_present calls px_hires for each band): the lines are thin and exact,
 * not doubled. wave3d only says where; px_hires draws it, front to back, each line hiding what is behind it
 * (a horizon per column: what is in front already covers everything under its top) */
static struct {
    int8_t on, which, table, lit;
    float x0, y1, depx, depy, amp, fw, ghost;
    int16_t clip_y1;                                     /* (panel rows: nothing drawn from here down) */
} w3h;
static void wave3d(int which, int32_t x0, int32_t x1, int32_t y0, int32_t y1, int table, float pos, float ghost)
{
    const int32_t w = x1 - x0, h = y1 - y0;
    const float turn = mm_sin_turns(bs.t * 0.07f);
    if (w3[which].tab[0] != table) {                     /* (another table: from the one shown, in a third of a second) */
        if (w3[which].mix >= 1.0f)                       /* (mid-morph: it goes on from where it came) */
            w3[which].tab[1] = w3[which].tab[0];
        w3[which].tab[0] = (int8_t)table;
        w3[which].mix = 0.0f;
    }
    w3[which].mix = mm_minf(w3[which].mix + bs.dt * 3.0f, 1.0f);
    w3h.on = 1;
    w3h.which = (int8_t)which;
    w3h.table = (int8_t)table;
    w3h.lit = (int8_t)(int)(mm_clampf(pos, 0.0f, 1.0f) * (float)(W3_N - 1) + 0.5f);
    w3h.x0 = (float)x0;
    w3h.y1 = (float)y1;
    w3h.depx = (float)w * (0.2f + 0.03f * turn);
    w3h.depy = (float)h * 0.42f;
    w3h.amp = (float)h * 0.26f;
    w3h.fw = (float)w - w3h.depx - 2.0f;
    w3h.ghost = ghost;
    w3h.clip_y1 = 2 * PX_H;
}

static void px_hires(int32_t y0, int32_t rows, uint16_t *cv)
{
    int16_t hz[240];                                     /* the horizon: the top of what is drawn in front, per column */
    int16_t top[240], bot[240];                          /* (the lit line's span, per column: drawn again over all) */
    const int32_t ye = (y0 + rows < w3h.clip_y1 ? y0 + rows : w3h.clip_y1);
    const uint16_t bg = px_pal_sw[PC_BG0];
    int z, X;
    if (!w3h.on || ye <= y0 || y0 >= (int32_t)(2.0f * w3h.y1) + 4 || y0 + rows < (int32_t)(2.0f * (w3h.y1 - w3h.depy - 2.0f * w3h.amp)) - 4)
        return;
    for (X = 0; X < 240; X++) {
        hz[X] = (int16_t)(2.0f * w3h.y1 + 2.0f);
        top[X] = 1;
        bot[X] = 0;
    }
    for (z = 0; z < W3_N; z++) {                         /* front to back */
        const float zf = (float)z / (float)(W3_N - 1), k = 1.0f - 0.2f * zf;
        const float bx = 2.0f * (w3h.x0 + 1.0f + w3h.depx * zf), by = 2.0f * (w3h.y1 - 1.0f - w3h.amp * k - w3h.depy * zf);
        const float len = 2.0f * w3h.fw * k, a2 = 2.0f * w3h.amp * k;
        const int32_t floor_y = (int32_t)(by + a2) + 2;
        const uint16_t c = px_pal_sw[z == w3h.lit ? PC_SPEC : zf > 0.6f ? PC_WALL : zf > 0.25f ? PC_WALL2 : PC_BLOBM];
        const int32_t xa = (int32_t)(bx + 0.5f), xb = (int32_t)(bx + len + 0.5f);
        int32_t prev = 0;
        for (X = xa; X <= xb && X < 240; X++) {
            const float t = ((float)X - bx) / len;
            const int32_t y = (int32_t)(by - w3_at(w3h.which, w3h.table, zf, t < 0.0f ? 0.0f : t > 1.0f ? 1.0f : t) * a2 + 0.5f);
            int32_t ya = X == xa ? y : prev < y ? prev + 1 : y, yb = X == xa ? y : prev > y ? prev - 1 : y, r;
            if (ya > yb) { r = ya; ya = yb; yb = r; }    /* (steep: the column's part of the climb, unbroken) */
            prev = y;
            if (X < 0)
                continue;
            if (z == w3h.lit) {
                top[X] = (int16_t)ya;
                bot[X] = (int16_t)yb;
            }
            for (r = ya; r < hz[X] && r < floor_y; r++)  /* the line, then dark under it: what is behind, hidden */
                if (r >= y0 && r < ye)
                    cv[(r - y0) * 240 + X] = r <= yb ? c : bg;
            if (ya < hz[X])
                hz[X] = (int16_t)ya;
        }
    }
    for (X = 0; X < 240; X++) {                          /* the lit line again, over the ones in front: whole, bold */
        int32_t r;
        for (r = top[X] - 1; r <= bot[X] + 1; r++)
            if (r >= y0 && r < ye)
                cv[(r - y0) * 240 + X] = px_pal_sw[r < top[X] ? PC_BLOB2 : PC_SPEC];
    }
    if (w3h.ghost > 0.05f) {                             /* its detuned twin, sliding along it, dotted */
        const float zf = (float)w3h.lit / (float)(W3_N - 1), k = 1.0f - 0.2f * zf;
        const float bx = 2.0f * (w3h.x0 + 1.0f + w3h.depx * zf), by = 2.0f * (w3h.y1 - 1.0f - w3h.amp * k - w3h.depy * zf);
        const float len = 2.0f * w3h.fw * k, sh = w3h.ghost * 0.1f * mm_sin_turns(bs.t * 0.5f);
        for (X = (int)(bx + 0.5f); X <= (int)(bx + len) && X < 240; X += 3) {
            const int32_t y = (int32_t)(by - w3_at(w3h.which, w3h.table, zf, ((float)X - bx) / len + sh) * 2.0f * w3h.amp * k + 0.5f);
            if (X >= 0 && y >= y0 && y < ye)
                cv[(y - y0) * 240 + X] = px_pal_sw[PC_GHOST];
        }
    }
}

static void schem_body(const drawer_t *p)                /* the wavetable in 3D, the line at the position lit */
{
    wave3d(0, p->gx0, p->gx1, p->gy0 - 2, p->gy1 + 1, proj.par[P_TABLE], sy_tel.wave_pos, pn(P_DETUNE));
}

static void schem_eyes(const drawer_t *p)                /* the filter: its curve, and where the envelope takes it */
{
    const float cut = pn(P_CUTOFF), k = 2.0f - 1.94f * pn(P_RESO), amt = pn(P_ENVAMT);
    const int ft = proj.par[P_FTYPE];
    const float fb = 0.35f + 0.6f * pn(P_RESO), band_g = k > 0.35f ? k : 0.35f;
    float v[56], v2[56];
    int i, live;
    for (live = 0; live < 2; live++) {
        const float oct = cut * 9.3f + (live ? amt * 6.0f * sy_tel.mod_env : 0.0f);
        for (i = 0; i < 56; i++) {
            /* across: 20 Hz .. 20 kHz on octaves; up: -36 .. +18 dB. Each kind its own curve (synth.c's SVF) */
            const float fo = (float)i / 55.0f * 10.0f - (oct + 0.6f), w = mm_exp2f(fo), w2 = w * w;
            const float den = (1.0f - w2) * (1.0f - w2) + w2 * k * k;
            float mag2;
            switch (ft) {
            case FT_BAND: mag2 = w2 * band_g * band_g / den; break;
            case FT_HIGH: mag2 = w2 * w2 / den; break;
            case FT_NOTCH: mag2 = (1.0f - w2) * (1.0f - w2) / den + 1e-4f; break;
            case FT_COMB: {                              /* teeth at the cutoff and its multiples */
                const float c = mm_sin_turns(w + 0.25f);
                mag2 = 0.36f * (1.0f + fb * fb + 2.0f * fb * c) / (1.0f + fb * fb - 2.0f * fb * c + 1e-4f) * 0.25f;
                break;
            }
            case FT_VOWEL: {                             /* two humps: the formants at this vowel */
                float f1, f2, m1, m2;
                const float hz = 20.0f * mm_exp2f((float)i / 55.0f * 10.0f), kv = 0.5f - 0.38f * pn(P_RESO);
                sy_vowel(oct / 9.3f, &f1, &f2);
                m1 = hz / f1 - f1 / hz;
                m2 = hz / f2 - f2 / hz;
                mag2 = 3.6f * (kv * kv / (m1 * m1 + kv * kv) + 0.36f * kv * kv / (m2 * m2 + kv * kv)) + 1e-4f;
                break;
            }
            default: mag2 = 1.0f / den; break;
            }
            (live ? v2 : v)[i] = (10.0f * mm_log2f(mag2 + 1e-9f) * 0.30103f + 36.0f) / 54.0f;
        }
    }
    curve(p, v, 56, PC_BLOB2, PC_BLOBD, 1);
    if (amt > 0.02f && sy_tel.mod_env > 0.02f)
        curve(p, v2, 56, PC_SPEC, 0, 0);                  /* where it is now, opened by the note */
    {   /* the cutoff, a marker */
        const int32_t x = p->gx0 + (int32_t)(mm_clampf((cut * 9.3f + 0.6f) / 10.0f, 0.0f, 1.0f) * (float)(p->gx1 - p->gx0));
        int32_t y;
        for (y = p->gy0; y < p->gy1; y += 2)
            px_pset(x, y, PC_TEAR);
    }
}

static void schem_mouth(const drawer_t *p)               /* the envelope: attack, decay, sustain, release */
{
    const float a = 0.05f + 0.25f * pn(P_ATTACK), d = 0.05f + 0.25f * pn(P_DECAY), r = 0.05f + 0.3f * pn(P_RELEASE);
    const float sus = pn(P_SUSTAIN), hold = 1.0f - a - d - r, w = (float)(p->gx1 - p->gx0);
    const int32_t xa = p->gx0 + (int32_t)(a * w), xd = xa + (int32_t)(d * w), xs = xd + (int32_t)(hold * w), xr = p->gx1;
    const int32_t yb = p->gy1, yt = p->gy0, ys = gy_of(p, sus);
    int32_t x, y;
    /* the shape, filled warm */
    for (x = p->gx0; x <= xr; x++) {
        float lv;
        if (x < xa)
            lv = (float)(x - p->gx0) / (float)(xa - p->gx0 + 1);
        else if (x < xd)
            lv = 1.0f - (1.0f - sus) * (float)(x - xa) / (float)(xd - xa + 1);
        else if (x < xs)
            lv = sus;
        else
            lv = sus * (1.0f - (float)(x - xs) / (float)(xr - xs + 1));
        for (y = gy_of(p, lv) + 1; y < yb; y++)
            if (px_dith(x, y, 1))
                px_pset(x, y, PC_BLOBD);
    }
    px_line(p->gx0, yb, xa, yt, PC_BLOB2);
    px_line(xa, yt, xd, ys, PC_BLOB2);
    px_line(xd, ys, xs, ys, PC_BLOB2);
    px_line(xs, ys, xr, yb, PC_BLOB2);
    for (y = yt; y < yb; y += 3) {                       /* the stages' borders */
        px_pset(xa, y, PC_WALL2);
        px_pset(xd, y, PC_WALL2);
        px_pset(xs, y, PC_WALL2);
    }
    {   /* where the loudest note is in it now: a red dot */
        const float e = sy_tel.amp_env;
        int32_t dx = -1;
        switch (sy_tel.amp_stage) {
        case 1: dx = p->gx0 + (int32_t)(e * (float)(xa - p->gx0)); break;
        case 2: dx = xa + (int32_t)(mm_clampf((1.0f - e) / (1.0f - sus + 1e-3f), 0.0f, 1.0f) * (float)(xd - xa)); break;
        case 3: dx = (xd + xs) / 2; break;
        case 4: dx = xs + (int32_t)(mm_clampf(1.0f - e / (sus + 1e-3f), 0.0f, 1.0f) * (float)(xr - xs)); break;
        default: break;
        }
        if (dx >= 0) {
            const int32_t dy = gy_of(p, e);
            for (y = dy; y < yb; y += 2)
                px_pset(dx, y, PC_SPEC);
            px_rect(dx - 1, dy - 1, 3, 3, PC_SPEC);
            px_pset(dx, dy, PC_BLOB2);
        }
    }
}

/* An LFO as drawn. The screen is redrawn a few dozen times a second: an LFO faster than a few Hz, drawn
 * where it really is, strobes (it looks slow, or still, at the top of the knob). Up to 2 Hz it is drawn as it
 * is; faster, at a speed of its own that keeps rising with the knob but stays under 8 Hz, so a faster LFO
 * always looks faster. (The sound is the real one.) which: 0 the first LFO, 1 the second; out: its phase. */
static float lfo_drawn(int which, float *phase)
{
    const int rate_p = which ? P_LFO2RATE : P_LFORATE, shape_p = which ? P_LFO2SHAPE : P_LFOSHAPE;
    const float hz = 0.05f * mm_exp2f(pn_knob(rate_p) * 9.0f + (float)(proj.par[P_MNERVE] - 50) * 0.02f * 1.5f);
    const float real_ph = which ? sy_tel.lfo2_phase : sy_tel.lfo_phase, real = which ? sy_tel.lfo2 : sy_tel.lfo;
    const int shape = proj.par[shape_p];
    if (hz <= 2.0f || shape == LFO_RANDOM || shape == LFO_DRIFT) {   /* (slow, or no pattern to strobe: as it is) */
        bs.vph[which] = real_ph;
        *phase = real_ph;
        return real;
    }
    {   /* (by the time since it was last asked: the same however many ask a frame) */
        static uint32_t moved_ms[2];
        const uint32_t now = plat_ms(), el = now - moved_ms[which];
        moved_ms[which] = now;
        bs.vph[which] += (2.0f + 6.0f * (1.0f - mm_expf(-(hz - 2.0f) / 6.0f))) * (float)(el < 100u ? el : 100u) * 0.001f;
        bs.vph[which] -= mm_floorf(bs.vph[which]);
    }
    *phase = bs.vph[which];
    return sy_lfo_shape(shape, bs.vph[which], 0.0f, 0.0f);
}

/* an LFO (VIBE's, TREMBLE's): its wave, its speed, where it is, where it goes */
static void schem_lfo(const drawer_t *p, int shape_p, int rate_p, int depth_p, int dest_p, float phase)
{
    static const char *const DEST[] = {"POS", "EYES", "PITCH", "VOL", "SHADOW", "TABLE", "DTUN", "WALLS",
                                       "TEARS", "COPY", "DUST", "SWIRL", "BURN", "MUMBL", "BTUNE"};
    _Static_assert(sizeof DEST / sizeof DEST[0] == LD_N, "a name for every LFO destination");
    const int shape = proj.par[shape_p];
    const float cycles = 1.0f + 3.0f * pn(rate_p), depth = 0.15f + 0.85f * pn(depth_p);
    float v[64];
    int i;
    for (i = 0; i < 64; i++)
        v[i] = 0.5f + 0.48f * depth * lfo_shape_at(shape, (float)i / 63.0f * cycles);
    {
        drawer_t q = *p;
        q.gx1 = p->gx1 - 26;
        px_line(q.gx0, (q.gy0 + q.gy1) / 2, q.gx1, (q.gy0 + q.gy1) / 2, PC_WALL);
        curve(&q, v, 64, PC_BLOB2, PC_BLOBD, 0);
        {   /* the dot riding the first cycle */
            const float ph = phase;
            const int32_t x = q.gx0 + (int32_t)(ph / cycles * (float)(q.gx1 - q.gx0));
            const int32_t y = gy_of(&q, 0.5f + 0.48f * depth * lfo_shape_at(shape, ph));
            px_rect(x - 1, y - 1, 3, 3, PC_SPEC);
        }
    }
    /* where it goes */
    {
        const char *to = DEST[proj.par[dest_p]];
        const int32_t w = px_text_w(to) + 1;
        px_text(p->gx1 - 22, p->gy0 + 2, "TO", PC_DIM);
        px_text(p->gx1 - (w > 22 ? w : 22), p->gy0 + 9, to, PC_TEAR);
    }
}

static void schem_vibe(const drawer_t *p) { float ph; (void)lfo_drawn(0, &ph); schem_lfo(p, P_LFOSHAPE, P_LFORATE, P_LFODEPTH, P_LFODEST, ph); }
static void schem_tremble(const drawer_t *p) { float ph; (void)lfo_drawn(1, &ph); schem_lfo(p, P_LFO2SHAPE, P_LFO2RATE, P_LFO2DEPTH, P_LFO2DEST, ph); }

static void schem_shadow(const drawer_t *p)              /* the second wave: its own table, as the body's; how it meets the first */
{
    static const char *const MEET[] = {"MIX", "FM", "RING", "SYNC"};
    _Static_assert(sizeof MEET / sizeof MEET[0] == MEET_N, "a name for every meeting");
    wave3d(1, p->gx0, p->gx1 - 26, p->gy0 - 2, p->gy1 + 1, proj.par[P_BTABLE], sy_tel.wave_pos, 0.0f);
    {   /* how they meet, and how far apart */
        char iv[6];
        int n = proj.par[P_BTUNE], j = 0;
        iv[j++] = n < 0 ? '-' : '+';
        n = n < 0 ? -n : n;
        if (n >= 10)
            iv[j++] = (char)('0' + n / 10);
        iv[j++] = (char)('0' + n % 10);
        iv[j] = 0;
        px_text(p->gx1 - 22, p->gy0 + 2, MEET[proj.par[P_BMEET]], PC_TEAR);
        px_text(p->gx1 - 22, p->gy0 + 9, iv, PC_DIM);
    }
}

/* a small picture of one frame (its table at pos), in a dark box: the sigh's from and to */
static void wave_glyph(int32_t x0, int32_t y0, float pos, uint8_t c)
{
    const int tbl = proj.par[P_TABLE];
    int32_t i, lx = 0, ly = 0;
    px_rect(x0 - 1, y0 - 1, 18, 10, PC_PANEL);
    for (i = 0; i <= 15; i++) {
        const int32_t x = x0 + i, y = y0 + 4 - (int32_t)(sy_shape(tbl, mm_clampf(pos, 0.0f, 1.0f), (float)i / 16.0f) * 3.5f);
        if (i)
            px_line(lx, ly, x, y, c);
        lx = x;
        ly = y;
    }
}

static void schem_sigh(const drawer_t *p)                /* the second envelope: up, down; where it takes the wave */
{
    const float a = proj.par[P_MATTACK] ? 0.04f + 0.3f * pn(P_MATTACK) : 0.04f + 0.3f * pn(P_ATTACK);
    const float d = 0.05f + 0.6f * pn(P_MODDEC), sweep = (float)proj.par[P_MWAVE] / 100.0f, eyes = pn(P_ENVAMT);
    const float pos = pn(P_POS);
    float v[56];
    int i;
    for (i = 0; i < 56; i++) {
        const float t = (float)i / 55.0f;
        v[i] = t < a ? t / a : mm_expf(-(t - a) / (d * 0.35f + 0.02f));
    }
    curve(p, v, 56, PC_BLOB2, PC_BLOBD, eyes > 0.02f ? 1 + (int)(eyes * 2.99f) : 0);   /* (Eyes: the fill, thicker) */
    {   /* where the loudest note's is now */
        const int32_t y = gy_of(p, sy_tel.mod_env);
        if (sy_tel.mod_env > 0.02f)
            px_rect(p->gx0 + 1, y - 1, 3, 3, PC_SPEC);
    }
    /* the wave at the note's start, and the one the sweep reaches at the top (lit if it moves) */
    wave_glyph(p->gx1 - 40, p->gy1 - 9, pos, PC_WALL2);
    {
        const int32_t xp = p->gx0 + (int32_t)(a * (float)(p->gx1 - p->gx0)) + 4;
        wave_glyph(xp < p->gx1 - 62 ? xp : p->gx1 - 62, p->gy0 + 1, pos + sweep, sweep != 0.0f ? PC_GHOST : PC_WALL2);
    }
    if (sweep != 0.0f)
        px_text(p->gx1 - 20, p->gy1 - 8, sweep > 0.0f ? "UP" : "DN", PC_DIM);
}

static void schem_tears(const drawer_t *p)               /* the delay: the taps, left, right, left, fading */
{
    const float fb = pn(P_FEEDBACK) * 0.95f, dly = pn(P_DELAY), time = 0.15f + 0.85f * pn(P_TIME), dark = pn(P_DDARK);
    const float step = time * 22.0f, h = (float)(p->gy1 - p->gy0);
    float lv = 1.0f, x = (float)p->gx0 + 2.0f;
    int k;
    px_rect(p->gx0 + 1, p->gy1 - (int32_t)h, 2, (int32_t)h, PC_WHITE);   /* the note itself */
    for (k = 0; k < 12 && x + step < (float)p->gx1; k++) {
        const int32_t bh = (int32_t)(h * lv * (0.3f + 0.7f * dly) + 0.5f);
        const float gone = mm_clampf(dark * (float)k * 0.25f, 0.0f, 1.0f);   /* (Dark: each tear darker, thinner) */
        x += step;
        lv *= k ? fb : 1.0f;
        if (bh < 1 || dly <= 0.0f)
            break;
        px_rect((int32_t)x, p->gy1 - bh, gone > 0.5f ? 1 : 2, bh,
                gone > 0.75f ? PC_BLOBD : gone > 0.4f ? PC_RAIN : k & 1 ? PC_GHOST : PC_TEAR);   /* ping, pong */
        if (k == 0 && bs.echo_flash > 0.3f)
            px_rect((int32_t)x - 1, p->gy1 - bh - 1, 4, 1, PC_BLOB2);
    }
}

static void schem_walls(const drawer_t *p)               /* the room: its tail, its brightness, its rain */
{
    const float rv = pn(P_REVERB), size = pn(P_SIZE), tone = pn(P_RTONE), rain = pn(P_GUNK);
    const float len = 0.15f + 0.85f * size;
    int32_t x, y, i;
    for (x = p->gx0; x < p->gx1; x++) {                  /* the impulse, then the tail dying away */
        const float t = (float)(x - p->gx0) / ((float)(p->gx1 - p->gx0) * len);
        const float lv = rv * mm_expf(-t * 4.0f);
        const int32_t top = gy_of(p, lv);
        if (t > 1.2f)
            break;
        for (y = top; y < p->gy1; y++)                  /* Tone: a brighter room, a brighter, denser tail */
            if (px_dith(x, y, 1 + (y == top ? 3 : (int)(tone * 2.0f))))
                px_pset(x, y, y == top ? (tone > 0.6f ? PC_BLOB3 : PC_BLOB2) : (x + y) % 5 ? PC_RAIN : PC_BLOBD);
    }
    px_rect(p->gx0, p->gy0, 2, p->gy1 - p->gy0, PC_WHITE);
    for (i = 0; i < (int)(rain * 14.0f); i++) {          /* the rain, falling through it */
        const uint32_t hh = (uint32_t)i * 2654435761u;
        const int32_t rx = p->gx0 + 4 + (int32_t)(hh % (uint32_t)(p->gx1 - p->gx0 - 6));
        const float fall = bs.t * (0.9f + (float)((hh >> 8) & 7u) * 0.1f) + (float)((hh >> 12) & 15u) / 15.0f;
        const int32_t ry = p->gy0 + (int32_t)((fall - mm_floorf(fall)) * (float)(p->gy1 - p->gy0));
        px_rect(rx, ry, 1, 2, PC_RAIN2);
    }
}

static void schem_copies(const drawer_t *p)              /* the chorus: the wave, its see-through copies sliding */
{
    const float c = pn(P_CHORUS), rate = pn(P_CHRATE), depth = pn(P_CHDEPTH), width = pn(P_CHWIDTH);
    const int n = c > 0.02f ? 1 + (int)(c * 3.0f) : 0;
    const float cx = (float)(p->gx0 + p->gx1) * 0.5f, wv = 40.0f;
    int k, i;
    for (k = n; k >= 0; k--)                            /* the far copies first, the wave in front */
        for (i = 0; i < 40; i++) {
            const int side = k & 1 ? 1 : -1;
            const float sway = k ? side * (4.0f + 14.0f * width * (float)((k + 1) / 2)) +
                                       depth * 5.0f * mm_sin_turns(bs.t * (0.3f + rate * 2.5f) + (float)k * 0.3f)
                                 : 0.0f;
            const float y = sy_shape(proj.par[P_TABLE], pn(P_POS), (float)i / 40.0f + (k ? 0.05f * (float)k : 0.0f));
            const int32_t x = (int32_t)(cx - wv * 0.5f + (float)i + sway), yy = (p->gy0 + p->gy1) / 2 - (int32_t)(y * 7.0f);
            if (x > p->gx0 && x < p->gx1)
                px_pset(x, yy, k ? (k > 2 ? PC_BLOBD : PC_GHOST) : PC_BLOB2);
        }
}

static void schem_dust(const drawer_t *p)                /* an old record: the band left, the crackle, the warble; the fry */
{
    const float tape = pn(P_TAPE), crk = pn(P_CRACKLE), du = pn(P_DUST), fry = pn(P_FRY);
    const int32_t split = p->gx1 - 26, w = split - p->gx0;
    const float lo = 0.06f + 0.22f * du, hi = 0.97f - 0.4f * du;   /* where the band starts and stops, across */
    int32_t x, i;
    for (x = p->gx0; x < split; x++) {                   /* the band: a hump between its two edges */
        const float f = (float)(x - p->gx0) / (float)w;
        float lv = f < lo ? f / lo : f > hi ? 1.0f - (f - hi) / (1.0f - hi + 0.001f) * 3.0f : 1.0f;
        lv = mm_clampf(lv, 0.0f, 1.0f) * (0.75f + tape * 0.12f * mm_sin_turns(f * 3.0f + bs.t * 0.5f));
        {
            const int32_t top = gy_of(p, lv);
            px_pset(x, top, PC_BLOB2);
            if (x & 1)
                px_rect(x, top + 1, 1, p->gy1 - top - 1, PC_BLOBD);
        }
    }
    for (i = 0; i < (int)(crk * 10.0f); i++) {          /* the crackle: specks on it, coming and going */
        const uint32_t hh = ((uint32_t)i * 2654435761u) ^ (uint32_t)(int32_t)(bs.t * 7.0f) * 40503u;
        px_pset(p->gx0 + (int32_t)(hh % (uint32_t)w), p->gy0 + 2 + (int32_t)((hh >> 9) % (uint32_t)(p->gy1 - p->gy0 - 3)),
                PC_EYE);
    }
    {   /* the fry: what goes in, what comes out */
        const float g = 1.0f + fry * fry * 24.0f;
        int32_t lx = 0, ly = 0;
        px_rect(split + 2, p->gy0, 1, p->gy1 - p->gy0, PC_WALL);
        for (i = 0; i <= 20; i++) {
            const float in = (float)i / 10.0f - 1.0f, out = mm_tanhf(in * g) / mm_tanhf(g);
            const int32_t cx = split + 5 + i, cy = (p->gy0 + p->gy1) / 2 - (int32_t)(out * (float)(p->gy1 - p->gy0) * 0.45f);
            if (i)
                px_line(lx, ly, cx, cy, fry > 0.6f ? PC_SPEC : PC_TEAR);
            lx = cx;
            ly = cy;
        }
    }
}

/* (a punch pressed while the band plays waits for its next step: its pad blinks till then) */
/* the punch pads, laid out as the black keys are (F#3 .. D#4 above, F#4 .. F#5 below); the ones punching lit,
 * a mark under it for each white beside it held (left: MORE, right: TWIST). STUTTER is REPEAT with MORE. */
static const char *const PUNCH_PAD[PU_N] = {"1/2", "X2", "STP", "REV", "RPT", "STU", "GAT", "GRN", "CRU", "SWP", "WSH", "WOB"};
static const char *const PUNCH_NAME[PU_N] = {"HALF", "DOUBLE", "STOP", "REVERSE", "REPEAT", "STUTTER", "GATE", "GRAIN", "CRUSH",
                                            "SWEEP", "WASH", "WOBBLE"};
/* each punch's symbol, 5 x 5, on its black key */
static const char *const PUNCH_ICON[PU_N][5] = {
    {"..#..", "..#..", "#.#.#", ".###.", "..#.."},   /* HALF: down */
    {"..#..", ".###.", "#.#.#", "..#..", "..#.."},   /* DOUBLE: up */
    {".....", ".###.", ".###.", ".###.", "....."},   /* STOP: a square */
    {"..#..", ".##..", "#####", ".##..", "..#.."},   /* REVERSE: back */
    {"##.##", "##.##", "##.##", "##.##", "##.##"},   /* REPEAT: again */
    {"#.#.#", "#.#.#", "#.#.#", "#.#.#", "#.#.#"},   /* STUTTER: again, faster */
    {"###.#", "#.#.#", "#.#.#", "#.#.#", "#.###"},   /* GATE: open, shut */
    {"#...#", "..#..", "#...#", ".#.#.", "#...."},   /* GRAIN: dust */
    {"...##", "...#.", ".###.", ".#...", "##..."},   /* CRUSH: stairs */
    {"##...", "..#..", "...#.", "....#", "....#"},   /* SWEEP: closing */
    {"#.#.#", ".###.", "#####", ".###.", "#.#.#"},   /* WASH: frozen */
    {".....", ".#...", "#.#.#", "...#.", "....."},   /* WOBBLE: a wave */
};
/* PUNCH: the keyboard as it is, F3 up; on each black key its punch's symbol (lit while it plays, blinking
 * while it waits for the step); the whites beside a punch light when they change it (left MORE, right TWIST) */
static void schem_punch(const drawer_t *p)
{
    static const int8_t KEYFX[NKEYS] = {-1, PU_HALF, -1, PU_DOUBLE, -1, PU_STOP, -1, -1, PU_REVERSE, -1, PU_REPEAT, -1, -1,
                                        PU_GATE, -1, PU_GRAIN, -1, PU_CRUSH, -1, -1, PU_SWEEP, -1, PU_WASH, -1, -1, PU_WOBBLE, -1};
    const int32_t x0 = p->gx0, y0 = p->gy0, h = p->gy1 - p->gy0, bh = h * 3 / 5;
    int k, w = 0, r, c;
    for (k = 0; k < NKEYS; k++) {                        /* the whites */
        const int pc = (5 + k) % 12, black = pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
        const int left = k > 0 && KEYFX[k - 1] >= 0 && (sy_tel.punch >> KEYFX[k - 1] & 1u);   /* above a punch: TWIST */
        const int right = k < NKEYS - 1 && KEYFX[k + 1] >= 0 && (sy_tel.punch >> KEYFX[k + 1] & 1u);   /* below: MORE */
        uint8_t col = PC_WALL2;
        if (black)
            continue;
        if (left || right)                              /* (beside a punch: lit, there to be pressed) */
            col = PC_WHITE;
        if (left && (sy_tel.punch_mod[KEYFX[k - 1]] & PM_TWIST))
            col = PC_PINK;
        if (right && (sy_tel.punch_mod[KEYFX[k + 1]] & PM_MORE))
            col = PC_SPEC;
        px_rect(x0 + w * 7, y0, 6, h, col);
        w++;
    }
    for (k = 0, w = 0; k < NKEYS; k++) {                 /* the blacks, over them */
        const int pc = (5 + k) % 12, black = pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
        int fx, on, waits;
        int32_t x;
        uint8_t fill, ink;
        if (!black) {
            w++;
            continue;
        }
        fx = KEYFX[k];
        x = x0 + w * 7 - 4;
        on = fx >= 0 && (sy_tel.punch >> fx & 1u);
        waits = fx >= 0 && (sy_tel.punch_wait >> fx & 1u);
        fill = on ? PC_TEAR : waits && (plat_ms() / 60u) & 1u ? PC_WHITE : PC_BG0;
        ink = on || (waits && fill == PC_WHITE) ? PC_BG0 : fx == ui.pk_fx ? PC_WHITE : PC_DIM;
        px_rect(x, y0, 7, bh, fill);
        if (fx >= 0)
            for (r = 0; r < 5; r++)
                for (c = 0; c < 5; c++)
                    if (PUNCH_ICON[fx][r][c] == '#')
                        px_pset(x + 1 + c, y0 + bh - 7 + r, ink);
    }
}

/* SAVE AS: the name, the cursor blinking under its letter; under it your sixteen places, the filled ones
 * lit, the chosen one outlined (pink: it goes over one of yours) */
static void schem_save(const drawer_t *p)
{
    const int32_t x0 = p->gx0 + 2, y0 = p->gy0 + 2, sy = p->gy0 + 12;
    char one[2] = {0, 0};
    int i;
    for (i = 0; i < PRESET_NAME; i++) {
        one[0] = ui.name[i];
        if (one[0] && one[0] != ' ')
            px_text(x0 + i * 5, y0, one, i == ui.cursor ? PC_WHITE : PC_SPEC);
    }
    if ((plat_ms() / 250u) & 1u || ui.focus_t + 600u > plat_ms())   /* (the cursor: steady while you turn) */
        px_rect(x0 + ui.cursor * 5, y0 + 7, 4, 1, PC_WHITE);
    for (i = 0; i < PRESET_SLOTS; i++) {
        const int32_t x = x0 + i * 6;
        const int full = presets.used >> i & 1u;
        if (i == ui.save_slot) {
            px_rect(x - 1, sy - 1, 7, 7, PC_WHITE);
            px_rect(x, sy, 5, 5, full ? PC_PINK : PC_BG0);
        } else {
            px_rect(x, sy, 5, 5, full ? PC_TEAR : PC_WALL2);
            if (!full)
                px_rect(x + 1, sy + 1, 3, 3, PC_BG0);
        }
    }
}

/* a round step: d 3 (a plus) or 4/5 (corners cut); ring: only its edge */
static void step_dot(int32_t x, int32_t y, int32_t d, uint8_t c, int ring)
{
    int32_t i, j;
    for (j = 0; j < d; j++)
        for (i = 0; i < d; i++) {
            const int corner = (i == 0 || i == d - 1) && (j == 0 || j == d - 1);
            const int edge = i == 0 || j == 0 || i == d - 1 || j == d - 1;
            if (corner || (ring && !edge))
                continue;
            px_pset(x + i, y + j, c);
        }
}

static void schem_deck(const drawer_t *p)                /* the drums: round steps, cold colours, the playhead */
{
    /* kick: the blob's pale blue; snare and clap: a tear's; hats: rain; bass: the ghost's violet */
    static const uint8_t HIT[4] = {PC_BLOB2, PC_TEAR, PC_RAIN2, PC_GHOST};
    static const uint8_t SOFT[4] = {PC_BLOB0, PC_RAIN, PC_RAIN, PC_BLOBD};
    const int s = sy_tel.drums_on ? sy_tel.style : proj.par[P_STYLE], steps = sy_style_steps(s);
    const int fill = sy_tel.drums_on && (sy_tel.bar & 3u) == 3u;
    const float cw = (float)(p->gx1 - p->gx0) / (float)steps;
    const int32_t d = cw >= 6.0f ? 5 : 4;                  /* (24 steps: 4, still round, nearly touching) */
    int r, k;
    for (r = 0; r < 4; r++)
        for (k = 0; k < steps; k++) {
            const float sw = (k & 1) ? mm_minf(pn(P_SWING) * 0.4f + 0.0f, 0.6f) * cw : 0.0f;   /* swing: late */
            const uint32_t hh = (uint32_t)(k * 2654435761u + (uint32_t)r * 40503u);
            const float hu = pn(P_HUMAN) * ((float)((hh >> 12) & 7u) - 3.5f) * 0.3f;   /* human: unsteady */
            const int32_t x = p->gx0 + (int32_t)((float)k * cw + (cw - (float)d) * 0.5f + sw + hu), y = p->gy0 + r * 5;
            const int here = sy_tel.drums_on && k == sy_tel.step;
            char c;
            if (r == 0)
                c = sy_style_step(s, SY_TR_KICK, fill, k);
            else if (r == 1)
                c = (c = sy_style_step(s, SY_TR_SNARE, fill, k)) != '.' ? c : sy_style_step(s, SY_TR_CLAP, fill, k);
            else if (r == 2)
                c = (c = sy_style_step(s, SY_TR_HAT, fill, k)) != '.' ? c : sy_style_step(s, SY_TR_OHAT, fill, k);
            else
                c = sy_style_step(s, SY_TR_BASS, fill, k);
            if (c == '.' || (r == 3 && c == '_'))
                step_dot(x, y, d, here ? PC_DIM : (r == 3 && c == '_') ? PC_BLOBD : PC_GRID, 1);   /* empty: a ring */
            else
                step_dot(x, y, d, here ? PC_SPEC : (c == 'x' || r == 3) ? HIT[r] : SOFT[r], 0);
        }
    if (sy_tel.drums_on) {                               /* the playhead: a pale glint under the step */
        const int32_t x = p->gx0 + (int32_t)((float)sy_tel.step * cw + (cw - (float)d) * 0.5f);
        px_rect(x + 1, p->gy0 + 20, d - 2 > 1 ? d - 2 : 1, 1, PC_SPEC);
    }
}

/* the mixer: the tempo (a pendulum, swinging at it), then three channel strips, each a fader (its level)
 * and a meter (what comes through it now) */
static void schem_mix(const drawer_t *p)
{
    static const uint8_t CH[3] = {P_SYNTH, P_DRUMS, P_BASS};
    static float hold[3];
    int i;
    {
        const int32_t px0 = 3 + 8, top = p->gy0, h = p->gy1 - p->gy0;
        const float sw = mm_sin_turns(bs.t * (float)proj.par[P_TEMPO] / 120.0f);   /* (one swing a beat) */
        const int32_t bx = px0 + (int32_t)(sw * 7.0f), by = top + h - 3;
        px_line(px0, top, bx, by, PC_GRID);
        px_rect(bx - 1, by - 1, 3, 3, PC_BLOB2);
        px_rect(px0 - 1, top, 3, 1, PC_WALL);
    }
    for (i = 0; i < 3; i++) {
        const int32_t x = 3 + (i + 1) * 29 + 8, h = p->gy1 - p->gy0;
        const float lv = mm_clampf(sy_tel.lvl[i] * 1.6f, 0.0f, 1.0f);
        const int32_t fy = gy_of(p, pn(CH[i]));
        int32_t y, mh;
        hold[i] = lv > hold[i] ? lv : hold[i] * 0.94f;
        px_rect(x, p->gy0, 1, h, PC_GRID);                  /* the fader's slot */
        px_rect(x - 3, fy - 1, 7, 3, PC_BLOB2);              /* its cap */
        px_rect(x - 2, fy, 5, 1, PC_BLOB3);
        mh = (int32_t)(hold[i] * (float)h + 0.5f);          /* the meter beside it */
        for (y = 0; y < h; y += 2)
            px_rect(x + 6, p->gy1 - y - 1, 4, 1, y < mh ? (y > h * 3 / 4 ? PC_SPEC : PC_TEAR) : PC_GRID);
    }
}

/* the arpeggiator: the next steps as a roll, low notes down, high up; the one playing lit; gate as length */
static void schem_arp(const drawer_t *p)
{
    uint8_t held[16];
    const int nh = sy_arp_held(held, 16), steps = 16;
    const float cw = (float)(p->gx1 - p->gx0) / (float)steps, gate = pn(P_ARPGATE);
    int k, lo = 127, hi = 0;
    uint32_t base;
    if (!ui.arp || nh == 0) {
        px_text(p->gx0 + 2, p->gy0 + 6, ui.arp ? "HOLD SOME KEYS" : "ARP IS OFF", PC_DIM);
        return;
    }
    base = sy_tel.arp_seq > 0u ? sy_tel.arp_seq - 1u : 0u;
    base -= base % (uint32_t)steps;                        /* the page of 16 the playing step is on */
    for (k = 0; k < steps; k++) {
        const int n = sy_arp_note(nh, (int)(base + (uint32_t)k));
        lo = n >= 0 && n < lo ? n : lo;
        hi = n > hi ? n : hi;
    }
    if (hi == lo)
        hi = lo + 1;
    for (k = 0; k < steps; k++) {
        const int n = sy_arp_note(nh, (int)(base + (uint32_t)k));
        const int now = sy_tel.arp_seq > 0u && base + (uint32_t)k == sy_tel.arp_seq - 1u;
        const int32_t x = p->gx0 + (int32_t)((float)k * cw), y = gy_of(p, 0.08f + 0.84f * (float)(n - lo) / (float)(hi - lo));
        const int32_t w = (int32_t)(cw * gate) > 2 ? (int32_t)(cw * gate) : 2;
        if (n < 0)
            continue;
        px_rect(x, y - 1, w, 3, now ? PC_SPEC : PC_BLOB2);
        px_pset(x, y - 1, PC_BLOBD);                        /* (rounded) */
        px_pset(x, y + 1, PC_BLOBD);
        if (proj.par[P_ARPMODE] == ARP_STAB) {              /* a stab: the whole chord, stacked */
            int c;
            for (c = 1; c < nh && c < 4; c++)
                px_rect(x, y - 1 - c * 3, w, 2, now ? PC_SPEC : PC_TEAR);
        }
    }
}

/* the loop: every note as a bar along the loop, low notes down, high up; the playhead (red while it
 * records); with its steps out (SEQ held, or its page staying), the bar on show and its 16 steps */
static void schem_loop(const drawer_t *p)
{
    int n, i, lo = 127, hi = 0;
    const sy_ev_t *ev = sy_loop_events(&n);
    const int lt = sy_tel.loop_ticks ? sy_tel.loop_ticks : SY_TPB, w = p->gx1 - p->gx0;
    const int steps = step_mode(), bar = ui.loop_bar, bars = lt / SY_TPB;
    for (i = 0; i < n; i++) {
        lo = ev[i].note < lo ? ev[i].note : lo;
        hi = ev[i].note > hi ? ev[i].note : hi;
    }
    if (hi - lo < 12) {
        lo = (lo + hi) / 2 - 6;
        hi = lo + 12;
    }
    for (i = 1; i < bars; i++)                           /* the bars' seams */
        px_rect(p->gx0 + i * w / bars, p->gy0, 1, p->gy1 - p->gy0, PC_GRID);
    if (steps) {                                         /* the bar the white keys are, and its steps */
        const int32_t bx = p->gx0 + bar * w / bars, bw = w / bars;
        int k;
        for (k = 0; k < 16; k++) {
            const int32_t sx = bx + k * bw / 16;
            const int sel = sy_tel.loop_sel == bar * 16 + k;
            px_rect(sx, p->gy1 + 1, bw / 16 > 1 ? bw / 16 - 1 : 1, 1, sel ? PC_SPEC : k % 4 ? PC_WALL : PC_BLOB0);
        }
        px_rect(bx, p->gy0, 1, p->gy1 - p->gy0, PC_TEAR);
        px_rect(bx + bw - 1, p->gy0, 1, p->gy1 - p->gy0, PC_TEAR);
    }
    for (i = 0; i < n; i++) {
        const sy_ev_t *e = &ev[i];
        const int32_t x = p->gx0 + (int32_t)e->t * w / lt;
        const int32_t len = e->len ? (int32_t)e->len * w / lt : 2;
        const int32_t y = gy_of(p, 0.08f + 0.84f * (float)(e->note - lo) / (float)(hi - lo));
        const int sel = sy_tel.loop_sel >= 0 && e->t / 12 == (uint16_t)sy_tel.loop_sel;
        if ((int)e->t >= lt)
            continue;
        px_rect(x, y - 1, len > 1 ? len : 2, 2, sel ? PC_SPEC : (e->flags & 1u) ? PC_BLOB3 : PC_BLOB2);
    }
    if (sy_tel.drums_on) {                               /* the playhead */
        const int32_t x = p->gx0 + (int32_t)sy_tel.loop_pos * w / lt;
        int32_t y;
        for (y = p->gy0; y < p->gy1; y += sy_tel.rec == 2 ? 1 : 2)
            px_pset(x, y, sy_tel.rec == 2 ? PC_RED : PC_SPEC);
    }
    if (sy_tel.rec == 1) {                               /* counting in: four lights, one a beat */
        int k;
        for (k = 0; k < 4; k++)
            px_rect((p->gx0 + p->gx1) / 2 - 10 + k * 6, (p->gy0 + p->gy1) / 2 - 1, 4, 4, k <= sy_tel.count ? PC_RED : PC_DIM);
    } else if (!n) {
        px_text(p->gx0 + 2, p->gy0 + 6, "REC: PLAY IT IN", PC_DIM);
    }
}

static void schem_swirl(const drawer_t *p)               /* the phaser: its notches, sweeping; a flanger: a comb's many */
{
    const float amt = pn(P_SWIRL), dep = pn(P_SWDEPTH), fb = pn(P_SWFB);
    const float fl = fb > 0.6f ? (fb - 0.6f) * 2.5f : 0.0f;
    const float u = 0.5f + (0.5f * mm_sin_turns(bs.t * 0.05f * mm_exp2f(pn(P_SWRATE) * 7.0f))) * dep;
    float v[56];
    int i;
    for (i = 0; i < 56; i++) {
        const float x = (float)i / 55.0f;
        const float ph = fl > 0.5f ? (x * (3.0f + 5.0f * (1.0f - u))) : (x - u * 0.6f) * 2.2f;   /* (a comb: many teeth, moving apart) */
        const float notch = 0.5f + 0.5f * mm_sin_turns(ph + 0.25f);
        v[i] = 0.75f - amt * 0.6f * (1.0f - notch) * (1.0f - notch) * (0.6f + 0.4f * fb);
    }
    curve(p, v, 56, PC_BLOB2, PC_BLOBD, 1);
}

static void schem_burn(const drawer_t *p)                /* a wave through it: clipped, lopsided; then in steps */
{
    const float b = pn(P_BURN), tone = pn(P_BNTONE), cr = pn(P_BNCRUSH), rt = pn(P_BNRATE);
    const float g = 1.0f + 30.0f * b * b, lim = 1.5f - 0.7f * b, q = mm_exp2f(1.0f + 4.0f * (1.0f - cr));
    const int hold = 1 + (int)(rt * rt * 12.0f);
    float v[56], y = 0.0f, lp = 0.0f;
    int i;
    for (i = 0; i < 56; i++) {
        if (i % hold == 0) {
            y = mm_sin_turns((float)i / 28.0f) * 0.8f;
            if (b > 0.0f) {
                y = mm_clampf(y * g + 0.2f * b, -lim, lim);
                y = (y - y * y * y * (4.0f / 27.0f)) * 0.9f;
            }
            if (cr > 0.0f)
                y = mm_floorf(y * q + 0.5f) / q;
        }
        lp += (b > 0.0f ? 0.25f + 0.75f * tone : 1.0f) * (y - lp);
        v[i] = 0.5f + 0.45f * mm_clampf(lp, -1.0f, 1.0f);
    }
    curve(p, v, 56, b > 0.5f ? PC_RED : PC_BLOB2, PC_BLOBD, 0);
}

static void schem_mumble(const drawer_t *p)              /* its peak, where it is now; under it what moves it */
{
    static const float PAT[8] = {0.15f, 0.9f, 0.45f, 1.0f, 0.3f, 0.75f, 0.05f, 0.6f};
    const float amt = pn(P_MUMBLE), range = pn(P_MBRANGE), k = 2.0f - 1.9f * pn(P_MBRESO);
    const int way = proj.par[P_MBWAY];
    const float beats = bs.t * (float)proj.par[P_TEMPO] / 60.0f;
    const float u = way == MB_BEAT ? PAT[(sy_tel.drums_on ? sy_tel.step : (int)(beats * 4.0f)) & 7]
                  : way == MB_LFO ? 0.5f - 0.5f * mm_sin_turns(beats * 0.25f + 0.25f) : mm_minf(sy_tel.amp_env * 1.5f, 1.0f);
    float v[56];
    int i;
    for (i = 0; i < 56; i++) {
        const float w = mm_exp2f(((float)i / 55.0f - 0.08f - u * range * 0.8f) * 9.0f), w2 = w * w;
        const float db = 10.0f * mm_log2f(1.0f / ((1.0f - w2) * (1.0f - w2) + w2 * k * k)) * 0.30103f;
        v[i] = 0.6f + amt * mm_clampf(db, -36.0f, 18.0f) / 54.0f;
    }
    curve(p, v, 56, PC_BLOB2, PC_BLOBD, 1);
    if (way == MB_BEAT)                                  /* (the beat's pattern, the step it is on lit) */
        for (i = 0; i < 8; i++)
            px_rect(p->gx0 + 2 + i * 6, p->gy1 - (int32_t)(PAT[i] * 5.0f), 4, 1,
                    (((sy_tel.drums_on ? sy_tel.step : (int)(beats * 4.0f)) & 7) == i) ? PC_SPEC : PC_WALL2);
}

/* the four macro dials, centred on row cy; dial `lit` (0..3, -1 none) is the one being turned */
static void macro_dials(int32_t cy, int lit_k)
{
    static const int8_t KP[4] = {P_MEYES, P_MBITE, P_MNERVE, P_MROOM};   /* (one quiet colour, the drawer's: the blob shows what they do) */
    int k, j;
    for (k = 0; k < 4; k++) {
        const int32_t cx = 14 + k * 30;
        const float v = mac(KP[k]), a = 0.375f * v;      /* (-1 .. 1: three quarters of a turn, the middle up) */
        const int hot = lit_k == k;
        for (j = 0; j <= 40; j++) {                      /* the ring, two thick, lit from the middle to where it is */
            const float u = -1.0f + (float)j / 20.0f, t = 0.375f * u;
            const int lit = v >= 0.0f ? (u >= 0.0f && u <= v + 0.02f) : (u <= 0.0f && u >= v - 0.02f);
            int rr;
            for (rr = 0; rr < 2; rr++) {
                const float sx = mm_sin_turns(t) * (8.5f - (float)rr), sy = mm_sin_turns(t + 0.25f) * (8.5f - (float)rr);
                px_pset(cx + (int32_t)(sx + (sx < 0.0f ? -0.5f : 0.5f)), cy - (int32_t)(sy + (sy < 0.0f ? -0.5f : 0.5f)), lit ? PC_BLOB2 : PC_WALL2);
            }
        }
        px_rect(cx, cy - 11, 1, 2, PC_DIM);              /* (the middle's mark: the sound as it was made) */
        px_line(cx, cy, cx + (int32_t)(mm_sin_turns(a) * 5.6f + (mm_sin_turns(a) < 0.0f ? -0.5f : 0.5f)),
                cy - (int32_t)(mm_sin_turns(a + 0.25f) * 5.6f + (mm_sin_turns(a + 0.25f) < 0.0f ? -0.5f : 0.5f)), hot ? PC_WHITE : PC_BLOB2);
        px_rect(cx - 1, cy - 1, 2, 2, hot ? PC_WHITE : PC_BLOB2);
    }
}

static void schem_macro(const drawer_t *p)               /* the macros: four dials, the middle the sound as it is made */
{
    macro_dials((p->gy0 + p->gy1) / 2 + 2, plat_ms() - ui.focus_t < 1500u ? ui.touched : -1);
}

#if BOARD_SMK37
/* the SMK-37's K5..K8 turn the macros over any page: while one turns, the four dials in a strip at the bottom,
 * over the drawer, that one lit (the macros' own drawer open: it shows them already) */
static void draw_macro_strip(void)
{
    if (!ui.mac_t || plat_ms() - ui.mac_t >= 1500u || (ui.panel && ui.page == PG_MACRO))
        return;
    px_rect(0, PX_H - 24, PX_W, 24, PC_BG0);
    px_rect(0, PX_H - 25, PX_W, 1, PC_GRID);
    w3h.clip_y1 = 2 * (PX_H - 25);                       /* (the wavetable's lines, drawn later at full size: above it) */
    macro_dials(PX_H - 11, ui.mac_k);
}
#endif

static void schem_setup(const drawer_t *p)               /* the glide: a note sliding to the next */
{
    const float gl = pn(P_GLIDE);
    float v[48];
    int i;
    for (i = 0; i < 48; i++) {
        const float t = (float)i / 47.0f;
        v[i] = t < 0.3f ? 0.2f : 0.2f + 0.6f * (1.0f - mm_expf(-(t - 0.3f) / (0.01f + gl * 0.3f)));
    }
    curve(p, v, 48, PC_BLOB2, PC_BLOBD, 0);
    {
        static char o[12] = "OUT ";
        int i;
        for (i = 0; SW_MOUT[proj.par[P_MIDIOUT]][i] && i < 7; i++)
            o[4 + i] = SW_MOUT[proj.par[P_MIDIOUT]][i];
        o[4 + i] = 0;
        px_text(p->gx1 - 30, p->gy1 - 6, o, proj.par[P_MIDIOUT] ? PC_TEAR : PC_DIM);
    }
    px_text(p->gx1 - 30, p->gy0 + 1, proj.par[P_MIDICH] ? "CH ONE" : "CH ALL", PC_DIM);
}

static int preset_card(void) { return ui.preset_t && plat_ms() - ui.preset_t < 2600u; }

/* PRESETS: a whole sound at once. Its card: its name, which of the eight, and what it brought (its
 * wave, its filter, its envelope), so it is plain that everything changed, not just the wave. */
static void draw_preset_card(int32_t y0)
{
    drawer_t q;
    float v[33];
    int i;
    px_text(3, y0 + 3, "PRESET", PC_BLOB2);
    {
        const char *nm = mood_name(ui.mood);
        px_text(PX_W - 3 - px_text_w(nm) > 36 ? PX_W - 3 - px_text_w(nm) : 36, y0 + 3, nm, PC_WHITE);
    }
    {   /* its kind, and where it sits among that kind's presets */
        const int cat = mood_cat(ui.mood);
        const char *cn = cat == CAT_MINE ? "MINE" : CAT_NAME[cat];
        int k = 0;
        px_text(3, y0 + 10, cn, PC_TEAR);
        for (i = 0; i < mood_n(); i++)
            if (mood_used(i) && mood_cat(i) == cat) {
                px_rect(4 + px_text_w(cn) + 3 + k * 5, y0 + 12, 3, 2, i == ui.mood ? PC_SPEC : PC_GRID);
                k++;
            }
    }
    q.y0 = y0;
    q.gy0 = y0 + 19;
    q.gy1 = y0 + 34;
    for (i = 0; i < 3; i++) {
        static const char *const NAME[3] = {"WAVE", "FILTER", "ENV"};
        int k;
        q.gx0 = 3 + i * 39;
        q.gx1 = q.gx0 + 34;
        px_rect(q.gx0 - 1, q.gy0 - 1, 37, q.gy1 - q.gy0 + 3, PC_BG0);
        for (k = 0; k < 33; k++) {
            const float t = (float)k / 32.0f;
            if (i == 0) {
                v[k] = 0.5f + 0.45f * sy_shape(proj.par[P_TABLE], pn(P_POS), t);
            } else if (i == 1) {
                const float kk = 2.0f - 1.94f * pn(P_RESO), w = mm_exp2f(t * 10.0f - (pn(P_CUTOFF) * 9.3f + 0.6f)), w2 = w * w;
                v[k] = (10.0f * mm_log2f(1.0f / ((1.0f - w2) * (1.0f - w2) + w2 * kk * kk)) * 0.30103f + 36.0f) / 54.0f;
            } else {
                const float a = 0.05f + 0.25f * pn(P_ATTACK), d = 0.05f + 0.25f * pn(P_DECAY), r = 0.05f + 0.3f * pn(P_RELEASE);
                const float su = pn(P_SUSTAIN), hs = 1.0f - r;
                v[k] = t < a ? t / a : t < a + d ? 1.0f - (1.0f - su) * (t - a) / d : t < hs ? su : su * (1.0f - (t - hs) / r);
            }
        }
        curve(&q, v, 33, PC_BLOB2, PC_BLOBD, 1);
        px_text(q.gx0, y0 + 37, NAME[i], PC_DIM);
    }
}

/* a button's pages as a dock along the bottom of the drawer, in the order the button goes round them, the
 * open one lit. When they don't all fit across (FX's seven): in groups, each as many as fit, an arrow to the
 * others; a group's pages stay where they are while you go round them. */
#define DOCK_H 9
static int has_dock(int pg) { return PAGE_AGAIN[pg] >= 0; }
static void draw_dock(int32_t yb)                        /* yb: the drawer's bottom */
{
    int8_t pgs[8];
    int32_t w[8];
    int n = 0, pg = ui.page, k, cur = 0, lo, hi;
    const int32_t y = yb - DOCK_H;
    if (!has_dock(pg) || y >= PX_H)
        return;
    while (PAGE_NTH[pg] && n++ < 8)                      /* (round to its button's first) */
        pg = PAGE_AGAIN[pg];
    n = 0;
    do {
        if (pg == ui.page)
            cur = n;
        pgs[n] = (int8_t)pg;
        w[n] = px_text_w(PAGE_NAME[pg]) + 4;
        n++;
        pg = PAGE_AGAIN[pg];
    } while (pg >= 0 && pg != pgs[0] && n < 8);
    hi = n - 1;                                          /* (the groups, from the last back: as many as fit, room for the arrows) */
    for (;;) {
        int32_t used = w[hi] + (hi + 1 < n ? 6 : 0);
        lo = hi;
        while (lo > 0 && used + 1 + w[lo - 1] + (lo - 1 > 0 ? 6 : 0) <= PX_W - 4)
            used += 1 + w[--lo];
        if (cur >= lo || lo == 0)
            break;
        hi = lo - 1;
    }
    px_rect(0, y - 1, PX_W, DOCK_H + 1, PC_BG0);         /* (the dock: its own darkest strip, a line over it, apart from the knobs) */
    px_rect(0, y, PX_W, 1, PC_WALL);
    {
        int32_t x = 2;
        if (lo > 0) {                                    /* (more before: an arrow) */
            px_line(x + 3, y + 2, x, y + 5, PC_WALL2);
            px_line(x, y + 5, x + 3, y + 8, PC_WALL2);
            x += 6;
        }
        for (k = lo; k <= hi; k++) {
            const int on = k == cur;
            if (on)                                      /* (the open one: a lit key, its name dark on it) */
                px_rect(x, y + 1, w[k], DOCK_H - 1, PC_BLOB2);
            px_text(x + 2, y + 2, PAGE_NAME[pgs[k]], on ? PC_BG0 : PC_WALL2);
            x += w[k] + 1;
        }
        if (hi + 1 < n) {                                /* (more after: an arrow) */
            const int32_t ax = PX_W - 6;
            px_line(ax, y + 2, ax + 3, y + 5, PC_WALL2);
            px_line(ax + 3, y + 5, ax, y + 8, PC_WALL2);
        }
    }
}

static void draw_panel(const geo_t *g)
{
    drawer_t p;
    const uint32_t now = plat_ms(), since = now - ui.focus_t;
    int i;
    p.y0 = (int32_t)g->drawer;
    const int32_t tall = (int32_t)(bs.panel_h - (float)PANEL_H + 0.5f) - (has_dock(ui.page) ? DOCK_H : 0);   /* (the extra height: under the picture; the dock under the knobs) */
    if (p.y0 >= PX_H)
        return;
    px_rect(0, p.y0 < 0 ? 0 : p.y0, PX_W, PX_H - (p.y0 < 0 ? 0 : p.y0), PC_PANEL);   /* (plain dark: nothing across it) */
    px_rect(0, p.y0, PX_W, 1, PC_GRID);
    if (preset_card()) {
        draw_preset_card(p.y0);
        return;
    }
    /* the page's name and what it is set to; a button with more pages: their tabs, standing on the drawer */
    const int tabbed = 0;                               /* (the page's name stays at the top; its pages are in the dock) */
    const int32_t dots_w = 0;
    px_text(3, p.y0 + 3, PAGE_NAME[ui.page], PC_BLOB2);
    draw_dock(p.y0 + (int32_t)(bs.panel_h + 0.5f));
    {
        const char *what = 0;
        switch (ui.page) {
        case PG_BODY: what = SY_TABLE_NAME[proj.par[P_TABLE]]; break;
        case PG_PUNCH: {                                 /* the buffer one playing, else the newest tone one, else how */
            int fx = sy_tel.punch_buf;
            for (i = PU_N - 1; fx < 0 && i >= 0; i--)
                if (!PU_IS_BUF(i) && (sy_tel.punch >> i & 1u))
                    fx = i;
            what = fx >= 0 ? PUNCH_NAME[fx] : ui.pk_fx >= 0 ? PUNCH_NAME[ui.pk_fx] : "HOLD + A KEY";
            break;
        }
        case PG_VIBE: what = LFO_SHAPE_NAME[proj.par[P_LFOSHAPE]]; break;
        case PG_DECK: what = sy_style_name(proj.par[P_STYLE]); break;
        case PG_ARP: what = ARP_RATE_NAME[proj.par[P_ARPRATE]]; break;
        case PG_SHADOW: what = SY_TABLE_NAME[proj.par[P_BTABLE]]; break;
        case PG_TREMBLE: what = LFO_SHAPE_NAME[proj.par[P_LFO2SHAPE]]; break;
        case PG_EYES: {
            static const char *const KIND[] = {"LOW", "BAND", "HIGH", "NOTCH", "COMB", "VOWEL"};
            _Static_assert(sizeof KIND / sizeof KIND[0] == FT_N, "a name for every filter");
            what = KIND[proj.par[P_FTYPE]];
            break;
        }
        case PG_SAVE: {                                  /* the place: empty, or whose it was */
            static char was[PRESET_NAME + 1];
            const int sl = ui.save_slot;
            if (presets.used >> sl & 1u) {
                int n = 0;
                for (const char *q = "OVER "; *q; q++)
                    was[n++] = *q;
                for (i = 0; i < PRESET_NAME - 5 && presets.slot[sl].name[i]; i++)
                    was[n++] = presets.slot[sl].name[i];
                was[n] = 0;
                what = was;
            } else
                what = "EMPTY";
            break;
        }
        case PG_LOOP: what = sy_tel.rec == 2 ? "REC" : sy_tel.rec == 1 ? "READY" : sy_tel.loop_sel >= 0 ? "STEP" : "ALL"; break;
        default: break;
        }
        if (what) {
            char b[24];
            const int32_t room = PX_W - 3 - (3 + px_text_w(PAGE_NAME[ui.page]) + 6) - dots_w;
            int n = 0;
            while (what[n] && n < 23 && (n + 1) * 5 - 1 <= room)
                n++;
            for (i = 0; i < n; i++)
                b[i] = what[i];
            b[n] = 0;
            px_text(tabbed ? 3 : PX_W - 3 - px_text_w(b), p.y0 + 3, b, PC_DIM);   /* (tabbed: where its name was) */
        }
    }
    p.gx0 = 4;
    p.gx1 = PX_W - 5;
    p.gy0 = p.y0 + 12;
    p.gy1 = ui.page == PG_PUNCH ? p.y0 + 41 : p.y0 + 30 + tall;   /* (no knob row: the whole drawer) */
    grid(&p);
    switch (ui.page) {
    case PG_MACRO: schem_macro(&p); break;
    case PG_SWIRL: schem_swirl(&p); break;
    case PG_BURN: schem_burn(&p); break;
    case PG_MUMBLE: schem_mumble(&p); break;
    case PG_BODY: schem_body(&p); break;
    case PG_EYES: schem_eyes(&p); break;
    case PG_MOUTH: schem_mouth(&p); break;
    case PG_VIBE: schem_vibe(&p); break;
    case PG_TEARS: schem_tears(&p); break;
    case PG_WALLS: schem_walls(&p); break;
    case PG_COPIES: schem_copies(&p); break;
    case PG_DUST: schem_dust(&p); break;
    case PG_PUNCH: schem_punch(&p); break;
    case PG_DECK: schem_deck(&p); break;
    case PG_MIX: schem_mix(&p); break;
    case PG_ARP: schem_arp(&p); break;
    case PG_LOOP: schem_loop(&p); break;
    case PG_SHADOW: schem_shadow(&p); break;
    case PG_SIGH: schem_sigh(&p); break;
    case PG_TREMBLE: schem_tremble(&p); break;
    case PG_SAVE: schem_save(&p); break;
    default: schem_setup(&p); break;
    }
    /* the knobs: a name over a meter, the one being turned lit up */
    for (i = 0; i < 4; i++) {
        const int k = PAGE_KNOB[ui.page][i];
        const int32_t x = 3 + i * 29, y = p.y0 + 32 + tall;   /* (the name 6 high, the meter under it) */
        const int hot = ui.touched == i && since < 1500u;
        const sy_param_t *sp;
        float v;
        int32_t w;
        if (k == K_NONE && ui.page == PG_LOOP) {         /* the stepped step: its note, length, velocity */
            int n, j;
            const sy_ev_t *ev = sy_loop_events(&n);
            float lv = 0.0f;
            for (j = 0; j < n; j++)                      /* (no step chosen: the whole loop, its first note shows) */
                if (sy_tel.loop_sel < 0 ? j == 0 : ev[j].t / 12 == (uint16_t)sy_tel.loop_sel)
                    lv = i == 0 ? (float)ev[j].note / 127.0f : i == 1 ? (float)ev[j].len / 96.0f : (float)ev[j].vel / 127.0f;
            px_text(x, y, PAGE_LABEL[ui.page][i], hot ? PC_WHITE : n ? PC_DIM : PC_GRID);
            px_rect(x, y + 8, 26, 2, PC_GRID);
            w = (int32_t)(mm_clampf(lv, 0.0f, 1.0f) * 26.0f + 0.5f);
            px_rect(x, y + 8, w, 2, hot ? PC_SPEC : PC_TEAR);
            continue;
        }
        if (k == K_NONE && ui.page == PG_SAVE) {         /* SAVE AS: what each knob does, no meter */
            px_text(x, y, PAGE_LABEL[ui.page][i], hot ? PC_WHITE : PC_DIM);
            continue;
        }
        if (k == K_NONE)
            continue;
        sp = sy_param_info(k);
        v = (float)(proj.par[k] - sp->lo) / (float)(sp->hi - sp->lo);
        px_text(x, y, PAGE_LABEL[ui.page][i], hot ? PC_WHITE : PC_DIM);
        px_rect(x, y + 8, 26, 2, PC_GRID);
        w = (int32_t)(v * 26.0f + 0.5f);
        if (sp->hi - sp->lo <= 16) {                     /* a few choices: one notch lit */
            const int32_t nw = 26 / (sp->hi - sp->lo + 1) > 1 ? 26 / (sp->hi - sp->lo + 1) : 1;
            px_rect(x + (int32_t)(v * (float)(26 - nw)), y + 8, nw, 2, hot ? PC_SPEC : PC_TEAR);
        } else {
            px_rect(x, y + 8, w, 2, hot ? PC_SPEC : PC_TEAR);
            if (w > 0)
                px_rect(x + w - 1, y + 8, 1, 2, PC_BLOB2);
        }
    }
}

static void draw_xp(void)
{
    const uint32_t lv = xp_level(proj.xp), a = xp_for(lv), b = xp_for(lv + 1u);
    const int32_t w = (int32_t)((float)(proj.xp - a) / (float)(b - a) * 118.0f);
    px_rect(1, 0, w, 1, PC_XP);
}


/* CAPTIONS: in their own band at the top (right of the cassette when it is up), dark, a line under it, so
 * they never sit on the blob. The tempo, just turned or tapped: its number, big. */
static void cap_band(int32_t x0, int32_t h)
{
    px_rect(x0, 0, PX_W - x0, h, PC_BG0);
    px_rect(x0, h, PX_W - x0, 1, PC_GRID);
}
static void draw_caption(void)
{
    const uint32_t now = plat_ms();
    const int32_t x0 = tape_up() ? 38 : 0, cx = (x0 + PX_W) / 2, maxw = PX_W - x0 - 4;
    char l1[32], l2[32];
    int i, n, cut = -1;
    if (ui.tempo_t && now - ui.tempo_t < 1500u) {        /* the tempo: big, BPM small beside it */
        char b[4];
        const int t = sy_tel.ext_bpm ? (sy_tel.ext_bpm + 5) / 10 : proj.par[P_TEMPO];
        int32_t w;
        n = 0;
        if (t >= 100)
            b[n++] = (char)('0' + t / 100);
        b[n++] = (char)('0' + t / 10 % 10);
        b[n++] = (char)('0' + t % 10);
        b[n] = 0;
        w = n * 10 - 2 + 4 + px_text_w("BPM");
        cap_band(x0, 16);
        px_text2(cx - w / 2, 2, b, PC_WHITE);
        px_text(cx - w / 2 + n * 10 + 2, 8, "BPM", sy_tel.ext_bpm ? PC_TEAR : PC_DIM);
        return;
    }
#if BOARD_SMK37
    if (ui.vol_t && now - ui.vol_t < 1500u) {            /* the SMK-37's volume knob (no pot to look at): a bar */
        const int32_t lv = (int32_t)plat_master(), bw = maxw - px_text_w("VOLUME") - 10;
        const int32_t bx = cx - (px_text_w("VOLUME") + 6 + bw) / 2 + px_text_w("VOLUME") + 6;
        cap_band(x0, 11);
        if (lv <= 0) {
            px_text(cx - px_text_w("SILENT.") / 2, 3, "SILENT.", PC_WHITE);
            return;
        }
        px_text(bx - 6 - px_text_w("VOLUME"), 3, "VOLUME", PC_DIM);
        px_rect(bx, 4, bw, 4, PC_GRID);
        px_rect(bx, 4, (bw * (lv > 4096 ? 4096 : lv) + 2048) / 4096, 4, PC_WHITE);
        return;
    }
#endif
    if (!ui.cap[0] || (int32_t)(ui.cap_until - now) <= 0)
        return;
    if (px_text_w(ui.cap) <= maxw) {
        cap_band(x0, 11);
        px_text(cx - px_text_w(ui.cap) / 2, 3, ui.cap, PC_WHITE);
        return;
    }
    for (n = 0; ui.cap[n]; n++)                          /* too wide: two lines, split at the space nearest the middle */
        ;
    for (i = 0; ui.cap[i]; i++)
        if (ui.cap[i] == ' ' && (cut < 0 || (i > n / 2 ? i - n / 2 : n / 2 - i) < (cut > n / 2 ? cut - n / 2 : n / 2 - cut)))
            cut = i;
    if (cut < 0)
        cut = n / 2;
    for (i = 0; i < cut && i < 31; i++)
        l1[i] = ui.cap[i];
    l1[i] = 0;
    for (i = 0; ui.cap[cut + 1 + i] && i < 31; i++)
        l2[i] = ui.cap[cut + 1 + i];
    l2[i] = 0;
    cap_band(x0, 19);
    px_text(cx - px_text_w(l1) / 2, 3, l1, PC_WHITE);
    px_text(cx - px_text_w(l2) / 2, 11, l2, PC_WHITE);
}

/* ------------------------------------------------------------ animate --- */
static void wave_out(const geo_t *g, float a)
{
    int i;
    for (i = 0; i < 6; i++)
        if (!bs.wave[i].on) {
            bs.wave[i].on = 1;
            bs.wave[i].r = g->r;
            bs.wave[i].a = a;
            bs.wave[i].dir = 1.0f;
            return;
        }
}

static void animate(const geo_t *g)
{
    const float dt = bs.dt;
    int i;
    if (sy_tel.kick_n != bs.kick_n) {
        bs.kick_n = sy_tel.kick_n;
        bs.kick = 1.0f;
        if (pn(P_REVERB) > 0.05f)
            wave_out(g, pn(P_REVERB) * 0.5f);
    }
    if (sy_tel.snare_n != bs.snare_n) {
        bs.snare_n = sy_tel.snare_n;
        bs.snare = 1.0f;
        bs.blink = 1.0f;
    }
    if (sy_tel.hat_n != bs.hat_n) {                      /* rain on the window, and a drop on it */
        bs.hat_n = sy_tel.hat_n;
        bs.hat = 1.0f;
        spawn(PK_SPLASH, g->cx + b_rs() * g->r * 0.6f, g->cy - g->r * 0.9f, b_rs() * 20.0f, -15.0f - b_rf() * 10.0f, 0.3f);
    }
    if (sy_tel.bass_n != bs.bass_n) {
        bs.bass_n = sy_tel.bass_n;
        bs.bass = 1.0f;
    }
    bs.kick -= bs.kick * dt * 9.0f;
    bs.snare -= bs.snare * dt * 8.0f;
    bs.hat -= bs.hat * dt * 3.0f;
    bs.bass -= bs.bass * dt * 6.0f;
    bs.wall_flash -= bs.wall_flash * dt * 4.0f;
    bs.echo_flash -= bs.echo_flash * dt * 6.0f;
    if (sy_tel.drums_on)
        bs.reel += dt * (sy_tel.ext_bpm ? (float)sy_tel.ext_bpm * 0.1f : (float)proj.par[P_TEMPO]) / 60.0f * 0.5f;
    /* a new tape: the old one slides out, the blob shrugs, the new one slides in */
    if (bs.tape_shown != proj.par[P_STYLE] && bs.tape_anim <= 0.0f) {
        bs.tape_anim = 0.01f;
        bs.tape_dir = 1;
        bs.shrug = 1.0f;
    }
    if (bs.tape_anim > 0.0f) {
        bs.tape_anim += (float)bs.tape_dir * dt * 5.0f;
        if (bs.tape_anim >= 1.0f) {
            bs.tape_shown = (int8_t)proj.par[P_STYLE];
            bs.tape_dir = -1;
        }
        if (bs.tape_anim <= 0.0f)
            bs.tape_anim = 0.0f;
    }
    bs.shrug -= bs.shrug * dt * 3.0f;
    /* notes: tears (the delay), waves (the reverb) */
    if (sy_tel.notes != bs.notes) {
        const float dly = pn(P_DELAY), fb = pn(P_FEEDBACK) * 0.95f, per = (0.06f + 0.64f * pn(P_TIME));
        int n = dly > 0.02f ? 1 + (int)(fb * fb * 7.0f) : 0, k;
        bs.notes = sy_tel.notes;
        for (k = 0, i = 0; k < n && i < 10; i++)
            if (!bs.echo[i].on) {
                bs.echo[i].on = 1;
                bs.echo[i].due = per * (float)(k + 1);
                bs.echo[i].s = (0.9f + dly * 1.6f) * mm_powf(fb * fb > 0.05f ? fb * fb : 0.05f, (float)k * 0.5f);
                bs.echo[i].side = (uint8_t)(k & 1);
                k++;
            }
        if (pn(P_REVERB) > 0.05f)
            wave_out(g, pn(P_REVERB));
        bs.sigh_due = 0.0f;
    }
    for (i = 0; i < 10; i++)
        if (bs.echo[i].on && (bs.echo[i].due -= dt) <= 0.0f) {
            int j;
            bs.echo[i].on = 0;
            bs.echo_flash = 1.0f;
            for (j = 0; j < 24; j++)
                if (!bs.tear[j].on) {
                    const float s = g->r / 26.0f, side = bs.echo[i].side ? 1.0f : -1.0f;
                    bs.tear[j].on = 1;
                    bs.tear[j].x = g->cx + side * 11.0f * s;
                    bs.tear[j].y = g->cy - 3.0f * s + g->face_dy;
                    bs.tear[j].vy = 5.0f;
                    bs.tear[j].vx = side * 3.0f;
                    bs.tear[j].s = bs.echo[i].s;
                    break;
                }
        }
    for (i = 0; i < 24; i++)
        if (bs.tear[i].on) {
            bs.tear[i].vy += 120.0f * dt;
            bs.tear[i].y += bs.tear[i].vy * dt;
            bs.tear[i].x += bs.tear[i].vx * dt;
            if (bs.tear[i].y >= g->pool) {
                bs.tear[i].on = 0;
                bs.puddle += bs.tear[i].s * 0.03f;
                bs.ripple = 1.0f;                        /* (the mirror shakes) */
                spawn(PK_SPLASH, bs.tear[i].x, g->pool - 1.0f, -12.0f, -18.0f, 0.25f);
                spawn(PK_SPLASH, bs.tear[i].x, g->pool - 1.0f, 12.0f, -18.0f, 0.25f);
            }
        }
    bs.puddle = mm_clampf(bs.puddle - dt * 0.012f, 0.0f, 1.0f);
    bs.ripple = mm_maxf(bs.ripple - dt * 1.5f, 0.0f);
    /* waves: out to the walls (they flare), back, weaker each time (Size: how much comes back) */
    for (i = 0; i < 6; i++)
        if (bs.wave[i].on) {
            const float wall = g->bw > g->r + 3.0f ? g->bw : g->r + 3.0f, keep = 0.35f + 0.6f * room_seen();
            bs.wave[i].r += bs.wave[i].dir * dt * 55.0f;
            if (bs.wave[i].dir > 0.0f && bs.wave[i].r >= wall) {
                bs.wave[i].dir = -1.0f;
                bs.wave[i].a *= keep;
                bs.wall_flash = bs.wave[i].a + 0.3f;
            } else if (bs.wave[i].dir < 0.0f && bs.wave[i].r <= g->r) {
                bs.wave[i].dir = 1.0f;
                bs.wave[i].a *= keep;
            }
            if (bs.wave[i].a < 0.12f || bs.wave[i].r > 90.0f)
                bs.wave[i].on = 0;
        }
    if (sy_tel.steals != bs.steals) {                    /* a voice stolen: a buddy yeeted */
        bs.steals = sy_tel.steals;
        spawn(PK_YEET, g->cx + (float)(SY_NVOICE * 5) * 0.5f, g->cy - g->r - 8.0f,
              (b_rnd() & 1u ? 1.0f : -1.0f) * (60.0f + b_rf() * 40.0f), -70.0f, 1.6f);
    }
    if (sy_tel.clips != bs.clips) {                      /* clipping: on fire */
        bs.clips = sy_tel.clips;
        bs.fire = 1.0f;
    }
    if (bs.fire > 0.05f && (b_rnd() & 1u))
        spawn(PK_FIRE, g->cx + b_rs() * g->r, g->cy + g->r * 0.6f - b_rf() * g->r * 0.5f, b_rs() * 4.0f,
              -25.0f - b_rf() * 25.0f, 0.5f + 0.4f * b_rf());
    bs.fire -= bs.fire * dt * 0.7f;
    if (pn(P_FRY) > 0.4f && b_rf() < pn(P_FRY) * dt * 4.0f)
        spawn(PK_SWEAT, g->cx + (b_rnd() & 1u ? -1.0f : 1.0f) * g->r * 0.75f, g->cy - g->r * 0.3f, 0.0f, 12.0f, 0.8f);
    if (pn(P_FRY) > 0.85f && b_rf() < dt * 10.0f)
        spawn(PK_STEAM, g->cx + b_rs() * g->r * 0.5f, g->cy - g->r, b_rs() * 5.0f, -18.0f, 1.0f);
    if (!sy_tel.voices && bs.gates && bs.sigh_due <= 0.0f) {   /* a sigh after the last note fades */
        bs.sigh_due = 1.0f;
        spawn(PK_PUFF, g->cx + 5.0f, g->cy + 6.0f, 9.0f, -7.0f, 1.2f);
    }
    bs.gates = sy_tel.voices;
    if ((bs.blink_due -= dt) <= 0.0f) {
        bs.blink = 1.0f;
        bs.blink_due = 2.5f + b_rf() * 4.0f + bs.stare * 8.0f;
    }
    bs.blink -= bs.blink * dt * 12.0f;
    {
        const float idle = (float)(plat_ms() - ui.act_t) * 0.001f;
        const int quiet = !sy_tel.voices && !sy_tel.drums_on;
        bs.sleep = approach(bs.sleep, quiet && idle > 20.0f && idle < 90.0f ? 1.0f : 0.0f, dt * 0.8f);
        bs.stare = approach(bs.stare, quiet && idle >= 90.0f ? 1.0f : 0.0f, dt * 2.0f);
        if (bs.sleep > 0.8f && b_rf() < dt * 0.8f)
            spawn(PK_ZZZ, g->cx + g->r * 0.6f, g->cy - g->r * 0.6f, 6.0f, -8.0f, 2.0f);
        if (bs.stare > 0.9f && ui.cap_until < plat_ms() && b_rf() < dt * 0.05f)
            ui_caption("...", 2500u);
    }
    bs.pancake = approach(bs.pancake, ui.pancake ? 1.0f : 0.0f, dt * 6.0f);
    for (i = 0; i < 48; i++)
        if (bs.p[i].on) {
            const uint8_t k = bs.p[i].kind;
            bs.p[i].x += bs.p[i].vx * dt;
            bs.p[i].y += bs.p[i].vy * dt;
            if (k == PK_SPLASH || k == PK_YEET || k == PK_SWEAT)
                bs.p[i].vy += (k == PK_YEET ? 140.0f : 90.0f) * dt;
            if (k == PK_YEET)
                bs.p[i].spin += dt * 3.0f;
            if ((bs.p[i].life -= dt) <= 0.0f || bs.p[i].y > 125.0f || bs.p[i].x < -10.0f || bs.p[i].x > 130.0f)
                bs.p[i].on = 0;
        }
    for (i = 0; i < 30; i++) {                           /* the rain outside (0..1 across the window) */
        bs.rain_y[i] += dt * (0.9f + (float)(i % 5) * 0.12f);
        bs.rain_x[i] -= dt * 0.25f;
        if (bs.rain_y[i] > 1.0f || bs.rain_x[i] < 0.0f) {
            bs.rain_y[i] = -b_rf() * 0.3f;
            bs.rain_x[i] = b_rf() * 1.2f;
        }
    }
}

/* ------------------------------------------------------------ the frame --- */
/* is this pixel the blob's (its body, its face)? (the punches' after-touches only change the blob) */
static int is_blob(uint8_t c)
{
    return (c >= PC_BLOB0 && c <= PC_TONGUE) || c == PC_BLOBD || c == PC_BLOBM || c == PC_SPEC || c == PC_EYE2 ||
           c == PC_ORANGE || c == PC_AMBER;
}
/* the punches, after everything in the room is drawn and before the drawer: mirrored, glitched, gated,
 * crushed, warped, washed */
/* the punch's two knobs, at the bottom corners just over the drawer: a big dial each (lit as far as it's
 * turned), its name over it */
/* The macros, faint, at the bottom of the screen while no drawer is open and the knobs turn them (out of the
 * box): each a thin dark arc and its pointer, under its knob. Only a hint that the four knobs do something. */
static void draw_idle_macros(void)
{
    static const int8_t KP[4] = {P_MEYES, P_MBITE, P_MNERVE, P_MROOM};
    int k, j;
    if (ui.page != PG_MACRO || bs.panel > 0.05f || preset_card() || ui.naming)
        return;
    for (k = 0; k < 4; k++) {
        const int32_t cx = 14 + k * 30, cy = PX_H - 7;
        const float a = 0.375f * mac(KP[k]);
        for (j = 0; j <= 16; j++) {                      /* (the arc: a bit of the circle over it, thin) */
            const float t = -0.25f + 0.5f * (float)j / 16.0f;
            const float sx = mm_sin_turns(t) * 5.0f, sy = mm_sin_turns(t + 0.25f) * 5.0f;
            px_pset(cx + (int32_t)(sx + (sx < 0.0f ? -0.5f : 0.5f)), cy - (int32_t)(sy + (sy < 0.0f ? -0.5f : 0.5f)), PC_WALL);
        }
        px_line(cx, cy, cx + (int32_t)(mm_sin_turns(a) * 4.0f + (mm_sin_turns(a) < 0.0f ? -0.5f : 0.5f)),
                cy - (int32_t)(mm_sin_turns(a + 0.25f) * 4.0f + (mm_sin_turns(a + 0.25f) < 0.0f ? -0.5f : 0.5f)), PC_WALL2);
    }
}

static void draw_punch_knobs(const geo_t *g)
{
    static const uint8_t KC[PU_KN] = {PC_TEAR, PC_XP};
    const int fx = ui.pk_fx;
    const uint32_t since = plat_ms() - ui.focus_t;
    const int32_t cy = (int32_t)g->drawer - 11;
    int k, j;
    if (fx < 0 || !ui.panel || ui.page != PG_PUNCH || preset_card() || cy < 40)
        return;
    for (k = 0; k < PU_KN; k++) {
        const int32_t cx = k ? PX_W - 11 : 10;
        const int v = project_pk(fx, k), hot = ui.touched == k && since < 1500u;
        const float a = -0.375f + 0.75f * (float)v / (float)PU_KMAX;
        const char *nm = PK_NAME[PK_KIND[fx][k]];
        const int32_t tw = px_text_w(nm);
        int32_t i;
        for (j = -9; j <= 9; j++)                        /* (a dark round bed, so it reads over the blob) */
            for (i = -9; i <= 9; i++)
                if (i * i + j * j <= 82)
                    px_pset(cx + i, cy + j, PC_BG0);
        for (j = 0; j < 28; j++) {                       /* the dial: 3/4 of a ring, lit as far as it's turned */
            const float t = -0.375f + 0.75f * (float)j / 27.0f;
            const int32_t x = cx + (int32_t)(mm_sin_turns(t) * 7.0f + (mm_sin_turns(t) < 0.0f ? -0.5f : 0.5f)),
                          y = cy - (int32_t)(mm_sin_turns(t + 0.25f) * 7.0f + (mm_sin_turns(t + 0.25f) < 0.0f ? -0.5f : 0.5f));
            const uint8_t c = j * PU_KMAX <= 27 * v && v > 0 ? KC[k] : PC_WALL2;
            px_pset(x, y, c);
            px_pset(x + (x < cx ? 1 : x > cx ? -1 : 0), y + (y < cy ? 1 : y > cy ? -1 : 0), c);   /* (two thick) */
        }
        px_line(cx, cy, cx + (int32_t)(mm_sin_turns(a) * 4.6f + (mm_sin_turns(a) < 0.0f ? -0.5f : 0.5f)),
                cy - (int32_t)(mm_sin_turns(a + 0.25f) * 4.6f + (mm_sin_turns(a + 0.25f) < 0.0f ? -0.5f : 0.5f)), PC_WHITE);
        px_text_o(k ? PX_W - 2 - tw : 2, cy - 18, nm, hot ? PC_WHITE : KC[k], PC_BG0);   /* (its name over it) */
    }
}

static void punch_post(const geo_t *g)
{
    const int32_t top = 0, bot = (int32_t)g->drawer < PX_H ? (int32_t)g->drawer : PX_H;
    const int32_t x0 = (int32_t)(g->cx - g->r * 1.5f), x1 = (int32_t)(g->cx + g->r * 1.5f);
    const int32_t y0 = (int32_t)(g->cy - g->r * 1.4f), y1 = (int32_t)(g->cy + g->r * 1.4f);
    int32_t x, y;
    if (bs.pw[PU_REVERSE] > 0.5f)                         /* REVERSE: the blob the other way round */
        for (y = y0 < top ? top : y0; y < (y1 < bot ? y1 : bot); y++)
            for (x = x0; x < (int32_t)g->cx; x++) {
                const int32_t m = 2 * (int32_t)g->cx - x;
                const uint8_t a = px_get(x, y), b = px_get(m, y);
                if (is_blob(a) || is_blob(b)) {
                    px_pset(x, y, b);
                    px_pset(m, y, a);
                }
            }
    if (bs.pw[PU_REPEAT] > 0.3f || bs.pw[PU_STUTTER] > 0.3f) {
        /* REPEAT: a copy of it left behind each time round, fainter and further (MORE, STUTTER: more of
         * them, closer, shaking); a bright line runs across it with the slice and jumps back */
        const int fast = bs.pw[PU_STUTTER] > 0.3f || (sy_tel.punch_mod[PU_REPEAT] & PM_MORE);
        const int trip = (sy_tel.punch_mod[PU_REPEAT] & PM_TWIST) != 0;
        const int maxn = fast ? 6 : 4, n = bs.rep_n + 1 < maxn ? bs.rep_n + 1 : maxn;
        const float step = g->r * (fast ? 0.32f : 0.5f);
        int k;
        for (k = n; k >= 1; k--) {                      /* (furthest first; copies land only off the blob) */
            const int32_t dx = -(int32_t)(step * (float)k + 0.5f) * (k & 1 ? 1 : -1);
            const int32_t dy = trip ? (int32_t)((k % 3) * 3) - 3 : fast ? (int32_t)((b_rnd() % 3u)) - 1 : 0;
            const float keep = 1.0f - 0.5f * (float)(k - 1) / (float)maxn;   /* (its outline: the nearer, the more solid) */
            for (y = y0 < top ? top : y0; y < (y1 < bot ? y1 : bot); y++) {
                const int32_t sy = y - dy;
                for (x = 0; x < PX_W; x++) {
                    const int32_t sx = x - dx;
                    if (sx < x0 || sx > x1 || !is_blob(px_get(sx, sy)) || is_blob(px_get(x, y)))
                        continue;
                    if ((!is_blob(px_get(sx - 1, sy)) || !is_blob(px_get(sx + 1, sy)) || !is_blob(px_get(sx, sy - 1)) ||
                         !is_blob(px_get(sx, sy + 1))) && px_dith4(x, y) + 0.5f < keep)
                        px_pset(x, y, k == 1 ? PC_WHITE : k == 2 ? PC_SHEEN : PC_GHOST);
                }
            }
        }
        {   /* the line running across it: where in the slice it is */
            const int32_t lx = x0 + (int32_t)(sy_tel.punch_ph * (float)(x1 - x0));
            for (y = y0 < top ? top : y0; y < (y1 < bot ? y1 : bot); y++)
                for (x = lx - 1; x <= lx; x++)
                    if (is_blob(px_get(x, y)))
                        px_pset(x, y, PC_WHITE);
        }
    }
    if (bs.pw[PU_GATE] > 0.3f) {
        /* GATE: a shutter. As it shuts, black bands close over the room from every eighth row; shut, only the
         * blob's edge is left, lit. */
        const float shut = (1.0f - sy_tel.punch_gate) * bs.pw[PU_GATE];
        const int32_t band = (int32_t)(shut * 8.0f + 0.5f);
        uint8_t prev[PX_W], cur[PX_W];
        if (band > 0) {
            for (x = 0; x < PX_W; x++)
                prev[x] = px_get(x, top - 1);
            for (y = top; y < bot; y++) {
                for (x = 0; x < PX_W; x++)
                    cur[x] = px_get(x, y);
                if ((y & 7) < band)
                    for (x = 0; x < PX_W; x++) {
                        const int in = is_blob(cur[x]);
                        const int edge = in && (!is_blob(prev[x]) || !is_blob(px_get(x, y + 1)) ||
                                                (x > 0 && !is_blob(cur[x - 1])) || (x < PX_W - 1 && !is_blob(cur[x + 1])));
                        px_pset(x, y, edge ? (band >= 7 ? PC_WHITE : PC_TEAR) : PC_BLACK);
                    }
                for (x = 0; x < PX_W; x++)
                    prev[x] = cur[x];
            }
        }
    }
    if (bs.pw[PU_CRUSH] > 0.3f) {                         /* CRUSH: the whole picture in blocks */
        const int32_t b = 2 + (int32_t)(bs.pw[PU_CRUSH] * 2.0f);
        for (y = top; y < bot; y += b)
            for (x = 0; x < PX_W; x += b) {
                const uint8_t c = px_get(x, y);
                px_rect(x, y, b, (y + b <= bot ? b : bot - y), c);
            }
    }
    if (bs.pw[PU_WOBBLE] > 0.05f)                         /* WOBBLE: the picture warped, row by row */
        for (y = top; y < bot; y++) {
            const int32_t sh = (int32_t)(2.8f * bs.pw[PU_WOBBLE] * mm_sin_turns((float)y * 0.035f + bs.t * 0.9f) + 0.5f);
            uint8_t row[PX_W];
            if (!sh)
                continue;
            for (x = 0; x < PX_W; x++)
                row[x] = px_get(x, y);
            for (x = 0; x < PX_W; x++)
                px_pset(x, y, row[(x - sh + PX_W) % PX_W]);
        }
    if (bs.pw[PU_WASH] > 0.05f) {
        /* WASH: it rises off itself like steam, rings of sound spread out through the room, a pale fog over
         * everything (MORE: the blob itself mostly gone; TWIST: the rings breathe with the beat) */
        const float w = bs.pw[PU_WASH];
        const int more = (sy_tel.punch_mod[PU_WASH] & PM_MORE) != 0, twist = (sy_tel.punch_mod[PU_WASH] & PM_TWIST) != 0;
        const int32_t L = (int32_t)(4.0f + 22.0f * w), drift = (int32_t)(bs.t * 30.0f);
        int k;
        if (more)
            for (y = y0 < top ? top : y0; y < (y1 < bot ? y1 : bot); y++)
                for (x = x0 < 0 ? 0 : x0; x <= (x1 < PX_W - 1 ? x1 : PX_W - 1); x++)
                    if (is_blob(px_get(x, y)) && px_dith4(x, y + drift) + 0.5f < 0.7f * w)
                        px_pset(x, y, px_dith4(x + 1, y) > 0.0f ? PC_GHOST : PC_BG1);
        for (x = x0 < 0 ? 0 : x0; x <= (x1 < PX_W - 1 ? x1 : PX_W - 1); x++) {   /* (steam: up from each column of it) */
            int32_t run = 0;
            for (y = (y1 < bot ? y1 : bot) - 1; y >= top; y--) {
                const uint8_t c = px_get(x, y);
                if (is_blob(c))
                    run = L;
                else if (run > 0) {
                    if (px_dith4(x, y + drift) + 0.5f < 0.65f * (float)run / (float)L)
                        px_pset(x, y, run > L / 2 ? PC_SHEEN : PC_GHOST);
                    run--;
                }
            }
        }
        for (k = 0; k < 3; k++) {                       /* rings, outward */
            float f = (twist ? bs.t * 1.4f : bs.t * 0.45f) + (float)k / 3.0f;
            float R, a;
            f -= (float)(int)f;
            R = g->r * (1.1f + 2.8f * f);
            for (a = 0.0f; a < 1.0f; a += 0.5f / (6.3f * R)) {
                const int32_t px = (int32_t)(g->cx + R * mm_sin_turns(a + 0.25f)), py = (int32_t)(g->cy + R * 0.62f * mm_sin_turns(a));
                if (py >= top && py < bot && !is_blob(px_get(px, py)) && px_dith4(px, py) + 0.5f < (1.0f - f) * w * 0.9f)
                    px_pset(px, py, f < 0.4f ? PC_WHITE : PC_SHEEN);
            }
        }
        for (y = top; y < bot; y++)                     /* a light fog */
            for (x = 0; x < PX_W; x++)
                if (px_dith4(x, y) + 0.5f < w * (more ? 0.3f : 0.18f))
                    px_pset(x, y, (x * 7 + y * 3) % 11 ? PC_SHEEN : PC_WHITE);
    }
}

/* SETTINGS: the whole screen, a list. The row chosen lit (knob 1 moves it), its value set by knob 2. */
static void draw_settings(void)
{
    int r;
    px_rect(0, 0, PX_W, PX_H, PC_BG0);
    px_text(4, 3, "SETTINGS", PC_WHITE);
#ifdef OM_VERSION
    px_text(PX_W - 4 - px_text_w(OM_VERSION), 3, OM_VERSION, PC_DIM);
#endif
    px_rect(4, 11, PX_W - 8, 1, PC_WALL);
    const int vis = 10, top = ui.set_row < vis ? 0 : ui.set_row - vis + 1;   /* (more rows than room: it scrolls) */
    if (top > 0)
        px_rect(PX_W / 2 - 2, 12, 5, 1, PC_DIM);         /* (more above) */
    if (top + vis < NSET)
        px_rect(PX_W / 2 - 2, 15 + vis * 9 - 3, 5, 1, PC_DIM);   /* (more below) */
    for (r = top; r < NSET && r < top + vis; r++) {
        const int32_t y = 15 + (r - top) * 9;
        const int on = r == ui.set_row;
        const char *t = set_text(r);
        if (on)
            px_rect(2, y - 2, PX_W - 4, 9, PC_TEAR);
        px_text(4, y, SET_ROWS[r].label, on ? PC_BG0 : PC_DIM);
        if (t)
            px_text(PX_W - 4 - px_text_w(t), y, t, on ? PC_BG0 : PC_WHITE);
        else {                                           /* an amount: a slider, outlined, with a handle (TUNE: from the middle) */
            const sy_param_t *p = sy_param_info(SET_ROWS[r].par);
            const float f = (float)(proj.par[SET_ROWS[r].par] - p->lo) / (float)(p->hi - p->lo);
            const int32_t x0 = PX_W - 50, w = 46, at = x0 + 1 + (int32_t)(f * (float)(w - 3) + 0.5f);
            const uint8_t edge = on ? PC_BG0 : PC_DIM, fill = on ? PC_BG0 : PC_SPEC;
            px_rect(x0, y, w, 1, edge);                  /* (the box) */
            px_rect(x0, y + 4, w, 1, edge);
            px_rect(x0, y, 1, 5, edge);
            px_rect(x0 + w - 1, y, 1, 5, edge);
            if (p->lo < 0) {
                const int32_t m = x0 + w / 2;
                px_rect(at < m ? at : m, y + 2, (at < m ? m - at : at - m) + 1, 1, fill);
                px_rect(m, y - 1, 1, 7, edge);
            } else
                px_rect(x0 + 1, y + 1, at - x0, 3, fill);
            px_rect(at - 1, y - 1, 3, 7, on ? PC_BG0 : PC_WHITE);   /* (the handle) */
        }
    }
    {   /* the knobs: which does what (as the OP-1's colours do) */
        const int32_t y = PX_H - 8;
        px_rect(4, y + 1, 4, 4, PC_TEAR);
        px_text(10, y, "MOVE", PC_DIM);
        px_rect(36, y + 1, 4, 4, PC_SPEC);
        px_text(42, y, "SET", PC_DIM);
        px_text(PX_W - 4 - px_text_w("HOME: OUT"), y, "HOME: OUT", PC_DIM);
    }
}

/* SEQ, full screen: the bar on show as a piano roll (a row a semitone, a column a 1/16), the cursor on it
 * (knob 1 its step, knob 2 its note), the chord at the cursor's step lit, the note under it white. Under it
 * every bar small, the one on show outlined; under that what the knobs do. The blob, small, in its corner. */
#define SQ_X 8
#define SQ_Y 17
#define SQ_CW 7                                          /* a step's width */
#define SQ_RH 5                                          /* a row's height */
#define SQ_ROWS 17
static void draw_mini_blob(int32_t cx, int32_t cy)
{
    const uint32_t now = plat_ms();
    const int bob = sy_tel.drums_on && (sy_tel.step & 3u) == 0u;
    const int blink = (now / 100u) % 37u == 0u;
    cy += bob;
    px_ellipse((float)cx, (float)cy, 7.5f, 6.5f, PC_BLOBD);
    px_ellipse((float)cx, (float)cy, 6.5f, 5.5f, PC_BLOB2);
    px_ellipse((float)cx - 2.0f, (float)cy - 2.5f, 2.0f, 1.2f, PC_BLOB3);   /* (a gleam) */
    if (blink) {
        px_rect(cx - 3, cy - 1, 2, 1, PC_PUPIL);
        px_rect(cx + 2, cy - 1, 2, 1, PC_PUPIL);
    } else {
        px_rect(cx - 3, cy - 2, 2, 2, PC_EYE);
        px_rect(cx + 2, cy - 2, 2, 2, PC_EYE);
        px_pset(cx - 2, cy - 1, PC_PUPIL);
        px_pset(cx + 2, cy - 1, PC_PUPIL);
    }
    if (sy_tel.amp_env > 0.08f)                          /* singing: its mouth open */
        px_rect(cx - 1, cy + 2, 3, 2, PC_MOUTH);
    else
        px_rect(cx - 2, cy + 2, 4, 1, PC_PUPIL);
}
static void draw_seq(void)
{
    static int lo = -1, rows = SQ_ROWS;                  /* the lowest row's note, how many rows (the roll fits the notes) */
    int n, i, k, nlo = 128, nhi = -1, want, rh;
    const sy_ev_t *ev = sy_loop_events(&n);
    const int lt = sy_tel.loop_ticks ? sy_tel.loop_ticks : SY_TPB, bars = lt / SY_TPB;
    const int bar = ui.loop_bar < bars ? ui.loop_bar : 0, bt = bar * SY_TPB, cs = ui.cur_step, cn = ui.cur_note;
    const int on_note = cs / 16 == bar ? loop_nearest(cs, cn) == cn : 0;
    const int32_t gx1 = SQ_X + 16 * SQ_CW, gh = SQ_ROWS * SQ_RH;
    int32_t gy1;
    px_rect(0, 0, PX_W, PX_H, PC_BG0);
    /* the roll fits the loop's notes and the cursor: few, tall rows (fat notes); many, the cursor leads */
    for (i = 0; i < n; i++)
        if ((int)ev[i].t < lt) {
            nlo = ev[i].note < nlo ? ev[i].note : nlo;
            nhi = ev[i].note > nhi ? ev[i].note : nhi;
        }
    nlo = cn < nlo ? cn : nlo;
    nhi = cn > nhi ? cn : nhi;
    want = nhi - nlo + 3;                                /* (a row spare each side) */
    want = want < 8 ? 8 : want > SQ_ROWS ? SQ_ROWS : want;
    rows = want;
    rh = gh / rows;
    gy1 = SQ_Y + rows * rh;
    if (rows < SQ_ROWS || lo < 0)
        lo = (nlo + nhi + 1) / 2 - rows / 2;             /* (it all fits: centred) */
    if (cn < lo + 1)
        lo = cn - 1;
    if (cn > lo + rows - 2)
        lo = cn - rows + 2;
    lo = lo < 0 ? 0 : lo > 127 - rows + 1 ? 127 - rows + 1 : lo;
    /* the top: what was just said, or SEQ, the four patterns, what it is doing, the bars as dots; the blob */
    if (ui.cap[0] && (int32_t)(ui.cap_until - plat_ms()) > 0) {
        char b[19];
        for (i = 0; ui.cap[i] && i < 18; i++)
            b[i] = ui.cap[i];
        b[i] = 0;
        px_text(3, 4, b, PC_WHITE);
    } else {
        px_text(3, 4, "SEQ", PC_WHITE);
        for (k = 0; k < SY_PATS; k++) {                  /* the patterns: playing filled, waiting blinking, empty dark */
            const int32_t x = 21 + k * 9;
            const int playing = k == proj.pat, waiting = k == ui.pat_next && ui.pat_next != proj.pat;
            const char d[2] = {(char)('1' + k), 0};
            if (playing || (waiting && (plat_ms() / 150u) & 1u)) {
                px_rect(x - 1, 2, 8, 9, waiting ? PC_AMBER : PC_TEAR);
                px_text(x + 1, 4, d, PC_BG0);
            } else
                px_text(x + 1, 4, d, proj.pat_n[k] ? PC_DIM : PC_WALL2);
        }
        if (sy_tel.rec || !n || on_note)
            px_text(58, 4, sy_tel.rec == 2 ? "REC" : sy_tel.rec == 1 ? "READY" : n ? "ON" : "EMPTY", sy_tel.rec ? PC_RED : PC_DIM);
        for (k = 0; k < bars; k++)                       /* the bars: dots, the one on show lit */
            px_rect(86 + k * 4, 6, 2, 2, k == bar ? PC_WHITE : PC_WALL2);
    }
    draw_mini_blob(109, 8);
    /* the roll: the keyboard down the side, a line on each C, the beats */
    for (k = 0; k < rows; k++) {
        const int note = lo + rows - 1 - k, pc = note % 12;
        const int black = pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
        const int32_t y = SQ_Y + k * rh;
        px_rect(0, y, 6, rh - 1, black ? PC_BG1 : PC_DIM);
        if (pc == 0)
            px_rect(SQ_X, y + rh - 1, gx1 - SQ_X, 1, PC_WALL2);
        if (note == cn)                                  /* the cursor's row */
            px_rect(SQ_X, y, gx1 - SQ_X, rh - 1, PC_BG1);
    }
    for (k = 0; k <= 16; k++)
        px_rect(SQ_X + k * SQ_CW - 1, SQ_Y, 1, gy1 - SQ_Y, k % 4 ? PC_BG1 : PC_WALL2);
    if (cs / 16 == bar)                                  /* the cursor's column */
        for (k = SQ_Y; k < gy1; k += 2)
            px_pset(SQ_X + (cs % 16) * SQ_CW + SQ_CW / 2 - 1, k, PC_WALL);
    for (i = 0; i < n; i++) {                            /* the notes of the bar on show: fat bars, a shade under */
        const sy_ev_t *e = &ev[i];
        const int at = (int)e->t - bt, here = (int)e->t / 12 == cs;
        int32_t x, w, y;
        if (at < 0 || at >= SY_TPB || (int)e->t >= lt)
            continue;
        x = SQ_X + at * SQ_CW / 12;
        w = (int32_t)e->len * SQ_CW / 12;
        w = w < 3 ? 3 : x + w > gx1 ? gx1 - x : w;
        if (e->note < lo || e->note > lo + rows - 1) {   /* out of sight: a mark at the edge, that way */
            px_rect(x, e->note < lo ? gy1 - 1 : SQ_Y, 3, 1, PC_DIM);
            continue;
        }
        y = SQ_Y + (lo + rows - 1 - e->note) * rh;
        px_rect(x, y, w, rh - 1, here ? (e->note == cn ? PC_WHITE : PC_TEAR) : (e->flags & 1u) ? PC_BLOB3 : PC_BLOB2);
        px_rect(x, y + rh - 2, w, 1, here ? (e->note == cn ? PC_SPEC : PC_TEAR2) : PC_BLOBD);
        if (rh >= 7)
            px_rect(x, y, 1, rh - 1, here ? PC_SPEC : PC_BLOB3);   /* (tall: its start marked) */
    }
    if (cs / 16 == bar && cn >= lo && cn <= lo + rows - 1) {   /* the cursor: a box, blinking a little */
        const int32_t x = SQ_X + (cs % 16) * SQ_CW - 1, y = SQ_Y + (lo + rows - 1 - cn) * rh - 1;
        const uint8_t c = (plat_ms() / 400u) & 1u ? PC_ORANGE : PC_AMBER;
        px_rect(x, y, SQ_CW + 1, 1, c);
        px_rect(x, y + rh, SQ_CW + 1, 1, c);
        px_rect(x, y, 1, rh + 1, c);
        px_rect(x + SQ_CW, y, 1, rh + 1, c);
    }
    if (sy_tel.drums_on && sy_tel.loop_pos / SY_TPB == (uint16_t)bar) {   /* the playhead */
        const int32_t x = SQ_X + ((int)sy_tel.loop_pos - bt) * SQ_CW / 12;
        for (k = SQ_Y; k < gy1; k += sy_tel.rec == 2 ? 1 : 2)
            px_pset(x, k, sy_tel.rec == 2 ? PC_RED : PC_SPEC);
    }
    if (sy_tel.rec == 1) {                               /* counting in: four lights, one a beat */
        for (k = 0; k < 4; k++)
            px_rect(SQ_X + 32 + k * 12, (SQ_Y + gy1) / 2 - 3, 7, 7, k <= sy_tel.count ? PC_RED : PC_DIM);
    } else if (!n) {
        px_text_c((SQ_X + gx1) / 2, (SQ_Y + gy1) / 2 - 8, "TAP A STEP", PC_DIM, PC_BG0);
        px_text_c((SQ_X + gx1) / 2, (SQ_Y + gy1) / 2 + 2, "OR REC", PC_DIM, PC_BG0);
    }
    {   /* every bar, small: a dot a note, the one on show outlined, the playhead */
        const int32_t y = SQ_Y + gh + 3, w = gx1 - SQ_X;
        px_rect(SQ_X + bar * w / bars, y - 1, w / bars, 1, PC_TEAR);
        px_rect(SQ_X + bar * w / bars, y + 5, w / bars, 1, PC_TEAR);
        for (i = 0; i < n; i++)
            if ((int)ev[i].t < lt)
                px_pset(SQ_X + (int32_t)ev[i].t * w / lt, y + 4 - (ev[i].note % 24) * 5 / 24, PC_BLOB2);
        if (sy_tel.drums_on)
            px_rect(SQ_X + (int32_t)sy_tel.loop_pos * w / lt, y - 1, 1, 7, PC_SPEC);
    }
    {   /* the bottom: the knob being turned and what it says (its colour, as the OP-1's); untouched, the mutes */
        static const char *const KN[4] = {"STEP", "NOTE", "LEN", "BARS"};
        static const uint8_t KC[4] = {PC_TEAR, PC_XP, PC_ORANGE, PC_PINK};
        const int32_t y = PX_H - 8;
        if (ui.touched >= 0 && ui.touched < 4 && plat_ms() - ui.focus_t < 1500u) {
            static const char *const NN[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
            char v[12];
            int m = 0, len = -1;
            const char *q;
            for (i = 0; i < n; i++)
                if ((int)ev[i].t / 12 == cs && ev[i].note == cn)
                    len = ev[i].len;
            switch (ui.touched) {
            case 0:
                k = cs % 16 + 1;
                if (k >= 10)
                    v[m++] = '1';
                v[m++] = (char)('0' + k % 10);
                v[m++] = '/';
                v[m++] = '1';
                v[m++] = '6';
                break;
            case 1:
                for (q = NN[cn % 12]; *q; q++)
                    v[m++] = *q;
                v[m++] = (char)('0' + (cn / 12 - 1 + 10) % 10);
                break;
            case 2:
                if (len < 0) {
                    for (q = "NONE"; *q; q++)
                        v[m++] = *q;
                } else {
                    k = (len + 6) / 12;                  /* (in 1/16s) */
                    if (k >= 10)
                        v[m++] = (char)('0' + k / 10);
                    v[m++] = (char)('0' + k % 10);
                    v[m++] = '/';
                    v[m++] = '1';
                    v[m++] = '6';
                }
                break;
            default:
                v[m++] = (char)('0' + bars);
                for (q = bars == 1 ? " BAR" : " BARS"; *q; q++)
                    v[m++] = *q;
                break;
            }
            v[m] = 0;
            px_rect(3, y + 1, 4, 4, KC[ui.touched]);
            px_text(10, y, KN[ui.touched], PC_DIM);
            px_text(10 + px_text_w(KN[ui.touched]) + 5, y, v, PC_WHITE);
        } else {
            static const char *const MN[3] = {"DRUMS", "BASS", "LOOP"};
            int32_t x = 3;
            for (k = 0; k < 3; k++) {
                const int quiet = ui.mute >> k & 1u;
                px_text(x, y, MN[k], quiet ? PC_WALL2 : PC_DIM);
                if (quiet)
                    px_rect(x - 1, y + 2, px_text_w(MN[k]) + 2, 1, PC_RED);   /* (struck out: quiet) */
                x += px_text_w(MN[k]) + 7;
            }
        }
    }
}

static void blob_draw(void)
{
    const uint32_t now = plat_ms();
    geo_t g;
    float sqx = 1.0f, sqy = 1.0f, bobx = 0.0f, boby = 0.0f, pa;
    float lfo_ph;
    const float size = room_seen(), lfo = lfo_drawn(0, &lfo_ph);   /* (the first LFO, as drawn: see lfo_drawn) */
    float depth = pn(P_LFODEPTH);
    bs.dt = bs.last_ms ? (float)(now - bs.last_ms) * 0.001f : 0.033f;
    if (bs.dt > 0.1f)
        bs.dt = 0.1f;
    bs.last_ms = now;
    w3h.on = 0;
    if (ui.panel && ui.page == PG_SETUP) {               /* (the settings: no room, no blob) */
        draw_settings();                                 /* (no captions here: the list says it all) */
        px_present();
        return;
    }
    if (ui.panel && ui.page == PG_LOOP) {                /* (the loop: the whole screen, the blob small in its corner) */
        draw_seq();
        px_present();
        return;
    }
    {   /* the punches: each one's show follows the engine; some bend time (half, double, stopping, going round) */
        int fx;
        float tf = 1.0f;
        for (fx = 0; fx < PU_N; fx++) {
            const float want = (sy_tel.punch >> fx & 1u) ? (PU_IS_BUF(fx) ? sy_tel.punch_wet : 1.0f) : 0.0f;
            bs.pw[fx] = approach(bs.pw[fx], want, bs.dt * 14.0f);
        }
        tf *= 1.0f - 0.5f * bs.pw[PU_HALF];
        tf *= 1.0f + bs.pw[PU_DOUBLE];
        tf *= 1.0f - bs.pw[PU_STOP] * (1.0f - mm_clampf(sy_tel.punch_k, 0.0f, 1.0f));   /* (scratching: k below 0, still stopped) */
        bs.t += bs.dt * tf;
        if (sy_tel.punch_buf == PU_REPEAT || sy_tel.punch_buf == PU_STUTTER) {   /* round again: so is everything */
            if (sy_tel.punch_ph < bs.last_ph) {
                bs.t = bs.rep_t;
                bs.rep_n++;
            } else if (bs.last_ph == 0.0f)
                bs.rep_t = bs.t;
            bs.last_ph = sy_tel.punch_ph + 1e-4f;
        } else {
            bs.last_ph = 0.0f;
            bs.rep_n = 0;
        }
        bs.eye_close = mm_maxf(bs.pw[PU_SWEEP] * sy_tel.punch_k, bs.pw[PU_STOP] * (1.0f - sy_tel.punch_k));
        bs.grey = bs.pw[PU_STOP] * (1.0f - sy_tel.punch_k);
        bs.grain = bs.pw[PU_GRAIN];
    }
    /* the panel slides in and out; the room takes what is left */
    bs.panel = approach(bs.panel, ui.panel || preset_card() ? 1.0f : 0.0f, bs.dt * 8.0f);
    pa = bs.panel;
    bs.panel_h = approach(bs.panel_h < 1.0f ? (float)PANEL_H : bs.panel_h,
                          ((ui.page == PG_BODY || ui.page == PG_SHADOW) && !preset_card() ? (float)PANEL_TALL : (float)PANEL_H) +
                              (has_dock(ui.page) && !preset_card() ? (float)DOCK_H : 0.0f), bs.dt * 10.0f);   /* (and the dock under it) */
    g.ab = (float)PX_H;                                 /* the room keeps the screen; the drawer is a dark glass over it */
    g.drawer = (float)PX_H - bs.panel_h * pa;
    /* the room: Size pushes its walls out (then away); the blob shrinks in it */
    g.rcx = 60.0f;
    g.rcy = 55.0f - 12.0f * pa;                          /* (the room lifts a little when the drawer opens) */
    g.bw = 12.0f + 46.0f * size;
    /* the camera looks down from above (the synth is on a table below you): the back wall sits high, the
     * ceiling is a sliver, the floor fills the lower half */
    g.vy = g.rcy - 17.0f - 6.0f * size;
    g.bh = mm_minf(g.bw * 0.6f, g.vy - 3.0f);
    g.r = lerpf(38.0f, 34.0f, pa) * (1.0f - 0.35f * size);
    g.face_dy = 0.0f;
    /* the LFO's dance: big enough to see at any depth. It moves, and its body goes with it: it leans
     * into a sway, stretches up a bob, squashes landing a bounce, nods, twitches; its lumps wobble */
    /* how big: full while notes sound (riding the envelope), a preview while you set it, a murmur idle */
    {
        const int setting = ui.page == PG_VIBE && ui.panel && plat_ms() - ui.focus_t < 2000u && ui.touched >= 0;
        const float want = sy_tel.voices ? 0.45f + 0.55f * mm_clampf(sy_tel.amp_env * 1.3f, 0.0f, 1.0f)
                                         : setting ? 0.7f : 0.12f;
        bs.vamt = approach(bs.vamt, want, bs.dt * (want > bs.vamt ? 6.0f : 1.5f));
    }
    depth *= bs.vamt;
    bs.lean = 0.0f;
    bs.wob = lfo * depth;
    switch (proj.par[P_LFOSHAPE]) {
    case LFO_SINE:                                       /* a sway: side to side, leaning into it */
        bobx = lfo * depth * 16.0f;
        bs.lean = lfo * depth * 0.4f;
        break;
    case LFO_TRI:                                        /* a bob: up and down, stretching as it rises */
        boby = lfo * depth * 12.0f;
        sqy *= 1.0f - lfo * depth * 0.18f;
        sqx *= 1.0f + lfo * depth * 0.12f;
        break;
    case LFO_SQUARE:                                     /* a bounce: up in the air, squashed when it lands */
        boby = lfo > 0.0f ? -depth * 14.0f : 0.0f;
        sqy *= lfo > 0.0f ? 1.0f + depth * 0.15f : 1.0f - depth * 0.2f;
        sqx *= lfo > 0.0f ? 1.0f - depth * 0.08f : 1.0f + depth * 0.15f;
        break;
    case LFO_SAW:                                        /* a nod: the face drops, the body tips forward */
        g.face_dy = lfo * depth * 8.0f;
        boby = lfo * depth * 4.0f;
        bs.lean = lfo * depth * 0.15f;
        break;
    case LFO_RISE:                                       /* a heave: it fills up slowly, then lets it all out */
        sqx *= 1.0f + lfo * depth * 0.1f;
        sqy *= 1.0f + lfo * depth * 0.14f;
        boby = -lfo * depth * 5.0f;
        break;
    case LFO_DRIFT:                                      /* a wander: off somewhere, slowly, and back */
        bobx = lfo * depth * 15.0f;
        boby = depth * 5.0f * mm_sin_turns(bs.t * 0.11f + lfo * 0.15f);
        bs.lean = lfo * depth * 0.2f;
        break;
    case LFO_STEPS:                                      /* a stagger: sideways in four lurches */
        bobx = lfo * depth * 12.0f;
        boby = -mm_fabsf(lfo) * depth * 3.0f;
        bs.lean = lfo * depth * 0.3f;
        break;
    case LFO_THROB: {                                    /* a throb: two swells, then still, like a heart */
        const float swell = (lfo + 1.0f) * 0.5f;
        sqx *= 1.0f + swell * depth * 0.16f;
        sqy *= 1.0f + swell * depth * 0.12f;
        break;
    }
    default:                                             /* a twitch: sudden, all over */
        bobx = lfo * depth * 8.0f;
        boby = -mm_fabsf(lfo) * depth * 6.0f;
        bs.lean = -lfo * depth * 0.25f;
        break;
    }
    sqy *= 1.0f + 0.03f * mm_sin_turns(bs.t * (0.18f + 0.1f * (1.0f - bs.sleep)));   /* breathing */
    sqy *= 1.0f - 0.2f * bs.kick;
    sqx *= 1.0f + 0.12f * bs.kick;
    sqy *= 1.0f - 0.7f * bs.pancake;
    sqx *= 1.0f + 0.5f * bs.pancake;
    if (proj.par[P_STYLE] == ST_GABBER && sy_tel.drums_on && bs.kick > 0.2f) {   /* gabber: despair */
        bobx += b_rs() * 1.5f;
        boby += b_rs() * 1.0f;
    }
    /* the camera: on the Eyes page it moves in on the eyes, on the Mouth page on the mouth (the part you
     * are shaping fills the view); elsewhere it shows all of it */
    {
        const int on = ui.panel || preset_card();
        const float zt = on && ui.page == PG_EYES ? 2.1f : on && ui.page == PG_MOUTH ? 2.2f : 1.0f;
        const float ft = on && ui.page == PG_EYES ? -0.27f : on && ui.page == PG_MOUTH ? 0.36f : 0.0f;
        bs.zoom = approach(bs.zoom < 0.5f ? 1.0f : bs.zoom, zt, bs.dt * 5.0f);
        bs.focus = approach(bs.focus, ft, bs.dt * 5.0f);
        g.r *= bs.zoom;
        g.face_dy *= bs.zoom;
        boby *= bs.zoom;
        bobx *= bs.zoom;
    }
    g.cx = g.rcx + bobx + (mac(P_MNERVE) > 0.0f ? mac(P_MNERVE) * 2.4f * mm_sin_turns(bs.t * 11.0f) : 0.0f);   /* (NERVES: it shivers) */
    g.cy = g.rcy + boby - bs.shrug * 2.0f + 1.2f * mm_sin_turns(bs.t * 0.23f) + bs.pancake * g.r * 0.6f;   /* it hovers */
    g.cy -= bs.focus * g.r;                              /* the part in focus, to the middle */
    g.floor = mm_minf(g.cy + g.r * 0.8f + 6.0f + 3.0f * size, g.ab - 3.0f);   /* (from above: right under it) */
    if (g.floor < g.cy + g.r * 0.9f)                     /* (close up: the floor is out of the picture) */
        g.floor = (float)PX_H + 40.0f;
    {   /* (where the floor would be with the blob at rest: the puddle stays there while it bobs) */
        const float rest = g.rcy - bs.focus * g.r + g.r * 0.8f + 6.0f + 3.0f * size;
        g.pool = g.floor > (float)PX_H ? g.floor : mm_minf(rest + 5.0f + g.r * 0.2f, g.ab - 4.0f);
        g.pcx = g.rcx;
    }
    {   /* the punches' poses: half speed lies down flat on the floor, double speed flies up to the ceiling, a
         * stopping tape sinks and droops (its shadow stays where the floor is) */
        const float half = bs.pw[PU_HALF], dbl = bs.pw[PU_DOUBLE], stop = bs.pw[PU_STOP] * (1.0f - sy_tel.punch_k);
        sqy *= (1.0f - 0.45f * half) * (1.0f + 0.12f * dbl) * (1.0f - 0.2f * stop);
        sqx *= (1.0f + 0.4f * half) * (1.0f - 0.08f * dbl) * (1.0f + 0.08f * stop);
        g.cy += g.r * (0.5f * half + 0.3f * stop) - g.r * 0.72f * dbl;
        if (dbl > 0.5f && (b_rnd() & 3u) == 0u)          /* (speed: sparks off its underside) */
            spawn(PK_SPARK, g.cx + b_rs() * g.r * 0.6f, g.cy + g.r * 0.8f, b_rs() * 10.0f, 30.0f + b_rf() * 20.0f, 0.4f);
        if (bs.pw[PU_WASH] > 0.3f) {
            bs.wall_flash = mm_maxf(bs.wall_flash, bs.pw[PU_WASH]);
            if ((b_rnd() & 7u) == 0u)
                spawn(PK_STEAM, g.cx + b_rs() * g.r, g.cy + b_rs() * g.r * 0.5f, b_rs() * 4.0f, -6.0f, 1.2f);
        }
    }

    animate(&g);
    drips_move();
    if (sy_tel.notes != bs.lnotes) {                     /* a note: the light swings, by its pitch */
        bs.lnotes = sy_tel.notes;
        if (sy_tel.last_note >= 0)
            bs.lang_to = 0.08f + 0.34f * (float)((sy_tel.last_note * 7) % 24) / 23.0f;   /* below: right .. left */
    }
    bs.lang = approach(bs.lang, bs.lang_to, bs.dt * 4.0f);
    light_frame();
    draw_room(&g);
    draw_shadow(&g);
    draw_copies(&g, sqx, sqy);
    draw_body(&g, sqx, sqy);
    draw_face(&g);
    draw_puddle(&g);
    draw_tears(&g);
    draw_unlocks(&g);
    draw_voices(&g);
    draw_particles();
    punch_post(&g);
    draw_cassette(&g);
    draw_idle_macros();
    draw_panel(&g);
    draw_punch_knobs(&g);
#if BOARD_SMK37
    draw_macro_strip();
#endif
    draw_xp();
    draw_caption();
    px_present();
}
