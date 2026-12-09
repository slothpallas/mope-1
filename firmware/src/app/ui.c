/* SPDX-License-Identifier: GPL-3.0-only */
/* MOPE-1 UI: the panel and the screen. Part of the unity build (after gfx.c and project.c); the host
 * simulator includes it too. (Its frame, knob acceleration and autosave, is FiMba-1's and FoMni's.)
 *
 * No menus. Hold a part's button: its drawer opens and the four knobs turn that part; let go and it
 * slides away, the knobs back on the body (turning one then shows the body's drawer a moment):
 *
 *   HOME  BODY       Table  Position  Detune  Sub
 *   EDIT  EYES       Cutoff  Reso  Env amount  Mod decay
 *   ENV   MOUTH      Attack  Decay  Sustain  Release
 *   LFO   VIBE       Rate  Depth  Shape  Destination
 *   SEL   WALLS      Reverb  Size  Tone  Rain; again TEARS (the delay), COPIES (chorus), DUST (an old record), SWIRL, BURN, MUMBLE
 *   FX    PUNCH      held (or pressed twice): the black keys punch, the whites beside one change it
 *   SEQ   LOOP       full screen: the cursor's Step and Note, the note's Length, the loop's Bars
 *         held (or pressed twice): the 16 white keys are its steps, OCT- / OCT+ its bars
 *   SEQ again: TAPE DECK  Style  Tempo  Swing  Human
 *   GLO   MIXER      Voice  Drums  Bass  Gunk (the room's texture: rain, crackle; louder when idle)
 *   GLO tap, then hold: SETUP  Glide  MIDI channel  MIDI out  Tune
 *   ARP   ARP        Mode  Rate  Octaves  Gate (a tap: the arpeggiator on / off; held: its page)
 *
 *   ALGORITHM  the instrument: only its wave (the table)   PRESETS  a whole saved sound (wave, filter,
 *   envelope, LFO, effects; its card shows what it brought)   SELECT  the drum tape (style)
 *   A page button opens that part's schematic under the blob (the envelope's shape, the LFO's wave, the
 *   filter's curve...); HOME again, or a while untouched, hides it: the blob alone, bigger
 *   PLAY    the band on / off (drums, bass, the loop)
 *   REC     record what you play into the loop: stopped, after a bar's count-in; playing, at once, on top
 *           HOME + REC: undo the take    SAVE + REC: clear the loop
 *   ARP     the arpeggiator
 *   OCT- / OCT+  the octave          SAVE  saves (held: back to the defaults?)
 *   The 27 keys play F3..G5. The lowest and the highest together: it gives up. */

enum { PG_BODY, PG_EYES, PG_MOUTH, PG_VIBE, PG_TEARS, PG_WALLS, PG_DECK, PG_SETUP, PG_MIX, PG_ARP, PG_LOOP,
       PG_SHADOW, PG_SIGH, PG_TREMBLE, PG_COPIES, PG_DUST, PG_PUNCH, PG_SAVE, PG_MACRO, PG_SWIRL, PG_BURN, PG_MUMBLE, NPAGES };
static const char *const PAGE_NAME[NPAGES] = {"BODY", "EYES", "MOUTH", "VIBE", "TEARS", "WALLS", "TAPE DECK", "SETTINGS",
                                              "MIXER", "ARP", "LOOP", "SHADOW", "SIGH", "TREMBLE", "COPIES", "DUST",
                                              "PUNCH", "SAVE AS", "MACROS", "SWIRL", "BURN", "MUMBLE"};
/* the button that opens it (PG_SAVE: none, SAVE's own flow opens it) */
#define B_NONE 255
static const uint8_t PAGE_BTN[NPAGES] = {B_HOME, B_EDIT, B_ENV, B_LFO, B_SEL, B_SEL, B_SEQ, B_GLO, B_GLO, B_ARP, B_SEQ,
                                         B_HOME, B_ENV, B_LFO, B_SEL, B_SEL, B_FX, B_NONE, B_HOME, B_SEL, B_SEL, B_SEL};
/* the next of its button's pages (pressed again, this one open), round: -1 none. SEL goes round seven:
 * the walls, the tears, the copies, the dust, the swirl, the burn, the mumble. HOME: the macros, the body,
 * the shadow. */
static const int8_t PAGE_AGAIN[NPAGES] = {PG_SHADOW, -1, PG_SIGH, PG_TREMBLE, PG_COPIES, PG_TEARS, PG_LOOP, PG_MIX, PG_SETUP,
                                          -1, PG_DECK, PG_MACRO, PG_MOUTH, PG_VIBE, PG_DUST, PG_SWIRL, -1, -1, PG_BODY,
                                          PG_BURN, PG_MUMBLE, PG_WALLS};
/* which of its button's pages it is (0 its first), and its bit in proj.seen (found: no more nudges) */
static const uint8_t PAGE_NTH[NPAGES] = {1, 0, 0, 0, 1, 0, 1, 1, 0, 0, 0, 2, 1, 1, 2, 3, 0, 0, 0, 4, 5, 6};
static const uint8_t PAGE_SEEN_BIT[NPAGES] = {0, 0, 0, 0, 32, 0, 16, 8, 0, 0, 0, 1, 2, 4, 64, 128, 0, 0, 0, 0, 0, 0};
/* the knobs' names, under their meters in the schematic */
static const char *const PAGE_LABEL[NPAGES][4] = {
    {"WAVE", "POS", "DTUN", "SUB"}, {"CUT", "RES", "TYPE", "DRIV"}, {"ATK", "DEC", "SUS", "REL"},
    {"RATE", "DPTH", "SHPE", "DEST"}, {"DLY", "TIME", "FDBK", "DARK"}, {"VERB", "SIZE", "TONE", "RAIN"},
    {"STYL", "BPM", "SWNG", "HUMN"}, {"MOVE", "SET", "", ""}, {"BPM", "VOX", "DRUM", "BASS"},
    {"MODE", "RATE", "OCT", "GATE"}, {"STEP", "NOTE", "LEN", "BARS"},
    {"WAVE", "TUNE", "MEET", "LVL"}, {"ATK", "DEC", "WAVE", "EYES"}, {"RATE", "DPTH", "SHPE", "DEST"},
    {"CHOR", "RATE", "DPTH", "WIDE"}, {"TAPE", "CRKL", "DUST", "FRY"}, {"", "", "", ""}, {"MOVE", "ABC", "NEW", "SLOT"},
    {"EYES", "BITE", "NERVE", "ROOM"}, {"SWRL", "RATE", "DPTH", "FDBK"}, {"BURN", "TONE", "CRSH", "RATE"},
    {"MMBL", "WAY", "RNGE", "RESO"}};
#define STAY_MS 3000u                  /* a drawer stays this long after the last touch (a press, a turn) */
#define DOUBLE_MS 350u                 /* a part's button pressed twice this fast: its page stays until HOME */
#define LIST_MS 70u                    /* SETTINGS: a row (a word) a step, no quicker than this */
#define TAP_MS 300u                    /* ARP let go sooner: a tap (on / off), not a look at its page */
#define K_NONE 255
static const uint8_t PAGE_KNOB[NPAGES][4] = {
    {P_TABLE, P_POS, P_DETUNE, P_SUB},
    {P_CUTOFF, P_RESO, P_FTYPE, P_DRIVE},
    {P_ATTACK, P_DECAY, P_SUSTAIN, P_RELEASE},
    {P_LFORATE, P_LFODEPTH, P_LFOSHAPE, P_LFODEST},
    {P_DELAY, P_TIME, P_FEEDBACK, P_DDARK},          /* the tears: the delay */
    {P_REVERB, P_SIZE, P_RTONE, P_GUNK},             /* the walls: the room, its rain */
    {P_STYLE, P_TEMPO, P_SWING, P_HUMAN},
    {P_GLIDE, P_MIDICH, P_MIDIOUT, P_TUNE},
    {P_TEMPO, P_SYNTH, P_DRUMS, P_BASS},             /* the mixer: the one tempo, the levels */
    {P_ARPMODE, P_ARPRATE, P_ARPOCT, P_ARPGATE},
    {K_NONE, K_NONE, K_NONE, P_LOOPBARS},            /* the loop: the stepped step's note, length, velocity */
    {P_BTABLE, P_BTUNE, P_BMEET, P_BLEVEL},          /* the shadow: oscillator B */
    {P_MATTACK, P_MODDEC, P_MWAVE, P_ENVAMT},        /* the sigh: the mod envelope, to the table and the eyes */
    {P_LFO2RATE, P_LFO2DEPTH, P_LFO2SHAPE, P_LFO2DEST},   /* the tremble: the second LFO */
    {P_CHORUS, P_CHRATE, P_CHDEPTH, P_CHWIDTH},      /* the copies: the chorus */
    {P_TAPE, P_CRACKLE, P_DUST, P_FRY},              /* the dust: an old record */
    {K_NONE, K_NONE, K_NONE, K_NONE},                /* the punch: the keys, not the knobs */
    {K_NONE, K_NONE, K_NONE, K_NONE},                /* save as: its own knobs (the name, the slot) */
    {P_MEYES, P_MBITE, P_MNERVE, P_MROOM},           /* the macros: the whole sound, four ways */
    {P_SWIRL, P_SWRATE, P_SWDEPTH, P_SWFB},          /* the swirl: a phaser, a flanger */
    {P_BURN, P_BNTONE, P_BNCRUSH, P_BNRATE},         /* the burn: a fuzz after the filter; fewer bits, a lower rate */
    {P_MUMBLE, P_MBWAY, P_MBRANGE, P_MBRESO},        /* the mumble: a filter over it all that moves */
};
_Static_assert(sizeof PAGE_KNOB / sizeof PAGE_KNOB[0] == NPAGES && sizeof PAGE_LABEL / sizeof PAGE_LABEL[0] == NPAGES &&
                   sizeof PAGE_NAME / sizeof PAGE_NAME[0] == NPAGES && sizeof PAGE_BTN == NPAGES && sizeof PAGE_AGAIN == NPAGES &&
                   sizeof PAGE_NTH == NPAGES && sizeof PAGE_SEEN_BIT == NPAGES,
               "a row for every page");
#define SAVE_HOLD_MS 1500u
#define RESET_ASK_MS 5000u
#define KEY0_NOTE 53                   /* the lowest key, F3 */

/* moods: the presets, Table .. Tape (P_TABLE .. P_TAPE) */
/* The presets: whole sounds (Table .. Tape, P_TABLE .. P_TAPE), plus an octave and a glide, in six
 * kinds. Columns: table pos detune sub | cutoff reso env mdecay | A D S R | lfo rate depth shape dest |
 * chorus delay time feedback | reverb size fry tape; then B table, B tune, B meets, B level | filter, drive |
 * mod attack, env wave | lfo2 rate depth shape dest | level (each preset's loudness, evened out) */
enum { CAT_PAD, CAT_KEYS, CAT_PLUCK, CAT_LEAD, CAT_BASS, CAT_FX, CAT_VOX, NCAT };
static const char *const CAT_NAME[] = {"PAD", "KEYS", "PLUCK", "LEAD", "BASS", "FX", "VOX"};
_Static_assert(sizeof CAT_NAME / sizeof CAT_NAME[0] == NCAT, "a name for each");
#define MOOD_N (P_TAPE + 1)
#define MOOD_X (P_LEVEL - P_BTABLE + 1)
#define MOOD_NN (P_VMODE - P_RTONE + 1)
#define MOOD_NF (P_MBRESO - P_SWIRL + 1)
typedef struct {
    const char *name;
    uint8_t cat;
    int8_t oct, glide;
    int8_t v[MOOD_N];
    int8_t x[MOOD_X];                    /* the second pages and the level: B table .. LFO2 dest, Level */
    uint8_t hn;                          /* 1: its own newer effect knobs (n); 0: as they come */
    int8_t n[MOOD_NN];                   /* walls' tone, tears' dark, copies' rate depth width, crackle, dust, voices */
    uint8_t hf;                          /* 1: its own SWIRL, BURN, MUMBLE (f); 0: none of them */
    int8_t f[MOOD_NF];                   /* swirl rate depth feedback | burn tone crush rate | mumble way range reso */
} mood_t;
static const mood_t MOODS[] = {
    {"MONDAY", CAT_PAD, 0, 0, {0, 20, 25, 30, 58, 20, 35, 45, 10, 50, 60, 50, 30, 12, 0, 0, 30, 22, 50, 45, 38, 62, 0, 20},
     {9, 12, 0, 20, 0, 0, 0, 0, 55, 0, 1, 2, -3}, 0, {0}, 0, {0}},
    {"3AM", CAT_PAD, 0, 0, {1, 40, 15, 30, 52, 35, 50, 55, 35, 60, 75, 65, 15, 30, 0, 0, 45, 35, 65, 55, 60, 85, 0, 25},
     {0, 7, 0, 25, 0, 0, 60, 30, 20, 15, 0, 3, -2}, 0, {0}, 0, {0}},
    {"RAIN AGAIN", CAT_PAD, 0, 0, {4, 60, 35, 25, 50, 25, 40, 50, 20, 55, 50, 70, 20, 25, 1, 1, 50, 45, 55, 65, 55, 80, 0, 30},
     {0, -12, 0, 0, 0, 0, 0, -40, 70, 20, 4, 1, 0}, 0, {0}, 0, {0}},
    {"CHURCH OF NOTHING", CAT_PAD, 0, 0, {6, 80, 40, 10, 60, 15, 20, 60, 60, 70, 90, 85, 10, 15, 0, 0, 60, 30, 70, 50, 85, 98, 0, 10},
     {6, -12, 0, 35, 0, 0, 0, 0, 10, 15, 0, 0, -15}, 0, {0}, 0, {0}},
    {"MOOD SWING", CAT_PAD, 0, 0, {10, 20, 20, 10, 84, 20, 20, 40, 3, 60, 80, 45, 25, 70, 6, 5, 20, 20, 50, 35, 35, 60, 0, 0},
     {0, -12, 0, 0, 0, 0, 0, 0, 35, 60, 1, 0, -12}, 0, {0}, 1, {35, 20, 70, 35, 0, 60, 0, 0, 0, 0, 60, 50}},
    {"SEEN 2:14", CAT_PAD, 0, 0, {9, 45, 30, 10, 42, 15, 25, 55, 45, 60, 75, 75, 12, 30, 6, 0, 55, 30, 60, 50, 55, 85, 0, 15},
     {0, -12, 0, 0, 3, 0, 70, 50, 55, 0, 1, 2, 7}, 0, {0}, 0, {0}},
    {"OVERTIME", CAT_KEYS, 0, 0, {2, 50, 15, 30, 74, 20, 45, 45, 0, 55, 55, 30, 30, 30, 1, 0, 55, 0, 50, 35, 15, 40, 0, 0},
     {0, -12, 0, 0, 0, 0, 0, 0, 20, 35, 6, 11, 25}, 1, {50, 50, 35, 60, 100, 0, 0, 0}, 1, {25, 15, 60, 35, 0, 60, 0, 0, 0, 0, 60, 50}},
    {"SCREENSAVER", CAT_KEYS, 0, 0, {5, 30, 10, 0, 62, 35, 25, 40, 0, 60, 75, 40, 45, 65, 6, 5, 25, 40, 50, 50, 30, 55, 0, 0},
     {0, -12, 0, 0, 1, 0, 10, 60, 58, 60, 7, 0, 35}, 0, {0}, 0, {0}},
    {"PAPER JAM", CAT_KEYS, 0, 0, {0, 100, 25, 0, 58, 15, 60, 35, 0, 45, 60, 22, 30, 0, 0, 0, 20, 0, 50, 35, 15, 35, 0, 0},
     {0, -12, 0, 0, 0, 20, 10, 0, 25, 30, 1, 1, 18}, 0, {0}, 0, {0}},
    {"LEFT ON READ", CAT_KEYS, 0, 0, {6, 30, 10, 0, 78, 10, 10, 30, 0, 45, 45, 30, 40, 12, 0, 3, 20, 40, 40, 60, 25, 70, 0, 10},
     {8, 12, 0, 15, 0, 15, 0, -30, 55, 0, 1, 2, 18}, 0, {0}, 0, {0}},
    {"ORGAN DONOR", CAT_KEYS, 0, 0, {6, 30, 8, 50, 85, 5, 0, 40, 0, 30, 100, 8, 68, 15, 0, 3, 45, 0, 50, 35, 18, 40, 0, 0},
     {0, -12, 0, 0, 0, 25, 0, 0, 55, 0, 1, 2, -23}, 1, {50, 50, 60, 55, 100, 0, 0, 0}, 0, {0}},
    {"OPEN PLAN", CAT_KEYS, 0, 0, {0, 30, 20, 25, 58, 15, 45, 35, 1, 55, 30, 40, 45, 15, 0, 0, 40, 20, 40, 30, 30, 45, 5, 15},
     {0, 12, 1, 25, 0, 0, 0, 0, 15, 30, 6, 5, 33}, 0, {0}, 0, {0}},
    {"MUSIC BOX", CAT_KEYS, 0, 0, {13, 20, 5, 0, 65, 15, 25, 30, 1, 45, 40, 50, 30, 0, 0, 2, 20, 35, 45, 40, 45, 65, 0, 20},
     {13, 24, 0, 30, 0, 0, 0, 0, 55, 0, 1, 2, 34}, 0, {0}, 0, {0}},
    {"GLASS OFFICE", CAT_KEYS, 0, 0, {8, 35, 12, 10, 68, 15, 30, 35, 1, 55, 45, 55, 40, 10, 1, 1, 45, 25, 40, 35, 40, 55, 0, 5},
     {8, 19, 1, 20, 0, 0, 0, 0, 55, 0, 1, 2, 22}, 0, {0}, 0, {0}},
    {"DOORBELL", CAT_KEYS, 0, 0, {0, 0, 5, 0, 90, 5, 0, 40, 0, 60, 0, 55, 30, 0, 0, 0, 15, 25, 50, 35, 35, 60, 0, 0},
     {0, 19, 1, 65, 0, 0, 0, -40, 40, 30, 5, 4, 30}, 0, {0}, 0, {0}},
    {"NPC", CAT_PLUCK, 0, 0, {2, 55, 0, 45, 72, 30, 45, 25, 2, 40, 62, 20, 60, 10, 2, 0, 0, 15, 30, 30, 15, 30, 0, 10},
     {2, 7, 3, 40, 0, 0, 0, 0, 55, 0, 1, 2, 4}, 0, {0}, 0, {0}},
    {"READ RECEIPT", CAT_PLUCK, 0, 0, {3, 50, 10, 30, 76, 35, 60, 25, 1, 35, 10, 30, 0, 0, 0, 0, 20, 40, 45, 50, 30, 55, 0, 10},
     {0, -12, 0, 0, 4, 0, 0, 0, 55, 0, 1, 2, 57}, 0, {0}, 0, {0}},
    {"BUBBLE WRAP", CAT_PLUCK, 1, 0, {1, 70, 5, 30, 72, 40, 80, 30, 1, 58, 20, 25, 70, 20, 4, 0, 10, 30, 25, 35, 25, 40, 0, 0},
     {0, -12, 0, 0, 0, 20, 0, 60, 55, 0, 1, 2, 38}, 0, {0}, 0, {0}},
    {"TYPING...", CAT_PLUCK, 0, 0, {13, 70, 5, 25, 74, 25, 60, 24, 0, 44, 20, 25, 0, 0, 0, 0, 10, 40, 30, 45, 25, 40, 0, 20},
     {3, 12, 0, 20, 0, 0, 0, 0, 55, 0, 1, 2, 59}, 0, {0}, 0, {0}},
    {"ICICLE", CAT_PLUCK, 0, 0, {14, 60, 8, 30, 78, 30, 62, 25, 0, 46, 20, 30, 0, 0, 0, 0, 15, 45, 50, 50, 40, 65, 0, 5},
     {14, 24, 0, 30, 0, 0, 0, 0, 55, 0, 1, 2, 47}, 0, {0}, 0, {0}},
    {"MAIN CHARACTER", CAT_LEAD, 0, 25, {7, 55, 25, 20, 70, 35, 40, 50, 3, 50, 75, 35, 45, 8, 0, 2, 25, 35, 45, 40, 30, 50, 10, 10},
     {7, -12, 0, 35, 0, 30, 0, 0, 30, 35, 6, 0, -15}, 0, {0}, 0, {0}},
    {"LOW BATTERY", CAT_LEAD, 0, 10, {4, 80, 15, 10, 90, 35, 45, 40, 1, 40, 80, 40, 55, 20, 0, 2, 20, 30, 55, 45, 15, 60, 0, 40},
     {0, -12, 0, 0, 0, 30, 0, 0, 25, 20, 7, 3, -38}, 0, {0}, 0, {0}},
    {"DEEP FRIED", CAT_LEAD, 0, 0, {5, 70, 30, 50, 80, 55, 40, 40, 2, 45, 70, 30, 70, 40, 3, 1, 20, 10, 20, 20, 20, 40, 62, 20},
     {5, 7, 1, 35, 0, 70, 0, 0, 55, 0, 1, 2, -8}, 0, {0}, 0, {0}},
    {"CRY ON THE FLOOR", CAT_LEAD, 0, 0, {10, 50, 30, 15, 66, 45, 40, 45, 3, 50, 80, 40, 45, 40, 5, 0, 30, 35, 45, 45, 35, 55, 15, 15},
     {10, 12, 0, 25, 0, 0, 40, 40, 60, 6, 0, 2, 8}, 0, {0}, 0, {0}},
    {"BENT OUT OF SHAPE", CAT_LEAD, 0, 0, {12, 40, 20, 15, 82, 30, 45, 40, 2, 45, 75, 35, 50, 35, 7, 0, 25, 30, 40, 35, 18, 50, 10, 15},
     {12, 5, 3, 50, 0, 20, 20, 50, 40, 40, 1, 14, -26}, 0, {0}, 0, {0}},
    {"DRAMA", CAT_LEAD, 0, 30, {15, 100, 25, 10, 96, 30, 45, 45, 1, 50, 80, 25, 55, 20, 1, 1, 30, 25, 50, 50, 18, 60, 15, 10},
     {15, -12, 0, 40, 0, 45, 0, 0, 30, 25, 6, 0, -27}, 0, {0}, 0, {0}},
    {"SUB-PAR", CAT_BASS, -1, 0, {0, 0, 5, 90, 35, 10, 20, 30, 2, 40, 85, 15, 20, 0, 0, 0, 0, 0, 40, 0, 8, 30, 0, 5},
     {0, -12, 0, 0, 0, 10, 0, 0, 55, 0, 1, 2, -25}, 0, {0}, 0, {0}},
    {"BOTTOM TEXT", CAT_BASS, -1, 0, {2, 50, 30, 50, 50, 25, 30, 35, 3, 50, 80, 20, 15, 30, 0, 0, 0, 0, 40, 0, 10, 30, 15, 20},
     {2, 12, 3, 30, 0, 30, 0, 0, 18, 30, 1, 1, -19}, 1, {50, 50, 30, 50, 0, 0, 0, 0}, 0, {0}},
    {"DOOMSCROLL", CAT_BASS, -1, 35, {7, 30, 10, 50, 38, 80, 88, 45, 1, 40, 55, 15, 0, 0, 0, 0, 0, 20, 30, 30, 10, 30, 25, 10},
     {0, -12, 0, 0, 0, 45, 0, -50, 70, 20, 4, 1, -7}, 0, {0}, 0, {0}},
    {"BASEMENT", CAT_BASS, -1, 0, {5, 40, 15, 60, 45, 30, 40, 40, 2, 45, 70, 20, 10, 20, 1, 1, 0, 0, 40, 0, 12, 25, 40, 25},
     {3, -12, 0, 20, 0, 40, 0, 0, 55, 0, 1, 2, -5}, 0, {0}, 0, {0}},
    {"HOLLOW INSIDE", CAT_BASS, -1, 0, {11, 70, 5, 50, 40, 25, 45, 30, 1, 45, 70, 20, 0, 0, 0, 0, 0, 0, 30, 0, 10, 30, 10, 10},
     {11, 12, 2, 20, 3, 0, 0, 0, 55, 0, 1, 2, -2}, 0, {0}, 0, {0}},
    {"UNDERSLEPT", CAT_BASS, -1, 0, {15, 60, 15, 60, 38, 35, 40, 35, 1, 45, 80, 20, 20, 30, 6, 1, 0, 0, 30, 0, 10, 25, 25, 30},
     {15, 7, 1, 30, 0, 0, 30, 30, 12, 40, 6, 5, -34}, 0, {0}, 0, {0}},
    {"TAX SEASON", CAT_FX, 0, 0, {3, 40, 15, 0, 75, 30, 30, 40, 0, 55, 70, 35, 60, 50, 4, 5, 0, 35, 50, 45, 20, 40, 0, 0},
     {0, 7, 1, 60, 0, 0, 0, 0, 50, 40, 7, 4, -1}, 0, {0}, 1, {0, 30, 60, 30, 0, 60, 45, 30, 0, 0, 60, 50}},
    {"DIAL TONE", CAT_FX, 0, 0, {3, 90, 5, 30, 75, 40, 10, 30, 1, 50, 100, 40, 3, 50, 3, 1, 0, 50, 70, 60, 40, 60, 35, 40},
     {0, 4, 0, 50, 0, 0, 0, 0, 55, 0, 1, 2, -52}, 0, {0}, 0, {0}},
    {"WINDCHIME", CAT_PLUCK, 0, 0, {8, 50, 12, 0, 90, 10, 20, 40, 0, 62, 0, 55, 50, 30, 4, 6, 20, 30, 50, 45, 45, 65, 0, 0},
     {14, 7, 0, 45, 0, 0, 0, 0, 55, 0, 1, 2, 33}, 1, {80, 50, 30, 50, 100, 0, 0, 0}, 0, {0}},
    {"LOADING...", CAT_PLUCK, 0, 0, {2, 40, 8, 0, 55, 70, 40, 40, 0, 35, 30, 20, 68, 45, 7, 1, 0, 35, 50, 45, 15, 40, 0, 0},
     {0, -12, 0, 0, 4, 0, 0, 0, 20, 30, 0, 8, 47}, 0, {0}, 0, {0}},
    {"BROKEN RECORD", CAT_FX, 0, 0, {13, 80, 5, 0, 70, 30, 30, 30, 1, 50, 70, 40, 55, 40, 7, 2, 20, 50, 30, 60, 40, 60, 40, 80},
     {0, -12, 0, 0, 0, 0, 0, 0, 40, 50, 2, 3, -3}, 0, {0}, 0, {0}},
    {"PHANTOM VIBRATE", CAT_FX, 0, 0, {14, 90, 20, 0, 60, 50, 20, 40, 5, 50, 80, 50, 60, 60, 8, 3, 30, 30, 40, 40, 45, 70, 10, 0},
     {14, -12, 2, 50, 0, 0, 0, 0, 85, 30, 2, 1, 8}, 0, {0}, 0, {0}},
    {"RAGE QUIT", CAT_BASS, -1, 0, {0, 100, 22, 40, 58, 30, 30, 35, 1, 45, 85, 20, 15, 20, 0, 1, 0, 0, 40, 0, 10, 30, 10, 15},
     {0, -12, 0, 0, 0, 45, 0, 0, 12, 30, 0, 6, -10}, 1, {50, 50, 30, 50, 0, 0, 0, 2}, 0, {0}},
    {"PASSIVE AGGRESSIVE", CAT_BASS, -1, 0, {2, 40, 10, 65, 45, 35, 40, 30, 1, 45, 80, 20, 45, 35, 3, 5, 0, 0, 40, 0, 8, 30, 15, 10},
     {0, 0, 1, 45, 0, 30, 0, 0, 55, 0, 1, 2, -18}, 0, {0}, 0, {0}},
    {"OVERDRAFT", CAT_BASS, -1, 0, {0, 100, 10, 40, 50, 30, 55, 30, 1, 40, 75, 15, 25, 30, 0, 0, 0, 0, 40, 0, 8, 30, 20, 10},
     {0, 7, 3, 60, 0, 50, 0, 30, 35, 35, 1, 14, -18}, 0, {0}, 0, {0}},
    {"LANDLORD", CAT_BASS, -1, 0, {0, 30, 5, 90, 30, 25, 60, 20, 0, 35, 70, 15, 20, 0, 0, 0, 0, 0, 40, 0, 6, 25, 45, 20},
     {0, -12, 0, 0, 0, 10, 0, 0, 55, 0, 1, 2, 9}, 1, {50, 50, 30, 50, 100, 10, 20, 1}, 0, {0}},
    {"BURNOUT", CAT_BASS, -1, 0, {11, 60, 0, 40, 40, 70, 30, 40, 1, 45, 75, 20, 10, 25, 0, 1, 0, 0, 40, 0, 4, 30, 20, 10},
     {0, -12, 0, 0, 4, 25, 0, 0, 55, 0, 1, 2, -11}, 1, {50, 50, 30, 50, 0, 0, 0, 0}, 0, {0}},
    {"SCREAM INTO PILLOW", CAT_LEAD, 0, 15, {0, 100, 15, 10, 86, 55, 10, 40, 0, 50, 85, 35, 60, 30, 3, 0, 20, 30, 45, 40, 30, 50, 25, 10},
     {0, 12, 3, 70, 0, 35, 12, 70, 62, 12, 0, 2, -17}, 1, {50, 60, 30, 50, 100, 0, 0, 2}, 0, {0}},
    {"NOISE COMPLAINT", CAT_LEAD, 0, 0, {3, 50, 20, 10, 72, 35, 30, 40, 2, 45, 80, 35, 20, 50, 0, 8, 15, 45, 40, 50, 25, 45, 30, 15},
     {0, 7, 1, 45, 0, 40, 0, 0, 45, 30, 5, 4, -16}, 1, {50, 70, 30, 50, 100, 0, 0, 1}, 0, {0}},
    {"ALL CAPS", CAT_LEAD, 0, 0, {5, 60, 25, 10, 70, 75, 30, 35, 0, 45, 85, 30, 55, 14, 0, 1, 20, 25, 45, 35, 15, 45, 35, 10},
     {0, -12, 0, 0, 1, 60, 0, 0, 55, 0, 1, 2, -6}, 0, {0}, 0, {0}},
    {"REPLY ALL", CAT_LEAD, 0, 25, {0, 100, 55, 15, 72, 30, 55, 45, 0, 50, 80, 35, 50, 10, 0, 1, 25, 25, 45, 40, 15, 50, 0, 15},
     {0, -12, 0, 0, 0, 0, 0, 0, 55, 0, 1, 2, -12}, 1, {50, 50, 40, 60, 100, 0, 0, 3}, 0, {0}},
    {"CHOIR OF ONE", CAT_VOX, 0, 0, {0, 100, 35, 10, 40, 60, 0, 40, 60, 60, 85, 70, 8, 30, 0, 1, 40, 15, 55, 40, 60, 70, 0, 20},
     {9, 0, 0, 25, 5, 0, 0, 0, 15, 35, 0, 9, -18}, 1, {40, 50, 20, 60, 100, 0, 0, 0}, 0, {0}},
    {"HUMMING ALONE", CAT_VOX, 0, 0, {0, 40, 10, 30, 85, 45, 0, 40, 20, 50, 90, 55, 20, 10, 6, 1, 20, 10, 40, 30, 40, 55, 0, 40},
     {9, 0, 0, 20, 5, 0, 0, 0, 12, 45, 6, 0, -52}, 1, {40, 50, 30, 50, 100, 20, 15, 0}, 0, {0}},
    {"AAH WELL", CAT_VOX, 0, 30, {0, 100, 20, 10, 15, 55, 25, 50, 5, 50, 85, 40, 55, 0, 0, 1, 20, 25, 45, 40, 30, 50, 0, 10},
     {0, -12, 0, 0, 5, 10, 30, 0, 60, 10, 0, 2, -10}, 0, {0}, 0, {0}},
    {"SAYS NOTHING", CAT_VOX, 0, 0, {1, 40, 15, 10, 20, 55, 60, 60, 10, 55, 70, 50, 10, 30, 6, 5, 25, 20, 40, 40, 40, 55, 0, 15},
     {0, -12, 0, 0, 5, 0, 40, 40, 28, 40, 1, 1, 27}, 0, {0}, 0, {0}},
    {"WORN TAPE", CAT_KEYS, 0, 0, {0, 30, 15, 20, 60, 15, 25, 35, 1, 50, 50, 45, 15, 25, 0, 10, 15, 15, 40, 30, 30, 45, 0, 60},
     {0, 12, 0, 15, 0, 0, 0, 0, 10, 35, 6, 0, 2}, 1, {40, 50, 30, 50, 100, 50, 55, 0}, 0, {0}},
    {"TIDE GOES OUT", CAT_PAD, 0, 0, {6, 40, 30, 20, 55, 20, 20, 45, 50, 60, 85, 75, 6, 45, 0, 7, 30, 20, 50, 45, 50, 75, 0, 20},
     {0, -12, 0, 0, 0, 0, 0, 0, 6, 30, 0, 5, -15}, 1, {30, 50, 30, 50, 100, 0, 0, 0}, 0, {0}},
    {"SECOND GUESSING", CAT_PLUCK, 0, 0, {13, 60, 20, 20, 68, 30, 55, 25, 0, 40, 20, 30, 65, 40, 7, 6, 30, 30, 45, 45, 30, 50, 0, 10},
     {8, 12, 0, 20, 0, 0, 0, 0, 55, 0, 1, 2, 78}, 1, {50, 80, 45, 60, 100, 0, 0, 0}, 0, {0}},
    /* 0.5: bold ones for the macros, the swirl, the burn and the mumble: basses, leads, keys that move */
    {"OUT OF OFFICE", CAT_BASS, -1, 20, {0, 100, 15, 35, 58, 20, 25, 40, 1, 50, 90, 18, 12, 35, 0, 6, 0, 0, 50, 35, 5, 40, 0, 0},
     {0, -12, 0, 0, 0, 40, 0, 0, 15, 35, 6, 1, 0}, 1, {50, 50, 30, 50, 0, 0, 0, 2}, 0, {0}},
    {"DIRECT DEPOSIT", CAT_BASS, -1, 45, {0, 0, 0, 40, 55, 5, 55, 20, 0, 85, 70, 45, 30, 0, 0, 0, 0, 0, 50, 35, 4, 40, 0, 0},
     {0, -12, 0, 0, 0, 30, 0, 0, 10, 40, 0, 12, -5}, 1, {50, 50, 30, 50, 0, 0, 0, 2}, 1, {0, 30, 60, 30, 35, 55, 0, 0, 0, 0, 60, 50}},
    {"FUSE BOX", CAT_BASS, -1, 0, {0, 100, 8, 40, 60, 20, 40, 35, 0, 50, 75, 15, 30, 0, 0, 0, 0, 0, 50, 35, 5, 40, 0, 0},
     {0, -12, 0, 0, 0, 0, 0, 0, 55, 35, 7, 12, 30}, 1, {50, 50, 30, 50, 0, 0, 0, 1}, 1, {0, 30, 60, 30, 60, 45, 0, 0, 0, 0, 60, 50}},
    {"SMALL TALK", CAT_BASS, -1, 0, {0, 100, 8, 50, 32, 72, 65, 38, 0, 50, 70, 18, 50, 40, 8, 1, 0, 0, 50, 35, 6, 40, 0, 0},
     {0, -12, 0, 0, 0, 40, 0, 0, 55, 0, 1, 2, 21}, 1, {50, 50, 30, 50, 0, 0, 0, 1}, 1, {0, 30, 60, 30, 0, 60, 0, 0, 55, 0, 55, 70}},
    {"LAST WORD", CAT_LEAD, 0, 30, {0, 100, 12, 15, 78, 25, 30, 40, 0, 50, 80, 20, 30, 0, 0, 0, 0, 15, 50, 30, 8, 40, 0, 0},
     {0, -12, 0, 0, 0, 30, 0, 0, 62, 10, 1, 2, 8}, 1, {50, 50, 30, 50, 100, 0, 0, 2}, 0, {0}},
    {"PICK A FIGHT", CAT_LEAD, 0, 20, {7, 30, 10, 0, 85, 30, 20, 40, 0, 50, 85, 25, 55, 30, 3, 0, 0, 20, 50, 35, 12, 40, 0, 0},
     {0, 12, 3, 80, 0, 50, 30, 80, 40, 55, 1, 14, -19}, 1, {50, 50, 30, 50, 100, 0, 0, 2}, 1, {0, 30, 60, 30, 25, 60, 0, 0, 0, 0, 60, 50}},
    {"SIDE EYE", CAT_LEAD, 0, 15, {5, 60, 18, 10, 90, 25, 30, 40, 0, 50, 80, 28, 40, 25, 1, 0, 0, 20, 50, 35, 12, 40, 0, 0},
     {0, -12, 0, 0, 0, 20, 0, 0, 30, 40, 1, 11, -30}, 0, {0}, 1, {60, 25, 70, 45, 0, 60, 0, 0, 0, 0, 60, 50}},
    {"ESCALATION", CAT_LEAD, 0, 15, {0, 0, 10, 0, 88, 15, 20, 40, 0, 55, 80, 25, 35, 30, 1, 0, 0, 30, 50, 45, 12, 40, 0, 0},
     {0, 12, 1, 50, 0, 40, 20, 50, 30, 45, 5, 4, -8}, 1, {50, 50, 30, 50, 100, 0, 0, 2}, 0, {0}},
    {"COLD SHOULDER", CAT_KEYS, 0, 0, {14, 60, 15, 0, 40, 20, 15, 40, 2, 55, 50, 50, 60, 35, 7, 0, 40, 0, 50, 35, 50, 70, 0, 0},
     {8, 24, 2, 40, 2, 0, 0, 0, 10, 35, 0, 7, 47}, 1, {85, 50, 30, 50, 100, 0, 0, 0}, 0, {0}},
    {"AUTOREPLY", CAT_KEYS, 0, 0, {0, 100, 22, 15, 80, 15, 15, 40, 0, 70, 80, 30, 20, 30, 6, 5, 0, 25, 50, 40, 15, 40, 0, 0},
     {0, -12, 0, 0, 0, 0, 0, 0, 55, 0, 1, 2, 7}, 0, {0}, 1, {0, 30, 60, 30, 0, 60, 0, 0, 85, 0, 65, 60}},
    {"CASUAL FRIDAY", CAT_KEYS, 0, 0, {2, 20, 8, 0, 80, 15, 25, 40, 0, 45, 45, 20, 25, 35, 1, 11, 0, 0, 50, 35, 10, 40, 0, 0},
     {0, -12, 0, 0, 0, 20, 0, 0, 55, 0, 1, 2, 26}, 0, {0}, 1, {30, 30, 50, 20, 0, 60, 0, 0, 80, 2, 60, 65}},
};
#define NMOOD ((int)(sizeof MOODS / sizeof MOODS[0]))
/* what a level-up feels like */
static const char *const LEVEL_UP[] = {"OK.", "COOL. I GUESS.", "LEVEL UP. NOTHING CHANGED.", "+1 SADNESS",
                                       "ACHIEVEMENT: STILL HERE", "GG", "IT LISTENED.", "NEW SKILL: NONE"};
static const char *const LFO_DEST_NAME[] = {"TO: WAVE POS", "TO: EYES", "TO: VOICE", "TO: VOLUME", "TO: SHADOW",
                                            "TO: WAVETABLE", "TO: DETUNE", "TO: THE WALLS", "TO: THE TEARS",
                                            "TO: THE COPIES", "TO: THE DUST", "TO: THE SWIRL", "TO: THE BURN",
                                            "TO: THE MUMBLE", "TO: SHADOW'S PITCH"};
_Static_assert(sizeof LFO_DEST_NAME / sizeof LFO_DEST_NAME[0] == LD_N, "a name for each");
static const char *const MEET_NAME[] = {"MIX: BESIDE IT", "FM: INSIDE IT", "RING: AROUND IT", "SYNC: TIED TO IT"};
_Static_assert(sizeof MEET_NAME / sizeof MEET_NAME[0] == MEET_N, "a name for each");
static const char *const FTYPE_NAME[] = {"LOW-PASS", "BAND-PASS: A SQUINT", "HIGH-PASS: WIDE AWAKE", "NOTCH: A WINK",
                                             "COMB: THE BLINDS", "VOWEL: A MOUTH"};
_Static_assert(sizeof FTYPE_NAME / sizeof FTYPE_NAME[0] == FT_N, "a name for each");
static const char *const LFO_SHAPE_NAME[] = {"SWAY", "BOB", "BOUNCE", "NOD", "TWITCH", "HEAVE", "WANDER", "STAGGER",
                                                          "THROB"};
_Static_assert(sizeof LFO_SHAPE_NAME / sizeof LFO_SHAPE_NAME[0] == LFO_NSHAPE, "a name for each");
static const char *const ARP_MODE_NAME[] = {"UP", "DOWN", "UP AND DOWN", "WANDER", "STAB"};
_Static_assert(sizeof ARP_MODE_NAME / sizeof ARP_MODE_NAME[0] == ARP_NMODE, "a name for each");
static const char *const ARP_RATE_NAME[] = {"1/4", "1/8", "1/8T", "1/16", "1/16T", "1/32"};
_Static_assert(sizeof ARP_RATE_NAME / sizeof ARP_RATE_NAME[0] == ARP_NRATE, "a name for each");

static struct {
    uint8_t page;
    uint32_t btn, keys, btn_used;
    uint32_t enc_t[NE];
    uint8_t dirty;
    uint32_t act_t;                    /* the last touch or note */
    uint32_t focus_t;                  /* the last page or knob change: the HUD shows for a while */
    int8_t touched;
    char cap[32];
    uint32_t cap_until;
    uint8_t arp, hold, pancake, mood;
    uint8_t panel;                     /* the schematic is open */
    int8_t held_btn;                   /* the page button held down (its page shows), -1 none */
    uint32_t held_t, page_until;
    uint8_t latch;                     /* a page pressed twice: it stays until HOME */
    int8_t last_up_btn;                /* the page button last let go, and when (a double press) */
    uint32_t last_up_t;
    uint32_t preset_t;                 /* when PRESETS last turned: its card shows a moment (0: never) */
    uint8_t key_note[NKEYS];           /* the note each key started (its note off) */
    uint32_t stepped;                  /* keys pressed as the loop's steps (their preview to stop) */
    uint32_t punched;                   /* keys punching (FX held when they went down): up, the punch ends */
    uint32_t modkeys;                   /* white keys beside a punch, held: they change it (no note) */
    int8_t pk_fx;                       /* the punch the knobs turn (the last one punched), -1 none yet */
    uint8_t loop_bar, step_note;       /* the bar the steps show; the note a new step gets */
    int16_t step_held;                 /* a step key down on a step with notes: let go untouched, they go */
    int16_t cur_step;                  /* SEQ: the cursor's step (1/16s from the loop's start) */
    uint8_t cur_note, prev_on;         /* ...and its note; a preview sounding */
    uint32_t prev_until;               /* ...till then */
    uint8_t preview;                   /* the note a step key is sounding */
    uint8_t step_turned;               /* ...a knob turned meanwhile: they stay (edited) */
    uint32_t loop_ver;
    uint32_t save_t, reset_ask;
    uint32_t last_draw;
    uint8_t naming;                    /* SAVE AS open: the knobs (and typing) edit the name, SAVE keeps it */
    uint8_t name_fresh;                /* the name as it was offered: the first letter typed replaces it */
    uint8_t set_row;                   /* SETTINGS: the row chosen (knob 1 moves, knob 2 sets) */
    uint32_t tempo_t;                  /* the tempo just changed (turned, tapped, a clock found): its number shows */
#if BOARD_SMK37
    uint32_t vol_t;                    /* the SMK-37's volume knob just turned: its level shows */
    uint32_t mac_t;                    /* a macro knob (K5..K8) just turned: the dials show, mac_k lit */
    int8_t mac_k;
#endif
    uint8_t mute;                      /* SY_MUTE_*: the drums, the bass, the loop quiet (not saved) */
    int8_t pat_next;                   /* a pattern asked for, waiting for the bar (-1 none) */
    uint8_t tap_n, tap_skip;           /* tap tempo: HOME taps so far (on the tempo pages); a HOME let through */
    uint32_t tap_last, tap_iv[3];      /* the last tap, the intervals between the last few */
    uint8_t save_slot, cursor;
    char name[PRESET_NAME + 1];
    uint32_t name_dice;
} ui;

static void ui_caption(const char *s, uint32_t ms)
{
    uint32_t i;
    for (i = 0; i < sizeof ui.cap - 1u && s && s[i]; i++)
        ui.cap[i] = s[i];
    ui.cap[i] = 0;
    ui.cap_until = plat_ms() + ms;
}
void ui_say(const char *a, const char *b) { ui_caption(b && b[0] ? b : a, 1500u); }
int ui_dirty(void) { return ui.dirty != 0; }

/* levels: every level takes a little longer than the last */
static uint32_t xp_for(uint32_t lv) { return 24u * lv * lv; }
static uint32_t xp_level(uint32_t xp)
{
    uint32_t lv = 0;
    while (xp_for(lv + 1u) <= xp && lv < 1000u)
        lv++;
    return lv;
}

/* the loop's steps: while its drawer is open (not while recording: then the keys play) */
#if BOARD_SMK37
#define LBL_SAVE "BT"                  /* (a caption names a button by what is printed on it) */
#define LBL_FX "REPEAT"
#else
#define LBL_SAVE "SAVE"
#define LBL_FX "FX"
#endif
static int step_mode(void) { return ui.page == PG_LOOP && ui.panel && !sy_tel.rec; }

#define CAT_MINE NCAT                  /* (yours: their own kind on the card) */
static int mood_n(void) { return NMOOD + PRESET_SLOTS; }
static int mood_used(int m) { return m < NMOOD || (m < mood_n() && (presets.used >> (m - NMOOD) & 1u)); }
static const char *mood_name(int m) { return m < NMOOD ? MOODS[m].name : presets.slot[m - NMOOD].name; }
static int mood_cat(int m) { return m < NMOOD ? MOODS[m].cat : CAT_MINE; }
/* ------------------------------------------------------------ settings --- */
/* SETTINGS (GLO twice): the whole screen, no blob. A list, as on the OP-1's: knob 1 goes up and down it,
 * knob 2 sets the row chosen. Words for the choices, a bar for the amounts. */
typedef struct {
    const char *label;
    uint8_t par;
    const char *const *words;           /* 0: a bar (an amount) */
} set_row_t;
static const char *const SW_VOICES[] = {"POLY", "MONO", "LEGATO", "UNISON"};
static const char *const SW_TEMPO[] = {"ONE FOR ALL", "EACH BEAT'S"};
static const char *const SW_ROOM[] = {"RAIN", "FOREST", "CITY NIGHT", "OFFICE", "SEA"};
static const char *const SW_ONOFF[] = {"OFF", "ON"};
static const char *const SW_BASS[] = {"THE BEAT'S", "ROOT", "PULSE", "OCTAVES", "FOLLOW"};
static const char *const SW_MOUT[] = {"OFF", "KEYS", "NOTES", "ALL"};
static const char *const SW_CLOCK[] = {"OWN", "FOLLOW", "LEAD"};
static const char *const SW_PRESS[] = {"NOTHING", "VIBRATO", "FILTER", "WAVE", "LFO"};
_Static_assert(sizeof SW_VOICES / sizeof SW_VOICES[0] == VM_N && sizeof SW_TEMPO / sizeof SW_TEMPO[0] == TM_N &&
               sizeof SW_ROOM / sizeof SW_ROOM[0] == AM_N && sizeof SW_BASS / sizeof SW_BASS[0] == BS_N &&
               sizeof SW_MOUT / sizeof SW_MOUT[0] == MO_N && sizeof SW_CLOCK / sizeof SW_CLOCK[0] == CK_N &&
               sizeof SW_PRESS / sizeof SW_PRESS[0] == AT_N, "a word for each");
static const set_row_t SET_ROWS[] = {
    {"VOICES", P_VMODE, SW_VOICES}, {"GLIDE", P_GLIDE, 0}, {"TEMPO", P_TEMPOMODE, SW_TEMPO}, {"ROOM", P_AMBI, SW_ROOM},
    {"ROOM LEVEL", P_GUNK, 0},      {"AUTO BASS", P_BASSON, SW_ONOFF}, {"BASS WAY", P_BSTYLE, SW_BASS},
    {"MIDI IN", P_MIDICH, 0},       {"MIDI OUT", P_MIDIOUT, SW_MOUT}, {"CLOCK", P_CLOCK, SW_CLOCK},
    {"AFTERTOUCH", P_PRESS, SW_PRESS}, {"TUNE", P_TUNE, 0}};
#define NSET ((int)(sizeof SET_ROWS / sizeof SET_ROWS[0]))
static const char *set_text(int r)                       /* a row's value in words (0: draw it as a bar) */
{
    static char b[8];
    const set_row_t *w = &SET_ROWS[r];
    const int v = proj.par[w->par];
    if (w->words)
        return w->words[v];
    if (w->par == P_MIDICH) {                            /* (a channel is a number: that is what it is) */
        if (!v)
            return "ALL";
        b[0] = 'C', b[1] = 'H', b[2] = ' ';
        b[3] = (char)(v >= 10 ? '1' : '0' + v);
        b[4] = v >= 10 ? (char)('0' + v - 10) : 0;
        b[5] = 0;
        return b;
    }
    return 0;
}

/* SEQ: the loop's length in steps; the note at a step nearest a pitch */
static int loop_steps(void) { return (sy_tel.loop_ticks ? sy_tel.loop_ticks : SY_TPB) / 12; }
static int loop_nearest(int st, int pitch)              /* the note at that step nearest pitch, -1 none */
{
    int i, n, best = -1;
    const sy_ev_t *ev = sy_loop_events(&n);
    for (i = 0; i < n; i++)
        if (ev[i].t / 12 == (uint16_t)st && (best < 0 || (ev[i].note > pitch ? ev[i].note - pitch : pitch - ev[i].note) <
                                                             (best > pitch ? best - pitch : pitch - best)))
            best = ev[i].note;
    return best;
}
/* the punches' knobs: what each one is (its word, and its symbol around the blob) */
enum { PK_DOWN, PK_UP, PK_DEEP, PK_SMEAR, PK_WINDOW, PK_BRAKE, PK_LONG, PK_SLICE, PK_ROLL, PK_SOFT, PK_PITCH, PK_RATE,
       PK_SIZE, PK_SCATTER, PK_BITS, PK_SCREAM, PK_HANG, PK_DRY, PK_SPEED, PK_FILTER, PK_NKIND };
static const char *const PK_NAME[PK_NKIND] = {"HOW LOW", "HOW HIGH", "HOW DEEP", "SMEAR", "WINDOW", "BRAKE", "HOW LONG", "SLICE",
                                              "ROLL", "SOFT", "PITCH", "RATE", "GRAIN SIZE", "SCATTER", "BITS", "SCREAM",
                                              "HANG", "DRY GONE", "SPEED", "FILTER"};
static const uint8_t PK_KIND[PU_N][PU_KN] = {
    {PK_DOWN, PK_SMEAR}, {PK_UP, PK_WINDOW}, {PK_LONG, PK_BRAKE}, {PK_SLICE, PK_SOFT}, {PK_ROLL, PK_PITCH}, {PK_ROLL, PK_PITCH},
    {PK_RATE, PK_DEEP},  {PK_SIZE, PK_SCATTER}, {PK_BITS, PK_RATE}, {PK_FILTER, PK_SCREAM}, {PK_HANG, PK_DRY}, {PK_SPEED, PK_DEEP},
};

#include "px.c"
#include "blob.c"

/* ------------------------------------------------------------ values --- */
static void mark_dirty(void) { ui.dirty = 1; }

static void knob_set(int k, int v)
{
    const sy_param_t *p = sy_param_info(k);
    v = v < p->lo ? p->lo : v > p->hi ? p->hi : v;
    if (v == proj.par[k])
        return;
    proj.par[k] = (int16_t)v;
    sy_set(k, v);
    mark_dirty();
}

static uint8_t accel_off;              /* the host simulator's "spin": exact steps */
static int32_t accel(int role, int32_t s, int range)
{
    uint32_t now = plat_ms(), dt = now - ui.enc_t[role], a = (uint32_t)(s < 0 ? -s : s), m;
    ui.enc_t[role] = now;
    if (range <= 48 || !a || accel_off)
        return s;
    if (a > 1)
        dt /= a;
    m = dt < 15u ? 6u : dt < 30u ? 4u : dt < 60u ? 2u : 1u;
    return s * (int32_t)m;
}

/* oscillator B's tuning, in words: no numbers here either */
static void say_interval(int st)
{
    static const char *const IN[12] = {"", "A SEMITONE", "A TONE", "A MINOR THIRD", "A MAJOR THIRD", "A FOURTH",
                                       "A TRITONE", "A FIFTH", "A MINOR SIXTH", "A SIXTH", "A MINOR SEVENTH", "A MAJOR SEVENTH"};
    static char b[32];
    const int a = st < 0 ? -st : st, oct = a / 12, rest = a % 12;
    int i = 0;
    const char *p;
    if (!a) {
        ui_caption("UNISON", 1100u);
        return;
    }
    p = oct == 2 ? "TWO OCTAVES" : oct == 1 ? "AN OCTAVE" : "";
    for (; *p && i < 30; p++)
        b[i++] = *p;
    if (oct && rest)
        for (p = " AND "; *p && i < 30; p++)
            b[i++] = *p;
    for (p = IN[rest]; *p && i < 30; p++)
        b[i++] = *p;
    for (p = st < 0 ? " DOWN" : " UP"; *p && i < 31; p++)
        b[i++] = *p;
    b[i] = 0;
    ui_caption(b, 1300u);
}

/* the few words it says, for values that are choices */
static void say_choice(int k)
{
    switch (k) {
    case P_TABLE: {                                      /* the instrument's wave alone, nothing else */
        static char b[16];
        const char *n = SY_TABLE_NAME[proj.par[k]];
        int i = 0;
        b[0] = 'W', b[1] = 'A', b[2] = 'V', b[3] = 'E', b[4] = ':', b[5] = ' ';
        for (; n[i] && i < 9; i++)
            b[6 + i] = n[i];
        b[6 + i] = 0;
        ui_caption(b, 1300u);
        break;
    }
    case P_STYLE: ui_caption(sy_style_name(proj.par[k]), 1500u); break;
    case P_LFODEST: ui_caption(LFO_DEST_NAME[proj.par[k]], 1200u); break;
    case P_LFOSHAPE: case P_LFO2SHAPE: ui_caption(LFO_SHAPE_NAME[proj.par[k]], 1200u); break;
    case P_LFO2DEST: ui_caption(LFO_DEST_NAME[proj.par[k]], 1200u); break;
    case P_BMEET: ui_caption(MEET_NAME[proj.par[k]], 1200u); break;
    case P_MBWAY: {
        static const char *const WAY[MB_N] = {"WITH THE BEAT.", "SLOWLY, A BAR.", "WHEN YOU PLAY."};
        ui_caption(WAY[proj.par[k]], 1200u);
        break;
    }
    case P_FTYPE: ui_caption(FTYPE_NAME[proj.par[k]], 1200u); break;
    case P_MATTACK: if (!proj.par[k]) ui_caption("WITH THE MOUTH", 1000u); break;
    case P_BTUNE: say_interval(proj.par[k]); break;
    case P_BTABLE: {
        static char b[20];
        const char *n = SY_TABLE_NAME[proj.par[k]];
        int i = 0;
        for (; "SHADOW: "[i]; i++)
            b[i] = "SHADOW: "[i];
        for (; *n && i < 19; n++, i++)
            b[i] = *n;
        b[i] = 0;
        ui_caption(b, 1300u);
        break;
    }
    case P_MIDIOUT: {
        static const char *const W[MO_N] = {"MIDI OUT: NO", "MIDI OUT: THE KEYS", "OUT: KEYS, ARP, LOOP", "OUT: EVERYTHING. DRUMS ON 10"};
        ui_caption(W[proj.par[k]], 1400u);
        break;
    }
    case P_CLOCK: {
        static const char *const W[CK_N] = {"MY OWN TEMPO.", "FOLLOWING THEIR CLOCK.", "THEY FOLLOW ME."};
        ui_caption(W[proj.par[k]], 1400u);
        break;
    }
    case P_PRESS: {
        static const char *const W[AT_N] = {"PRESSING: NOTHING.", "PRESS: IT TREMBLES", "PRESS: EYES OPEN", "PRESS: IT MORPHS", "PRESS: MORE LFO"};
        ui_caption(W[proj.par[k]], 1400u);
        break;
    }
    case P_TIME: {                                       /* the echo, in the band's time */
        static const char *const W[SY_ECHO_N] = {"TEARS: SIXTEENTHS", "TEARS: TRIPLETS", "TEARS: EIGHTHS", "TEARS: SLOW TRIPLETS",
                                                 "TEARS: DOTTED EIGHTHS", "TEARS: ON THE BEAT", "TEARS: DOTTED QUARTERS"};
        ui_caption(W[sy_echo_div(proj.par[k])], 1200u);
        break;
    }
    case P_ARPMODE: ui_caption(ARP_MODE_NAME[proj.par[k]], 1200u); break;
    case P_ARPRATE: ui_caption(ARP_RATE_NAME[proj.par[k]], 1200u); break;
    case P_ARPOCT: ui_caption(proj.par[k] == 1 ? "ONE OCTAVE" : proj.par[k] == 2 ? "TWO OCTAVES" : "THREE OCTAVES", 1200u); break;
    case P_MIDICH: {
        static char b[16];
        int c = proj.par[k];
        if (!c) {
            ui_caption("MIDI: EVERY CHANNEL", 1200u);
        } else {                                     /* (setup is the one place a number is honest) */
            b[0] = 'C';
            b[1] = 'H';
            b[2] = ' ';
            b[3] = (char)(c >= 10 ? '1' : '0' + c);
            b[4] = (char)(c >= 10 ? '0' + c - 10 : 0);
            b[5] = 0;
            ui_caption(b, 1200u);
        }
        break;
    }
    default: break;
    }
}

/* TEMPO: one for every beat (the setting's default) or each beat its own. One tempo: landing on the beat's
 * own speed, it says so; a new beat far from its speed, it says that too. */
static int tempo_home(void) { const int d = proj.par[P_TEMPO] - sy_style_tempo(proj.par[P_STYLE]); return d >= -1 && d <= 1; }
static void say_tempo_home(void)
{
    static char b[40];
    const char *q, *n = sy_style_name(proj.par[P_STYLE]);
    int i = 0;
    for (q = "FINE. THIS IS "; *q; q++)
        b[i++] = *q;
    for (; *n && i < 30; n++)
        b[i++] = *n;
    for (q = " SPEED."; *q && i < 39; q++)
        b[i++] = *q;
    b[i] = 0;
    ui_caption(b, 1800u);
}
static void beat_changed(void)                           /* a new tape */
{
    if (proj.par[P_TEMPOMODE] == TM_BEAT)
        knob_set(P_TEMPO, sy_style_tempo(proj.par[P_STYLE]));   /* (its own tempo) */
    say_choice(P_STYLE);
    if (proj.par[P_TEMPOMODE] == TM_GLOBAL) {
        const int d = proj.par[P_TEMPO] - sy_style_tempo(proj.par[P_STYLE]);
        static char b[40];
        const char *q, *n = sy_style_name(proj.par[P_STYLE]);
        int i = 0;
        if (d >= -20 && d <= 20)
            return;
        for (; *n && i < 24; n++)
            b[i++] = *n;
        for (q = d > 0 ? ". TOO FAST." : ". TOO SLOW."; *q; q++)
            b[i++] = *q;
        b[i] = 0;
        ui_caption(b, 1600u);
    }
}
static void turn(int role, int k, int32_t e)
{
    const sy_param_t *p = sy_param_info(k);
    const int was_home = k == P_TEMPO && tempo_home();
    if (!e || k == K_NONE)
        return;
    knob_set(k, proj.par[k] + accel(role, e, p->hi - p->lo));
    if (k == P_TEMPO)
        ui.tempo_t = plat_ms() | 1u;                     /* (its number, big, a moment) */
    if (k == P_STYLE) {
        beat_changed();
        return;
    }
    if (k == P_TEMPO && proj.par[P_TEMPOMODE] == TM_GLOBAL && !was_home && tempo_home()) {
        say_tempo_home();                                /* (on the beat's own speed) */
        return;
    }
    say_choice(k);
}

static void set_page(int pg)
{
    ui.preset_t = 0;                                     /* (the preset's card gives way) */
    ui.panel = 1;
    ui.page = (uint8_t)pg;
    ui.focus_t = plat_ms();
    ui.touched = -1;
}

/* ------------------------------------------------------ your presets --- */
/* what a preset is: the sound's settings (the table .. the tape, the octave and glide, the shadow .. its
 * level, the effects' newer knobs), not the mixer, the tempo, the band or the MIDI */
static int is_sound(int i)
{
    return i <= P_TAPE || i == P_GLIDE || i == P_OCTAVE || (i >= P_BTABLE && i <= P_LEVEL) || (i >= P_RTONE && i <= P_VMODE) ||
           (i >= P_MEYES && i <= P_MBRESO);
}
/* the next preset that way (factory, then yours; empty slots skipped) */
static int mood_step(int from, int dir)
{
    int m = from, k;
    for (k = 0; k < mood_n(); k++) {
        m = (m + (dir > 0 ? 1 : mood_n() - 1)) % mood_n();
        if (mood_used(m))
            return m;
    }
    return from;
}
/* a name, in its voice: two words */
static const char *const NAME_A[] = {"TIRED", "DAMP", "LATE", "GREY", "SOFT", "LOST", "COLD", "NUMB", "STALE", "PALE", "QUIET",
                                     "WET", "SLOW", "LAST", "SPARE", "FLAT", "DULL", "UNSENT"};
static const char *const NAME_B[] = {"MONDAY", "SOCK", "TOAST", "RAIN", "CHAIR", "BUS", "TEA", "SOUP", "WINDOW", "PLANT", "MEMO",
                                     "EMAIL", "TUESDAY", "SHRUG", "NAP", "REGRET", "LAMP", "SIGH"};
static void sad_name(char *out)
{
    const char *a, *b;
    int n = 0;
    ui.name_dice = ui.name_dice * 1664525u + 1013904223u + plat_ms();
    a = NAME_A[(ui.name_dice >> 8) % (sizeof NAME_A / sizeof NAME_A[0])];
    b = NAME_B[(ui.name_dice >> 20) % (sizeof NAME_B / sizeof NAME_B[0])];
    while (*a && n < PRESET_NAME)
        out[n++] = *a++;
    if (n < PRESET_NAME)
        out[n++] = ' ';
    while (*b && n < PRESET_NAME)
        out[n++] = *b++;
    out[n] = 0;
}
static const char NAME_CHARS[] = " ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.!?-:',/+";
static int name_len(void)
{
    int n = PRESET_NAME;
    while (n > 0 && (ui.name[n - 1] == ' ' || ui.name[n - 1] == 0))
        n--;
    return n;
}
static void name_slot(int slot)                          /* a slot chosen: its name, or a new one */
{
    int i;
    ui.save_slot = (uint8_t)slot;
    for (i = 0; i <= PRESET_NAME; i++)
        ui.name[i] = 0;
    if (presets.used >> slot & 1u)
        for (i = 0; i < PRESET_NAME; i++)
            ui.name[i] = presets.slot[slot].name[i];
    else
        sad_name(ui.name);
    for (i = 0; i < PRESET_NAME; i++)                    /* (spaces to the end: the cursor can walk there) */
        if (!ui.name[i])
            ui.name[i] = ' ';
    ui.name[PRESET_NAME] = 0;
    ui.cursor = (uint8_t)(name_len() < PRESET_NAME ? name_len() : PRESET_NAME - 1);
    ui.name_fresh = 1;
}
static void set_page(int pg);
static void save_open(void)                              /* SAVE tapped: SAVE AS, a slot and a name */
{
    int slot = ui.mood >= NMOOD ? ui.mood - NMOOD : -1, k;
    for (k = 0; slot < 0 && k < PRESET_SLOTS; k++)
        if (!(presets.used >> k & 1u))
            slot = k;                                    /* (yours if it is one of yours, else the first empty) */
    name_slot(slot < 0 ? 0 : slot);
    ui.naming = 1;
    set_page(PG_SAVE);
    ui_caption("NAME IT. " LBL_SAVE ": KEEP.", 1500u);
}
static void save_close(int keep)
{
    ui.naming = 0;
    ui.page_until = plat_ms() + 900u;
    if (!keep) {
        ui_caption("NOT SAVED.", 1000u);
        return;
    }
    {
        preset_slot_t *sl = &presets.slot[ui.save_slot];
        int i;
        for (i = 0; i < PRESET_NAME; i++)
            sl->name[i] = i < name_len() ? ui.name[i] : 0;
        if (!name_len())
            sl->name[0] = '?';                           /* (a name of nothing: still something to find it by) */
        for (i = 0; i < PRESET_NPAR; i++)
            sl->par[i] = i < P_NPARAMS ? proj.par[i] : 0;
        presets.used |= (uint16_t)(1u << ui.save_slot);
        ui.mood = (uint8_t)(NMOOD + ui.save_slot);
        if (presets_save() == 0 && project_save() == 0) {
            static char said[32];
            int n = 0;
            ui.dirty = 0;
            for (const char *q = "KEPT AS "; *q; q++)
                said[n++] = *q;
            for (i = 0; i < name_len() && n < 29; i++)
                said[n++] = ui.name[i];
            said[n++] = '.';
            said[n] = 0;
            ui_caption(said, 1600u);
        } else
            ui_caption("COULD NOT SAVE.", 1500u);
    }
}
static void name_type(int c)                             /* a typed character, or a key that edits */
{
    if (c == 1)
        ui.cursor = ui.cursor ? ui.cursor - 1 : 0;
    else if (c == 2)
        ui.cursor = ui.cursor < PRESET_NAME - 1 ? ui.cursor + 1 : PRESET_NAME - 1;
    else if (c == 8) {
        int i;
        if (ui.cursor)
            ui.cursor--;
        for (i = ui.cursor; i < PRESET_NAME - 1; i++)    /* (the rest moves back) */
            ui.name[i] = ui.name[i + 1];
        ui.name[PRESET_NAME - 1] = ' ';
    } else if (c == 13)
        save_close(1);
    else if (c == 27)
        save_close(0);
    else if (c >= 32 && c < 127) {
        const char u = (char)(c >= 'a' && c <= 'z' ? c - 32 : c);
        const char *q;
        for (q = NAME_CHARS; *q && *q != u; q++)
            ;
        if (*q) {                                        /* (only what the screen's font can draw) */
            if (ui.name_fresh) {                         /* (typing over the offered name: a new one) */
                int i;
                for (i = 0; i < PRESET_NAME; i++)
                    ui.name[i] = ' ';
                ui.cursor = 0;
            }
            ui.name[ui.cursor] = u;
            if (ui.cursor < PRESET_NAME - 1)
                ui.cursor++;
        }
    }
    ui.name_fresh = 0;
    ui.page_until = plat_ms() + STAY_MS;
}
static void name_knob(int i, int32_t e)                  /* SAVE AS: 1 the cursor, 2 its letter, 3 a new name, 4 the slot */
{
    if (i == 0)
        name_type(e > 0 ? 2 : 1);
    else if (i == 1) {
        const int n = (int)sizeof NAME_CHARS - 1;
        int at = 0;
        while (at < n && NAME_CHARS[at] != ui.name[ui.cursor])
            at++;
        at = ((at + (e > 0 ? 1 : -1)) % n + n) % n;
        ui.name[ui.cursor] = NAME_CHARS[at];
        ui.name_fresh = 0;
    } else if (i == 2) {
        int k;
        sad_name(ui.name);
        for (k = 0; k < PRESET_NAME; k++)
            if (!ui.name[k])
                ui.name[k] = ' ';
        ui.name[PRESET_NAME] = 0;
        ui.cursor = (uint8_t)(name_len() < PRESET_NAME ? name_len() : PRESET_NAME - 1);
        ui.name_fresh = 1;
        ui_caption("ANOTHER NAME.", 700u);
    } else
        name_slot((ui.save_slot + (e > 0 ? 1 : PRESET_SLOTS - 1)) % PRESET_SLOTS);
}
const char *ui_name(void) { return ui.naming ? ui.name : 0; }   /* SAVE AS open: the name being made */
int ui_naming(void) { return ui.naming; }

static void load_mood(int m)
{
    int i;
    ui.mood = (uint8_t)m;
    if (m >= NMOOD) {                                    /* one of yours: its sound, as you kept it */
        for (i = 0; i < P_NPARAMS; i++)
            if (is_sound(i))
                knob_set(i, presets.slot[m - NMOOD].par[i]);
        ui.preset_t = plat_ms() | 1u;
        return;
    }
    for (i = 0; i < MOOD_N; i++)
        knob_set(i, MOODS[m].v[i]);
    for (i = 0; i < MOOD_X; i++)
        knob_set(P_BTABLE + i, MOODS[m].x[i]);
    for (i = P_RTONE; i <= P_VMODE; i++)                 /* (the effects' newer knobs and the voices: as they come, unless it says) */
        knob_set(i, MOODS[m].hn ? MOODS[m].n[i - P_RTONE] : sy_param_info(i)->def);
    for (i = P_MEYES; i <= P_MROOM; i++)                 /* (the macros in the middle: the sound as it is made) */
        knob_set(i, sy_param_info(i)->def);
    for (i = P_SWIRL; i <= P_MBRESO; i++)                /* (the swirl, the burn, the mumble: its own, or none) */
        knob_set(i, MOODS[m].hf ? MOODS[m].f[i - P_SWIRL] : sy_param_info(i)->def);
    knob_set(P_OCTAVE, MOODS[m].oct);                    /* (basses sit an octave down, some leads glide) */
    knob_set(P_GLIDE, MOODS[m].glide);
    ui.preset_t = plat_ms() | 1u;                        /* its card: the name, its kind, and what it brought */
}

/* -------------------------------------------------------------- notes --- */
static int midi_ch(void) { return proj.par[P_MIDICH] ? proj.par[P_MIDICH] - 1 : 0; }
static void note_out(int on, int n, int vel)
{
    uint32_t st;
    if (proj.par[P_MIDIOUT] == MO_OFF || (ui.arp && proj.par[P_MIDIOUT] >= MO_NOTES))
        return;                                          /* (the arpeggiator's notes go out instead: the engine's) */
    st = (on ? 0x90u : 0x80u) | (uint32_t)midi_ch();
    plat_midi_out(st >> 4 | st << 8 | (uint32_t)n << 16 | (uint32_t)(on ? vel : 0) << 24);
}
static void xp_gain(void)
{
    uint32_t before = xp_level(proj.xp);
    proj.xp++;
    if (xp_level(proj.xp) > before) {
        ui_caption(LEVEL_UP[xp_level(proj.xp) % (sizeof LEVEL_UP / sizeof LEVEL_UP[0])], 2500u);
        mark_dirty();
    }
}
static void play(int n, int vel)
{
    sy_note_on(n, vel);
    note_out(1, n, vel);
    xp_gain();
}
static void stop(int n)
{
    sy_note_off(n);
    note_out(0, n, 0);
}

static const uint8_t WHITE_K[16] = {0, 2, 4, 6, 7, 9, 11, 12, 14, 16, 18, 19, 21, 23, 24, 26};   /* (the white keys, F3 up) */
/* SEQ's black keys: the first four the patterns, the three from F#4 the mutes (drums, bass, loop) */
static const uint8_t PAT_K[SY_PATS] = {1, 3, 5, 8}, MUTE_K[3] = {13, 15, 17};
static int white_of(int k)
{
    int i;
    for (i = 0; i < 16; i++)
        if (WHITE_K[i] == k)
            return i;
    return -1;
}

/* the punches are on the black keys (FX held, or FX pressed twice: it stays), PU_* each; STUTTER is
 * REPEAT with MORE. The white key below a punching black key: MORE (stronger); above: TWIST (another way). */
static const int8_t PUNCH_KEY[NKEYS] = {-1, PU_HALF, -1, PU_DOUBLE, -1, PU_STOP, -1, -1, PU_REVERSE, -1, PU_REPEAT, -1, -1,
                                        PU_GATE, -1, PU_GRAIN, -1, PU_CRUSH, -1, -1, PU_SWEEP, -1, PU_WASH, -1, -1, PU_WOBBLE, -1};
static int punch_mode(void) { return (ui.btn >> B_FX & 1u) || (ui.latch && ui.page == PG_PUNCH); }
static int punch_mods(int k)                             /* a punching key: its whites beside, held */
{
    return (k > 0 && (ui.modkeys >> (k - 1) & 1u) ? PM_MORE : 0) | (k < NKEYS - 1 && (ui.modkeys >> (k + 1) & 1u) ? PM_TWIST : 0);
}
static void punch_resend(void)                           /* the whites beside changed: every punch hears it */
{
    int k;
    for (k = 0; k < NKEYS; k++)
        if (ui.punched >> k & 1u)
            sy_punch(PUNCH_KEY[k], 1 + punch_mods(k));
}
/* what each punch says when it starts, in its voice (PU_* order) */
static const char *const PUNCH_SAID[PU_N] = {"HALF.", "TWICE. WHY.", "STOP.", "BACKWARDS.", "AGAIN AGAIN.", "S-S-STUTTER.",
                                             "ON OFF ON OFF.", "FALLING APART.", "CRUSHED.", "MUFFLED.", "WASHED OUT.",
                                             "WARPED."};
/* what the whites beside a held punch made of it, in words: the time ones go twice as far (MORE, the white
 * below) or in threes (TWIST, the one above); HALF and DOUBLE say the speed they come to, knob 1 and all */
static const char *punch_mod_said(int fx, int mods)
{
    static const char *const MORE[PU_N] = {0, 0, "HARDER.", "SHORTER.", "TWICE AS FAST.", "TWICE AS FAST.", "TWICE AS FAST.",
                                           "MORE.", "MORE.", "SCREAMING.", "ONLY THE ROOM.", "DEEPER."};
    static const char *const TWIST[PU_N] = {0, 0, "AND BACK.", "IN THREES.", "IN THREES.", "IN THREES.", "IN THREES.",
                                            "FROZEN.", "WOBBLY BITS.", "UPWARD.", "BREATHING.", "SEASICK."};
    if (fx == PU_HALF || fx == PU_DOUBLE) {
        static const struct { float r; const char *w; } SPEED[] = {
            {0.125f, "AN EIGHTH."}, {1.0f / 6.0f, "A SIXTH."}, {0.25f, "A QUARTER."}, {1.0f / 3.0f, "A THIRD."},
            {0.375f, "THREE EIGHTHS."}, {0.5f, "HALF."}, {2.0f / 3.0f, "TWO THIRDS."}, {0.75f, "THREE QUARTERS."},
            {4.0f / 3.0f, "A THIRD MORE."}, {1.5f, "ONE AND A HALF."}, {2.0f, "TWICE."}, {8.0f / 3.0f, "TWO AND TWO THIRDS."},
            {3.0f, "THREE TIMES."}, {4.0f, "FOUR TIMES."}};
        const float r = sy_punch_speed(fx, project_pk(fx, 0), mods);
        int i, best = 0;
        for (i = 1; i < (int)(sizeof SPEED / sizeof SPEED[0]); i++)
            if (mm_fabsf(mm_log2f(SPEED[i].r / r)) < mm_fabsf(mm_log2f(SPEED[best].r / r)))
                best = i;
        return SPEED[best].w;
    }
    if ((mods & PM_MORE) && (mods & PM_TWIST) && fx >= PU_REVERSE && fx <= PU_GATE)
        return fx == PU_REVERSE ? "SHORTER, IN THREES." : "FASTER, IN THREES.";
    return (mods & PM_TWIST) ? TWIST[fx] : (mods & PM_MORE) ? MORE[fx] : PUNCH_SAID[fx];
}
/* ------------------------------------------------------------ the loop --- */
/* SEQ, full screen: a cursor on the roll. Knob 1 its step, knob 2 its note, knob 3 the note's length; a step's
 * white key: there (on its nearest note), and again: that note goes, or one comes. */
static void seq_preview(int note)                       /* a short taste of it */
{
    if (ui.prev_on)
        sy_note_off(ui.preview);
    sy_note_on(note, 90);
    ui.preview = (uint8_t)note;
    ui.prev_on = 1;
    ui.prev_until = plat_ms() + 220u;
}
static void seq_knob(int k, int32_t e)
{
    const int n = loop_steps();
    if (k == 0) {                                        /* the step: along the bars (the bar on show follows) */
        ui.cur_step = (int16_t)(((ui.cur_step + (int)e) % n + n) % n);
        ui.loop_bar = (uint8_t)(ui.cur_step / 16);
        if (loop_nearest(ui.cur_step, ui.cur_note) == ui.cur_note)
            seq_preview(ui.cur_note);
    } else if (k == 1) {                                 /* the note: up and down, a semitone a click */
        const int v = ui.cur_note + (int)e;
        ui.cur_note = (uint8_t)(v < 0 ? 0 : v > 127 ? 127 : v);
        seq_preview(ui.cur_note);
    } else if (loop_nearest(ui.cur_step, ui.cur_note) == ui.cur_note)
        sy_loop_len(ui.cur_step, ui.cur_note, e > 0 ? 1 : -1);   /* its length */
    else
        ui_caption("NO NOTE HERE.", 800u);
}

/* the punches' knobs, what each is called (said when turned, and written by their dials) */
static void punch_knob(int k, int32_t e)
{
    static char b[32];
    const char *nm;
    int v, n = 0;
    if (ui.pk_fx < 0) {
        ui_caption("PUNCH SOMETHING FIRST.", 1200u);
        return;
    }
    v = project_pk(ui.pk_fx, k) + (int)e;
    v = v < 0 ? 0 : v > PU_KMAX ? PU_KMAX : v;
    if (v != project_pk(ui.pk_fx, k)) {
        project_pk_set(ui.pk_fx, k, v);
        sy_punch_knob(ui.pk_fx, k, v);
        mark_dirty();
    }
    nm = PK_NAME[PK_KIND[ui.pk_fx][k]];
    for (; *nm && n < 20; nm++)
        b[n++] = *nm;
    for (nm = v == 0 ? ": NONE." : v == PU_KMAX ? ": ALL OF IT." : e > 0 ? ": MORE." : ": LESS."; *nm && n < 31; nm++)
        b[n++] = *nm;
    b[n] = 0;
    ui_caption(b, 900u);
}

/* SEQ: step w (0..15) of the bar on show tapped (a white key; on the SMK-37 a pad too). Another step: the cursor
 * goes there (on its nearest note; none, one comes). The cursor's step again: its note goes, or one comes. */
static void step_tap(int w)
{
    const int st = ui.loop_bar * 16 + w, near = loop_nearest(st, ui.cur_note);
    if (st != ui.cur_step && near >= 0) {
        ui.cur_step = (int16_t)st;
        ui.cur_note = (uint8_t)near;
    } else {
        const int had = loop_nearest(st, ui.cur_note) == ui.cur_note;
        ui.cur_step = (int16_t)st;
        sy_loop_note(st, ui.cur_note);
        ui_caption(had ? "THAT NOTE: GONE." : "A NOTE.", 700u);
    }
    ui.focus_t = plat_ms();
    ui.page_until = plat_ms() + STAY_MS;
    seq_preview(ui.cur_note);                            /* (you hear it) */
}

/* PATTERNS: one of four, on the next bar (the one playing goes back to its slot as it is) */
static void pattern_pick(int p)
{
    static char cap[28];
    const int cur = proj.pat;
    int bars, i = 0;
    const char *q;
    proj.pat_bars[cur] = (uint8_t)(proj.par[P_LOOPBARS] + 1);
    bars = proj.pat_bars[p] ? proj.pat_bars[p] - 1 : proj.par[P_LOOPBARS];
    sy_loop_swap(cur, p, bars);
    ui.pat_next = (int8_t)p;
    for (q = "PATTERN "; *q; q++)
        cap[i++] = *q;
    cap[i++] = (char)('1' + p);
    for (q = p == cur ? ": STAYS." : sy_tel.drums_on ? " NEXT BAR" : proj.pat_n[p] ? "." : ": EMPTY."; *q; q++)
        cap[i++] = *q;
    cap[i] = 0;
    ui_caption(cap, 1200u);
    ui.page_until = plat_ms() + STAY_MS;
}
static void mute_toggle(int j)
{
    static const char *const NAME[3][2] = {{"DRUMS: BACK.", "DRUMS: QUIET."}, {"BASS: BACK.", "BASS: QUIET."},
                                           {"LOOP: BACK.", "LOOP: QUIET."}};
    ui.mute ^= (uint8_t)(1u << j);
    sy_mute(ui.mute);
    ui_caption(NAME[j][ui.mute >> j & 1u], 900u);
    ui.page_until = plat_ms() + STAY_MS;
}
static void key_down(int k)
{
    int n = KEY0_NOTE + k + 12 * proj.par[P_OCTAVE];
    n = n < 0 ? 0 : n > 127 ? 127 : n;
    if (punch_mode() && PUNCH_KEY[k] >= 0) {             /* a black key punches (the white ones still play) */
        const int fx = PUNCH_KEY[k];
        ui.punched |= 1u << k;
        ui.pk_fx = (int8_t)fx;                           /* (the knobs turn this one now) */
        sy_punch(fx, 1 + punch_mods(k));
        ui.btn_used |= 1u << B_FX;
        ui_caption(PUNCH_SAID[fx], 900u);
        ui.page_until = plat_ms() + STAY_MS;
        return;
    }
    if (PUNCH_KEY[k] < 0 && ((k > 0 && (ui.punched >> (k - 1) & 1u)) || (k < NKEYS - 1 && (ui.punched >> (k + 1) & 1u)))) {
        const int above = k > 0 && (ui.punched >> (k - 1) & 1u);   /* a white beside a punch: it changes it */
        const int pk = above ? k - 1 : k + 1;            /* (the punch it changes) */
        ui.modkeys |= 1u << k;
        punch_resend();
        ui_caption(punch_mod_said(PUNCH_KEY[pk], punch_mods(pk)), 900u);
        ui.page_until = plat_ms() + STAY_MS;
        return;
    }
    if (step_mode()) {   /* a white key: that 1/16 step of the bar on show. Another step: the cursor goes there (on its
                          * nearest note; none, one comes). The cursor's step again: its note goes, or one comes. */
        const int w = white_of(k);
        int j;
        for (j = 0; j < SY_PATS; j++)
            if (k == PAT_K[j])
                pattern_pick(j);
        for (j = 0; j < 3; j++)
            if (k == MUTE_K[j])
                mute_toggle(j);
        if (w >= 0)
            step_tap(w);
        return;
    }
    ui.key_note[k] = (uint8_t)n;
    ui.step_note = ui.cur_note = (uint8_t)n;             /* (a new step gets the last note you played: SEQ's cursor on it) */
#if BOARD_SMK37
    play(n, plat_key_vel(k));                            /* (the SMK's keys have velocity) */
#else
    play(n, 100);
#endif
}
static void key_up(int k)
{
    if (ui.punched >> k & 1u) {                          /* a punch lasts until its key is up (FX let go or not) */
        ui.punched &= ~(1u << k);
        sy_punch(PUNCH_KEY[k], 0);
        return;
    }
    if (ui.modkeys >> k & 1u) {
        ui.modkeys &= ~(1u << k);
        punch_resend();
        return;
    }
    if (step_mode() && white_of(k) >= 0)
        return;
    stop(ui.key_note[k]);
}

/* ------------------------------------------------------------ buttons --- */
static void reset_defaults(void)
{
    int i;
    for (i = 0; i < P_NPARAMS; i++)                      /* the settings back as they come (the levels and */
        proj.par[i] = sy_param_info(i)->def;             /* the patterns stay: it remembers) */
    proj.seen = 0;
    memset(proj.pk, 0, sizeof proj.pk);
    memset(proj.pat_bars, 0, sizeof proj.pat_bars);
    project_send_knobs();
    for (i = 0; i < P_NPARAMS; i++)
        sy_set(i, proj.par[i]);
    mark_dirty();
    ui_caption("FORGOT EVERYTHING.", 1800u);
}

/* TAP TEMPO: HOME tapped in time on the tape deck or the mixer: the last few gaps, averaged */
#define TAP_GAP_MS 1300u                                 /* (50 bpm is 1200 ms a beat) */
static void tap_tempo(void)
{
    const uint32_t now = plat_ms();
    if (ui.tap_n && now - ui.tap_last <= TAP_GAP_MS)
        ui.tap_iv[(ui.tap_n - 1) % 3] = now - ui.tap_last;
    else
        ui.tap_n = 0;
    ui.tap_n = (uint8_t)(ui.tap_n < 200 ? ui.tap_n + 1 : ui.tap_n);
    ui.tap_last = now;
    ui.page_until = now + STAY_MS;
    ui.focus_t = ui.act_t = now;
    if (ui.tap_n >= 2) {
        const int k = ui.tap_n - 1 < 3 ? ui.tap_n - 1 : 3;
        uint32_t sum = 0;
        int i, t;
        for (i = 0; i < k; i++)
            sum += ui.tap_iv[i];
        t = (int)((60000u * (uint32_t)k + sum / 2u) / sum);
        if (proj.par[P_CLOCK] == CK_FOLLOW && sy_tel.ext_bpm) {
            ui_caption("THEIR CLOCK DECIDES.", 1200u);
            return;
        }
        knob_set(P_TEMPO, t);
        ui.tempo_t = plat_ms() | 1u;                     /* (the number, big) */
        ui.cap_until = plat_ms();                        /* (no words over it) */
    }
}

static void button(int b)
{
    int i;
    if (ui.reset_ask) {
        ui.reset_ask = 0;
        if (b == B_SAVE) {
            reset_defaults();
            return;
        }
        ui_caption("KEPT.", 900u);
        return;
    }
    if (ui.naming) {                                     /* SAVE AS open: SAVE keeps it, anything else: never mind */
        save_close(b == B_SAVE);
        return;
    }
    if (b == B_HOME && !ui.tap_skip && ui.panel && (ui.page == PG_DECK || ui.page == PG_MIX)) {
        tap_tempo();                                     /* the tempo pages: HOME in time sets it (one tap: HOME) */
        return;
    }
    if (b == B_FX && ui.latch && ui.page == PG_PUNCH && !(plat_ms() - ui.last_up_t < DOUBLE_MS && ui.last_up_btn == B_FX)) {
        ui.latch = 0;                                    /* the punches staying: FX again lets them go */
        ui.held_btn = -1;
        ui.panel = 0;
        ui.page = PG_MACRO;
        ui_caption("PUNCHES: AWAY.", 900u);
        return;
    }
    if (b == B_HOME && ui.latch) {                       /* HOME ends a drawer that stays: the blob alone */
        ui.latch = 0;
        ui.held_btn = -1;
        ui.panel = 0;
        ui.page = PG_MACRO;
        ui_caption("HOME.", 800u);
        return;
    }
    {
        const uint32_t now = plat_ms();
        const int dbl = b != B_ARP && b == ui.last_up_btn && now - ui.last_up_t < DOUBLE_MS;
        int pg = -1;
        /* A part's button opens its first page; pressed again (its page open, and the last page button let
         * go: REC opening the loop's drawer doesn't count) its second page, and back. Twice fast: it stays. */
        if (dbl)
            pg = ui.page;
        else if (ui.panel && PAGE_BTN[ui.page] == b && ui.last_up_btn == b && PAGE_AGAIN[ui.page] >= 0)
            pg = PAGE_AGAIN[ui.page];
        else
            for (i = 0; pg < 0 && i < NPAGES; i++)
                if (PAGE_BTN[i] == b && !PAGE_NTH[i])
                    pg = i;
        if (pg == PG_LOOP && !(ui.panel && ui.page == PG_LOOP)) {   /* (a fresh look: the cursor on the last note played) */
            sy_loop_select(-1);
            ui.cur_note = ui.step_note;
            if (ui.cur_step >= loop_steps())
                ui.cur_step = 0;
            ui.loop_bar = (uint8_t)(ui.cur_step / 16);
        }
        if (pg >= 0) {                                   /* a part's button: its page while held, and 3 s on */
            set_page(pg);
            /* (no more nudges to a button's other pages: their tabs stand on the drawer) */
            ui.held_btn = (int8_t)b;
            ui.held_t = now;
            if (pg == PG_SETUP || pg == PG_LOOP)
                ui.latch = 1;                            /* (the settings and the loop, full screen: they stay until HOME) */
            if (dbl && !ui.latch) {
                ui.latch = 1;                            /* twice: it stays (other pages too) until HOME */
                ui_caption(pg == PG_PUNCH ? "PUNCHES STAY. " LBL_FX ": AWAY." : "STAYS OPEN.", 1200u);
            }
            return;
        }
    }
    switch (b) {
    case B_PLAY:
        sy_drums(!sy_tel.drums_on);
        ui_caption(sy_tel.drums_on ? "STOP." : sy_style_name(proj.par[P_STYLE]), 1200u);
        break;
    case B_REC:
        if (ui.btn >> B_HOME & 1u) {                     /* HOME + REC: the take undone */
            sy_loop_undo();
            ui_caption("UNDONE.", 1000u);
        } else if (ui.btn >> B_SAVE & 1u) {              /* SAVE + REC: the loop gone (and no save) */
            ui.btn_used |= 1u << B_SAVE;
            sy_loop_clear();
            ui_caption("LOOP: GONE.", 1200u);
        } else if (sy_tel.rec) {
            sy_rec(0);
            ui_caption("GOT IT.", 1000u);
        } else {
            sy_rec(1);
            ui_caption(sy_tel.drums_on ? "REC." : "READY...", 1200u);
            if (!ui.latch) {                             /* the loop's drawer: the count-in, the take going in */
                set_page(PG_LOOP);
                ui.page_until = plat_ms() + (sy_tel.drums_on ? STAY_MS : STAY_MS + 3000u);
            }
        }
        break;
    case B_OCTDN:
    case B_OCTUP:
        if (step_mode()) {                               /* the steps: the next bar, or the one before */
            const int bars = proj.par[P_LOOPBARS] == 2 ? 4 : proj.par[P_LOOPBARS] + 1;
            ui.loop_bar = (uint8_t)((ui.loop_bar + (b == B_OCTUP ? 1 : bars - 1)) % bars);
            ui.cur_step = (int16_t)(ui.loop_bar * 16 + ui.cur_step % 16);   /* (the cursor goes along) */
            ui.focus_t = plat_ms();
            break;
        }
        knob_set(P_OCTAVE, proj.par[P_OCTAVE] + (b == B_OCTUP ? 1 : -1));
        ui_caption(b == B_OCTUP ? "UP. WHY." : "DOWN.", 900u);
        break;
    case B_SAVE:                                         /* SAVE tapped: SAVE AS (the project saves itself, quietly) */
        save_open();
        break;
    default: break;
    }
}

/* a page button let go: its drawer slides away (ARP let go quickly: a tap, the arpeggiator on / off) */
static void button_up(int b)
{
    const uint32_t now = plat_ms();
    if (b != ui.held_btn)
        return;
    ui.held_btn = -1;
    ui.last_up_btn = (int8_t)b;
    ui.last_up_t = now;
    ui.page_until = now + STAY_MS;                       /* the drawer stays 3 s after the last touch */
    if (b == B_ARP && now - ui.held_t < TAP_MS) {
        ui.arp = !ui.arp;
        sy_arp(ui.arp);
        ui_caption(ui.arp ? ARP_MODE_NAME[proj.par[P_ARPMODE]] : "ARP: OFF", 1200u);
    }
}

static int cc_param;                                    /* CC 102 picks a parameter, CC 103 sets it (0..127 over its range) */
static void midi_cc(uint32_t cc, uint32_t v)
{
    switch (cc) {
    case 104: sy_drums(v >= 64u); break;               /* (the deck, for testing over USB) */
    case 105: sy_punch((int)(v & 63u), v >= 64u); break;   /* (a punch: 64 + n on, n off; for testing over USB) */
    case 102: cc_param = (int)v < P_NPARAMS ? (int)v : P_NPARAMS - 1; break;
    case 103: {
        const sy_param_t *pi = sy_param_info(cc_param);
        knob_set(cc_param, pi->lo + (int)(((int32_t)v * (pi->hi - pi->lo) + 63) / 127));
        break;
    }
    case 1: sy_mod((int)v); break;
    case 64: sy_sustain(v >= 64u); break;               /* the pedal */
    case 7: knob_set(P_VOLUME, (int)(v * 100u / 127u)); break;
    case 71: knob_set(P_RESO, (int)(v * 100u / 127u)); break;
    case 74: knob_set(P_CUTOFF, (int)(v * 100u / 127u)); break;
    case 73: knob_set(P_ATTACK, (int)(v * 100u / 127u)); break;
    case 72: knob_set(P_RELEASE, (int)(v * 100u / 127u)); break;
    case 91: knob_set(P_REVERB, (int)(v * 100u / 127u)); break;
    case 93: knob_set(P_CHORUS, (int)(v * 100u / 127u)); break;
    case 94: knob_set(P_DELAY, (int)(v * 100u / 127u)); break;
    case 70: knob_set(P_POS, (int)(v * 100u / 127u)); break;
    case 123: sy_panic(); break;
    default: break;
    }
}

/* ---------------------------------------------------- a MIDI clock in --- */
/* CLOCK FOLLOW: its tempo from the times of the last clocks (stamped as they arrived), where it is from the
 * count since its Start; both to the engine, which follows. Two seconds without one: its own tempo again. */
#define CK_HIST 25
static struct {
    uint16_t t[CK_HIST];               /* the last clocks' arrival (ms, low 16 bits) */
    uint8_t n, w, started, start_pend;
    uint32_t clocks;                   /* since the first after Start */
    uint32_t seen;                     /* plat_ms of the newest */
    float est, sent;                   /* the tempo: as measured (smoothed), as last sent (0 none) */
} ck;
static void clock_in(uint32_t st, uint32_t stamp)
{
    if (proj.par[P_CLOCK] != CK_FOLLOW)
        return;
    if (st == 0xF8u) {
        ck.t[ck.w] = (uint16_t)stamp;
        ck.w = (uint8_t)((ck.w + 1) % CK_HIST);
        ck.n += ck.n < CK_HIST;
        ck.seen = plat_ms();
        if (ck.start_pend) {                             /* (the first clock after Start: beat one) */
            ck.start_pend = 0;
            ck.started = 1;
            ck.clocks = 0;
            sy_clock_start();
        }
        ck.clocks++;
    } else if (st == 0xFAu) {
        ck.start_pend = 1;
    } else if (st == 0xFBu) {
        sy_drums(1);
    } else if (st == 0xFCu) {
        ck.started = ck.start_pend = 0;
        sy_drums(0);
    }
}
static void clock_frame(void)
{
    const uint32_t now = plat_ms();
    uint16_t newest, span;
    float b, per;
    if (proj.par[P_CLOCK] != CK_FOLLOW || (ck.n && now - ck.seen > 2000u)) {
        if (ck.sent > 0.0f) {
            sy_clock_bpm(0);
            if (proj.par[P_CLOCK] == CK_FOLLOW)
                ui_caption("THEIR CLOCK STOPPED. MINE, THEN.", 1600u);
        }
        memset(&ck, 0, sizeof ck);
        return;
    }
    if (ck.n < 7)
        return;
    newest = ck.t[(ck.w + CK_HIST - 1) % CK_HIST];
    span = (uint16_t)(newest - ck.t[(ck.w + CK_HIST - ck.n) % CK_HIST]);
    if (!span)
        return;
    per = (float)span / (float)(ck.n - 1);               /* ms a clock */
    b = 60000.0f / (24.0f * per);
    if (b < 20.0f || b > 300.0f)
        return;
    ck.est = ck.est > 0.0f ? ck.est + (b - ck.est) * 0.15f : b;
    if (ck.est - ck.sent > 0.05f || ck.sent - ck.est > 0.05f) {
        static char cap[24];
        const int t = (int)(ck.est + 0.5f);
        if (ck.sent <= 0.0f) {                           /* (found one) */
            int i = 0;
            const char *q;
            for (q = "FOLLOWING: "; *q; q++)
                cap[i++] = *q;
            if (t >= 100)
                cap[i++] = (char)('0' + t / 100);
            cap[i++] = (char)('0' + t / 10 % 10);
            cap[i++] = (char)('0' + t % 10);
            for (q = " BPM"; *q; q++)
                cap[i++] = *q;
            cap[i] = 0;
            ui_caption(cap, 1600u);
        }
        ck.sent = ck.est;
        sy_clock_bpm((int)(ck.est * 100.0f + 0.5f));
    }
    if (ck.started) {                                    /* where it is now: its newest clock, and the time since */
        const float d = (float)(uint16_t)((uint16_t)now - newest) / per, since = d < 0.0f ? 0.0f : d > 1.0f ? 1.0f : d;
        const float at = ((float)(ck.clocks - 1u) + since) * (1.0f / 24.0f);
        const int whole = (int)at;
        sy_clock_pos(whole, (int)((at - (float)whole) * 10000.0f));
    }
}

static void midi_in(void)
{
    uint32_t pkt;
    while (plat_midi_in(&pkt)) {
        uint32_t st = (pkt >> 8) & 0xFFu, d1 = (pkt >> 16) & 0x7Fu, d2 = (pkt >> 24) & 0x7Fu, type = st & 0xF0u;
        if (st >= 0xF0u) {                               /* real time: the clock (its arrival time in the top bytes) */
            clock_in(st, pkt >> 16);
            continue;
        }
        if (proj.par[P_MIDICH] && (st & 0x0Fu) + 1u != (uint32_t)proj.par[P_MIDICH])
            continue;
        if (type == 0x90u && d2) {
            sy_note_on((int)d1, (int)d2);
            xp_gain();
        } else if (type == 0x80u || type == 0x90u) {
            sy_note_off((int)d1);
        } else if (type == 0xB0u) {
            midi_cc(d1, d2);
        } else if (type == 0xC0u) {
            load_mood((int)(d1 % NMOOD));
        } else if (type == 0xE0u) {
            sy_bend((int)(d2 << 7 | d1) - 8192);
        } else if (type == 0xD0u) {                      /* channel pressure */
            sy_press((int)d1);
        } else if (type == 0xA0u) {                      /* a key's own pressure: taken as everyone's */
            sy_press((int)d2);
        }
        ui.act_t = plat_ms();
    }
}


#if BOARD_SMK37
/* ---------------------------------------------------------- the SMK-37 --- */
/* The SMK-37's own controls, over the FM-1's (its 27 middle keys, buttons and knobs work as on the FM-1):
 *   the top row of pads: the band's drums by hand (kick, snare, clap, hat, open hat, perc), the last two held:
 *     the drums, the bass quiet while held (a break);
 *   the bottom row: the punches, held (HALF DOUBLE STOP REVERSE REPEAT GATE CRUSH WOBBLE; SHIFT as a pad goes
 *     down: GRAIN SWEEP WASH on the first three), pressed hard and held there: MORE, > held: TWIST;
 *   SEQ open: the 16 pads are the bar's steps (as the white keys);
 *   K5..K8: the macros (EYES BITE NERVES ROOM), on any page (but the loop's, SAVE AS, the settings', the punch's:
 *     there they do the page's job);
 *   the faders: the open page's four knobs; on a page without (the macros, the mixer...), or with FADER BANK: the
 *     mix (the voices, the drums, the bass, the walls; the levels with an audio taper). A fader takes over only
 *     once it passes where the sound is (the page's drawer shows where);
 *   KNOB BANK tapped: the band's knobs (tape, tempo, swing, human), again: back; held: SHIFT (SHIFT + SEQ REC:
 *     undo the take, SHIFT + SEQ twice: clear the loop, SHIFT + < >: the tempo);
 *   < >: a drawer's pages; no drawer: the band's tape (on the bar);
 *   K1 (the volume): its level shows; the wheels: bend and the mod wheel; the outer ten keys: more notes. */
enum { SMK_PAD_DRUMS = 6, SMK_PAD_BREAK = 6, SMK_PAD_NOBASS = 7, SMK_PAD_PU0 = 8 };
static const int8_t SMK_PAD_PU[2][8] = {{PU_HALF, PU_DOUBLE, PU_STOP, PU_REVERSE, PU_REPEAT, PU_GATE, PU_CRUSH, PU_WOBBLE},
                                        {PU_GRAIN, PU_SWEEP, PU_WASH, PU_REVERSE, PU_REPEAT, PU_GATE, PU_CRUSH, PU_WOBBLE}};
static const uint8_t SMK_MIX_PAR[NFADERS] = {P_SYNTH, P_DRUMS, P_BASS, P_REVERB};
static const char *const SMK_MIX_SAID[NFADERS] = {"THE VOICES.", "THE DRUMS.", "THE BASS.", "THE WALLS."};
static const char *const SMK_MACRO_SAID[4] = {"EYES.", "BITE.", "NERVES.", "ROOM."};
/* a punch pad's pressure: MORE only when pressed hard and held there (not the hit itself, not a wobble) */
#define SMK_PU_SETTLE_MS 250u          /* the hit's own spike: ignored this long */
#define SMK_PU_MORE_ON 104             /* smoothed pressure (0..127) to reach ... */
#define SMK_PU_MORE_MS 150u            /* ... and to stay over this long: MORE */
#define SMK_PU_MORE_OFF 72             /* MORE until it falls under this */
#define SMK_CLEAR_ASK_MS 2500u         /* SHIFT + SEQ: the loop goes if asked again this soon */
static struct {
    int8_t pad_pu[NPADS];              /* the punch a bottom pad started, -1 none */
    uint8_t pad_mods[NPADS];           /* ...and the PM_* it was last sent with */
    uint8_t pad_flash[NPADS];          /* a hit's glow, fading */
    uint8_t pad_down[NPADS];
    uint8_t pad_pr[NPADS];             /* a punch pad's pressure, smoothed */
    uint32_t pad_t[NPADS];             /* when it was hit */
    uint32_t over_t[NPADS];            /* since when it has been over MORE's line (0: it isn't) */
    uint8_t fbank;                     /* FADER BANK: 0 the faders follow the page, 1 they stay on the mix */
    uint8_t fpar[NFADERS];             /* the parameter a fader moved last (another: it must meet it again) */
    uint8_t armed[NFADERS];            /* the fader has met the sound: it sets it */
    int16_t fset[NFADERS];             /* what it set last (another change: it must meet it again) */
    int8_t flast[NFADERS];
    uint8_t outer_note[NKEYS_SMK];
    int16_t bend;
    uint8_t mod;
    uint8_t kb_used;                   /* KNOB BANK held with something else: SHIFT, not a tap */
    int8_t kb_back;                    /* the page before KNOB BANK opened the band's */
    uint32_t eaten;                    /* buttons a SHIFT combination took: their release goes nowhere */
    uint32_t clear_ask;                /* SHIFT + SEQ once: the time the ask ends (0 none) */
    uint32_t master;                   /* the volume, as last seen */
    uint32_t tel_n[4];                 /* the band's hits seen (kick, snare, hat, perc) */
} smk OM_POOL;                                           /* (data RAM is full: the pool, cleared by smk_init) */

static void smk_init(void)
{
    int i;
    memset(&smk, 0, sizeof smk);
    for (i = 0; i < NPADS; i++)
        smk.pad_pu[i] = -1;
    for (i = 0; i < NFADERS; i++)
        smk.flast[i] = -1;
    smk.kb_back = -1;
    smk.master = plat_master();
}

static int smk_shift(void) { return ui.btn >> BX_KBANK & 1u; }
static int smk_twist(void) { return ui.btn >> BX_RIGHT & 1u; }
static void smk_drawer(int pg)                           /* a page's drawer, a moment (a page that stays, stays) */
{
    if (!ui.latch)
        set_page(pg);
    ui.panel = 1;
    ui.page_until = plat_ms() + STAY_MS;
    ui.act_t = plat_ms();
}

static void smk_pad(int pad, int vel)
{
    if (pad < SMK_PAD_PU0) {                             /* the top row: the drums */
        smk.pad_down[pad] = vel > 0;
        if (pad < SMK_PAD_DRUMS) {
            if (vel > 0) {
                sy_hit(SY_TR_KICK + pad, vel);
                smk.pad_flash[pad] = 255;
            }
            return;
        }
        ui.mute = (uint8_t)((ui.mute & ~(SY_MUTE_DRUMS | SY_MUTE_BASS)) |
                            (smk.pad_down[SMK_PAD_BREAK] ? SY_MUTE_DRUMS : 0) | (smk.pad_down[SMK_PAD_NOBASS] ? SY_MUTE_BASS : 0));
        sy_mute(ui.mute);
        if (vel > 0)
            ui_caption(pad == SMK_PAD_BREAK ? "BREAK." : "NO BASS.", 700u);
        return;
    }
    if (vel > 0) {                                       /* the bottom row: a punch while held */
        const int alt = smk_shift() && pad - SMK_PAD_PU0 < 3;
        const int fx = SMK_PAD_PU[alt][pad - SMK_PAD_PU0];
        if (alt)
            smk.kb_used = 1;
        smk.pad_pu[pad] = (int8_t)fx;
        smk.pad_mods[pad] = (uint8_t)(smk_twist() ? PM_TWIST : 0);
        smk.pad_pr[pad] = 0;
        smk.pad_t[pad] = plat_ms();
        smk.over_t[pad] = 0;
        ui.pk_fx = (int8_t)fx;
        sy_punch(fx, 1 + smk.pad_mods[pad]);
        ui_caption(PUNCH_SAID[fx], 900u);
    } else if (smk.pad_pu[pad] >= 0) {
        sy_punch(smk.pad_pu[pad], 0);
        smk.pad_pu[pad] = -1;
    }
}

static void smk_punch_mods(void)                         /* pressed hard and held there: MORE; > held: TWIST */
{
    const uint32_t now = plat_ms();
    int p;
    for (p = SMK_PAD_PU0; p < NPADS; p++)
        if (smk.pad_pu[p] >= 0) {
            const int was = smk.pad_mods[p] & PM_MORE;
            int pr = smk.pad_pr[p], more = was;
            pr += (plat_pad_press(p) - pr) / 4;          /* (smoothed: a wobble is not a press) */
            smk.pad_pr[p] = (uint8_t)pr;
            if (now - smk.pad_t[p] < SMK_PU_SETTLE_MS) {
                smk.over_t[p] = 0;                       /* (the hit's spike is not pressure) */
            } else if (!was) {
                if (pr < SMK_PU_MORE_ON)
                    smk.over_t[p] = 0;
                else if (!smk.over_t[p])
                    smk.over_t[p] = now | 1u;
                else if (now - smk.over_t[p] >= SMK_PU_MORE_MS)
                    more = 1;
            } else if (pr < SMK_PU_MORE_OFF) {
                more = 0;
                smk.over_t[p] = 0;
            }
            {
                const uint8_t m = (uint8_t)((more ? PM_MORE : 0) | (smk_twist() ? PM_TWIST : 0));
                if (m != smk.pad_mods[p]) {
                    smk.pad_mods[p] = m;
                    sy_punch(smk.pad_pu[p], 1 + m);
                    ui_caption(punch_mod_said(smk.pad_pu[p], m), 900u);
                }
            }
        }
}

/* the faders: the levels with an audio taper (half way up: a quarter of the gain, as a mixer's fader), the rest
 * straight */
static int smk_is_level(int par) { return par == P_SYNTH || par == P_DRUMS || par == P_BASS; }
static int smk_f2p(int par, int v)                       /* a fader's 0..127: the parameter's value */
{
    const sy_param_t *pi = sy_param_info(par);
    const int span = pi->hi - pi->lo;
    if (smk_is_level(par))
        return pi->lo + (v * v * span + 127 * 127 / 2) / (127 * 127);
    return pi->lo + (v * span + 63) / 127;
}
static int smk_p2f(int par)                              /* where the fader would stand for the value now */
{
    int v = 0;
    while (v < 127 && smk_f2p(par, v) < proj.par[par])
        v++;
    return v;
}

/* the faders follow the page: its four knobs (K5..K8 are the macros). A page without four plain settings (the
 * macros, the mixer, the loop, the punches, SAVE AS, the settings), or FADER BANK: the mix. */
static int smk_page_faders(void)
{
    const int pg = ui.page;
    return !smk.fbank && pg != PG_MACRO && pg != PG_MIX && pg != PG_LOOP && pg != PG_PUNCH && pg != PG_SAVE &&
           pg != PG_SETUP && PAGE_KNOB[pg][0] != K_NONE;
}

static void smk_faders(void)
{
    const int on_page = smk_page_faders();
    int i;
    for (i = 0; i < NFADERS; i++) {
        const int v = plat_fader(i), par = on_page ? PAGE_KNOB[ui.page][i] : SMK_MIX_PAR[i];
        int t;
        if (v < 0 || par == K_NONE)
            continue;
        if (smk.flast[i] < 0) {                          /* (the first reading: where it stands, nothing set) */
            smk.flast[i] = (int8_t)v;
            smk.fpar[i] = (uint8_t)par;
            continue;
        }
        if (smk.fpar[i] != par || (smk.armed[i] && proj.par[par] != smk.fset[i])) {
            smk.armed[i] = 0;                            /* another page, or changed elsewhere: meet it again */
            smk.fpar[i] = (uint8_t)par;
        }
        if (v == smk.flast[i])
            continue;
        t = smk_p2f(par);
        if (!smk.armed[i] && ((smk.flast[i] - t) * (v - t) <= 0 || (v - t) * (v - t) <= 4))
            smk.armed[i] = 1;                            /* it passed where the sound is: it takes over */
        smk.flast[i] = (int8_t)v;
        if (on_page) {                                   /* the page's drawer, that knob lit: where the sound is */
            smk_drawer(ui.page);
            ui.touched = (int8_t)i;
        } else if (ui.page == PG_MACRO || ui.page == PG_MIX || !smk.fbank) {
            smk_drawer(PG_MIX);                          /* the mixer's (a page the faders left alone stays) */
            ui.touched = -1;
        }
        if (!smk.armed[i]) {
            ui_caption(v < t ? "HIGHER, TO MEET IT." : "LOWER, TO MEET IT.", 600u);
            continue;
        }
        knob_set(par, smk_f2p(par, v));
        smk.fset[i] = proj.par[par];
        if (par == P_STYLE)
            beat_changed();                              /* (a new tape: on the bar) */
        else if (par == P_TEMPO)
            ui.tempo_t = plat_ms() | 1u;
        else if (on_page)
            say_choice(par);
        if (!on_page)
            ui_caption(SMK_MIX_SAID[i], 600u);
    }
}

/* K5..K8: the macros, on any page (but where the knobs move something no fader can: the loop's cursor, SAVE AS,
 * the settings' list, the punch's knobs; there they do that). 1: taken. */
static int smk_macro_knob(int i, int32_t e)
{
    if (ui.panel && (ui.page == PG_LOOP || ui.page == PG_SETUP || ui.page == PG_PUNCH || ui.page == PG_SAVE))
        return 0;
    turn(EN_K1 + i, PAGE_KNOB[PG_MACRO][i], e);
    ui_caption(SMK_MACRO_SAID[i], 600u);
    ui.mac_t = plat_ms() | 1u;                           /* (the four dials, a moment: blob.c) */
    ui.mac_k = (int8_t)i;
    if (ui.page == PG_MACRO && ui.panel) {               /* (the macros' own drawer: that dial lit) */
        ui.touched = (int8_t)i;
        if (ui.held_btn < 0)
            ui.page_until = plat_ms() + STAY_MS;
    }
    ui.focus_t = ui.act_t = plat_ms();
    return 1;
}

static int smk_page_step(int dir)                        /* < >: the open drawer's next or previous page (1: done) */
{
    int pg = -1, i;
    if (!ui.panel || PAGE_BTN[ui.page] == B_NONE)
        return 0;
    if (dir > 0)
        pg = PAGE_AGAIN[ui.page];
    else
        for (i = 0; i < NPAGES; i++)
            if (PAGE_AGAIN[i] == ui.page)
                pg = i;
    if (pg < 0)
        return 0;
    set_page(pg);
    ui.page_until = plat_ms() + STAY_MS;
    return 1;
}

static void smk_arrow(int dir)                           /* < >: a drawer's pages; none open, the band's tape */
{
    if (smk_shift()) {                                   /* SHIFT: the tempo */
        smk.kb_used = 1;
        knob_set(P_TEMPO, proj.par[P_TEMPO] + dir);
        ui.act_t = plat_ms();
        return;
    }
    if (smk_page_step(dir))
        return;
    knob_set(P_STYLE, (proj.par[P_STYLE] + (dir > 0 ? 1 : ST_N - 1)) % ST_N);
    beat_changed();                                      /* (playing: it comes in on the bar) */
    smk_drawer(PG_DECK);
    ui.touched = 0;
}

static void smk_kbank_tap(void)                          /* KNOB BANK alone: the band's knobs (tape, tempo, swing, */
{                                                        /* human), and again: back */
    if (ui.panel && ui.page == PG_DECK) {
        if (smk.kb_back >= 0 && smk.kb_back != PG_DECK)
            set_page(smk.kb_back);
        else
            ui.panel = 0;
        smk.kb_back = -1;
        ui.page_until = plat_ms() + STAY_MS;
        return;
    }
    smk.kb_back = (int8_t)(ui.panel ? ui.page : -1);
    smk_drawer(PG_DECK);
    ui_caption("THE BAND.", 800u);
}

/* SHIFT (KNOB BANK held) with a button: SHIFT + SEQ REC: the last take undone; SHIFT + SEQ, twice: the loop
 * cleared. 1: taken (the button does nothing else, its release neither). */
static int smk_shift_btn(int b)
{
    if (!smk_shift() || (b != B_REC && b != B_SEQ))
        return 0;
    smk.kb_used = 1;
    smk.eaten |= 1u << b;
    if (b == B_REC) {
        sy_loop_undo();
        ui_caption("UNDONE.", 1000u);
    } else if (smk.clear_ask && (int32_t)(smk.clear_ask - plat_ms()) > 0) {
        smk.clear_ask = 0;
        sy_loop_clear();
        ui_caption("LOOP: GONE.", 1200u);
    } else {
        smk.clear_ask = plat_ms() + SMK_CLEAR_ASK_MS;
        ui_caption("CLEAR? AGAIN: YES", SMK_CLEAR_ASK_MS);
    }
    ui.act_t = plat_ms();
    return 1;
}

static void smk_input(uint32_t pressed, uint32_t released)
{
    int ev, i;
    if (pressed >> BX_KBANK & 1u)
        smk.kb_used = 0;
    if ((released >> BX_KBANK & 1u) && !smk.kb_used)
        smk_kbank_tap();
    if (pressed >> BX_FBANK & 1u) {
        smk.fbank ^= 1u;
        for (i = 0; i < NFADERS; i++)
            smk.armed[i] = 0;
        ui_caption(smk.fbank ? "FADERS: THE MIX." : "FADERS: THE PAGE.", 1200u);
    }
    if (pressed >> BX_LEFT & 1u)
        smk_arrow(-1);
    if (pressed >> BX_RIGHT & 1u) {
        int held = 0;
        for (i = SMK_PAD_PU0; i < NPADS; i++)
            held |= smk.pad_pu[i] >= 0;
        if (!held)                                       /* (punching, > is TWIST) */
            smk_arrow(1);
    }
    if (smk.clear_ask && (int32_t)(smk.clear_ask - plat_ms()) <= 0)
        smk.clear_ask = 0;
    while ((ev = plat_pad_event()) >= 0) {
        const int pad = ev >> 8 & 15, vel = ev & 0xFF;
        if (vel > 0 && step_mode())                      /* SEQ open: the 16 pads are the bar's steps */
            step_tap(pad);
        else
            smk_pad(pad, vel);
        ui.act_t = plat_ms();
    }
    smk_punch_mods();
    while ((ev = plat_key_event()) >= 0) {               /* the outer ten keys: more notes (F3 is keybed key 5) */
        const int k = ev >> 8, vel = ev & 0xFF;
        if (k >= NKEYS_SMK)
            continue;
        if (vel) {
            int n = KEY0_NOTE + k - 5 + 12 * proj.par[P_OCTAVE];
            n = n < 0 ? 0 : n > 127 ? 127 : n;
            smk.outer_note[k] = (uint8_t)n;
            play(n, vel);
        } else {
            stop(smk.outer_note[k]);
        }
        ui.act_t = plat_ms();
    }
    smk_faders();
    {
        const int b = plat_bend(), m = plat_modwheel();
        const uint32_t mv = plat_master();
        if (b != smk.bend) {
            smk.bend = (int16_t)b;
            sy_bend(b);
        }
        if (m != smk.mod) {
            smk.mod = (uint8_t)m;
            sy_mod(m);
        }
        if (mv != smk.master) {                          /* the volume knob: its level shows a moment */
            smk.master = mv;
            ui.vol_t = plat_ms() | 1u;
            ui.act_t = plat_ms();
        }
    }
}

/* the pads' colours: the drums a cold glow that flares on each hit (the band's too), BREAK / NO BASS violet, lit
 * while held; the punches dim, bright while held (warm: they hurt). SEQ open: the bar's steps (the cursor bright, a
 * step with a note dim). */
static void smk_leds(void)
{
    static const uint32_t TEL_PAD[4] = {0, 1, 3, 5};
    const uint32_t tel[4] = {sy_tel.kick_n, sy_tel.snare_n, sy_tel.hat_n, sy_tel.perc_n};
    uint32_t rgb[NPADS];
    int i;
    for (i = 0; i < 4; i++)
        if (tel[i] != smk.tel_n[i]) {
            smk.tel_n[i] = tel[i];
            smk.pad_flash[TEL_PAD[i]] = smk.pad_flash[TEL_PAD[i]] > 160 ? smk.pad_flash[TEL_PAD[i]] : 160;
        }
    if (step_mode()) {
        for (i = 0; i < NPADS; i++) {
            const int st = ui.loop_bar * 16 + i;
            rgb[i] = st == ui.cur_step ? 0x707070u : loop_nearest(st, ui.cur_note) >= 0 ? 0x183050u : 0x020306u;
        }
        plat_pad_leds(rgb);
        return;
    }
    for (i = 0; i < SMK_PAD_DRUMS; i++) {
        const uint32_t f = smk.pad_flash[i];
        rgb[i] = (4u + f / 8u) << 16 | (6u + f / 6u) << 8 | (12u + f / 3u);
        smk.pad_flash[i] = (uint8_t)(f > 24u ? f - 24u : 0u);
    }
    for (i = SMK_PAD_DRUMS; i < SMK_PAD_PU0; i++)
        rgb[i] = smk.pad_down[i] ? 0x7020A0u : 0x0E0418u;  /* (BREAK, NO BASS: switches, not drums: violet) */
    for (i = SMK_PAD_PU0; i < NPADS; i++)
        rgb[i] = smk.pad_pu[i] >= 0 ? ((smk.pad_mods[i] & PM_MORE) ? 0xA03010u : 0x602008u) : 0x0A0402u;
    plat_pad_leds(rgb);
}
#endif

static void input(void)
{
    uint32_t btn = plat_buttons(), keys = plat_keys(), ch, i;
    int32_t e;
    ch = btn ^ ui.btn;
    ui.btn = btn;
#if BOARD_SMK37
    smk_input(ch & btn, ch & ~btn);
#endif
    for (i = 0; i < NB; i++) {
        uint32_t m = 1u << i;
        if (!(ch & m))
            continue;
#if BOARD_SMK37
        if ((btn & m) && smk_shift_btn((int)i))
            continue;                                    /* (SHIFT's: nothing else) */
        if (!(btn & m) && (smk.eaten & m)) {
            smk.eaten &= ~m;
            continue;
        }
#endif
        if (btn & m) {
            ui.btn_used &= ~m;
            if (i == B_SAVE)
                ui.save_t = plat_ms();
            else
                button((int)i);                         /* the rest act on the press */
        } else if (i == B_SAVE && !(ui.btn_used & m)) {
            button((int)i);
        } else if (i != B_SAVE) {
            button_up((int)i);
        }
    }
    if ((btn >> B_SAVE & 1u) && !(ui.btn_used >> B_SAVE & 1u) && plat_ms() - ui.save_t >= SAVE_HOLD_MS) {
        ui.reset_ask = plat_ms() + RESET_ASK_MS;         /* SAVE held: forget everything? */
        ui.btn_used |= 1u << B_SAVE;
        ui_caption("FORGET ALL? " LBL_SAVE ": YES", RESET_ASK_MS);
    }
    if (ui.reset_ask && (int32_t)(plat_ms() - ui.reset_ask) >= 0) {
        ui.reset_ask = 0;
        ui_caption("KEPT.", 900u);
    }
    ch = keys ^ ui.keys;
    ui.keys = keys;
    for (i = 0; i < NKEYS; i++)
        if (ch >> i & 1u) {
            if (keys >> i & 1u)
                key_down((int)i);
            else
                key_up((int)i);
        }
    /* the lowest and the highest key together: it gives up, flat */
    {
        const uint32_t both = 1u | 1u << (NKEYS - 1);
        uint8_t p = (keys & both) == both && !punch_mode();   /* (not while punching) */
        if (p && !ui.pancake)
            ui_caption("SAME.", 2000u);
        ui.pancake = p;
    }
    if (btn || keys || ch)
        ui.act_t = plat_ms();
    midi_in();
    if ((e = plat_enc(EN_ALGO)) != 0) {                  /* the instrument: its table */
        knob_set(P_TABLE, (proj.par[P_TABLE] + (e > 0 ? 1 : SY_NTABLE - 1)) % SY_NTABLE);
        say_choice(P_TABLE);
        if (!ui.latch) {                                 /* (a page that stays, stays) */
            set_page(PG_BODY);
            ui.touched = 0;
        }
        ui.panel = 1;
        ui.page_until = plat_ms() + STAY_MS;
        ui.act_t = plat_ms();
    }
    if ((e = plat_enc(EN_SELECT)) != 0) {                /* the drum tape */
        knob_set(P_STYLE, (proj.par[P_STYLE] + (e > 0 ? 1 : ST_N - 1)) % ST_N);
        beat_changed();
        if (!ui.latch) {
            set_page(PG_DECK);
            ui.touched = 0;
        }
        ui.panel = 1;
        ui.page_until = plat_ms() + STAY_MS;
        ui.act_t = plat_ms();
    }
    if ((e = plat_enc(EN_PRESET)) != 0) {                /* the preset: its mood (factory, then yours); SAVE AS: the slot */
        if (ui.naming)
            name_knob(3, e);
        else
            load_mood(mood_step(ui.mood, e));
        ui.act_t = plat_ms();
    }
    for (i = 0; i < 4; i++)
        if ((e = plat_enc(EN_K1 + (int)i)) != 0) {
            if (ui.naming) {
                name_knob((int)i, e);
                ui.page_until = plat_ms() + STAY_MS;
                ui.focus_t = ui.act_t = plat_ms();
                continue;
            }
            if (ui.panel && ui.page == PG_SETUP) {       /* SETTINGS: knob 1 the row, knob 2 its value */
                /* a list is stepped through one at a time: a click that came as two steps, or a quick turn,
                 * jumped a row (GLIDE, right under VOICES, was hard to stop on), so one step a turn and no
                 * sooner than LIST_MS after the last; the rows stop at the ends (round, one click back from
                 * VOICES was TUNE). The host's spin stays exact. */
                static uint32_t list_t[2];
                const uint32_t now = plat_ms();
                int32_t one = e;
                if (i < 2 && !accel_off) {
                    one = now - list_t[i] >= LIST_MS ? (e > 0 ? 1 : -1) : 0;
                    if (one)
                        list_t[i] = now;
                }
                if (i == 0) {
                    const int r = (int)ui.set_row + (int)one;
                    ui.set_row = (uint8_t)(r < 0 ? 0 : r >= NSET ? NSET - 1 : r);
                } else if (i == 1) {
                    const set_row_t *w = &SET_ROWS[ui.set_row];
                    const sy_param_t *p = sy_param_info(w->par);
                    const int n = p->hi - p->lo + 1;
                    if (w->words)                        /* (words go round, one at a time) */
                        knob_set(w->par, p->lo + ((proj.par[w->par] - p->lo + (int)one) % n + n) % n);
                    else
                        knob_set(w->par, proj.par[w->par] + accel(EN_K2, e, p->hi - p->lo));
                }
                ui.focus_t = ui.act_t = plat_ms();
                continue;
            }
            if (ui.panel && ui.page == PG_PUNCH) {       /* PUNCH: the last one punched, its two knobs (3 and 4: nothing) */
                if (i >= PU_KN)
                    continue;
                punch_knob((int)i, e);
                ui.touched = (int8_t)i;
                if (ui.held_btn < 0)
                    ui.page_until = plat_ms() + STAY_MS;
                ui.focus_t = ui.act_t = plat_ms();
                continue;
            }
#if BOARD_SMK37
            if (smk_macro_knob((int)i, e))
                continue;                                /* (K5..K8: the macros; the faders: the page) */
#endif
            if (ui.page == PG_LOOP && i < 3)             /* the cursor: step, note; the note's length */
                seq_knob((int)i, e);
            else
                turn(EN_K1 + (int)i, PAGE_KNOB[ui.page][i], e);
            ui.touched = (int8_t)i;
            ui.panel = 1;
            if (ui.held_btn < 0)
                ui.page_until = plat_ms() + STAY_MS;
            ui.preset_t = 0;
            ui.focus_t = ui.act_t = plat_ms();
        }
}

/* ------------------------------------------------------------- lights --- */
static void leds(void)
{
    uint32_t b = PAGE_BTN[ui.page] < NB ? 1u << PAGE_BTN[ui.page] : 0u, dim = 0u, beside = 0u;
    if (sy_tel.drums_on && sy_tel.step % (sy_tel.steps / 4u ? sy_tel.steps / 4u : 4u) != 0u)
        b |= 1u << B_PLAY;                               /* lit, dark on each beat */
    if (sy_tel.rec == 2 || (sy_tel.rec == 1 && (plat_ms() / 125u) & 1u))
        b |= 1u << B_REC;                                /* recording: lit; counting in: blinking */
    if (ui.arp)
        b |= 1u << B_ARP;
#if BOARD_SMK37
    if (smk.fbank)
        b |= 1u << BX_FBANK;                             /* the faders kept on the mix: FADER BANK lit */
    if (ui.panel && ui.page == PG_DECK)
        b |= 1u << BX_KBANK;                             /* the band's knobs: KNOB BANK lit */
    smk_leds();
#endif
    if (step_mode() && proj.par[P_LOOPBARS] > 0)        /* the steps: OCT- / OCT+ go through the bars */
        b |= 1u << B_OCTDN | 1u << B_OCTUP;
    else if (proj.par[P_OCTAVE] != 0)                    /* up or down an octave or more: that way lit */
        b |= 1u << (proj.par[P_OCTAVE] > 0 ? B_OCTUP : B_OCTDN);
    if (punch_mode() || ui.punched) {                    /* punching: the black pads dim, the whites beside a punch lit */
        int k;
        for (k = 0; k < NKEYS; k++) {
            if (punch_mode() && PUNCH_KEY[k] >= 0)
                dim |= 1u << k;
            if (ui.punched >> k & 1u)
                beside |= (k > 0 ? 1u << (k - 1) : 0u) | (k < NKEYS - 1 ? 1u << (k + 1) : 0u);
        }
    }
    if (step_mode()) {   /* SEQ: the cursor's step lit (where a tap lands), the bar's steps with notes dim */
        int i, n;
        uint32_t b2 = 0u;
        const sy_ev_t *ev = sy_loop_events(&n);
        for (i = 0; i < n; i++)
            if (ev[i].t / 192 == ui.loop_bar)
                dim |= 1u << WHITE_K[ev[i].t / 12 % 16];
        for (i = 0; i < SY_PATS; i++) {                  /* the patterns: playing lit, waiting blinking, with notes dim */
            if (i == proj.pat && ui.pat_next < 0)
                b2 |= 1u << PAT_K[i];
            else if (i == ui.pat_next)
                b2 |= (plat_ms() / 150u) & 1u ? 1u << PAT_K[i] : 0u;
            else if (proj.pat_n[i])
                dim |= 1u << PAT_K[i];
        }
        for (i = 0; i < 3; i++)                          /* the mutes: lit while it plays */
            if (!(ui.mute >> i & 1u))
                b2 |= 1u << MUTE_K[i];
        if (ui.cur_step / 16 == ui.loop_bar)
            b2 |= 1u << WHITE_K[ui.cur_step % 16];
        plat_leds(b, ui.keys | b2, dim & ~b2);
        return;
    }
    plat_leds(b, ui.keys | ui.punched | beside, dim & ~(ui.punched | beside));
}

/* AUTOSAVE: a few seconds after a change, when it is quiet (a flash erase silences the audio a moment) */
#define AUTOSAVE_QUIET 4000u
static void autosave(void)
{
    uint32_t now = plat_ms();
    if (!ui.dirty || ui.btn || ui.keys || now - ui.act_t < AUTOSAVE_QUIET || sy_tel.voices || sy_tel.drums_on ||
        sy_tel.busy > 0.0005f)                           /* (the gunk is not "playing") */
        return;
    if (project_save() == 0)
        ui.dirty = 0;
}

void ui_init(void)
{
    memset(&ui, 0, sizeof ui);
#if BOARD_SMK37
    smk_init();
#endif
    memset(&ck, 0, sizeof ck);
    sy_midi_out = plat_midi_out;                         /* (the band's notes and the clock, from the engine) */
    ui.touched = -1;
    ui.pk_fx = -1;
    ui.page = PG_MACRO;                                  /* (the knobs, out of the box: the macros) */
    ui.act_t = ui.focus_t = plat_ms();
    ui.panel = 0;
    ui.held_btn = -1;
    ui.last_up_btn = -1;
    ui.step_note = 60;
    ui.step_held = -1;
    ui.cur_note = 60;
    ui.pat_next = -1;
    px_init();
    blob_init();
}

static void button(int b);
static void button_up(int b);
void ui_frame(void)
{
    int c;
    input();
    clock_frame();
    if (ui.tap_n && plat_ms() - ui.tap_last > TAP_GAP_MS) {   /* one HOME tap on a tempo page, no more: HOME after all */
        const int one = ui.tap_n == 1;
        ui.tap_n = 0;
        if (one) {
            ui.tap_skip = 1;
            button(B_HOME);
            if (!(ui.btn >> B_HOME & 1u))
                button_up(B_HOME);
            ui.tap_skip = 0;
        }
    }
    {   /* a flood of MIDI filled the engine's queue and some values were lost: all of them again, once there is room */
        static uint32_t seen;
        if (sy_tel.dropped != seen && sy_queue_room() > P_NPARAMS + PU_N * PU_KN + 16) {
            int i;
            seen = sy_tel.dropped;
            for (i = 0; i < P_NPARAMS; i++)
                sy_set(i, proj.par[i]);
            project_send_knobs();
        }
    }
    if (ui.prev_on && (int32_t)(plat_ms() - ui.prev_until) >= 0) {   /* (SEQ's taste of a note: over) */
        sy_note_off(ui.preview);
        ui.prev_on = 0;
    }
    while ((c = plat_text()) != 0)                       /* typing: into the name, while SAVE AS is open */
        if (ui.naming)
            name_type(c);
    if (sy_tel.pattern < SY_PATS && sy_tel.pattern != proj.pat && sy_tel.pattern_next < 0) {   /* a new pattern came in */
        proj.pat = sy_tel.pattern;
        knob_set(P_LOOPBARS, proj.pat_bars[proj.pat] ? proj.pat_bars[proj.pat] - 1 : proj.par[P_LOOPBARS]);
        ui.loop_bar = 0;
        ui.cur_step = 0;
        mark_dirty();
    }
    if (sy_tel.pattern_next < 0)
        ui.pat_next = -1;
    if (sy_tel.loop_ver != ui.loop_ver) {                /* the loop changed: it wants saving */
        ui.loop_ver = sy_tel.loop_ver;
        if (plat_ms() > 1500u)
            mark_dirty();
    }
    autosave();
    if (ui.panel && ui.held_btn < 0 && !ui.latch && !ui.naming && (int32_t)(plat_ms() - ui.page_until) > 0)
        ui.panel = 0;                                    /* nothing held, nothing turned: the drawer hides, the page stays */
    if (plat_ms() - ui.last_draw >= 32u) {               /* ~30 pictures a second */
        ui.last_draw = plat_ms();
        blob_draw();
    }
    leds();
}

void ui_input_only(void) { input(); }
