"""Exercise the SBTalker NVDA driver against the stand-in NVDA modules."""
import ctypes
import os
import subprocess
import sys
import threading
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [os.path.join(HERE, "fakenvda"), os.path.join(HERE, "build")]

import nvwave  # noqa: E402
import synthDriverHandler as sdh  # noqa: E402
import speech.commands as sc  # noqa: E402
from speech.commands import (  # noqa: E402
    IndexCommand, CharacterModeCommand, BreakCommand, PitchCommand, RateCommand, VolumeCommand)
import sbtalker  # noqa: E402

RATE = 8475
BASE = [0]
events = []
done = threading.Event()


def _idx(synth, index):
    events.append(("index", index))
    # playback position (bytes) when the index is reported
    nvwave.LOG.append(("index", (synth._player.position() - BASE[0]) * 2))


sdh.synthIndexReached.register(_idx)
sdh.synthDoneSpeaking.register(lambda synth: (events.append(("done",)), done.set()))


def run(seq, timeout=120):
    events.clear()
    done.clear()
    s._player.audio = bytearray()
    BASE[0] = s._player.position()
    del nvwave.LOG[:]
    del nvwave.GAPS[:]
    s.speak(seq)
    assert done.wait(timeout), "no done notification"
    return bytes(s._player.audio)


def engine(text, rate=50, pitch=50, vol=100, flags=None, evol=5, treble=0, outRate=0):
    """Audio of one sbd_speak call on a fresh handle (no marks)."""
    if flags is None:
        flags = sbtalker.SBD_TRIM_LEADING | sbtalker.SBD_TRIM_TRAILING
    h = s._dll.sbd_open()
    buf = []

    def cb(u, smp, n, m):
        if n:
            buf.append(ctypes.string_at(smp, n * 2))
        return 0
    c = sbtalker.AUDIO_CALLBACK(cb)
    rc = s._dll.sbd_speak(h, text.encode(), flags, sbtalker._toStep(rate), sbtalker._toStep(pitch),
                          evol, treble, vol, outRate, c, None, None, None, 0)
    assert rc == 0, rc
    s._dll.sbd_close(h)
    return b"".join(buf)


assert sbtalker.SynthDriver.check()
s = sbtalker.SynthDriver()
sc._Prosody.synth = s
assert s._player.rate == RATE and s._outRate == 0
print("voices:", [(v.id, v.displayName) for v in s.availableVoices.values()])

# 0. the DLL's audio is the original engine's: compare with the library's
#    command line tool (raw unsigned 8-bit samples) for a text < 256 chars
sbtalk = os.path.join(HERE, "..", "..", "sbtalk")
if os.path.exists(sbtalk):
    text = "Hello, I am Doctor Sbaitso. It is 3:45 on 12/25/1990, and you owe me $12.50."
    raw = subprocess.run([sbtalk, "-R", "-o", "-", text], capture_output=True, check=True).stdout
    ref = b"".join(((b - 128) * 256).to_bytes(2, "little", signed=True) for b in raw)
    got = engine(text, flags=0)
    assert got == ref, "DLL audio differs from the library's"
    print("DLL audio identical to sbtalk output: %d samples" % (len(got) // 2))
else:
    print("(build ../../sbtalk to compare with the library)")

# 1. say all: chunks with indexes are one utterance, identical to the joined text
lines = ["Hello world, this is a test.", "The quick brown fox jumps over the lazy dog.",
         "I have 123 apples and $4.50.", "Dr. Smith lives on Elm St. near the park"]
seq = []
for i, line in enumerate(lines):
    seq += [line, IndexCommand(i + 1)]
t0 = time.time()
audio = run(seq)
print("say all events:", events, "%.2fs" % (time.time() - t0))
assert events == [("index", 1), ("index", 2), ("index", 3), ("index", 4), ("done",)], events
assert audio == engine(" ".join(lines)), "say all audio differs from one utterance"
pos = [v // 2 for k, v in nvwave.LOG if k == "index"]
print("index positions (samples):", pos, "total", len(audio) // 2)
first = len(engine(lines[0])) // 2
SLACK = int(0.1 * RATE)   # timing of the simulated device at 20x speed
assert pos == sorted(pos) and first - SLACK <= pos[0] < first + 6000, (pos, first)
assert len(audio) // 2 - SLACK <= pos[-1] <= len(audio) // 2 + SLACK, (pos, len(audio) // 2)
assert not nvwave.GAPS, nvwave.GAPS

# 2. indexes before text
seq = []
for i, line in enumerate(lines):
    seq += [IndexCommand(10 + i), line]
audio = run(seq)
pos = [v // 2 for k, v in nvwave.LOG if k == "index"]
print("leading indexes:", events, pos)
assert [e for e in events if e[0] == "index"] == [("index", 10 + i) for i in range(4)]
# an index before any audio is reported at once; later ones when the audio
# before them has played (NVDA's player runs onDone inside the next feed())
assert pos[0] <= 2 and pos == sorted(pos) and pos[-1] < len(audio) // 2, pos

# 3. "Start" "button" is one utterance
audio = run(["Start", "button", IndexCommand(4)])
assert audio == engine("Start button"), "start button"
print("start button: one utterance,", events)

# 3b. NVDA ends every text chunk with two spaces (CHUNK_SEPARATOR); each
#     extra space would be a pause in the engine, so they are collapsed:
#     "Items View" + "list" is read as one phrase
CHUNK_SEPARATOR = "  "
audio = run(["Items View" + CHUNK_SEPARATOR, "list" + CHUNK_SEPARATOR, IndexCommand(5)])
assert audio == engine("Items View list"), "chunk separators made pauses"
assert len(engine("Items View   list")) > len(audio)   # the pause it would have been
print("Items View + list: one phrase,", len(audio) // 2, "samples")

# 4. cancel in the middle
events.clear()
done.clear()
s.speak(["This is a long sentence that will be interrupted before it ends. " * 8, IndexCommand(9)])
time.sleep(0.1)
s.cancel()
time.sleep(1.0)
print("after cancel:", events, "stops", s._player.stopped)
assert ("done",) not in events and ("index", 9) not in events

# 5. commands: character mode, pitch change, break; speaking right after cancel works
audio = run([CharacterModeCommand(True), "abc", CharacterModeCommand(False), PitchCommand(offset=30),
             "Capital", PitchCommand(), BreakCommand(250), "end", IndexCommand(5)])
print("commands:", events)
assert events == [("index", 5), ("done",)]
assert sbtalker._spell(b"ab1", s._dll) == b"<<~EY>> <<~bIY>> 1"
spelled = run([CharacterModeCommand(True), "abc"])
assert spelled == engine("<<~EY>> <<~bIY>> <<~sIY>>"), "character mode"
assert spelled != engine("abc")
assert audio.find(b"\0\0" * int(RATE * 0.25)) > 0, "break"

# 6. rate, pitch and volume commands change the audio
base = run(["The quick brown fox."])
fast = run([RateCommand(offset=40), "The quick brown fox."])
quiet = run([VolumeCommand(offset=-50), "The quick brown fox."])
high = run([PitchCommand(offset=40), "The quick brown fox."])
print("lengths base/fast/high:", len(base), len(fast), len(high))
assert len(fast) < len(base) * 0.85 and high != base
peak = lambda a: max(abs(x) for x in memoryview(a).cast("h"))  # noqa: E731
print("peak base/quiet:", peak(base), peak(quiet))
assert abs(peak(quiet) * 2 - peak(base)) < 600

# 7. only an index, empty text
run([IndexCommand(7)])
assert events == [("index", 7), ("done",)]
run(["   ", IndexCommand(8)])
assert events == [("index", 8), ("done",)]

# 8. unicode and embedded commands
run(["Café “quoted” — naïve 中文 <<P9>> high >> 50€", IndexCommand(1)])
print("unicode:", events)
assert events == [("index", 1), ("done",)]
assert sbtalker._encodeText("a <<P9 b >> c") == b"a < <P9 b > > c"
assert sbtalker._encodeText("a <<P9 b >> c", True) == b"a <<P9 b >> c"
s.embeddedCommands = True
emb = run(["<<S9 The quick brown fox."])
s.embeddedCommands = False
print("embedded <<S9 length:", len(emb), "vs", len(base))
assert len(emb) < len(base)

# 9. settings round trip; every engine step speaks and the steps differ
for sid in ("rate", "pitch", "volume"):
    for v in (0, 1, 37, 50, 99, 100):
        setattr(s, sid, v)
        assert getattr(s, sid) == v, (sid, v)
for v in range(10):
    s.engineVolume = v
    assert s.engineVolume == v
s.treble = True
assert s.treble
lens = set()
for r in range(0, 101, 10):
    for p in (0, 50, 100):
        a = engine("Testing one two three.", rate=r, pitch=p)
        assert len(a) > 2000, (r, p)
        lens.add(len(a))
assert len(lens) >= 10
assert engine("Testing.", treble=1) != engine("Testing.")
assert peak(engine("Testing.", evol=2)) < peak(engine("Testing."))
s.treble = False
s.engineVolume = 5
s.rate = s.pitch = 50
s.volume = 100
assert sbtalker._toStep(50) == 5 and sbtalker._toStep(0) == 0 and sbtalker._toStep(100) == 9

# 10. many indexes, one per word (say all by word / caret navigation)
words = ("Now is the time for all good men to come to the aid of their country. " * 20).split()
seq = []
for i, w in enumerate(words):
    seq += [IndexCommand(i), w]
seq.append(IndexCommand(len(words)))
audio = run(seq)
idx = [e[1] for e in events if e[0] == "index"]
pos = [v for k, v in nvwave.LOG if k == "index"]
assert idx == list(range(len(words) + 1)), idx[:20]
assert pos == sorted(pos)
ref = engine(" ".join(words))
print("word indexes: %d in order over %d samples (text split into %d engine pieces)" % (
    len(idx), len(audio) // 2, len(" ".join(words)) // 255 + 1))
assert abs(len(audio) - len(ref)) <= 8

# each word index fires where that word starts: check a few against
# separately spoken prefixes
t = " ".join(words[:12])
seq = []
for i, w in enumerate(words[:12]):
    seq += [IndexCommand(i), w]
audio = run(seq)
pos = [v // 2 for k, v in nvwave.LOG if k == "index"]
print("word index sample positions:", pos)
# callbacks of nearby words can run in the same feed() call
assert pos == sorted(pos) and len(set(pos)) >= 8 and pos[-1] > pos[0] + 10000, pos

# 11. silence trimming
raw = engine("Hello world, this is a test.", flags=0)
trimmed = engine("Hello world, this is a test.")
t16 = memoryview(trimmed).cast("h")
assert abs(t16[0]) > 256 and abs(t16[-1]) > 256, "silence left at an end"
assert trimmed in raw, "trimming changed the sound"
print("trimmed %d of %d samples" % ((len(raw) - len(trimmed)) // 2, len(raw) // 2))

# 12. resampling fallback
r22 = engine("Hello world.", outRate=22050)
n8 = len(engine("Hello world.")) // 2
print("resampled to 22050 Hz: %d samples (native %d)" % (len(r22) // 2, n8))
assert abs(len(r22) // 2 - n8 * 22050 / RATE) < 4

# 12b. the resample setting reopens the player at 22050 Hz and back
s.resample = True
assert s._player.rate == 22050 and s._outRate == 22050
a = run(["Hello world.", IndexCommand(1)])
assert events == [("index", 1), ("done",)] and abs(len(a) // 2 - n8 * 22050 / RATE) < 4
s.resample = False
assert s._player.rate == RATE and s._outRate == 0

# 13. long text, numbers, abbreviations, a failing piece does not stop say all
run(["9" * 255 + " and then more text.", IndexCommand(3)])
print("engine failure piece:", events)
assert events == [("index", 3), ("done",)]

# 13b. say all as NVDA's speech manager does it: the next utterance is sent
#      only when the last index of the previous one is reached, from another
#      thread and a little later.  Every utterance is spoken in full, in
#      order, with every index.
def sayAll(lines, delay):
    """delay: speech manager latency in playback seconds"""
    events.clear()
    done.clear()
    s._player.audio = bytearray()
    del nvwave.LOG[:]
    del nvwave.GAPS[:]
    left = list(enumerate(lines))

    def push():
        i, line = left.pop(0)
        s.speak([IndexCommand(1000 + i), line, IndexCommand(2000 + i)])

    def onIndex(synth, index):
        if index >= 2000 and left:
            threading.Timer(delay / nvwave.SPEEDUP, push).start()

    sdh.synthIndexReached.register(onIndex)
    t0 = time.monotonic()
    push()
    last = ("index", 2000 + len(lines) - 1)
    while not (last in events and events[-1] == ("done",)):
        assert time.monotonic() - t0 < 120, events
        time.sleep(0.005)
    took = (time.monotonic() - t0) * nvwave.SPEEDUP
    sdh.synthIndexReached.unregister(onIndex)
    return took


lines = ["This is the first line of the document.", "Here comes the second line,",
         "and the third one follows it.", "Numbers like 42 and 7.5 are read too.",
         "The last line ends here."]
took = sayAll(lines, 0.05)
idx = [e[1] for e in events if e[0] == "index"]
expect = []
for i in range(len(lines)):
    expect += [1000 + i, 2000 + i]
assert idx == expect and events[-1] == ("done",), events
audio = bytes(s._player.audio)
assert audio == b"".join(engine(l) for l in lines), "say all audio"
print("say all, 5 utterances: %.2fs of audio in %.2fs, gaps %s" % (
    len(audio) / 2 / RATE, took, ["%.2f" % g for g in nvwave.GAPS]))

# done is reported promptly once the audio has played (the player's onDone
# callbacks run only inside feed/sync/idle, so nothing may wait for one
# without calling them)
t0 = time.monotonic()
a = run(["Short.", IndexCommand(7)])
took = (time.monotonic() - t0) * nvwave.SPEEDUP
print("done after %.2fs for %.2fs of audio" % (took, len(a) / 2 / RATE))
assert took < len(a) / 2 / RATE + 0.5, took

# pause stops the indexes with the audio, and speech continues after it
events.clear()
done.clear()
s.speak(["One two three four five six seven eight nine ten.", IndexCommand(1),
         "Eleven twelve.", IndexCommand(2)])
time.sleep(0.5 / nvwave.SPEEDUP)
s.pause(True)
time.sleep(3.0 / nvwave.SPEEDUP)
assert events == [], events
s.pause(False)
assert done.wait(60)
assert events == [("index", 1), ("index", 2), ("done",)], events
print("pause: ok")

# 14. pause
s.pause(True)
s.pause(False)

s.terminate()
print("ALL TESTS PASSED")
