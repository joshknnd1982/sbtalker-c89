# Audit of the SBTalker engine (2026-12-14)

This is what was checked before SBTalker was made into an Android voice, what was
found, and what was done about it. The engine is the C89 library in `include/` and
`src/`, at commit 6e6d284. Everything here was run on a Windows PC with Zig 0.17.1
(clang) as the C compiler. The original `SBTALKER.EXE` was not at hand, so `make check`
(the comparison with the original program) was not run; its results are taken from
the README.

## Summary

- The library is clean, portable C89 and computes the same on every build tried:
  64-bit and 32-bit, signed and unsigned `char`, with and without the undefined
  behaviour sanitizer, on a PC and on emulated 64-bit and 32-bit ARM.
- It suits a screen reader well: it hands out each sample as soon as it is made,
  checks its stop flag at every sample, reads no files, keeps about 3 KB of state and
  is very fast (about 12,000 times faster than it speaks, on this PC).
- Its own speed control is too narrow for screen reader users: the fastest of its ten
  steps is only 1.42 times the normal speed. A tempo extension was added (below).
- It inherits a few faults and quirks of the original. They are kept, because the
  library's purpose is to sound exactly like the original, and handled in the new
  driver where a screen reader would trip over them.

## Build and portability

- `-std=c89 -pedantic -Wall -Wextra -Werror`: no warning, before and after the changes.
- The seven command files in `test/data` (12,558 results: phoneme strings, sample
  counts and checksums) give the same results when built four ways: 64-bit `-O2`,
  `-funsigned-char`, the undefined behaviour sanitizer with traps (`-O1`), and 32-bit
  Windows. The sanitizer found nothing.
- Those results are now stored as SHA-256 sums in `test/expected.sha256`, and
  `make selfcheck` compares with them. It needs no original program. After all the
  changes below it still passes.
- 20,000 random texts and phoneme strings with random voices (including values out of
  range) and random tempos, under the sanitizer: no fault, and every call ended
  (5 seconds in all).

## Fit for Android and for screen readers

- **Streaming.** `sbt_speak` calls the output function for every sample, as it is
  made. Nothing waits for a whole sentence. On this PC the first audio reaches the
  Android layer 0.04 ms after the request (median; worst 0.2 ms), measured in the
  desktop test of the app.
- **Stop.** `sbt_abort` sets a flag that the engine checks at every sample. In the
  desktop test, a stop from another thread made the speaking call return within 1.6 ms
  at worst (most of that is Java's own timing).
- **Speed.** 55.6 seconds of speech were made in 4.5 ms through the whole Android code
  path on this PC, about 12,000 times faster than real time. A phone is slower, but
  not by that much.
- **No files, no network, little memory.** All tables are compiled in. An engine is
  about 3 KB plus its dictionary.
- **Sample rate.** The original played 8,474.6 Hz (the README explains why);
  `SBT_SAMPLE_RATE` is 8475. Android's audio accepts any rate from 4,000 to 48,000 Hz
  from Android 5.0 on, so the engine's own rate is given to Android unchanged and
  Android converts it.
- **Blocks.** `nvda/dll/sbtdll.c`, which the Android driver uses, gives audio in blocks
  of at most 2,048 samples (242 ms of sound). The first block is ready in well under a
  millisecond on this PC.

## Speed: the ten steps are too close together

The same four texts at each speed step, in seconds of speech:

| Speed step | Seconds | Compared with step 5 |
| --- | --- | --- |
| 0 | 40.05 | 0.64 times as fast |
| 1 | 36.88 | 0.69 |
| 2 | 33.51 | 0.76 |
| 3 | 30.33 | 0.84 |
| 4 | 27.51 | 0.93 |
| 5 | 25.49 | 1.00 |
| 6 | 23.49 | 1.09 |
| 7 | 21.51 | 1.19 |
| 8 | 19.44 | 1.31 |
| 9 | 17.98 | 1.42 |

Screen reader users often listen at two to four times the normal speed. So a tempo
extension was added: `sbt_set_tempo(e, percent)`, 25 to 600. It works the way the
engine itself changes speed: it leaves out whole pitch periods (faster) or plays them
twice (slower), inside the synthesizer, so the pitch stays the same. At 100, the value
of a new engine, the code path is the original's and the output is the same to the
sample (the self-check above proves it). Measured at speed step 5:

| Tempo | Speed reached |
| --- | --- |
| 25 | 0.25 |
| 50 | 0.49 |
| 75 | 0.75 |
| 125 | 1.25 |
| 150 | 1.51 |
| 200 | 1.99 |
| 250 | 2.48 |
| 300 | 2.98 |
| 400 | 3.97 |
| 500 | 4.91 |
| 600 | 5.84 |

At speed step 9 the tempo is a little less exact (200 gives 1.87, 600 gives 4.54),
because the engine's own shortening and the tempo both remove periods from the same
short sounds.

Two problems had to be solved on the way, both in slowing down: a repeated period at
first earned repeats of its own, and the engine's own period counter counted the
repeats as well. Either one made speech at tempo 25 practically endless. Repeats now
neither earn repeats nor move the engine's clock.

## Pitch

The pitch steps, measured on the same text (median of the voice's fundamental
frequency):

| Pitch step | Hz |
| --- | --- |
| 0 | 74.7 |
| 1 | 72.4 |
| 2 | 74.3 |
| 3 | 79.2 |
| 4 | 86.9 |
| 5 | 95.2 |
| 6 | 108.0 |
| 7 | 116.1 |
| 8 | 132.4 |
| 9 | 156.9 |

Around the middle a step is about 10 percent. Steps 0 to 2 sound almost the same.

The engine counts time in pitch periods, so a higher pitch also speaks a little faster
and a lower one slower. At speed step 0 one sentence took 57 percent of the time at
pitch 9 that it took at pitch 5. This is the original's behaviour (the library was
verified against the original with random voices) and it is kept.

## Faults inherited from the original

Where the original program would hang, the library stops that call and returns
`SBT_ERR_LOCKUP`; the NVDA DLL and the Android driver then leave out the rest of that
piece of text (at most 255 characters) and go on. How often, in 30,000 random English
sentences without engine commands:

- at a random pitch step: 10 sentences fail in the original timing; the tempo
  extension (random tempo 100 to 600) adds 2;
- at pitch steps 2 to 8: 2 fail; the tempo extension adds none;
- at pitch step 9: 67 fail (0.2 percent); the tempo extension adds 10.

They come from the original's joining of pitch periods, where the stress adjustment
can push a period's length out of range. They are rare except at the highest pitch,
and they are the original's.

## Text: what a screen reader would trip over, and what the driver does

The library takes text the way the original did. The new Android driver
(`driver/sbtdrv.c`) prepares it first. The library itself is not changed for any of
these.

- **A lone letter.** A screen reader moving by character sends one letter. The engine
  reads a lone "a" as the article and "A" the same. The driver says a lone letter (or
  "cap" or "capital" and a letter) by the letter's name, the way SmoothTalker spells,
  through the engine's raw phoneme escape `<<~...>>`. A setting turns this off.
- **Blanks.** Every extra blank or line break becomes a pause. The driver joins runs
  of blanks into one and drops blanks at the start.
- **Engine commands.** Any text can hold `<<P9>>`, `<<S0>>` and the like, which change
  the voice. A web page could do that to a screen reader user. The driver splits `<<`
  and `>>` so they are read as signs, unless the setting "Allow embedded commands" is
  on.
- **Characters outside ASCII.** A byte above 127 passes into the phoneme string, and
  the synthesizer then rejects the whole phrase: it is silent. The driver turns UTF-8
  into the engine's ASCII: accented letters into their base letters, typographic
  quotes, dashes and the ellipsis into plain signs, the euro, pound, yen, cent,
  degree, copyright and similar signs into words (as the NVDA add-on does), other
  characters into a blank.
- **Odd readings** of some words (for example "www" and "https") are the original's
  and are kept.

## Threads

- An engine must be used by one thread at a time. The Android app has one engine and
  a lock around it; only `sbt_abort` comes from another thread.
- The stop flag is a `volatile int`, not an atomic type (C89 has none). Setting it
  from another thread is safe in practice on every processor Android runs on; the
  Android driver also stops through the return value of its output function, which
  runs on the speaking thread.
- `sbt_char_name` returns a pointer to one static buffer, so it is not safe from two
  threads at once. The Android driver calls it only on the speaking thread.
- The exception dictionary is a binary tree searched by recursion; a very long chain
  of entries added in sorted order could use a lot of stack. The Android app does not
  use the dictionary.
- In `sbtdll.c` a stop that arrives before speaking starts is forgotten when speaking
  starts. On Android that does not matter: Android's own callback refuses audio after
  a stop, and the driver stops at the next block.

## The repository

- GitHub showed `.github/README.md`, a short old README, on the front page instead of
  the full `README.md`. It is removed (as was done in keynote-gold-c89).
- `sbtalk.wav` at the top was an empty WAV file (44 bytes, no samples), a leftover of a
  test run. It is removed.
- There was no `CHANGELOG.md`, `NEXT_PROMPT.md` or `.gitignore`. They are added.
- The NVDA add-on's DLLs (`nvda/lib/x86`, `nvda/lib/x64`) are committed as built files.
  They were not rebuilt: the change to `sbtdll.c` (a new function for the tempo) is not
  used by the NVDA driver, and NVDA's add-on 1.0.0 stays as it was.
- There is no licence file, and the README says so. The engine's tables and waveforms
  come from `SBTALKER.EXE` (First Byte) and remain under the original copyright; the
  Android app carries them as the NVDA add-on does. This is the owner's matter and was
  not changed.

## Android audit of 2026-12-14 (evening): a friend lost speech

A friend installed the Android engines on a phone with Android 13 and lost all speech
with his screen reader. The four Android engines (Echo GPPC, Infovox 230 Reborn,
Keynote Gold, SBTalker) were audited again for anything that can leave a screen
reader silent. The engines share most of their Android code: Infovox, Keynote and
SBTalker the same Java files (`infovox-230-reborn/android` is the master copy), Echo
its own files built the same way.

Checked on the PC and found sound:

- Loudness at the default settings, measured on a test sentence: Echo peak 0 dB below
  full scale, Keynote 0.8 dB, SBTalker 2.0 dB, Infovox 2.5 dB. None is quiet. So the
  volume alone does not explain the friend's silence, unless a setting was lowered.
- Sample rates (Echo and Infovox 22,050 Hz, Keynote 11,025 Hz, SBTalker 8,475 Hz) are
  all rates Android's audio accepts.
- A stop never sticks: every driver clears its stop flag at the start of a request.
- The largest stack frame of the native code is about 4.4 KB.
- Both ARM kinds, 16 KB pages, Android 5.0 to 15, the same signing key in every
  release, no permissions.

Faults found, all fixed in this version:

1. The volume could be set to 0 (Infovox, Keynote, SBTalker), and 0 is silent. Echo's
   lowest settings were 24 dB (Textalker volume 0) plus 20 dB (Loudness 10) below
   normal, next to silence on a phone's speaker. SBTalker's engine volume steps 0 to 2
   are up to 15 dB below normal. Now: volume at least 50 (Echo: Textalker volume at
   least 10, Loudness at least 50), SBTalker steps 3 to 9; a lower stored value is
   held at the lowest allowed. The volume is set when the engine loads.
2. A request in a language the engine lacks was refused before it started (Infovox,
   Keynote, SBTalker). Android then gets no "done" and no "error" for it. Now it is
   spoken with the voice in use, as Echo already did.
3. A fault in the Java code during a request (any exception) ended the app, and some
   failures ended a request without telling the asking app. Now every request ends
   with sound or with `start` then `error`, which a screen reader needs to change to
   another engine.
4. Nothing stopped an engine that hung. Now a watchdog stops a request that gives no
   sound for 10 seconds (time while Android holds the sound does not count).
5. Infovox, Keynote and SBTalker could not start before the first unlock after a
   restart (their settings were in credential-protected storage, and the service was
   not marked direct-boot aware), so the lock screen had no speech. Now they are, as
   Echo already was; old settings are moved once.
6. If the engine could not load, the settings screen and Android's voice check
   crashed. Now the screen says so and Android is told the voice cannot be used.
7. On Android 15 the settings screen went under the status bar (edge to edge). Now it
   opts out.
8. There was no log. Now there is a debug log on the phone (never the spoken words),
   with a report of the phone and a silent self-test at start; see the Android README.

What could still silence a screen reader and is not in the engine: the accessibility
volume of Android (TalkBack speaks on it) turned down, the phone stopping the app to
save battery, or the screen reader keeping an engine that failed instead of changing
to another. The debug log's report now shows the accessibility volume, the default
engine and the screen reader, and the last reasons the app ended.
