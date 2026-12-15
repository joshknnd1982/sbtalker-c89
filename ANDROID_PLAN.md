# SBTalker for Android: plan and working notes

The plan the owner asked for on 2026-12-14, and the notes an agent needs to pick
the work up again. The rules of `C:\Users\joshk\OneDrive\dev\AGENTS.md` and its
parts apply (plain words in chat, do the work yourself, never claim what was not
run, commit and push, `CHANGELOG.md`, `NEXT_PROMPT.md` after every prompt).

## The task, in the owner's words

1. "use a markdown file plan to help you. clone the repo to my local pc if needed."
2. "audit this tts engine. https://github.com/joshknnd1982/sbtalker-c89"
3. "find a way to make this into a sideloadable apk, so it can be used as an
   android system voice. It must be compatible with android arm v7 and arm v8
   android devices. Sbtalker must have low latency, too, because people will use
   it with screen readers such as Talkback and other android screen readers."
4. "compile the apk."
5. "release it as a full release in the appropriate repo of my github."

## Where things are

| Path | What it is |
| --- | --- |
| `C:\Users\joshk\OneDrive\dev\sapivoice\sbtalker-c89` | clone of `joshknnd1982/sbtalker-c89`, the working copy |
| `...\sbtalker-c89\android` | the new Android app (this work) |
| `...\sbtalker-c89\driver` | the new streaming driver the app speaks through |
| `...\sapivoice\keynote-gold-c89\android` | the model: the Keynote Gold Android app, whose shared files are reused |
| `C:\Users\joshk\tools` | JDK 17, Android SDK (platform 35, build-tools 35.0.0, NDK 27.3), Zig 0.17.1 |
| `C:\Users\joshk\tools\keys\android-test.keystore` | the signing key of every APK. Never delete, never commit |

The appropriate repository is `sbtalker-c89` itself: Keynote Gold and Infovox keep
their Android app in an `android` folder of the engine's own repository, and the
release goes next to the NVDA add-on there.

## Steps

- [x] 1. Read the rules, the engine and the Keynote Gold Android port. Write this plan.
- [x] 2. Audit the engine; write `AUDIT.md` (correctness, safety, threads, speed,
      latency, what Android needs).
- [x] 3. Faster speech for screen readers: the engine's fastest built-in speed is only
      1.4 times its normal one. Add a tempo extension inside the engine that drops or
      repeats whole pitch periods, the engine's own way of changing speed, so the
      voice stays SBTalker's. At tempo 100 the output must stay byte for byte the
      same as before (checked against the untouched library on the repository's
      own test files).
- [x] 4. Driver `driver/sbtdrv.c`: the streaming interface of the Keynote and Infovox
      drivers (begin, text, mark, silence, end, abort, volume), on top of the NVDA
      add-on's C front end (`nvda/dll/sbtdll.c`): Unicode to the engine's ASCII,
      engine commands made harmless, blanks joined, silence trimmed at the start and
      held short at the end, word marks, resampling.
- [x] 5. Android app: the shared Java of the Keynote and Infovox apps (service,
      settings screen, Android's checks), a new `EngineImpl.java` for SBTalker, and
      `jni/tts_jni.c` with a third engine. One APK for arm64-v8a and armeabi-v7a,
      Android 5.0 (API 21) and later, signed with the owner's key.
- [x] 6. Tests without a phone: the desktop Java test (service code, native layer,
      engine), the engine on emulated 32-bit and 64-bit ARM, APK inspection
      (manifest, signature, alignment, 16 KB pages), latency on the PC.
- [x] 7. Docs: README Download section, `android/README.md`, `CHANGELOG.md`,
      `DECISIONS.md`, `AUDIT.md`, test steps for friends, `NEXT_PROMPT.md`.
- [x] 8. Commit, push, tag `v1.1.0`, full release with the APK (versioned and
      version-free names), the NVDA add-on of 1.0.0 under both names, and
      `SHA256SUMS.txt`. Check the release.

## Low latency: what it takes

- The engine makes audio thousands of times faster than real time on a PC, with the
  first sound in the first few samples. Speech is handed to Android block by block
  as it is made, so Android can start playing at once.
- Stop only raises the engine's stop flag; the engine checks it at every sample.
- Silence before the first sound is dropped; silence after the last is held short,
  so TalkBack's next words follow at once.
- The engine has no files to load: everything is compiled in. It is made when the
  service starts, before the first request.
- The voice tells Android its latency is very low.

## What cannot be checked here

The owner has no Android phone, and this PC cannot run the Android emulator (the
Windows Hypervisor Platform is off; turning it on needs administrator rights and a
restart). Nothing here can show how it sounds on a phone or how fast a phone is.
The README and the release notes carry test steps for friends and say plainly what
was and was not run.

## Result (2026-12-14)

All eight steps are done. Version 1.1.0 is a full release:
https://github.com/joshknnd1982/sbtalker-c89/releases/tag/v1.1.0 . What was run:

- `make selfcheck` (run by hand: there is no `make` on this PC): all 12,558 results of
  the seven command files are the same as the untouched library's. The comparison
  with the original `SBTALKER.EXE` (`make check`) was not run: the program is not here.
- `driver/sbtdrv_test`: 43 checks, 0 failed, built with warnings as errors.
- `android/test/run_desktop.sh`: 178 checks, 0 failures; the whole app also compiles
  against Android 35's own classes.
- `android/test/arm_check.sh`: 16 utterances the same on emulated 64-bit and 32-bit
  ARM as on the PC, built from the sources and from the APK's object files.
- The APK: 307,828 bytes; signature schemes 1, 2 and 3 with the owner's key; zip
  alignment; both libraries aligned for 16 KB pages, exporting only `JNI_OnLoad`.

Not run: anything on a phone or in the Android emulator; the NVDA add-on was not
rebuilt or run. What comes next is in `NEXT_PROMPT.md`.
