/* SPDX-License-Identifier: GPL-3.0-only */
/* MOPE-1 platform interface (FoMni's, from X0X's): everything the app needs from the hardware.
 *
 * The device implementation (plat_fm1.c) wraps Felucca's HAL and panel map; the
 * host implementation (host/mope_host.c) is a simulator fed by a script, which is
 * what lets the whole app — UI, sequencer, engines — run and be tested on a Mac.
 * Drawing goes through Felucca's lcd_fill / lcd_blit (lcd.c on the device, a
 * framebuffer on the host) and gfx.c on top. */
#pragma once
#include <stdint.h>
#ifndef BOARD_SMK37
#define BOARD_SMK37 0                  /* (fm1_cc.h on the device) */
#endif

/* big zero-initialised buffers go in the .pool RAM region on the device */
#ifdef OM_HOST
#define OM_POOL
#else
#define OM_POOL __attribute__((section(".pool")))
#endif

/* panel controls, by printed label (Felucca's panel.c map turns these into matrix ids; Felucca
 * calls the second button SCL, the panel prints SEL) */
enum { B_FX, B_SEL, B_ENV, B_LFO, B_EDIT, B_GLO, B_HOME, B_SAVE, B_ARP, B_SEQ, B_PLAY, B_REC,
       B_OCTDN, B_OCTUP, NB };
enum { EN_SELECT, EN_ALGO, EN_PRESET, EN_K1, EN_K2, EN_K3, EN_K4, NE };

#define NKEYS 27                       /* F3 .. G5 */

uint32_t plat_ms(void);
uint32_t plat_buttons(void);           /* held: bit B_* */
uint32_t plat_keys(void);              /* held: bit k = key k (0 = F3) */
int32_t plat_enc(int role);            /* detents since the last call, + = clockwise; EN_* */
uint32_t plat_master(void);            /* MASTER pot, 0..4096 gain Q12 */
void plat_leds(uint32_t buttons, uint32_t keys, uint32_t dim_keys);   /* lit: bit B_*, bit key; dim: bit key */

/* USB MIDI, 4-byte USB-MIDI event packets (cable 0) */
int plat_midi_in(uint32_t *pkt);       /* 1 = got one (called from the audio ISR) */
void plat_midi_out(uint32_t pkt);      /* queue one (audio ISR or main loop) */

/* persistent storage (Felucca storage.c objects: A/B sectors, CRC, torn-write safe) */
int plat_store_load(uint32_t obj, void *dst, uint32_t max);   /* bytes loaded, < 0 = none / bad */
int plat_store_save(uint32_t obj, const void *src, uint32_t len);   /* 0 = ok */
#define PLAT_STORE_MAX 3840u           /* bytes per object */
enum { OBJ_PROJ, OBJ_PANEL, OBJ_PRESETS, OBJ_NOBJ };
/* flash: OBJ_PROJ 0xFC000, OBJ_PANEL 0xDC000, OBJ_PRESETS 0xDE000 (2 sectors each, inside Felucca's data
 * area; an object's last 512 bytes stay unwritten, so the update loader never takes it for a record) */

/* typed characters (the web player's keyboard, a test's script; none on the FM-1): the next, 0 none.
 * 1 cursor left, 2 cursor right, 8 delete back, 13 done, 27 never mind; else printable ASCII */
int plat_text(void);

/* audio load in % of the render budget, and xruns since boot (device: from the ISR) */
uint32_t plat_cpu_pct(void);
uint32_t plat_xruns(void);

#if BOARD_SMK37
/* The M-VAVE SMK-37's extras (tools/build.py BOARD=smk37; the host: host/build_host.sh smk). Its 27 middle keys,
 * buttons and knobs are the FM-1's above (keys F3..G5 = plat_keys, K1 MASTER, K2..K4 SELECT / ALGORITHM /
 * PRESETS, K5..K8 KNOB 1..4); these are what the FM-1 has not. */
enum { BX_KBANK = NB, BX_FBANK, BX_LEFT, BX_RIGHT, NBX };   /* plat_buttons bits past the FM-1's: KNOB BANK,
                                                              * FADER BANK, < and > */
#define NPADS 16                       /* 0..7 the top row, 8..15 the bottom row, left to right */
#define NFADERS 4
#define NKEYS_SMK 37                   /* the whole keybed: key 5 = F3 (plat_keys bit 0) */
int plat_pad_event(void);              /* the next pad hit: pad << 8 | velocity 1..127, or pad << 8 (let go); -1 none */
int plat_pad_press(int pad);           /* how hard a held pad is pressed now, 0..127 */
int plat_key_event(void);              /* the next outer key (keybed 0..4, 32..36): key << 8 | velocity, 0 let go; -1 none */
int plat_key_vel(int k);               /* the velocity of note key k's last press (0 = F3), 1..127 */
int plat_fader(int i);                 /* 0..127, -1 not read yet */
int plat_bend(void);                   /* the pitch wheel, -8192..8191 */
int plat_modwheel(void);               /* the mod wheel, 0..127 */
int plat_pedal(void);                  /* the sustain pedal down: 1 */
void plat_pad_leds(const uint32_t *rgb);   /* 16 x 0xRRGGBB, by pad */
#endif
