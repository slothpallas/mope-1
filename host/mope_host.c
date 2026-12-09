/* SPDX-License-Identifier: GPL-3.0-only */
/* MOPE-1 on the host: the whole app (UI, project, engine) against a simulated FM-1 driven by a script.
 * Audio goes to a WAV, the screen to PNGs, the lights to text, MIDI out to a log. The device-only
 * parts (HAL, USB, OTA, flash driver) are replaced by plat.h implemented here. (From FoMni's omni_host,
 * itself from X0X's x0x_host.)
 *
 *   mope_host SCRIPT [OUTDIR]
 *
 * Script, one command per line (# comments):
 *   wait MS                      run the device for MS milliseconds
 *   press BTN | release BTN | tap BTN     (BTN: FX SEL ENV LFO EDIT GLO HOME SAVE ARP SEQ PLAY REC OCT- OCT+)
 *   key K down|up | tapkey K     (K: 0..26 = F3..G5, or w0..w15 white keys, b0..b10 black keys)
 *   strum A B [MS]               white keys A..B pressed in turn (down then up), MS apart (default 25)
 *   (the keys are not velocity sensitive: a key plays at 100)
 *   turn ENC N [MS]              (ENC: SELECT ALGO PRESET K1 K2 K3 K4; N detents, MS apart, default 80)
 *   spin ENC N                   N detents at once, exactly N (no acceleration)
 *   type "TEXT"                  typed, as on the web player's keyboard (into SAVE AS's name; \b backspace,
 *                                \< \> the cursor, \n enter: keep, \e escape: never mind)
 *   master N                     MASTER pot 0..4096
 *   midi B0 B1 B2                incoming USB MIDI message (hex bytes)
 *   clockin BPM                  a MIDI clock coming in at BPM, from now (0: it stops)
 *   mark                         counters from here (expect kicks_new)
 *   wav FILE | wavstop           start / stop recording the output
 *   peakreset                    restart the output peak (expect peak_db_min / peak_db_max)
 *   shot FILE.png                save the screen
 *   film N MS NAME               N shots MS apart: NAME_00.png .. (for the site's loops)
 *   leds                         print the lit buttons and keys
 *   expect WHAT VALUE            check state: exit 1 on mismatch; VALUE "<N" / ">N" is a bound
 *                                (WHAT: page dirty store_writes midi_out voices gates drums style steals punch punchbuf
 *                                 dropped rec loopn arp arpseq latch naming presets_used save_slot mood xp parN (parameter N, synth.h P_*) kicks hats
 *                                 lumaY (brightness 0..255 of the screen at x 2, row Y)
 *                                 pixRGB X Y (not here: see shot) peak_db_max peak_db_min)
 *   reboot                       re-run boot from the simulated flash (persistence test)
 */
#define OM_HOST 1
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L          /* clock_gettime under -std=c99 (glibc hides it otherwise) */
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <math.h>
#include <time.h>
#define __attribute__(x)

/* ------------------------------------------------------------ screen --- */
static uint16_t fb[240 * 240];          /* RGB565, byte-swapped as the panel takes it (gfx.c) */
static void lcd_sync(void) {}
static void lcd_fill(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint16_t c)
{
    uint32_t i, j;
    uint16_t sc = (uint16_t)(((c >> 8) & 0xFFu) | ((c & 0xFFu) << 8));
    for (j = y; j < y + h && j < 240u; j++)
        for (i = x; i < x + w && i < 240u; i++)
            fb[j * 240u + i] = sc;
}
static uint32_t blits;
static void lcd_blit(uint32_t x, uint32_t y, uint32_t w, uint32_t h, const uint16_t *px)
{
    uint32_t i, j;
    blits++;
    for (j = 0; j < h; j++)
        for (i = 0; i < w; i++)
            if (x + i < 240u && y + j < 240u)
                fb[(y + j) * 240u + x + i] = px[j * w + i];
}
#include "../firmware/src/gfx.c"


/* ---------------------------------------------------------- platform --- */
#include "../firmware/src/app/plat.h"

static uint32_t now_ms, held_btn, held_keys, master = 2048;
static int32_t enc_acc[NE];
static uint32_t lit_btn, lit_keys, dim_keys;

uint32_t plat_ms(void) { return now_ms; }
uint32_t plat_buttons(void) { return held_btn; }
uint32_t plat_keys(void) { return held_keys; }
int32_t plat_enc(int role)
{
    int32_t v = enc_acc[role];
    enc_acc[role] = 0;
    return v;
}
uint32_t plat_master(void) { return master; }
void plat_leds(uint32_t b, uint32_t k, uint32_t d)
{
    lit_btn = b;
    lit_keys = k;
    dim_keys = d & ~k;                           /* (a lit key is lit, not dim: plat_fm1.c) */
}

#if BOARD_SMK37
/* the SMK-37's extras, fed by the script (pad, padpress, outer, fader, wheel; KBANK FBANK < > as buttons) */
#define SQ 64
static int pad_q[SQ], key_q[SQ];
static uint32_t pq_w, pq_r, kq_w, kq_r;
static int pad_pr[NPADS], fader_v[NFADERS] = {-1, -1, -1, -1}, bend_v, mod_v, key_vel_v[NKEYS] = {0};
static uint32_t pad_rgb[NPADS];
int plat_pad_event(void) { return pq_r != pq_w ? pad_q[pq_r++ % SQ] : -1; }
int plat_pad_press(int pad) { return pad_pr[pad & 15]; }
int plat_key_event(void) { return kq_r != kq_w ? key_q[kq_r++ % SQ] : -1; }
int plat_key_vel(int k) { return k >= 0 && k < NKEYS && key_vel_v[k] ? key_vel_v[k] : 100; }
int plat_fader(int i) { return fader_v[i & 3]; }
int plat_bend(void) { return bend_v; }
int plat_modwheel(void) { return mod_v; }
int plat_pedal(void) { return 0; }
void plat_pad_leds(const uint32_t *rgb) { memcpy(pad_rgb, rgb, sizeof pad_rgb); }
#endif

#define MQ 256
static uint32_t min_q[MQ], mi_w, mi_r;
static FILE *midi_log;
static uint32_t midi_out_count, clock_out_count, mo_on_ch[16], mo_rt[256];
static int mo_hung[16][128];                    /* notes on out there and not off yet, by channel */
int plat_midi_in(uint32_t *pkt)
{
    if (mi_r == mi_w)
        return 0;
    *pkt = min_q[mi_r++ % MQ];
    return 1;
}
void plat_midi_out(uint32_t pkt)
{
    const uint32_t st = (pkt >> 8) & 0xFF, n = (pkt >> 16) & 0x7F, v = (pkt >> 24) & 0x7F;
    midi_out_count++;
    if (st >= 0xF0)
        mo_rt[st]++;
    if (st == 0xF8) {
        clock_out_count++;
        return;
    }
    if ((st & 0xF0) == 0x90 && v) {
        mo_on_ch[st & 15]++;
        mo_hung[st & 15][n]++;
    } else if (((st & 0xF0) == 0x80 || (st & 0xF0) == 0x90) && mo_hung[st & 15][n] > 0)
        mo_hung[st & 15][n]--;
    if (midi_log)
        fprintf(midi_log, "%u ms: %02X %02X %02X\n", now_ms, (pkt >> 8) & 0xFF, (pkt >> 16) & 0xFF, (pkt >> 24) & 0xFF);
}

/* flash: one buffer per object, kept across a simulated reboot */
static uint8_t store[OBJ_NOBJ][PLAT_STORE_MAX];
static int store_len[OBJ_NOBJ] = {-1, -1, -1};
_Static_assert(OBJ_NOBJ == 3, "store_len: one -1 (nothing saved) for each object");
/* typed characters, waiting (a script's "type", the web player's keyboard) */
static char typed[64];
static uint32_t typed_r, typed_w;
static void type_char(int c)
{
    if (typed_w - typed_r < sizeof typed)
        typed[typed_w++ % sizeof typed] = (char)c;
}
int plat_text(void) { return typed_r != typed_w ? (unsigned char)typed[typed_r++ % sizeof typed] : 0; }
static uint32_t store_writes;
int plat_store_load(uint32_t obj, void *dst, uint32_t max)
{
    int n;
    if (obj >= OBJ_NOBJ || (n = store_len[obj]) < 0)
        return -1;
    if ((uint32_t)n > max)
        n = (int)max;
    memcpy(dst, store[obj], (size_t)n);
    return n;
}
int plat_store_save(uint32_t obj, const void *src, uint32_t len)
{
    if (obj >= OBJ_NOBJ || len > PLAT_STORE_MAX)
        return -1;
    memcpy(store[obj], src, len);
    store_len[obj] = (int)len;
    store_writes++;
    return 0;
}

static uint32_t cpu_pct;
uint32_t plat_cpu_pct(void) { return cpu_pct; }
uint32_t plat_xruns(void) { return 0; }

/* -------------------------------------------------------------- app --- */
#include "../firmware/src/app/app.h"
#include "../firmware/src/app/project.c"
#include "../firmware/src/app/ui.c"

/* ---------------------------------------------------------- outputs --- */
static void png_write(const char *path)
{
    /* RGB PNG with stored (uncompressed) deflate blocks: no zlib needed */
    static uint8_t raw[240 * (1 + 240 * 3)];
    FILE *f = fopen(path, "wb");
    uint32_t crc_t[256], i, j, k, n = 0, a = 1, b = 0, pos, len = sizeof raw;
    uint8_t hdr[8] = {137, 80, 78, 71, 13, 10, 26, 10};
    if (!f) {
        fprintf(stderr, "cannot write %s\n", path);
        return;
    }
    for (i = 0; i < 256; i++) {
        uint32_t c = i;
        for (k = 0; k < 8; k++)
            c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
        crc_t[i] = c;
    }
    for (j = 0; j < 240; j++) {
        raw[n++] = 0;
        for (i = 0; i < 240; i++) {
            uint16_t p = fb[j * 240 + i];
            p = (uint16_t)((p >> 8) | (p << 8));
            raw[n++] = (uint8_t)(((p >> 11) & 31) * 255 / 31);
            raw[n++] = (uint8_t)(((p >> 5) & 63) * 255 / 63);
            raw[n++] = (uint8_t)((p & 31) * 255 / 31);
        }
    }
    for (i = 0; i < len; i++) {
        a = (a + raw[i]) % 65521;
        b = (b + a) % 65521;
    }
#define PUT32(v) do { uint8_t q_[4] = {(uint8_t)((v) >> 24), (uint8_t)((v) >> 16), (uint8_t)((v) >> 8), (uint8_t)(v)}; fwrite(q_, 1, 4, f); } while (0)
    fwrite(hdr, 1, 8, f);
    {
        uint8_t ih[17] = {'I', 'H', 'D', 'R', 0, 0, 0, 240, 0, 0, 0, 240, 8, 2, 0, 0, 0};
        uint32_t c = 0xFFFFFFFFu;
        PUT32(13u);
        fwrite(ih, 1, 17, f);
        for (i = 0; i < 17; i++)
            c = crc_t[(c ^ ih[i]) & 255] ^ (c >> 8);
        PUT32(~c);
    }
    {
        uint32_t nblk = (len + 65534) / 65535, zlen = 2 + len + nblk * 5 + 4, c = 0xFFFFFFFFu;
        uint8_t *z = malloc(zlen + 4), *q = z;
        memcpy(q, "IDAT", 4);
        q += 4;
        *q++ = 0x78;
        *q++ = 0x01;
        for (pos = 0; pos < len;) {
            uint32_t m = len - pos > 65535 ? 65535 : len - pos;
            *q++ = pos + m >= len ? 1 : 0;
            *q++ = (uint8_t)m;
            *q++ = (uint8_t)(m >> 8);
            *q++ = (uint8_t)~m;
            *q++ = (uint8_t)(~m >> 8);
            memcpy(q, raw + pos, m);
            q += m;
            pos += m;
        }
        *q++ = (uint8_t)(b >> 8);
        *q++ = (uint8_t)b;
        *q++ = (uint8_t)(a >> 8);
        *q++ = (uint8_t)a;
        PUT32(zlen);
        fwrite(z, 1, zlen + 4, f);
        for (i = 0; i < zlen + 4; i++)
            c = crc_t[(c ^ z[i]) & 255] ^ (c >> 8);
        PUT32(~c);
        free(z);
    }
    {
        uint8_t ie[4] = {'I', 'E', 'N', 'D'};
        uint32_t c = 0xFFFFFFFFu;
        PUT32(0u);
        fwrite(ie, 1, 4, f);
        for (i = 0; i < 4; i++)
            c = crc_t[(c ^ ie[i]) & 255] ^ (c >> 8);
        PUT32(~c);
    }
    fclose(f);
}

static FILE *wav;
static uint32_t wav_frames;
static float peak_out;
static void wav_open(const char *path)
{
    static const uint8_t h[44] = {0};
    wav = fopen(path, "wb");
    if (wav)
        fwrite(h, 1, 44, wav);
    wav_frames = 0;
}
static void wav_close(void)
{
    uint32_t bytes = wav_frames * 4, v;
    if (!wav)
        return;
    fseek(wav, 0, SEEK_SET);
    fwrite("RIFF", 1, 4, wav);
    v = 36 + bytes;
    fwrite(&v, 4, 1, wav);
    fwrite("WAVEfmt ", 1, 8, wav);
    v = 16;
    fwrite(&v, 4, 1, wav);
    {
        uint16_t fmt[2] = {1, 2};
        uint32_t r[2] = {44100, 44100 * 4};
        uint16_t al[2] = {4, 16};
        fwrite(fmt, 2, 2, wav);
        fwrite(r, 4, 2, wav);
        fwrite(al, 2, 2, wav);
    }
    fwrite("data", 1, 4, wav);
    fwrite(&bytes, 4, 1, wav);
    fclose(wav);
    wav = 0;
}

/* --------------------------------------------------------- the device --- */
static double audio_due_ms, render_ns_total, render_budget_ns_total;
static uint32_t ui_due;
static double now_ns(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec * 1e9 + (double)t.tv_nsec;
}

static void boot(void)
{
    sy_init();
    project_load();
    presets_load();
    project_apply();
    lcd_fill(0, 0, 240, 240, 0);
    ui_init();
}

static uint32_t mark_kicks;                   /* "mark": counters from here */
static double clockin_bpm, clockin_due;       /* a MIDI clock coming in ("clockin BPM"; 0 stops it) */
static void midi_push(uint32_t s, uint32_t d1, uint32_t d2)
{
    const uint32_t cin = s >= 0xF0 ? 0x0F : s >> 4;
    min_q[mi_w++ % MQ] = cin | s << 8 | (s >= 0xF0 ? (now_ms & 0xFFFFu) << 16 : (d1 << 16 | d2 << 24));
}
static void run_ms(uint32_t ms)
{
    static int32_t blk[512];
    uint32_t i, k;
    for (i = 0; i < ms; i++) {
        now_ms++;
        while (clockin_bpm > 0.0 && clockin_due <= (double)now_ms) {
            midi_push(0xF8, 0, 0);
            clockin_due += 60000.0 / (24.0 * clockin_bpm);
        }
        while (audio_due_ms <= (double)now_ms) {      /* 256-frame blocks, as the device renders them */
            double t0 = now_ns(), dt;
            sy_render(blk, 256, master);
#ifdef OM_WEB
            play_audio(blk, 256);
#endif
            dt = now_ns() - t0;
            render_ns_total += dt;
            render_budget_ns_total += 256.0 * 1e9 / 44100.0;
            cpu_pct = (uint32_t)(100.0 * dt / (256.0 * 1e9 / 44100.0));
            for (k = 0; k < 256; k++) {
                float l = (float)blk[2 * k] / 8388608.0f, r = (float)blk[2 * k + 1] / 8388608.0f;
                int16_t s[2];
                if (fabsf(l) > peak_out)
                    peak_out = fabsf(l);
                if (fabsf(r) > peak_out)
                    peak_out = fabsf(r);
                s[0] = (int16_t)(l * 32767.0f);
                s[1] = (int16_t)(r * 32767.0f);
                if (wav) {
                    fwrite(s, 2, 2, wav);
                    wav_frames++;
                }
            }
            audio_due_ms += 256.0 * 1000.0 / 44100.0;
        }
        if (now_ms >= ui_due) {
            ui_due = now_ms + 16;
            ui_frame();
        } else {
            ui_input_only();
        }
    }
}

/* ---------------------------------------------------------- script --- */
#if BOARD_SMK37
#define NBN NBX
#else
#define NBN NB
#endif
static const char *const BTN_N[NBN] = {"FX", "SEL", "ENV", "LFO", "EDIT", "GLO", "HOME", "SAVE", "ARP", "SEQ",
                                       "PLAY", "REC", "OCT-", "OCT+"
#if BOARD_SMK37
                                       , "KBANK", "FBANK", "<", ">"
#endif
};
static const char *const ENC_N[NE] = {"SELECT", "ALGO", "PRESET", "K1", "K2", "K3", "K4"};

static int find_name(const char *const *t, int n, const char *s)
{
    int i;
    for (i = 0; i < n; i++)
        if (!strcmp(t[i], s))
            return i;
    return -1;
}

/* (WHITE_K: the app's, ui.c) */
static const uint8_t BLACK_K[11] = {1, 3, 5, 8, 10, 13, 15, 17, 20, 22, 25};
static int key_of(const char *s)
{
    if (s[0] == 'w')
        return WHITE_K[atoi(s + 1) & 15];
    if (s[0] == 'b')
        return BLACK_K[atoi(s + 1) % 11];
    return atoi(s);
}

static int expect(const char *what, const char *val)
{
    int got;
    if (!strcmp(what, "page"))
        got = ui.page;
    else if (!strcmp(what, "dirty"))
        got = ui.dirty;
    else if (!strcmp(what, "store_writes"))
        got = (int)store_writes;
    else if (!strcmp(what, "midi_out"))
        got = (int)midi_out_count;
    else if (!strcmp(what, "clocks_out"))
        got = (int)clock_out_count;
    else if (!strcmp(what, "starts_out"))
        got = (int)mo_rt[0xFA];
    else if (!strcmp(what, "stops_out"))
        got = (int)mo_rt[0xFC];
    else if (!strncmp(what, "notes_out", 9))        /* notes_outN: note-ons sent on channel N (1..16) */
        got = (int)mo_on_ch[(atoi(what + 9) + 15) & 15];
    else if (!strcmp(what, "hung_out")) {            /* notes sent on and never off */
        int ch, n2;
        got = 0;
        for (ch = 0; ch < 16; ch++)
            for (n2 = 0; n2 < 128; n2++)
                got += mo_hung[ch][n2];
    } else if (!strcmp(what, "clockerr"))           /* following: ms off their beat, either way */
        got = (int)(fabsf(sy_tel.clock_err) + 0.5f);
    else if (!strcmp(what, "extbpm"))
        got = sy_tel.ext_bpm / 10;
    else if (!strcmp(what, "sustain"))
        got = sy_tel.sustain;
    else if (!strcmp(what, "press"))
        got = (int)(sy_tel.press * 100.0f + 0.5f);
    else if (!strcmp(what, "bar"))
        got = sy_tel.bar;
    else if (!strcmp(what, "step"))
        got = sy_tel.step;
    else if (!strcmp(what, "voices"))
        got = sy_tel.voices;
    else if (!strcmp(what, "gates"))
        got = sy_tel.gates;
    else if (!strcmp(what, "drums"))
        got = sy_tel.drums_on;
    else if (!strcmp(what, "style"))
        got = sy_tel.style;
    else if (!strcmp(what, "steals"))
        got = (int)sy_tel.steals;
    else if (!strcmp(what, "punch"))
        got = (int)sy_tel.punch;
    else if (!strcmp(what, "punchbuf"))
        got = (int)sy_tel.punch_buf;
    else if (!strncmp(what, "punchmod", 8))       /* punchmodN: punch N's PM_* (MORE 1, TWIST 2) */
        got = (int)sy_tel.punch_mod[atoi(what + 8) % PU_N];
    else if (!strncmp(what, "pk", 2) && strchr(what, '_'))   /* pkF_K: punch F's knob K (0..15) */
        got = project_pk(atoi(what + 2) % PU_N, atoi(strchr(what, '_') + 1) % PU_KN);
    else if (!strcmp(what, "latch"))
        got = ui.latch;
    else if (!strcmp(what, "naming"))             /* SAVE AS open */
        got = ui.naming;
    else if (!strcmp(what, "presets_used"))       /* your preset slots filled (a bit each) */
        got = presets.used;
    else if (!strcmp(what, "save_slot"))          /* the slot SAVE AS would keep it in */
        got = ui.save_slot;
    else if (!strcmp(what, "mood"))               /* the preset playing (factory first, then yours) */
        got = ui.mood;
    else if (!strcmp(what, "leds_lit"))           /* the keys lit now (a bit each) */
        got = (int)lit_keys;
    else if (!strcmp(what, "leds_steps")) {        /* the white keys lit now (SEQ's steps; a bit each, by key) */
        int w2;
        got = 0;
        for (w2 = 0; w2 < 16; w2++)
            got |= (int)(lit_keys & 1u << WHITE_K[w2]);
    } else if (!strcmp(what, "leds_dim"))           /* the keys lit dim now (a bit each) */
        got = (int)dim_keys;
    else if (!strcmp(what, "pattern"))              /* the pattern playing (0..3) */
        got = sy_tel.pattern;
    else if (!strcmp(what, "pattern_next"))         /* the one waiting for the bar, -1 none */
        got = sy_tel.pattern_next;
    else if (!strcmp(what, "mute"))
        got = sy_tel.mute;
    else if (!strcmp(what, "kicks_new"))            /* kicks since "mark" */
        got = (int)(sy_tel.kick_n - mark_kicks);
    else if (!strcmp(what, "kicks"))
        got = (int)sy_tel.kick_n;
    else if (!strcmp(what, "hats"))
        got = (int)sy_tel.hat_n;
    else if (!strcmp(what, "dropped"))
        got = (int)sy_tel.dropped;
    else if (!strcmp(what, "rec"))                /* the loop: 0 off, 1 counting in, 2 recording */
        got = sy_tel.rec;
    else if (!strcmp(what, "loopn"))              /* notes in the loop */
        got = sy_tel.loop_n;
    else if (!strcmp(what, "loopsel"))            /* the chosen step (-1: none, the knobs edit them all) */
        got = sy_tel.loop_sel;
    else if (!strncmp(what, "lnote", 5) || !strncmp(what, "llen", 4)) { /* lnoteN / llenN: the loop's Nth note */
        int n2;
        const sy_ev_t *ev = sy_loop_events(&n2);
        const int j = atoi(what + (what[1] == 'n' ? 5 : 4));
        got = j < n2 ? (what[1] == 'n' ? ev[j].note : ev[j].len) : -1;
    }
    else if (!strcmp(what, "curstep"))            /* SEQ: the cursor's step, and its note */
        got = ui.cur_step;
    else if (!strcmp(what, "curnote"))
        got = ui.cur_note;
    else if (!strcmp(what, "arp"))                /* the arpeggiator: 3 = the UI and the engine agree it is on */
        got = ui.arp + 2 * sy_tel.arp_on;
    else if (!strcmp(what, "arpseq"))
        got = (int)sy_tel.arp_seq;
    else if (!strcmp(what, "panel"))              /* the drawer open (1) or hidden (0; its page stays) */
        got = ui.panel;
    else if (!strcmp(what, "latch"))              /* a page pressed twice: it stays until HOME */
        got = ui.latch;
    else if (!strcmp(what, "room"))               /* the room as drawn (its Size and ROOM), 0..100 */
        got = (int)(room_seen() * 100.0f + 0.5f);
    else if (!strcmp(what, "xp"))
        got = (int)proj.xp;
#if BOARD_SMK37
    else if (!strcmp(what, "touched"))            /* the drawer's knob lit (-1 none) */
        got = ui.touched;
    else if (!strcmp(what, "fbank"))              /* the faders: 0 the mix, 1 the macros */
        got = smk.fbank;
    else if (!strncmp(what, "armed", 5))          /* armedN: fader N has met the sound */
        got = smk.armed[atoi(what + 5) & 3];
    else if (!strncmp(what, "padpu", 5))          /* padpuN: the punch pad N holds, -1 none */
        got = smk.pad_pu[atoi(what + 5) & 15];
    else if (!strncmp(what, "padr", 4))           /* padrN / padgN / padbN: pad N's light, 0..255 */
        got = (int)(pad_rgb[atoi(what + 4) & 15] >> 16 & 0xFF);
    else if (!strncmp(what, "padg", 4))
        got = (int)(pad_rgb[atoi(what + 4) & 15] >> 8 & 0xFF);
    else if (!strncmp(what, "padb", 4))
        got = (int)(pad_rgb[atoi(what + 4) & 15] & 0xFF);
    else if (!strcmp(what, "snares"))
        got = (int)sy_tel.snare_n;
    else if (!strcmp(what, "percs"))
        got = (int)sy_tel.perc_n;
    else if (!strcmp(what, "hung"))               /* notes on in the engine (the outer keys let go: 0) */
        got = sy_tel.gates;
#endif
    else if (!strncmp(what, "par", 3))            /* parN: parameter N (synth.h P_*) */
        got = proj.par[atoi(what + 3)];
    else if (!strncmp(what, "luma", 4)) {         /* lumaY: the screen's brightness at (2, Y) */
        uint16_t p = fb[(atoi(what + 4) % 240) * 240 + 2];
        p = (uint16_t)((p >> 8) | (p << 8));
        got = (int)((((p >> 11) & 31) * 255 / 31 * 3 + ((p >> 5) & 63) * 255 / 63 * 6 + (p & 31) * 255 / 31) / 10);
    }
    else if (!strcmp(what, "peak_db_max") || !strcmp(what, "peak_db_min")) {
        double db = 20.0 * log10(peak_out > 1e-9f ? peak_out : 1e-9f);
        int bad = what[8] == 'm' && what[9] == 'a' ? db > atof(val) : db < atof(val);
        printf("%s peak %.1f dBFS (%s %s)\n", bad ? "FAIL" : "  ok", db, what + 8, val);
        return bad;
    } else {
        printf("FAIL unknown expect %s\n", what);
        return 1;
    }
    if (val[0] == '<' || val[0] == '>' || val[0] == '!') {   /* (!N: anything but N) */
        int lim = (int)strtol(val + 1, 0, 0);
        if (val[0] == '!' ? got == lim : val[0] == '<' ? got >= lim : got <= lim) {
            printf("FAIL expect %s %s, got %d\n", what, val, got);
            return 1;
        }
        printf("  ok %s == %d (%s)\n", what, got, val);
        return 0;
    }
    if (got != (int)strtol(val, 0, 0)) {
        printf("FAIL expect %s == %s, got %d\n", what, val, got);
        return 1;
    }
    printf("  ok %s == %d\n", what, got);
    return 0;
}

#ifndef OM_WEB
int main(int argc, char **argv)
{
    FILE *sc;
    char line[512], out[400];
    const char *dir = argc > 2 ? argv[2] : ".";
    int lineno = 0, fails = 0;
    if (argc < 2) {
        fprintf(stderr, "usage: mope_host SCRIPT [OUTDIR]\n");
        return 2;
    }
    sc = fopen(argv[1], "r");
    if (!sc) {
        perror(argv[1]);
        return 2;
    }
    snprintf(out, sizeof out, "%s/midi_out.txt", dir);
    midi_log = fopen(out, "w");
    boot();
    while (fgets(line, sizeof line, sc)) {
        char cmd[32] = {0}, a[256] = {0}, b[64] = {0}, c[64] = {0};
        lineno++;
        if (line[0] == '#' || sscanf(line, "%31s %255s %63s %63s", cmd, a, b, c) < 1)
            continue;
        if (!strcmp(cmd, "wait"))
            run_ms((uint32_t)atoi(a));
        else if (!strcmp(cmd, "press") || !strcmp(cmd, "release") || !strcmp(cmd, "tap")) {
            int i = find_name(BTN_N, NBN, a);
            if (i < 0) {
                printf("line %d: no button %s\n", lineno, a);
                return 2;
            }
            if (cmd[0] != 'r')
                held_btn |= 1u << i;
            if (cmd[0] == 't')
                run_ms(40);
            if (cmd[0] != 'p')
                held_btn &= ~(1u << i);
            run_ms(cmd[0] == 't' ? 40 : 2);
        } else if (!strcmp(cmd, "key") || !strcmp(cmd, "tapkey")) {
            int k = key_of(a);
            if (cmd[0] == 't') {
                held_keys |= 1u << k;
                run_ms(60);
                held_keys &= ~(1u << k);
                run_ms(30);
            } else {
                if (!strcmp(b, "down"))
                    held_keys |= 1u << k;
                else
                    held_keys &= ~(1u << k);
                run_ms(2);
            }
        } else if (!strcmp(cmd, "strum")) {          /* strum A B [MS]: a finger across the white keys */
            int x = atoi(a), y = atoi(b), gap = c[0] ? atoi(c) : 25, s = y >= x ? 1 : -1;
            for (;; x += s) {
                held_keys |= 1u << WHITE_K[x & 15];
                run_ms((uint32_t)gap);
                held_keys &= ~(1u << WHITE_K[x & 15]);
                if (x == y)
                    break;
            }
            run_ms(2);
        } else if (!strcmp(cmd, "turn")) {
            int e = find_name(ENC_N, NE, a), n = atoi(b), s = n > 0 ? 1 : -1;
            uint32_t gap = c[0] ? (uint32_t)atoi(c) : 80u;
            if (e < 0) {
                printf("line %d: no encoder %s\n", lineno, a);
                return 2;
            }
            for (; n; n -= s) {
                enc_acc[e] += s;
                run_ms(gap);
            }
        } else if (!strcmp(cmd, "spin")) {
            int e = find_name(ENC_N, NE, a);
            if (e < 0) {
                printf("line %d: no encoder %s\n", lineno, a);
                return 2;
            }
            enc_acc[e] += atoi(b);
            accel_off = 1;
            run_ms(1);
            accel_off = 0;
        } else if (!strcmp(cmd, "type")) {               /* "TEXT": each character typed, a few ms apart */
            const char *q = strchr(line, '"');
            for (q = q ? q + 1 : ""; *q && *q != '"'; q++) {
                int ch = (unsigned char)*q;
                if (ch == '\\' && q[1]) {                  /* \b backspace  \< left  \> right  \n enter  \e escape */
                    q++;
                    ch = *q == 'b' ? 8 : *q == '<' ? 1 : *q == '>' ? 2 : *q == 'n' ? 13 : *q == 'e' ? 27 : (unsigned char)*q;
                }
                type_char(ch);
                run_ms(20);
            }
#if BOARD_SMK37
        } else if (!strcmp(cmd, "pad")) {              /* pad N VEL | pad N up: a pad hit / let go */
            int pd = atoi(a) & 15;
            pad_q[pq_w++ % SQ] = pd << 8 | (strcmp(b, "up") ? atoi(b) & 127 : 0);
            if (!strcmp(b, "up"))
                pad_pr[pd] = 0;
            run_ms(2);
        } else if (!strcmp(cmd, "padpress")) {         /* padpress N P: how hard a held pad is pressed, 0..127 */
            pad_pr[atoi(a) & 15] = atoi(b);
            run_ms(20);
        } else if (!strcmp(cmd, "outer")) {            /* outer K VEL | outer K up: keybed key K (0..4, 32..36) */
            key_q[kq_w++ % SQ] = atoi(a) << 8 | (strcmp(b, "up") ? atoi(b) & 127 : 0);
            run_ms(2);
        } else if (!strcmp(cmd, "keyvel")) {           /* keyvel K V: key K's (0 = F3) next presses at V */
            key_vel_v[atoi(a) % NKEYS] = atoi(b);
        } else if (!strcmp(cmd, "fader")) {            /* fader N V [MS]: moved to V (0..127), a step each 10 ms */
            int f = atoi(a) & 3, v = atoi(b);
            if (fader_v[f] < 0) {
                fader_v[f] = v;
                run_ms(20);
            } else
                while (fader_v[f] != v) {
                    fader_v[f] += v > fader_v[f] ? 1 : -1;
                    run_ms(c[0] ? (uint32_t)atoi(c) : 10u);
                }
        } else if (!strcmp(cmd, "wheel")) {            /* wheel bend|mod V */
            if (a[0] == 'b')
                bend_v = atoi(b);
            else
                mod_v = atoi(b);
            run_ms(10);
#endif
        } else if (!strcmp(cmd, "master"))
            master = (uint32_t)atoi(a);
        else if (!strcmp(cmd, "midi")) {
            midi_push((uint32_t)strtoul(a, 0, 16), (uint32_t)strtoul(b, 0, 16), (uint32_t)strtoul(c, 0, 16));
        } else if (!strcmp(cmd, "mark")) {
            mark_kicks = sy_tel.kick_n;
        } else if (!strcmp(cmd, "clockin")) {
            clockin_bpm = atof(a);
            clockin_due = (double)now_ms;
        } else if (!strcmp(cmd, "wav")) {
            snprintf(out, sizeof out, "%s/%s", dir, a);
            wav_open(out);
        } else if (!strcmp(cmd, "wavstop"))
            wav_close();
        else if (!strcmp(cmd, "peakreset"))
            peak_out = 0.0f;
        else if (!strcmp(cmd, "shot")) {
            snprintf(out, sizeof out, "%s/%s", dir, a);
            png_write(out);
        } else if (!strcmp(cmd, "film")) {                /* film N MS NAME: N shots MS apart, NAME_00.png .. */
            const int n = atoi(a), ms = atoi(b);
            int k;
            if (n > 0 && ms > 0 && c[0])
                for (k = 0; k < n; k++) {
                    run_ms((uint32_t)ms);
                    snprintf(out, sizeof out, "%s/%s_%02d.png", dir, c, k);
                    png_write(out);
                }
        } else if (!strcmp(cmd, "leds")) {
            int i;
            printf("  leds: buttons");
            for (i = 0; i < NBN; i++)
                if (lit_btn >> i & 1u)
                    printf(" %s", BTN_N[i]);
            printf(" | white ");
            for (i = 0; i < 16; i++)
                printf("%c", (lit_keys >> WHITE_K[i] & 1u) ? '#' : (dim_keys >> WHITE_K[i] & 1u) ? '+' : '.');
            printf(" black ");
            for (i = 0; i < 11; i++)
                printf("%c", (lit_keys >> BLACK_K[i] & 1u) ? '#' : (dim_keys >> BLACK_K[i] & 1u) ? '+' : '.');
            printf("\n");
        } else if (!strcmp(cmd, "expect"))
            fails += expect(a, b);
        else if (!strcmp(cmd, "reboot")) {
            memset(&proj, 0, sizeof proj);
            boot();
        } else if (!strcmp(cmd, "setxp")) {          /* setxp N: notes played, ever (to see a level's things) */
            proj.xp = (uint32_t)strtoul(a, 0, 10);
        } else if (!strcmp(cmd, "echo"))
            printf("%s", line + 5);
        else {
            printf("line %d: unknown command %s\n", lineno, cmd);
            return 2;
        }
    }
    wav_close();
    if (midi_log)
        fclose(midi_log);
    printf("host: %u ms simulated, %u blits, render %.1f%% of real time (host CPU)%s\n", now_ms, blits,
           render_budget_ns_total > 0 ? 100.0 * render_ns_total / render_budget_ns_total : 0.0,
           fails ? ", EXPECTATIONS FAILED" : "");
    return fails ? 1 : 0;
}
#endif /* OM_WEB */
