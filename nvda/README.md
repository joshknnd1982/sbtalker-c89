# SBTalker NVDA add-on

An NVDA synthesizer driver for the sbtalker library in this repository
(SmoothTalker 3.5, the Sound Blaster's SBTALKER). It runs on 32-bit NVDA
(2023.1 to 2025.x, Python 3.7 to 3.11) and 64-bit NVDA (2026.1 and later,
Python 3.13). The package contains the engine DLL built for both
architectures, and the driver loads the one that matches NVDA.

## Building

On Windows, with both MinGW-w64 toolchains (MSYS2's `mingw-w64-i686-gcc` and
`mingw-w64-x86_64-gcc`, or WinLibs):

```
nvda\build_addon.bat
```

It compiles `dll\sbtdll.c` together with the library sources in `..\src` into
`addon\synthDrivers\sbtalker\lib\x86\sbtalker.dll` and `...\lib\x64\sbtalker.dll`,
linked statically so the DLLs need nothing but the system C runtime. It then
packages `sbtalker-<version>.nvda-addon`. The toolchains default to
`C:\msys64\mingw32\bin` and `C:\msys64\mingw64\bin`; set `MINGW32` and
`MINGW64` to use others. Packaging uses `tar.exe` (Windows 10 1803 and later).

`nvda/build_addon.sh` does the same with the Linux MinGW-w64 cross compilers
(`i686-w64-mingw32-gcc`, `x86_64-w64-mingw32-gcc`) and `zip`.

## Layout

```
build_addon.bat, build_addon.sh          build both DLLs and the package
dll/sbtdll.c                             flat C interface used from Python (ctypes)
addon/manifest.ini
addon/doc/en/readme.html                 user documentation
addon/synthDrivers/sbtalker/__init__.py  the driver
addon/synthDrivers/sbtalker/lib/x86|x64  sbtalker.dll (created by the build)
test/run.sh                              Linux test harness (see below)
test/fakenvda/                           stand-ins for the NVDA modules the driver uses
test/test_driver.py, test/stress.py
```

## How the driver works

* **Audio** goes through `nvwave.WavePlayer` (mono, 16-bit) on NVDA's
  configured output device (`config.conf["audio"]["outputDevice"]`, falling
  back to the older `["speech"]` key). It plays at the engine's own rate,
  8475 Hz: Creative's BLASTER.DRV uses DSP time constant 8Ah, as worked out
  in the main README. The DLL converts the engine's unsigned 8-bit samples to
  16-bit and applies NVDA's volume as a gain. At gain 100 and without
  trimming, the audio is exactly the original engine's output; the tests
  check this against the library's command line tool. It drops the silence
  before the first and after the last sound of an utterance; silence is held
  back until the next sound, so trimming never changes the sound itself.
  "Resample audio to 22050 Hz" (or a device that refuses 8475 Hz when the
  player is created) switches to linear-interpolated 22050 Hz output.
* **Speaking** happens on a worker thread, so `speak()` returns at once. All
  text of one `speak()` call is joined into one utterance. It is split only
  where character mode, a break, or a pitch, rate or volume command needs it,
  so the engine's sentence intonation is kept. Like DOS clients of the
  original, the DLL passes text to the engine in pieces of at most 255
  characters, cut after a sentence end or else at a space.
* **Indexing.** The text is never changed to carry markers. The library
  tracks, for every phoneme it produces, the position in the text of the
  token it came from (`sbt_speak_ex`). This bookkeeping is checked not to
  change any output. An index fires just before the sound of the first token
  at or after its position, and indexes after the last token fire at the end.
  The driver keeps one audio block back and feeds each index as the `onDone`
  callback of the audio before it, so `synthIndexReached` fires when that
  audio has been played; an index with no audio before it in the utterance
  fires at once. Every index is reported once and in order, even if a piece
  of text fails, so say all never stalls. At the end of each utterance the
  driver calls `player.idle()`, which waits for the audio to play out and
  runs the remaining callbacks (NVDA's player runs `onDone` callbacks only
  inside `feed()`, `sync()` and `idle()`), then `synthDoneSpeaking`.
* **Cancel** bumps a generation counter (later callbacks from the engine stop
  it), drops queued jobs, sets the abort flag (the engine stops at the next
  sample) and stops the player. **Pause** maps to `player.pause()`.
* **Parameters.** The engine has ten steps (0–9) of speed and pitch. NVDA's
  rate and pitch sliders map to them in steps of 10 (50 → 5, the original
  default). Volume is a gain in the DLL. "Engine volume" is the engine's own
  0–9 volume (5 = normal; 6–9 clip) and "Treble tone" is its tone switch.
  The engine's gender switch is not offered: in SmoothTalker 3.5 it only
  inserts an M/F marker and both select the same male voice, so it does not
  change the sound. The engine has no inflection control.
* **Commands:** `IndexCommand`, `CharacterModeCommand` (each letter is spoken
  with the engine's own letter name, through its raw-phoneme escape
  `<<~...>>`), `BreakCommand` (silence), and `PitchCommand`, `RateCommand`,
  `VolumeCommand`.
* **Text** is reduced to ASCII (typographic punctuation mapped, accents
  dropped, a few symbols spelled out). Runs of white space become one space:
  NVDA ends every chunk of text with two spaces (`CHUNK_SEPARATOR`), and the
  engine reads each extra space as a pause phoneme, which made "Items View"
  and "list" sound like two phrases. Unless "Allow embedded commands" is
  on, `<<` and `>>` are split so text cannot reach the engine's voice
  commands.

## Testing on Linux

`test/run.sh` builds `sbtdll.c` and the library as a shared library named
`sbtalker.dll`, then runs the real driver against stand-in NVDA modules. The
stand-in `nvwave` behaves like NVDA's WASAPI player: it plays on a device
thread (20 times real time; `SPEEDUP=4` for slow sanitizer builds), runs
`onDone` only inside `feed`/`sync`/`idle`, blocks when its buffer is full,
and records any silence between pieces of audio.
Build `../sbtalk` first (`make` in the top directory) to include the exact
audio comparison. The test checks:

* audio identical to the library's for the same text;
* say-all indexes in order, at sentence and word starts, with audio unchanged
  by indexing (321 one-word indexes over a text split into 6 engine pieces);
* NVDA's two-space chunk separators not turned into pauses;
* one utterance per `speak()` call;
* say all as NVDA's speech manager does it (next utterance sent from the last
  index, from another thread, a little later), every utterance in full and
  every index in order;
* done reported promptly after the audio, pause holding back indexes;
* cancel, character mode, breaks, and rate/pitch/volume commands;
* every engine step of rate and pitch, engine volume and treble;
* silence trimming (no silence at either end, trimmed audio an exact slice of
  the untrimmed audio);
* resampling and the resample setting;
* Unicode input, embedded commands, and a piece the original would crash on.

`test/stress.py` interleaves 400 random speak and cancel calls. Both also pass
with the DLL built under AddressSanitizer and UBSan:

```
SPEEDUP=4 SANITIZE="-fsanitize=address,undefined" LD_PRELOAD=$(gcc -print-file-name=libasan.so) \
ASAN_OPTIONS=detect_leaks=0 nvda/test/run.sh
```
