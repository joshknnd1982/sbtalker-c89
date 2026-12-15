# NEXT_PROMPT: SBTalker

Written: 2026-12-14 20:20 EST. The prompt "audit SBTalker, make it a sideloadable
Android system voice for ARM v7 and v8 with low latency, compile the APK, release it
as a full release" is finished.

## Where we are

SBTalker 1.1.0 is a full release and the repository's Latest release:
https://github.com/joshknnd1982/sbtalker-c89/releases/tag/v1.1.0

It holds:

- `sbtalker-1.1.0.apk` (307,828 bytes, SHA-256
  58fb0a6fd9f9fe86b1fcf57031610b4b216f5c7af5d5d76af88c3d29a3e2b611): the Android
  voice, one APK for arm64-v8a and armeabi-v7a, Android 5.0 and later, signed with
  the owner's test key (certificate SHA-256 6d85d2cd...a36b07c, the key of Keynote
  Gold and Infovox 230 Reborn).
- `sbtalker-1.0.0.nvda-addon`: the NVDA add-on of 1.0.0, unchanged (same SHA-256 as
  in the 1.0.0 release).
- The same two files as `sbtalker.apk` and `sbtalker.nvda-addon`, which the README's
  Download links use (`releases/latest/download/<name>`). Every future release must
  upload both names.
- `CHANGELOG-1.1.0.md` and `SHA256SUMS.txt`.

The commit of the release is 9424cc0 on `main`. Working copy on this PC:
`C:\Users\joshk\OneDrive\dev\sapivoice\sbtalker-c89`.

## What this prompt did

- Audit of the engine: `AUDIT.md` (portability, latency, speed range, pitch steps,
  faults inherited from the original, text a screen reader sends, threads, the
  repository). Decisions with reasons: `DECISIONS.md`. The plan: `ANDROID_PLAN.md`.
- Tempo extension in the engine: `sbt_set_tempo` (25 to 600 percent), leaving out or
  repeating pitch periods; at 100 the output is the original's. `sbtdll.c` got
  `sbd_set_tempo` (DLL version 0x0101); the NVDA DLLs and add-on were not rebuilt.
- `driver/sbtdrv.c`: the streaming driver the Android app speaks through, with the
  interface of the Keynote and Infovox drivers.
- `android/`: the shared Android app of keynote-gold-c89 and infovox-230-reborn, with
  SBTalker's `EngineImpl.java`, `DesktopTest.java`, `app.conf`, and `ENGINE_SBT` lines
  in `jni/tts_jni.c` and `test/arm_check.c`.
- `make selfcheck` (results recorded from 1.0.0, no original program needed) and
  `make driver-test`.
- README: a Download section with direct links, an Android section, the tempo call.
  `CHANGELOG.md`, `.gitignore` added. `.github/README.md` (which hid the full README)
  and the empty `sbtalk.wav` removed.
- GitHub: the website field points at the newest release; description and topics
  added.

## What was run, and what it showed

- `test/selfcheck.sh`: all 12,558 results of `test/data` the same as the untouched
  library's, after the changes.
- `driver/sbtdrv_test`: 43 checks, 0 failed (built with `-Werror`).
- `android/test/run_desktop.sh` (JDK 17, Zig as C compiler): 178 checks, 0 failures;
  the whole app compiles against Android 35's classes. First audio 0.04 ms after the
  request (median, on this PC); a stop returns within 1.6 ms.
- `android/test/arm_check.sh`: 16 utterances the same as on the PC, to the sample, in
  all four programs (64-bit and 32-bit ARM, from the sources and from the APK's
  object files). Less than a minute.
- The APK: manifest, signature (schemes 1, 2, 3), zip alignment, 16 KB page alignment
  of both libraries, only `JNI_OnLoad` exported. Rebuilt from the commit: the same
  content as the tested build.
- After publishing: every direct link (versioned and `latest/download`) downloaded
  and checked against `SHA256SUMS.txt`; `release_notes.py --verify-release` passes.

## What was not run

- Nothing on a phone or in the Android emulator (no phone; the emulator needs the
  Windows Hypervisor Platform, which needs administrator rights and a restart).
- `make check` against the original `SBTALKER.EXE` (not on this PC). `make` itself is
  not on this PC either: the new targets' commands were run by hand.
- The NVDA add-on was not rebuilt or run in NVDA.

## How to go on

1. When friends report from phones, fix what they find and release 1.1.1 (full
   release, both file names, `SHA256SUMS.txt`, changelog section with "How to test").
   Build: `ANDROID_HOME=/c/Users/joshk/tools/android-sdk JAVA_HOME=/c/Users/joshk/tools/jdk-17
   KEYSTORE=/c/Users/joshk/tools/keys/android-test.keystore sh android/build_apk.sh`.
   Raise `VERSION_CODE` in `android/app.conf`.
2. If a phone gives silence or garbled sound at 8,475 Hz, give the app 22,050 Hz
   (`SBTD_CFG_SAMPLE_RATE`; `DECISIONS.md` item 6).
3. Possible: give the NVDA add-on the tempo too (`sbd_set_tempo`), as add-on 1.1.0.
4. Possible: make Android's pitch not change the speed (the engine counts time in
   pitch periods; `AUDIT.md`, "Pitch"), by adjusting the tempo by the pitch ratio.

Tests on this PC: there is no gcc, make or ar. Use Zig: a one-line wrapper script
`exec /c/Users/joshk/tools/zig/zig cc "$@"` as `CC` (and one for `zig ar` as `AR`),
because the test scripts quote `$CC`.
