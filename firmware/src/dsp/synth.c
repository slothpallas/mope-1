/* SPDX-License-Identifier: GPL-3.0-only */
/* MOPE-1's instrument: see synth.h. */
#include "synth.h"
#ifndef OM_HOST
#define MM_FN static inline __attribute__((always_inline))   /* (the engine runs from RAM: no outlined copies in XIP) */
#endif
#include "mopemath.h"

#ifdef OM_HOST
#define SY_POOL
#define SY_FAST
#else
#define SY_POOL __attribute__((section(".pool")))
#define SY_FAST __attribute__((section(".fast_text")))   /* (runs from RAM: see app.ld) */
#endif
#define BARRIER() __asm__ volatile("" ::: "memory")

/* ------------------------------------------------------------- params --- */
static const sy_param_t PARAMS[P_NPARAMS] = {
    {"Table", 0, SY_NTABLE - 1, 0}, {"Position", 0, 100, 20}, {"Detune", 0, 100, 25}, {"Sub", 0, 100, 30},
    {"Cutoff", 0, 100, 58}, {"Reso", 0, 100, 20}, {"Env amt", 0, 100, 35}, {"Mod decay", 0, 100, 45},
    {"Attack", 0, 100, 10}, {"Decay", 0, 100, 50}, {"Sustain", 0, 100, 60}, {"Release", 0, 100, 50},
    {"LFO rate", 0, 100, 30}, {"LFO depth", 0, 100, 25}, {"LFO shape", 0, LFO_NSHAPE - 1, LFO_SINE},
    {"LFO dest", 0, LD_N - 1, LD_POS},
    {"Chorus", 0, 100, 30}, {"Delay", 0, 100, 22}, {"Time", 0, 100, 50}, {"Feedback", 0, 100, 45},
    {"Reverb", 0, 100, 38}, {"Size", 0, 100, 62}, {"Fry", 0, 100, 0}, {"Tape", 0, 100, 35},
    {"Style", 0, ST_N - 1, ST_FUNERAL}, {"Tempo", 50, 200, 84}, {"Drums", 0, 100, 70}, {"Bass", 0, 100, 60},
    {"Glide", 0, 100, 0}, {"Octave", -3, 3, 0}, {"MIDI ch", 0, 16, 0}, {"MIDI out", 0, MO_N - 1, MO_OFF},
    {"Tune", -100, 100, 0}, {"Volume", 0, 100, 80},
    {"Voice", 0, 100, 80}, {"Gunk", 0, 100, 30}, {"Swing", 0, 100, 0}, {"Human", 0, 100, 15},
    {"Arp mode", 0, ARP_NMODE - 1, ARP_UP}, {"Arp rate", 0, ARP_NRATE - 1, 3}, {"Arp oct", 1, 3, 1},
    {"Arp gate", 5, 100, 55}, {"Loop bars", 0, 2, 1},
    {"B table", 0, SY_NTABLE - 1, 0}, {"B tune", -24, 24, -12}, {"B meets", 0, MEET_N - 1, MEET_MIX}, {"B level", 0, 100, 0},
    {"Filter", 0, FT_N - 1, FT_LOW}, {"Drive", 0, 100, 0},
    {"Mod attack", 0, 100, 0}, {"Env wave", -100, 100, 0},
    {"LFO2 rate", 0, 100, 55}, {"LFO2 depth", 0, 100, 0}, {"LFO2 shape", 0, LFO_NSHAPE - 1, LFO_TRI},
    {"LFO2 dest", 0, LD_N - 1, LD_PITCH},
    {"Level", -80, 80, 0},
    {"Tone", 0, 100, 50}, {"Dark", 0, 100, 50},
    {"Copy rate", 0, 100, 30}, {"Copy depth", 0, 100, 50}, {"Copy width", 0, 100, 100},
    {"Crackle", 0, 100, 0}, {"Dust", 0, 100, 0},
    {"Voices", 0, VM_N - 1, VM_POLY},
    {"Tempo is", 0, TM_N - 1, TM_GLOBAL}, {"Room sound", 0, AM_N - 1, AM_RAIN}, {"Auto bass", 0, 1, 1}, {"Bass way", 0, BS_N - 1, BS_BEAT},
    {"Clock", 0, CK_N - 1, CK_OWN}, {"Pressure", 0, AT_N - 1, AT_VIBRATO},
    {"Eyes", 0, 100, 50}, {"Bite", 0, 100, 50}, {"Nerves", 0, 100, 50}, {"Room", 0, 100, 50},
    {"Swirl", 0, 100, 0}, {"Swirl rate", 0, 100, 30}, {"Swirl depth", 0, 100, 60}, {"Swirl feedback", 0, 100, 30},
    {"Burn", 0, 100, 0}, {"Burn tone", 0, 100, 60}, {"Burn crush", 0, 100, 0}, {"Burn rate", 0, 100, 0},
    {"Mumble", 0, 100, 0}, {"Mumble way", 0, MB_N - 1, MB_BEAT}, {"Mumble range", 0, 100, 60}, {"Mumble reso", 0, 100, 50},
};
const sy_param_t *sy_param_info(int i) { return &PARAMS[i < 0 ? 0 : i >= P_NPARAMS ? P_NPARAMS - 1 : i]; }

const char *const SY_TABLE_NAME[SY_NTABLE] = {"PLAIN", "MOAN", "PULSE", "CRUSH", "WARBLE", "FOLD", "CHURCH", "SYNC",
                                                 "GLASS", "BREATH", "CRY", "HOLLOW", "BEND", "TOY", "ICE", "SAG"};

volatile sy_tel_t sy_tel;

/* ----------------------------------------------------------- commands --- */
enum { C_SET, C_ON, C_OFF, C_BEND, C_MOD, C_DRUMS, C_ARP, C_PANIC, C_REC, C_LUNDO, C_LCLEAR, C_LSTEP, C_LNUDGE, C_LLOAD, C_LSEL,
       C_PUNCH, C_PUNCHK, C_LNOTE, C_LLEN, C_SUS, C_PRESS, C_CKBPM, C_CKPOS, C_CKSTART, C_LSWAP, C_MUTE
#if BOARD_SMK37
       , C_HIT
#endif
};
typedef struct {
    uint8_t c;
    int16_t a, b;
} cmd_t;
#define QN 256u
static cmd_t q[QN];
static volatile uint32_t q_w, q_r;
/* full (a flood of MIDI): a note-off or a panic is never lost (it waits in its own place); the rest is
 * counted, and the UI sends its values again when there is room (sy_queue_room) */
static volatile uint8_t off_pend[128], off_any, panic_pend;
static void post(int c, int a, int b)
{
    uint32_t w = q_w;
    if (w - q_r >= QN) {
        if (c == C_OFF && a >= 0 && a < 128) {
            off_pend[a] = 1;
            off_any = 1;
        } else if (c == C_PANIC)
            panic_pend = 1;
        else
            sy_tel.dropped++;
        return;
    }
    q[w % QN].c = (uint8_t)c;
    q[w % QN].a = (int16_t)a;
    q[w % QN].b = (int16_t)b;
    BARRIER();
    q_w = w + 1;
}
static inline __attribute__((always_inline)) int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
void sy_set(int p, int v) { post(C_SET, p, v); }
void sy_note_on(int note, int vel) { post(C_ON, clampi(note, 0, 127), clampi(vel, 1, 127)); }
void sy_note_off(int note) { post(C_OFF, clampi(note, 0, 127), 0); }
void sy_bend(int v) { post(C_BEND, clampi(v, -8192, 8191), 0); }
void sy_mod(int v) { post(C_MOD, clampi(v, 0, 127), 0); }
void sy_drums(int on) { post(C_DRUMS, on, 0); }
void sy_arp(int on) { post(C_ARP, on, 0); }
void sy_sustain(int on) { post(C_SUS, on != 0, 0); }
void sy_press(int v) { post(C_PRESS, clampi(v, 0, 127), 0); }
void sy_clock_bpm(int bpm_x100) { post(C_CKBPM, clampi(bpm_x100, 0, 30000), 0); }
void sy_clock_pos(int beat, int frac) { post(C_CKPOS, beat & 1023, clampi(frac, 0, 9999)); }
void sy_clock_start(void) { post(C_CKSTART, 0, 0); }
void sy_rec(int on) { post(C_REC, on, 0); }
void sy_loop_undo(void) { post(C_LUNDO, 0, 0); }
void sy_loop_clear(void) { post(C_LCLEAR, 0, 0); }
void sy_loop_step(int step, int note) { post(C_LSTEP, step, clampi(note, 0, 127)); }
void sy_loop_nudge(int field, int delta) { post(C_LNUDGE, field, delta); }
void sy_loop_select(int step) { post(C_LSEL, step, 0); }
void sy_loop_note(int step, int note) { post(C_LNOTE, step, clampi(note, 0, 127)); }
void sy_loop_len(int step, int note, int delta) { post(C_LLEN, step * 128 + clampi(note, 0, 127), delta); }
static const sy_ev_t *load_src;
void sy_loop_load(const sy_ev_t *ev, int n)
{
    load_src = ev;
    post(C_LLOAD, clampi(n, 0, SY_LOOP_MAX), 0);
}
void sy_panic(void) { post(C_PANIC, 0, 0); }
static sy_ev_t (*pat_ev)[SY_LOOP_MAX];
static uint16_t *pat_n;
void sy_loop_slots(sy_ev_t (*ev)[SY_LOOP_MAX], uint16_t *n)
{
    pat_ev = ev;
    pat_n = n;
}
void sy_loop_swap(int out, int in, int bars) { post(C_LSWAP, (out & 15) << 4 | (in & 15), clampi(bars, 0, 2)); }
void sy_mute(int mask) { post(C_MUTE, mask & 7, 0); }
#if BOARD_SMK37
void sy_hit(int d, int vel) { if (d >= 0 && d < SY_TR_BASS && vel > 0) post(C_HIT, d, vel > 127 ? 127 : vel); }
#endif
int sy_queue_room(void) { return (int)(QN - (q_w - q_r)); }
void sy_punch(int fx, int on)
{
    if (fx >= 0 && fx < PU_N)
        post(C_PUNCH, fx, on);
}
/* the knobs as they are out of the box: the punches as they always were */
const uint8_t SY_PUNCH_KDEF[PU_N][PU_KN] = {
    {8, 15},  /* HALF: how far down (a fourth .. two octaves), smear */
    {8, 8},   /* DOUBLE: how far up (a fourth .. two octaves), window */
    {9, 8},   /* STOP: how long (a scratch-stop .. a turntable left to stop, ~3 s), the brake's curve */
    {8, 4},   /* REVERSE: slice, soft seams */
    {8, 8},   /* REPEAT: the roll's length (1/32 .. 1/2), its pitch (down .. up an octave) */
    {8, 8},   /* STUTTER: the same */
    {8, 15},  /* GATE: rate (1/64 .. 1/4), how deep */
    {8, 15},  /* GRAIN: grain size, scatter */
    {8, 8},   /* CRUSH: bits, rate */
    {15, 8},  /* SWEEP: where the filter goes (left of the middle a high-pass, right a low-pass), scream */
    {15, 10}, /* WASH: how long it hangs, the dry gone */
    {8, 15},  /* WOBBLE: how fast, how deep */
};
void sy_punch_knob(int fx, int k, int v)
{
    if (fx >= 0 && fx < PU_N && k >= 0 && k < PU_KN)
        post(C_PUNCHK, fx * PU_KN + k, clampi(v, 0, PU_KMAX));
}

static int16_t par[P_NPARAMS];
static uint32_t rng = 0x2545F491u;
SY_FAST static inline uint32_t rnd(void)
{
    uint32_t x = rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return rng = x;
}
SY_FAST static inline float rndf(void) { return (float)(rnd() >> 8) * (1.0f / 16777216.0f); }
SY_FAST static inline float rnds(void) { return rndf() * 2.0f - 1.0f; }
static inline __attribute__((always_inline)) float pf(int p) { return (float)par[p] * 0.01f; }        /* a 0..100 value as 0..1 */
/* the tempo: its own (Tempo), or a MIDI clock's while one comes (CK_FOLLOW), that one a little faster or
 * slower until the band is where the clock is (ck_rate) */
static float ck_bpm, ck_rate = 1.0f;
SY_FAST static inline float bpm(void) { return ck_bpm > 0.0f ? ck_bpm * ck_rate : (float)par[P_TEMPO]; }
/* the tempo as the per-sample clocks want it, worked out once a block (tempo_block): a beat in samples, its
 * inverse, the clock out's step. (A division every sample, five times over, cost the FM-1 a few %.) */
static float beat_n = SY_SR * 60.0f / 84.0f, beat_inv = 84.0f / (SY_SR * 60.0f), ck_out_inc;
/* a time knob: 1 ms .. ~8 s, doubling every 7.7 steps */
SY_FAST static inline float knob_s(int p) { return 0.001f * mm_exp2f(pf(p) * 13.0f); }
SY_FAST static inline float coef_s(float s) { return 1.0f - mm_expf(-1.0f / (s * SY_SR)); }

/* ------------------------------------------------------------- tables --- */
/* Each frame is drawn in the time domain (1024 points), taken apart into its harmonics (a DFT), and
 * rebuilt band-limited at five sizes. Five lookups of one frame are each other's mip levels: the
 * voice picks the one whose top harmonic stays under Nyquist for its pitch. int16: 64 KiB in all. */
#define SRC_N 1024
#define NMIP 5
static const uint16_t MIP_LEN[NMIP] = {256, 128, 64, 32, 32};
static const uint8_t MIP_H[NMIP] = {96, 48, 24, 12, 5};
static const uint16_t MIP_OFF[NMIP] = {0, 256, 384, 448, 480};
#define FRAME_N 512                                     /* the five, one after the other */
static int16_t wt[SY_NTABLE][SY_NFRAME][FRAME_N] SY_POOL;
/* the punch's buffer: the last 371 ms of the mix, stereo, at half rate. While the tables build it is
 * their scratch (a sine and one frame's samples), and cleared after. */
#define PU_LEN 8192u                                   /* the buffer, half-rate frames (PU_N: the punches)*/
static int16_t pu_buf[2][PU_LEN] SY_POOL;
#define sintab ((float *)(void *)pu_buf)
#define src ((float *)(void *)pu_buf + SRC_N)
_Static_assert(2u * SRC_N * sizeof(float) <= sizeof pu_buf, "the tables' scratch fits in the punch's buffer");
#define WT_S (1.0f / 32767.0f)

static inline float st(int i) { return sintab[i & (SRC_N - 1)]; }
static inline __attribute__((always_inline)) float tri(float x) { x -= mm_floorf(x); return x < 0.5f ? 4.0f * x - 1.0f : 3.0f - 4.0f * x; }
static inline float saw(float x) { x -= mm_floorf(x); return 2.0f * x - 1.0f; }

/* frame f (0..1) of table t at x (0..1): the recipes */
static float recipe(int t, float m, float x)
{
    float s = mm_sin_turns(x), y;
    switch (t) {
    case 0: {                                           /* PLAIN: a sine, a square at the middle (frame 4), a saw at the end */
        const float f = m * 7.0f;
        float sq = 0.0f, sw = 0.0f;
        int h;
        for (h = 1; h <= 48; h++) {
            const float a = mm_sin_turns(x * (float)h) / (float)h;
            sw += a;
            if (h & 1)
                sq += a;
        }
        if (f <= 4.0f)
            return s + (sq - s) * (f * 0.25f);
        return sq + (sw - sq) * ((f - 4.0f) * (1.0f / 3.0f));
    }
    case 1: {                                           /* MOAN: a voice from "oo" to "ah" to "ee" */
        static const float F1[3] = {300.0f, 750.0f, 280.0f}, F2[3] = {870.0f, 1150.0f, 2250.0f};
        static float last_m = -1.0f, amp[61];           /* the vowel's harmonics: once a frame, not a sample */
        float sum = 0.0f;
        int h;
        if (m != last_m) {
            float k = m * 2.0f, f1, f2;
            int i = k >= 1.0f ? 1 : 0;
            k -= (float)i;
            f1 = F1[i] + (F1[i + 1] - F1[i]) * k;
            f2 = F2[i] + (F2[i + 1] - F2[i]) * k;
            for (h = 1; h <= 60; h++) {
                float fr = 110.0f * (float)h, a1 = (fr - f1) / 120.0f, a2 = (fr - f2) / 180.0f;
                amp[h] = mm_expf(-a1 * a1) + 0.6f * mm_expf(-a2 * a2) + 0.15f / (float)h;
            }
            last_m = m;
        }
        for (h = 1; h <= 60; h++)
            sum += amp[h] * mm_sin_turns(x * (float)h);
        return sum;
    }
    case 2: {                                           /* PULSE: saw, then a square, then a thin pulse */
        float w = 0.5f + 0.45f * m;
        return m < 0.25f ? saw(x) * (1.0f - 4.0f * m) + (saw(x) - saw(x + 0.5f)) * 4.0f * m * 0.5f
                         : 0.5f * (saw(x) - saw(x + w));
    }
    case 3: {                                           /* CRUSH: a sine on fewer and fewer steps */
        float lv = 2.0f + 30.0f * (1.0f - m) * (1.0f - m), hold = 64.0f - 56.0f * m;
        float xq = mm_floorf(x * hold) / hold, v = mm_sin_turns(xq) + 0.3f * m * mm_sin_turns(3.0f * xq);
        return mm_floorf(v * lv + 0.5f) / lv;
    }
    case 4: {                                           /* WARBLE: a sine off a stretched tape, saturated */
        float wx = x + 0.08f * m * mm_sin_turns(x) + 0.03f * m * mm_sin_turns(3.0f * x);
        y = mm_sin_turns(wx) + 0.35f * m * mm_sin_turns(2.0f * wx);
        return mm_tanhf(y * (1.0f + 2.5f * m));
    }
    case 5: {                                           /* FOLD: a sine through a wavefolder */
        float g = 1.0f + 5.0f * m;
        return mm_sin_turns(s * g * 0.25f);
    }
    case 6: {                                           /* CHURCH: drawbars, pulled out one by one */
        static const float H[7] = {1.0f, 2.0f, 3.0f, 4.0f, 6.0f, 8.0f, 12.0f};
        static const float A0[7] = {1.0f, 0.5f, 0.0f, 0.2f, 0.0f, 0.0f, 0.0f};
        static const float A1[7] = {0.7f, 0.8f, 0.6f, 0.7f, 0.5f, 0.6f, 0.4f};
        int i;
        for (y = 0.0f, i = 0; i < 7; i++)
            y += (A0[i] + (A1[i] - A0[i]) * m) * mm_sin_turns(x * H[i]);
        return y;
    }
    case 7: {                                           /* SYNC: a saw hard-synced, the ratio rising */
        float r = 1.0f + 5.0f * m, p = x * r;
        return saw(p) * (1.0f - 0.5f * x);
    }
    case 8: {                                           /* GLASS: a few far-apart partials, the high ones ringing out */
        static const float H[6] = {1.0f, 3.0f, 7.0f, 11.0f, 17.0f, 23.0f};
        int i;
        for (y = 0.0f, i = 0; i < 6; i++) {
            const float k = (float)i / 5.0f, a = i == 0 ? 1.0f - 0.5f * m : (0.5f - 0.35f * k) * (0.15f + m * (0.6f + k));
            y += a * mm_sin_turns(x * H[i]);
        }
        return y;
    }
    case 9: {                                           /* BREATH: a sine, and air rising round it */
        int h;
        for (y = s, h = 9; h <= 60; h++) {
            const uint32_t r = (uint32_t)h * 2654435761u;   /* each harmonic its own phase and weight */
            const float ph = (float)(r >> 20 & 1023u) / 1024.0f, a = (0.4f + (float)(r >> 10 & 255u) / 425.0f) / (float)h;
            y += m * 2.2f * a * mm_sin_turns(x * (float)h + ph);
        }
        return y;
    }
    case 10: {                                          /* CRY: a saw through a peak that climbs the harmonics */
        const float peak = 2.0f + 22.0f * m;
        int h;
        for (y = 0.0f, h = 1; h <= 40; h++) {
            const float d = ((float)h - peak) / 1.6f;
            y += (0.35f + 2.6f * mm_expf(-d * d)) / (float)h * mm_sin_turns(x * (float)h);
        }
        return y;
    }
    case 11: {                                          /* HOLLOW: odd harmonics only, a clarinet's softness to a square */
        int h;
        for (y = 0.0f, h = 1; h <= 31; h += 2)
            y += mm_powf((float)h, -(2.0f - m)) * mm_sin_turns(x * (float)h);
        return y;
    }
    case 12: {                                          /* BEND: a sine with its phase bent, sharper and sharper */
        const float d = 0.5f - 0.44f * m, p = x < d ? x * 0.5f / d : 0.5f + (x - d) * 0.5f / (1.0f - d);
        return mm_sin_turns(p + 0.25f) * (1.0f - 0.3f * m);
    }
    case 13: {                                          /* TOY: a four-bit triangle, then thinner and thinner pulses */
        const float tq = mm_floorf((tri(x) + 1.0f) * 7.5f + 0.5f) / 7.5f - 1.0f, w = 0.5f - 0.38f * m;
        const float pulse = x < w ? 1.0f : -1.0f;
        return tq * (1.0f - m) + pulse * m * 0.7f;
    }
    case 14: {                                          /* ICE: a sine modulating its octave, harder and harder */
        const float index = 5.0f * m * m + 0.4f * m;
        return mm_sin_turns(x + index * (1.0f / MM_TWO_PI) * mm_sin_turns(2.0f * x));
    }
    default: {                                          /* SAG: a sine that can't hold itself up: its top flattens, it droops */
        y = s > 0.0f ? s * (1.0f - 0.55f * m * s) : s * (1.0f + 0.25f * m);
        return mm_tanhf(y * (1.0f + 1.5f * m) + 0.12f * m * mm_sin_turns(2.0f * x + 0.25f));
    }
    }
}

void (*sy_boot_tick)(void);                             /* called now and then while the tables build */
static void tables_build(void)
{
    int t, f, i, h, m;
    static float ha[97], hb[97];
    for (i = 0; i < SRC_N; i++)
        sintab[i] = mm_sin_turns((float)i / (float)SRC_N);
    for (t = 0; t < SY_NTABLE; t++)
        for (f = 0; f < SY_NFRAME; f++) {
            float pk = 0.0f, g, rms = 0.0f;
            const float mm = (float)f / (float)(SY_NFRAME - 1);
            if (sy_boot_tick)
                sy_boot_tick();                         /* (the device's watchdog) */
            for (i = 0; i < SRC_N; i++)
                src[i] = recipe(t, mm, (float)i / (float)SRC_N);
            for (h = 1; h <= 96; h++) {                 /* the harmonics (the DC is dropped) */
                float a = 0.0f, b = 0.0f;
                for (i = 0; i < SRC_N; i++) {
                    a += src[i] * st(h * i);
                    b += src[i] * st(h * i + SRC_N / 4);
                }
                ha[h] = a * (2.0f / (float)SRC_N);
                hb[h] = b * (2.0f / (float)SRC_N);
            }
            for (m = 0; m < NMIP; m++) {
                const int n = MIP_LEN[m], step = SRC_N / n;
                float tmp[256];
                for (i = 0; i < n; i++) {
                    float v = 0.0f;
                    for (h = 1; h <= MIP_H[m]; h++) {
                        /* the top few fade out: no edge in the spectrum, no ringing */
                        float w = h > MIP_H[m] - 3 ? 0.25f * (float)(MIP_H[m] - h + 1) : 1.0f;
                        v += w * (ha[h] * st(h * i * step) + hb[h] * st(h * i * step + SRC_N / 4));
                    }
                    tmp[i] = v;
                    if (m == 0 && mm_fabsf(v) > pk)
                        pk = mm_fabsf(v);
                    if (m == 0)
                        rms += v * v;
                }
                if (m == 0) {
                    pk = pk > 1e-6f ? pk : 1.0f;
                    rms = mm_sqrtf(rms / (float)n);
                }
                g = 30000.0f / pk;
                if (t == 0 && rms > 1e-6f && 21213.0f / rms < g)
                    g = 21213.0f / rms;                 /* (PLAIN: as loud as its sine all the way, not just as high) */
                for (i = 0; i < n; i++) {
                    float v = mm_clampf(tmp[i] * g, -32767.0f, 32767.0f);
                    wt[t][f][MIP_OFF[m] + i] = (int16_t)(v < 0.0f ? v - 0.5f : v + 0.5f);
                }
            }
        }
    for (i = 0; i < (int)PU_LEN; i++)                     /* (the scratch, given back to the punch) */
        pu_buf[0][i] = pu_buf[1][i] = 0;
}

/* one table read: frames f0 and f0+1 mixed by fr, at phase ph, mip m */
/* one frame only: the shadow's (half the reads; its position moves in frame steps) */
SY_FAST static inline float wt_read1(const int16_t *a, uint32_t len, float ph)
{
    float x = ph * (float)len, k;
    uint32_t i = (uint32_t)x, j;
    k = x - (float)i;
    i &= len - 1u;
    j = (i + 1u) & (len - 1u);
    return ((float)a[i] + ((float)a[j] - (float)a[i]) * k) * WT_S;
}
/* a soft clip with no divide: the drive's (a cubic, flat from 1.5) */
SY_FAST static inline float soft_clip(float x)
{
    const float c = x < -1.5f ? -1.5f : x > 1.5f ? 1.5f : x;
    return c - 0.148148148f * c * c * c;
}
static inline __attribute__((always_inline)) float wt_read(const int16_t *a, const int16_t *b, float fr, uint32_t len, float ph)
{
    float x = ph * (float)len, k;
    uint32_t i = (uint32_t)x, j;
    k = x - (float)i;
    i &= len - 1u;
    j = (i + 1u) & (len - 1u);
    {
        float va = (float)a[i] + ((float)a[j] - (float)a[i]) * k;
        float vb = (float)b[i] + ((float)b[j] - (float)b[i]) * k;
        return (va + (vb - va) * fr) * WT_S;
    }
}

float sy_shape(int table, float pos, float phase)
{
    float p = mm_clampf(pos, 0.0f, 1.0f) * (float)(SY_NFRAME - 1), fr;
    int f = (int)p;
    if (f >= SY_NFRAME - 1)
        f = SY_NFRAME - 2;
    fr = p - (float)f;
    table = table < 0 ? 0 : table >= SY_NTABLE ? SY_NTABLE - 1 : table;
    phase -= mm_floorf(phase);
    return wt_read(wt[table][f], wt[table][f + 1], fr, 256u, phase);
}

/* ------------------------------------------------------------- voices --- */
enum { ST_OFF, ST_ATT, ST_DEC, ST_SUS, ST_REL };
typedef struct {
    uint8_t stage, gate, note;
    float env, menv, vel;
    uint8_t mrise;                                     /* the mod envelope still on its way up */
    uint16_t comb_w;                                   /* the comb's write place (FT_COMB) */
    float comb_dull;                                   /* ...and its low-pass, in the loop */
    float ph[2], phsub, phb;                           /* (phb: oscillator B, the shadow) */
    float cents, cents_to;                             /* now, and where the glide goes */
    float drift, drift_to;
    float s1[2], s2[2];                                /* the filter, per oscillator (they pan apart) */
    uint32_t age;
    float shed;                                        /* let go fast: the load was too much (0: no) */
} voice_t;
static voice_t vc[SY_NVOICE];
#define COMB_N 512u                                    /* a comb down to 86 Hz */
static float comb_line[SY_NVOICE][COMB_N] SY_POOL;
static uint32_t age_n;
static float bend_c, mod_amt, press, press_to, vib_ph;
static uint8_t sus_on, sus_note[128];             /* the pedal down; the notes it is keeping (let go meanwhile) */
static uint8_t key_held[128];                      /* your keys down now (the panel's or MIDI's), not the band's or the loop's */

/* the load guard: when a block takes too long (sy_load, from the device), fewer voices may sound
 * until it has been calm for a while. The FM-1 crackles otherwise. */
static int vcap = SY_NVOICE, vcap_sound = SY_NVOICE;   /* (the guard's; what this sound allows) */
static uint32_t load_hot, load_calm;
/* ...and before it: the last block's load and how many voices made it, so a chord starts only as many voices
 * as there is room for (six at once used to run a block late before the guard could act) */
static int load_pct, load_voices = SY_NVOICE;
static float voice_cost = 6.6f;                         /* (this sound's, % of a block a voice: render_voices) */
SY_FAST static int voice_room(void)                             /* the most voices that may sound now (the guard's, the sound's, the load's) */
{
    int cap = vcap < vcap_sound ? vcap : vcap_sound;
    if (load_pct > 0) {                                 /* (the room the last block left, up to 80%: clear of the guard's 88) */
        const int fits = load_voices + (int)((80.0f - (float)load_pct) / voice_cost);
        cap = fits < cap ? (fits < 1 ? 1 : fits) : cap;
    }
    return cap;
}
static inline __attribute__((always_inline)) int voice_oldest(int released_only)
{
    int i, best = -1;
    uint32_t oldest = 0xFFFFFFFFu;
    for (i = 0; i < SY_NVOICE; i++)
        if (vc[i].stage != ST_OFF && vc[i].shed == 0.0f && (!released_only || !vc[i].gate) && vc[i].age < oldest) {
            oldest = vc[i].age;
            best = i;
        }
    return best;
}
static inline __attribute__((always_inline)) int voices_kept(void)
{
    int i, n = 0;
    for (i = 0; i < SY_NVOICE; i++)
        n += vc[i].stage != ST_OFF && vc[i].shed == 0.0f;
    return n;
}
static inline __attribute__((always_inline)) void voice_shed(void)                           /* the oldest let go (or the oldest) fades in ~5 ms */
{
    int v = voice_oldest(1);
    if (v < 0)
        v = voice_oldest(0);
    if (v >= 0) {
        vc[v].shed = 0.004f;
        vc[v].stage = ST_REL;
        vc[v].gate = 0;
        sy_tel.steals++;
    }
}
void sy_load(int pct)
{
    const int sounding = voices_kept();
    load_pct = pct;
    load_voices = sounding;
    if (pct >= 88) {
        load_calm = 0;
        if (++load_hot >= 2u && sounding > 2) {       /* two in a row: one voice goes, quickly */
            voice_shed();
            vcap = sounding - 1;
            load_hot = 0;
        }
    } else {
        load_hot = 0;
        if (pct < 65 && vcap < SY_NVOICE && ++load_calm >= 344u) {   /* calm for two seconds: one more */
            vcap++;
            load_calm = 0;
        }
    }
}

SY_FAST static int voice_find(int note)
{
    int i, best = -1, sounding = 0;
    uint32_t oldest = 0xFFFFFFFFu;
    for (i = 0; i < SY_NVOICE; i++)                    /* the same note again: its voice */
        if (vc[i].stage != ST_OFF && vc[i].note == note && vc[i].shed == 0.0f)
            return i;
    for (i = 0; i < SY_NVOICE; i++)
        sounding += vc[i].stage != ST_OFF;
    if (sounding < voice_room())
        for (i = 0; i < SY_NVOICE; i++)
            if (vc[i].stage == ST_OFF)
                return i;
    for (i = 0; i < SY_NVOICE; i++)                    /* the oldest one let go */
        if (!vc[i].gate && vc[i].stage != ST_OFF && vc[i].age < oldest) {
            oldest = vc[i].age;
            best = i;
        }
    if (best < 0)
        for (i = 0; i < SY_NVOICE; i++)                /* the oldest of all */
            if (vc[i].stage != ST_OFF && vc[i].age < oldest) {
                oldest = vc[i].age;
                best = i;
            }
    sy_tel.steals++;
    return best;
}

SY_FAST static void voice_take(int i, int note, int vel, float c, int again)   /* voice i to a note (again: its envelope from the start) */
{
    voice_t *v = &vc[i];
    if (v->stage == ST_OFF || v->shed > 0.0f) {         /* a fresh voice: from silence, no glide */
        v->shed = 0.0f;
        v->env = 0.0f;
        v->cents = c;
        v->ph[0] = rndf();
        v->ph[1] = rndf();
        v->phsub = 0.0f;
        v->phb = v->ph[0];                             /* (B starts with A: no extra dice, the old sounds stay) */
        v->s1[0] = v->s1[1] = v->s2[0] = v->s2[1] = 0.0f;
        v->comb_dull = 0.0f;
        {
            int j;
            for (j = 0; j < (int)COMB_N; j++)
                comb_line[i][j] = 0.0f;
        }
        v->drift = v->drift_to = 0.0f;
    } else if (par[P_GLIDE] == 0) {
        v->cents = c;
    }
    /* a stolen or repeated voice keeps its level: the attack starts from where it is (no click) */
    v->cents_to = c;
    v->note = (uint8_t)note;
    v->gate = 1;
    if (again) {
        v->vel = 0.35f + 0.65f * (float)vel / 127.0f;
        v->stage = ST_ATT;
        v->menv = v->menv > 0.0f ? v->menv : 0.0f;
        v->mrise = 1;
    }
    v->age = ++age_n;
}

/* MONO, LEGATO, UNISON: the keys held, newest last; the sound is the newest. LEGATO: a note while one is
 * held slides there without starting again; letting the newest go goes back to the one before. */
static uint8_t mono_held[16], mono_vel[16], mono_n;  /* (each one's velocity as played: going back, it plays as it was) */
static const float UNI_CENTS[4] = {0.0f, -9.0f, 9.0f, -17.0f};   /* (UNISON: four, spread) */
SY_FAST static int mono_voices(void)                            /* (UNISON: four, or as many as there is room for) */
{
    const int room = voice_room();
    return par[P_VMODE] == VM_UNISON ? (room < 4 ? room : 4) : 1;
}
SY_FAST static void mono_play(int note, int vel, int again)
{
    const int u = mono_voices();
    int k;
    for (k = 0; k < u; k++)
        voice_take(k, note, vel, (float)note * 100.0f + (u > 1 ? UNI_CENTS[k] : 0.0f), again);
    for (; k < SY_NVOICE; k++)                          /* (no others: a mode just changed, or fewer voices) */
        if (vc[k].gate) {
            vc[k].gate = 0;
            vc[k].stage = ST_REL;
        }
}
SY_FAST static void note_on(int note, int vel)
{
    if (par[P_VMODE] == VM_POLY)
        voice_take(voice_find(note), note, vel, (float)note * 100.0f, 1);
    else {
        int i, j, was = mono_n;
        for (i = j = 0; i < mono_n; i++)                /* (already held: to the top) */
            if (mono_held[i] != note) {
                mono_vel[j] = mono_vel[i];
                mono_held[j++] = mono_held[i];
            }
        mono_n = (uint8_t)j;
        if (mono_n >= 16) {                             /* (full: the oldest forgotten) */
            for (i = 1; i < mono_n; i++) {
                mono_held[i - 1] = mono_held[i];
                mono_vel[i - 1] = mono_vel[i];
            }
            mono_n--;
        }
        mono_vel[mono_n] = (uint8_t)clampi(vel, 1, 127);
        mono_held[mono_n++] = (uint8_t)note;
        mono_play(note, vel, !(par[P_VMODE] == VM_LEGATO && was > 0 && vc[0].gate));
    }
    sy_tel.notes++;
    sy_tel.last_note = (int16_t)note;
}

SY_FAST static void note_off(int note)
{
    int i, j;
    if (par[P_VMODE] != VM_POLY && mono_n) {
        const int top = mono_held[mono_n - 1] == note;
        for (i = j = 0; i < mono_n; i++)
            if (mono_held[i] != note) {
                mono_vel[j] = mono_vel[i];
                mono_held[j++] = mono_held[i];
            }
        mono_n = (uint8_t)j;
        if (top && mono_n) {                            /* back to the one held before */
            mono_play(mono_held[mono_n - 1], mono_vel[mono_n - 1], par[P_VMODE] == VM_MONO);
            return;
        }
        if (mono_n)
            return;
    }
    for (i = 0; i < SY_NVOICE; i++)
        if (vc[i].gate && (vc[i].note == note || par[P_VMODE] != VM_POLY)) {
            vc[i].gate = 0;
            vc[i].stage = ST_REL;
        }
}

static void rec_on(int note, int vel);                 /* (the loop records these: below) */
static void rec_off(int note);

/* ----------------------------------------------------------- MIDI out --- */
/* MIDI OUT at NOTES: the arpeggiator's and the loop's notes go out too, on the MIDI channel; at ALL also
 * the auto-bass (the next channel up, past 10) and the drums (10, General MIDI's notes). The keys
 * themselves the UI sends. CK_LEAD: the clock, Start and Stop. */
void (*sy_midi_out)(uint32_t pkt);
static uint8_t mo_held[128];                            /* notes sent on and not off yet: their channel + 1 */
static int8_t mo_bass = -1;                             /* the bass's note sounding out there, -1 none */
static uint8_t mo_bass_ch, mo_drum[6];                  /* its channel; each drum's note still on (0 none) */
static const uint8_t MO_DRUM_NOTE[6] = {36, 38, 39, 42, 46, 37};   /* kick snare clap hat open-hat perc */
SY_FAST static int mo_ch(void) { return par[P_MIDICH] ? par[P_MIDICH] - 1 : 0; }
SY_FAST static int mo_bass_chan(void) { const int c = (mo_ch() + 1) % 16; return c == 9 ? 10 : c; }
SY_FAST static void mo_send(uint32_t st, int d1, int d2)
{
    if (sy_midi_out)
        sy_midi_out(st >> 4 | st << 8 | (uint32_t)(d1 & 127) << 16 | (uint32_t)(d2 & 127) << 24);
}
SY_FAST static void mo_note(int ch, int on, int n, int vel) { mo_send((on ? 0x90u : 0x80u) | (uint32_t)ch, n, on ? vel : 0); }
SY_FAST static void band_on(int n, int vel)                     /* a note of the band's: it sounds, and goes out */
{
    note_on(n, vel);
    if (par[P_MIDIOUT] < MO_NOTES)
        return;
    if (mo_held[n])                                     /* (again: the one before ends first) */
        mo_note(mo_held[n] - 1, 0, n, 0);
    mo_note(mo_ch(), 1, n, vel);
    mo_held[n] = (uint8_t)(mo_ch() + 1);
}
SY_FAST static void band_off(int n)
{
    note_off(n);
    if (mo_held[n]) {
        mo_note(mo_held[n] - 1, 0, n, 0);
        mo_held[n] = 0;
    }
}
SY_FAST static void mo_bass_off(void)
{
    if (mo_bass >= 0)
        mo_note(mo_bass_ch, 0, mo_bass, 0);
    mo_bass = -1;
}
SY_FAST static void mo_drums_off(void)
{
    int i;
    for (i = 0; i < 6; i++)
        if (mo_drum[i]) {
            mo_note(9, 0, mo_drum[i], 0);
            mo_drum[i] = 0;
        }
}
SY_FAST static void mo_all_off(void)                            /* whatever the engine left on out there, off */
{
    int k;
    for (k = 0; k < 128; k++)
        if (mo_held[k]) {
            mo_note(mo_held[k] - 1, 0, k, 0);
            mo_held[k] = 0;
        }
    mo_bass_off();
    mo_drums_off();
}

/* ---------------------------------------------------------- arpeggiator --- */
/* While it is on, held notes don't sound: they become its pattern, low to high, over 1-3 octaves, and it
 * plays them one at a time at the tempo (or all at once, STAB), each for Gate of a step. With the drums
 * playing it starts each bar with them. */
static const float ARP_DIV[ARP_NRATE] = {1.0f, 2.0f, 3.0f, 4.0f, 6.0f, 8.0f};   /* steps a beat */
static uint8_t arp_on, arp_held[16], arp_nh, arp_vel = 90;
static int16_t arp_cur = -1;                            /* sounding: a note, or -2 the STAB chord */
static float arp_t, arp_len = 1.0f;
static uint32_t arp_seq;

SY_FAST static void arp_add(int n)
{
    int i, j;
    for (i = 0; i < arp_nh; i++)
        if (arp_held[i] == n)
            return;
    if (arp_nh >= 16)
        return;
    for (i = 0; i < arp_nh && arp_held[i] < n; i++)
        ;
    for (j = arp_nh; j > i; j--)
        arp_held[j] = arp_held[j - 1];
    arp_held[i] = (uint8_t)n;
    if (!arp_nh) {                                      /* the first: from the top of the pattern, now */
        arp_seq = 0;
        arp_t = arp_len;
    }
    arp_nh++;
}
SY_FAST static void arp_remove(int n)
{
    int i, j;
    for (i = 0; i < arp_nh; i++)
        if (arp_held[i] == n) {
            for (j = i; j + 1 < arp_nh; j++)
                arp_held[j] = arp_held[j + 1];
            arp_nh--;
            return;
        }
}
int sy_arp_held(uint8_t *out, int max)
{
    int i, n = arp_nh < max ? arp_nh : max;
    for (i = 0; i < n; i++)
        out[i] = arp_held[i];
    return n;
}
/* the index into held x octaves at step seq (the same for the screen as for the sound, but WANDER) */
static inline __attribute__((always_inline)) int arp_index(int total, uint32_t seq)
{
    const int mode = par[P_ARPMODE];
    if (total <= 1)
        return 0;
    if (mode == ARP_DOWN)
        return total - 1 - (int)(seq % (uint32_t)total);
    if (mode == ARP_UPDOWN) {
        const uint32_t per = (uint32_t)(2 * total - 2), p = seq % per;
        return p < (uint32_t)total ? (int)p : (int)(per - p);
    }
    if (mode == ARP_WANDER)
        return (int)((seq * 2654435761u >> 7) % (uint32_t)total);   /* (a fixed walk: the screen can draw it) */
    return (int)(seq % (uint32_t)total);
}
static inline __attribute__((always_inline)) int arp_note(int held_n, int seq)
{
    const int oct = par[P_ARPOCT], total = held_n * (par[P_ARPMODE] == ARP_STAB ? 1 : oct);
    int k;
    if (held_n <= 0 || held_n > arp_nh)
        return -1;
    if (par[P_ARPMODE] == ARP_STAB)
        return arp_held[0];
    k = arp_index(total, (uint32_t)seq);
    return arp_held[k % held_n] + 12 * (k / held_n);
}
int sy_arp_note(int held_n, int seq) { return arp_note(held_n, seq); }   /* (the panel's: in XIP) */
SY_FAST static void arp_release(void)
{
    int i;
    if (arp_cur == -2) {
        for (i = 0; i < arp_nh; i++) {
            band_off(arp_held[i]);
            rec_off(arp_held[i]);
        }
    } else if (arp_cur >= 0) {
        band_off(arp_cur);
        rec_off(arp_cur);
    }
    arp_cur = -1;
    sy_tel.arp_note = -1;
}
SY_FAST static void arp_tick(void)                             /* one sample */
{
    if (!arp_on)
        return;
    if (!arp_nh) {
        if (arp_cur != -1)
            arp_release();
        return;
    }
    arp_t += 1.0f;
    if (arp_cur != -1 && arp_t >= arp_len * pf(P_ARPGATE))
        arp_release();
    if (arp_t >= arp_len) {
        int i;
        arp_t -= arp_len;
        if (arp_t > arp_len)
            arp_t = 0.0f;
        if (arp_cur != -1)
            arp_release();
        if (par[P_ARPMODE] == ARP_STAB) {
            for (i = 0; i < arp_nh; i++) {
                band_on(arp_held[i], arp_vel);
                rec_on(arp_held[i], arp_vel);
            }
            arp_cur = -2;
            sy_tel.arp_note = arp_held[0];
        } else {
            const int n = arp_note(arp_nh, (int)arp_seq);
            band_on(n > 127 ? 127 : n, arp_seq % (uint32_t)(arp_nh * par[P_ARPOCT]) == 0u ? 110 : arp_vel);
            rec_on(n > 127 ? 127 : n, arp_vel);
            arp_cur = (int16_t)(n > 127 ? 127 : n);
            sy_tel.arp_note = arp_cur;
        }
        arp_seq++;
        sy_tel.arp_seq = arp_seq;
    }
}
SY_FAST static void arp_set(int on)
{
    int i;
    if (on && !arp_on) {                                /* what you hold now becomes the pattern (your keys only: the loop
                                                           plays on as it was recorded, chords stay chords) */
        arp_nh = 0;
        for (i = 0; i < SY_NVOICE; i++)
            if (vc[i].gate && key_held[vc[i].note]) {
                arp_add(vc[i].note);
                note_off(vc[i].note);
            }
        arp_on = 1;
        arp_t = arp_len;
    } else if (!on && arp_on) {                         /* and back: what is held sounds again */
        arp_release();
        arp_on = 0;
        for (i = 0; i < arp_nh; i++)
            note_on(arp_held[i], arp_vel);
        arp_nh = 0;
    }
    sy_tel.arp_on = arp_on;
}

/* ----------------------------------------------------------------- gunk --- */
/* The room's texture: rain on the window (filtered noise and drops), a record's crackle, the room's
 * rumble. It swells when nothing plays and steps back when something does. */
static float gk_idle, gk_rl, gk_rr, gk_hl, gk_hr, gk_rum, gk_crk, gk_drop, gk_dph, gk_dhz;
SY_FAST static void gunk_chunk(void)
{
    const float idle = sy_tel.voices || sy_tel.drums_on ? 0.0f : 1.0f;
    gk_idle += (idle - gk_idle) * (idle > gk_idle ? 0.002f : 0.03f);   /* slow back in, quick out */
}
/* The other rooms (Room sound, on the settings page). Each sample: a few one-pole filters on noise, a
 * sine or two, and now and then an event (a bird, a car, a gull, someone typing), counted in samples. */
static float am_a, am_b, am_c, am_d, am_e;             /* filters */
static float am_gust, am_gust_to, am_ev, am_evt, am_evph, am_evhz, am_pan, am_hum;
static uint32_t am_next, am_next2, am_t;
static int am_evn;
static float am_ev2t, am_ev2ph;
SY_FAST static inline float am_dice(float lo, float hi) { return lo + (hi - lo) * rndf(); }
SY_FAST static void room_other(int kind, float g, float *ol, float *or_)
{
    const float n = rnds(), inv = 1.0f / SY_SR;
    float l = 0.0f, r = 0.0f, x;
    am_t++;
    switch (kind) {
    case AM_FOREST: {   /* wind in the leaves, gusting; a bird now and then; crickets when it is quiet */
        if ((am_t & 1023u) == 0u) {
            if (rndf() < 0.01f)
                am_gust_to = am_dice(0.15f, 1.0f);
            am_gust += (am_gust_to - am_gust) * 0.03f;
        }
        am_a += 0.05f * (n - am_a);                     /* the wind: a soft band of noise */
        am_b += 0.004f * (am_a - am_b);
        am_c += 0.5f * (rnds() - am_c);                 /* the leaves: brighter, with the gusts */
        x = (am_a - am_b) * 1.6f * am_gust + (am_c - am_a) * 0.25f * am_gust * am_gust * (0.6f + 0.4f * rnds());
        l += x;
        r += x * 0.8f + (am_c - am_a) * 0.05f * am_gust;
        if (am_t >= am_next) {                          /* a bird: a phrase of a few chirps */
            am_evn = 2 + (int)(rnd() % 4u);
            am_evt = 0.0f;
            am_evhz = am_dice(2800.0f, 4600.0f);
            am_pan = am_dice(0.15f, 0.85f);
            am_next = am_t + (uint32_t)(am_dice(3.0f, 9.0f) * SY_SR);
        }
        if (am_evn > 0) {
            const float T = 0.09f * SY_SR, f = am_evt / T;
            am_evt += 1.0f;
            am_evph += am_evhz * (1.0f + 0.35f * f) * inv;  /* (each chirp rises) */
            am_evph -= (float)(int)am_evph;
            x = mm_sin_turns(am_evph) * (f < 0.15f ? f / 0.15f : 1.0f - (f - 0.15f) / 0.85f) * 0.22f;
            l += x * (1.0f - am_pan);
            r += x * am_pan;
            if (am_evt >= T * 1.6f) {
                am_evt = 0.0f;
                am_evn--;
                am_evhz *= am_dice(0.9f, 1.12f);
            }
        }
        if (gk_idle > 0.4f) {                           /* crickets: trills of three */
            const float ph = (float)(am_t % (uint32_t)(0.55f * SY_SR)) / (0.55f * SY_SR);
            am_ev2ph += 4700.0f * inv;
            am_ev2ph -= (float)(int)am_ev2ph;
            if (ph < 0.18f && (int)(ph * 100.0f) % 6 < 3)
                x = mm_sin_turns(am_ev2ph) * 0.035f * (gk_idle - 0.4f);
            else
                x = 0.0f;
            l += x * 0.6f;
            r += x;
        }
        break;
    }
    case AM_URBAN: {    /* the city far off, a car going by, sometimes a siren, the street lamp's buzz */
        am_a += 0.003f * (n - am_a);                    /* the hum of traffic */
        am_b += 0.02f * (n - am_b);
        x = am_a * 9.0f + (am_b - am_a) * 0.4f;
        l += x;
        r += x;
        if (am_t >= am_next) {
            am_evt = 0.0f;
            am_ev = am_dice(3.0f, 5.0f) * SY_SR;        /* (how long it takes to pass) */
            am_evhz = rndf() < 0.5f ? 1.0f : -1.0f;     /* (which way) */
            am_next = am_t + (uint32_t)(am_dice(6.0f, 14.0f) * SY_SR);
        }
        if (am_evt < am_ev) {                           /* a car: up, closest, away; brighter when closest */
            const float f = am_evt / am_ev, e = mm_sin_turns(f * 0.5f), pan = 0.5f + 0.45f * am_evhz * (2.0f * f - 1.0f);
            am_evt += 1.0f;
            am_c += (0.02f + 0.18f * e * e) * (n - am_c);
            x = am_c * e * e * 1.4f;
            l += x * (1.0f - pan);
            r += x * pan;
        }
        if (am_t >= am_next2) {
            am_ev2t = 0.0f;
            am_next2 = am_t + (uint32_t)(am_dice(35.0f, 70.0f) * SY_SR);
        }
        if (am_ev2t < 7.0f * SY_SR) {                   /* a siren, far away: wailing, rising and falling in */
            const float f = am_ev2t / (7.0f * SY_SR);
            am_ev2t += 1.0f;
            am_ev2ph += (720.0f + 260.0f * mm_sin_turns(am_ev2t * inv * 0.3f)) * inv;
            am_ev2ph -= (float)(int)am_ev2ph;
            am_d += 0.08f * (mm_sin_turns(am_ev2ph) - am_d);
            x = am_d * mm_sin_turns(f * 0.5f) * 0.05f;
            l += x * 0.7f;
            r += x;
        }
        am_hum += 100.0f * inv;                         /* the lamp: 100 Hz and its odd ones, flickering */
        am_hum -= (float)(int)am_hum;
        if ((am_t & 4095u) == 0u)
            am_gust = rndf() < 0.04f ? 0.0f : 1.0f;
        x = (mm_sin_turns(am_hum) + 0.4f * mm_sin_turns(3.0f * am_hum) + 0.2f * mm_sin_turns(5.0f * am_hum)) * 0.012f * am_gust;
        l += x;
        r += x * 0.6f;
        break;
    }
    case AM_OFFICE: {   /* the air conditioning, a tube's hum, someone typing two desks away */
        am_a += 0.08f * (n - am_a);                     /* the air */
        am_b += 0.01f * (am_a - am_b);
        x = (am_a - am_b) * 0.9f;
        l += x;
        r += x * 0.9f + am_b * 0.3f;
        am_hum += 120.0f * inv;
        am_hum -= (float)(int)am_hum;
        if ((am_t & 2047u) == 0u)
            am_gust = rndf() < 0.03f ? 0.2f : 1.0f;     /* (the tube flickers) */
        x = (mm_sin_turns(am_hum) * 0.6f + mm_sin_turns(2.0f * am_hum) * 0.3f) * 0.014f * am_gust;
        l += x;
        r += x;
        if (am_t >= am_next) {                          /* someone typing: a burst of keys */
            am_evn = 4 + (int)(rnd() % 18u);
            am_next = am_t + (uint32_t)(am_dice(2.0f, 7.0f) * SY_SR);
            am_next2 = am_t;
        }
        if (am_evn > 0 && am_t >= am_next2) {
            am_ev = am_dice(0.4f, 1.0f) * (rndf() < 0.1f ? 1.6f : 1.0f);   /* (now and then the space bar) */
            am_next2 = am_t + (uint32_t)(am_dice(0.06f, 0.16f) * SY_SR);
            am_evn--;
        }
        am_c += 0.6f * (n - am_c);                      /* a key: a click, high, quickly gone */
        am_d += 0.25f * (am_c - am_d);
        x = (am_c - am_d) * am_ev * 0.5f;
        am_ev *= 0.992f;
        l += x * 0.4f;
        r += x;
        break;
    }
    default: {          /* AM_SEA: waves rolling in and drawing back; a gull far off */
        if (am_t >= am_next) {                          /* a new wave */
            am_evt = 0.0f;
            am_ev = am_dice(6.0f, 10.0f) * SY_SR;
            am_next = am_t + (uint32_t)am_ev;
        }
        {
            const float f = am_ev > 0.0f ? am_evt / am_ev : 1.0f;
            const float e = f < 0.35f ? f / 0.35f : mm_expf(-(f - 0.35f) * 4.0f);   /* (rising, breaking, drawing back) */
            am_evt += 1.0f;
            am_a += (0.01f + 0.25f * e * e) * (n - am_a);
            am_b += (0.01f + 0.25f * e * e) * (rnds() - am_b);
            l += am_a * (0.3f + 1.2f * e);
            r += am_b * (0.3f + 1.2f * e);
        }
        if (am_t >= am_next2) {
            am_evn = 1 + (int)(rnd() % 3u);
            am_ev2t = 0.0f;
            am_pan = am_dice(0.2f, 0.8f);
            am_next2 = am_t + (uint32_t)(am_dice(12.0f, 30.0f) * SY_SR);
        }
        if (am_evn > 0) {                               /* a gull: a falling cry */
            const float T = 0.35f * SY_SR, f = am_ev2t / T;
            am_ev2t += 1.0f;
            am_ev2ph += (1900.0f - 700.0f * f + 60.0f * mm_sin_turns(am_ev2t * inv * 28.0f)) * inv;
            am_ev2ph -= (float)(int)am_ev2ph;
            am_e += 0.3f * (mm_sin_turns(am_ev2ph) + 0.4f * mm_sin_turns(2.0f * am_ev2ph) - am_e);
            x = am_e * (f < 0.1f ? f * 10.0f : 1.0f - f) * 0.06f;
            l += x * (1.0f - am_pan);
            r += x * am_pan;
            if (am_ev2t >= T * 1.4f) {
                am_ev2t = 0.0f;
                am_evn--;
            }
        }
        break;
    }
    }
    {
        static const float EVEN[AM_N] = {1.0f, 2.1f, 0.6f, 1.4f, 1.0f};   /* (each as loud as the rain, measured) */
        g *= EVEN[kind];
    }
    *ol = l * g;
    *or_ = r * g;
}
SY_FAST static inline void gunk(float *l, float *r, float *peak)
{
    const float a = pf(P_GUNK);
    float g, nl, nr, x;
    if (a <= 0.0f)
        return;
    g = a * a * (0.25f + 0.75f * gk_idle) * 0.12f;
    if (par[P_AMBI] != AM_RAIN) {                       /* (another room) */
        room_other(par[P_AMBI], g, &nl, &nr);
        *l += nl;
        *r += nr;
        x = mm_fabsf(nl) + mm_fabsf(nr);
        *peak = x > *peak ? x : *peak;
        return;
    }
    nl = rnds();
    nr = rnds();
    gk_rl += 0.25f * (nl - gk_rl);                      /* rain: soft noise, its top and bottom cut */
    gk_rr += 0.25f * (nr - gk_rr);
    gk_hl += 0.02f * (gk_rl - gk_hl);
    gk_hr += 0.02f * (gk_rr - gk_hr);
    gk_rum += 0.0015f * (nl - gk_rum);                  /* the room: a low rumble */
    if ((rnd() & 4095u) < 3u)                           /* crackle */
        gk_crk = rnds() * 0.9f;
    gk_crk *= 0.85f;
    if ((rnd() & 8191u) < 2u) {                         /* a drop on the glass: a short high ping */
        gk_drop = 0.5f + 0.5f * rndf();
        gk_dhz = (2200.0f + 2600.0f * rndf()) / SY_SR;
    }
    gk_dph += gk_dhz;
    gk_dph -= (float)(int)gk_dph;
    gk_drop *= 0.9985f;
    x = gk_crk + gk_drop * 0.18f * mm_sin_turns(gk_dph) + gk_rum * 4.0f;
    nl = ((gk_rl - gk_hl) * 0.55f + x) * g;
    nr = ((gk_rr - gk_hr) * 0.55f + x) * g;
    *l += nl;
    *r += nr;
    x = mm_fabsf(nl) + mm_fabsf(nr);
    *peak = x > *peak ? x : *peak;
}

/* ---------------------------------------------------------------- LFO --- */
typedef struct {
    float ph, val, rnd, rnd_to, from;
    uint32_t dice;                                      /* its own random numbers (0: the shared ones) */
} lfo_t;
static lfo_t lfo1, lfo2 = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0x2545F491u};   /* (the second keeps out of the first's dice) */
/* a heartbeat's pulse: up fast, down slower, centred on c */
static inline __attribute__((always_inline)) float lfo_beat(float ph, float c)
{
    const float d = ph - c;
    return d < -0.04f || d > 0.12f ? 0.0f : d < 0.0f ? 1.0f + d * 25.0f : 1.0f - d * (1.0f / 0.12f);
}
static inline __attribute__((always_inline)) float lfo_shape_in(int shape, float ph, float from, float to)
{
    switch (shape) {
    case LFO_TRI: return tri(ph + 0.25f);
    case LFO_SQUARE: return ph < 0.5f ? 1.0f : -1.0f;
    case LFO_SAW: return 1.0f - 2.0f * ph;
    case LFO_RANDOM: return to;
    case LFO_RISE: return 2.0f * ph - 1.0f;
    case LFO_DRIFT: return from + (to - from) * (0.5f - 0.5f * mm_sin_turns(ph * 0.5f + 0.25f));
    case LFO_STEPS: return -1.0f + (2.0f / 3.0f) * mm_floorf(ph * 4.0f);
    case LFO_THROB: {
        const float a = lfo_beat(ph, 0.06f), b = 0.75f * lfo_beat(ph, 0.3f);
        return 2.0f * (a > b ? a : b) - 1.0f;
    }
    default: return mm_sin_turns(ph);
    }
}
float sy_lfo_shape(int shape, float ph, float from, float to) { return lfo_shape_in(shape, ph, from, to); }   /* (the panel's: in XIP) */
static float mac_rate;                                 /* NERVES: both LFOs faster or slower, octaves */
static float mac_fry, mac_fryk = 1.0f, mac_fb;          /* BITE: fry added and x; ROOM: more feedback */
static float bite_soft, nerve_still;                     /* BITE down: the shadow's harsh meetings tamed; NERVES down: no drift */
SY_FAST static float lfo_tick(lfo_t *l, int rate, int shape, uint32_t n)
{
    const float hz = 0.05f * mm_exp2f(pf(rate) * 9.0f + mac_rate);
    float v;
    l->ph += hz * (float)n / SY_SR;
    if (l->ph >= 1.0f) {
        l->ph -= mm_floorf(l->ph);
        l->from = l->rnd_to;
        if (l->dice) {
            l->dice = l->dice * 1664525u + 1013904223u;
            l->rnd_to = (float)(int32_t)l->dice * (1.0f / 2147483648.0f);
        } else
            l->rnd_to = rnds();
    }
    if (par[shape] == LFO_RANDOM) {                     /* (a twitch: there in a few steps) */
        l->rnd += 0.3f * (l->rnd_to - l->rnd);
        v = l->rnd;
    } else
        v = lfo_shape_in(par[shape], l->ph, l->from, l->rnd_to);
    l->val += 0.5f * (v - l->val);                     /* a square's edges, not quite a click */
    return l->val;
}

/* ------------------------------------------------------------ render: voices --- */
#define SUB 16                                         /* control rate: every 16 frames */
static float vbl[SUB], vbr[SUB];

/* what the two LFOs do, summed by destination */
typedef struct {
    float pos, cut, pitch, vol, shadow;
    float table, detune, verb, echo, copies, dust;   /* (tables: +-4 at full depth; the rest: added to 0..1) */
    int scanning;                                    /* an LFO is on the tables: a second read, crossfading */
    float swirl, burn, mumble;                       /* (the newer effects' amounts: added to 0..1) */
    float btune;                                     /* the shadow's pitch, semitones */
    float reso, envk, drv, drvk, attk, swk, swadd;   /* the macros': more resonance, the filter's envelope x, a push
                                                        added and x, the attack's speed x, the Sigh's sweep x and + */
} mods_t;
#define MODS_NONE {0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 1.0f, 1.0f, 1.0f, 0.0f}
SY_FAST static void lfo_into(mods_t *m, float lfo, float depth, int dest_p)
{
    switch (par[dest_p]) {
    case LD_POS: m->pos += lfo * depth * 0.5f; break;
    case LD_CUTOFF: m->cut += lfo * depth * 4.0f; break;
    case LD_PITCH: m->pitch += lfo * depth * 100.0f; break;
    case LD_VOLUME: m->vol *= 1.0f - depth * 0.5f * (1.0f + lfo); break;
    case LD_SHADOW: m->shadow += lfo * depth * 0.5f; break;
    case LD_TABLE:
        m->table += lfo * depth * 4.0f;
        m->scanning |= depth > 0.0f;
        break;
    case LD_DETUNE: m->detune += lfo * depth * 0.5f; break;
    case LD_WALLS: m->verb += lfo * depth; break;
    case LD_TEARS: m->echo += lfo * depth; break;
    case LD_COPIES: m->copies += lfo * depth; break;
    case LD_SWIRL: m->swirl += lfo * depth; break;
    case LD_BURN: m->burn += lfo * depth; break;
    case LD_MUMBLE: m->mumble += lfo * depth; break;
    case LD_BPITCH: m->btune += lfo * depth * 12.0f; break;
    default: m->dust += lfo * depth; break;
    }
}

/* a table read at a position (0..1) and a pitch: the two frames around it, the mip for the pitch */
typedef struct {
    const int16_t *a, *b;
    float fr;
    uint32_t len;
} wtsel_t;
SY_FAST static inline wtsel_t wt_pick(int table, float pos, float hz_top)
{
    wtsel_t w;
    float p = mm_clampf(pos, 0.0f, 1.0f) * (float)(SY_NFRAME - 1);
    int f = (int)p;
    uint32_t m;
    if (f >= SY_NFRAME - 1)
        f = SY_NFRAME - 2;
    for (m = 0; m < NMIP - 1u && (float)MIP_H[m] * hz_top > 21000.0f; m++)
        ;
    w.a = wt[table][f] + MIP_OFF[m];
    w.b = wt[table][f + 1] + MIP_OFF[m];
    w.fr = p - (float)f;
    w.len = MIP_LEN[m];
    return w;
}

/* the amp envelope, a sample at a time */
/* FT_VOWEL: a mouth's two formants, sliding A -> E -> I -> O -> U as x goes 0 .. 1 (on octaves between) */
static inline __attribute__((always_inline)) void vowel_at(float x, float *f1, float *f2)
{
    static const float F1[5] = {760.0f, 500.0f, 290.0f, 520.0f, 320.0f}, F2[5] = {1250.0f, 1900.0f, 2300.0f, 900.0f, 800.0f};
    const float at = mm_clampf(x, 0.0f, 1.0f) * 4.0f;
    const int i = at >= 4.0f ? 3 : (int)at;
    const float f = at - (float)i;
    *f1 = F1[i] * mm_exp2f(f * mm_log2f(F1[i + 1] / F1[i]));
    *f2 = F2[i] * mm_exp2f(f * mm_log2f(F2[i + 1] / F2[i]));
}
void sy_vowel(float x, float *f1, float *f2) { vowel_at(x, f1, f2); }   /* (the panel's: in XIP) */
SY_FAST static inline float amp_step(voice_t *v, float att, float dec, float sus, float rel)
{
    float e = v->env;
    switch (v->stage) {
    case ST_ATT:
        e += att;
        if (e >= 1.0f) {
            e = 1.0f;
            v->stage = ST_DEC;
        }
        break;
    case ST_DEC:
        e += (sus - e) * dec;
        if (e - sus < 0.001f)
            v->stage = ST_SUS;
        break;
    case ST_SUS:
        e += (sus - e) * 0.001f;
        break;
    case ST_REL:
        e -= e * (rel > v->shed ? rel : v->shed);
        break;
    }
    v->env = e;
    return e;
}

static float tpos_was;                               /* last block's table (the scan glides between blocks) */
static float fx_cost(void);
static float sw_amt, bn_amt, bn_crush, bn_rate, mb_amt;
static float eyes_tilt, et_z[2];                        /* EYES on the other filter kinds: brighter (+) or darker (-) */   /* SWIRL, BURN, MUMBLE: how much of each now (see fxn_chunk) */
SY_FAST static void render_voices(float *ol, float *or_, uint32_t n, const mods_t *mods)
{
    mods_t md = *mods;
    const float att = md.attk / (knob_s(P_ATTACK) * SY_SR), dec = coef_s(knob_s(P_DECAY) * 0.3f);
    const float rel = coef_s(knob_s(P_RELEASE) * 0.3f), sus = pf(P_SUSTAIN);
    const float mdec = coef_s(knob_s(P_MODDEC) * 0.3f);
    const float matt = par[P_MATTACK] ? 1.0f / (knob_s(P_MATTACK) * SY_SR) : att;   /* (0: with the mouth) */
    const float dtn = mm_clampf(pf(P_DETUNE) + md.detune, 0.0f, 1.0f);
    const float det = dtn * dtn * 40.0f + 2.0f;         /* cents apart, each way */
    const float spread = 0.15f + 0.35f * dtn, sub = pf(P_SUB) * 0.8f;
    const float k = 2.0f - 1.94f * mm_clampf(pf(P_RESO) + md.reso, 0.0f, 1.0f);   /* the SVF's damping: 1/Q */
    const float glide = par[P_GLIDE] ? 1.0f - mm_expf(-(float)SUB / (0.002f * mm_exp2f(pf(P_GLIDE) * 9.0f) * SY_SR)) : 1.0f;
    const int tblb = par[P_BTABLE], meet = par[P_BMEET], ftype = par[P_FTYPE];
    const float tpos_now = mm_clampf((float)par[P_TABLE] + md.table, 0.0f, (float)(SY_NTABLE - 1)), tpos0 = tpos_was;
    const float b_ratio = mm_exp2f(((float)par[P_BTUNE] + md.btune) * (1.0f / 12.0f)), sweep = mm_clampf(pf(P_MWAVE) * md.swk + md.swadd, -1.0f, 1.0f);
    const float drive = mm_clampf(pf(P_DRIVE) * md.drvk + md.drv, 0.0f, 1.0f), drv_g = 1.0f + 7.0f * drive * drive, drv_back = 1.0f / (1.0f + 1.6f * drive);
    const float band_g = k > 0.35f ? k : 0.35f;         /* (a band-pass's peak at unity, but never silent) */
    float lvl, base_pos, amp_max = 0.0f, menv_max = 0.0f, wave_env = 0.0f, wave_pos = 0.0f;
    int i;
    uint8_t nv = 0, ng = 0, stage = ST_OFF;
    md.vol *= mm_exp2f((float)par[P_LEVEL] * 0.04f);   /* the preset's own level */
    lvl = mm_clampf(pf(P_BLEVEL) + md.shadow, 0.0f, 1.0f) * (meet != MEET_MIX ? 1.0f - 0.8f * bite_soft : 1.0f);
    const int scan = md.scanning || tpos0 != tpos_now || tpos_now != (float)(int)tpos_now;
    const int shadow_on = lvl > 0.0f, plain = !shadow_on && ftype == FT_LOW && drive <= 0.0f && !scan;
    base_pos = pf(P_POS) + md.pos + mod_amt;
    {   /* what a voice of this sound costs on the FM-1 (measured: % of a block): a heavy one, fewer voices */
        const float cost = 6.6f + (shadow_on ? 2.2f : 0.0f) + (drive > 0.0f ? 1.5f : 0.0f) + (ftype != FT_LOW ? 2.0f : 0.0f) + (ftype == FT_VOWEL ? 1.0f : 0.0f) +
                           (scan ? 2.2f : 0.0f);
        vcap_sound = (int)((52.0f - fx_cost()) / cost);   /* (room left for the drums, the bass, the effects) */
        voice_cost = cost;
        vcap_sound = vcap_sound < 3 ? 3 : vcap_sound > SY_NVOICE ? SY_NVOICE : vcap_sound;
        if (voices_kept() > vcap_sound)
            voice_shed();
    }
    for (i = 0; i < SY_NVOICE; i++) {
        voice_t *v = &vc[i];
        uint32_t j0;
        if (v->stage == ST_OFF)
            continue;
        nv++;
        ng += v->gate;
        for (j0 = 0; j0 < n; j0 += SUB) {
            float c, hz, inc[2], incs, incb, cut, g, a1, a2, a3, pos, comb_d = 0.0f, comb_fb = 0.0f;
            float vk = 0.5f, va1[2] = {0.0f, 0.0f}, va2[2] = {0.0f, 0.0f}, va3[2] = {0.0f, 0.0f};   /* (FT_VOWEL) */
            uint32_t j;
            wtsel_t wa, wb, wc;
            const int16_t *wb_t;
            /* which table: between last block's and this one's (an LFO scanning them glides, no step) */
            const float tp = tpos0 + (tpos_now - tpos0) * (float)(j0 + SUB) / (float)n;
            int t0 = (int)tp;
            float tf = tp - (float)t0;
            if (t0 >= SY_NTABLE - 1) {
                t0 = SY_NTABLE - 1;
                tf = 0.0f;
            }
            /* pitch: the glide, a slow drift (an old synth's), the bend, the LFOs */
            v->cents += (v->cents_to - v->cents) * glide;
            if ((rnd() & 255u) == 0u)
                v->drift_to = rnds() * 4.0f;
            v->drift += 0.002f * (v->drift_to * (1.0f - nerve_still) - v->drift);
            c = v->cents + v->drift + bend_c + md.pitch + (float)par[P_TUNE];
            hz = 8.1757989f * mm_exp2f(c * (1.0f / 1200.0f));
            /* where in the table: the knob, the LFOs, the wheel, and this note's sweep (SIGH) */
            pos = mm_clampf(base_pos + v->menv * sweep, 0.0f, 1.0f);
            wa = wt_pick(t0, pos, hz * mm_exp2f(det / 1200.0f));
            wc = tf > 0.002f ? wt_pick(t0 + 1, pos, hz * mm_exp2f(det / 1200.0f)) : wa;   /* (the next table, faded in) */
            if (shadow_on)
                wb = wt_pick(tblb, pos, hz * b_ratio);
            else
                wb = wa;
            wb_t = wb.fr < 0.5f ? wb.a : wb.b;
            inc[0] = hz * mm_exp2f(-det / 1200.0f) / SY_SR;
            inc[1] = hz * mm_exp2f(det / 1200.0f) / SY_SR;
            incs = hz * 0.5f / SY_SR;
            incb = hz * b_ratio / SY_SR;
            /* the cutoff: the knob, the mod envelope, the LFOs, a little of the key */
            cut = 30.0f * mm_exp2f(pf(P_CUTOFF) * 9.3f + pf(P_ENVAMT) * md.envk * 6.0f * v->menv + md.cut +
                                   0.5f * (v->cents - 6000.0f) / 1200.0f);
            cut = mm_clampf(cut, 20.0f, 18000.0f);
            g = mm_tanf(MM_PI * cut / SY_SR);
            a1 = 1.0f / (1.0f + g * (g + k));
            a2 = g * a1;
            a3 = g * a2;
            if (ftype == FT_COMB) {                     /* the comb rings at the cutoff; Reso is how long */
                comb_d = mm_clampf(SY_SR / cut, 2.0f, (float)(COMB_N - 2u));
                comb_fb = 0.35f + 0.6f * pf(P_RESO);
            } else if (ftype == FT_VOWEL) {             /* the cutoff (with its envelope and LFOs) is the vowel; Reso sharpens it */
                float f1, f2, gg;
                vowel_at(mm_log2f(cut / 30.0f) / 9.3f, &f1, &f2);
                vk = 0.5f - 0.38f * pf(P_RESO);
                gg = mm_tanf(MM_PI * f1 / SY_SR);
                va1[0] = 1.0f / (1.0f + gg * (gg + vk));
                va2[0] = gg * va1[0];
                va3[0] = gg * va2[0];
                gg = mm_tanf(MM_PI * f2 / SY_SR);
                va1[1] = 1.0f / (1.0f + gg * (gg + vk));
                va2[1] = gg * va1[1];
                va3[1] = gg * va2[1];
            }
            if (plain) {                                /* the usual sound: one table, low-pass, no drive */
                for (j = 0; j < SUB; j++) {
                    float e = amp_step(v, att, dec, sus, rel), o0, o1, s, y[2];
                    int q;
                    o0 = wt_read(wa.a, wa.b, wa.fr, wa.len, v->ph[0]);
                    o1 = wt_read(wa.a, wa.b, wa.fr, wa.len, v->ph[1]);
                    v->ph[0] += inc[0];
                    v->ph[1] += inc[1];
                    v->ph[0] -= (float)(int)v->ph[0];
                    v->ph[1] -= (float)(int)v->ph[1];
                    v->phsub += incs;
                    v->phsub -= (float)(int)v->phsub;
                    s = mm_sin_turns(v->phsub) * sub;
                    {
                        const float in[2] = {o0 + s, o1 + s};
                        for (q = 0; q < 2; q++) {
                            float v3 = in[q] - v->s2[q], v1 = a1 * v->s1[q] + a2 * v3, v2 = v->s2[q] + a2 * v->s1[q] + a3 * v3;
                            v->s1[q] = 2.0f * v1 - v->s1[q];
                            v->s2[q] = 2.0f * v2 - v->s2[q];
                            y[q] = v2;
                        }
                    }
                    e = e * e * v->vel * md.vol * 0.32f;
                    vbl[j] = (y[0] * (0.5f + spread) + y[1] * (0.5f - spread)) * e;
                    vbr[j] = (y[1] * (0.5f + spread) + y[0] * (0.5f - spread)) * e;
                }
            } else
            for (j = 0; j < SUB; j++) {
                float e = amp_step(v, att, dec, sus, rel), o0, o1, ob, s, y[2], in[2];
                int q;
                /* the shadow first: FM and sync need it before A */
                ob = 0.0f;
                if (shadow_on) {
                    ob = wt_read1(wb_t, wb.len, v->phb);
                    v->phb += incb;
                    v->phb -= (float)(int)v->phb;
                }
                {
                    float p0 = v->ph[0], p1 = v->ph[1];
                    if (shadow_on && meet == MEET_FM) { /* B bends A's phase */
                        const float pm = ob * lvl * 0.8f;
                        p0 += pm;
                        p1 += pm;
                        p0 -= mm_floorf(p0);
                        p1 -= mm_floorf(p1);
                    }
                    o0 = wt_read(wa.a, wa.b, wa.fr, wa.len, p0);
                    o1 = wt_read(wa.a, wa.b, wa.fr, wa.len, p1);
                    if (tf > 0.002f) {                  /* between two tables: both, crossfaded */
                        o0 += (wt_read(wc.a, wc.b, wc.fr, wc.len, p0) - o0) * tf;
                        o1 += (wt_read(wc.a, wc.b, wc.fr, wc.len, p1) - o1) * tf;
                    }
                }
                v->ph[0] += inc[0];
                v->ph[1] += inc[1];
                if (v->ph[0] >= 1.0f && meet == MEET_SYNC)
                    v->phb = 0.0f;                      /* (sync: A starts B again each cycle) */
                v->ph[0] -= (float)(int)v->ph[0];
                v->ph[1] -= (float)(int)v->ph[1];
                if (shadow_on)
                    switch (meet) {
                case MEET_RING:
                    o0 = o0 * (1.0f - lvl) + o0 * ob * lvl * 1.5f;
                    o1 = o1 * (1.0f - lvl) + o1 * ob * lvl * 1.5f;
                    break;
                case MEET_SYNC:
                    o0 = o0 * (1.0f - lvl) + ob * lvl;
                    o1 = o1 * (1.0f - lvl) + ob * lvl;
                    break;
                case MEET_MIX:
                    o0 += ob * lvl * 0.8f;
                    o1 += ob * lvl * 0.8f;
                    break;
                default: break;                         /* (FM: B is heard in A) */
                }
                v->phsub += incs;
                v->phsub -= (float)(int)v->phsub;
                s = mm_sin_turns(v->phsub) * sub;
                in[0] = o0 + s;
                in[1] = o1 + s;
                if (drive > 0.0f) {                     /* the push into the filter, level matched */
                    in[0] = soft_clip(in[0] * drv_g) * drv_back * 1.6f;
                    in[1] = soft_clip(in[1] * drv_g) * drv_back * 1.6f;
                }
                if (ftype == FT_COMB) {                 /* both sides through one comb (stereo stays) */
                    const float at = (float)v->comb_w - comb_d;
                    const float pos_r = at < 0.0f ? at + (float)COMB_N : at;
                    const uint32_t r0 = (uint32_t)pos_r & (COMB_N - 1u), r1 = (r0 + 1u) & (COMB_N - 1u);   /* (-tiny + 512 rounds to 512) */
                    const float fr = pos_r - (float)r0, back = comb_line[i][r0] + (comb_line[i][r1] - comb_line[i][r0]) * fr;
                    v->comb_dull += 0.6f * (back - v->comb_dull);
                    comb_line[i][v->comb_w] = mm_flush(0.5f * (in[0] + in[1]) + comb_fb * v->comb_dull);
                    v->comb_w = (uint16_t)((v->comb_w + 1u) & (COMB_N - 1u));
                    y[0] = (in[0] + v->comb_dull) * 0.6f;
                    y[1] = (in[1] + v->comb_dull) * 0.6f;
                } else if (ftype == FT_VOWEL) {         /* two band-passes on both sides at once, the formants (the voice's two filters) */
                    const float m = 0.5f * (in[0] + in[1]);
                    float b[2];
                    for (q = 0; q < 2; q++) {
                        float v3 = m - v->s2[q], v1 = va1[q] * v->s1[q] + va2[q] * v3, v2 = v->s2[q] + va2[q] * v->s1[q] + va3[q] * v3;
                        v->s1[q] = 2.0f * v1 - v->s1[q];
                        v->s2[q] = 2.0f * v2 - v->s2[q];
                        b[q] = v1 * vk;
                    }
                    y[0] = y[1] = (b[0] + 0.6f * b[1]) * 1.9f;
                } else if (ftype == FT_LOW)
                    for (q = 0; q < 2; q++) {           /* Simper's SVF, low-pass (the usual: its own loop) */
                        float v3 = in[q] - v->s2[q], v1 = a1 * v->s1[q] + a2 * v3, v2 = v->s2[q] + a2 * v->s1[q] + a3 * v3;
                        v->s1[q] = 2.0f * v1 - v->s1[q];
                        v->s2[q] = 2.0f * v2 - v->s2[q];
                        y[q] = v2;
                    }
                else
                    for (q = 0; q < 2; q++) {           /* Simper's SVF: its low, band and high at once */
                        float v3 = in[q] - v->s2[q], v1 = a1 * v->s1[q] + a2 * v3, v2 = v->s2[q] + a2 * v->s1[q] + a3 * v3;
                        v->s1[q] = 2.0f * v1 - v->s1[q];
                        v->s2[q] = 2.0f * v2 - v->s2[q];
                        switch (ftype) {
                        case FT_BAND: y[q] = v1 * band_g; break;
                        case FT_HIGH: y[q] = in[q] - k * v1 - v2; break;
                        case FT_NOTCH: y[q] = in[q] - k * v1; break;
                        default: y[q] = v2; break;
                        }
                    }
                e = e * e * v->vel * md.vol * 0.32f;    /* (squared: the envelope's end is soft) */
                vbl[j] = (y[0] * (0.5f + spread) + y[1] * (0.5f - spread)) * e;
                vbr[j] = (y[1] * (0.5f + spread) + y[0] * (0.5f - spread)) * e;
            }
            for (j = 0; j < SUB; j++) {
                ol[j0 + j] += vbl[j];
                or_[j0 + j] += vbr[j];
            }
            /* the mod envelope: up with Mod attack (0: with the amp's), down with Mod decay */
            if (v->mrise) {
                v->menv += (1.0f - v->menv) * mm_clampf(matt * (float)SUB, 0.0f, 1.0f);
                if (v->menv > 0.995f || (par[P_MATTACK] == 0 && v->stage != ST_ATT))
                    v->mrise = 0;
            } else
                v->menv -= v->menv * mm_clampf(mdec * (float)SUB, 0.0f, 1.0f);
            v->s1[0] = mm_flush(v->s1[0]);
            v->s1[1] = mm_flush(v->s1[1]);
            v->s2[0] = mm_flush(v->s2[0]);
            v->s2[1] = mm_flush(v->s2[1]);
            if (v->env >= amp_max) {
                wave_env = v->menv * sweep;
                wave_pos = pos;
            }
        }
        if (v->stage == ST_REL && v->env < 0.0005f) {
            v->stage = ST_OFF;
            v->env = 0.0f;
            v->shed = 0.0f;
        }
        if (v->env >= amp_max) {
            amp_max = v->env;
            stage = v->stage;
        }
        if (v->menv > menv_max)
            menv_max = v->menv;
    }
    sy_tel.amp_env = amp_max;
    sy_tel.amp_stage = stage;
    sy_tel.mod_env = menv_max;
    sy_tel.voices = nv;
    sy_tel.gates = ng;
    sy_tel.shadow = lvl;
    sy_tel.wave_env = wave_env;
    sy_tel.wave_pos = nv ? wave_pos : mm_clampf(base_pos, 0.0f, 1.0f);
    sy_tel.wave_tbl = tpos_now;
    tpos_was = tpos_now;
}

/* ---------------------------------------------------------------- fry --- */
/* Drive into a tanh; past 55 the bits and the sample rate go too: deep-fried */
/* Level-matched: the drive's gain is taken back out as much as a typical level (0.3) would gain, so
 * more Fry is more grit, not more loud. It glides (a preset change doesn't slam it in). */
static float fry_hold_l, fry_hold_r, fry_cnt, fry_now, fry_g = 1.0f, fry_comp = 1.0f, fry_dc;
static float fry_ein, fry_eout, fry_mg = 1.0f;          /* (what went in and came out, this chunk; the gain that evens them) */
SY_FAST static void fry_chunk(void)                            /* every 16 frames */
{
    fry_now += (mm_clampf(pf(P_FRY) * mac_fryk + mac_fry, 0.0f, 1.0f) - fry_now) * 0.012f;
    if (fry_now < 1e-4f && par[P_FRY] == 0)
        fry_now = 0.0f;
    fry_g = 1.0f + fry_now * fry_now * 24.0f;
    fry_comp = 0.3f / mm_tanhf(0.3f * fry_g) / (1.0f + 1.86f * fry_now * fry_now);   /* (squashed is louder: fitted) */
    fry_dc = mm_tanhf(0.08f * fry_now);                  /* (its lopsidedness left silence standing off zero, -33 dB of
                                                            nothing: taken back out) */
    /* and then, as heard: out as loud as in (the fit above is for a typical level; a quiet sound or a loud one
     * came out up to 10 dB off). Slow (~40 ms) and only over sound, so it doesn't pump or lift the silence. */
    if (fry_now > 0.0f && fry_ein > 1e-7f && fry_eout > 1e-9f)
        fry_mg += (mm_clampf(mm_sqrtf(fry_ein / fry_eout), 0.25f, 4.0f) - fry_mg) * 0.01f;
    fry_ein = fry_eout = 0.0f;
}
SY_FAST static inline void fry(float *l, float *r)
{
    const float a = fry_now, g = fry_g, comp = fry_comp;
    float yl, yr;
    if (a <= 0.0f)
        return;
    yl = mm_tanhf(*l * g + 0.08f * a);                  /* (-1..1: the crush works on the full swing) */
    yr = mm_tanhf(*r * g + 0.08f * a);
    if (a > 0.55f) {
        const float t = (a - 0.55f) / 0.45f, lv = 6.0f + 400.0f * (1.0f - t) * (1.0f - t), hold = 1.0f + 7.0f * t;
        if ((fry_cnt += 1.0f) >= hold) {
            fry_cnt -= hold;
            fry_hold_l = mm_floorf(yl * lv + 0.5f) / lv;
            fry_hold_r = mm_floorf(yr * lv + 0.5f) / lv;
        }
        yl = fry_hold_l;
        yr = fry_hold_r;
    }
    fry_ein += *l * *l + *r * *r;
    yl = (yl - fry_dc) * comp;
    yr = (yr - fry_dc) * comp;
    fry_eout += yl * yl + yr * yr;
    *l = yl * fry_mg;
    *r = yr * fry_mg;
}

/* ------------------------------------------------------------- chorus --- */
/* three taps a side wandering around 10-20 ms: more of the same blob, slightly late */
#define CH_N 1024u
static float ch_buf[CH_N] SY_POOL;
static uint32_t ch_w;
static float ch_ph;
SY_FAST static inline float line_read(const float *b, uint32_t mask, uint32_t w, float back)
{
    uint32_t ib = (uint32_t)back, i0 = (w - ib) & mask, i1 = (i0 - 1u) & mask;
    float f = back - (float)ib;
    return b[i0] + (b[i1] - b[i0]) * f;
}
SY_FAST static inline float line_read4(const float *b, uint32_t mask, uint32_t w, float back)   /* cubic: for the tape */
{
    const uint32_t ib = (uint32_t)back, i1 = (w - ib) & mask, i0 = (i1 + 1u) & mask, i2 = (i1 - 1u) & mask, i3 = (i1 - 2u) & mask;
    const float f = back - (float)ib, x0 = b[i0], x1 = b[i1], x2 = b[i2], x3 = b[i3];
    const float c1 = 0.5f * (x2 - x0), c2 = x0 - 2.5f * x1 + 2.0f * x2 - 0.5f * x3, c3 = 0.5f * (x3 - x0) + 1.5f * (x1 - x2);
    return ((c3 * f + c2) * f + c1) * f + x1;
}
SY_FAST static inline void chorus(float *l, float *r, float amt, const float *d, float narrow)
{
    float m = (*l + *r) * 0.5f, tl, tr, t;
    ch_buf[ch_w] = m;
    ch_w = (ch_w + 1u) & (CH_N - 1u);
    if (amt <= 0.0f)
        return;
    tl = line_read(ch_buf, CH_N - 1u, ch_w, d[0]) + line_read(ch_buf, CH_N - 1u, ch_w, d[2]) * 0.7f;
    tr = line_read(ch_buf, CH_N - 1u, ch_w, d[1]) + line_read(ch_buf, CH_N - 1u, ch_w, d[3]) * 0.7f;
    t = tl;                                             /* (Width: the copies drawn together, toward the middle) */
    tl += (tr - tl) * narrow;
    tr += (t - tr) * narrow;
    *l = *l * (1.0f - 0.3f * amt) + tl * amt * 0.6f;
    *r = *r * (1.0f - 0.3f * amt) + tr * amt * 0.6f;
}

/* -------------------------------------------------------------- delay --- */
/* The tears: two lines that hand each echo across, left to right to left, at half rate in int16.
 * Time is in the band's tempo (sixteenths .. dotted quarters; too long for the line: half of it). Every
 * crossing the tear gets darker and thinner (a low-pass and a high-pass in the loop) and a little more
 * worn, like tape: it saturates, more with more Feedback, and the time wanders slowly and flutters
 * (Tape: much more). Dark past halfway smears each echo too (two all-passes a side): a cloud, not a copy. */
#define TEAR_N 16384u                                 /* per side: 743 ms at 22.05 kHz */
static int16_t tear_l[TEAR_N] SY_POOL, tear_r[TEAR_N] SY_POOL;
static uint32_t tear_w;
static float tear_t = 8000.0f, tear_wob, tear_peak;   /* time in half-rate samples; Tape's wobble; level */
static float tear_dark_l, tear_dark_r, tear_thin_l, tear_thin_r;
static float tear_out_l, tear_out_r, tear_was_l, tear_was_r;
static float tear_last_in, tear_want = 8000.0f;       /* (Time in the tempo, worked out once a chunk) */
static float tear_ew_ph, tear_ef_ph;                  /* the echoes' slow wander, their flutter */
static int tear_odd;
/* the smear: two all-passes on each side, int16 (lengths at half rate, apart from each other) */
#define SMEAR_A 179u
#define SMEAR_B 431u
#define SMEAR_C 211u
#define SMEAR_D 389u
static int16_t sm_a[SMEAR_A] SY_POOL, sm_b[SMEAR_B] SY_POOL, sm_c[SMEAR_C] SY_POOL, sm_d[SMEAR_D] SY_POOL;   /* (pool: RAM is the engine's code now) */
static uint32_t sm_ia, sm_ib, sm_ic, sm_id;
SY_FAST static inline float smear_ap(int16_t *buf, uint32_t n, uint32_t *i, float x)
{
    const float old = (float)buf[*i] * (1.0f / 8192.0f), v = x - 0.6f * old;
    const float c = v < -3.99f ? -3.99f : v > 3.99f ? 3.99f : v;
    buf[*i] = (int16_t)(c * 8192.0f);
    *i = *i + 1u < n ? *i + 1u : 0u;
    return old + 0.6f * v;
}
/* the echo's length in the tempo: Time's seven places (sixteenths .. dotted quarters), in half-rate samples */
static const float ECHO_BEATS[SY_ECHO_N] = {0.25f, 1.0f / 3.0f, 0.5f, 2.0f / 3.0f, 0.75f, 1.0f, 1.5f};
static inline __attribute__((always_inline)) int echo_div(int time) { const int i = time * SY_ECHO_N / 101; return i < 0 ? 0 : i >= SY_ECHO_N ? SY_ECHO_N - 1 : i; }
int sy_echo_div(int time) { return echo_div(time); }   /* (the panel's: in XIP) */
SY_FAST static float echo_len(void)
{
    const float b = bpm();
    float t = ECHO_BEATS[echo_div(par[P_TIME])] * 60.0f * 22050.0f / (b > 20.0f ? b : 20.0f);
    while (t > (float)(TEAR_N - 600u))                  /* (longer than the line holds: half, the same feel) */
        t *= 0.5f;
    return t;
}
/* a worn crossing: saturated, a little lopsided (tape), harder with more Feedback */
SY_FAST static inline float tear_wear(float x, float g, float ig) { return mm_tanhf(g * (x + 0.12f * x * x)) * ig; }   /* (ig: 1 / g) */
#define TEAR_IN 0.35f                                 /* into the int16 line, with headroom */
SY_FAST static inline int16_t tear_pack(float x)
{
    x = mm_tanhf(x * TEAR_IN) * 32767.0f;
    return (int16_t)(x < 0.0f ? x - 0.5f : x + 0.5f);
}
SY_FAST static inline float tear_at(const int16_t *line, float back)
{
    const uint32_t whole = (uint32_t)back, i = (tear_w - whole) & (TEAR_N - 1u), j = (i - 1u) & (TEAR_N - 1u);
    const float frac = back - (float)whole, a = (float)line[i];
    return (a + ((float)line[j] - a) * frac) * (1.0f / (32767.0f * TEAR_IN));
}
/* one tear's fall: darker (a low-pass) and thinner (what a one-pole low-pass leaves of the lows, removed) */
SY_FAST static inline float tear_fall(float x, float *dark, float *thin, float k)
{
    *dark += k * (x - *dark);
    *thin += 0.012f * (*dark - *thin);
    return *dark - *thin;
}
SY_FAST static inline void delay(float in, float *l, float *r)
{
    if (!tear_odd) {                                    /* the line moves every other sample */
        const float fb = mm_clampf(pf(P_FEEDBACK) + mac_fb, 0.0f, 0.97f), hop = 0.95f * fb,   /* what each crossing keeps */
                    dark = pf(P_DDARK), dk = 0.85f - 0.8f * dark,   /* (Dark: how much each crossing loses of its top) */
                    smear = dark > 0.5f ? (dark - 0.5f) * 2.0f : 0.0f, g = 1.1f + 2.2f * fb, ig = 1.0f / g;
        float back, from_l, from_r, al, ar;
        tear_t += 0.0008f * (tear_want - tear_t);      /* (a new Time glides there: the pitch bends) */
        back = tear_t * (1.0f + tear_wob);
        from_l = tear_at(tear_l, back);                /* the echo arriving on the left... */
        from_r = tear_at(tear_r, back);                /* ...and the one on the right */
        {                                              /* (the smear, always running: it comes in without a click) */
            const float sl = smear_ap(sm_b, SMEAR_B, &sm_ib, smear_ap(sm_a, SMEAR_A, &sm_ia, from_l));
            const float sr = smear_ap(sm_d, SMEAR_D, &sm_id, smear_ap(sm_c, SMEAR_C, &sm_ic, from_r));
            from_l += smear * (sl - from_l);
            from_r += smear * (sr - from_r);
        }
        al = tear_wear(tear_fall(from_r, &tear_dark_r, &tear_thin_r, dk), g, ig);
        ar = tear_wear(tear_fall(from_l, &tear_dark_l, &tear_thin_l, dk), g, ig);
        tear_l[tear_w] = tear_pack(0.5f * (in + tear_last_in) + hop * al);
        tear_r[tear_w] = tear_pack(hop * ar);
        tear_w = (tear_w + 1u) & (TEAR_N - 1u);
        tear_was_l = tear_out_l;
        tear_was_r = tear_out_r;
        tear_out_l = from_l;
        tear_out_r = from_r;
    }
    tear_last_in = in;
    tear_odd ^= 1;
    *l = tear_odd ? (tear_was_l + tear_out_l) * 0.5f : tear_out_l;   /* (between two steps: halfway) */
    *r = tear_odd ? (tear_was_r + tear_out_r) * 0.5f : tear_out_r;
    {
        const float a = mm_fabsf(*l) + mm_fabsf(*r);
        tear_peak = a > tear_peak ? a : tear_peak * 0.9999f;
    }
}

/* ------------------------------------------------------------- reverb --- */
/* The room: eight walls (delay lines) that hand what they hear to each other through a Householder
 * mix, each wall a little duller than the air (a low-pass per line), four of them breathing (slowly
 * moving lengths) so the tail never rings. In front, a short pre-delay and four smearing all-passes.
 * Size is the room: a closet is short and dull, the void long and bright. It runs at half rate
 * (22.05 kHz: a room has no air up there anyway), the walls in power-of-two rings sharing one write
 * position, so a read is a mask; between two steps the output is halfway. */
#define ROOM_N 8
#define ROOM_RATE (SY_SR * 0.5f)
#define ROOM_RING 2048u
#define ROOM_PRE 265u                                 /* 12 ms */
#define ROOM_SWAY 4.5f                                /* how far a breathing wall moves, samples */
#define ROOM_IN 0.5f                                  /* into the int16 walls, with headroom (+-2) */
static const uint32_t ROOM_LEN[ROOM_N] = {709, 887, 1051, 1193, 1361, 1499, 1637, 1789};
static const uint32_t SMEAR_LEN[4] = {57, 83, 121, 167};
#define SMEAR_RING 256u
static int16_t room_wall[ROOM_N][ROOM_RING] SY_POOL;   /* int16: half the memory of float, the noise far under the tail */
static float room_smear[4][SMEAR_RING] SY_POOL;
static float room_pre[512] SY_POOL;
static uint32_t room_w;
static float pu_wash;                                 /* the punch WASH, 0..1: the room holds what it has */
static float pu_hold = 0.9998f;                       /* WASH: how much of it the walls keep (knob 2) */
static float wall_keep[ROOM_N], wall_dull[ROOM_N];   /* each wall's feedback gain (from the room's T60), its low-pass */
static float room_bright = 0.6f, room_out = 0.3f, room_s, room_c = 1.0f, room_peak;
static float room_last_in, room_l, room_r, room_was_l, room_was_r;
static int room_odd;

/* into a wall and out: rounded (truncating ends the tail early); the hum that rounding could leave is checked gone */
SY_FAST static inline int16_t wall_pack(float x)
{
    x = mm_clampf(x * (ROOM_IN * 32767.0f), -32767.0f, 32767.0f);
    return (int16_t)(x < 0.0f ? x - 0.5f : x + 0.5f);
}
#define WALL_OUT (1.0f / (32767.0f * ROOM_IN))
SY_FAST static inline float wall_at(int i, uint32_t back) { return (float)room_wall[i][(room_w - back) & (ROOM_RING - 1u)] * WALL_OUT; }

#ifdef OM_HOST
/* the device's .pool is 0x54000 bytes and the build keeps 8 KiB spare; the screen takes 120 x 120
 * (px.c) + 240 x 32 x 2 (gfx.c, CV_MAX). Checked here because the device build cannot run where the
 * tests do. Every .pool object is counted: */
_Static_assert(sizeof wt + sizeof pu_buf + sizeof comb_line + sizeof ch_buf + sizeof tear_l + sizeof tear_r + sizeof room_wall +
                   sizeof room_smear + sizeof room_pre + 2u * 512u * 4u /* tp_l, tp_r */ + 120u * 120u + 240u * 32u * 2u <=
                   0x54000u - 8192u,
               "the .pool would overflow");
#endif

/* the room for a Size 0..1: T60 from about a second (closet) to half a minute (the void) */
static void room_size(float size)
{
    const float s2 = size * size, t60 = mm_expf(1.25f * size + 2.15f * s2 * s2),
                at_full = mm_minf((0.25f + 0.6f * size) * (0.5f + pf(P_RTONE)), 0.98f);   /* (Tone: duller, brighter) */
    int i;
    for (i = 0; i < ROOM_N; i++)                        /* -60 dB over t60, whatever each wall's length */
        wall_keep[i] = mm_exp2f(-9.965784f * (float)ROOM_LEN[i] / (t60 * ROOM_RATE));
    room_bright = 1.0f - (1.0f - at_full) * (1.0f - at_full);   /* (the same low-pass, at half the rate) */
    room_out = 0.34f * (1.0f - 0.3f * size * mm_sqrtf(size));   /* (a long tail piles up: as loud as a short one) */
}
SY_FAST static inline float wall_breath(int i, float sway)     /* a breathing wall, read between two samples */
{
    const float back = (float)ROOM_LEN[i] + sway;
    const uint32_t k = (uint32_t)back;
    const float a = wall_at(i, k), b = wall_at(i, k + 1u);
    return a + (b - a) * (back - (float)k);
}
SY_FAST static void room_step(float in)                        /* one half-rate step */
{
    float x, h[ROOM_N], sum;
    uint32_t i;
    room_pre[room_w & 511u] = in;
    x = room_pre[(room_w - ROOM_PRE) & 511u];
    for (i = 0; i < 4; i++) {                           /* smearing all-passes, gain 0.6 */
        const float back = room_smear[i][(room_w - SMEAR_LEN[i]) & (SMEAR_RING - 1u)], v = x + 0.6f * back;
        room_smear[i][room_w & (SMEAR_RING - 1u)] = mm_flush(v);
        x = back - 0.6f * v;
    }
    {                                                   /* the breath: a slow quadrature pair */
        const float s = room_s + 0.00022f * room_c, c = room_c - 0.00022f * s;
        room_s = s;
        room_c = c;
    }
    h[0] = wall_at(0, ROOM_LEN[0]);
    h[1] = wall_breath(1, ROOM_SWAY * 0.5f * (1.0f + room_c));
    h[2] = wall_at(2, ROOM_LEN[2]);
    h[3] = wall_breath(3, ROOM_SWAY * 0.5f * (1.0f + room_s));
    h[4] = wall_at(4, ROOM_LEN[4]);
    h[5] = wall_breath(5, ROOM_SWAY * 0.5f * (1.0f - room_c));
    h[6] = wall_at(6, ROOM_LEN[6]);
    h[7] = wall_breath(7, ROOM_SWAY * 0.5f * (1.0f - room_s));
    sum = 0.0f;
    for (i = 0; i < ROOM_N; i++) {
        wall_dull[i] += room_bright * (h[i] - wall_dull[i]);
        h[i] = wall_dull[i] * (wall_keep[i] + (mm_maxf(pu_hold, wall_keep[i]) - wall_keep[i]) * pu_wash);   /* (WASH: the walls let nothing go) */
        sum += h[i];
    }
    sum *= 2.0f / ROOM_N;                               /* Householder: each wall gives back what it heard, minus the room's share */
    for (i = 0; i < ROOM_N; i++)
        room_wall[i][room_w & (ROOM_RING - 1u)] = wall_pack(h[i] - sum + ((i & 1u) ? -x : x));
    room_w++;
    {
        const float *d = wall_dull;
        room_was_l = room_l;
        room_was_r = room_r;
        room_l = room_out * (d[0] - d[1] + d[2] + d[3] - d[4] - d[5] + d[6] - d[7]);
        room_r = room_out * (d[0] + d[1] - d[2] + d[3] + d[4] - d[5] - d[6] - d[7]);
    }
}
SY_FAST static inline void reverb(float in, float *ol, float *or_)
{
    if (!room_odd)
        room_step(0.5f * (in + room_last_in));          /* (two samples in one: no fold-back from the top) */
    room_last_in = in;
    room_odd ^= 1;
    *ol = room_odd ? (room_was_l + room_l) * 0.5f : room_l;
    *or_ = room_odd ? (room_was_r + room_r) * 0.5f : room_r;
}
static void room_init(void)
{
    uint32_t i, j;
    for (i = 0; i < ROOM_N; i++) {
        for (j = 0; j < ROOM_RING; j++)
            room_wall[i][j] = 0;
        wall_dull[i] = 0.0f;
    }
    for (i = 0; i < 4; i++)
        for (j = 0; j < SMEAR_RING; j++)
            room_smear[i][j] = 0.0f;
    for (j = 0; j < 512u; j++)
        room_pre[j] = 0.0f;
    room_w = 0;
}

/* --------------------------------------------------------------- dust --- */
/* An old record: Crackle's ticks and hiss, Dust's narrowing band (the top and the bottom go, and some of
 * the stereo). Off (nothing spent) while both are 0. */
static float du_lpl, du_lpr, du_hpl, du_hpr, du_crk;
SY_FAST static inline void dust(float *l, float *r, float c, float u, float lpk, float hpk)
{
    float xl, xr, m, n;
    if (c <= 0.0f && u <= 0.0f)
        return;
    if ((rnd() & 65535u) < (uint32_t)(c * c * 90.0f))   /* a tick: a speck in the groove */
        du_crk = rnds() * (0.12f + 0.4f * c);
    du_crk *= 0.6f;
    n = rnds() * c * c * 0.006f;                        /* the hiss */
    xl = *l + du_crk + n;
    xr = *r + du_crk * 0.85f + n;
    m = (xl + xr) * 0.5f;
    xl += (m - xl) * 0.3f * u;
    xr += (m - xr) * 0.3f * u;
    du_lpl += lpk * (xl - du_lpl);
    du_lpr += lpk * (xr - du_lpr);
    du_hpl += hpk * (du_lpl - du_hpl);
    du_hpr += hpk * (du_lpr - du_hpr);
    *l = du_lpl - du_hpl;
    *r = du_lpr - du_hpr;
}

/* -------------------------------------------------------------- punch --- */
/* The punches. The last 371 ms of the mix (after the rain and the dust) is always kept in pu_buf, stereo,
 * at half rate, int16 with headroom; the buffer punches read it back their own ways:
 *   HALF, DOUBLE   two heads, crossfading, reading at half or double speed (an octave down, up)
 *   STOP           one head slowing to nothing, like a tape machine switched off
 *   REVERSE        backwards, a 1/16 at a time
 *   REPEAT, STUTTER  the last 1/8 (1/16) kept, writing stopped, played round and round
 *   GRAIN          two heads jumping to random places, lengths, speeds and sides
 * and the others act on whatever comes out: GATE (a 1/16 gate), CRUSH (8.8 kHz, 6 bits), SWEEP (a
 * low-pass closing over two beats), WASH (the room takes it all and holds on), WOBBLE (the tape warps).
 * The buffer ones play one at a time, the last held; the rest stack. Everything fades in 2 ms, out 8. */
#define PU_IN 0.25f                                   /* into the int16 buffer: headroom +-4 */
static uint32_t pu_w;                                 /* the next write, half rate */
static int pu_odd, pu_frozen;
static uint16_t pu_held;
static uint32_t pu_stamp[PU_N], pu_clock;             /* when each was pressed: the newest buffer one plays */
static int8_t pu_cur = -1;                            /* the buffer punch playing (fading out: still it) */
static float pu_wet;                                  /* its level, 0..1 */
static float pu_head[2], pu_t;                        /* the heads' lags (half-rate samples); time in it (full rate) */
static float pu_slice;                                /* REVERSE / REPEAT / STUTTER: the slice's length, half rate */
static uint32_t pu_anchor;                            /* REPEAT / STUTTER: where the kept slice ends */
static float pu_stop_v;                               /* STOP: the speed left */
static float pu_grain_len[3], pu_grain_at[3], pu_grain_sp[3], pu_grain_pan[6], pu_grain_lag[3];   /* (pan[3..5]: 1/len) */
static float pu_gate, pu_gate_ph, pu_crush, pu_crush_l, pu_crush_r, pu_crush_n;
static float pu_sweep, pu_s1[2], pu_s2[2];
static float pu_wob, pu_wob_ph, pu_wash_t;
static float pu_sw_a1, pu_sw_a2, pu_sw_a3, pu_sw_k;   /* SWEEP's filter, once a chunk */
static uint16_t pu_wait, pu_short;                      /* on the beat: waiting for the next step; let go before it came */
static uint8_t pu_grid;                                 /* a step of the band began (since the last chunk) */
static uint8_t pu_mod[PU_N], pu_mod_was = 0xFF;          /* each one's PM_*; the buffer one's when it was set up */
static float pu_crush_hold = 5.0f, pu_pump_ph;          /* CRUSH: samples held; WASH TWIST: where in the beat */
static float pu_spin;                                   /* STOP TWIST: past nothing, backwards */
static uint8_t pu_k[PU_N][PU_KN];                       /* the knobs (SY_PUNCH_KDEF at start) */
static float pu_amt;                                    /* the buffer one: how much (knob 1), come in so far */
static float pu_rep_ph;                                 /* REPEAT / STUTTER: where in the slice (0..1) */
static uint8_t pu_k0_was;                               /* the buffer one's knob 1 when it was sliced (turned: again) */
static float pu_gdep;                                   /* GATE: how deep, come in so far */
static float pu_sw_pos, pu_sw_reached;                  /* SWEEP: the filter now (-1 high-pass .. 0 open .. 1 low-pass) */
static float pu_xf = 1.0f;                              /* HALF / DOUBLE: the splice's crossfade, 0..1 (1: one head) */
static float pu_hb[2][32];                              /* the buffer's way in: the last 32 samples (the half-band) */
static float pu_lp2[2][2];                              /* (STOP: a second one after it, 4 poles: the images gone) */
static float pu_lp[2][2], pu_lp_g = 1.0f, pu_lp_a1 = 0.5f;   /* the way out: a low-pass a side (what's past the buffer's
                                                           top is only its mirror image: gone) */
/* worked out once a 16-frame chunk, not every sample (the FM-1 has no time for exp2 and divides at 44.1 kHz) */
static float pc_sp = 1.0f, pc_W = 1024.0f, pc_seam = 0.01f, pc_rate = 1.0f, pc_gate_inc, pc_gate_open = 0.55f, pc_pump_inc;
static float pc_crush_q = 32.0f, pc_stop_dv, pc_stop_a, pc_stop_da, pc_twist_inc;
static uint32_t pu_hbi;

SY_FAST static inline int16_t pu_pack(float x) { x = mm_clampf(x * (PU_IN * 32767.0f), -32767.0f, 32767.0f); return (int16_t)x; }
/* the buffer, lag half-rate samples back, both sides at once (the place worked out once): a cubic (Hermite)
 * between four, so the slow and fast reads stay clean. pu_eco: between two, cheaper (the FM-1 near its limit:
 * the band, the arp and a punch together ran blocks late, and late blocks grind like a bit crusher) */
static int pu_eco;
SY_FAST static inline void pu_at2(float lag, float *l, float *r)
{
    const float lg = mm_clampf(lag, 1.0f, (float)PU_LEN - 4.0f);
    const uint32_t k = (uint32_t)lg, p = (pu_w - 1u - k) & (PU_LEN - 1u), q = (p - 1u) & (PU_LEN - 1u);
    const float f = lg - (float)k, sc = 1.0f / (32767.0f * PU_IN);
    int c;
    for (c = 0; c < 2; c++) {
        const int16_t *b = pu_buf[c];
        const float x1 = (float)b[p], x2 = (float)b[q];
        float y;
        if (pu_eco)
            y = x1 + (x2 - x1) * f;
        else {
            const float x0 = (float)b[(p + 1u) & (PU_LEN - 1u)], x3 = (float)b[(q - 1u) & (PU_LEN - 1u)];
            const float c1 = 0.5f * (x2 - x0), c2 = x0 - 2.5f * x1 + 2.0f * x2 - 0.5f * x3, c3 = 0.5f * (x3 - x0) + 1.5f * (x1 - x2);
            y = ((c3 * f + c2) * f + c1) * f + x1;
        }
        *(c ? r : l) = y * sc;
    }
}
SY_FAST static inline float pu_at_lin(int c, float lag)          /* (between two: GRAIN's three heads, cheaper) */
{
    const float lg = mm_clampf(lag, 1.0f, (float)PU_LEN - 4.0f);
    const uint32_t k = (uint32_t)lg, i = (pu_w - 1u - k) & (PU_LEN - 1u), j = (i - 1u) & (PU_LEN - 1u);
    const float a = (float)pu_buf[c][i];
    return (a + ((float)pu_buf[c][j] - a) * (lg - (float)k)) * (1.0f / (32767.0f * PU_IN));
}
SY_FAST static inline float pu_mono(uint32_t lag)               /* (the splice's search: both sides, whole samples) */
{
    const uint32_t p = (pu_w - 1u - lag) & (PU_LEN - 1u);
    return (float)pu_buf[0][p] + (float)pu_buf[1][p];
}
SY_FAST static inline float pu_beat(void) { return beat_n * (1.0f / SY_SR); }   /* seconds (this block's tempo) */
SY_FAST static inline float pkf(int fx, int k) { return (float)pu_k[fx][k] * (1.0f / (float)PU_KMAX); }   /* 0..1 */
SY_FAST static inline float pke(int fx, int k, float mid, float per)   /* 2^((knob - mid) / per) */
{
    return mm_exp2f(((float)pu_k[fx][k] - mid) / per);
}
/* how quickly it comes in, per 16-frame chunk: at once (2 ms), GRAIN over half a second */
SY_FAST static inline float pu_rise(int fx)
{
    return 16.0f / ((fx == PU_GRAIN ? 0.5f : 0.002f) * SY_SR);
}
/* HALF / DOUBLE, knob 1: how far, in intervals (a fourth, a fifth, an octave, an octave and a fifth, two) */
/* HALF, DOUBLE: their speed. Knob 1 picks how far (a fourth, a fifth, an octave, an octave and a fifth, two
 * octaves); the white key below (MORE) takes it twice as far, the one above (TWIST) in threes (half: a third;
 * twice: three times), both: both, within an eighth .. four times (as far as the buffer reads cleanly) */
static inline __attribute__((always_inline)) float punch_speed(int fx, int k0, int mods)
{
    static const float DOWN[5] = {0.75f, 2.0f / 3.0f, 0.5f, 1.0f / 3.0f, 0.25f}, UP[5] = {4.0f / 3.0f, 1.5f, 2.0f, 3.0f, 4.0f};
    const int i = (k0 < 0 ? 0 : k0 > PU_KMAX ? PU_KMAX : k0) * 5 / (PU_KMAX + 1);
    if (fx == PU_HALF)
        return mm_maxf(DOWN[i] * ((mods & PM_MORE) ? 0.5f : 1.0f) * ((mods & PM_TWIST) ? 2.0f / 3.0f : 1.0f), 0.125f);
    return mm_minf(UP[i] * ((mods & PM_MORE) ? 2.0f : 1.0f) * ((mods & PM_TWIST) ? 1.5f : 1.0f), 4.0f);
}
float sy_punch_speed(int fx, int k0, int mods) { return punch_speed(fx, k0, mods); }   /* (the panel's: in XIP) */

/* REVERSE, REPEAT, STUTTER: the slice for its keys now (MORE: half as long; TWIST: in threes) */
SY_FAST static void pu_reslice(int fx)
{
    const float hr = SY_SR * 0.5f, m = (pu_mod[fx] & PM_MORE) ? 0.5f : 1.0f;
    if (fx == PU_REVERSE) {
        /* live: a 1/16 (knob 1: longer, shorter), at most what the buffer allows (backwards, the lag grows a
         * sample a sample); MORE: half as long; TWIST: in threes */
        pu_slice = mm_minf(pu_beat() * 0.25f * SY_SR * pke(fx, 0, 8.0f, 3.0f) * m * ((pu_mod[fx] & PM_TWIST) ? 2.0f / 3.0f : 1.0f),
                           8100.0f) * 0.5f;
        pu_slice = mm_maxf(pu_slice, 200.0f);
        pu_frozen = 0;
        pu_t = 0.0f;
        pu_rep_ph = 0.0f;
        (void)hr;
        (void)m;
    } else {
        const int e = (pu_k[fx][0] + 2) / 4 - 2;         /* (knob 1: a quarter as long .. four times, in doublings) */
        pu_slice = pu_beat() * (fx == PU_REPEAT ? 0.5f : 0.25f) * hr * m * ((pu_mod[fx] & PM_TWIST) ? 2.0f / 3.0f : 1.0f) *
                   mm_exp2f((float)e);
        pu_slice = mm_maxf(pu_slice, 64.0f);
        while (pu_slice > 7600.0f)
            pu_slice *= 0.5f;
        pu_rep_ph = 0.0f;                               /* (the roll from its start: on the beat it was pressed) */
    }
    pu_mod_was = pu_mod[fx];
    pu_k0_was = pu_k[fx][0];
}
/* HALF / DOUBLE: how far the head runs before it jumps back (knob 2): long, smooth; short, smeared and grainy */
#define PU_LMIN 80.0f                                   /* (the nearest a head reads: room for the splice's search) */
SY_FAST static inline float pu_win(int fx)
{
    return fx == PU_HALF ? mm_clampf(7400.0f * pke(fx, 1, 15.0f, 4.0f), 600.0f, 7400.0f)
                         : mm_clampf(2048.0f * pke(fx, 1, 8.0f, 4.0f), 400.0f, 6000.0f);
}
/* a splice: where to jump so the new head carries on what the old one plays (the best match of the next 64
 * samples within +-128 of the plain jump), so it is heard as little as can be */
#define PU_SPL_LO 200.0f                                /* (where a splice may land: the search and its 64 samples fit) */
#define PU_SPL_HI ((float)PU_LEN - 300.0f)
SY_FAST static float pu_match(float from, float cand)           /* how alike: xy|xy|/yy (no square root, the sign kept) */
{
    float xy = 0.0f, yy = 1.0f;
    int i;
    for (i = 0; i < 64; i += 2) {
        const float x = pu_mono((uint32_t)from - (uint32_t)i), y = pu_mono((uint32_t)cand - (uint32_t)i);
        xy += x * y;
        yy += y * y;
    }
    return xy * mm_fabsf(xy) / yy;
}
SY_FAST static float pu_splice(float from, float to)
{
    float best, bv = -1e30f;
    int off;
    from = mm_clampf(from, PU_SPL_LO, PU_SPL_HI);
    to = mm_clampf(to, PU_SPL_LO + 128.0f, PU_SPL_HI - 128.0f);
    best = to;
    for (off = -128; off <= 128; off += pu_eco ? 16 : 8) {   /* (coarse, then around the best: a quarter of the work) */
        const float m = pu_match(from, to + (float)off);
        if (m > bv) {
            bv = m;
            best = to + (float)off;
        }
    }
    to = best;
    for (off = -6; off <= 6; off += 2) {
        const float m = off ? pu_match(from, to + (float)off) : -1e30f;
        if (m > bv) {
            bv = m;
            best = to + (float)off;
        }
    }
    return best;
}
SY_FAST static void pu_start(int fx)                           /* a buffer punch takes over */
{
    pu_cur = (int8_t)fx;
    pu_t = 0.0f;
    pu_frozen = 0;
    pu_spin = 0.0f;
    pu_mod_was = pu_mod[fx];
    switch (fx) {
    case PU_HALF: pu_head[0] = PU_LMIN; pu_xf = 1.0f; break;
    case PU_DOUBLE: pu_head[0] = mm_minf(PU_LMIN + pu_win(fx), PU_SPL_HI - 128.0f); pu_xf = 1.0f; break;
    case PU_STOP: pu_head[0] = 1.0f; pu_stop_v = 1.0f; { int q; for (q = 0; q < 2; q++) pu_lp2[q][0] = pu_lp[q][0], pu_lp2[q][1] = pu_lp[q][1]; } break;
    case PU_REVERSE:
        pu_reslice(fx);                                 /* (a 1/16, read back over twice its length: inside 8192) */
        break;
    case PU_REPEAT: case PU_STUTTER:
        pu_reslice(fx);
        pu_anchor = pu_w;
        pu_frozen = 1;                                  /* (the last slice kept: no more writing over it) */
        break;
    default: {                                          /* GRAIN: three heads, a third of a grain apart */
        int h;
        for (h = 0; h < 3; h++) {                       /* (the first now, the others part way through one) */
            pu_grain_len[h] = 3600.0f;
            pu_grain_at[h] = 3600.0f * (1.0f - (float)h / 3.0f);
            pu_grain_lag[h] = 300.0f + 1500.0f * (float)h;
            pu_grain_sp[h] = 1.0f;
            pu_grain_pan[h] = 0.5f;
            pu_grain_pan[h + 3] = 1.0f / 3600.0f;
        }
        break;
    }
    }
}
SY_FAST static void pu_go(int fx)                              /* it starts now */
{
    {
        pu_held |= (uint16_t)(1u << fx);
        pu_stamp[fx] = ++pu_clock;
        if (fx == PU_SWEEP)
            pu_sw_reached = 0.0f;                       /* (it glides to the knob first, then follows it) */
        if (fx == PU_GATE) {
            pu_gate_ph = 0.0f;
            pu_gdep = 0.0f;
        }
    }
}
/* With the band playing a punch waits for its next step (on the beat, its slices and gates on the grid);
 * let go before that, it still plays that one step. Stopped: at once. */
static uint8_t dr_on;
SY_FAST static void pu_press(int fx, int on)
{
    const uint16_t bit = (uint16_t)(1u << fx);
    if (on) {
        pu_mod[fx] = (uint8_t)((on - 1) & 3);
        pu_short &= (uint16_t)~bit;
        if ((pu_held | pu_wait) & bit)
            return;                                     /* (held already: only its keys beside changed) */
        if (dr_on)
            pu_wait |= bit;
        else
            pu_go(fx);
    } else if (pu_wait & bit)
        pu_short |= bit;                                /* (a tap: one step, when it comes) */
    else
        pu_held &= (uint16_t)~bit;
}
SY_FAST static void pu_grid_step(void)                          /* the band's next step: the waiting ones go, the tapped ones end */
{
    int fx;
    const uint16_t done = (uint16_t)(pu_short & ~pu_wait);
    pu_held &= (uint16_t)~done;
    pu_short &= (uint16_t)~done;
    for (fx = 0; fx < PU_N; fx++)
        if (pu_wait >> fx & 1u)
            pu_go(fx);
    pu_wait = 0;
}
/* the buffer punch that should be playing: the newest held, -1 none */
SY_FAST static int pu_want(void)
{
    int fx, best = -1;
    uint32_t newest = 0;
    for (fx = PU_HALF; fx <= PU_GRAIN; fx++)
        if (PU_IS_BUF(fx) && (pu_held >> fx & 1u) && pu_stamp[fx] >= newest) {
            newest = pu_stamp[fx];
            best = fx;
        }
    return best;
}

/* one sample of the buffer punch playing, from the buffer */
SY_FAST static inline void pu_read(float *l, float *r)
{
    const float hr_step = 0.5f;                         /* the buffer moves half a sample each output sample */
    float a, b, w;
    pu_t = mm_minf(pu_t + 1.0f, 4.0e6f);                /* (past STOP's longest it only has to stay big; a float still counts here) */
    switch (pu_cur) {
    case PU_HALF: case PU_DOUBLE: {
        /* HALF: down (knob 1: a fourth .. two octaves; MORE: an octave further; TWIST: a fourth up from there);
         * DOUBLE: up the same way. One head reads the buffer slower (or faster) than it fills; when it has run
         * its window (knob 2) it jumps back, to where the music best carries on, and the old head fades out
         * under the new one in 23 ms. One head most of the time: no phasing, the sound as it was, moved. */
        const float W = pc_W, d = hr_step * (1.0f - pc_sp), XF = 1024.0f;
        pu_head[0] += d;
        if (pu_xf < 1.0f) {                             /* splicing: the old head still going, fading */
            const float g = 0.5f - 0.5f * mm_sin_turns(0.25f + 0.5f * pu_xf);   /* (0 .. 1, smooth) */
            pu_head[1] += d;
            pu_xf += 1.0f / XF;
            /* (the speed changed under it, MORE or knob 1: if either head nears an end, the splice ends now) */
            if (pu_head[0] < PU_LMIN || pu_head[1] < 8.0f || pu_head[0] > PU_SPL_HI || pu_head[1] > (float)PU_LEN - 16.0f)
                pu_xf = 1.0f;
            float l1, r1;
            pu_at2(pu_head[0], l, r);
            pu_at2(pu_head[1], &l1, &r1);
            *l = *l * g + l1 * (1.0f - g);
            *r = *r * g + r1 * (1.0f - g);
        } else {
            pu_at2(pu_head[0], l, r);
            if (d > 0.0f ? pu_head[0] > PU_LMIN + W : pu_head[0] < PU_SPL_LO - d * XF) {
                pu_head[1] = pu_head[0];                /* (run out: a splice) */
                pu_head[0] = pu_splice(pu_head[0], d > 0.0f ? PU_LMIN + 128.0f : PU_LMIN + W - 128.0f - d * XF);
                pu_xf = 0.0f;
            }
        }
        pu_head[0] = mm_clampf(pu_head[0], 8.0f, (float)PU_LEN - 8.0f);
        pu_head[1] = mm_clampf(pu_head[1], 8.0f, (float)PU_LEN - 8.0f);
        break;
    }
    case PU_STOP: {     /* slower and slower, then nothing. MORE: each press of it, the tape back and braked hard;
                         * TWIST: the moment kept and scratched, back and forth twice a beat */
        const int md = pu_mod[PU_STOP];
        if (md & PM_TWIST) {
            float ph = pu_t * pc_twist_inc, c;
            if (ph >= 1.0f) {                           /* (round again: pu_t kept small, so it keeps counting) */
                pu_t -= 1.0f / pc_twist_inc;
                ph -= 1.0f;
            }
            c = mm_sin_turns(ph + 0.25f);
            const float lag = 300.0f + 2600.0f * (0.5f - 0.5f * c);
            pu_spin = mm_fabsf(mm_sin_turns(ph));       /* (how fast the record moves under the hand) */
            pu_stop_v = 0.0f;
            a = mm_minf(pu_spin * 3.0f, 1.0f);
            pu_at2(lag, l, r);
            *l *= a;
            *r *= a;
            break;
        }
        {
            /* (its speed and loudness, set once a chunk, stepped across it: see punch_chunk) */
            /* (a long one, a turntable left to stop: the buffer keeps filling while the head falls behind; full,
             * it stops filling and the head plays on through what it kept, slower and slower) */
            const float v = pu_stop_v;
            pu_stop_v = mm_maxf(v + pc_stop_dv, 0.0f);
            pu_spin = 0.0f;
            if (!pu_frozen) {
                pu_head[0] += hr_step * (1.0f - v);
                if (pu_head[0] > (float)PU_LEN - 24.0f)
                    pu_frozen = 1;
            } else if ((pu_head[0] -= hr_step * v) < 4.0f) {
                pu_head[0] = 4.0f;                      /* (caught up with where it stopped filling: quiet) */
                pc_stop_a = pc_stop_da = 0.0f;
            }
            a = pc_stop_a;
            pc_stop_a = mm_maxf(a + pc_stop_da, 0.0f);
            pu_at2(pu_head[0], l, r);
            *l *= a;
            *r *= a;
        }
        break;
    }
    case PU_REVERSE: {                                  /* each slice backwards */
        const float len = pu_slice * 2.0f;
        float pos, fade;
        pu_rep_ph += 1.0f;                              /* (full-rate samples into the slice) */
        if (pu_rep_ph >= len)
            pu_rep_ph -= len;
        pos = pu_rep_ph;
        fade = mm_minf(mm_minf(pos, len - pos) * pc_seam, 1.0f);   /* (3 ms at each seam; knob 2: softer) */
        const float lag = pos;                          /* (live: the lag grows as it reads back) */
        pu_at2(lag, l, r);
        *l *= fade;
        *r *= fade;
        break;
    }
    case PU_REPEAT: case PU_STUTTER: {   /* the kept slice, round and round; knob 2: pitched up or down as it goes */
        const float len = pu_slice * 2.0f;
        float pos, back, fade;
        pu_rep_ph += pc_rate;                           /* (full-rate samples into the slice) */
        if (pu_rep_ph >= len)
            pu_rep_ph -= len;
        pos = pu_rep_ph;
        back = pu_slice - pos * 0.5f + (float)((pu_w - pu_anchor) & (PU_LEN - 1u));
        fade = mm_minf(mm_minf(pos, len - pos) * pc_seam, 1.0f);   /* (1.5 ms seams) */
        pu_at2(back, l, r);
        *l *= fade;
        *r *= fade;
        break;
    }
    default: {   /* GRAIN: three heads, a third of a grain apart, each a grain somewhere behind, smoothly in and out */
        int h;
        *l = *r = 0.0f;
        for (h = 0; h < 3; h++) {
            float ph, wl;
            if (pu_grain_at[h] >= pu_grain_len[h]) {    /* a new grain: where, how long, how fast, which side */
                const int md = pu_mod[PU_GRAIN];        /* (MORE: shorter, wilder; TWIST: one moment, frozen) */
                /* (knob 1: the grains' size; knob 2: how far back they scatter, and how often an octave away) */
                const float sc = pkf(PU_GRAIN, 1), jump = 0.3f * sc * sc * ((md & PM_MORE) ? 2.0f : 1.0f);
                const float u = rndf();
                pu_grain_len[h] = mm_minf(((md & PM_MORE) ? 15.0f + 25.0f * rndf() : 50.0f + 70.0f * rndf()) *
                                          pke(PU_GRAIN, 0, 8.0f, 3.0f), 250.0f) * 44.1f;
                pu_grain_at[h] = 0.0f;
                pu_grain_pan[h + 3] = 1.0f / pu_grain_len[h];
                pu_grain_lag[h] = 300.0f + ((md & PM_TWIST) ? 1500.0f : 6000.0f) * (0.03f + 0.97f * sc * sc) * rndf();
                pu_grain_sp[h] = u < jump * 0.5f ? 0.5f : u < jump ? ((md & PM_MORE) && (rnd() & 1u) ? 4.0f : 2.0f)
                                                               : 1.0f + 0.006f * rnds();
                pu_grain_pan[h] = 0.5f + 0.4f * rnds();
            }
            pu_grain_at[h] += 1.0f;
            pu_grain_lag[h] = mm_clampf(pu_grain_lag[h] + hr_step * (1.0f - pu_grain_sp[h]), 4.0f, (float)PU_LEN - 8.0f);
            ph = pu_grain_at[h] * pu_grain_pan[h + 3];  /* (its 1/length, kept with it) */
            wl = 4.0f * ph * (1.0f - ph);
            w = wl * 0.5f;                              /* (smooth humps: three overlapping add to about one) */
            a = pu_at_lin(0, pu_grain_lag[h]) * w;
            b = pu_at_lin(1, pu_grain_lag[h]) * w;
            *l += a * (1.5f - pu_grain_pan[h]);         /* (a little to one side, the stereo kept) */
            *r += b * (0.5f + pu_grain_pan[h]);
        }
        break;
    }
    }
}

/* the punches on one sample of the mix (after the rain and the dust, before the tape) */
SY_FAST static inline void punch(float *l, float *r)
{
    /* keep the mix at half rate, through a half-band filter (19 taps, flat to 8 kHz, -50 dB from 15: what is
     * too high to keep is gone, not folded back down as hiss), 9 samples late */
    pu_hb[0][pu_hbi & 31u] = *l;
    pu_hb[1][pu_hbi & 31u] = *r;
    pu_hbi++;
    if (pu_odd && !pu_frozen) {
        static const float HB[5] = {0.30770457f, -0.07765652f, 0.02553750f, -0.00628027f, 0.00052604f};
        const uint32_t c = pu_hbi - 10u;
        int q, k;
        for (q = 0; q < 2; q++) {
            const float *x = pu_hb[q];
            float y = 0.5f * x[c & 31u];
            for (k = 0; k < 5; k++)
                y += HB[k] * (x[(c - 1u - 2u * (uint32_t)k) & 31u] + x[(c + 1u + 2u * (uint32_t)k) & 31u]);
            pu_buf[q][pu_w] = pu_pack(y);
        }
        pu_w = (pu_w + 1u) & (PU_LEN - 1u);
    }
    pu_odd ^= 1;
    if (pu_cur >= 0 || pu_wet > 0.0f) {
        float wl, wr;
        if (pu_cur >= 0) {
            pu_read(&wl, &wr);
            {   /* (a 2-pole Butterworth, its coefficients set once a chunk) */
                const float g = pu_lp_g, a1 = pu_lp_a1, a2 = g * a1;
                int q;
                float x[2] = {wl, wr};
                const int st = pu_cur == PU_STOP && !pu_eco ? 2 : 1;
                for (q = 0; q < 2; q++) {
                    int j;
                    for (j = 0; j < st; j++) {
                        float *z = j ? pu_lp2[q] : pu_lp[q];
                        const float v3 = x[q] - z[1], v1 = a1 * z[0] + a2 * v3, v2 = z[1] + g * v1;
                        z[0] = 2.0f * v1 - z[0];
                        z[1] = 2.0f * v2 - z[1];
                        x[q] = v2;
                    }
                }
                wl = x[0];
                wr = x[1];
            }
            *l += (wl - *l) * pu_wet * pu_amt;
            *r += (wr - *r) * pu_wet * pu_amt;
        }
    }
    if (pu_crush > 0.0f) {                              /* CRUSH: every fifth sample held, six bits (MORE: tenth, four) */
        if ((pu_crush_n += 1.0f) >= pu_crush_hold) {
            const float q = pc_crush_q;                 /* (knob 1: bits) */
            pu_crush_n = 0.0f;
            pu_crush_l = mm_floorf(*l * q + 0.5f) * (1.0f / q);
            pu_crush_r = mm_floorf(*r * q + 0.5f) * (1.0f / q);
        }
        *l += (pu_crush_l - *l) * pu_crush;
        *r += (pu_crush_r - *r) * pu_crush;
    }
    if (pu_sweep > 0.0f) {                              /* SWEEP: a low-pass closing (coefficients: once a chunk) */
        int q;
        float x[2] = {*l, *r};
        for (q = 0; q < 2; q++) {
            const float v3 = x[q] - pu_s2[q], v1 = pu_sw_a1 * pu_s1[q] + pu_sw_a2 * v3, v2 = pu_s2[q] + pu_sw_a2 * pu_s1[q] + pu_sw_a3 * v3;
            pu_s1[q] = 2.0f * v1 - pu_s1[q];
            pu_s2[q] = 2.0f * v2 - pu_s2[q];
            x[q] += ((pu_sw_pos < 0.0f ? x[q] - pu_sw_k * v1 - v2 : v2) - x[q]) * pu_sweep;   /* (below the middle: high-pass) */
        }
        *l = x[0];
        *r = x[1];
    }
    if (pu_held >> PU_GATE & 1u || pu_gate < 1.0f) {   /* GATE: open 55% of each 1/16 (MORE: 1/32s, 40%; TWIST: in threes) */
        const float on = (pu_held >> PU_GATE & 1u) ? 1.0f : 0.0f, open = pc_gate_open;   /* (knob 1: its rate, in pc_gate_inc) */
        float want;
        pu_gate_ph += pc_gate_inc;
        pu_gate_ph -= (float)(int)pu_gate_ph;
        want = on > 0.0f ? (pu_gate_ph < open ? 1.0f : 1.0f - pu_gdep) : 1.0f;
        pu_gate += (want - pu_gate) * (want > pu_gate ? 0.028f : 0.009f);   /* (rounded edges: 0.8 ms in, 2.5 ms out) */
        pu_gate = mm_clampf(pu_gate, 0.0f, 1.0f);
        *l *= pu_gate;
        *r *= pu_gate;
    }
    if ((pu_held >> PU_WASH & 1u) && (pu_mod[PU_WASH] & PM_TWIST)) {   /* WASH TWIST: it all breathes with the beat */
        float g;
        pu_pump_ph += pc_pump_inc;
        pu_pump_ph -= (float)(int)pu_pump_ph;
        g = mm_minf(pu_pump_ph * 3.0f, 1.0f);
        g = 0.15f + 0.85f * g * g;
        *l *= g;
        *r *= g;
    }
}

/* the chunk's rates, for the punch playing now (after it has started) */
SY_FAST static void pu_rates(void)
{
    if (pu_cur >= 0) {   /* the buffer holds up to ~9 kHz: read at speed sp, up to 9 kHz * sp is music, above is mirror */
        const int md = pu_mod[pu_cur];
        float sp = 1.0f;
        if (pu_cur == PU_HALF || pu_cur == PU_DOUBLE)
            sp = punch_speed(pu_cur, pu_k[pu_cur][0], md);
        else if (pu_cur == PU_REPEAT || pu_cur == PU_STUTTER)
            sp = pke(pu_cur, 1, 8.0f, 7.0f);
        else if (pu_cur == PU_STOP)
            sp = mm_maxf(pu_stop_v, 0.25f);
        pc_sp = sp;
        pc_W = mm_minf(pu_win(pu_cur), PU_SPL_HI - 128.0f - PU_LMIN - mm_fabsf(0.5f * (1.0f - sp)) * 1024.0f);   /* (a splice fits) */
        pc_rate = pu_cur == PU_REPEAT || pu_cur == PU_STUTTER ? sp : 1.0f;
        pc_seam = pu_cur == PU_REVERSE ? 1.0f / mm_minf(130.0f * pke(PU_REVERSE, 1, 4.0f, 1.6f), pu_slice) : 1.0f / (66.0f * pc_rate);
        /* (STOP: the cutoff follows the tape all the way down, else what is read ever slower is a sample rate
         * falling with it, and its mirror images grind like a bit crusher at the end of every stop) */
        pu_lp_g = mm_tanf(MM_PI * (pu_cur == PU_STOP && !(md & PM_TWIST) ? mm_clampf(9500.0f * pu_stop_v, 30.0f, 18000.0f)
                                                                         : mm_clampf(9500.0f * sp, 1200.0f, 18000.0f)) / SY_SR);
        pu_lp_a1 = 1.0f / (1.0f + pu_lp_g * (pu_lp_g + 1.4142f));
        pc_twist_inc = 1.0f / (pu_beat() * 0.5f * SY_SR);
        if (pu_cur == PU_STOP && !(md & PM_TWIST)) {   /* STOP: its speed now and in 16 samples (the curve, knob 2) */
            const float c = pke(PU_STOP, 1, 8.0f, 4.0f), drag = c / (c + 1.0f);
            /* knob 1: how long, a tenth of a second (a scratch-stop) .. ~3 s (a turntable's stop button, left to
             * run down); as long as the buffer can feed it (a curve that holds on longer needs more) */
            const float T = mm_minf(0.1f * mm_exp2f((float)pu_k[PU_STOP][0] / 3.0f), 1.45f / drag) *
                            SY_SR * ((md & PM_MORE) ? 0.22f : 1.0f);
            const float v0 = mm_powf(mm_maxf(1.0f - pu_t / T, 0.0f), c), v1 = mm_powf(mm_maxf(1.0f - (pu_t + 16.0f) / T, 0.0f), c);
            pu_stop_v = v0;
            pc_stop_dv = (v1 - v0) * (1.0f / 16.0f);
            pc_stop_a = mm_sqrtf(v0);
            pc_stop_da = (mm_sqrtf(v1) - pc_stop_a) * (1.0f / 16.0f);
        }
    }
    {   /* the tone ones' rates */
        const int mg = pu_mod[PU_GATE];
        pc_gate_inc = 1.0f / (pu_beat() * ((mg & PM_MORE) ? 0.125f : 0.25f) * ((mg & PM_TWIST) ? 2.0f / 3.0f : 1.0f) * SY_SR *
                              mm_exp2f((float)((pu_k[PU_GATE][0] + 2) / 4 - 2)));
        pc_gate_open = (mg & PM_MORE) ? 0.4f : 0.55f;
        pc_pump_inc = 1.0f / (pu_beat() * SY_SR);
        pc_crush_q = pke(PU_CRUSH, 0, 8.0f, 2.0f) * ((pu_mod[PU_CRUSH] & PM_MORE) ? 8.0f : 32.0f);
    }
}

/* once a 16-frame chunk: what each punch should be doing now (the buffer one's level, the tone ones) */
SY_FAST static void punch_chunk(void)
{
    int want;
    if (pu_grid || (!dr_on && (pu_wait | pu_short))) {  /* (stopped while waiting: at once) */
        pu_grid = 0;
        pu_grid_step();
    }
    want = pu_want();
    if (load_pct >= 82)                                 /* (near the limit: the cheaper read; calm again: the cubic) */
        pu_eco = 1;
    else if (load_pct > 0 && load_pct < 70)
        pu_eco = 0;
    const float in = 16.0f / (0.002f * SY_SR), out = 16.0f / (0.008f * SY_SR), k16 = 16.0f / SY_SR;
    if (pu_cur >= 0 && want == pu_cur && pu_k[pu_cur][0] != pu_k0_was &&
        (pu_cur == PU_REVERSE || pu_cur == PU_REPEAT || pu_cur == PU_STUTTER))
        pu_reslice(pu_cur);                             /* (knob 1 turned while it rolls: the slice follows, at once) */
    if (pu_cur >= 0 && want == pu_cur && pu_mod[pu_cur] != pu_mod_was) {   /* its keys beside changed */
        if (pu_cur == PU_REVERSE || pu_cur == PU_REPEAT || pu_cur == PU_STUTTER)
            pu_reslice(pu_cur);                         /* (the slice follows) */
        else if (pu_cur == PU_STOP) {
            const int was = pu_mod_was;
            pu_mod_was = pu_mod[PU_STOP];
            if ((pu_mod[PU_STOP] & PM_MORE) && !(was & PM_MORE))
                pu_start(PU_STOP);                      /* (MORE pressed: the tape back, braked hard) */
            else if (!(pu_mod[PU_STOP] & PM_TWIST) && (was & PM_TWIST))
                pu_start(PU_STOP);                      /* (the scratching let go: it runs down again) */
            if (pu_mod[PU_STOP] & PM_TWIST) {
                pu_frozen = 1;                          /* (scratched: the moment kept) */
                pu_t = 0.0f;
            }
        }
    }
    if (pu_cur == PU_GRAIN)
        pu_frozen = (pu_mod[PU_GRAIN] & PM_TWIST) != 0;  /* (GRAIN TWIST: the moment kept) */
    if (want != pu_cur) {                               /* another one: the old fades out first (8 ms), then it starts */
        if (pu_cur >= 0 && pu_wet > 0.0f)
            pu_wet = mm_maxf(pu_wet - out, 0.0f);
        if (pu_cur < 0 || pu_wet <= 0.0f) {
            pu_wet = 0.0f;
            pu_amt = 0.0f;
            if (want >= 0)
                pu_start(want);
            else {
                pu_cur = -1;
                pu_frozen = 0;                          /* (writing again: the buffer follows the mix) */
            }
        }
    } else if (pu_cur >= 0) {
        const float top = 1.0f;                        /* (all of it: GRAIN gets there slowly) */
        pu_wet = mm_minf(pu_wet + in, 1.0f);
        pu_amt = pu_amt < top ? mm_minf(pu_amt + pu_rise(pu_cur), top) : mm_maxf(pu_amt - out, top);
    }
    {   /* the tone ones: up to knob 1 at knob 4's pace (2 ms at the quickest, as before), down as before */
#define PU_TOWARD(v, fx, up_rate, top)                                                                    \
        ((pu_held >> (fx) & 1u) ? ((v) < (top) ? mm_minf((v) + (up_rate), (top)) : mm_maxf((v) - out, (top))) \
                                : mm_maxf((v) - out, 0.0f))
        pu_crush = PU_TOWARD(pu_crush, PU_CRUSH, in, 1.0f);
        if (pu_held >> PU_GATE & 1u)
            pu_gdep = PU_TOWARD(pu_gdep, PU_GATE, in, pkf(PU_GATE, 1));   /* (knob 2: how deep) */
    }
    {   /* SWEEP, a DJ's filter. Knob 1 where it goes: right of the middle a low-pass closing, left a high-pass
         * rising (TWIST: the other way). Pressed, it glides there over two beats; then it follows the knob at
         * once. Let go: open again, quickly. */
        float tgt = ((float)pu_k[PU_SWEEP][0] - 8.0f) / (pu_k[PU_SWEEP][0] >= 8 ? 7.0f : 8.0f);
        if (pu_mod[PU_SWEEP] & PM_TWIST)
            tgt = -tgt;
        if (pu_held >> PU_SWEEP & 1u) {
            const float slow = k16 / (2.0f * pu_beat()), fast = k16 / 0.08f, rate = pu_sw_reached > 0.0f ? fast : slow;
            pu_sw_pos = pu_sw_pos < tgt ? mm_minf(pu_sw_pos + rate, tgt) : mm_maxf(pu_sw_pos - rate, tgt);
            if (mm_fabsf(pu_sw_pos - tgt) < 0.01f)
                pu_sw_reached = 1.0f;
            pu_sweep = PU_TOWARD(pu_sweep, PU_SWEEP, in, 1.0f);
        } else {
            const float back = k16 / 0.12f;
            pu_sw_pos = pu_sw_pos > 0.0f ? mm_maxf(pu_sw_pos - back, 0.0f) : mm_minf(pu_sw_pos + back, 0.0f);
            if (pu_sw_pos == 0.0f)
                pu_sweep = mm_maxf(pu_sweep - out, 0.0f);
        }
    }
    if (pu_held >> PU_CRUSH & 1u) {                     /* CRUSH: how long a sample is held (TWIST: a new length each 1/16) */
        const int md = pu_mod[PU_CRUSH];
        static float t16;
        if (md & PM_TWIST) {
            if ((t16 += k16) >= pu_beat() * 0.25f) {
                t16 = 0.0f;
                pu_crush_hold = mm_maxf((float)(2u + rnd() % ((md & PM_MORE) ? 24u : 12u)) * pke(PU_CRUSH, 1, 8.0f, 3.0f), 1.0f);
            }
        } else
            pu_crush_hold = mm_maxf(((md & PM_MORE) ? 10.0f : 5.0f) * pke(PU_CRUSH, 1, 8.0f, 3.0f), 1.0f);   /* (knob 2) */
    }
    if (pu_sweep > 0.0f) {      /* (closing: TWIST high-pass opening upward instead; MORE: it screams) */
        const float cut = pu_sw_pos >= 0.0f ? mm_maxf(18000.0f * mm_exp2f(-6.5f * pu_sw_pos), 120.0f)   /* (low-pass: 18 kHz .. 200 Hz) */
                                            : mm_minf(20.0f * mm_exp2f(-9.2f * pu_sw_pos), 12000.0f);   /* (high-pass: 20 Hz .. 12 kHz) */
        const float g = mm_tanf(MM_PI * cut / SY_SR), kk = 2.0f - 1.94f * ((pu_mod[PU_SWEEP] & PM_MORE) ? mm_minf(0.53f + 0.05f * (float)pu_k[PU_SWEEP][1], 0.97f)
                                                                                         : 0.2f + 0.05f * (float)pu_k[PU_SWEEP][1]);   /* (knob 2) */
        pu_sw_k = kk;
        pu_sw_a1 = 1.0f / (1.0f + g * (g + kk));
        pu_sw_a2 = g * pu_sw_a1;
        pu_sw_a3 = g * pu_sw_a2;
    }
    pu_wash = (pu_held >> PU_WASH & 1u) ? PU_TOWARD(pu_wash, PU_WASH, in * 0.25f, 1.0f) : mm_maxf(pu_wash - out * 0.5f, 0.0f);
    pu_wash_t = (pu_held >> PU_WASH & 1u) ? pu_wash_t + k16 : 0.0f;
    pu_hold = 1.0f - 0.0002f * pke(PU_WASH, 0, 15.0f, -2.0f);   /* (knob 1: low, the room as it is; high, it hangs on) */
    {   /* WOBBLE (MORE: deeper; TWIST: slow and seasick) */
        const int md = pu_mod[PU_WOBBLE];
        const float top = (pu_held >> PU_WOBBLE & 1u) ? ((md & PM_TWIST) ? 2.0f : (md & PM_MORE) ? 1.5f : 1.0f) * (0.15f + 0.85f * pkf(PU_WOBBLE, 1)) : 0.0f;   /* (knob 2: how deep) */
        /* (to its depth and no further: it overshot and came back every chunk, the line jumping ~7 samples
         * 2756 times a second: a crusher's grind under every wobble) */
        pu_wob = pu_wob < top ? mm_minf(pu_wob + in * 0.2f, top) : mm_maxf(pu_wob - out * 0.5f, top);
        pu_wob_ph += ((md & PM_TWIST) ? ((md & PM_MORE) ? 0.6f : 0.35f) : (md & PM_MORE) ? 1.6f : 1.1f) *
                     pke(PU_WOBBLE, 0, 8.0f, 3.0f) * 16.0f / SY_SR;   /* (knob 1: how fast) */
    }
    pu_wob_ph -= (float)(int)pu_wob_ph;
    pu_rates();
}

/* what the punches and the dust cost now (% of a block over the plain sound, measured on the FM-1: two
 * voices of MONDAY, each punch held, fm1_load.py --punch; the buffer's half-band is in the plain sound) */
static const float PU_COST[PU_N] = {10.0f, 10.5f, 8.5f, 7.0f, 5.0f, 5.0f, 0.2f, 12.5f, 1.2f, 2.5f, 1.0f, 0.3f};
SY_FAST static float fx_cost(void)
{
    float c = (par[P_DUST] || par[P_CRACKLE] ? 1.0f : 0.0f) + (sw_amt > 0.0f ? 3.0f : 0.0f) +
              (bn_amt > 0.0f || bn_crush > 0.0f || bn_rate > 0.0f ? 2.0f : 0.0f) + (mb_amt > 0.0f ? 2.0f : 0.0f);   /* (the newer three: estimates) */
    int fx;
    if (pu_cur >= 0)                                    /* (the buffer one: still costing while it fades out) */
        c += PU_COST[pu_cur];
    for (fx = 0; fx < PU_N; fx++)                       /* (the others, while held) */
        if (!PU_IS_BUF(fx) && (pu_held >> fx & 1u))
            c += PU_COST[fx];
    return c;
}

/* --------------------------------------------------------------- tape --- */
/* the whole mix through a short line whose length wanders (wow 0.5 Hz, flutter 6.5 Hz), a softer top
 * and saturation, as Tape rises */
#define TP_N 1024u
static float tp_l[TP_N] SY_POOL, tp_r[TP_N] SY_POOL;
static uint32_t tp_w;
static float wow_ph, flut_ph, tp_lpl, tp_lpr;

/* -------------------------------------------------------------- drums --- */
/* A style: a bar of steps (16, or 24: triplets), its fill (every fourth bar), a tempo, a swing, a kit.
 * Tracks are strings, one character a step, spaces ignored; "main|fill". Hits: x accent, o normal,
 * - ghost, . nothing. Bass: 0-9 a b a semitone over the root (+ an octave up), A-L the same sliding
 * into it (^ the octave, sliding), _ held, . let go. */
enum { K_808, K_GABBER, K_SOFT, K_CLUB, K_LOG, K_LOFI, K_NKIT };
enum { PERC_RIM, PERC_COWBELL, PERC_TOM, PERC_SQUEAK };
typedef struct {
    float k_f0, k_f1, k_pdec, k_dec, k_drive;          /* kick: from Hz, to Hz, pitch fall s, decay s, drive */
    float s_tone, s_dec, s_noise;                      /* snare */
    float h_dec, oh_dec;                               /* hats */
    uint8_t perc;
    float p_f, p_dec;
    float b_dec, b_drive, b_glide, b_knock;            /* bass: decay s, drive, glide s, the log drum's knock */
    float crackle;                                     /* a record's surface */
} kit_t;
static const kit_t KITS[K_NKIT] = {
    /* 808: long boomy kick, the bass is the 808 */
    {160.0f, 48.0f, 0.03f, 0.6f, 1.6f, 190.0f, 0.18f, 0.7f, 0.045f, 0.3f, PERC_COWBELL, 560.0f, 0.12f, 1.4f, 2.2f, 0.07f, 0.0f, 0.0f},
    /* gabber: a kick distorted into a scream */
    {260.0f, 55.0f, 0.04f, 0.32f, 9.0f, 220.0f, 0.12f, 0.8f, 0.03f, 0.2f, PERC_RIM, 1700.0f, 0.03f, 0.3f, 4.0f, 0.02f, 0.0f, 0.0f},
    /* soft: brushed, a rim, warm bass */
    {110.0f, 52.0f, 0.02f, 0.28f, 1.1f, 230.0f, 0.12f, 0.45f, 0.03f, 0.22f, PERC_RIM, 1500.0f, 0.04f, 0.5f, 1.2f, 0.04f, 0.0f, 0.0f},
    /* club: tight, punchy, a squeak */
    {190.0f, 50.0f, 0.025f, 0.22f, 2.0f, 210.0f, 0.15f, 0.85f, 0.03f, 0.18f, PERC_SQUEAK, 900.0f, 0.09f, 0.35f, 2.0f, 0.03f, 0.0f, 0.0f},
    /* log: amapiano's log drum is the bass: a knock, a bend, wood */
    {120.0f, 50.0f, 0.02f, 0.3f, 1.3f, 240.0f, 0.1f, 0.5f, 0.025f, 0.15f, PERC_TOM, 220.0f, 0.15f, 0.32f, 1.8f, 0.02f, 1.0f, 0.0f},
    /* lofi: dusty, slow, a record crackling */
    {95.0f, 48.0f, 0.02f, 0.35f, 1.3f, 200.0f, 0.2f, 0.4f, 0.04f, 0.3f, PERC_RIM, 1200.0f, 0.05f, 0.6f, 1.2f, 0.05f, 0.0f, 1.0f},
};

/* each kit's falls and drives as the samples want them: worked out once (sy_init), not a dozen divides and four
 * tanh a sample (the FM-1 divides slowly: with the arp and a punch the band ran blocks late) */
typedef struct {
    float pdec, kdec, sdec2, sdec, hdec, ohdec, pcdec, bdec;   /* (each: 2.3 / SY_SR / the time; pdec 1 / SY_SR / it) */
    float kdrive, bdrive;                                       /* (the drives' make-up: 0.72 / tanh, 1 / tanh) */
} kit_d_t;
static kit_d_t KITD[K_NKIT];
static void kits_derive(void)
{
    int i;
    for (i = 0; i < K_NKIT; i++) {
        const kit_t *k = &KITS[i];
        kit_d_t *d = &KITD[i];
        const float f = 2.3f / SY_SR;
        d->pdec = 1.0f / (SY_SR * k->k_pdec);
        d->kdec = f / k->k_dec;
        d->sdec2 = f / (k->s_dec * 0.5f);
        d->sdec = f / k->s_dec;
        d->hdec = f / k->h_dec;
        d->ohdec = f / k->oh_dec;
        d->pcdec = f / k->p_dec;
        d->bdec = f / k->b_dec;
        d->kdrive = 0.8f / mm_tanhf(k->k_drive) * 0.9f;
        d->bdrive = 1.0f / mm_tanhf(k->b_drive);
    }
}

typedef struct {
    const char *name;
    uint8_t bpm, steps, swing, kit;
    const char *kick, *snare, *clap, *hat, *ohat, *perc, *bass;
} style_t;
#define NOTHING ""
static const style_t STYLES[ST_N] = {
    {"GRIEF DRILL", 142, 24, 0, K_808,
     "x..... ...... ...x.. ......|x..... ...... ...x.. ..x...",
     "...... ...... x..... ......|...... ...... x..... ...x..",
     NOTHING,
     "x..x.. x..x.x x..x.. xxx.x.|x..x.. x..x.. xxxxxx x..x..",
     NOTHING,
     "...... ....-. ...... ......",
     "0_____ ______ .....A ___3__|0_____ __.... A_____ ^_____"},
    {"EMPTY CITY POP", 112, 16, 8, K_SOFT,
     "x... ..x. x... ..x.|x... ..x. x.x. x.x.",
     ".... x... .... x...|.... x... .... x-xx",
     NOTHING,
     "o..- o..- o..- o..-",
     "..x. ..x. ..x. ..x.",
     ".... .... ..-. ....",
     "0.+. ..0. 5.+. .5..|0.+. ..0. 5.5. 7.a."},
    {"GLOOM GABBER", 190, 16, 0, K_GABBER,
     "x... x... x... x...|x... x... x.x. xxxx",
     NOTHING,
     ".... .... .... ....|.... .... .... x.x.",
     "..x. ..x. ..x. ..x.",
     NOTHING, NOTHING, NOTHING},
    {"MISSED PHONK CALL", 130, 16, 12, K_808,
     "x... .... ..x. ....|x... .... ..x. .x..",
     ".... x... .... x...",
     NOTHING,
     "x.x. x.x. x.xx x.x.|xxxx x.x. x.x. xxxx",
     NOTHING,
     "x..x ..x. x..x .x..",
     "0___ ____ ..0_ ____|3___ ____ ..2_ __0_"},
    {"JERSEY CRY CLUB", 140, 16, 0, K_CLUB,
     "x... x..x ..x. x.x.|x... x..x ..x. xxxx",
     NOTHING,
     ".... x... .... x...",
     "..x. ..x. ..x. ..x.",
     NOTHING,
     "...- ...- ...- ...-",
     NOTHING},
    {"HEARTBREAKCORE", 172, 16, 0, K_CLUB,
     "x.x. .... ..x. ....|x.x. ...x .x.. x...",
     ".... x..x .x.. x..x|.x.x x.xx -xxx xxxx",
     NOTHING,
     "xxxx xxxx xxxx xxxx",
     NOTHING,
     ".... ...- .... -...",
     "0... .... 0... ....|0... ..0. 0.0. 0000"},
    {"AMAPIA-NO", 113, 16, 10, K_LOG,
     "x... x... x... x...",
     "..-. ..-. ..x. ..-.",
     NOTHING,
     "o-o- o-o- o-o- o-o-",
     NOTHING,
     NOTHING,
     "..0. .0.. 0.+. ..3.|..0. .0.. 0.^. 5.3."},
    {"COLD FOOTWORK", 160, 16, 0, K_CLUB,
     "x..x ..x. .x.. x..x|x..x ..x. .x.x ..x.",
     NOTHING,
     ".... x... .... x...",
     "x.xx x.xx x.xx x.xx",
     NOTHING,
     "..-. .-.. -..- ....",
     "0..0 ..0. .0.. 0..0"},
    {"DEMBOW OUT", 100, 16, 0, K_CLUB,
     "x... x... x... x...",
     "...x ..x. ...x ..x.|...x ..x. ...x xxxx",
     NOTHING,
     "o.o. o.o. o.o. o.o.",
     NOTHING,
     "..-. ..-. ..-. ..-.",
     NOTHING},
    {"VAPORWEEP", 78, 16, 18, K_LOFI,
     "x... .... x.x. ....",
     ".... x... .... x...",
     NOTHING,
     "o.-. o.-. o.-. o.-.",
     "..x. .... ..x. ....",
     NOTHING,
     "0... ..0. 5... ..7.|0... ..0. 5... 3.2."},
    {"HYPERFLOP", 160, 16, 0, K_808,
     "x... ..x. x... ..x.|x.x. x.x. xxxx xxxx",
     ".... x... .... x...|.... x... x.x. xxxx",
     NOTHING,
     "xxxx xxxx xxxx xxxx",
     NOTHING, NOTHING,
     "0_.. +_.. 5_.. 7_..|0_.. +_.. ^_.. ^___"},
    {"FUNERAL BOSSA", 84, 16, 0, K_SOFT,
     "x..x x..x x..x x..x",
     NOTHING,
     NOTHING,
     "o-o- o-o- o-o- o-o-",
     NOTHING,
     "x..x ..x. ..x. .x..",
     "0..7 ..0. 5..0 ..5.|0..7 ..0. 5..3 ..2."},
    {"OFFICE AMBIVALENT", 64, 16, 0, K_LOFI,
     "x... .... .... ....",
     NOTHING,
     NOTHING,
     ".... .... ..-. ....",
     NOTHING,
     "..-. .... .... -...",
     "0___ ____ ____ ____"},
};
const char *sy_style_name(int s) { return STYLES[s < 0 ? 0 : s >= ST_N ? ST_N - 1 : s].name; }
int sy_style_tempo(int s) { return STYLES[s < 0 ? 0 : s >= ST_N ? ST_N - 1 : s].bpm; }
int sy_style_steps(int s) { return STYLES[s < 0 ? 0 : s >= ST_N ? ST_N - 1 : s].steps; }

/* parsed: per style, per track, main and fill, a byte per step */
enum { TR_KICK, TR_SNARE, TR_CLAP, TR_HAT, TR_OHAT, TR_PERC, TR_BASS, TR_N };
#define MAXSTEP 24
static uint8_t pat[ST_N][TR_N][2][MAXSTEP] SY_POOL;   /* (pool: RAM is the engine's code now) */
char sy_style_step(int s, int track, int fill, int step)
{
    if (s < 0 || s >= ST_N || track < 0 || track >= TR_N || step < 0 || step >= MAXSTEP)
        return '.';
    return (char)pat[s][track][fill ? 1 : 0][step];
}

static void parse_track(const char *s, uint8_t *main_, uint8_t *fill, int steps)
{
    int half = 0, n = 0, k;
    for (k = 0; k < MAXSTEP; k++)
        main_[k] = fill[k] = '.';
    for (; *s; s++) {
        if (*s == ' ')
            continue;
        if (*s == '|') {
            half = 1;
            n = 0;
            continue;
        }
        if (n < steps)
            (half ? fill : main_)[n++] = (uint8_t)*s;
    }
    if (!half)
        for (k = 0; k < MAXSTEP; k++)
            fill[k] = main_[k];
}

/* the length of a track's halves, for the tests: 0 if they fit the style's bar */
int sy_style_check(int s);
int sy_style_check(int s)
{
    const style_t *y = &STYLES[s];
    const char *tr[TR_N] = {y->kick, y->snare, y->clap, y->hat, y->ohat, y->perc, y->bass};
    int t;
    for (t = 0; t < TR_N; t++) {
        const char *p = tr[t];
        int n = 0;
        if (!*p)
            continue;
        for (;; p++) {
            if (*p == ' ')
                continue;
            if (*p == '|' || !*p) {
                if (n != y->steps)
                    return t + 1;
                if (!*p)
                    break;
                n = 0;
                continue;
            }
            n++;
        }
    }
    return 0;
}

typedef struct {
    float ph, f, amp, pe;                              /* phase, freq now, level, pitch envelope */
} osc_t;
static osc_t dk, dsn, dp, db;                          /* kick, snare tone, perc, bass */
static float sn_env, cl_env, cl_t, h_env, oh_env, hp1, hp1x, hp2, hp2x, sn_hp, sn_hpx, cl_bp, crk;
static float b_target, b_glide, b_gate, b_lp;
static uint8_t b_hold;                                  /* ROOT: the note rings on while held */
static uint8_t dr_start;
static uint32_t loop_b0;                                /* the band's bar a pattern came in on: its first bar */
static uint8_t mute, sw_pend, sw_slots, sw_bars;        /* SY_MUTE_*; a pattern waiting for the bar: out << 4 | in, bars */
static void loop_swap(void);
#define abass_on (par[P_BASS] > 0 && par[P_BASSON])
static uint8_t dr_style, dr_pending, dr_step, dr_fired;
static uint32_t dr_bar;
static float dr_t, dr_len, dr_inv, dr_jit;
SY_FAST static void dr_len_set(int steps)                       /* a step's length in samples, at the tempo (and its inverse) */
{
    dr_len = beat_n * 4.0f / (float)steps;
    dr_inv = 1.0f / dr_len;
}

SY_FAST static float hit_vel(uint8_t c) { return c == 'x' ? 1.0f : c == 'o' ? 0.7f : c == '-' ? 0.35f : 0.0f; }
SY_FAST static float hv(uint8_t c) { return hit_vel(c) * (1.0f - pf(P_HUMAN) * 0.35f * rndf()); }   /* Human: uneven hands */

/* The bass is always sad: natural minor. What it is the minor of: held notes that sound minor (a minor
 * third over the lowest, no major third) are their own minor; anything else (a major chord, one note) is
 * taken as a major key, and the bass plays its relative minor, a minor third down: hold C, it plays A
 * minor, every note of it in C major too. In E1..D#2. */
SY_FAST static int bass_root(void)
{
    int i, lo = 128, r, minor = 0, major = 0, n = 0;
    uint8_t held[16];
    if (arp_on)                                          /* the arpeggiator's chord, not the note it is on */
        for (i = 0; i < arp_nh; i++)
            held[n++] = arp_held[i];
    else
        for (i = 0; i < SY_NVOICE; i++)
            if (vc[i].gate)
                held[n++] = vc[i].note;
    for (i = 0; i < n; i++)
        if (held[i] < lo)
            lo = held[i];
    for (i = 0; i < n; i++) {
        const int iv = (held[i] - lo) % 12;
        minor |= iv == 3;
        major |= iv == 4;
    }
    r = lo < 128 ? lo : sy_tel.last_note >= 0 ? sy_tel.last_note : 36;
    if (!(minor && !major))
        r -= 3;                                         /* the relative minor */
    while (r >= 40)
        r -= 12;
    while (r < 28)
        r += 12;
    return r;
}
/* a pattern's step, snapped onto natural minor (0 2 3 5 7 8 10): no bright note gets in */
static const uint8_t MINOR_SNAP[12] = {0, 0, 2, 3, 3, 5, 5, 7, 8, 8, 10, 10};
SY_FAST static int minor_of(int semi) { return semi / 12 * 12 + MINOR_SNAP[semi % 12]; }

/* the lowest note held (the arpeggiator's chord when it is on), -1 none */
SY_FAST static int held_low(void)
{
    int i, lo = 128;
    if (arp_on) {
        for (i = 0; i < arp_nh; i++)
            lo = arp_held[i] < lo ? arp_held[i] : lo;
    } else
        for (i = 0; i < SY_NVOICE; i++)
            if (vc[i].gate && vc[i].note < lo)
                lo = vc[i].note;
    return lo < 128 ? lo : -1;
}
/* the bass on a note (slide: glide into it; hold: it rings on, ROOT's way) */
SY_FAST static void bass_hit(int bn, int slide, int hold)
{
    const kit_t *k = &KITS[STYLES[dr_style].kit];
    const float hz = 8.1757989f * mm_exp2f((float)bn * (1.0f / 12.0f));
    if (mute & SY_MUTE_BASS)                            /* (muted: none) */
        return;
    sy_tel.bass_note = (int16_t)bn;
    b_target = hz;
    if (!slide || b_gate <= 0.0f) {
        db.f = k->b_knock > 0.0f ? hz * 1.5f : hz;      /* the log drum falls into its note */
        db.amp = 1.0f;
        if (b_gate <= 0.0f)
            db.ph = 0.0f;
    }
    b_glide = slide ? 1.0f - mm_expf(-1.0f / (k->b_glide * 1.6f * SY_SR)) : 1.0f - mm_expf(-1.0f / (0.004f * SY_SR));
    if (k->b_knock > 0.0f)
        b_glide = 1.0f - mm_expf(-1.0f / (0.03f * SY_SR));
    b_gate = 1.0f;
    b_hold = (uint8_t)hold;
    sy_tel.bass_n++;
    if (par[P_MIDIOUT] == MO_ALL) {                     /* out on its own channel (a slide: legato, the new one first) */
        const int was = mo_bass, ch = mo_bass_ch;
        mo_bass_ch = (uint8_t)mo_bass_chan();
        if (slide && was >= 0 && was != bn) {
            mo_note(mo_bass_ch, 1, bn, 100);
            mo_note(ch, 0, was, 0);
        } else {
            if (was >= 0)
                mo_note(ch, 0, was, 0);
            mo_note(mo_bass_ch, 1, bn, 100);
        }
        mo_bass = (int8_t)bn;
    }
}
SY_FAST static void mo_drum_hit(int d, float v)              /* a drum out, on 10 (the one before it ends first) */
{
    if (par[P_MIDIOUT] != MO_ALL)
        return;
    if (mo_drum[d])
        mo_note(9, 0, mo_drum[d], 0);
    mo_note(9, 1, MO_DRUM_NOTE[d], clampi((int)(v * 127.0f + 0.5f), 1, 127));
    mo_drum[d] = MO_DRUM_NOTE[d];
}
#if BOARD_SMK37
/* a drum hit by hand (the SMK-37's pads): the band's own voice, as a step would hit it; muted drums don't stop it */
SY_FAST static void drum_hit(int d, float v)
{
    switch (d) {
    case TR_KICK: dk.amp = v; dk.pe = 1.0f; dk.ph = 0.0f; sy_tel.kick_n++; break;
    case TR_SNARE: sn_env = v; dsn.amp = v; dsn.pe = 1.0f; dsn.ph = 0.0f; sy_tel.snare_n++; break;
    case TR_CLAP: cl_env = v; cl_t = 0.0f; sy_tel.snare_n++; break;
    case TR_HAT: h_env = v * 0.8f; oh_env = 0.0f; sy_tel.hat_n++; break;
    case TR_OHAT: oh_env = v * 0.7f; sy_tel.hat_n++; break;
    case TR_PERC: dp.amp = v; dp.pe = 1.0f; dp.ph = 0.0f; sy_tel.perc_n++; break;
    default: return;
    }
    mo_drum_hit(d, v);
}
#endif
SY_FAST static void drum_step(void)
{
    const int fill = (dr_bar & 3u) == 3u;
    uint8_t c;
    float v;
    mo_drums_off();                                     /* (out there: last step's hits end)  */
    if (!(mute & SY_MUTE_DRUMS)) {                      /* (muted: the steps go by, nothing hit) */
        if ((v = hv(pat[dr_style][TR_KICK][fill][dr_step])) > 0.0f) {
            dk.amp = v;
            dk.pe = 1.0f;
            dk.ph = 0.0f;
            sy_tel.kick_n++;
            mo_drum_hit(0, v);
        }
        if ((v = hv(pat[dr_style][TR_SNARE][fill][dr_step])) > 0.0f) {
            sn_env = v;
            dsn.amp = v;
            dsn.pe = 1.0f;
            dsn.ph = 0.0f;
            sy_tel.snare_n++;
            mo_drum_hit(1, v);
        }
        if ((v = hv(pat[dr_style][TR_CLAP][fill][dr_step])) > 0.0f) {
            cl_env = v;
            cl_t = 0.0f;
            sy_tel.snare_n++;
            mo_drum_hit(2, v);
        }
        if ((v = hv(pat[dr_style][TR_HAT][fill][dr_step])) > 0.0f) {
            h_env = v * 0.8f;
            oh_env = 0.0f;                              /* the closed hat chokes the open one */
            sy_tel.hat_n++;
            mo_drum_hit(3, v);
        }
        if ((v = hv(pat[dr_style][TR_OHAT][fill][dr_step])) > 0.0f) {
            oh_env = v * 0.7f;
            sy_tel.hat_n++;
            mo_drum_hit(4, v);
        }
        if ((v = hv(pat[dr_style][TR_PERC][fill][dr_step])) > 0.0f) {
            dp.amp = v;
            dp.pe = 1.0f;
            dp.ph = 0.0f;
            sy_tel.perc_n++;
            mo_drum_hit(5, v);
        }
    }
    c = pat[dr_style][TR_BASS][fill][dr_step];
    if (abass_on && par[P_BSTYLE] != BS_BEAT) {         /* the bass another way: its own steps, not the beat's line */
        const int per8 = STYLES[dr_style].steps / 8u ? (int)(STYLES[dr_style].steps / 8u) : 2, st = dr_step;
        switch (par[P_BSTYLE]) {
        case BS_ROOT: {                                 /* one long note: again only when the chord changes, or a bar on */
            const int root = bass_root();
            if (st == 0 || root != sy_tel.bass_note || b_gate <= 0.0f)
                bass_hit(root, 0, 1);
            break;
        }
        case BS_PULSE: case BS_OCTAVES:                 /* 8ths, short (OCTAVES: every other one up an octave) */
            if (st % per8 == 0)
                bass_hit(bass_root() + (par[P_BSTYLE] == BS_OCTAVES && (st / per8) & 1 ? 12 : 0), 0, 0);
            else if (st % per8 == per8 / 2 || per8 == 1)
                b_gate = 0.0f;
            break;
        default:                                        /* FOLLOW: your lowest note, as it is, on the kicks */
            if (hit_vel(pat[dr_style][TR_KICK][fill][dr_step]) > 0.0f) {
                int n = held_low();
                n = n >= 0 ? n : sy_tel.last_note >= 0 ? sy_tel.last_note : 36;
                while (n >= 40)
                    n -= 12;
                while (n < 28)
                    n += 12;
                bass_hit(n, 0, 0);
            }
            break;
        }
    } else if (abass_on && c != '_') {
        int semi = -1, slide = 0;
        if (c >= '0' && c <= '9')
            semi = c - '0';
        else if (c == 'a' || c == 'b')
            semi = 10 + c - 'a';
        else if (c == '+')
            semi = 12;
        else if (c >= 'A' && c <= 'L')
            semi = c - 'A', slide = 1;
        else if (c == '^')
            semi = 12, slide = 1;
        if (semi >= 0)
            bass_hit(bass_root() + minor_of(semi), slide, 0);
        else if (c == '.') {
            b_gate = 0.0f;
        }
    }
    if (mo_bass >= 0 && b_gate <= 0.0f)                 /* (the bass let go: out there too) */
        mo_bass_off();
}

/* one sample of the drums (and the auto-bass): their mix, mono, and the bass apart */
SY_FAST static inline float drums_sample(float *bass_out)
{
    const kit_t *k = &KITS[STYLES[dr_style].kit];
    const kit_d_t *kd = &KITD[STYLES[dr_style].kit];
    float o = 0.0f, n = rnds(), x;
    const float inv = 1.0f / SY_SR;
    /* kick: a sine falling in pitch, then driven */
    if (dk.amp > 1e-4f) {
        dk.f = k->k_f1 + (k->k_f0 - k->k_f1) * dk.pe;
        dk.pe -= dk.pe * kd->pdec;
        dk.ph += dk.f * inv;
        dk.ph -= (float)(int)dk.ph;
        x = mm_sin_turns(dk.ph) * dk.amp;
        dk.amp -= dk.amp * kd->kdec;
        o += mm_tanhf(x * k->k_drive) * kd->kdrive;
    }
    /* snare: a tone and a hiss */
    if (sn_env > 1e-4f) {
        dsn.ph += k->s_tone * (1.0f + 0.5f * dsn.pe) * inv;
        dsn.ph -= (float)(int)dsn.ph;
        dsn.pe *= 0.997f;
        sn_hp += 0.6f * (n - sn_hpx);
        sn_hpx = n;
        x = mm_sin_turns(dsn.ph) * dsn.amp * (1.0f - k->s_noise) + (n - sn_hp * 0.5f) * k->s_noise * sn_env;
        dsn.amp -= dsn.amp * kd->sdec2;
        sn_env -= sn_env * kd->sdec;
        o += x * 0.5f;
    }
    /* clap: three quick bursts, then the tail */
    if (cl_env > 1e-4f) {
        float e;
        cl_t += inv;
        cl_bp += 0.35f * (n - cl_bp);
        x = n - cl_bp;
        e = cl_t < 0.03f ? (mm_floorf(cl_t * 100.0f) - cl_t * 100.0f + 1.0f) : 1.0f;
        o += x * cl_env * e * 0.45f;
        if (cl_t > 0.03f)
            cl_env -= cl_env * (2.3f / 0.14f / SY_SR);
    }
    /* hats: noise through two high-passes */
    if (h_env > 1e-4f || oh_env > 1e-4f) {
        float h;
        hp1 = 0.8f * (hp1 + n - hp1x);
        hp1x = n;
        hp2 = 0.8f * (hp2 + hp1 - hp2x);
        hp2x = hp1;
        h = hp2 * (h_env + oh_env);
        h_env -= h_env * kd->hdec;
        oh_env -= oh_env * kd->ohdec;
        o += h * 0.32f;
    }
    /* perc */
    if (dp.amp > 1e-4f) {
        switch (k->perc) {
        case PERC_COWBELL:
            dp.ph += k->p_f * inv;
            dp.ph -= (float)(int)dp.ph;
            x = (dp.ph < 0.5f ? 0.5f : -0.5f) + (tri(dp.ph * 1.48f) * 0.4f);
            break;
        case PERC_TOM:
            dp.ph += k->p_f * (1.0f + dp.pe) * inv;
            dp.ph -= (float)(int)dp.ph;
            dp.pe *= 0.9993f;
            x = mm_sin_turns(dp.ph);
            break;
        case PERC_SQUEAK:
            dp.ph += k->p_f * (2.0f - dp.pe) * inv;
            dp.ph -= (float)(int)dp.ph;
            dp.pe *= 0.9995f;
            x = mm_sin_turns(dp.ph) * 0.8f;
            break;
        default:
            dp.ph += k->p_f * inv;
            dp.ph -= (float)(int)dp.ph;
            x = mm_sin_turns(dp.ph) * 0.6f + n * 0.3f * dp.amp;
            break;
        }
        o += x * dp.amp * 0.35f;
        dp.amp -= dp.amp * kd->pcdec;
    }
    /* a record's surface (lofi kits): sparse crackle and a hum of dust */
    if (k->crackle > 0.0f && dr_on) {
        if ((rnd() & 2047u) == 0u)
            crk = rnds() * 0.5f;
        o += crk * 0.2f + n * 0.004f;
        crk *= 0.9f;
    }
    /* the bass: a sine, glided, driven a little, low-passed */
    *bass_out = 0.0f;
    if (db.amp > 1e-4f) {
        db.f += (b_target - db.f) * b_glide;
        db.ph += db.f * inv;
        db.ph -= (float)(int)db.ph;
        x = mm_sin_turns(db.ph) + 0.15f * mm_sin_turns(2.0f * db.ph);
        x = mm_tanhf(x * k->b_drive * db.amp) * kd->bdrive;
        b_lp += 0.25f * (x - b_lp);
        *bass_out = b_lp * 0.7f;
        db.amp -= db.amp * (b_gate > 0.0f ? (b_hold ? 2.3f / 4.0f / SY_SR : kd->bdec) : 2.3f / 0.04f / SY_SR);
    }
    return o;
}

/* CK_LEAD: 24 clocks a beat, always (Start and Stop with the band) */
static float ck_out_t;
SY_FAST static inline void clock_tick(void)
{
    if (par[P_CLOCK] != CK_LEAD)
        return;
    ck_out_t += ck_out_inc;
    if (ck_out_t >= 1.0f) {
        ck_out_t -= 1.0f;
        if (ck_out_t >= 1.0f)
            ck_out_t = 0.0f;
        mo_send(0xF8u, 0, 0);
        sy_tel.clocks_out++;
    }
}
/* CK_FOLLOW: where the clock is (beats since its Start, mod 1024, as of ck_age frames ago); the band
 * follows it a little faster or slower (up to 5%), or, far off (a quarter of a beat), jumps there */
static float ck_beat;
static uint32_t ck_age;
static uint8_t ck_have;
SY_FAST static void drums_to(float beat)                       /* the band, at once at this beat */
{
    const int steps = STYLES[dr_style].steps;
    float b = beat - 1024.0f * (float)(int)(beat * (1.0f / 1024.0f)), st;
    uint32_t bar;
    if (b < 0.0f)
        b += 1024.0f;
    bar = (uint32_t)(b * 0.25f);
    st = (b - 4.0f * (float)bar) * (float)steps * 0.25f;
    dr_bar = bar;
    dr_step = (uint8_t)clampi((int)st, 0, steps - 1);
    dr_len_set(steps);
    dr_t = mm_clampf(st - (float)dr_step, 0.0f, 0.999f) * dr_len;
    dr_fired = dr_t > 0.0f;                             /* (inside a step: that one has gone by) */
}
SY_FAST static void tempo_block(void)                           /* the tempo, for this block's per-sample clocks */
{
    const float b = bpm();
    beat_n = SY_SR * 60.0f / b;
    beat_inv = 1.0f / beat_n;
    ck_out_inc = b * (24.0f / 60.0f / SY_SR);
    arp_len = beat_n / ARP_DIV[par[P_ARPRATE]];
    if (dr_on && !dr_start)
        dr_len_set(STYLES[dr_style].steps);
}
SY_FAST static void clock_follow(uint32_t n)                   /* once a block */
{
    float own, err;
    ck_rate = 1.0f;
    if (ck_bpm <= 0.0f || !ck_have || !dr_on || dr_start || dr_len <= 0.0f) {
        ck_age += n;
        return;
    }
    own = (float)(dr_bar % 256u) * 4.0f + ((float)dr_step + mm_clampf(dr_t * dr_inv, 0.0f, 1.0f)) * 4.0f / (float)STYLES[dr_style].steps;
    err = ck_beat + (float)ck_age * ck_bpm * (1.0f / 60.0f / SY_SR) - own;
    err -= 1024.0f * (float)(int)(err * (1.0f / 1024.0f) + (err < 0.0f ? -0.5f : 0.5f));
    sy_tel.clock_err = err * 60000.0f / ck_bpm;
    if (err > 0.25f || err < -0.25f)
        drums_to(own + err);
    else
        ck_rate = 1.0f + mm_clampf(err, -0.05f, 0.05f);   /* (a beat's error: gone in about a beat) */
    ck_age += n;
}
SY_FAST static void drums_tick(void)                           /* one sample of the sequencer */
{
    if (!dr_on)
        return;
    if (dr_start) {
        dr_start = 0;
        dr_step = 0;
        dr_t = 0.0f;
        dr_fired = 0;
        dr_style = dr_pending;
        pu_grid = 1;                                    /* (the first step: one too) */
        loop_b0 = 0;
        if (sw_pend)
            loop_swap();
        if (par[P_CLOCK] == CK_LEAD) {                  /* (leading: Start, and the first clock with it) */
            mo_send(0xFAu, 0, 0);
            ck_out_t = 1.0f;
        }
        dr_len_set(STYLES[dr_style].steps);
    }
    if (!dr_fired) {
        /* the style's own swing plus Swing (up to 60% of a step late), plus Human's stumble */
        const float sw = ((dr_step & 1u) ? mm_minf((float)STYLES[dr_style].swing + 40.0f * pf(P_SWING), 60.0f) * 0.01f * dr_len : 0.0f) + dr_jit;
        if (dr_t >= sw) {
            dr_fired = 1;
            drum_step();
            if (dr_step == 0u && arp_on)                 /* the arpeggiator starts each bar with them */
                arp_t = arp_t > 0.5f * arp_len ? arp_len : 0.0f;
            sy_tel.step = dr_step;
            sy_tel.bar = (uint8_t)dr_bar;
            sy_tel.steps = STYLES[dr_style].steps;
            sy_tel.style = dr_style;
        }
    }
    dr_t += 1.0f;
    if (dr_t >= dr_len) {
        dr_t -= dr_len;
        dr_fired = 0;
        pu_grid = 1;                                    /* (a punch waiting starts here) */
        dr_jit = rndf() * pf(P_HUMAN) * 0.07f * dr_len;
        if (++dr_step >= STYLES[dr_style].steps) {
            dr_step = 0;
            dr_bar++;
            dr_style = dr_pending;                      /* a new tape waits for the bar */
            if (sw_pend)                                /* so does a new pattern */
                loop_swap();
        }
    }
}

/* --------------------------------------------------------------- loop --- */
/* It runs on the drums' clock (the same bars, swing aside), so what you record lines up with them. */
#define EV_PLAYING 1u                                   /* sounding now (its note off still to come) */
#define EV_FRESH 2u                                     /* just recorded ahead of the playhead: not this pass */
#define EV_HELD 4u                                      /* being recorded: its key still down */
static sy_ev_t loop_ev[SY_LOOP_MAX], loop_undo_ev[SY_LOOP_MAX];
static int loop_n, loop_undo_n, loop_last = -1, loop_sel = -1;
static uint8_t rec_state, cnt_on;
static float cnt_t, click_env, click_ph;
SY_FAST static int loop_ticks(void) { static const int B[3] = {1, 2, 4}; return B[par[P_LOOPBARS]] * SY_TPB; }
SY_FAST static void loop_changed(void)
{
    sy_tel.loop_n = (uint16_t)loop_n;
    sy_tel.loop_ver++;
}
SY_FAST static float loop_now(void)                             /* the playhead, ticks (fractional) */
{
    const float tps = (float)SY_TPB / (float)STYLES[dr_style].steps;
    if (dr_len <= 0.0f)                                 /* (before the drums' first sample) */
        return 0.0f;
    {
    const float inbar = ((float)dr_step + mm_clampf(dr_t * dr_inv, 0.0f, 1.0f)) * tps;
    return (float)((int)((dr_bar - loop_b0) % (uint32_t)(loop_ticks() / SY_TPB)) * SY_TPB) + inbar;
    }
}
SY_FAST static void loop_snapshot(void)
{
    int i;
    for (i = 0; i < loop_n; i++)
        loop_undo_ev[i] = loop_ev[i];
    loop_undo_n = loop_n;
}
SY_FAST static void loop_all_off(void)                          /* everything the loop is sounding, off */
{
    int i;
    for (i = 0; i < loop_n; i++)
        if (loop_ev[i].flags & EV_PLAYING) {
            band_off(loop_ev[i].note);
            loop_ev[i].flags &= (uint8_t)~EV_PLAYING;
        }
}
SY_FAST static void loop_remove(int i)
{
    if (loop_ev[i].flags & EV_PLAYING)
        band_off(loop_ev[i].note);
    loop_ev[i] = loop_ev[--loop_n];
}
SY_FAST static void rec_on(int note, int vel)                   /* a note played while recording: into the loop */
{
    const int lt = loop_ticks();
    float now;
    int q, ahead;
    if (rec_state != 2 || !dr_on || loop_n >= SY_LOOP_MAX)
        return;
    now = loop_now();
    q = ((int)(now / 12.0f + 0.5f) * 12) % lt;          /* to the nearest 1/16 */
    ahead = (float)q > now || now - (float)q > (float)lt * 0.5f;
    loop_ev[loop_n].t = (uint16_t)q;
    loop_ev[loop_n].note = (uint8_t)note;
    loop_ev[loop_n].vel = (uint8_t)vel;
    loop_ev[loop_n].len = 0;
    loop_ev[loop_n].flags = (uint8_t)(EV_HELD | (ahead ? EV_FRESH : 0u));
    loop_n++;
    loop_changed();
}
SY_FAST static void rec_off(int note)                           /* its key up: how long it was held */
{
    const int lt = loop_ticks();
    int i;
    for (i = loop_n - 1; i >= 0; i--)
        if ((loop_ev[i].flags & EV_HELD) && loop_ev[i].note == note) {
            int d = ((int)loop_now() - (int)loop_ev[i].t + lt) % lt;
            d = d < 3 ? 3 : d > 255 ? 255 : d;
            loop_ev[i].len = (uint8_t)d;
            loop_ev[i].flags &= (uint8_t)~EV_HELD;
            loop_changed();
            return;
        }
}
SY_FAST static void rec_end(void)                               /* recording stops: notes still held end here */
{
    int i;
    for (i = 0; i < loop_n; i++)
        if (loop_ev[i].flags & EV_HELD)
            rec_off(loop_ev[i].note);
    rec_state = 0;
    cnt_on = 0;
    sy_tel.rec = 0;
}
SY_FAST static void loop_tick(int p)                            /* one tick of the playhead */
{
    const int lt = loop_ticks();
    int i;
    for (i = 0; i < loop_n; i++) {                       /* ends first, so a note can start where one ends */
        sy_ev_t *e = &loop_ev[i];
        if ((e->flags & EV_PLAYING) && ((int)e->t + (int)e->len) % lt == p) {
            band_off(e->note);
            e->flags &= (uint8_t)~EV_PLAYING;
        }
    }
    for (i = 0; i < loop_n; i++) {
        sy_ev_t *e = &loop_ev[i];
        if ((int)e->t != p || (int)e->t >= lt)
            continue;
        if (e->flags & EV_FRESH) {                       /* recorded a moment ago: you played it already */
            e->flags &= (uint8_t)~EV_FRESH;
            continue;
        }
        if ((e->flags & EV_HELD) || e->len == 0 || (mute & SY_MUTE_LOOP))
            continue;
        if (e->flags & EV_PLAYING)
            band_off(e->note);
        band_on(e->note, e->vel);
        e->flags |= EV_PLAYING;
    }
    sy_tel.loop_pos = (uint16_t)p;
}
SY_FAST static void loop_run(void)                              /* one sample, after the drums' clock */
{
    const int p = (int)loop_now(), lt = loop_ticks();
    int d;
    if (!dr_on || p == loop_last)
        return;
    d = loop_last < 0 ? lt : ((p - loop_last) % lt + lt) % lt;
    if (d > lt / 2 && d < lt)                           /* (a step back, the tempo changed mid-step: wait for it) */
        return;
    if (d > 48 || loop_last < 0) {                      /* (a jump: the band started, the loop changed length) */
        loop_last = p;
        loop_tick(p);
        return;
    }
    while (d-- > 0) {                                   /* (forward, every tick on the way: none missed) */
        loop_last = (loop_last + 1) % lt;
        loop_tick(loop_last);
    }
}
/* the count-in: a bar of clicks, then the band starts and it records */
SY_FAST static void count_run(void)
{
    int b;
    if (!cnt_on)
        return;
    b = (int)(cnt_t * beat_inv);
    if (cnt_t == 0.0f || (int)((cnt_t - 1.0f) * beat_inv) != b) {
        click_env = b == 0 ? 1.0f : 0.6f;               /* (the one is louder) */
        click_ph = 0.0f;
        sy_tel.count = (uint8_t)b;
    }
    cnt_t += 1.0f;
    if (cnt_t >= 4.0f * beat_n) {
        cnt_on = 0;
        dr_on = 1;
        dr_start = 1;
        dr_bar = 0;
        loop_last = -1;
        rec_state = 2;
        sy_tel.rec = 2;
        sy_tel.drums_on = 1;
    }
}
SY_FAST static inline float click_sample(void)
{
    float x;
    if (click_env < 1e-4f)
        return 0.0f;
    click_ph += 1700.0f / SY_SR;
    click_ph -= (float)(int)click_ph;
    x = mm_sin_turns(click_ph) * click_env * 0.35f;
    click_env *= 0.9985f;
    return x;
}
SY_FAST static void loop_swap(void)                             /* the pattern waiting: in, now (the one playing: back to its slot) */
{
    const int out = sw_slots >> 4, in = sw_slots & 15;
    int i, n = 0;
    sw_pend = 0;
    if (rec_state)
        rec_end();
    loop_all_off();
    if (pat_ev && out < SY_PATS) {
        for (i = 0; i < loop_n; i++)
            if (loop_ev[i].len > 0) {
                pat_ev[out][n] = loop_ev[i];
                pat_ev[out][n].flags = 0;
                n++;
            }
        pat_n[out] = (uint16_t)n;
    }
    loop_n = 0;
    if (pat_ev && in < SY_PATS)
        for (i = 0; i < pat_n[in] && i < SY_LOOP_MAX; i++)
            if ((int)pat_ev[in][i].t < SY_TPB * 4 && pat_ev[in][i].len > 0) {
                loop_ev[loop_n] = pat_ev[in][i];
                loop_ev[loop_n].flags = 0;
                loop_n++;
            }
    loop_undo_n = 0;
    par[P_LOOPBARS] = (int16_t)sw_bars;
    loop_b0 = dr_bar;
    loop_last = -1;
    sy_tel.pattern = (uint8_t)in;
    sy_tel.pattern_next = -1;
    loop_changed();
}
SY_FAST static void loop_cmd(const cmd_t *c)
{
    int i;
    switch (c->c) {
    case C_REC:
        if (c->a && !rec_state) {
            loop_snapshot();                             /* (the take can be undone) */
            if (dr_on) {
                rec_state = 2;                           /* playing: at once, on top */
                sy_tel.rec = 2;
            } else {
                rec_state = 1;                           /* stopped: a bar's count-in first */
                cnt_on = 1;
                cnt_t = 0.0f;
                sy_tel.rec = 1;
            }
        } else if (!c->a && rec_state) {
            rec_end();
        }
        break;
    case C_LUNDO:
        loop_all_off();
        for (i = 0; i < loop_undo_n; i++)
            loop_ev[i] = loop_undo_ev[i];
        loop_n = loop_undo_n;
        for (i = 0; i < loop_n; i++)
            loop_ev[i].flags = 0;
        loop_changed();
        break;
    case C_LCLEAR:
        loop_snapshot();
        loop_all_off();
        loop_n = 0;
        loop_sel = -1;
        sy_tel.loop_sel = -1;
        loop_changed();
        break;
    case C_LSTEP: {                                      /* a step: its notes go, or a note comes */
        const int t = c->a * 12;
        int found = 0;
        if (t < 0 || t >= SY_TPB * 4)
            break;
        loop_snapshot();
        for (i = loop_n - 1; i >= 0; i--)
            if ((int)loop_ev[i].t >= t && (int)loop_ev[i].t < t + 12) {
                loop_remove(i);
                found = 1;
            }
        if (!found && loop_n < SY_LOOP_MAX) {
            loop_ev[loop_n].t = (uint16_t)t;
            loop_ev[loop_n].note = (uint8_t)c->b;
            loop_ev[loop_n].vel = 100;
            loop_ev[loop_n].len = 11;
            loop_ev[loop_n].flags = 0;
            loop_n++;
        }
        loop_sel = found ? -1 : c->a;
        sy_tel.loop_sel = (int16_t)loop_sel;
        loop_changed();
        break;
    }
    case C_LNOTE: {                                      /* one note at a step: it goes, or it comes */
        const int t = c->a * 12;
        int found = 0;
        if (t < 0 || t >= SY_TPB * 4)
            break;
        loop_snapshot();
        for (i = loop_n - 1; i >= 0; i--)
            if ((int)loop_ev[i].t >= t && (int)loop_ev[i].t < t + 12 && loop_ev[i].note == c->b) {
                loop_remove(i);
                found = 1;
            }
        if (!found && loop_n < SY_LOOP_MAX) {
            loop_ev[loop_n].t = (uint16_t)t;
            loop_ev[loop_n].note = (uint8_t)c->b;
            loop_ev[loop_n].vel = 100;
            loop_ev[loop_n].len = 11;
            loop_ev[loop_n].flags = 0;
            loop_n++;
        }
        loop_changed();
        break;
    }
    case C_LLEN: {                                       /* that one note: longer, shorter (a 1/16 is 12) */
        const int t = (c->a / 128) * 12, nt = c->a % 128;
        for (i = 0; i < loop_n; i++)
            if ((int)loop_ev[i].t >= t && (int)loop_ev[i].t < t + 12 && loop_ev[i].note == nt)
                loop_ev[i].len = (uint8_t)clampi(loop_ev[i].len + c->b * 3, 3, 255);
        loop_changed();
        break;
    }
    case C_LSEL:
        loop_sel = c->a < 0 || c->a >= SY_TPB * 4 / 12 ? -1 : c->a;
        sy_tel.loop_sel = (int16_t)loop_sel;
        break;
    case C_LNUDGE:                                       /* the chosen step's notes, or all of them: pitch, length, velocity */
        for (i = 0; i < loop_n; i++)
            if (loop_sel < 0 || ((int)loop_ev[i].t >= loop_sel * 12 && (int)loop_ev[i].t < loop_sel * 12 + 12)) {
                sy_ev_t *e = &loop_ev[i];
                if (c->a == 0 && (e->flags & EV_PLAYING)) {   /* (a sounding note, retuned: let go first) */
                    band_off(e->note);
                    e->flags &= (uint8_t)~EV_PLAYING;
                }
                if (c->a == 0)
                    e->note = (uint8_t)clampi(e->note + c->b, 0, 127);
                else if (c->a == 1)
                    e->len = (uint8_t)clampi(e->len + c->b * 3, 3, 255);
                else
                    e->vel = (uint8_t)clampi(e->vel + c->b * 4, 1, 127);
            }
        loop_changed();
        break;
    case C_LLOAD:
        loop_all_off();
        loop_n = 0;
        for (i = 0; i < c->a && load_src; i++)
            if ((int)load_src[i].t < SY_TPB * 4 && load_src[i].len > 0) {
                loop_ev[loop_n] = load_src[i];
                loop_ev[loop_n].flags = 0;
                loop_n++;
            }
        loop_undo_n = 0;
        loop_changed();
        break;
    }
}
/* the blocks begun and ended: a copy made while none ran (the same before and after) is whole */
static volatile uint32_t rend_a, rend_b;
int sy_loop_copy(sy_ev_t *dst, int max)
{
    int i, n = 0, tries;
    for (tries = 0; tries < 8; tries++) {               /* (a block ran meanwhile, recording or editing: again) */
        const uint32_t a = rend_a;
        BARRIER();
        if (a != rend_b)
            continue;
        for (i = n = 0; i < loop_n && n < max; i++)
            if (loop_ev[i].len > 0) {
                dst[n] = loop_ev[i];
                dst[n].flags = 0;
                n++;
            }
        BARRIER();
        if (rend_a == a && rend_b == a)
            break;
    }
    return n;
}
const sy_ev_t *sy_loop_events(int *n)
{
    *n = loop_n;
    return loop_ev;
}

/* ------------------------------------------------------------ commands --- */
SY_FAST static void panic(void)                                 /* everything quiet, at once */
{
    int i;
    if (dr_on && par[P_CLOCK] == CK_LEAD)
        mo_send(0xFCu, 0, 0);
    pu_held = pu_wait = pu_short = 0;
    mono_n = 0;
    for (i = 0; i < SY_NVOICE; i++) {
        vc[i].gate = 0;
        vc[i].stage = ST_OFF;
        vc[i].env = 0.0f;
    }
    dr_on = 0;
    db.amp = dk.amp = dp.amp = 0.0f;
    sn_env = cl_env = h_env = oh_env = 0.0f;
    sy_tel.drums_on = 0;
    rec_state = 0;
    cnt_on = 0;
    sy_tel.rec = 0;
    for (i = 0; i < loop_n; i++)
        loop_ev[i].flags = 0;
    arp_cur = -1;
    arp_nh = 0;
    sus_on = 0;
    sy_tel.sustain = 0;
    for (i = 0; i < 128; i++)
        sus_note[i] = key_held[i] = 0;
    mo_all_off();
}
SY_FAST static void key_off(int n)                              /* a key let go (or the pedal up after it) */
{
    key_held[n] = 0;
    if (arp_on)
        arp_remove(n);
    else {
        note_off(n);
        rec_off(n);
    }
}
SY_FAST static void drain(void)
{
    if (panic_pend) {                                   /* (left over from a full queue) */
        panic_pend = 0;
        panic();
    }
    while (q_r != q_w) {
        cmd_t c = q[q_r % QN];
        BARRIER();
        q_r++;
        switch (c.c) {
        case C_SET:
            if (c.a >= 0 && c.a < P_NPARAMS) {
                const sy_param_t *p = &PARAMS[c.a];
                par[c.a] = (int16_t)clampi(c.b, p->lo, p->hi);
                if (c.a == P_STYLE)
                    dr_pending = (uint8_t)par[P_STYLE];
                if (c.a == P_MIDIOUT || c.a == P_MIDICH)  /* (out there: nothing left hanging) */
                    mo_all_off();
                if (c.a == P_SIZE || c.a == P_RTONE)
                    {   /* (room_size stays in XIP, sy_init's too: from RAM, through a pointer) */
                        void (*volatile rs)(float) = room_size;
                        rs(pf(P_SIZE));
                    }
                if (c.a == P_VMODE) {                   /* (another way of taking voices: what sounds lets go) */
                    int i;
                    for (i = 0; i < SY_NVOICE; i++)
                        if (vc[i].gate) {
                            vc[i].gate = 0;
                            vc[i].stage = ST_REL;
                        }
                    mono_n = 0;
                }
            }
            break;
        case C_ON:
            sus_note[c.a] = 0;                          /* (again while the pedal kept it: a new note) */
            key_held[c.a] = 1;
            if (arp_on) {
                arp_vel = (uint8_t)c.b;
                arp_add(c.a);
                sy_tel.last_note = c.a;
            } else {
                note_on(c.a, c.b);
                rec_on(c.a, c.b);
            }
            break;
        case C_OFF:
            if (sus_on) {                               /* (the pedal keeps it until it is up) */
                sus_note[c.a] = 1;
                break;
            }
            key_off(c.a);
            break;
        case C_SUS:
            sus_on = (uint8_t)c.a;
            sy_tel.sustain = sus_on;
            if (!sus_on) {
                int k;
                for (k = 0; k < 128; k++)
                    if (sus_note[k]) {
                        sus_note[k] = 0;
                        key_off(k);
                    }
            }
            break;
        case C_PRESS: press_to = (float)c.a * (1.0f / 127.0f); break;
        case C_CKBPM:
            ck_bpm = (float)c.a * 0.01f;
            sy_tel.ext_bpm = (uint16_t)(c.a / 10);
            if (!c.a)
                ck_have = 0;
            break;
        case C_CKPOS:
            ck_beat = (float)c.a + (float)c.b * 0.0001f;
            ck_age = 0;
            ck_have = 1;
            break;
        case C_CKSTART:                                 /* the clock's Start: from the top, now */
            dr_on = 1;
            dr_start = 1;
            dr_bar = 0;
            loop_last = -1;
            ck_beat = 0.0f;
            ck_age = 0;
            ck_have = 1;
            sy_tel.drums_on = 1;
            break;
        case C_BEND: bend_c = (float)c.a * (200.0f / 8192.0f); break;
        case C_MOD: mod_amt = (float)c.a * (0.5f / 127.0f); break;
        case C_DRUMS:
            if (c.a && !dr_on) {
                dr_on = 1;
                dr_start = 1;
                dr_bar = 0;
                loop_last = -1;
            } else if (!c.a) {
                if (dr_on && par[P_CLOCK] == CK_LEAD)
                    mo_send(0xFCu, 0, 0);
                dr_on = 0;
                b_gate = 0.0f;
                mo_bass_off();
                mo_drums_off();
                if (rec_state)
                    rec_end();
                loop_all_off();
            }
            sy_tel.drums_on = dr_on;
            break;
        case C_REC: case C_LUNDO: case C_LCLEAR: case C_LSTEP: case C_LNUDGE: case C_LLOAD: case C_LSEL: case C_LNOTE: case C_LLEN:
            loop_cmd(&c);
            break;
        case C_LSWAP:                                   /* a pattern: on the next bar (stopped: now) */
            sw_slots = (uint8_t)c.a;
            sw_bars = (uint8_t)c.b;
            sw_pend = 1;
            sy_tel.pattern_next = (int8_t)(c.a & 15);
            if (!dr_on)
                loop_swap();
            break;
        case C_MUTE:
            if ((c.a & ~mute & SY_MUTE_LOOP))
                loop_all_off();
            if ((c.a & ~mute & SY_MUTE_BASS)) {
                b_gate = 0.0f;
                mo_bass_off();
            }
            mute = (uint8_t)c.a;
            sy_tel.mute = mute;
            break;
        case C_ARP: arp_set(c.a); break;
#if BOARD_SMK37
        case C_HIT: drum_hit(c.a, (float)c.b * (1.0f / 127.0f)); break;
#endif
        case C_PUNCH:
            pu_press(c.a, c.b);
            break;
        case C_PUNCHK:
            pu_k[c.a / PU_KN][c.a % PU_KN] = (uint8_t)c.b;
            break;
        case C_PANIC:
            panic();
            break;
        }
    }
    if (off_any) {                                      /* (the note-offs a full queue left aside: after what came before them) */
        int k;
        off_any = 0;
        for (k = 0; k < 128; k++)
            if (off_pend[k]) {
                off_pend[k] = 0;
                note_off(k);
            }
    }
}

/* ------------------------------------------------------------- render --- */
#define BLK 256u
static float bl[BLK] SY_POOL, br[BLK] SY_POOL;
static float lim_g = 1.0f;

/* ------------------------------------------------- swirl, burn, mumble --- */
/* Three more effects on the voices (after the copies, before the mixer: the band stays clean), each nothing
 * and costing nothing at 0. Their rates are worked out once a 16-frame chunk.
 *   SWIRL   a phaser: four all-pass stages a side, swept by its own slow LFO (the two sides apart), fed back;
 *           Feedback past 60 it turns into a flanger: a short line (0.4 .. 6 ms) swept the same way
 *   BURN    a fuzz AFTER the filter (Drive is before it, Fry is the whole voice squashed): a hard asymmetric
 *           clip with its own tone; then fewer bits (Crush) and a lower sample rate (Rate), which stay on
 *   MUMBLE  a resonant low-pass over it all that moves: with the beat (a pattern of sixteenths), with a
 *           slow LFO (a bar long), or with the playing (each note opens it: a wah) */
#define SWL_N 512u
static float swl_buf[SWL_N] SY_POOL;
static uint32_t swl_w;
static float sw_ph, sw_a[2], sw_z[2][4], sw_fbz[2], sw_fb, sw_fl, sw_back[2];
static float bn_ein, bn_eout, bn_mg = 1.0f;             /* (BURN, as the fry: in and out evened) */
static float bn_g = 1.0f, bn_comp = 1.0f, bn_hard, bn_lp = 1.0f, bn_z[2], bn_dc[2], bn_q = 4096.0f, bn_iq, bn_hold = 1.0f, bn_cnt, bn_s[2];
static float mb_a1, mb_a2, mb_a3, mb_k = 1.0f, mb_s1[2], mb_s2[2], mb_u, mb_env, mb_ph;
SY_FAST static void fxn_chunk(const mods_t *md, float bite)
{
    sw_amt = mm_clampf(pf(P_SWIRL) + md->swirl, 0.0f, 1.0f);
    bn_amt = mm_clampf(pf(P_BURN) * (1.0f - bite_soft) + md->burn + bite * 0.85f, 0.0f, 1.0f);
    bn_crush = pf(P_BNCRUSH);
    bn_rate = pf(P_BNRATE);
    mb_amt = mm_clampf(pf(P_MUMBLE) + md->mumble, 0.0f, 1.0f);
    if (sw_amt > 0.0f) {
        const float dep = pf(P_SWDEPTH), fb = pf(P_SWFB);
        int c;
        sw_ph += 0.05f * mm_exp2f(pf(P_SWRATE) * 7.0f) * 16.0f / SY_SR;   /* 0.05 .. 6 Hz */
        sw_ph -= (float)(int)sw_ph;
        sw_fl = fb > 0.6f ? (fb - 0.6f) * 2.5f : 0.0f;                    /* (how much of it is the flanger) */
        sw_fb = mm_minf(fb * 1.45f, 0.87f);
        for (c = 0; c < 2; c++) {
            const float u = 0.5f + 0.5f * mm_sin_turns(sw_ph + (float)c * 0.25f);   /* (0 .. 1, the sides a quarter apart) */
            const float hz = 220.0f * mm_exp2f((0.5f + (u - 0.5f) * dep) * 4.5f), t = mm_tanf(MM_PI * hz / SY_SR);
            sw_a[c] = (1.0f - t) / (1.0f + t);
            sw_back[c] = 18.0f + (0.5f + (u - 0.5f) * dep) * 250.0f;
        }
    }
    if (bn_amt > 0.0f || bn_crush > 0.0f || bn_rate > 0.0f) {
        const float b = bn_amt, tone = pf(P_BNTONE) + (1.0f - pf(P_BNTONE)) * bite * 0.6f;   /* (BITE's burn: bright) */
        bn_g = 1.0f + 30.0f * b * b;
        bn_hard = b;
        {   /* (level matched, as the fry: what a typical level, 0.12, comes out at is what it goes back to) */
            const float lim = 1.5f - 0.7f * b;
            float y0 = mm_clampf(0.2f * b, -lim, lim), y1 = mm_clampf(0.12f * bn_g + 0.2f * b, -lim, lim);
            y0 -= y0 * y0 * y0 * (4.0f / 27.0f);
            y1 -= y1 * y1 * y1 * (4.0f / 27.0f);
            bn_comp = 0.12f / mm_maxf(y1 - y0, 0.02f);
        }
        bn_lp = b > 0.0f ? 0.05f + 0.95f * tone * mm_sqrtf(tone) : 1.0f;
        bn_q = mm_exp2f(11.0f - 9.0f * bn_crush);                         /* 11 bits .. 2 */
        bn_iq = 1.0f / bn_q;
        bn_hold = 1.0f + bn_rate * bn_rate * 44.0f;                       /* 44.1 kHz .. 1 kHz */
        if (bn_amt > 0.0f && bn_ein > 1e-7f && bn_eout > 1e-9f)
            bn_mg += (mm_clampf(mm_sqrtf(bn_ein / bn_eout), 0.25f, 4.0f) - bn_mg) * 0.01f;
    }
    bn_ein = bn_eout = 0.0f;
    if (mb_amt > 0.0f) {
        static const float PAT[8] = {0.15f, 0.9f, 0.45f, 1.0f, 0.3f, 0.75f, 0.05f, 0.6f};
        float u, g;
        mb_ph += 16.0f * 4.0f * beat_inv;                                 /* sixteenths (the band's tempo) */
        if (mb_ph >= 16.0f)
            mb_ph -= 16.0f;
        switch (par[P_MBWAY]) {
        case MB_BEAT: u = PAT[(dr_on ? (uint32_t)dr_step : (uint32_t)mb_ph) & 7u]; break;
        case MB_LFO: u = 0.5f - 0.5f * mm_sin_turns(mb_ph * (1.0f / 16.0f) + 0.25f); break;
        default: u = mm_minf(mb_env * 3.0f, 1.0f); break;                 /* (the playing: its level, a moment ago) */
        }
        mb_u += (u - mb_u) * (par[P_MBWAY] == MB_BEAT ? 0.25f : 0.12f);   /* (a step: there in a few ms, no click) */
        g = mm_tanf(MM_PI * mm_minf(160.0f * mm_exp2f(mb_u * pf(P_MBRANGE) * 6.5f), 16000.0f) / SY_SR);
        mb_k = 2.0f - 1.9f * pf(P_MBRESO);
        mb_a1 = 1.0f / (1.0f + g * (g + mb_k));
        mb_a2 = g * mb_a1;
        mb_a3 = g * mb_a2;
    }
}
SY_FAST static inline void fxn(float *l, float *r)
{
    float x[2] = {*l, *r};
    int c, i;
    if (bn_amt > 0.0f || bn_crush > 0.0f || bn_rate > 0.0f) {
        if (bn_amt > 0.0f) {
            bn_ein += x[0] * x[0] + x[1] * x[1];
            for (c = 0; c < 2; c++) {
                float y = x[c] * bn_g + 0.2f * bn_hard;                   /* (lopsided: even harmonics too) */
                const float lim = 1.5f - 0.7f * bn_hard;                  /* (harder: it clips sooner, squarer) */
                y = y > lim ? lim : y < -lim ? -lim : y;
                y -= y * y * y * (4.0f / 27.0f);                          /* (a cubic knee: no divide) */
                bn_dc[c] += 0.002f * (y - bn_dc[c]);                      /* (the lopsidedness's DC: out) */
                y = (y - bn_dc[c]) * bn_comp;
                bn_z[c] += bn_lp * (y - bn_z[c]);
                x[c] += (bn_z[c] - x[c]) * mm_minf(bn_amt * 4.0f, 1.0f);  /* (the first quarter: it comes in) */
                bn_eout += x[c] * x[c];
                x[c] *= bn_mg;
            }
        }
        if (bn_crush > 0.0f || bn_rate > 0.0f) {
            if ((bn_cnt += 1.0f) >= bn_hold) {
                bn_cnt -= bn_hold;
                bn_s[0] = mm_floorf(x[0] * bn_q + 0.5f) * bn_iq;
                bn_s[1] = mm_floorf(x[1] * bn_q + 0.5f) * bn_iq;
            }
            x[0] = bn_s[0];
            x[1] = bn_s[1];
        }
    }
    if (mb_amt > 0.0f) {
        const float a = mm_fabsf(x[0]) + mm_fabsf(x[1]);
        mb_env += (a > mb_env ? 0.02f : 0.0004f) * (a - mb_env);
        for (c = 0; c < 2; c++) {
            const float v3 = x[c] - mb_s2[c], v1 = mb_a1 * mb_s1[c] + mb_a2 * v3, v2 = mb_s2[c] + mb_a2 * mb_s1[c] + mb_a3 * v3;
            mb_s1[c] = 2.0f * v1 - mb_s1[c];
            mb_s2[c] = 2.0f * v2 - mb_s2[c];
            x[c] += (v2 - x[c]) * mb_amt;
        }
    }
    if (sw_amt > 0.0f) {
        swl_buf[swl_w] = (x[0] + x[1]) * 0.5f + sw_fl * sw_fb * 0.6f * (sw_fbz[0] + sw_fbz[1]) * 0.5f;
        for (c = 0; c < 2; c++) {
            float y = x[c] * (1.0f - 0.5f * sw_fb) + sw_fbz[c] * sw_fb * (1.0f - sw_fl), wet;   /* (fed back: the way in turned down as much) */
            for (i = 0; i < 4; i++) {
                const float o = sw_a[c] * y + sw_z[c][i];
                sw_z[c][i] = y - sw_a[c] * o;
                y = o;
            }
            wet = y;
            if (sw_fl > 0.0f) {                                           /* the flanger: the line, swept */
                const uint32_t ib = (uint32_t)sw_back[c], i1 = (swl_w - ib) & (SWL_N - 1u), i2 = (i1 - 1u) & (SWL_N - 1u);
                const float f = sw_back[c] - (float)ib, d = swl_buf[i1] + (swl_buf[i2] - swl_buf[i1]) * f;
                wet += (d - wet) * sw_fl;
            }
            sw_fbz[c] = wet;
            x[c] += (wet - x[c]) * 0.5f * sw_amt;
        }
        swl_w = (swl_w + 1u) & (SWL_N - 1u);
    }
    *l = x[0];
    *r = x[1];
}

/* power-on: up from silence, slowly (a curve: the first second barely there) */
static float wake = 1.0f, wake_step;
void sy_fade_in(uint32_t ms)
{
    wake = 0.0f;
    wake_step = ms ? 1.0f / ((float)ms * 0.001f * SY_SR) : 1.0f;
}
SY_FAST static float wake_gain(uint32_t n)
{
    if (wake >= 1.0f)
        return 1.0f;
    wake = mm_minf(wake + wake_step * (float)n, 1.0f);
    return wake * wake * wake;
}
SY_FAST void sy_render(int32_t *out, uint32_t n, uint32_t gain_q12)
{
    uint32_t j0, j;
    float lfo, lfo_b, peak = 0.0f, gr_min = 1.0f, busy = 0.0f, lv[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    float chorus_amt, dsend, rsend;
    mods_t md = MODS_NONE;
    static float was_ch, was_dl, was_rv;                 /* last block's effect amounts: this one glides from them */
    rend_a++;                                           /* (sy_loop_copy: a block is running) */
    float to_ch, to_dl, to_rv;
    const float synth_g = pf(P_SYNTH) * 1.25f;
    const float tape = pf(P_TAPE), drum_g = pf(P_DRUMS) * 0.5f, bass_g = pf(P_BASS) * 0.55f;
    const float vol = pf(P_VOLUME) * pf(P_VOLUME) * 1.6f * (float)gain_q12 * (1.0f / 4096.0f) * wake_gain(n);
    const float tp_sat = 1.0f + tape * 1.8f, tp_comp = 1.0f / mm_tanhf(tp_sat), tp_lp = 0.95f - 0.6f * tape;
    float crackle = pf(P_CRACKLE), dusty, du_lp, du_hp;
    const float ch_hz = 0.37f * mm_exp2f(5.0f * (pf(P_CHRATE) - 0.3f)), ch_dep = pf(P_CHDEPTH) * 2.0f,
                ch_narrow = 0.5f * (1.0f - pf(P_CHWIDTH));
    drain();
    if (n > BLK)
        n = BLK;
    tempo_block();                                      /* (before the clock's jump, which reads it, and after its nudge) */
    clock_follow(n);
    tempo_block();
    lfo = lfo_tick(&lfo1, P_LFORATE, P_LFOSHAPE, n);
    lfo_b = lfo_tick(&lfo2, P_LFO2RATE, P_LFO2SHAPE, n);
    sy_tel.lfo = lfo;
    sy_tel.lfo_phase = lfo1.ph;
    sy_tel.lfo2 = lfo_b;
    sy_tel.lfo2_phase = lfo2.ph;
    /* The macros (HOME): each takes the whole sound from one end to the other, 50 the sound as it is made.
     * They add to what the knobs and the LFOs do; the knobs' own settings stay where they are.
     *   EYES    shut and muffled .. wide open: a low-pass from nearly closed, through where the sound has it, to
     *           all the way open (the other kinds: two octaves each way; a high-pass the other way round, so
     *           open is still more of it), the filter's envelope, some resonance
     *   BITE    soft and round .. wrecked. Up: the push into the filter, the fry, the burn after it, a harder
     *           attack, a brighter edge; taken back in level, so it is dirtier, not louder. Down: all of that
     *           gone, and the edges taken off: a darker, gentler filter, no resonance, the shadow's FM, ring
     *           and sync tamed, the top rolled off, a slower attack
     *   NERVES  frozen .. wild. Up: the LFOs' depth and speed, the Sigh's sweep, and a restlessness of its own
     *           (the wave's position, the filter, the tables, the pitch) for sounds whose LFOs do nothing.
     *           Down: nothing moves: the LFOs and the Sigh's sweep fade out, the detune closes, the drift stops
     *   ROOM    bone dry .. drowned: the room, the echoes and their feedback, the copies */
    const float me = (float)(par[P_MEYES] - 50) * 0.02f, mb = (float)(par[P_MBITE] - 50) * 0.02f;
    const float mn = (float)(par[P_MNERVE] - 50) * 0.02f, mr = (float)(par[P_MROOM] - 50) * 0.02f;
    const float mbu = mb > 0.0f ? mb : 0.0f, mnu = mn > 0.0f ? mn : 0.0f, mru = mr > 0.0f ? mr : 0.0f;
    const float nk = mn < 0.0f ? 1.0f + mn : 1.0f;      /* (below the middle: everything that moves, less) */
    const float mbd = mb < 0.0f ? -mb : 0.0f;           /* (BITE below the middle: how soft) */
    const float d1 = pf(P_LFODEPTH), d2 = pf(P_LFO2DEPTH);
    mac_rate = mn * 1.5f;
    mac_fry = mbu * 0.6f;
    mac_fryk = mb < 0.0f ? 1.0f + mb : 1.0f;
    mac_fb = mru * 0.25f;
    lfo_into(&md, lfo, d1 * nk + mnu * 0.7f * (1.0f - d1), P_LFODEST);   /* both LFOs, wherever they go: the voices and the effects */
    lfo_into(&md, lfo_b, d2 * nk + mnu * 0.7f * (1.0f - d2), P_LFO2DEST);
    {
        const float c = pf(P_CUTOFF) * 9.3f;            /* (the cutoff's octaves over 30 Hz) */
        const int ft = par[P_FTYPE];
        /* EYES on a low-pass: the cutoff from ~250 Hz (no lower: shut is muffled, not gone) to all the way open;
         * on the other kinds their cutoff +-2 octaves, the same way (up: brighter, a high-pass thinner), and a
         * tilt on the voices after them (below), as their cutoff alone may darken (a band moving past the
         * sound) or say a vowel. What closing takes in level is given back, most of it. */
        const float eo = ft == FT_LOW ? (me < 0.0f ? me * mm_maxf(c - 3.0f, 0.0f) : me * (9.3f - c)) : me * (ft == FT_HIGH ? 2.0f : 1.0f);
        md.cut += eo + mbu * 1.5f - mbd * 1.6f;         /* (BITE: a brighter edge; down: a duller one) */
        md.vol *= mm_exp2f(mm_clampf(-eo * (eo < 0.0f ? 0.32f : 0.08f), -1.0f, 1.6f));
        eyes_tilt = mm_clampf((ft == FT_LOW ? (me > 0.0f ? me * 0.7f : 0.0f) : me) + mbu * 0.5f - mbd * 0.7f, -1.0f, 1.0f);   /* (a low-pass already open: brighter still) */
        md.vol *= 1.0f + mbd * 0.2f;                    /* (BITE down: what the softer edges take, back) */
        md.vol *= 1.0f / (1.0f + 0.15f * mbu);          /* (BITE: what the push adds in level, back out; the fry and the burn even themselves) */
    }
    md.reso = (me > 0.0f ? me : 0.0f) * 0.25f - mbd * pf(P_RESO) * 0.8f;
    md.envk = mm_maxf(1.0f + me * 0.6f + mbu * 0.5f - mbd * 0.6f, 0.0f);
    bite_soft = mbd;                                    /* (the shadow's FM, ring and sync: tamed, in the voices) */
    nerve_still = mn < 0.0f ? -mn : 0.0f;               /* (the drift: stilled, in the voices) */
    md.detune -= (mn < 0.0f ? -mn : 0.0f) * pf(P_DETUNE) * 0.9f;   /* (NERVES down: the detune closes) */
    md.drv = mbu * 0.9f;
    md.drvk = mb < 0.0f ? 1.0f + mb : 1.0f;
    md.attk = mb < 0.0f ? 1.0f / (1.0f - mb * 3.0f) : 1.0f + mb * 5.0f;
    md.swk = nk;
    md.swadd = mnu * (par[P_MWAVE] < 0 ? -0.45f : 0.45f);
    if (mnu > 0.0f) {                                   /* its own restlessness: two slow wanders and a shiver */
        static float na, nb, nc;
        na += (0.23f + 2.2f * mnu) * (float)n / SY_SR;
        nb += (0.61f + 1.3f * mnu) * (float)n / SY_SR;
        nc += 5.7f * (float)n / SY_SR;
        na -= (float)(int)na;
        nb -= (float)(int)nb;
        nc -= (float)(int)nc;
        md.pos += mnu * 0.3f * mm_sin_turns(na);
        md.cut += mnu * 1.3f * mm_sin_turns(nb * 0.5f + na);   /* (the filter wanders, another way) */
        md.pitch += mnu * mnu * 14.0f * mm_sin_turns(nc);
        if (mnu > 0.5f) {                               /* (the top half: across the tables too) */
            md.table += (mnu - 0.5f) * 3.0f * mm_sin_turns(nb);
            md.scanning = 1;
        }
    }
    press += (press_to - press) * 0.25f;                 /* aftertouch (smoothed over a few blocks): what it moves */
    sy_tel.press = press;
    if (press > 0.002f)
        switch (par[P_PRESS]) {
        case AT_VIBRATO:
            vib_ph += 5.5f * (float)n / SY_SR;
            vib_ph -= (float)(int)vib_ph;
            md.pitch += press * 40.0f * mm_sin_turns(vib_ph);
            break;
        case AT_FILTER: md.cut += press * 2.5f; break;
        case AT_WAVE: md.pos += press * 0.5f; break;
        case AT_LFO:
            lfo_into(&md, lfo, press * 0.6f, P_LFODEST);
            lfo_into(&md, lfo_b, press * 0.6f, P_LFO2DEST);
            break;
        default: break;
        }
    {
        const float rk = mr < 0.0f ? 1.0f + mr : 1.0f;  /* (ROOM down: all of it less, to none) */
        md.copies = (pf(P_CHORUS) + md.copies) * rk * (1.0f - nerve_still) + mru * 0.3f - pf(P_CHORUS);   /* (NERVES down: the copies still too) */
        md.echo = (pf(P_DELAY) + md.echo) * rk + mru * 0.55f - pf(P_DELAY);
        md.verb = (pf(P_REVERB) + md.verb) * rk + mru * 0.85f - pf(P_REVERB);
    }
    to_ch = mm_clampf(pf(P_CHORUS) + md.copies, 0.0f, 1.0f);
    to_dl = mm_clampf(pf(P_DELAY) + md.echo, 0.0f, 1.0f) * 0.8f;
    tear_want = echo_len();                             /* (the tempo's echo) */
    to_rv = mm_clampf(pf(P_REVERB) + md.verb, 0.0f, 1.0f) * 0.6f;
    dusty = mm_clampf(pf(P_DUST) + md.dust, 0.0f, 1.0f);
    du_lp = 0.94f - 0.55f * dusty;
    du_hp = 0.0014f + 0.024f * dusty;
    for (j = 0; j < n; j++)
        bl[j] = br[j] = 0.0f;
    render_voices(bl, br, n, &md);
    for (j = 0; j < n; j++) {                           /* the voices' lows (under ~150 Hz) in the middle: a bass stays whole on one speaker */
        static float side_lo;
        const float mid = 0.5f * (bl[j] + br[j]), side = 0.5f * (bl[j] - br[j]);
        side_lo += 0.021f * (side - side_lo);
        bl[j] = mid + side - side_lo;
        br[j] = mid - side + side_lo;
    }
    if (eyes_tilt != 0.0f) {                            /* (a shelf over ~900 Hz up to +12 dB; or a low-pass down to ~500 Hz) */
        const float up = eyes_tilt > 0.0f ? eyes_tilt * 3.0f : 0.0f, k = eyes_tilt > 0.0f ? 0.12f : 0.07f + 0.25f * (1.0f + eyes_tilt);
        const float dn = eyes_tilt < 0.0f ? -eyes_tilt : 0.0f, back = 1.0f / (1.0f + up * 0.35f);
        for (j = 0; j < n; j++) {
            et_z[0] += k * (bl[j] - et_z[0]);
            et_z[1] += k * (br[j] - et_z[1]);
            bl[j] = (bl[j] + up * (bl[j] - et_z[0]) - dn * (bl[j] - et_z[0])) * back;
            br[j] = (br[j] + up * (br[j] - et_z[1]) - dn * (br[j] - et_z[1])) * back;
        }
    }
    for (j = 0; j < SY_SCOPE; j++) {                    /* the voices alone: the blob's outline */
        uint32_t s = j * n / SY_SCOPE;
        sy_tel.scope[j] = (bl[s] + br[s]) * 1.5f;
    }
    for (j0 = 0; j0 < n; j0 += 16u) {
        float d[4];
        {
            const float k = (float)(j0 + 16u) / (float)n;
            chorus_amt = was_ch + (to_ch - was_ch) * k;
            dsend = was_dl + (to_dl - was_dl) * k;
            rsend = was_rv + (to_rv - was_rv) * k;
        }
        ch_ph += ch_hz * 16.0f / SY_SR;
        ch_ph -= (float)(int)ch_ph;
        d[0] = 441.0f + 180.0f * ch_dep * mm_sin_turns(ch_ph);   /* (Depth 100: 801 and 1000 back, inside the 1024) */
        d[1] = 441.0f + 180.0f * ch_dep * mm_sin_turns(ch_ph + 0.25f);
        d[2] = 700.0f + 150.0f * ch_dep * mm_sin_turns(ch_ph * 1.7f + 0.5f);
        d[3] = 700.0f + 150.0f * ch_dep * mm_sin_turns(ch_ph * 1.7f + 0.75f);
        wow_ph += 0.5f * 16.0f / SY_SR;
        wow_ph -= (float)(int)wow_ph;
        flut_ph += 6.5f * 16.0f / SY_SR;
        fry_chunk();
        fxn_chunk(&md, mbu);
        gunk_chunk();
        punch_chunk();
        flut_ph -= (float)(int)flut_ph;
        tear_ew_ph += 0.31f * 16.0f / SY_SR;            /* the echoes: a slow wander and a flutter, always a little */
        tear_ew_ph -= (float)(int)tear_ew_ph;
        tear_ef_ph += 4.3f * 16.0f / SY_SR;
        tear_ef_ph -= (float)(int)tear_ef_ph;
        tear_wob = tape * 0.004f * mm_sin_turns(wow_ph) + (0.0012f + 0.003f * tape) * mm_sin_turns(tear_ew_ph) +
                   (0.00025f + 0.0008f * tape) * mm_sin_turns(tear_ef_ph);
        /* (the tape's line: how far back, worked out once a chunk (four sines a sample cost the FM-1 a few %)
         * and glided to across it, a sample at a time: stepped, a moving line grinds like a crusher, WOBBLE most) */
        /* WOBBLE's lurch and flutter, though, every sample (only while it is held): glided once a chunk, its
         * speed stepped 2756 times a second and rang, -30 dB, like a crusher */
        static float tp_back_was, wb_ph_was, wb_fl_ph;
        const int tp_on = tape > 0.0f || pu_wob > 0.0f;
        const float tp_back = tp_on ? 40.0f + tape * (30.0f * mm_sin_turns(wow_ph) + 6.0f * mm_sin_turns(flut_ph) + 36.0f) : 0.0f;
        const float tp_step = (tp_back - tp_back_was) * (1.0f / 16.0f);
        float tp_now = tp_on ? tp_back_was : tp_back, wb_ph = wb_ph_was, wb_fl = wb_fl_ph;
        float wb_inc = pu_wob_ph - wb_ph_was;
        wb_inc = (wb_inc - mm_floorf(wb_inc + 0.5f)) * (1.0f / 16.0f);   /* (its phase, round: the nearest way) */
        wb_fl_ph += 7.02f * 16.0f / SY_SR;              /* (the flutter: its own phase, so it never jumps) */
        wb_fl_ph -= (float)(int)wb_fl_ph;
        for (j = j0; j < j0 + 16u && j < n; j++) {
            float l = bl[j], r = br[j], el, er, rl, rr, dm, bass;
            fry(&l, &r);
            chorus(&l, &r, chorus_amt, d, ch_narrow);
            if (sw_amt > 0.0f || bn_amt > 0.0f || bn_crush > 0.0f || bn_rate > 0.0f || mb_amt > 0.0f)
                fxn(&l, &r);
            l *= synth_g;                               /* the mixer: the voices' fader */
            r *= synth_g;
            count_run();
            drums_tick();
            clock_tick();
            loop_run();
            arp_tick();
            dm = drums_sample(&bass) * drum_g + click_sample();
            bass *= bass_g;
            {
                const float a = mm_fabsf(l) + mm_fabsf(r), b = mm_fabsf(dm), c = mm_fabsf(bass);
                lv[0] = a * 0.5f > lv[0] ? a * 0.5f : lv[0];
                lv[1] = b > lv[1] ? b : lv[1];
                lv[2] = c > lv[2] ? c : lv[2];
            }
            delay((l + r) * 0.5f * dsend, &el, &er);
            {   /* WASH: everything into the room for a quarter second, then the room holds on, the rest faint */
                const float rin = pu_wash > 0.0f ? rsend + pu_wash * (pu_wash_t < 0.25f ? 1.0f : 0.0f) - rsend * pu_wash : rsend;
                reverb((l + r) * 0.5f * rin + (el + er) * 0.2f * rin + dm * 0.12f * (1.0f - pu_wash), &rl, &rr);
                if (pu_wash > 0.0f) {
                    const float cut = mm_minf(0.07f * (float)pu_k[PU_WASH][1], 1.0f);   /* (knob 2: the dry gone) */
                    const float dry = 1.0f - ((pu_mod[PU_WASH] & PM_MORE) ? mm_maxf(cut, 0.97f) : cut) * pu_wash;   /* (MORE: only the room) */
                    l *= dry;
                    r *= dry;
                    el *= dry;
                    er *= dry;
                    dm *= dry;
                    bass *= dry;
                }
            }
            {
                float a = mm_fabsf(rl) + mm_fabsf(rr);
                room_peak = a > room_peak ? a : room_peak * 0.99995f;
            }
            l += el + rl + dm + bass;
            r += er + rr + dm + bass;
            {
                const float a = (mm_fabsf(l) > mm_fabsf(r) ? mm_fabsf(l) : mm_fabsf(r)) * vol;
                busy = a > busy ? a : busy;
            }
            gunk(&l, &r, &lv[3]);
            dust(&l, &r, crackle, dusty, du_lp, du_hp);
            bl[j] = l;
            br[j] = r;
        }
        /* the punches, then the tape and the rest, each over the chunk on its own: the FM-1 runs its code
         * from flash through a small cache, and all of it a sample at a time missed the cache over and over
         * (a punch held with the band and the arp ran blocks late, and late blocks grind) */
        for (j = j0; j < j0 + 16u && j < n; j++)
            punch(&bl[j], &br[j]);
        for (j = j0; j < j0 + 16u && j < n; j++) {
            float l = bl[j], r = br[j];
            /* tape: a wandering line, saturation, a softer top */
            tp_l[tp_w] = l;
            tp_r[tp_w] = r;
            tp_w = (tp_w + 1u) & (TP_N - 1u);
            if (tp_on) {
                /* (WOBBLE: a warped record, a slow lurch and a quick flutter on the same line, up to 870 back) */
                float back = (tp_now += tp_step);
                if (pu_wob > 0.0f) {
                    wb_ph += wb_inc;
                    wb_fl += 7.02f / SY_SR;
                    back += pu_wob * (190.0f + 170.0f * mm_sin_turns(wb_ph) + 20.0f * mm_sin_turns(wb_fl));
                }
                l = line_read4(tp_l, TP_N - 1u, tp_w, back);   /* (cubic: the wobble keeps its top) */
                r = line_read4(tp_r, TP_N - 1u, tp_w, back);
                if (tape > 0.0f) {
                    l *= tp_sat;
                    r *= tp_sat;
                    mm_tanh2(&l, &r);
                    l *= tp_comp;
                    r *= tp_comp;
                    tp_lpl += tp_lp * (l - tp_lpl);
                    tp_lpr += tp_lp * (r - tp_lpr);
                    l = tp_lpl;
                    r = tp_lpr;
                }
            }
            l *= vol;
            r *= vol;
            /* limiter: instant down, slow back up */
            {
                float a = mm_fabsf(l) > mm_fabsf(r) ? mm_fabsf(l) : mm_fabsf(r);
                peak = a > peak ? a : peak;
                if (a * lim_g > 0.95f)
                    lim_g = 0.95f / a;
                else
                    lim_g += (1.0f - lim_g) * 0.00015f;
                gr_min = lim_g < gr_min ? lim_g : gr_min;
                l *= lim_g;
                r *= lim_g;
            }
            {
                float sl = mm_clampf(l, -1.0f, 1.0f) * 8388607.0f, sr = mm_clampf(r, -1.0f, 1.0f) * 8388607.0f;
                out[2 * j] = (int32_t)sl;
                out[2 * j + 1] = (int32_t)sr;
            }
        }
        tp_back_was = tp_back;
        wb_ph_was = pu_wob_ph;
    }
    was_ch = to_ch;
    was_dl = to_dl;
    was_rv = to_rv;
    {   /* the punches, for the screen */
        uint16_t m = pu_held;
        if (pu_cur >= 0 && pu_wet > 0.0f)
            m |= (uint16_t)(1u << pu_cur);
        if (pu_crush > 0.0f)
            m |= 1u << PU_CRUSH;
        if (pu_sweep > 0.0f)
            m |= 1u << PU_SWEEP;
        if (pu_wash > 0.0f)
            m |= 1u << PU_WASH;
        if (pu_wob > 0.0f)
            m |= 1u << PU_WOBBLE;
        sy_tel.punch = m;
        sy_tel.punch_wait = pu_wait;
        sy_tel.punch_buf = pu_wet > 0.0f ? pu_cur : -1;
        sy_tel.punch_wet = pu_wet * pu_amt;            /* (as much as is heard: GRAIN's slow coming in too) */
        if (pu_cur == PU_REPEAT || pu_cur == PU_STUTTER)
            sy_tel.punch_ph = pu_rep_ph;
        else if (pu_cur == PU_REVERSE) {
            const float len = pu_slice * 2.0f;
            sy_tel.punch_ph = len > 0.0f ? pu_rep_ph / len : 0.0f;   /* (REVERSE counts its slice in pu_rep_ph too) */
        } else
            sy_tel.punch_ph = (pu_held >> PU_GATE & 1u) ? pu_gate_ph : 0.0f;
        for (j = 0; j < (uint32_t)PU_N; j++)
            sy_tel.punch_mod[j] = pu_mod[j];
        sy_tel.punch_gate = pu_gate;
        sy_tel.punch_k = pu_cur == PU_STOP ? pu_stop_v : (pu_held >> PU_SWEEP & 1u) ?
                         mm_fabsf(pu_sw_pos) : pu_wash;
    }
    sy_tel.out_peak = peak;
    sy_tel.busy = busy;
    sy_tel.loop_ticks = (uint16_t)loop_ticks();
    for (j = 0; j < 4u; j++)
        sy_tel.lvl[j] = lv[j];
    if (gr_min < 0.6f)                                  /* more than ~4.4 dB pulled down: a fight */
        sy_tel.clips++;
    sy_tel.echo = mm_clampf(tear_peak * 1.5f, 0.0f, 1.0f);
    sy_tel.verb = mm_clampf(room_peak * 2.0f, 0.0f, 1.0f);
    for (j = 0; j < SY_NVOICE; j++)
        vc[j].s1[0] = mm_flush(vc[j].s1[0]);
    BARRIER();
    rend_b = rend_a;
}

void sy_init(void)
{
    int i, s, t;
    kits_derive();
    for (i = 0; i < P_NPARAMS; i++)
        par[i] = PARAMS[i].def;
    for (i = 0; i < PU_N * PU_KN; i++)
        pu_k[i / PU_KN][i % PU_KN] = SY_PUNCH_KDEF[i / PU_KN][i % PU_KN];
    loop_sel = -1;
    sy_tel.loop_sel = -1;                                 /* (no step chosen: the knobs edit the whole loop) */
    for (i = 0; i < SY_NVOICE; i++)
        vc[i].stage = ST_OFF;
    tables_build();
    room_init();
    for (s = 0; s < ST_N; s++) {
        const style_t *y = &STYLES[s];
        const char *tr[TR_N] = {y->kick, y->snare, y->clap, y->hat, y->ohat, y->perc, y->bass};
        for (t = 0; t < TR_N; t++)
            parse_track(tr[t], pat[s][t][0], pat[s][t][1], y->steps);
    }
    dr_style = dr_pending = (uint8_t)par[P_STYLE];
    sy_tel.last_note = -1;
    sy_tel.bass_note = -1;
    sy_tel.pattern = SY_PAT_NONE;
    sy_tel.pattern_next = -1;
    sy_tel.arp_note = -1;
    sy_tel.steps = STYLES[dr_style].steps;
    sy_tel.style = dr_style;
    room_size(pf(P_SIZE));
    q_r = q_w;
}
