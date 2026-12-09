# MOPE-1 on the M-VAVE SMK-37

The SMK-37 (Pro, Elite, and the MKE-P37 it is sold as elsewhere) has the FM-1's chip and screen, so MOPE-1
runs on it whole: the blob, the band, the presets. It also gets the SMK-37's extra controls, and every one
of them has a job.

**Tried on an SMK-37 Elite:** every control works. The Pro and the MKE-P37 are the same hardware, but no
one has tried them yet. Make the backup below before anything else.

## The controls

| Control | What it does |
| --- | --- |
| **Keys** | All 37 play, with velocity. The middle 27 (F3 to G5) do everything the FM-1's keys do: punches, steps, typing a name. The five at each end play more notes. |
| **Top row of pads** | The drums, by hand, over the band: KICK, SNARE, CLAP, HAT, OPEN HAT, TICK. Each pad flashes when the band hits it too. |
| Pad 7, held | **BREAK**: the band's drums go quiet while you hold it. Violet, like pad 8: they're switches, not drums. |
| Pad 8, held | **NO BASS**: the bass goes quiet while you hold it. |
| **Bottom row of pads** | The punches, while held: HALF, DOUBLE, STOP, REVERSE, REPEAT, GATE, CRUSH, WOBBLE. Press hard and keep it there for **MORE** (a hard hit alone doesn't count). Hold **>** as well for **TWIST**. Hold **KNOB BANK** as you hit one of the first three to get GRAIN, SWEEP or WASH instead. |
| **Pads with SEQ open** | The 16 steps of the bar on show: a pad puts a note on its step, or takes it away. |
| **Faders** | The open page's four knobs: on the filter's page, cutoff, resonance, kind and drive; on the envelope's, attack, decay, sustain, release; and so on. On a page without four plain settings (the macros, the mixer, the loop, the punches, the settings), they're the mix: the voices, the drums, the bass, the walls (the reverb), the three levels with a mixer's taper. **FADER BANK** keeps them on the mix whatever the page (lit). A fader only takes over once you move it past where the sound already is; the page's drawer shows where that is. |
| **Wheels** | Pitch bend, and the mod wheel adds vibrato. |
| **K1** | Volume (the FM-1's MASTER). Its level shows at the top of the screen as you turn it. |
| **K2, K3, K4** | The band's tape, ALGORITHM, PRESETS, as on the FM-1. |
| **K5 to K8** | The macros, always: EYES, BITE, NERVES, ROOM. While one turns, the four dials show at the bottom of the screen, that one lit. Where the knobs move something a fader can't (the loop's cursor, SAVE AS, the settings list, the punch's knobs), they do that while the page is open. |
| **KNOB BANK** | Tap: the band's knobs (tape, tempo, swing, human), lit; tap again to go back. Hold it as **SHIFT**: SHIFT + SEQ REC undoes the last take, SHIFT + SEQ twice clears the loop, SHIFT + < > nudge the tempo. |
| **< >** | With a page open, its other pages. With none, the band's tape before or after (on the bar while playing). |

The FM-1's buttons, by the SMK-37's printed labels. The bottom row is the sound, left to right, then the loop:

| SMK-37 | MOPE-1 | | SMK-37 | MOPE-1 |
| --- | --- | --- | --- | --- |
| PATCH | HOME (the macros, the body) | | ARP | ARP |
| PARA | EDIT (the eyes: the filter) | | NOTE REPEAT | the punches' page |
| FX | the effects (SEL's pages) | | SCALE | ENV |
| SEQ | SEQ | | CHORD | LFO |
| SEQ PLAY | PLAY | | GLOBE | GLO |
| SEQ REC | REC | | BT | SAVE |
| OCTAVE − / + | OCT − / + | | | |

The FM-1's own ways still work: PATCH + SEQ REC undoes, BT + SEQ REC clears.

The pedal isn't read yet. There is no TRS MIDI in, because the SMK-37 has none.

## Before installing: a full backup

The SMK-37 keeps its key calibration in flash (0xC0000 to 0xC1FFF). One SMK-37 Pro lost it to a stock
updater while another firmware was being staged, and its keys played unevenly afterwards. MOPE-1 never
writes there: its builds refuse every address outside their own areas. Even so, keep a copy of the whole
flash before the first install.

This uses genkigenki's Method A from [fm1-to-smk37](https://github.com/genkigenki/fm1-to-smk37). It
needs `jl-uboot-tool`, which runs on Linux or Windows. Follow that repository's steps. In short:

1. Put the keyboard in the chip's own update mode: send the SysEx `F0 22 24 35 7D F7`. It shows up as
   `WL82 UBOOT1.00`.
2. Read the whole 1 MiB flash twice, and check the two files are identical.
3. Check that `trimdat` appears at 0xC1224 (the calibration).
4. Keep both files somewhere safe.

The way back is M-VAVE's own firmware for your model (for the Elite, `SMK37-Elite-V16.fwsc` from
open.m-vave.com), installed with M-VAVE's updater. The backup is the last resort.

## Installing

Use the package for your model. Each one carries its model's name, and the installer refuses the wrong
one:

| Model | Package | Identity |
| --- | --- | --- |
| SMK-37 Pro | `mope-smk37-VERSION.fwsc` | `SMK-37 Pro_6673` |
| SMK-37 Elite | `mope-smk37-elite-VERSION.fwsc` | `SMK-37 Elite_6673` |
| MKE-P37 | `mope-smk37-mke-VERSION.fwsc` | `MKE-P37_6673` |

Choose the file in the installer on the web page, or run
`python3 tools/fm1_install.py mope-smk37-elite-VERSION.fwsc`.

## Where it keeps things

MOPE-1 keeps its project, panel map and presets in the stock firmware's own data area (0x9D000 to
0xA3FFF), with a tag at 0xA3000. On the first start it finds no tag, clears only its own sectors, and
writes the tag. These areas are never touched:

- the boot head;
- the calibration and pairing data (0xC0000 to 0xC1FFF);
- the user area (0xF4000 to 0xFDFFF);
- key_mac (0xFF000 and up).

## Built on

The SMK-37's drivers (the screen's pins, the key and button matrix, the pads and their lights, the faders,
the wheels and the flash map) come from genkigenki's open port of Felucca to the SMK-37,
[fm1-to-smk37](https://github.com/genkigenki/fm1-to-smk37), GPL-3.0. See [LICENSING.md](../LICENSING.md).
The build is `python3 tools/build.py --board smk37 --model elite`, and CI builds all three. Test it on
the host with `build/host/mope_host_smk` and the scenarios in `tests/scenarios/smk/`.
