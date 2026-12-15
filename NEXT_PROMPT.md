# NEXT_PROMPT: SBTalker

Written 2026-12-15. The prompt "audit the Android repositories, note the Android bugs
already fixed in markdown, push the notes to every repository with an Android voice,
move TTS Tester into its own repository, and note that the owner's OneDrive folder is
never synced" is finished.

## Where we are

SBTalker 1.1.1 is still the latest full release; no engine code changed in this prompt:
https://github.com/joshknnd1982/sbtalker-c89/releases/tag/v1.1.1
Direct link that always gives the newest APK:
https://github.com/joshknnd1982/sbtalker-c89/releases/latest/download/sbtalker.apk

Working copy on this PC: `C:\Users\joshk\OneDrive\dev\sapivoice\sbtalker-c89`. The four
engine repositories and tts-tester-android are all cloned in
`C:\Users\joshk\OneDrive\dev\sapivoice`.

## What this prompt did

- `ANDROID_FIXED_BUGS.md`: every Android bug already fixed in the four engines (Echo
  GPPC, Infovox 230 Reborn, Keynote Gold, SBTalker), with symptom, cause, fix, where
  and check: volume and silence, missing languages and voices, freezing and hanging,
  lock screen and crashes, build and release, TTS Tester. Written from an audit of the
  four repositories (commits, AUDIT, CHANGELOG, DECISIONS, NEXT_PROMPT, the Java code);
  each named fix was checked to be in the code. The same file is in all four engine
  repositories; the master copy is in infovox-230-reborn.
- `ONEDRIVE_NOT_SYNCED.md`: the owner's folder `C:\Users\joshk\OneDrive\dev` is a
  plain local folder, never synced; OneDrive is disabled on his computers. GitHub is
  the only copy off the PC. The same file is in all five repositories.
- `AGENTS.md` and `CLAUDE.md`: Claude Code now loads both notes by itself in this
  repository; other agents are told to read them first.
- TTS Tester moved from echogppc-android to its own repository, https://github.com/joshknnd1982/tts-tester-android,
  with the history of its files, and was released there as 1.0.0 (the same APK file,
  byte for byte, as in echogppc-android).

## What was run, and what was not

- Run: the shared Java files of Infovox, Keynote and SBTalker compared (the same, but
  for line ends); the fixes of the audit of 2026-12-14 found in the code; in
  tts-tester-android its build, its new `test/apk_check.sh` (also on the released
  APK, and on a damaged copy, which it failed as it should), the release tool's
  changelog check and release check, and both download links compared by SHA-256.
- Not run: no engine code changed, so no engine APK was rebuilt and no ARM check or
  desktop test of the engines was run. Nothing ran on a phone.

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
