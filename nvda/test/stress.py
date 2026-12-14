"""Random speak/cancel interleaving against the SBTalker driver."""
import os
import random
import sys
import threading
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [os.path.join(HERE, "fakenvda"), os.path.join(HERE, "build")]

import synthDriverHandler as sdh  # noqa: E402
import speech.commands as sc  # noqa: E402
from speech.commands import IndexCommand, CharacterModeCommand, BreakCommand, PitchCommand  # noqa: E402
import sbtalker  # noqa: E402


random.seed(3)
s = sbtalker.SynthDriver()
sc._Prosody.synth = s
got = []
doneEv = threading.Event()
sdh.synthIndexReached.register(lambda synth, index: got.append(index))
sdh.synthDoneSpeaking.register(lambda synth: doneEv.set())
words = "alpha beta 123 gamma, delta. Epsilon? $4.50 1/2 3rd NASA <<P2>> W".split()
nxt = 0
for it in range(400):
    seq = []
    for k in range(random.randint(0, 12)):
        r = random.random()
        if r < 0.5:
            seq.append(" ".join(random.choice(words) for _ in range(random.randint(1, 30))))
        elif r < 0.8:
            seq.append(IndexCommand(nxt))
            nxt += 1
        elif r < 0.85:
            seq.append(CharacterModeCommand(random.random() < 0.5))
        elif r < 0.9:
            seq.append(BreakCommand(random.randint(0, 300)))
        else:
            seq.append(PitchCommand(offset=random.randint(-50, 50)))
    if random.random() < 0.5:
        s.cancel()
    s.speak(seq)
    if random.random() < 0.05:
        time.sleep(0.05)
# last one must finish with every index
got.clear()
doneEv.clear()
s.cancel()
s.speak(["final", IndexCommand(100000), "words", IndexCommand(100001)])
assert doneEv.wait(60)
time.sleep(0.2)
assert got[-2:] == [100000, 100001], got[-5:]
s.terminate()
print("STRESS PASSED")
