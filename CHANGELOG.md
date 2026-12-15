# Changelog

What changed in each version of SBTalker. The newest version is at the top.

## 1.1.0 (2026-12-14, release)

### Android app

SBTalker is now also an Android text-to-speech engine: `sbtalker-1.1.0.apk`, one APK
for 64-bit ARM (arm64-v8a) and 32-bit ARM (armeabi-v7a) phones, Android 5.0 and later.
Android can use it as the voice of the whole phone, for TalkBack and every app that
speaks. One voice, American English. Settings: speed and pitch (the engine's ten steps
each), volume, engine volume, treble tone, say a lone letter by its name, allow
embedded commands. Words are reported to Android as they are spoken (Android 8 and
later). Built with JDK 17, SDK platform 35, build-tools 35.0.0 and NDK 27.3.13750724,
and signed with the owner's test key.

Nothing has run on a phone yet. It was tested on a PC: the app's Java code, its native
layer and the engine in a desktop Java (178 checks), and the engine code that is in the
APK on emulated 64-bit and 32-bit ARM processors (the same sound as on the PC, to the
sample).

How to test: install the APK on an Android phone (allow installing from this source
when Android asks), open "SBTalker" and choose "Speak a test sentence". Then choose
"Android's text-to-speech settings", make SBTalker the preferred engine, and use
TalkBack. The steps for friends are in `android/README.md`.

### Low latency for screen readers

Speech starts as soon as the engine makes its first samples, and a stop takes effect
at the next sample. The silence before the first sound is cut and the silence after
the last is 60 ms. On the PC the first audio reached the Android layer 0.04 ms after
the request (median) and a stop returned within 1.6 ms; the engine made speech about
12,000 times faster than it plays.

How to test: on a phone with TalkBack and SBTalker, swipe quickly through a list and
type fast: each item should start speaking at once and the one before should stop at
once. On a PC: `JAVA_HOME=/path/to/jdk sh android/test/run_desktop.sh` prints the
times.

### Tempo: faster and slower speech with the pitch kept

The engine's ten speed steps reach only 1.42 times the normal speed, too slow for many
screen reader users. A new call, `sbt_set_tempo` (25 to 600 percent), changes the speed
the way the engine itself does: it leaves out whole pitch periods, or plays them twice,
so the pitch stays. 200 is twice as fast, 600 almost six times. At 100, the default, the
output is exactly the original's. Android's speech rate uses it, on top of the chosen
speed step. `nvda/dll/sbtdll.c` has the new function `sbd_set_tempo` (DLL version
0x0101); the NVDA add-on does not use it yet.

How to test: on the phone, set Android's or TalkBack's speech rate to the fastest and
the slowest; the voice should get faster or slower without getting higher or lower.
On a PC: `make driver-test` (the check "tempo 200 halves the length"), and
`make selfcheck` shows the normal output unchanged.

### Text that a screen reader sends

The new driver of the Android app (`driver/sbtdrv.c`) prepares text for the engine:
a lone letter is said by its name, the way SmoothTalker spells ("a" was read as the
word "a"); engine commands such as `<<P9>>` are read as text unless the setting allows
them, so a web page cannot change the voice; accented letters become their base
letters and signs such as the euro or the degree sign become words (a character above
ASCII made the original silent for the whole phrase); runs of blanks no longer make
long pauses.

How to test: with TalkBack, move through a text by character: letters should be named.
Read a text with accents, such as "café": it should be spoken, not skipped. On a PC:
`make driver-test`.

### Audit and checks without the original program

`AUDIT.md` reports the audit of the engine made before the port: portability, speed
range, pitch steps, faults inherited from the original, threads, and what was done
about each. `make selfcheck` compares the library's results for the seven command
files in `test/data` (12,558 results) with SHA-256 sums recorded from version 1.0.0,
without `SBTALKER.EXE`. `make driver-test` runs the driver's 43 checks.
`android/test/arm_check.sh` runs the engine on emulated ARM processors.

How to test: `make selfcheck` and `make driver-test` should print only PASS lines and
"43 checks, 0 failed".

### The repository

The README starts with a Download section with direct links to the newest APK and
NVDA add-on. GitHub showed an old, short README (`.github/README.md`) on the front
page instead of the full one; it is removed. So is `sbtalk.wav`, an empty WAV file
left over from a test. New: this changelog, `DECISIONS.md`, `NEXT_PROMPT.md`,
`.gitignore`. The release holds each file also under a name without the version
(`sbtalker.apk`, `sbtalker.nvda-addon`), which the README's links use. The NVDA add-on
is still version 1.0.0, unchanged.

How to test: open the repository on GitHub: the front page shows the full README with
the Download section, and its links download the APK and the add-on.

## 1.0.0 (2026-12-14, release)

### NVDA add-on

The first release: SBTalker, a C89 reimplementation of SmoothTalker 3.5 (the Sound
Blaster's voice of Dr. Sbaitso), as an NVDA synthesizer add-on for 32-bit and 64-bit
NVDA 2023.1 to 2026.1. It supports indexing and say all, and offers rate, pitch,
volume, engine volume and treble.

How to test: open `sbtalker-1.0.0.nvda-addon` while NVDA runs, restart NVDA, and
choose SBTalker in NVDA's speech settings.
