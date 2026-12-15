# NEXT_PROMPT: SBTalker

Written 2026-12-15. The prompt "Are the bugs fixed in all four engines for Android? If
not, fix them across all Android versions of the engines; audit, implement all fixes,
commit, push and release new APK files; give them a higher build number; give direct
download links" is finished.

## Where we are

SBTalker 1.1.2 (version code 3) is the latest full release:
https://github.com/joshknnd1982/sbtalker-c89/releases/tag/v1.1.2
Direct link to this version's APK:
https://github.com/joshknnd1982/sbtalker-c89/releases/download/v1.1.2/sbtalker-1.1.2.apk
Direct link that always gives the newest APK:
https://github.com/joshknnd1982/sbtalker-c89/releases/latest/download/sbtalker.apk

Working copy on this PC: `C:\Users\joshk\OneDrive\dev\sapivoice\sbtalker-c89`. The four
engine repositories and tts-tester-android are all cloned in
`C:\Users\joshk\OneDrive\dev\sapivoice`. The same day Echo GPPC 1.0.2, Infovox 230
Reborn 1.0.2, Keynote Gold 1.1.2 and SBTalker 1.1.2 were released together.

## What this prompt did

- A second audit: every fix in `ANDROID_FIXED_BUGS.md` was checked in all four
  engines. Measured on the PC: Echo, Infovox and Keynote already say a lone "a" as
  the letter (like "day"); SBTalker cuts long text only at blanks; word marks have no
  fixed limit outside Echo. Two gaps were found and fixed.
- All four: a second stage of the watchdog (`ANDROID_FIXED_BUGS.md`, C10). If the
  engine still has a request 5 seconds after the watchdog's stop, the watchdog thread
  answers the request with an error and done, writes a WATCHDOG line, and ends the
  app's process, so Android starts it again. The stop itself now runs on a thread of
  its own. Desktop tests for it: with the second stage switched off, 9 checks fail.
- DECISIONS.md has item 17. The NVDA add-on in the release is 1.0.0, uploaded again
  under both names.
- Infovox, Keynote and SBTalker: `android/jni/tts_jni.c` and `android/test/arm_check.c`
  are the same again in all three (SBTalker's copy, with ENGINE_SBT, is now the
  master in infovox-230-reborn); only comments changed for Infovox and Keynote.
- Version and build number raised in `android/app.conf`: Echo 1.0.2 (4), Infovox
  1.0.2 (3), Keynote 1.1.2 (4), SBTalker 1.1.2 (3).
- `ANDROID_FIXED_BUGS.md` (the same in all four): the audit note, C10, the Echo part of
  D2, E6 (raise the version code with every release), E7 (the shared native files).
- CHANGELOG.md has the new version with "How to test" for each item.

## What was run, and what was not

- Run: the desktop test of the real Java with the engine (204 checks, 0 failed;
  Infovox 376, Keynote 228, SBTalker 204, Echo 155 in all), the APK checks (same
  signing key 6d85d2cd..., schemes 1 to 3, aligned, Android 5.0 and later, target 35,
  ARM v8 and v7, no permissions, the version and version code above), and a list of
  every Android call newer than Android 5.0 (javap against api-versions.xml: the same
  calls as before, all behind version checks; Process.killProcess and myPid are API 1).
- The APK's native libraries are byte for byte those of the last release in all four
  apps: only Java code changed. `android/test/arm_check.sh` ran again and passed (all 16 sentences the same as on
  the PC to the sample, in all four test programs).
- Not run: nothing ran on a phone or in an Android emulator.

## Still open (from 2026-12-14)

1. A friend lost all speech with his screen reader on Android 13. The cause is not
   known. Ask him to install the newest APK, make the engine the voice again, and if
   speech stops, open the engine's app, choose "Send the debug log" and send it.
2. If his phone is silent and he cannot reach the settings: a sighted helper sets
   Settings, Accessibility, Text-to-speech output, Preferred engine back to Google's
   engine, or uninstalls the engine's app.

## Next step

Read the friend's debug log, find the cause, fix it, release the next version, and
add the bug to `ANDROID_FIXED_BUGS.md` in all four engine repositories. Model: the
strongest available. Effort: high (a report from a phone nobody here can touch).

## Prompt for the next session

```text
Work on the Android speech engines in C:\Users\joshk\OneDrive\dev\sapivoice:
echogppc-android, infovox-230-reborn, keynote-gold-c89 and sbtalker-c89 (GitHub
joshknnd1982/<name>). Read each one's AGENTS.md, ANDROID_FIXED_BUGS.md,
NEXT_PROMPT.md, CHANGELOG.md and Android README first, and the rules in
C:\Users\joshk\OneDrive\dev\AGENTS.md and its parts. TTS Tester is in its own
repository, tts-tester-android.
Here is the debug log a tester sent from his phone (Settings of the engine's app,
"Send the debug log"):

(paste the log here, and say which engine and which phone)

Find the cause of the fault and fix it in every engine it touches, without bringing
back any bug in ANDROID_FIXED_BUGS.md. The shared Java code of Infovox, Keynote and
SBTalker is edited in infovox-230-reborn/android and copied to the other two; Echo
has its own copy in package io.github.joshknnd1982.echogppc. Run each desktop test
(android/test/run_desktop.sh, with Zig as the C compiler), the ARM checks, and Echo's
sh build_all.sh. Sign every APK with C:\Users\joshk\tools\keys\android-test.keystore;
never delete or commit it. Raise VERSION and VERSION_CODE in android/app.conf, add the
change to CHANGELOG.md with "How to test" and the bug to ANDROID_FIXED_BUGS.md (master
in infovox-230-reborn, copied to the other three), commit and push, and publish a full
release (not a pre-release) with SHA256SUMS.txt and every file twice: with the version
in its name and without it. Check the direct links afterwards. I have no Android
phone: do not ask me to try an APK.
```
