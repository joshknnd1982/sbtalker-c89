# NEXT_PROMPT: SBTalker

Written 2026-12-15, afternoon. The prompt about Infovox 230 Reborn ("infovox230 is not
speaking on a friend's Samsung Galaxy A15 with Android 16; fix it, make it speak on
many Android versions and on the lock screen, release a new APK") is finished. It
touched this repository only through the files the engines share.

## Where we are

SBTalker 1.1.2 (version code 3) is still the latest full release:
https://github.com/joshknnd1982/sbtalker-c89/releases/tag/v1.1.2
Direct link to this version's APK:
https://github.com/joshknnd1982/sbtalker-c89/releases/download/v1.1.2/sbtalker-1.1.2.apk
Direct link that always gives the newest APK:
https://github.com/joshknnd1982/sbtalker-c89/releases/latest/download/sbtalker.apk

Working copy on this PC: `C:\Users\joshk\OneDrive\dev\sapivoice\sbtalker-c89`. The four
engine repositories and tts-tester-android are all cloned in
`C:\Users\joshk\OneDrive\dev\sapivoice`. Infovox 230 Reborn 1.0.3 was released on
2026-12-15: https://github.com/joshknnd1982/infovox-230-reborn/releases/tag/v1.0.3

## What this prompt did

- Infovox was silent on every phone: aapt2 on Windows stored its language files in the
  APK as `assets/ivx22\amrules.ivx`, with a backslash, and Android could not find them
  (`ANDROID_FIXED_BUGS.md`, A6). Fixed in Infovox 1.0.3. This engine packs no such
  files, so its released APK was not hit and was not released again.
- `android/build_apk.sh`, `android/AndroidManifest.xml`, `android/test/run_desktop.sh` and `android/test/fakeandroid/android/content/res/AssetManager.java` are the shared copies from infovox-230-reborn again; SBTalker's own `android/test/DesktopTest.java` takes `apk=` too; `ANDROID_FIXED_BUGS.md` has the new entry A6.
- What the shared changes do: the build adds packed files with `jar` and stops when a
  name in the APK has a backslash or a packed file is missing; the desktop test can
  read the app's files from a built APK (`APK=...`), as a phone does; the two
  activities that answer Android's speech settings are direct-boot aware. The next
  build of this engine carries them; no player can notice them here, so the changelog
  has no item.

## What was run, and what was not

- Desktop test: 204 checks, 0 failures (the whole app compiled against Android 15's own classes). A trial build into `build/android-check` (not released) passed the new name check: 9 files.
- Not run: nothing ran on a phone or in an Android emulator.

## Owner-needed items

None.

## Next step

Nothing is waiting in this repository. If a tester reports a fault, follow the prompt
below. Model: the strongest available for a phone report; effort high.

## Prompt for the next session

```text
Work on the Android speech engines in C:\Users\joshk\OneDrive\dev\sapivoice:
echogppc-android, infovox-230-reborn, keynote-gold-c89 and sbtalker-c89 (GitHub
joshknnd1982/<name>). Read each one's AGENTS.md, ANDROID_FIXED_BUGS.md,
NEXT_PROMPT.md, CHANGELOG.md and Android README first, and the rules in
C:\Users\joshk\OneDrive\dev\AGENTS.md and its parts.
A tester reported this about SBTalker (paste the report and the debug log from the
engine's app, "Send the debug log", and say which phone and Android version):

Find the cause and fix it in every engine it touches, without bringing back any bug
in ANDROID_FIXED_BUGS.md. Run the desktop test (also with APK= the built APK), the ARM
check and the APK checks as ANDROID_FIXED_BUGS.md E4 says. Sign every APK with
C:\Users\joshk\tools\keys\android-test.keystore; never delete or commit it. Raise
VERSION and VERSION_CODE in android/app.conf, add the change to CHANGELOG.md with "How
to test", commit and push, and publish a full release (not a pre-release) with
SHA256SUMS.txt and every file twice: with the version in its name and without it.
Check the direct links afterwards. I have no Android phone: do not ask me to try an APK.
```
