/* SPDX-License-Identifier: GPL-3.0-only */
/* MOPE-1 platform on the FM-1 (FiMba-1's, FoMni's): plat.h over Felucca's HAL, panel map, USB rings and storage.
 * Part of the unity build (main.c), after the HAL, usb.c, storage.c and panel.c. */

uint32_t plat_ms(void) { return fm1_ms; }

uint32_t plat_buttons(void)
{
    uint32_t raw = fm1_in.buttons, out = 0, i;
    for (i = 0; i < NB; i++)
        if (raw & (1u << panel.btn[i]))
            out |= 1u << i;
#if BOARD_SMK37
    out |= (raw >> SMK_BTN_KNOB_BANK & 1u) << BX_KBANK | (raw >> SMK_BTN_FADER_BANK & 1u) << BX_FBANK |
           (raw >> SMK_BTN_LEFT & 1u) << BX_LEFT | (raw >> SMK_BTN_RIGHT & 1u) << BX_RIGHT;
#endif
    return out;
}

#if BOARD_SMK37
uint32_t plat_keys(void) { return fm1_in.knotes & ((1u << NKEYS) - 1u); }   /* the keys only (the pads are their own) */
#else
uint32_t plat_keys(void) { return fm1_in.notes & ((1u << NKEYS) - 1u); }
#endif

int32_t plat_enc(int role)
{
    if (role < 0 || role >= NE)
        return 0;
    return fm1_enc_take(panel.enc[role]) * panel.dir[role];
}

static volatile uint32_t master_q12 = 0;           /* (silent until the MASTER pot is read) */
uint32_t plat_master(void) { return master_q12; }

#if BOARD_SMK37
/* LEDs: one on / off a button (LED i = button i); the note keys have none. The pads: their own colours. */
void plat_leds(uint32_t buttons, uint32_t keys, uint32_t dim_keys)
{
    static const uint8_t BX_ID[NBX - NB] = {SMK_BTN_KNOB_BANK, SMK_BTN_FADER_BANK, SMK_BTN_LEFT, SMK_BTN_RIGHT};
    uint32_t i;
    (void)keys;
    (void)dim_keys;
    for (i = 0; i < NB; i++)
        fm1_led_key(panel.btn[i], (buttons >> i) & 1u);
    for (i = NB; i < NBX; i++)
        fm1_led_key(BX_ID[i - NB], (buttons >> i) & 1u);
}
static void led_pos_init(void) {}

void plat_pad_leds(const uint32_t *rgb)
{
    uint32_t p;
    for (p = 0; p < NPADS; p++)
        padled_set(p, (uint8_t)(rgb[p] >> 16), (uint8_t)(rgb[p] >> 8), (uint8_t)rgb[p]);
}

int plat_pad_event(void) { return (int)smk_pad_take(); }
int plat_pad_press(int pad) { return pad >= 0 && pad < NPADS ? fm1_in.pad_press[pad] : 0; }
int plat_key_event(void) { return (int)smk_extkey_take(); }
int plat_key_vel(int k) { return k >= 0 && k < NKEYS && fm1_in.key_vel[SMK_KEY_F3 + k] ? fm1_in.key_vel[SMK_KEY_F3 + k] : 100; }
int plat_fader(int i) { return i >= 0 && i < NFADERS && fm1_in.frames >= 200u ? fm1_in.fader[i] : -1; }
int plat_pedal(void) { return 0; }                 /* (not read yet: its polarity differs from pedal to pedal) */

/* the wheels (stock: mux C address 4 = pitch, 5 = mod), self-calibrating (genkigenki's Felucca port): the pitch
 * wheel's rest is its centre (taken at power-on, followed slowly while it rests), each wheel's range grows to what
 * it has reached (the travel is short: raw ~445..640 pitch, ~474..629 mod on a unit). Main loop. */
static int16_t smk_bend14;
static uint8_t smk_modw;
static void smk_wheels(void)
{
    enum { DEAD = 12, SPAN0 = 80, MOD_LO = 485, MOD_HI = 615 };
    static int32_t pc, plo, phi, mlo, mhi, rest;
    int32_t p = fm1_in.wheel[0], m = fm1_in.wheel[1], d, b, mw;
    if (fm1_in.frames < 300u)                     /* (the readings settle) */
        return;
    if (!pc) {
        pc = p;
        plo = p - SPAN0;
        phi = p + SPAN0;
        mlo = m < MOD_LO ? m : MOD_LO;
        mhi = m > MOD_HI ? m : MOD_HI;
    }
    plo = p < plo ? p : plo;
    phi = p > phi ? p : phi;
    mlo = m < mlo ? m : mlo;
    mhi = m > mhi ? m : mhi;
    d = p - pc;
    if (d > -DEAD && d < DEAD) {
        b = 0;
        if (++rest > 200) {                        /* resting: the centre follows a slow drift */
            pc += d > 0 ? 1 : d < 0 ? -1 : 0;
            rest = 0;
        }
    } else {
        rest = 0;
        b = d > 0 ? (d - DEAD) * 8191 / (phi - pc - DEAD > 1 ? phi - pc - DEAD : 1)
                  : (d + DEAD) * 8192 / (pc - plo - DEAD > 1 ? pc - plo - DEAD : 1);
        b = clamp(b, -8192, 8191);
    }
    mw = mhi - m <= DEAD ? 0 : (mhi - m - DEAD) * 127 / (mhi - mlo - DEAD > 1 ? mhi - mlo - DEAD : 1);
    smk_bend14 = (int16_t)b;
    smk_modw = (uint8_t)clamp(mw, 0, 127);
}
int plat_bend(void) { return smk_bend14; }
int plat_modwheel(void) { return smk_modw; }
#else
/* LEDs: the picture is built off-line and copied one byte per column (Felucca: clearing
 * and relighting would let the 10 kHz scan catch the dark gap and flicker) */
static uint8_t led_pos[FM1_NKEY];
static void led_pos_init(void)
{
    uint32_t id, p, r;
    for (id = 0; id < FM1_NKEY; id++) {
        led_pos[id] = 0xFF;
        for (p = 0; p < FM1_NCOL; p++)
            for (r = 1; r < 5u; r++)
                if (FM1_KEYMAP[r][p] == (int8_t)id)
                    led_pos[id] = (uint8_t)((p << 3) | r);
    }
}
void plat_leds(uint32_t buttons, uint32_t keys, uint32_t dim_keys)
{
    uint8_t nl[FM1_NCOL] = {0}, nd[FM1_NCOL] = {0};
    uint32_t i, c;
    for (i = 0; i < NB + NKEYS; i++) {
        uint32_t id = i < NB ? panel.btn[i] : 14u + (i - NB);
        int on = i < NB ? (buttons >> i) & 1u : (keys >> (i - NB)) & 1u;
        int dim = i >= NB && ((dim_keys >> (i - NB)) & 1u);
        uint8_t q = led_pos[id];
        if (q == 0xFF)
            continue;
        if (on)
            nl[q >> 3] |= (uint8_t)(1u << (q & 7u));
        else if (dim)
            nd[q >> 3] |= (uint8_t)(1u << (q & 7u));
    }
    for (c = 0; c < FM1_NCOL; c++) {
        fm1_led[c] = nl[c];
        fm1_led_dim[c] = nd[c];
    }
}

#endif

/* MIDI: Felucca's rings carry 4-byte USB-MIDI event packets, byte 0 = cable / CIN */
int plat_midi_in(uint32_t *pkt)
{
    if (mi_r == mi_w)
        return 0;
    *pkt = midi_in_q[mi_r % MQ];
    mi_r++;
    return 1;
}
void plat_midi_out(uint32_t pkt)                   /* the main loop and the audio ISR both send: one at a time */
{
    const uint32_t f = irq_save();
    midi_out_event(pkt);
    irq_restore(f);
}

int plat_store_load(uint32_t obj, void *dst, uint32_t max) { return flash_ok ? st_load(obj, dst, max) : -1; }
int plat_store_save(uint32_t obj, const void *src, uint32_t len) { return flash_ok ? st_save(obj, src, len) : -9; }

static volatile uint32_t audio_cpu_pct, audio_xruns;
uint32_t plat_cpu_pct(void) { return audio_cpu_pct; }
int plat_text(void) { return 0; }                  /* (no keyboard to type on) */
uint32_t plat_xruns(void) { return audio_xruns; }
