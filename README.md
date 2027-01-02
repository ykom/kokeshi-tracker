# Kokeshi Tracker

An FM synth tracker for the original Anbernic RG35XX. Write songs with a D-pad and a few buttons.

[![Watch the video](docs/video.jpg)](https://www.youtube.com/watch?v=opCGMkHvGeE)

**[Watch the video on YouTube](https://www.youtube.com/watch?v=opCGMkHvGeE)** (1 minute, with sound)

> **Beta.** It works and is used on a real device, but expect rough edges. Back up your songs (`Kokeshi/songs/*.kok`) before updating.
> Bug reports are welcome: please attach `Kokeshi/log.txt`.

![Title](docs/title.png)

| Song | Phrase |
|---|---|
| ![Song](docs/song.png) | ![Phrase](docs/phrase.png) |

| Instrument: FM | Instrument: filter |
|---|---|
| ![FM](docs/inst_fm.png) | ![Filter](docs/inst_filter.png) |

| Performance: rokuro | Performance: yama |
|---|---|
| ![Rokuro](docs/perform_rokuro.png) | ![Yama](docs/perform_yama.png) |

## Features

- 8 tracks, each with a 4 operator FM voice: 8 algorithms, overdrive, 24 dB resonant filter, 4 envelopes, 2 LFOs
- Chorus, ping-pong delay and reverb
- Song > chain > phrase structure
- Every instrument parameter can be changed on every step
- The same copy / paste / clear / undo keys on every screen
- Live graphs for the algorithm, envelopes, filter and waveform, with a short explanation of every parameter
- Any number of songs, 13 factory instruments
- WAV export: stereo mix or one file per track
- Chords from a single note: 24 types, per instrument or per step
- Performance screen with four animated views

No samples: everything, drums included, is synthesized.

## Supported devices

| Device | State |
|---|---|
| RG35XX (original, 2022/2023) with GarlicOS 1 | Works |
| RG35XX Plus / H / SP / 2024 and others | Not supported: different CPU and firmware |

The program is one static binary that talks to the kernel directly (`/dev/fb0`, `/dev/input/js0`, ALSA).
It uses no SDL and none of the firmware's libraries, so other firmware for the original RG35XX may work too, but this is untested.
While it runs, the CPU is kept at full speed, because the stock governor causes audio dropouts. The old setting is restored on exit.

## Install

1. Download `KokeshiTracker_RG35XX.zip` from the releases page and unpack it.
2. Copy `Kokeshi.sh` and the `Kokeshi` folder to `Roms/APPS` on the SD card.
3. Start it from APPS and press A.

## Keys

```text
SAME ON EVERY SCREEN  (L1 works like R1)
R1 + B       Copy what is under the cursor
R1 + X       Clear it
             Press again for the larger unit:
             SONG cell > row, CHAIN row > chain, PHRASE step > phrase,
             INST page > instrument
             Or keep holding and press the PAD to grow the area. It is copied
             or cleared when you let go.
             PHRASE, CHAIN: up / down = more steps, left / right = columns only
             SONG: any rectangle
             INST: up / down = parameters, left / right = pages
             PROJECT: up / down = settings
R1 + A       Paste
R1 + Y       Undo, 32 levels

Paste also works across screens:
             phrase on CHAIN, chain on SONG, instrument on PHRASE

MOVING AND EDITING
PAD          Move the cursor (INST: left / right = page)
R1 + L/R     Change screen: PROJECT - SONG - CHAIN - PHRASE - INST
R1 + U/D     Volume (also the VOL keys)
A            Insert; on SONG / CHAIN press twice for an unused number
A + PAD      Change the value: left / right small, up / down large
A + B        Delete one value
X            Open the cell (SONG, CHAIN) / note OFF (PHRASE)
B + X        Duplicate the phrase or chain to a new number
B + L/R      Previous / next track (INST: instrument)
B + U/D      Previous / next phrase or chain
START        Play / stop    R1 + START  Play the song
Y            Mute the track
SELECT       INST: rename the instrument (up to 7 letters)
L2           Performance screen
R2           Help
MENU         Save, songs, WAV export, exit

SONGS  (MENU, then Y)
A load / X new / Y duplicate / SELECT rename / R1 + X twice delete
Songs are the .kok files in Kokeshi/songs: back them up by copying them.

PERFORMANCE SCREEN  (L2)
Four ways to watch the music. All of it is drawn from the notes that really sound.
ROKURO  one turn is one phrase, one ring per track
EMAKI   a picture scroll, pitch upwards
YAMA    every beat is a mountain range, its peaks are the notes. The sun swells
        with the low notes and crosses the sky once per round of the song
YORU    the rings at night, filling the screen
Left / right view, up / down track, START play / stop, Y mute, X texts on / off,
L2 or B back. The view can also be chosen on PROJECT.
After a stop the picture runs on until the last notes have faded away.
HDMI: the picture is enlarged to fit, but this is not tested on a real TV yet.

CHORDS
CHORD on the AMP page of INST turns one note into a chord, FX CHD does it for a
single step. Up to 8 extra notes can sound at once, shared by all tracks;
fewer when the CPU gets close to its limit. WAV export always uses all.

WAV EXPORT  (MENU, then SELECT)
A stereo mix, as you hear it (muted tracks stay silent)
Y one file per track, with its effects, for mixing on a computer
Exports the block of song rows around the cursor, once, plus the reverb tail.
48 kHz, 24 bit files in Kokeshi/wav. About 17 MB per minute and file.

SONG ORDER
All tracks change row together. A row lasts as long as its longest chain,
shorter chains repeat, empty cells rest.

FX
Every instrument parameter can be set per step. Also:
ARP xy arpeggio / RET xx retrigger / KIL xx cut / DEL xx delay (6 ticks = 1 step)
```

## Build

```sh
pip install ziglang     # the only build dependency, used as cross compiler
make dist               # build/KokeshiTracker_RG35XX.zip
make test               # needs qemu-arm-static; Pillow is optional, for screenshots
```

`make test` starts the real ARM program in an emulator, presses its buttons through a fake joystick and checks the saved songs.

| File | Content |
|---|---|
| `src/fm.c` | FM engine and effects. Plain C99, no dependencies, easy to reuse |
| `src/tracker.c` | Sequencer, editor, screens |
| `src/plat_linux.c` | Framebuffer, joystick and audio. Start here to port it |
| `src/presets.h` | Factory instruments |

## Author

Created by **Yuta Komatsu** ([ykom](https://github.com/ykom)), embedded systems engineer: concept, direction of the design,
and testing on the device. The code was written by Claude (Anthropic) under his direction.

## Credits

Kokeshi Tracker is made with great respect for the instruments and programs that inspired it:

- **Elektron**, for the way their machines are operated: copy, paste and clear that work the same everywhere, and
  parameters that can change on every step.
- **Elektron Digitone**, for the structure of the FM voice: four operators, with the third and fourth controlled as one
  group, eight algorithms, two outputs that can be blended, and then a filter, overdrive and effects.
  The sound engine itself was written from scratch and does not try to be an exact copy.
- **[Little Sound Dj](https://www.littlesounddj.com/)**, the **Dirtywave M8** and
  **[LittleGPTracker](https://github.com/djdiskmachine/LittleGPTracker)**: for the song / chain / phrase workflow.

If you like working this way, have a look at the originals.

[ChipNomad](https://github.com/Megus/chipnomad-tracker) and [MinUI](https://github.com/shauninman/MinUI) were a great help in
finding out how the RG35XX hardware behaves. No code was copied from any of these projects.

This is an independent hobby project. It is not affiliated with or endorsed by Elektron, Dirtywave, Anbernic or anyone else
mentioned here. All names and trademarks belong to their owners.

## License

[MIT](LICENSE). The font and the C library have their own licenses, see [THIRD_PARTY_LICENSES.txt](THIRD_PARTY_LICENSES.txt).
