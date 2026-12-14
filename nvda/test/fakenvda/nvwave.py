"""Stand-in for NVDA's nvwave WavePlayer (the WASAPI one), played on a
"device" thread at SPEEDUP times real time.

Like the real player:
* audio plays continuously from the first feed; if the player runs dry it
  restarts on the next feed (recorded in GAPS: seconds of silence, in
  playback time, between two pieces of audio of one stream);
* feed() blocks while more than BUFFER seconds are waiting;
* onDone callbacks run only inside feed(), sync() and idle(), on the calling
  thread, once their audio has played;
* idle() waits for the audio to play out and ends the stream.
"""
import os
import threading
import time

LOG = []    # (kind, value)
GAPS = []   # silences between audio in one stream, in playback seconds
SPEEDUP = float(os.environ.get("SPEEDUP", "20"))
BUFFER = 0.4


class WavePlayer:
    def __init__(self, channels, samplesPerSec, bitsPerSample, outputDevice=None, **kw):
        assert channels == 1 and bitsPerSample == 16
        self.rate = samplesPerSec
        self.cv = threading.Condition()
        self.q = []              # [bytes, onDone] waiting or playing
        self.done = []           # callbacks whose audio has played
        self.queued = 0          # samples waiting
        self.played = 0          # samples played since the player was made
        self.cur = None          # (start time, samples) of the piece playing
        self.dryAt = None        # when the stream ran dry
        self.nextT = None        # when the next piece starts (no drift)
        self.paused = False
        self.stopped = 0
        self.audio = bytearray()  # everything fed, in order
        self.alive = True
        threading.Thread(target=self._device, daemon=True).start()

    # -- the device -------------------------------------------------------
    def _device(self):
        while True:
            with self.cv:
                while self.alive and (self.paused or not self.q or self.q[0] is None):
                    self.cv.wait()
                if not self.alive:
                    return
                item = self.q[0]
                n = len(item[0]) // 2
                now = time.monotonic()
                if self.dryAt is not None:
                    GAPS.append(max(0.0, now - self.dryAt) * SPEEDUP)
                    self.dryAt = None
                start = now if self.nextT is None else max(self.nextT, now)
                end = start + n / self.rate / SPEEDUP
                self.nextT = end
                self.cur = (start, n)
            while True:
                left = end - time.monotonic()
                if left <= 0:
                    break
                time.sleep(min(left, 0.001))
            with self.cv:
                self.cur = None
                if self.q and self.q[0] is item:   # not stopped meanwhile
                    self.q.pop(0)
                    self.queued -= n
                    self.played += n
                    if item[1]:
                        self.done.append(item[1])
                    if not self.q:
                        self.dryAt = end
                        self.nextT = None
                self.cv.notify_all()

    def _runDone(self):
        with self.cv:
            cbs, self.done = self.done, []
        for cb in cbs:
            cb()

    def position(self):
        """Samples played, to the sample."""
        with self.cv:
            p = self.played
            if self.cur:
                p += max(0, min(self.cur[1], int((time.monotonic() - self.cur[0]) * SPEEDUP * self.rate)))
            return p

    # -- the API ----------------------------------------------------------
    def feed(self, data, size=None, onDone=None):
        if not isinstance(data, (bytes, bytearray)):
            raise TypeError("bytes expected")
        self._runDone()
        with self.cv:
            while self.queued > BUFFER * self.rate:
                self.cv.wait(0.01)
            self.q.append([bytes(data), onDone])
            self.queued += len(data) // 2
            self.audio += data
            LOG.append(("audio", len(data)))
            self.cv.notify_all()
        self._runDone()

    def sync(self):
        with self.cv:
            while self.q:
                self.cv.wait(0.01)
        self._runDone()

    def idle(self):
        self.sync()
        with self.cv:
            self.dryAt = None
        LOG.append(("idle", None))

    def stop(self):
        with self.cv:
            self.q = []
            self.done = []
            self.queued = 0
            self.dryAt = None
            self.nextT = None
            self.stopped += 1
            self.cv.notify_all()
        LOG.append(("stop", None))

    def pause(self, switch):
        with self.cv:
            self.paused = switch
            self.nextT = None
            self.cv.notify_all()
        LOG.append(("pause", switch))

    def close(self):
        with self.cv:
            self.alive = False
            self.cv.notify_all()
