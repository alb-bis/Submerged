# Submerged

<p align="center"><img src="docs/img/cover.png" width="320" alt="Submerged, a dark dub machine"></p>

Version **1.0.7** (`APP_VERSION` in `app/app.h`). Firmware for the M-VAVE FM-1: a dark, dreamlike dub machine.

Status: 1.0. It runs in the fm1-base simulator and has been tried on a real FM-1, where GLO shows the CPU load and dropouts.

Cheat sheet: [web page](https://alb-bis.github.io/Submerged/cheatsheet.html) or [PDF](docs/cheatsheet.pdf). Video: [a 46-second reel](docs/submerged-reel.mp4).

## Layers

CHORDS, BASS, KICK, HATS, HISS, and PAD. All synthesised. PAD has no row in HOME: it is a bed under everything, the notes of the playing chord folded into one octave, pure sines, dark and slow, that dips and retunes when the chord changes. It is on the SEL pages (SELECT after HISS): K1 TONE, K2 SWAY, K3 ECHO (how much goes into the echo's input), K4 LEVEL (0 is off). It is kept with SAVE; a song saved before PAD still loads, with PAD at its defaults.

## Controls

| Control | Function |
| --- | --- |
| Power on | Five-second intro; any key skips it. The loop is already playing when it ends |
| HOME, on HOME | GHOST on and off (off at power-on): the chords of the two bars before come back reversed, an octave down. Play chords and rest two beats: at the next bar it answers with your rhythm and related notes, with chords of the key that is sounding, closing on the root or fifth (after Wirfahrn). Just switched on, it listens for two bars |
| PLAY | Start and stop; HISS fades out and in with it |
| Chord keys | A chord you play (HOME, CHORDS page) moves the sequenced chords and bass to it, until another; C brings them back |
| PRESETS on HOME | 20 scenes from 112 to 131 BPM: chords, bass, kick and hats, coming in at the next bar line; the tempo then glides to the scene's, 1 BPM a bar. One BPM apart, no wrap at the ends: slow and sparse, then off-beat, clean drums over a drowned mix, stray hits. SEQ edits the one you are in, SAVE keeps the changed ones (8 at most) |
| SEL | Tap, from any page (on the REC page it is the undo): the layer pages (PRESETS then walks the layers) |
| HOME | The five layers. K1-K4: SHAPE of CHORDS, BASS, KICK, HATS; 0 mutes the layer, 1-8 swell it in as a plain sine, and from 9 the wave itself changes (sine, triangle, saw, square; on the hats, DIRT: clean to drowned and driven, except in the clean-drum scenes). The hat is a sample: freesound 509972 by blakengouda, CC0. SELECT picks DARK, NIGHT (the room next door: the whole mix through a wall, starts at 50, from nothing at 0 to dull and thin at 100), WEAR, BPM, DRIFT or HISS (its level; 0 at power-on and at each new scene), ALGORITHM changes it: the box fills with the value. Nothing picked: ALGORITHM picks the chord the keys play (m7, M7, m9, M9, 7, 9, sus2, sus4, add9, m11, 6, m, maj) |
| HOME, black keys | Eleven small sounds: drop, sonar, bubbles, swell, chime, creak, buoy, clicks, thud, whale, radio |
| PRESETS elsewhere | Move between layer pages |

| Layer page | Keys play. K1-K4 shape the sound, ALGORITHM: SHAPE (CHORDS page: the chord type). ARP mutes. OCT: octave |
| REC | First press opens the REC page (one bar at a time: the sequences, and your take in red); second starts (one bar counted in; the header counts the beats left, "REC IN 5", and the key blinks faster on the last one; pressed within the first two sixteenths of a bar it starts at once, "REC NOW", and keeps what you just played); third stops. SELECT turns the bars over. SEL alone, on that page: undo the last take, once more clear the loop. SEL + REC: 2, 4, 8 or 16 bars |
| LFO | TIDE. K1: depth by hand, K2: bars to sink or rise, K3: MURK, K4: TAIL. LFO again: sink, or rise |
| SEQ | When the chords' loop is done (four bars at least), chords and bass move to a neighbouring chord of the key, often back home; a chord you play, or a new scene, starts from home. The page follows the bar being played (SELECT looks at another for 4 s). One page, 16 steps a bar, each with its note. White keys set and take steps. A step held: ALGORITHM its note, SELECT its type (chords). SELECT: bar. OCT: length (1, 2, 4 bars). REC: clear |
| ARP | The ECHO page: a dub echo after the one on Radiance II by Basic Channel (measured, not copied): repeats of about three sixteenths, each darker, in a band with a bump in the middle, crossing from side to side. SELECT: what feeds it (CHORDS, BASS, KICK, HATS, ALL; CHORDS at power-on). PRESETS or ALGORITHM turn the page. Page 1: K1 TIME (1, 2, 3 or 4 sixteenths), K2 FEED, K3 TONE, K4 SEND. Page 2: K1 CROSS (how much the repeats cross), K2 WOBBLE, K3 VOICE (the middle band), K4 REVERB (what the echo gives the reverb). PAD can also feed it. Values are not kept: they start again at power-on |
| EDIT | Four touches, after Quadrant Dub I by Basic Channel (measured, not copied), for the chords or the bass (SELECT). K1 CHIFF: a short rimshot sample on each hit (freesound 875600 by uberproduktion, CC0); it starts at 0 (off). K2 HAZE: how washed it is, dark and slow, and how much goes into the echo. K3 BLOOM: each hit starts in the middle and its tail opens wide (chords 80 at power-on, bass 0). K4 TUNE: sharp or flat in cents (50 is level; chords start at 70, +20 cents, and PAD follows them; the bass at 50). The page draws one small picture a knob, started by each hit. Values are not kept: they start again at power-on |
| FX | 26 effects and CLEAR. Tap latches, hold is momentary. SELECT: CHORDS, BASS, KICK, HATS, ALL. K1-K4, per target: RUNAWAY (an echo that feeds itself, under a ceiling), RISE (a resonant filter opening over two bars), ORBIT (side-to-side echo through a wandering band), SWELL (the half bar before, backwards) |
| OCT | The chords an octave down or up: what you play and the sequence (in SEQ: the length) |
| SEL + OCT | The white keys a semitone up (+, sharp) or down (-, flat); again: natural. As on MemCard |
| GLO | A four-page guide, then CPU now, CPU peak, dropouts and version. GLO turns the page, HOME leaves |
| ENV | Filters for CHORDS, BASS, KICK, HATS or ALL (SELECT): K1 ATTACK, K2 RESO, K3 HI CUT (24 dB low-pass), K4 LO CUT (high-pass). The kick starts at 180 / 55 Hz; not saved |
| SAVE | Keep patterns and sounds over power-off |

The pages of four knobs (the instruments, ENV, TIDE, ECHO and EDIT) draw one small animated picture a knob: its attack, its filter edge, its water level, its repeats.

## Screens

<table>
<tr>
<td width="33%" valign="top"><img src="docs/img/intro.png" width="100%" alt="Intro"><br><b>Intro</b><br>Five seconds: the name over a turning wheel. Any key skips it.</td>
<td width="33%" valign="top"><img src="docs/img/home.png" width="100%" alt="HOME"><br><b>HOME</b><br>The five layers. K1-K4 shape them; SELECT picks DARK, NIGHT, WEAR, BPM, DRIFT or HISS.</td>
<td width="33%" valign="top"><img src="docs/img/layer.png" width="100%" alt="Layer page"><br><b>Layer page</b><br>SEL from any page. Four small pictures show what each knob does.</td>
</tr>
<tr>
<td width="33%" valign="top"><img src="docs/img/seq.png" width="100%" alt="SEQ"><br><b>SEQ</b><br>16 steps a bar, each with its note, for the layer you are on.</td>
<td width="33%" valign="top"><img src="docs/img/env.png" width="100%" alt="ENV"><br><b>ENV</b><br>Attack, reso, hi cut and lo cut for each voice.</td>
<td width="33%" valign="top"><img src="docs/img/echo1.png" width="100%" alt="ECHO (1/2)"><br><b>ECHO (1/2)</b><br>ARP. Time, feed, tone and send of the dub echo.</td>
</tr>
<tr>
<td width="33%" valign="top"><img src="docs/img/echo2.png" width="100%" alt="ECHO (2/2)"><br><b>ECHO (2/2)</b><br>Cross, wobble, voice and the reverb it feeds.</td>
<td width="33%" valign="top"><img src="docs/img/tide.png" width="100%" alt="TIDE"><br><b>TIDE</b><br>LFO. The mix sinks and rises; MURK and TAIL.</td>
<td width="33%" valign="top"><img src="docs/img/edit.png" width="100%" alt="EDIT"><br><b>EDIT</b><br>Chiff, haze, bloom and tune, for the chords or the bass.</td>
</tr>
<tr>
<td width="33%" valign="top"><img src="docs/img/fx.png" width="100%" alt="FX"><br><b>FX</b><br>26 punch-in effects. Tap latches, hold is momentary.</td>
<td width="33%" valign="top"><img src="docs/img/rec.png" width="100%" alt="REC"><br><b>REC</b><br>The header counts the beats left. Press in the first two sixteenths and it starts at once.</td>
<td width="33%" valign="top"><img src="docs/img/glo.png" width="100%" alt="GLO"><br><b>GLO</b><br>A short guide on the device, then CPU and version.</td>
</tr>
</table>

## Building

GitHub Actions builds the firmware on every push. The `.fwsc` package is in the `firmware` artifact of the run.

    git clone --recursive https://github.com/alb-bis/Submerged
    cd Submerged
    python3 base/tools/build.py app --host
    app/build/host/submerged_host app/tests/demo.txt OUTPUT_FOLDER

## Credits and licence

GPL-3.0-only. Built on [fm1-base](https://github.com/charlesvestal/fm1-base). The voicing follows
[DUB-1](https://github.com/sbegueria/fm1-dub) by sbegueria; `app/fx.h` comes from MemCard, whose FX page follows Nightporter's.

Type: Jost, by indestructible type*, SIL OFL 1.1 (app/jost-OFL.txt).
