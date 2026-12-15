# NEXT_PROMPT: SBTalker for Android

Written: 2026-12-14 21:58 EST. The prompt "a friend lost speech with his screen reader on Android
13: audit the four Android engines, keep the volume high, add a debug log, fix the
bugs, rebuild every APK, commit, push and release" is finished for all four:
SBTalker 1.1.1 here, and Echo GPPC for Android 1.0.1, Infovox 230 Reborn 1.0.1, Keynote Gold 1.1.1 in their own repositories.

## Where we are

SBTalker 1.1.1 is a full release and the repository's Latest release:
https://github.com/joshknnd1982/sbtalker-c89/releases/tag/v1.1.1

The new APK: `sbtalker-1.1.1.apk`, also as `sbtalker.apk`. Direct link that always gives the newest:
https://github.com/joshknnd1982/sbtalker-c89/releases/latest/download/sbtalker.apk

Working copy on this PC: `C:\Users\joshk\OneDrive\dev\sapivoice\sbtalker-c89`.

SBTalker's own notes: the NVDA add-on is unchanged (1.0.0); the release re-uploads it
under both names. Still possible later: 22,050 Hz if a phone has trouble with 8,475 Hz
(`DECISIONS.md` item 6); the tempo for the NVDA add-on; Android's pitch without a
change of speed.

## What this prompt did

The friend's phone could not be examined, and the last version kept no log, so the
exact cause of the silence is not known. At the default settings every engine is
loud. The audit (`AUDIT.md`) found faults that can leave a screen reader silent, and
fixed them in all four engines:

1. The volume can no longer be set to silence: at least 50 (Echo: Textalker volume
   at least 10, Loudness at least 50; SBTalker also engine volume steps 3 to 9). A
   lower stored value is held at the lowest. The volume is set when the engine loads.
2. A request in a language the engine lacks is spoken, not refused (it was refused
   with no answer to Android in Infovox, Keynote and SBTalker).
3. Every request ends with sound or with an error the asking app is told about; a
   fault in the Java code no longer ends the app.
4. A watchdog stops a request that gives no sound for 10 seconds.
5. Infovox, Keynote and SBTalker can now start on the lock screen after a restart
   (direct-boot aware, settings in device-protected storage), as Echo already could.
6. If the engine cannot load, the screen says so instead of crashing; Android's
   voice check reports the voice as unusable.
7. Android 15: the settings screen no longer goes under the status bar.
8. A debug log (rule 0.15): on by default, two files of at most 256 KB, never the
   spoken words, never sent by itself; "Send the debug log", "Save the debug log to
   a file", "Clear the debug log" in the app. It starts with a report of the phone
   (Android version, model, processor, every volume including accessibility, default
   engine, screen reader, settings, the last reasons the app ended) and a silent
   self-test of the engine; then one line per request. Mirrored to logcat, tag
   SpeechEngine.

Versions: Echo 1.0.1 (code 3), Infovox 1.0.1 (code 2), Keynote 1.1.1 (code 3),
SBTalker 1.1.1 (code 2). All signed with `C:\Users\joshk\tools\keys\android-test.keystore`
(certificate SHA-256 6d85d2cd...a36b07c, the same as every earlier release), so they
install over the old versions as updates.

## What was run, and what it showed

All on this PC (Windows, Git Bash, JDK 17, Zig as the C compiler):

- Desktop tests of each app's real Java code with its engine, compiled also against
  Android 15's own classes: Infovox 367 checks, Keynote 219, SBTalker 195, Echo 141;
  0 failed. New tests: loudness at the defaults (peak at least half of full scale),
  the volume floors, a stored volume of 0 still heard, the self-test, the watchdog
  (fires once on a stuck request, never on one that gives sound or waits for
  Android), the debug log (start and end lines, one line per request, no spoken
  words, rotation at 256 KB, read, clear), an unknown language spoken.
- Echo `sh build_all.sh`: everything passed (pc_compare 606 cases, desktop test,
  apk_check, ARM check 184 lines in all four programs).
- ARM check, all four programs each (64-bit and 32-bit ARM, from the sources and
  from the APK's object files), every test sentence the same as on the PC, to the
  sample: Infovox 120 sentences, Keynote 66, SBTalker 16 (Echo's is above). The
  Keynote and SBTalker runs ended after the releases were published (Keynote takes
  about 20 minutes per run). For all four engines the native libraries and data
  files in the new APK are byte for byte those of the last release: only Java code
  changed.
- Android API check: every call of an Android class, method or field newer than
  Android 5.0 (API 21) in the compiled code of each app was listed against the SDK's
  api-versions.xml; each one is behind a check of the Android version (API 23, 24,
  26, 30). So nothing calls what an older Android lacks.
- Each APK with the SDK's tools: signature schemes 1, 2 and 3 with the owner's key
  (the same certificate as every earlier release), Android 5.0 to 15, libraries for
  arm64-v8a and armeabi-v7a, zip and 16 KB alignment, the service marked
  direct-boot aware, no permissions.
- After publishing: every file of the four releases downloaded through its versioned
  link and its `latest/download` link and compared with the checksums: all match.
  `release_notes.py --verify-release` passes for Echo and SBTalker.

SHA-256 of the new APKs:

- `echogppc-1.0.1.apk` 8d091996bea8e25405126ffacd8550f1166529da3d005f8c1d785ad2dcde3040
- `infovox-230-reborn-1.0.1.apk` b62b3f64ea78ae32a1b2025fb8a8ac6dd064371de8396cb0a2604314fdfbbf4f
- `keynote-gold-1.1.1.apk` 18ece21f19ece5959cf37d91948b458269b3d466ea23c69ebce4bfb292fdcdf8
- `sbtalker-1.1.1.apk` df26e67374df2b2ddcee09c6d7cc650b02580d5809ca534c40ddc05f33eb914d

## What was not run

- Nothing ran on a phone or in an Android emulator (no phone; the emulator needs the
  Windows Hypervisor Platform, which needs administrator rights and a restart).
- The Windows installers and NVDA add-ons were not rebuilt or run; they did not
  change.

## Decisions made

- The volume floor is 50 percent (Echo: its own steps), not higher, so that a user
  can still make the engine quieter than the other sounds; the phone's volume keys do
  the rest.
- The debug log is on by default (rule 0.15) and holds no spoken words, so that it
  can be sent without showing what the user read.
- The shared code was fixed once in the master copy (Infovox) and copied, so the
  three engines stay the same; Echo got the same fixes in its own files.

## Needs the owner

1. Ask the friend to install the new APK over the old one, make the engine the voice
   again, and, if speech stops, open the engine's app, choose "Send the debug log" and
   send it to you. Paste it into the next prompt.
2. If his phone is silent and he cannot reach the settings: a sighted helper can set
   Settings, Accessibility, Text-to-speech output, Preferred engine back to Google's
   engine, or uninstall the engine's app.

## Next step

Read the friend's debug log, find the cause, fix it, release the next version.
Model: the strongest available. Effort: high (a report from a phone nobody here can
touch).

## Prompt for the next session

```text
Work on the Android speech engines in C:\Users\joshk\OneDrive\dev\sapivoice:
echogppc-android, infovox-230-reborn, keynote-gold-c89 and sbtalker-c89 (GitHub
joshknnd1982/<name>). Read each one's NEXT_PROMPT.md, CHANGELOG.md and Android README
first, and the rules in C:\Users\joshk\OneDrive\dev\AGENTS.md and its parts.
Here is the debug log a tester sent from his phone (Settings of the engine's app,
"Send the debug log"):

(paste the log here, and say which engine and which phone)

Find the cause of the fault and fix it in every engine it touches. The shared Java
code of Infovox, Keynote and SBTalker is edited in infovox-230-reborn/android and
copied to the other two; Echo has its own copy in package
io.github.joshknnd1982.echogppc. Run each desktop test (android/test/run_desktop.sh,
with Zig as the C compiler), the ARM checks, and Echo's sh build_all.sh. Sign every
APK with C:\Users\joshk\tools\keys\android-test.keystore; never delete or commit
it. Raise VERSION and VERSION_CODE in android/app.conf, add the change to
CHANGELOG.md with "How to test", commit and push, and publish a full release (not a
pre-release) with SHA256SUMS.txt and every file twice: with the version in its name
and without it, re-uploading the unchanged files of the last release. Check the
direct links afterwards. I have no Android phone: do not ask me to try an APK.
```
