KOKESHI TRACKER 0.3.0-beta
An FM synth tracker for the original Anbernic RG35XX (GarlicOS)
by Yuta Komatsu (github.com/ykom)

INSTALL
Copy both Kokeshi.sh and the Kokeshi folder to Roms/APPS on the SD card.
Start it from APPS and press A once.
To update, overwrite the files. Your songs are kept.
A song made with the earlier "FMTracker" builds is imported at the first start.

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

TROUBLE
XRUN goes up   Raise AUDIO BUFFER on PROJECT (12 or 16) and restart
NO AUDIO       See Kokeshi/log.txt
KEY xx         Unknown button: note the number
Wrong buttons  Delete keys2.cfg and start again

LICENSE
MIT, see LICENSE. Third party material: THIRD_PARTY_LICENSES.txt
