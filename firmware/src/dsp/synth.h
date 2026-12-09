/* SPDX-License-Identifier: GPL-3.0-only */
/* MOPE-1's instrument: a wavetable synth that is tired, and a drum machine that plays anyway.
 *
 *   VOICES  SY_NVOICE voices. Each: two wavetable oscillators (the same table, detuned apart and
 *           panned apart), a sine sub an octave down, a per-voice drift, a resonant low-pass (Simper's
 *           SVF) with drive, an amp ADSR and a mod envelope (attack-decay) on the cutoff.
 *   TABLES  SY_NTABLE tables of SY_NFRAME frames, generated at boot from harmonic recipes (no flash
 *           cost), mipmapped: 256 / 128 / 64 / 32 samples, fewer harmonics each, so nothing aliases.
 *           Position morphs between neighbouring frames.
 *   LFO     one, global: sine, triangle, square, saw, random; to position, cutoff, pitch or volume.
 *   FX      fry (drive and crush), chorus, the tears (a ping-pong delay, half rate, int16, each echo
 *           darker and thinner, a tape's wobble), the room (eight breathing walls: a feedback delay
 *           network), tape (saturation, wow, a darker top), limiter.
 *   DRUMS   synthesised: kick (808 and gabber), snare, clap, hats, perc, a sliding 808 bass. Styles,
 *           like an old toy keyboard's, but newer: drill, city pop, gabber... each a main bar, a
 *           fill, a tempo and a swing. The auto-bass plays the style's bass line on the lowest held key.
 *
 * Threads: sy_render() runs in the audio interrupt. Everything else posts commands that the render
 * drains at the start of a block. sy_tel is written by the render, read by the screen. Float only,
 * no libm: mopemath.h. */
#pragma once
#include <stdint.h>

#define SY_SR 44100.0f
#define SY_NVOICE 6                    /* raise once the FM-1's budget is measured */
#define SY_NTABLE 16
#define SY_NFRAME 8

/* parameters. All saved; ranges in sy_param_info(). New ones go at the end (old saves keep loading). */
enum {
    P_TABLE, P_POS, P_DETUNE, P_SUB,                 /* BODY:  the blob's shape */
    P_CUTOFF, P_RESO, P_ENVAMT, P_MODDEC,            /* EYES:  the filter */
    P_ATTACK, P_DECAY, P_SUSTAIN, P_RELEASE,         /* MOUTH: the amp envelope */
    P_LFORATE, P_LFODEPTH, P_LFOSHAPE, P_LFODEST,    /* VIBE:  the LFO */
    P_CHORUS, P_DELAY, P_TIME, P_FEEDBACK,           /* TEARS: chorus copies and the delay */
    P_REVERB, P_SIZE, P_FRY, P_TAPE,                 /* WALLS: the room, the fry, the tape */
    P_STYLE, P_TEMPO, P_DRUMS, P_BASS,               /* TAPE DECK: drums; MIX: their levels (Bass 0: no bass) */
    P_GLIDE, P_OCTAVE, P_MIDICH, P_MIDIOUT,          /* SETUP */
    P_TUNE, P_VOLUME,
    P_SYNTH, P_GUNK, P_SWING, P_HUMAN,               /* MIX: the voices' level, the texture; DECK: feel */
    P_ARPMODE, P_ARPRATE, P_ARPOCT, P_ARPGATE,       /* ARP */
    P_LOOPBARS,                                      /* LOOP: 1, 2 or 4 bars */
    P_BTABLE, P_BTUNE, P_BMEET, P_BLEVEL,            /* SHADOW: oscillator B (its table, semitones, how it meets A) */
    P_FTYPE, P_DRIVE,                                /* EYES: the filter's kind, a push into it */
    P_MATTACK, P_MWAVE,                              /* SIGH: the mod envelope's attack (0: the mouth's), its sweep of the table */
    P_LFO2RATE, P_LFO2DEPTH, P_LFO2SHAPE, P_LFO2DEST, /* TREMBLE: the second LFO */
    P_LEVEL,                                         /* each preset's loudness (+-80: +-19 dB), set by the presets */
    P_RTONE, P_DDARK,                                /* WALLS: the room's brightness; TEARS: how much darker each echo */
    P_CHRATE, P_CHDEPTH, P_CHWIDTH,                  /* COPIES: the chorus's speed, its depth, its width */
    P_CRACKLE, P_DUST,                               /* DUST: a record's crackle and hiss; the band narrowing (old, worn) */
    P_VMODE,                                         /* SETTINGS: how notes take voices (VM_*), part of the sound */
    P_TEMPOMODE, P_AMBI, P_BASSON, P_BSTYLE,         /* SETTINGS: one tempo or each beat's; the room's sound; the auto-bass, its way */
    P_CLOCK, P_PRESS,                                /* SETTINGS: whose tempo (CK_*); what pressing harder does (AT_*) */
    P_MEYES, P_MBITE, P_MNERVE, P_MROOM,             /* MACROS (HOME): the whole sound from one end to the other, 50 as it is made */
    P_SWIRL, P_SWRATE, P_SWDEPTH, P_SWFB,            /* SWIRL: a phaser, a flanger with more feedback */
    P_BURN, P_BNTONE, P_BNCRUSH, P_BNRATE,           /* BURN: a fuzz after the filter, its tone; fewer bits, a lower rate */
    P_MUMBLE, P_MBWAY, P_MBRANGE, P_MBRESO,          /* MUMBLE: a filter on it all that moves (MB_*: with the beat, an LFO, the playing) */
    P_NPARAMS
};
typedef struct {
    const char *name;
    int16_t lo, hi, def;
} sy_param_t;
const sy_param_t *sy_param_info(int i);

enum { LFO_SINE, LFO_TRI, LFO_SQUARE, LFO_SAW, LFO_RANDOM,
       LFO_RISE,                                         /* a slow rise, then a drop */
       LFO_DRIFT,                                        /* random, but smooth: a new place every cycle, glided to */
       LFO_STEPS,                                        /* four steps up */
       LFO_THROB,                                        /* two quick pulses, then rest: a heartbeat */
       LFO_NSHAPE };
/* the LFO's value for a shape at a phase 0..1 (DRIFT and RANDOM: from the two random places given) */
float sy_lfo_shape(int shape, float phase, float from, float to);
enum { ARP_UP, ARP_DOWN, ARP_UPDOWN, ARP_WANDER, ARP_STAB, ARP_NMODE };
#define ARP_NRATE 6                                 /* 1/4 1/8 1/8T 1/16 1/16T 1/32 */
/* where an LFO goes: the table's position, the eyes, the pitch, the volume, the shadow; then across the
 * tables, the detune, and the four effects' amounts */
enum { LD_POS, LD_CUTOFF, LD_PITCH, LD_VOLUME, LD_SHADOW, LD_TABLE, LD_DETUNE, LD_WALLS, LD_TEARS, LD_COPIES, LD_DUST,
       LD_SWIRL, LD_BURN, LD_MUMBLE, LD_BPITCH, LD_N };   /* (BPITCH: the shadow's pitch, +-an octave: a sync that sweeps) */   /* (the three newer effects: after DUST, so saved sounds keep theirs) */
enum { MB_BEAT, MB_LFO, MB_PLAY, MB_N };                             /* what moves MUMBLE's filter */
enum { MEET_MIX, MEET_FM, MEET_RING, MEET_SYNC, MEET_N };             /* how oscillator B meets A */
enum { VM_POLY, VM_MONO, VM_LEGATO, VM_UNISON, VM_N };                /* POLY: a voice a note; MONO: one, each note
                                                                         again; LEGATO: one, held notes slide; UNISON: four on one note */
enum { TM_GLOBAL, TM_BEAT, TM_N };
enum { MO_OFF, MO_KEYS, MO_NOTES, MO_ALL, MO_N };                     /* MIDI out: nothing; the keys; + the arpeggiator and
                                                                         the loop; + the auto-bass (the next channel) and the drums (10) */
enum { CK_OWN, CK_FOLLOW, CK_LEAD, CK_N };                            /* the tempo: its own; a MIDI clock's; its own, sent out */
enum { AT_OFF, AT_VIBRATO, AT_FILTER, AT_WAVE, AT_LFO, AT_N };        /* aftertouch: nothing, vibrato, the eyes open, the
                                                                         position, the LFOs deeper */                                    /* one tempo for every beat, or each beat its own */
enum { AM_RAIN, AM_FOREST, AM_URBAN, AM_OFFICE, AM_SEA, AM_N };       /* the room's sound (Gunk: how much) */
enum { BS_BEAT, BS_ROOT, BS_PULSE, BS_OCTAVES, BS_FOLLOW, BS_N };     /* the auto-bass: the beat's own line, one long note
                                                                         a chord, 8ths, 8ths with the octave, your lowest note on the kicks */
enum { FT_LOW, FT_BAND, FT_HIGH, FT_NOTCH, FT_COMB, FT_VOWEL, FT_N };   /* the filter's kinds (VOWEL: two formants) */
void sy_vowel(float x, float *f1, float *f2);       /* FT_VOWEL: its formants (Hz) at x 0..1, A E I O U */

/* drum styles: each named after its genre, sadly (Grief drill, Empty city pop, Gloom gabber, Missed phonk
 * call, Jersey cry club, Heartbreakcore, Amapia-no, Cold footwork, Dembow out, Vaporweep, Hyperflop,
 * Funeral bossa, Office ambivalent). The bass under them is always in a minor key (synth.c). */
enum {
    ST_DRILL, ST_CITYPOP, ST_GABBER, ST_PHONK, ST_JERSEY, ST_BREAKCORE, ST_AMAPIANO, ST_FOOTWORK,
    ST_DEMBOW, ST_VAPOR, ST_HYPERPOP, ST_FUNERAL, ST_OFFICE, ST_N
};
const char *sy_style_name(int s);
/* a drum style's step, as written (synth.c): track 0 kick 1 snare 2 clap 3 hat 4 open hat 5 perc 6 bass;
 * fill 0 the main bar, 1 the fill. '.' nothing; x o - hits; bass: digits, letters, _ */
enum { SY_TR_KICK, SY_TR_SNARE, SY_TR_CLAP, SY_TR_HAT, SY_TR_OHAT, SY_TR_PERC, SY_TR_BASS, SY_TR_N };
char sy_style_step(int s, int track, int fill, int step);
int sy_style_steps(int s);
int sy_style_tempo(int s);                         /* its usual tempo, bpm */
#define SY_ECHO_N 7                                /* the delay's Time: sixteenths .. dotted quarters */
int sy_echo_div(int time);                         /* which of them Time (0..100) is */

extern const char *const SY_TABLE_NAME[SY_NTABLE];

/* ---- commands (main loop -> render). The main loop is the only producer. */
void sy_init(void);                                 /* builds the tables: ~a few 100 ms on the device */
extern void (*sy_boot_tick)(void);                  /* if set, called during sy_init (feed the watchdog) */
void sy_set(int param, int value);
void sy_note_on(int note, int vel);                 /* MIDI note 0..127 (the octave is the caller's) */
void sy_note_off(int note);
void sy_bend(int v);                                /* -8192..8191: +-2 semitones */
void sy_mod(int v);                                 /* mod wheel 0..127: adds to position */
void sy_drums(int on);                              /* the tape deck: play / stop (starts on a bar) */
void sy_arp(int on);                                /* the arpeggiator: held notes become its pattern */
void sy_sustain(int on);                            /* the pedal (CC 64): notes let go keep sounding until it is up */
void sy_press(int v);                               /* aftertouch 0..127: P_PRESS says what it moves */
void sy_clock_bpm(int bpm_x100);                    /* a MIDI clock's tempo (bpm x 100; 0: none, its own again) */
void sy_clock_pos(int beat, int frac);              /* where that clock is now: beats since its Start (mod 1024), 1/10000s */
void sy_clock_start(void);                          /* its Start: the band from the top, now */
/* MIDI the engine sends itself (the arpeggiator, the loop, the bass, the drums, the clock), from the
 * render: 4-byte USB-MIDI packets, as plat_midi_out takes them. 0: none. */
extern void (*sy_midi_out)(uint32_t pkt);
int sy_arp_held(uint8_t *out, int max);

/* ---- the loop: what you play, recorded against the drums' clock, played back with them. 192 ticks a
 * bar (a 1/16 is 12); 1, 2 or 4 bars (P_LOOPBARS). REC while stopped: a bar's count-in, then it records;
 * while playing: it records at once, on top (overdub). Notes snap to the 1/16 grid. */
#define SY_TPB 192                                  /* ticks a bar */
#define SY_LOOP_MAX 150                             /* notes in the loop (a pattern: four are saved) */
typedef struct {
    uint16_t t;                                     /* where it starts, ticks from the loop's start */
    uint8_t note, vel, len, flags;                  /* len: ticks (up to 255), flags: the engine's */
} sy_ev_t;
void sy_rec(int on);                                /* record on / off (off and stopped: a count-in, then on) */
void sy_loop_undo(void);                            /* the loop as it was before this take */
void sy_loop_clear(void);
void sy_loop_step(int step, int note);              /* a 1/16 step: a note there, or none (toggles) */
void sy_loop_select(int step);                      /* a step chosen (-1: none): the knobs edit it */
void sy_loop_nudge(int field, int delta);           /* 0 note, 1 length, 2 velocity: the chosen step's notes, or
                                                     * with none chosen the whole loop's */
void sy_loop_note(int step, int note);              /* one note at a step: there, it goes; not, it comes (a chord's
                                                     * notes one by one) */
void sy_loop_len(int step, int note, int delta);    /* that one note longer or shorter */
void sy_loop_load(const sy_ev_t *ev, int n);        /* from a saved project (ev stays valid until drained) */
int sy_loop_copy(sy_ev_t *dst, int max);            /* into a project, to save */
/* PATTERNS: the saved loops, the engine's to swap (where they live: set once). A swap waits for the bar
 * with the band playing (at once when stopped): the loop playing goes back into slot out (SY_PAT_NONE: it
 * is dropped), slot in comes in from its first bar, with its bars (P_LOOPBARS' 0..2) */
#define SY_PATS 4
#define SY_PAT_NONE 15
void sy_loop_slots(sy_ev_t (*ev)[SY_LOOP_MAX], uint16_t *n);
void sy_loop_swap(int out, int in, int bars);
/* MUTES (live, not saved): a bit each, the drums, the bass, the loop */
enum { SY_MUTE_DRUMS = 1, SY_MUTE_BASS = 2, SY_MUTE_LOOP = 4 };
void sy_mute(int mask);
#if BOARD_SMK37
void sy_hit(int track, int vel);                    /* a drum by hand (SY_TR_KICK .. SY_TR_PERC), velocity 1..127 */
#endif
const sy_ev_t *sy_loop_events(int *n);              /* for the screen: read-only, may change under you */             /* the notes it is cycling, low to high (for the screen) */
int sy_arp_note(int held_n, int seq);               /* the note it plays at step seq over held_n notes (-1: a rest; STAB: the lowest) */
void sy_panic(void);
/* the punches: FX held, a key held, an effect on the whole mix while it is held. The buffer ones (HALF ..
 * GRAIN) play one at a time (the last one held); the others stack on top. */
enum { PU_HALF, PU_DOUBLE, PU_STOP, PU_REVERSE, PU_REPEAT, PU_STUTTER, PU_GATE, PU_GRAIN, PU_CRUSH, PU_SWEEP, PU_WASH,
       PU_WOBBLE, PU_N };
/* the ones that play from the buffer (one at a time); the rest (GATE, CRUSH .. WOBBLE) work on the sound as it is */
#define PU_IS_BUF(fx) ((fx) <= PU_GRAIN && (fx) != PU_GATE)
/* on: 0 let go; held: 1 + PM_* (the white keys beside its key: MORE, stronger; TWIST, another way) */
enum { PM_MORE = 1, PM_TWIST = 2 };
int sy_queue_room(void);                             /* room in the commands' queue (the UI resends after a flood) */
void sy_punch(int fx, int on);
/* each punch's two knobs, 0..15, the ones a DJ rides: HALF/DOUBLE how far, STOP how long, a roll's length,
 * the gate's rate, the sweep's length... (K1 the main one, K2 the other) */
#define PU_KN 2
#define PU_KMAX 15
extern const uint8_t SY_PUNCH_KDEF[PU_N][PU_KN];
void sy_punch_knob(int fx, int k, int v);
/* HALF, DOUBLE: how fast the buffer is read (0.5: half speed) for its knob 1 (0..PU_KMAX) and the whites beside it
 * held (PM_*): MORE twice as far, TWIST in threes, together both; never past an eighth or four times */
float sy_punch_speed(int fx, int k0, int mods);
void sy_fade_in(uint32_t ms);                       /* everything up from silence over ms (power-on) */
void sy_load(int pct);                              /* the last block's time, % of its budget (the device's): over 88, a voice goes */

/* the render (audio ISR): n stereo frames, 24-bit in int32; gain Q12 (the MASTER pot) */
void sy_render(int32_t *out_lr, uint32_t n, uint32_t gain_q12);

/* the shape of a table at a position (0..1), one cycle, phase 0..1: what the screen draws. Read-only
 * tables, safe from any thread once sy_init has run. */
float sy_shape(int table, float pos, float phase);

/* ---- state for the screen (written by the render) */
#define SY_SCOPE 64
typedef struct {
    float amp_env;                /* the loudest voice's amp envelope, 0..1 */
    float mod_env;                /* its mod envelope, 0..1 */
    float lfo;                    /* -1..1 */
    float lfo_phase;              /* 0..1 */
    float lfo2, lfo2_phase;       /* the second LFO (TREMBLE), the same way */
    float shadow;                 /* oscillator B's level now (with the LFOs), 0..1 */
    float wave_env;               /* the loudest voice's sweep of the table (SIGH), -1..1 */
    float wave_pos;               /* where in the table it is now, with every modulation, 0..1 */
    float wave_tbl;               /* which table, with the LFOs scanning across them (0..15, between two: both) */
    uint16_t punch;               /* the punches sounding (a bit each, PU_*; still fading out: still set) */
    int8_t punch_buf;             /* the buffer punch playing (PU_IS_BUF), -1 none */
    float punch_wet;              /* how much of it is heard, 0..1 */
    float punch_ph;               /* where in its slice, gate step or stop it is, 0..1 */
    float punch_k;                /* STOP: the speed left; SWEEP: how closed; WASH: how held */
    uint8_t punch_mod[PU_N];      /* each one's PM_* now */
    uint16_t punch_wait;          /* pressed, waiting for the band's next step (a bit each) */
    float punch_gate;             /* GATE: how open, 0..1 */
    uint8_t amp_stage;            /* the loudest voice's envelope: 0 off, 1 attack, 2 decay, 3 sustain, 4 release */
    float out_peak;               /* the output's peak over the last block, before the limiter */
    float echo;                   /* what the delay is sending back, 0..~1 */
    float verb;                   /* the reverb's level, 0..~1 */
    float scope[SY_SCOPE];        /* the last block, the voices alone, one point per 4 frames */
    uint32_t clips;               /* blocks the limiter had to fight */
    uint32_t notes, steals;       /* notes started, voices stolen (counters) */
    uint32_t kick_n, snare_n, hat_n, perc_n, bass_n;   /* drum hits (counters) */
    uint8_t voices;               /* voices sounding */
    uint8_t gates;                /* keys held down in the voices */
    uint8_t step, bar;            /* the drums: the step in the bar, bars played */
    uint8_t steps;                /* steps in this style's bar */
    uint8_t drums_on, style;      /* playing, the style playing (a new one waits for the bar) */
    int16_t last_note;            /* the newest note, -1 none */
    int16_t bass_note;            /* the auto-bass's last note (MIDI), -1 none */
    uint32_t dropped;             /* commands lost to a full queue */
    float lvl[4];                 /* the mixer: voices, drums, bass, gunk; each its peak over the last block */
    float busy;                   /* the output's peak without the gunk (is anything playing?) */
    uint8_t arp_on;
    uint32_t arp_seq;             /* steps the arpeggiator has played */
    int16_t arp_note;             /* sounding now, -1 none */
    uint8_t rec;                  /* the loop: 0 not recording, 1 counting in, 2 recording */
    uint8_t count;                /* the count-in's beat, 0..3 */
    uint16_t loop_pos;            /* the loop's playhead, ticks */
    uint16_t loop_ticks;          /* its length, ticks */
    uint16_t loop_n;              /* notes in it */
    int16_t loop_sel;             /* the last stepped step (1/16s), -1 none */
    uint32_t loop_ver;            /* changes whenever the loop does (to save it) */
    uint8_t pattern;              /* the pattern playing (SY_PAT_NONE: none yet) */
    int8_t pattern_next;          /* the one waiting for the bar, -1 none */
    uint8_t mute;                 /* SY_MUTE_* */
    uint16_t ext_bpm;             /* following a MIDI clock: its tempo x 10, 0 not */
    float clock_err;              /* following one: how far the band is from it, ms (+ behind) */
    uint32_t clocks_out;          /* MIDI clocks sent (counter) */
    uint8_t sustain;              /* the pedal is down */
    float press;                  /* aftertouch now, 0..1 */
} sy_tel_t;
extern volatile sy_tel_t sy_tel;
