# Decisions

## 2026-12-14: SBTalker for Android

The owner asked for SBTalker as an Android system voice, for 32-bit and 64-bit ARM
phones, with low latency for screen readers such as TalkBack, compiled and published
as a full release. These are the choices made, and why.

1. **This repository, not a new one.** The app is the engine's third front end after
   the command line tool and the NVDA add-on, as Keynote Gold and Infovox 230 Reborn
   keep their Android apps in `android/` of the engine's repository. The release is
   `v1.1.0` here.
2. **The shared Android app of the other engines.** `android/` is the app of
   keynote-gold-c89 and infovox-230-reborn: no Gradle, the SDK's own tools, one APK
   for arm64-v8a and armeabi-v7a, Android 5.0 (API 21) and later, 16 KB page
   alignment. Only `app.conf`, `EngineImpl.java`, `test/DesktopTest.java` and this
   engine's lines in `jni/tts_jni.c` and `test/arm_check.c` are SBTalker's own. The
   shared files are copied unchanged, comments included, so that they can be compared
   with the other repositories byte for byte.
3. **A driver with the interface of the other engines' drivers.** `driver/sbtdrv.c`
   has the same calls as `kgdrv` and `ivxdrv` (open, config, begin, set, text, mark,
   silence, end, abort), so the shared native layer needed only a few lines. It is
   built on `nvda/dll/sbtdll.c`, which the NVDA add-on has used since 1.0.0 for
   splitting text into the engine's 255-character pieces, index marks, trimming and
   resampling, so that code is not written twice.
4. **Android's speech rate is the new tempo, not the speed step.** The engine's ten
   speed steps reach only 1.42 times the normal speed. The tempo extension reaches six
   times, keeps the pitch, and at 100 gives exactly the original sound. The speed step
   stays a setting of its own, and Android's rate works on top of it.
5. **Android's pitch moves the pitch step.** One step is about 10 percent, so Android's
   pitch (100 normal) moves the chosen step by the logarithm of the ratio to base 1.1,
   held to 0..9. A pitch between about 96 and 104 is the chosen step.
6. **The engine's own sample rate, 8,475 Hz.** Android accepts it and converts it, so
   the sound is the original's samples. The shared service asks the engine for one
   fixed rate, so a choice of rate would need a change to the shared code. If friends
   report silence or garbled sound on some phone, version 1.1.1 can give 22,050 Hz
   instead (the driver already can: `SBTD_CFG_SAMPLE_RATE`).
7. **60 ms of silence after each utterance, none before.** As in the other engines:
   speech starts at once, and a screen reader's next utterance follows quickly.
8. **A lone letter is said by its name, by default.** A screen reader moving by
   character otherwise hears "uh" for "a". A setting turns it off.
9. **Engine commands are read as text, by default.** Otherwise any web page or message
   could change the voice of a screen reader user. A setting allows them.
10. **No exception dictionary on Android.** The NVDA add-on has none either; it can
    come later if users ask.
11. **The NVDA add-on is not rebuilt.** `sbtdll.c` got one new function (`sbd_set_tempo`,
    version 0x0101) that the NVDA driver does not use. The committed DLLs and add-on
    1.0.0 stay as they are. The release offers add-on 1.0.0 again, under its own name
    and under `sbtalker.nvda-addon`.
12. **Version 1.1.0, version code 1.** A new feature (Android) on top of 1.0.0. The
    owner's rule makes every release of the speech engines a full release, and every
    file is uploaded also under a name without the version, for the README's links.
13. **The APK is signed with the owner's test key** (the same key as Keynote Gold and
    Infovox 230 Reborn), which is not in the repository.
14. **`.github/README.md` and `sbtalk.wav` are removed.** The first hid the full README
    on GitHub's front page; the second was an empty WAV file left over from a test.
15. **Volume floors (1.1.1).** A friend lost all speech with a screen reader after
    installing the engines. The Volume setting now goes from 50 to 100 (it went to 0,
    which is silent), and Engine volume offers the steps 3 to 9 (0 to 2 are up to 15 dB
    below the normal step, hard to hear on a phone). A lower stored value is held at
    50, a stored step 0 to 2 counts as 5. The volume is set when the engine loads.
16. **The shared Android code got the same fixes as Infovox and Keynote (1.1.1):** a
    language the engine lacks is spoken, not refused; every request ends with sound or
    a reported error; a 10-second watchdog; direct boot for lock-screen speech; a safe
    screen when the engine cannot load; the Android 15 status-bar fix; a debug log on
    the phone (on by default, never the spoken words, never sent by itself).
17. **A hung engine ends the app (1.1.2).** If the engine still has a request 5
    seconds after the watchdog's stop, the request is answered with an error and the
    app's process ends, so Android starts it again: one request that never comes back
    would otherwise block every later one, and the phone would stay silent. The stop
    runs on a thread of its own, so a stop that waits cannot delay this. The same in
    all four Android voices (`ANDROID_FIXED_BUGS.md`, C10).
