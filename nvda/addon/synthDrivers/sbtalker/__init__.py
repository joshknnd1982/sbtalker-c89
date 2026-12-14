# SBTalker synthesizer driver for NVDA.
# Speech engine: portable C re-implementation of First Byte SmoothTalker 3.5
# (Creative Labs SBTALKER.EXE, the voice of Dr. Sbaitso), loaded from
# lib/x86/sbtalker.dll (32-bit NVDA) or lib/x64/sbtalker.dll (64-bit NVDA).
# All engine data is built into the DLL.
# Compatible with NVDA 2023.1 (Python 3.7, 32-bit) through 2026.x (Python 3.13, 64-bit).

import ctypes
import os
import queue
import threading
import unicodedata
from collections import OrderedDict

import config
import nvwave
from logHandler import log
from synthDriverHandler import SynthDriver as BaseSynthDriver, VoiceInfo, synthIndexReached, synthDoneSpeaking
from speech.commands import (
	IndexCommand,
	CharacterModeCommand,
	BreakCommand,
	PitchCommand,
	RateCommand,
	VolumeCommand,
)

try:
	from autoSettingsUtils.driverSetting import BooleanDriverSetting, NumericDriverSetting
except ImportError:  # older NVDA
	from driverHandler import BooleanDriverSetting, NumericDriverSetting

try:
	import addonHandler
	addonHandler.initTranslation()
except Exception:
	pass
try:
	_
except NameError:
	def _(s):
		return s

SBD_TRIM_LEADING = 0x01
SBD_TRIM_TRAILING = 0x02
SBD_ABORTED = 1
# rate used if the audio device refuses the engine's own rate
FALLBACK_RATE = 22050

AUDIO_CALLBACK = ctypes.CFUNCTYPE(
	ctypes.c_int, ctypes.c_void_p, ctypes.POINTER(ctypes.c_short), ctypes.c_int, ctypes.c_int)

_dll = None


def _loadDll():
	global _dll
	if _dll is not None:
		return _dll
	arch = "x64" if ctypes.sizeof(ctypes.c_void_p) == 8 else "x86"
	path = os.path.join(os.path.dirname(os.path.abspath(__file__)), "lib", arch, "sbtalker.dll")
	dll = ctypes.CDLL(path)
	dll.sbd_version.restype = ctypes.c_int
	dll.sbd_version.argtypes = []
	if dll.sbd_version() < 0x0100:
		raise RuntimeError("sbtalker.dll is too old")
	dll.sbd_sample_rate.restype = ctypes.c_int
	dll.sbd_sample_rate.argtypes = []
	dll.sbd_open.restype = ctypes.c_void_p
	dll.sbd_open.argtypes = []
	dll.sbd_close.restype = None
	dll.sbd_close.argtypes = [ctypes.c_void_p]
	dll.sbd_abort.restype = None
	dll.sbd_abort.argtypes = [ctypes.c_void_p]
	dll.sbd_error_text.restype = ctypes.c_char_p
	dll.sbd_error_text.argtypes = [ctypes.c_int]
	dll.sbd_char_name.restype = ctypes.c_char_p
	dll.sbd_char_name.argtypes = [ctypes.c_int]
	dll.sbd_speak.restype = ctypes.c_int
	dll.sbd_speak.argtypes = [
		ctypes.c_void_p, ctypes.c_char_p, ctypes.c_int,
		ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_int,
		AUDIO_CALLBACK, ctypes.c_void_p,
		ctypes.POINTER(ctypes.c_int), ctypes.POINTER(ctypes.c_int), ctypes.c_int]
	_dll = dll
	return dll


def _outputDevice():
	try:
		return config.conf["audio"]["outputDevice"]
	except KeyError:
		return config.conf["speech"]["outputDevice"]


# characters the engine cannot read, mapped to ASCII
_PUNCT_MAP = {
	"‘": "'", "’": "'", "‚": "'", "‛": "'",
	"“": '"', "”": '"', "„": '"', "″": '"',
	"–": "-", "—": " - ", "―": " - ", "−": "-",
	"…": "...", " ": " ", " ": " ", " ": " ", " ": " ", " ": " ",
	"€": " euro ", "£": " pounds ", "¢": " cents ", "¥": " yen ",
	"°": " degrees ", "×": " times ", "÷": " divided by ", "±": " plus or minus ",
	"½": " one half ", "¼": " one quarter ", "¾": " three quarters ",
	"©": " copyright ", "®": " registered ",
	"ß": "ss", "æ": "ae", "Æ": "AE", "œ": "oe", "Œ": "OE",
	"ø": "o", "Ø": "O", "đ": "d", "Đ": "D", "ł": "l", "Ł": "L",
	"•": " ", "·": " ",
}


def _encodeText(text, allowEmbedded=False):
	"""Unicode -> ASCII bytes for the engine (accents dropped).  Unless
	allowEmbedded, "<<" and ">>" are split so that text cannot reach the
	engine's embedded voice commands (<<P7>>, <<~phonemes>> ...)."""
	out = []
	for ch in text:
		if ch in _PUNCT_MAP:
			out.append(_PUNCT_MAP[ch])
			continue
		o = ord(ch)
		if o < 0x20 or o == 0x7f:
			out.append(" ")
		elif o < 0x80:
			out.append(ch)
		else:
			base = "".join(c for c in unicodedata.normalize("NFKD", ch) if 0x20 <= ord(c) < 0x7f)
			out.append(base if base else " ")
	# NVDA ends every chunk of text with two spaces (CHUNK_SEPARATOR); the
	# engine reads each extra space as a pause, so "Items View  " + "list  "
	# would sound like two phrases.  Runs of white space become one space.
	s = " ".join("".join(out).split())
	if not allowEmbedded:
		while "<<" in s:
			s = s.replace("<<", "< <")
		while ">>" in s:
			s = s.replace(">>", "> >")
	return s.encode("ascii", "replace")


def _spell(data, dll):
	"""Character mode: each letter is spoken with the engine's own letter
	name, passed through its raw phoneme escape <<~...>>; other characters
	are read as text."""
	out = []
	for c in data.decode("ascii"):
		if c == " ":
			continue
		name = dll.sbd_char_name(ord(c)) if c.isalpha() else None
		if name:
			out.append("<<~" + name.decode("ascii") + ">>")
		else:
			out.append(c)
	return " ".join(out).encode("ascii")


def _clamp(v, lo, hi):
	return lo if v < lo else hi if v > hi else v


def _toStep(p):
	"""NVDA percentage -> the engine's 0..9 steps (50 -> 5, the default)."""
	return _clamp(int(p) // 10, 0, 9)


class _Segment(object):
	"""Text spoken as one utterance, with the indexes inside it."""
	def __init__(self, key):
		self.key = key
		self.rate, self.pitch, self.volume, self.spell, self.engineVolume, self.treble = key
		self.text = b""
		self.offsets = []   # byte offsets of indexes inside the text
		self.indexes = []   # NVDA index numbers, same order
		self.trailing = []  # indexes after the last text


class _Settings(object):
	"""The driver settings at the time of a speak() call."""
	def __init__(self, rate, pitch, volume, engineVolume, treble, embedded):
		self.rate = rate
		self.pitch = pitch
		self.volume = volume
		self.engineVolume = engineVolume
		self.treble = treble
		self.embedded = embedded


class _Job(object):
	"""One speak() call."""
	def __init__(self, sequence, generation, settings):
		self.sequence = sequence
		self.generation = generation
		self.settings = settings


def _buildItems(jobs, dll):
	"""Turn the speech sequence of a speak() call into a list of
	('segment', _Segment), ('index', n) and ('break', ms) items.  Text is
	joined into as few utterances as possible: a new one starts only where
	character mode, a break or the voice changes."""
	items = []
	seg = None

	def closeSegment():
		if seg is not None:
			items.append(("segment", seg))
			items.extend(("index", i) for i in seg.trailing)

	for job in jobs:
		st = job.settings
		rate, pitch, volume = st.rate, st.pitch, st.volume
		charMode = False
		for item in job.sequence:
			if isinstance(item, str):
				data = _encodeText(item, st.embedded)
				if not data.strip():
					continue
				if charMode:
					data = _spell(data, dll)
				key = (rate, pitch, volume, charMode, st.engineVolume, st.treble)
				if seg is not None and seg.key != key:
					closeSegment()
					seg = None
				if seg is None:
					seg = _Segment(key)
				# indexes so far become marks before this text
				if seg.text:
					seg.text += b" "
				for i in seg.trailing:
					seg.offsets.append(len(seg.text))
					seg.indexes.append(i)
				seg.trailing = []
				seg.text += data
			elif isinstance(item, IndexCommand):
				if seg is None:
					items.append(("index", item.index))
				else:
					seg.trailing.append(item.index)
			elif isinstance(item, CharacterModeCommand):
				charMode = item.state
			elif isinstance(item, BreakCommand):
				closeSegment()
				seg = None
				items.append(("break", item.time))
			elif isinstance(item, _Fixed):
				value = _clamp(int(item.newValue), 0, 100)
				if issubclass(item.cls, PitchCommand):
					pitch = value
				elif issubclass(item.cls, RateCommand):
					rate = value
				else:
					volume = value
	closeSegment()
	return items




class _Fixed(object):
	"""A pitch, rate or volume command with its value taken at speak() time."""
	def __init__(self, cmd):
		self.cls = type(cmd)
		self.newValue = cmd.newValue


class SynthDriver(BaseSynthDriver):
	name = "sbtalker"
	# Translators: name of the synthesizer in the synthesizer selection dialog
	description = _("SBTalker (SmoothTalker 3.5)")

	supportedSettings = (
		BaseSynthDriver.VoiceSetting(),
		BaseSynthDriver.RateSetting(minStep=10),
		BaseSynthDriver.PitchSetting(minStep=10),
		BaseSynthDriver.VolumeSetting(),
		# Translators: slider in the voice settings panel: the original engine's
		# own volume step (5 is normal, higher steps amplify and distort)
		NumericDriverSetting(
			"engineVolume", _("&Engine volume"), availableInSettingsRing=True,
			defaultVal=5, minVal=0, maxVal=9, minStep=1, normalStep=1, largeStep=2),
		# Translators: checkbox in the voice settings panel: the engine's treble tone
		BooleanDriverSetting("treble", _("&Treble tone"), availableInSettingsRing=True, defaultVal=False),
		# Translators: checkbox in the voice settings panel
		BooleanDriverSetting(
			"embeddedCommands", _("Allow e&mbedded commands"), availableInSettingsRing=True, defaultVal=False),
		# Translators: checkbox in the voice settings panel: for audio devices that
		# cannot play the engine's own sample rate of 8475 Hz
		BooleanDriverSetting("resample", _("&Resample audio to 22050 Hz"), defaultVal=False),
	)
	supportedCommands = {
		IndexCommand,
		CharacterModeCommand,
		BreakCommand,
		PitchCommand,
		RateCommand,
		VolumeCommand,
	}
	supportedNotifications = {synthIndexReached, synthDoneSpeaking}

	@classmethod
	def check(cls):
		try:
			_loadDll()
			return True
		except Exception:
			log.debugWarning("SBTalker engine DLL could not be loaded", exc_info=True)
			return False

	def __init__(self):
		super(SynthDriver, self).__init__()
		self._dll = _loadDll()
		self._handle = self._dll.sbd_open()
		if not self._handle:
			raise RuntimeError("sbd_open failed")
		self._rate = 50
		self._pitch = 50
		self._volume = 100
		self._engineVolume = 5
		self._treble = False
		self._embedded = False
		self._resample = False
		self._generation = 0                    # incremented by cancel()
		self._pending = None                    # last audio block not yet fed
		self._fedAny = False                    # any audio fed for the current job
		self._job = None
		self._marks = []
		self._marksDone = 0
		self._player, self._outRate = self._openPlayer()
		self._queue = queue.Queue()
		self._callback = AUDIO_CALLBACK(self._onAudio)   # keep a reference
		self._thread = threading.Thread(target=self._worker, name="SBTalker speech")
		self._thread.daemon = True
		self._thread.start()

	def _openPlayer(self, resample=False):
		"""The engine's own rate (8475 Hz, as Creative's BLASTER.DRV played
		it), or, if asked or if the device refuses that, a common rate the DLL
		resamples to.  Returns (player, outRate); outRate 0 = no resampling."""
		native = self._dll.sbd_sample_rate()
		rates = [(native, 0), (FALLBACK_RATE, FALLBACK_RATE)]
		if resample:
			rates = rates[1:]
		for rate, outRate in rates:
			try:
				player = nvwave.WavePlayer(
					channels=1,
					samplesPerSec=rate,
					bitsPerSample=16,
					outputDevice=_outputDevice(),
				)
				return player, outRate
			except Exception:
				log.debugWarning("SBTalker: cannot open audio at %d Hz" % rate, exc_info=True)
		raise RuntimeError("SBTalker: no usable audio output")

	def terminate(self):
		self.cancel()
		self._queue.put(None)
		self._thread.join(5)
		self._player.close()
		if not self._thread.is_alive() and self._handle:
			self._dll.sbd_close(self._handle)
			self._handle = None
		super(SynthDriver, self).terminate()

	# ------------------------------------------------------------------
	# speech

	def speak(self, speechSequence):
		# Evaluate prosody commands now: their values are relative to the
		# settings at the time of the call.
		seq = []
		for item in speechSequence:
			if isinstance(item, (PitchCommand, RateCommand, VolumeCommand)):
				item = _Fixed(item)
			seq.append(item)
		settings = _Settings(
			self._rate, self._pitch, self._volume, self._engineVolume, self._treble, self._embedded)
		self._queue.put(_Job(seq, self._generation, settings))

	def cancel(self):
		self._generation += 1
		# drop jobs that have not started
		try:
			while True:
				job = self._queue.get_nowait()
				if job is None:
					self._queue.put(None)
					break
		except queue.Empty:
			pass
		if self._handle:
			self._dll.sbd_abort(self._handle)
		self._player.stop()

	def pause(self, switch):
		self._player.pause(switch)

	# ------------------------------------------------------------------
	# worker thread

	def _cancelled(self, job):
		return job.generation != self._generation

	def _notifyIndex(self, index):
		synthIndexReached.notify(synth=self, index=index)

	def _feedPending(self, onDone=None):
		data = self._pending
		self._pending = None
		if not data:
			if onDone is None:
				return
			data = b"\0\0\0\0"            # two silent samples to carry the callback
		self._player.feed(data, onDone=onDone)
		self._fedAny = True

	def _feedIndex(self, index):
		if not self._pending and not self._fedAny:
			# no audio of this utterance before it: nothing to wait for
			self._notifyIndex(index)
			return
		self._feedPending(onDone=lambda index=index: self._notifyIndex(index))

	def _onAudio(self, user, samples, count, mark):
		try:
			return self._handleAudio(samples, count, mark)
		except Exception:
			log.error("SBTalker audio callback", exc_info=True)
			return 1

	def _handleAudio(self, samples, count, mark):
		job = self._job
		if self._cancelled(job):
			return 1
		if count > 0:
			data = ctypes.string_at(samples, count * 2)
			# keep one block back, so an index can be attached to its end
			self._feedPending()
			self._pending = data
		elif 0 <= mark < len(self._marks):
			# marks are reported in order, each once
			for index in self._marks[self._marksDone:mark + 1]:
				self._feedIndex(index)
			self._marksDone = max(self._marksDone, mark + 1)
		return 1 if self._cancelled(job) else 0

	def _speakSegment(self, job, seg):
		n = len(seg.indexes)
		offs = (ctypes.c_int * max(n, 1))(*seg.offsets)
		vals = (ctypes.c_int * max(n, 1))(*range(n))
		self._marks = seg.indexes
		self._marksDone = 0
		if self._cancelled(job):
			return
		rc = self._dll.sbd_speak(
			self._handle, seg.text, SBD_TRIM_LEADING | SBD_TRIM_TRAILING,
			_toStep(seg.rate), _toStep(seg.pitch), seg.engineVolume, 1 if seg.treble else 0,
			seg.volume, self._outRate, self._callback, None, offs, vals, n)
		if rc and rc != SBD_ABORTED:
			log.debugWarning("SBTalker: %s" % self._dll.sbd_error_text(rc).decode("latin-1"))
		# indexes the engine never reported must still be, or say all stops
		if not self._cancelled(job):
			for index in self._marks[self._marksDone:]:
				self._feedIndex(index)
			self._marksDone = len(self._marks)

	def _worker(self):
		while True:
			job = self._queue.get()
			if job is None:
				break
			if self._cancelled(job):
				continue
			try:
				self._run(job, _buildItems([job], self._dll))
				if not self._cancelled(job):
					self._feedPending()
					self._player.idle()
					if not self._cancelled(job):
						synthDoneSpeaking.notify(synth=self)
			except Exception:
				log.error("SBTalker speech thread", exc_info=True)

	def _run(self, job, items):
		self._job = job
		self._pending = None
		self._fedAny = False
		for kind, value in items:
			if self._cancelled(job):
				break
			if kind == "segment":
				self._speakSegment(job, value)
			elif kind == "index":
				self._feedIndex(value)
			elif kind == "break":
				self._feedPending()
				rate = self._outRate or self._dll.sbd_sample_rate()
				self._pending = b"\0\0" * int(rate * value / 1000)

	# ------------------------------------------------------------------
	# settings

	def _getAvailableVoices(self):
		# Translators: name of the (only) SBTalker voice
		return OrderedDict([("sbtalker", VoiceInfo("sbtalker", _("SmoothTalker male"), "en_US"))])

	def _get_voice(self):
		return "sbtalker"

	def _set_voice(self, value):
		pass

	def _get_rate(self):
		return self._rate

	def _set_rate(self, value):
		self._rate = _clamp(int(value), 0, 100)

	def _get_pitch(self):
		return self._pitch

	def _set_pitch(self, value):
		self._pitch = _clamp(int(value), 0, 100)

	def _get_volume(self):
		return self._volume

	def _set_volume(self, value):
		self._volume = _clamp(int(value), 0, 100)

	def _get_engineVolume(self):
		return self._engineVolume

	def _set_engineVolume(self, value):
		self._engineVolume = _clamp(int(value), 0, 9)

	def _get_treble(self):
		return self._treble

	def _set_treble(self, value):
		self._treble = bool(value)

	def _get_resample(self):
		return self._resample

	def _set_resample(self, value):
		value = bool(value)
		if value == self._resample:
			return
		self._resample = value
		if not hasattr(self, "_player"):
			return
		# reopen the output at the new rate; the worker reads _player and
		# _outRate per job, so stop speech first
		self.cancel()
		old = self._player
		self._player, self._outRate = self._openPlayer(value)
		try:
			old.close()
		except Exception:
			log.debugWarning("SBTalker: closing the old player", exc_info=True)

	def _get_embeddedCommands(self):
		return self._embedded

	def _set_embeddedCommands(self, value):
		self._embedded = bool(value)
