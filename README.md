# sbtalker

A portable C89 re-implementation of **SmoothTalker 3.5** (First Byte, 1990), the
text-to-speech engine that shipped with the Sound Blaster as `SBTALKER.EXE`
(the voice of Dr. Sbaitso).

It is a reimplementation, not an emulator: every routine of the original was
reverse engineered and rewritten as structured C. All engine data (letter-to-sound
rules, number and letter vocabularies, the diphone index and the compressed
waveform segments) is embedded, so the library needs no files at run time.

For the same inputs and the same sequence of calls, the library produces
**exactly** the phoneme strings and the 8-bit sample stream the original
resident driver produced. See [Verification](#verification).

## Download

Ready-made files for NVDA and Android are on the
[page of the newest release](https://github.com/joshknnd1982/sbtalker-c89/releases/latest). Direct links to its files:

- [Android app (APK)](https://github.com/joshknnd1982/sbtalker-c89/releases/latest/download/sbtalker.apk):
  a voice for the whole phone (TalkBack and every app that speaks), Android 5.0 and
  later, 64-bit and 32-bit ARM phones. It has not been tried on a phone yet; please say
  what happens in an [issue](https://github.com/joshknnd1982/sbtalker-c89/issues).
  See [android/README.md](android/README.md).
- [NVDA add-on](https://github.com/joshknnd1982/sbtalker-c89/releases/latest/download/sbtalker.nvda-addon),
  for 32-bit and 64-bit NVDA, 2023.1 and later. Open the file while NVDA runs.

What changed in each version: [CHANGELOG.md](CHANGELOG.md).
Every version: [all releases](https://github.com/joshknnd1982/sbtalker-c89/releases).

More speech engines by the same maker:

- [Keynote Gold](https://github.com/joshknnd1982/keynote-gold-c89/releases/latest):
  Keynote GOLD Multimedia, 6 languages, for Windows, NVDA and Android.
- [Infovox 230 Reborn](https://github.com/joshknnd1982/infovox-230-reborn/releases/latest):
  the Infovox 230 synthesizer, 12 languages, for Windows, NVDA and Android.
- [Echo GPPC for Windows](https://github.com/joshknnd1982/echogppc-sapi5/releases/latest):
  the Echo speech synthesizer of the Apple II as a SAPI 5 voice.
- [Echo GPPC for Android](https://github.com/joshknnd1982/echogppc-android/releases/latest):
  the Echo as an Android voice, and TTS Tester, an app to try any Android voice.

```
make                     # libsbtalker.a and the sbtalk example
./sbtalk -o hello.wav "Hello, I am Doctor Sbaitso. I am here to help you."
./sbtalk -t "It is 3:45 on 12/25/1990."
IXt6IXzTHrIYfAOrDXIYfAYv4AAnd5IXsEHmbERtw4EHnIYfAYvnAAynt2IYnn1AAynd0IY.
```

## Using the library

```c
#include "sbtalker.h"

static void put(void *user, unsigned char sample) { fputc(sample, (FILE *)user); }

sbt_engine *e = sbt_create();
sbt_voice v;
sbt_voice_default(&v);          /* pitch 5, speed 5, volume 5, bass, male */
v.speed = 6;
sbt_set_voice(e, &v);
sbt_speak(e, "Good morning.", put, stdout, NULL);   /* unsigned 8-bit mono */
sbt_destroy(e);
```

| Function | Original API function | Purpose |
|---|---|---|
| `sbt_translate` | 0 | English text → SmoothTalker phoneme string |
| `sbt_set_voice` | 2 | gender, tone, volume, pitch, speed |
| `sbt_dict_add` / `sbt_dict_remove` / `sbt_dict_clear` | 3 / 5 / 4 | exception dictionary |
| `sbt_speak` | 7 | translate and speak a text |
| `sbt_synthesize` | 8 | speak a phoneme string |
| `sbt_speak_ex`, `sbt_abort`, `sbt_char_name` | — | extensions: text-position progress for indexing, abort from another thread, the engine's letter names. They never change the output. |
| `sbt_set_tempo` | — | extension: faster or slower speech (25 to 600 percent) with the pitch kept. At 100, the default, the output is the original's. |

Output samples are unsigned 8-bit mono (0x80 = silence): exactly the bytes the
original engine passed to its output driver. The engine has no notion of time;
the driver sets the rate. Creative's `BLASTER.DRV` (SBP 1.0) collects the
samples into 1536-byte blocks and plays them by DMA after sending DSP command
`40h` with time constant `8Ah`. It computes that constant as the negated low
byte of 1000000 / 182, a constant nothing in the driver changes. The result is
1,000,000 / (256 − 138) ≈ **8474.6 Hz**. `SBT_SAMPLE_RATE` (8475) is that rate
rounded, and `sbtalk` uses it for WAV headers (`-r` overrides it).

Things to know:

* **255-character limit.** Like the original API buffers, `sbt_translate`,
  `sbt_speak` and `sbt_synthesize` use at most 255 characters per call. DOS
  clients split longer text themselves; `sbtalk` splits at spaces.
* **Continuation.** The translator stops after about 240 phoneme characters.
  `next` tells you where to resume, and the overflow is kept in the engine and
  returned first by the next call (`sbt_speak` does this loop for you).
* **State.** An `sbt_engine` holds everything the resident driver kept between
  calls: voice and the `<<...>>` voice stack, quotation state, pending overflow,
  the dictionary, one synthesizer flag, and the 256-byte transfer buffers. That
  last item matters because the original could look a byte or two past the end
  of a string, so leftovers from an earlier, longer string occasionally
  matter. To reproduce a session exactly, replay the same calls on one engine.
* **Embedded controls** work as in the original. `<<P7>>`/`<<S3>>`/`<<V9>>`
  (pitch/speed/volume) and `<<M>>`, `<<F>>`, `<<B>>`, `<<T>>` push a voice and
  `>>` pops it. `<<~...>>` passes raw phonemes through.
* **Failures.** Where the original would hang, take a divide error, or abort
  with an MS Pascal run-time error ("String Too Long", e.g. a 255-digit number
  whose words overflow the buffers), the library returns `SBT_ERR_LOCKUP`
  instead. Samples produced before that point are still identical.
* **Tempo.** The ten speed steps span only 0.64 to 1.42 times the normal speed.
  `sbt_set_tempo` goes further the way the engine itself changes speed: it leaves
  out whole pitch periods (above 100) or plays them twice (below 100), so the pitch
  stays. 200 is twice as fast, 600 almost six times. See [AUDIT.md](AUDIT.md).
* **Requirements.** 8-bit `char`, 16-bit `short`, two's-complement arithmetic
  (checked at compile time). The code is strict C89: no object exceeds
  32767 bytes, it is free of 16-bit `int` overflow, and it is endian
  independent.

## NVDA add-on

`nvda/` contains an NVDA synthesizer driver built on this library, for 32-bit
and 64-bit NVDA. It supports indexing and say all, uses NVDA's `nvwave`
output, and exposes rate, pitch, volume, engine volume and treble. See
[nvda/README.md](nvda/README.md); `nvda\build_addon.bat` builds it with MinGW-w64.

## Android app

`android/` builds an Android text-to-speech engine: one APK for 64-bit and 32-bit
ARM phones, Android 5.0 and later, usable by TalkBack and every app that speaks.
Speech starts as soon as the engine makes its first samples and stops at once;
Android's speech rate uses the tempo extension, up to six times the normal speed. The
app reaches the engine through `driver/sbtdrv.c`, which also prepares text for a screen
reader: lone letters by their names, engine commands read as text unless allowed,
accented and other characters turned into ones the engine can read. See
[android/README.md](android/README.md), and [AUDIT.md](AUDIT.md) for the audit of the
engine made before the port.

## Layout

```
include/sbtalker.h        public API
src/sbt_translate.c       text normalisation, numbers/dates/money, words,
                          letter-to-sound rule engine, intonation
src/sbt_synth.c           phoneme parser, diphone sequencing, waveform decoder,
                          pitch/timing/volume, period joining
src/sbt_engine.c          engine state, voice, dictionary, speak-text loop
src/sbt_trans_data.c      embedded translator tables
src/sbt_synth_data.c      embedded synthesizer tables and waveforms
examples/sbtalk.c         command line tool (WAV/raw/phonemes)
nvda/                     NVDA add-on (driver, DLL interface, build scripts, tests)
driver/                   streaming driver of the Android app, and its test
android/                  Android app (see android/README.md)
test/                     verification against the original (below)
```

Comments such as `0x23ed` or `DGROUP:0160` point to the code offset or data
address in `SBTALKER.EXE` that each routine or variable was derived from.

## Verification

`test/oracle` is a small 8086 + DOS emulator written for this project. It loads
the untouched `SBTALKER.EXE`, lets it go resident with a stub output driver
that records every sample, and calls the TSR's INT 2Fh API. `test/api_test`
drives the library with the same command language, and `make check` compares
the two outputs:

```
make check ORIG=/path/to/SBTALKER.EXE
PASS  api_fuzz  (509 results identical)    voices, dictionary, translate, speak mixed
PASS  dictionary  (321 results identical)  add/replace/remove/clear + lookups
PASS  opticks  (3000 results identical)    Newton's Opticks (public domain), translation
PASS  speak  (400 results identical)       full text-to-audio with random voices
PASS  start_pos  (800 results identical)   start positions, overflow continuation
PASS  synth_fuzz  (4500 results identical) random/malformed phoneme strings and params
PASS  text_fuzz  (3028 results identical)  numbers, dates, money, ordinals, fractions,
                                           punctuation, voice commands, edge cases
```

Without the original program, `make selfcheck` runs the same command files and
compares the results with SHA-256 sums recorded in `test/expected.sha256` (made by
the library of 1.0.0). It shows that a change, such as the tempo extension, leaves
the original output alone. `make driver-test` tests the Android driver (43 checks).

Phoneme strings are compared verbatim. Audio is compared by sample count and a
32-bit FNV-1a hash of every sample; full byte-for-byte comparisons of WAV
output were also done. Each suite runs as one long session, so state carried
between calls is covered too. Results also match when built with gcc and clang,
with signed and unsigned `char`, and under AddressSanitizer/UBSan. The scripts
in `test/scripts` generated the fuzz files.

### Behaviour of the original worth knowing

* The API's start-position field is 1-based. Passing 0 makes the original read
  the string's length byte as a character, so the library does too.
* The original's dictionary allocator hands out memory one paragraph past the
  block it grew, overwriting the DOS memory-control block behind the resident
  driver. On a real machine adding words could therefore fail silently (when
  the client program is loaded right behind the TSR) or damage the DOS arena.
  The library just stores the entry, which is what the original did whenever
  its allocation worked.
* `NOWSPEAK.CFG`, which the original read once at load time, is not
  supported. Use `sbt_dict_add` instead.
* The keyboard abort (a key press stopped speech) is not reproduced.
* Negative start positions made the original read the API block header, which
  holds load-address-dependent pointers; those bytes read as zero here.

## Sona Linux and NixOS

SmoothTalker speaks on [Sona Linux](https://www.sonalinux.com) and NixOS (64-bit PCs) through Speech Dispatcher, so Linda, Orca and Fenrir can use it.

1. From the release named "Sona Linux and NixOS" on the [releases page](https://github.com/joshknnd1982/sbtalker-c89/releases), download `sbtalker-speechd-1.0.1-x86_64-linux.nix-closure.xz` and `sbtalker-speechd-1.0.1-x86_64-linux.store-path.txt`.
2. In a terminal, in the folder with both files:

   ```sh
   xz -dc sbtalker-speechd-1.0.1-x86_64-linux.nix-closure.xz | sudo nix-store --import
   nix profile add $(cat sbtalker-speechd-1.0.1-x86_64-linux.store-path.txt)
   sbtalker-voice-setup
   ```

   Instead of the last command you can use the new menu entry, "Set up the SmoothTalker voice".

3. Choose the voice in Sona Manager, Speech, or try it: `spd-say -o sbtalker hello`

`sbtalker-voice-setup --remove` takes the voice out again.

Fenrir, the screen reader of the text consoles, runs as root and has a Speech Dispatcher of its own. `sbtalker-voice-setup --console` adds the voice there too; it asks for your password. On NixOS, [nixos-module.nix](nixos-module.nix) adds the voice for everybody on the computer.

Rate, pitch, volume, voice and language are set in the screen reader. The engine's own settings have a command, and a change is heard in the next words spoken:

```sh
sbtalker-settings                 # lists them, and what they are now
sbtalker-settings EndPause 100   # changes one
sbtalker-settings --help          # says the rest
```

To build it yourself instead, in this folder: `nix-build -E 'with import <nixpkgs> { config.allowUnfree = true; }; callPackage ./package.nix { }'`

## Legal

The embedded tables and waveforms were extracted from `SBTALKER.EXE`
(© 1983–1990 First Byte) and remain subject to the original copyright.

## License

The code is free software under the [MIT License](LICENSE). The voice data built into it comes from the original program and is not covered by that license; [NOTICE](NOTICE) says more.
