# Submerged

Version **0.0.6** (`APP_VERSION` in `app/app.h`). Firmware for the M-VAVE FM-1: a dark, dreamlike dub machine.

Status: early draft. It runs in the fm1-base simulator; **not yet tried on a real FM-1**.

## Layers

CHORDS, BASS, KICK, HATS, HISS. All synthesised.

## Controls

| Control | Function |
| --- | --- |
| Power on | Seven-second intro; any key skips it |
| HOME, on HOME | GHOST on and off (off at power-on): the chords of the two bars before come back reversed, an octave down |
| PLAY | Start and stop |
| HOME | The five layers. K1-K4: SHAPE of CHORDS, BASS, KICK, HATS (sine, triangle, saw, square; hats: soft to metal). SELECT picks DARK, DEPTH, WEAR, BPM or DRIFT, ALGORITHM changes it |
| HOME, black keys | Eleven small sounds: drop, sonar, bubbles, swell, chime, creak, buoy, clicks, thud, whale, radio |
| PRESETS | Open a layer page and move between layers |
| Layer page | Keys play. K1-K4 shape the sound, ALGORITHM: SHAPE. ARP mutes. OCT: octave |
| REC | Counts one bar in, then records what you play into a 2-bar loop over the sequence; again stops. SEL + REC undoes the last take, once more empties the loop |
| SEQ on CHORDS, BASS | Chord steps: 8 of two bars each, shared by both. Black keys pick the step, white keys (C minor) its chord, SELECT the type (m7, m9, sus2, sus4, 5), REC clears. SEQ again: rhythm |
| SEQ, rhythm | White keys: 16 steps. SELECT: bar. OCT: length (1, 2, 4 bars). REC: clear the rhythm |
| FX | 26 effects and CLEAR. Tap latches, hold is momentary. SELECT: CHORDS, BASS, KICK, HATS, ALL. K1-K4: chorus, reverb, delay, drive |
| SAVE | Keep patterns and sounds over power-off |

## Building

GitHub Actions builds the firmware on every push. The `.fwsc` package is in the `firmware` artifact of the run.

    git clone --recursive https://github.com/alb-bis/Submerged
    cd Submerged
    python3 base/tools/build.py app --host
    app/build/host/submerged_host app/tests/demo.txt OUTPUT_FOLDER

## Credits and licence

GPL-3.0-only. Built on [fm1-base](https://github.com/charlesvestal/fm1-base). The voicing follows
[DUB-1](https://github.com/sbegueria/fm1-dub) by sbegueria; `app/fx.h` comes from MemCard, whose FX page follows Nightporter's.
