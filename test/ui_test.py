"""Runs the real program, presses its buttons through a fake joystick and checks the saved songs.
usage: ui_test.py [host]   (default: ARM binary in qemu-arm-static)   screenshots go to build/shots"""
import atexit, os, shutil, struct, subprocess, sys, tempfile, time
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EXE = [ROOT + '/build/host'] if 'host' in sys.argv else ['qemu-arm-static', '-cpu', 'cortex-a9', ROOT + '/build/kokeshi']
TMP = tempfile.mkdtemp(); APP = TMP + '/Kokeshi'; SHOTS = ROOT + '/build/shots'
os.makedirs(SHOTS, exist_ok=True); os.mkdir(APP); os.mkfifo(TMP + '/js0'); fd = os.open(TMP + '/js0', os.O_RDWR)
ID = dict(A=0, B=1, X=2, Y=3, L=5, R=6, SEL=7, ST=8, M=9, VU=10, VD=11, L2=(2, 1), left=(6, -1), right=(6, 1), up=(7, -1), down=(7, 1))
proc = None
def start():
    global proc; proc = subprocess.Popen(EXE, cwd=APP, env=dict(os.environ, TRK_TEST=TMP)); time.sleep(1)
def stop(): proc and proc.poll() is None and proc.kill(); shutil.rmtree(TMP, 1)
atexit.register(stop)
def ev(b, v):
    k = ID[b]; os.write(fd, struct.pack('<IhBB', 0, v, 1, k) if isinstance(k, int) else struct.pack('<IhBB', 0, v * k[1] * 32767, 2, k[0])); time.sleep(.03)
def hold(*k): [ev(b, 1) for b in k]
def drop(*k): [ev(b, 0) for b in k]
def tap(*chords):
    for c in chords: k = c.split('+'); hold(*k); drop(*k[::-1])
def frame(): return open(TMP + '/fb.raw', 'rb').read()
def shot(n):
    time.sleep(.3)
    try: from PIL import Image
    except ImportError: return
    Image.frombytes('RGB', (640, 480), frame(), 'raw', 'BGRX').save(f'{SHOTS}/{n}.png')
def songs(): return sorted(f for f in os.listdir(APP + '/songs') if f.endswith('.kok'))
def read(n): return open(f'{APP}/songs/{n}.kok', 'rb').read()
NAME = 'DEMO'
def save(): tap('M', 'A'); time.sleep(.15); return read(NAME)
SONG = 72; CHAIN = SONG + 512; PH = CHAIN + 4096; INST = PH + 255 * 112
step = lambda b, p, r: b[PH + (p * 16 + r) * 7:PH + (p * 16 + r) * 7 + 7]
def ok(c, t): print('ok  ' if c else 'FAIL', t); c or sys.exit(1)
def undo_ok(b0, t): tap('R+Y'); ok(save() == b0, t + ' + undo')
def moving(): s = set(); [(s.add(hash(frame())), time.sleep(.05)) for _ in range(30)]; return len(s) > 12
def pause(): time.sleep(1.6)   # end of the "press again" window

start(); shot('first_run'); tap('A'); time.sleep(.5); shot('song')
tap('ST'); time.sleep(.3); ok(moving(), 'song screen moves while playing'); tap('ST')
tap('down', 'down', 'ST', 'X', 'X'); time.sleep(.5); ok(moving(), 'phrase screen moves while playing'); shot('phrase'); tap('ST')
b0 = save(); ok(songs() == ['DEMO.kok'], 'saved as DEMO')
tap('R+B', 'down', 'down', 'R+A'); ok(step(save(), 0, 2) == step(b0, 0, 0), 'step copy'); undo_ok(b0, 'step copy'); pause()
tap('R+B', 'R+B', 'B+down', 'R+A'); ok(save()[PH + 112:PH + 224] == b0[PH:PH + 112], 'phrase copy'); undo_ok(b0, 'phrase copy')
tap('R+X', 'R+X'); ok(all(step(save(), 1, i) == b'\xff\xff\xff\0\0\0\0' for i in range(16)), 'phrase clear'); tap('R+Y'); undo_ok(b0, 'phrase clear')
tap('R+left', 'down', 'down', 'down', 'down', 'R+A'); ok(save()[CHAIN + 10] == 0, 'phrase pasted on chain'); undo_ok(b0, 'phrase on chain'); pause()
tap('up', 'up', 'up', 'R+B', 'R+B', 'R+left', 'down', 'down', 'down', 'R+A'); ok(save()[SONG + 40] == 0, 'chain pasted on song'); undo_ok(b0, 'chain on song')
tap('up', 'up', 'up', 'up', 'up'); hold('R', 'B'); tap('right', 'right', 'down'); drop('B', 'R'); tap('down', 'down', 'down', 'down', 'down', 'R+A')
b = save(); ok(b[SONG + 40:SONG + 56] == bytes([0, 1, 2] + [255] * 5) * 2, 'song rectangle copy'); undo_ok(b0, 'rectangle')
tap('up', 'up', 'up', 'right', 'right', 'right', 'right', 'X', 'X'); shot('phrase_bass'); pause()
hold('R', 'B'); tap('down', 'down'); shot('select'); drop('B', 'R'); tap('down', 'down', 'down', 'down', 'R+A'); b = save()
ok(all(step(b, 16, 4 + i) == step(b0, 16, i) for i in range(3)), 'held copy of 3 steps'); undo_ok(b0, 'held copy'); tap('up', 'up', 'up', 'up')
hold('R', 'X'); tap('down', 'down', 'down'); drop('X', 'R'); b = save(); ok(all(step(b, 16, i)[0] == 255 for i in range(4)) and step(b, 16, 5) == step(b0, 16, 5), 'held clear of 4 steps'); undo_ok(b0, 'held clear')
tap('R+right'); [(shot('inst_' + n), tap('right')) for n in ('fm', 'mod', 'amp', 'filter', 'lfo', 'out')]; tap(*['left'] * 6); pause()
tap('R+B', 'R+B', 'B+right', 'R+A'); ok(save()[INST + 128:INST + 192] == b0[INST + 64:INST + 128], 'instrument copy'); undo_ok(b0, 'instrument copy')
INAME = INST + 32 * 64
tap('B+left', 'B+left', 'B+left', 'SEL', 'down', 'right', 'X'); shot('inst_rename'); tap('A'); ok(save()[INAME:INAME + 8] == b'Q D\0\0\0\0\0', 'instrument rename'); undo_ok(b0, 'instrument rename')
tap('SEL', 'up', 'B'); ok(save() == b0, 'instrument rename cancelled')
# performance screen
tap('R+left', 'R+left', 'R+left', 'L2', 'ST'); time.sleep(.5); seen = []
for v in ('rokuro', 'emaki', 'yama', 'yoru'): time.sleep(1.2); ok(moving(), v + ' moves'); shot('perform_' + v); seen.append(frame()); tap('right'); time.sleep(.1)
ok(len(set(seen)) == 4, 'four different views'); tap('down', 'Y', 'Y', 'X', 'X', 'ST'); time.sleep(9); a = frame(); time.sleep(.4); ok(a == frame(), 'the picture stays when the music stops'); tap('ST'); time.sleep(.8); tap('ST'); time.sleep(.5); ok(moving(), 'the picture runs on after the stop'); tap('L2'); ok(save() == b0, 'the performance screen does not touch the song')
# chords
tap('X', 'X', 'right', 'right', 'right', 'A'); tap(*['A+left'] * 30); tap('A+right'); c0 = save(); tap(*['A+up'] * 20); b = save(); ok([y for x, y in zip(b0, b) if x != y] == [47], 'chord is an FX'); tap('right', 'A+up', 'A+left'); shot('chord'); ok([y for x, y in zip(b0, save()) if x != y] == [47, 23], 'chord types stay in range'); tap(*['R+Y'] * 60); ok(save() == b0, 'undone'); tap('R+left', 'R+left', 'R+right', 'R+right', 'R+right')
# wav export
import array, math, wave
def wav(n):
    w = wave.open(f'{APP}/wav/{n}.wav'); assert (w.getnchannels(), w.getsampwidth(), w.getframerate()) == (2, 3, 48000)
    d = w.readframes(w.getnframes()); return [int.from_bytes(d[i:i + 3], 'little', signed=True) / 8388607 for i in range(0, len(d), 3)]
def wait_export(key):
    tap('M', 'SEL', key); t = time.time(); time.sleep(.5); shot('exporting')
    while time.time() - t < 200:
        a = frame(); time.sleep(.5)
        if a == frame(): break
    shot('exported'); tap('B')
tap('R+left', 'R+left', 'R+left', 'A+right'); tap('R+left'); tap('A+up', 'A+up', 'A+up', 'A+up', 'A+up', 'A+up', 'A+up', 'A+up', 'A+up', 'A+up', 'A+up', 'A+up', 'A+up', 'A+up', 'A+up', 'A+up'); tap('R+right')  # fast tempo keeps the test short
tap('M', 'SEL'); shot('export'); tap('B')
wait_export('A'); wait_export('Y'); files = sorted(os.listdir(APP + '/wav')); ok(files == ['DEMO_01.wav'] + [f'DEMO_02_T{i}.wav' for i in range(1, 9)], 'export writes ' + ' '.join(files))
mix = wav('DEMO_01'); stems = [wav(f'DEMO_02_T{i}') for i in range(1, 9)]; n = min(map(len, [mix] + stems)); err = max(abs(math.tanh(sum(s[i] for s in stems)) - mix[i]) for i in range(0, n, 7))
ok(max(map(abs, mix)) > .3 and err < .002, f'the tracks add up to the mix (largest error {err:.5f}, {len(mix) / 96000:.1f} s)')
ok(max(map(abs, mix[-2000:])) < 2e-4, 'ends in silence')
song = save(); tap('M', 'SEL', 'Y'); time.sleep(.4); tap('B'); time.sleep(.6); shot('cancelled'); tap('B'); ok(sorted(os.listdir(APP + '/wav')) == files, 'cancel leaves no files')
tap('right'); tap('left'); ok(save() == song, 'no key is stuck after the export')
tap('ST'); time.sleep(.4); ok(moving(), 'plays again after the export'); tap('ST', *['R+Y'] * 17); ok(save() == b0, 'back to the start with undo')
tap('R+right', 'R+right', 'R+right')
# song files
tap('M'); shot('menu'); tap('Y'); shot('songs'); tap('Y'); time.sleep(.3); ok(songs() == ['DEMO.kok', 'SONG01.kok'] and read('SONG01') == b0, 'duplicate')
tap('SEL', 'up', 'right', 'up'); shot('rename'); tap('A'); time.sleep(.3); ok(songs() == ['DEMO.kok', 'RNNG01.kok'], 'rename ' + str(songs()))
tap('A'); time.sleep(.5); NAME = 'RNNG01'; tap('A+right'); b = save(); ok(b[SONG] == 1 and read('DEMO') == b0, 'load, edit, save: other song untouched')
tap('A+right', 'M', 'Y', 'X'); shot('unsaved'); tap('B', 'X', 'X'); time.sleep(.5); ok(read('RNNG01') == b, 'new song, changes discarded')
NAME = 'SONG01'; n = save(); ok(n[SONG:SONG + 512] == b'\xff' * 512 and n[INST:INST + 64] == b0[INST:INST + 64], 'new song is empty and has the instruments')
tap('A+right', 'A', 'M', 'Y', 'up', 'up', 'A', 'A'); time.sleep(.6); ok(read('SONG01')[SONG] != 255, 'switching can save first')
tap('M', 'Y', 'R+X', 'down', 'R+X', 'R+X'); time.sleep(.3); ok(len(songs()) == 2 and 'DEMO.kok' in songs(), 'delete needs two presses, open song is protected ' + str(songs())); tap('B')
NAME = 'DEMO'; tap('M', 'ST'); ok(proc.wait(10) == 0 and read('DEMO') == b0, 'save + exit')
start(); tap('R+left'); shot('project'); tap('A+up'); proc.terminate(); ok(proc.wait(10) == 0 and read('DEMO')[8] == 96, 'reopens the last song, keeps the work when killed')
# a song made before the rename
shutil.rmtree(APP + '/songs'); os.remove(APP + '/last.cfg'); os.mkdir(TMP + '/FMTracker'); open(TMP + '/FMTracker/song.fmt', 'wb').write(b'FMTRK01\0' + b0[8:])
start(); tap('M', 'X'); proc.wait(10); ok(songs() == ['SONG01.kok'] and read('SONG01') == b0, 'imports the FMTracker song')
open(APP + '/songs/SONG01.kok', 'wb').write(b'broken'); start(); tap('M', 'X'); ok(proc.wait(10) == 0, 'survives a broken file')
os.remove(APP + '/songs/SONG01.kok'); os.remove(APP + '/last.cfg') if os.path.exists(APP + '/last.cfg') else None; shutil.rmtree(TMP + '/FMTracker')
start(); tap('R+left', 'up', 'up', 'A+right', 'A+right', 'M', 'X'); proc.wait(10); ok(open(APP + '/audio.cfg').read().split()[0] == '10', 'the audio buffer is remembered without saving the song')
for z, bp in (('1280x720x32', 4), ('1280x720x16', 2), ('1920x1080x32', 4), ('640x480x16', 2)):
    os.environ['TRK_SCREEN'] = z; start(); w, h = map(int, z.split('x')[:2]); d = open(TMP + '/screen.raw', 'rb').read(); f = frame(); vw = h * 4 // 3; ox = (w - vw) // 2; good = True
    for y in range(3, h, 41):
        for x in range(3, vw, 53):
            s = (y * 480 // h * 640 + (x * ((640 << 16) // vw) >> 16)) * 4; q = (y * w + x + ox) * bp; b8, g8, r8 = f[s:s + 3]
            good &= d[q:q + 3] == f[s:s + 3] if bp == 4 else int.from_bytes(d[q:q + 2], 'little') == (r8 >> 3 << 11 | g8 >> 2 << 5 | b8 >> 3)
    ok(good and (ox == 0 or d[:bp] == bytes(bp)), 'fills a ' + z + ' screen'); tap('M', 'X'); proc.wait(10)
print('ALL PASSED')
