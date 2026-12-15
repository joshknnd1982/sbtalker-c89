# SBTalker for Android

An Android text-to-speech engine with the voice of SmoothTalker 3.5, the Sound
Blaster's `SBTALKER` (Dr. Sbaitso). Android can use it as the voice of the phone
(TalkBack and every app that speaks), and it can be installed from the APK file
without a store.

- One APK for 64-bit ARM (arm64-v8a) and 32-bit ARM (armeabi-v7a), Android 5.0 and
  later. Everything is in the app: it needs no network and asks for no permission.
- One voice, American English, the original's sound to the sample at normal tempo.
- Android's speech rate, and the rate of a screen reader, go from a quarter of the
  normal speed to six times it, with the pitch kept.
- Settings: speed (the engine's ten steps), pitch (its ten steps), volume, engine
  volume, treble tone, say a lone letter by its name, allow embedded commands.
- Words are reported to Android as they are spoken (Android 8 and later), so apps
  can follow the speech.

## State

The APK is built: `sbtalker-1.1.1.apk` in the 1.1.1 release on GitHub. The app is
tested on a desktop computer, and the engine code that is in the APK on emulated 64-bit
and 32-bit ARM processors (see Test). **Nothing has run on a phone yet.**

## Files

| File | What it is |
| --- | --- |
| `app.conf` | name, package, version, the engine's C sources |
| `build_apk.sh` | builds the APK with the SDK's own tools, no Gradle |
| `AndroidManifest.xml`, `res/` | the app's description for Android |
| `jni/tts_jni.c` | the driver (`driver/sbtdrv.h`) as Java methods |
| `java/.../NativeEngine.java` | those Java methods |
| `java/.../Engine.java` | what the app needs from an engine, and helpers |
| `java/.../EngineImpl.java` | this engine: the voice, the settings, speaking |
| `java/.../TtsService.java` | the Android speech service |
| `java/.../SettingsActivity.java` | the settings screen |
| `java/.../CheckVoiceData.java`, `GetSampleText.java` | answers for Android's settings |
| `test/run_desktop.sh`, `DesktopTest.java`, `fakeandroid/` | the desktop test and its stand-ins for Android |
| `test/arm_check.sh`, `arm_check.c`, `armrun.py` | the engine on emulated ARM processors |

The app is the one of Keynote Gold (`keynote-gold-c89`) and Infovox 230 Reborn
(`infovox-230-reborn`). `app.conf`, `EngineImpl.java`, `DesktopTest.java` and this file
are SBTalker's own; `tts_jni.c` and `arm_check.c` have SBTalker's lines added
(`ENGINE_SBT`); every other file is the same as there, comments included.

The engine reaches the app through `driver/sbtdrv.c`, which prepares the text for the
engine (see `AUDIT.md`) and uses `nvda/dll/sbtdll.c`, the code the NVDA add-on uses.

## Build

Needs a JDK (17 or later) and the Android SDK with a platform, build-tools and the NDK:

```
sdkmanager "platforms;android-35" "build-tools;35.0.0" "ndk;27.3.13750724"
```

```
ANDROID_HOME=/path/to/android-sdk JAVA_HOME=/path/to/jdk sh android/build_apk.sh
```

The result is `build/android/sbtalker-<version>.apk`. The build takes a few seconds.
The script signs the APK with the key named by `KEYSTORE` (default: the Android debug
key, made on first use). Keep that key file: an update must be signed with the same
key as the installed app. The released APK is signed with a test key that the owner
keeps; it is not in the repository. Built with JDK 17, platform 35, build-tools 35.0.0
and NDK 27.3.13750724.

## Test

```
JAVA_HOME=/path/to/jdk sh android/test/run_desktop.sh
```

This runs the app's real Java code, the real native layer and the real engine in a
desktop Java. Android's own classes are replaced by small stand-ins; the callback
that takes the audio follows the rules of Android's. It checks: the voice and how
Android's locales map to it, the sample sentence, word reports and their places in
the audio (also in texts longer than the engine's 255 characters), stop from another
thread, the time to the first audio, every setting, Android's rate and pitch, lone
letters, engine commands, accented and other characters, block sizes, and requests for
languages the engine lacks. The engine repeats itself to the sample, so audio is
compared byte for byte. Last run: 178 checks, 0 failures. On the PC the first audio
came 0.04 ms after the request (median), and a stop made the speaking call return
within 1.6 ms.

`CC` must name a C compiler for the computer (default `gcc`). With `ANDROID_JAR` set
to an `android.jar`, the whole app is also compiled against Android's real classes.

```
ZIG=/path/to/zig ANDROID_HOME=/path/to/android-sdk sh android/test/arm_check.sh
```

This shows that the engine computes the same on ARM as on a PC. It makes test programs
for 64-bit ARM and for 32-bit ARM in two ways and runs them on an emulated processor
(Python with the `unicorn` package, `pip install unicorn`; `armrun.py` plays the part
of Linux for the program):

- With the Zig compiler (which, like Android's, is clang), from the engine's sources,
  with the flags of `build_apk.sh`, as Linux programs.
- From the object files that `build_apk.sh` left when it made the APK, linked with
  Android's own C library by the NDK. This is the very code that is in the APK.

16 utterances are spoken: several speeds, pitches, volumes, both tones, tempos from 25
to 600, output rates of 16,000 to 44,100 Hz, with and without engine commands, marks,
a silence and lone letters. Last run: in all four programs, all 16 have the same number
of samples and the same checksum as on the PC. It takes less than a minute.

The released APK was also looked at with the SDK's tools: its manifest, its signature
(schemes 1, 2 and 3), its zip alignment, and its two libraries (aligned for 16 KB
memory pages, nothing exported but `JNI_OnLoad`).

What these cannot show: that the APK installs, that Android lists the engine, how it
sounds on a phone's speaker and how fast a phone is. The native layer
(`jni/tts_jni.c`) has run on the PC only. Those need a phone.

## How it answers fast

- The engine makes each sample as it goes; nothing waits for a whole sentence. Android
  calls the service on one thread, one request at a time, and the audio goes to
  Android in blocks of at most 2,048 samples (242 ms of sound) as the engine makes
  them. On the PC the first block is ready in well under a millisecond.
- Stop only raises the engine's stop flag from Android's thread. The engine checks it
  at every sample.
- The silence before the first sound is cut, and the silence after the last sound is
  60 ms.
- The voice reports very low latency to Android and needs nothing loaded: the engine's
  tables are in the program.

## Never silent

A screen reader that uses this engine must never be left without a voice:

- The volume cannot be set below 50 (the default is 100, full); quieter speech is for
  the phone's own volume keys. The engine gets its volume when it loads.
- A request in a language the engine does not have is spoken with the voice in use.
- Every request ends with sound or with an error the asking app is told about, so a
  screen reader can change to another voice. A fault in the app's code is caught and
  written to the debug log; it does not end the app.
- A request that gives no sound for 10 seconds is stopped (a watchdog).
- The service can start before the phone is unlocked after a restart (Android 7 and
  later): its settings are in the storage that is readable then, so the lock screen
  has speech.

## Debug log

The app keeps a log of what the engine does, so that a fault on a phone nobody here
can touch can still be found. It is on from the start. It holds the phone's make,
model, Android version and processor, the volume of each sound stream, which engine is
the phone's voice and which screen reader is on, the settings, why the app last ended
(Android 11 and later), a silent self-test of the engine at start (how loud a test
word came out), and one line for each request: how many characters, which app asked,
language, voice, rate, pitch, time to the first sound, length of the sound, and how it
ended. It never holds the words that were spoken, and no password, key or account. It
is two files of at most 256 KB each in the app's own storage (`files/debug` in the
storage that is readable before the first unlock), and it never leaves the phone by
itself. The same lines go to logcat under the tag `SpeechEngine`.

At the end of the app's screen, under "Debug log": "Keep a debug log" (on or off),
"Send the debug log" (to an e-mail or chat app, with a report of the phone), "Save the
debug log to a file", "Clear the debug log". Code: `DebugLog.java` (the log),
`PhoneInfo.java` (the report), `Watchdog.java`.

## Test steps for a phone

For the person who tries the APK:

1. Copy the APK file to the phone and open it. Android asks whether to allow installing
   from this source; allow it, then install.
2. Open the app "SBTalker". Choose "Speak a test sentence". You should hear "Hello, I
   am SBTalker" in the old Sound Blaster voice.
3. Choose "Android's text-to-speech settings". Set the preferred engine to SBTalker.
   Play the example there.
4. If you use TalkBack: it now speaks with this voice. Move around, type, read a long
   text, and move by character. Interrupt it often. Try TalkBack's speech rate at its
   fastest.
5. Back in the app, change Speed, Pitch and Treble tone, and speak the test sentence
   again.

Please report: the phone's make and model, the Android version, whether it installed,
whether the test sentence spoke, whether TalkBack spoke with it, whether speech
starts and stops at once or lags, whether the sound is clean or crackles, any crash or
silence.

If speech stops, or the engine is silent, too quiet or wrong: open the app, go to
"Debug log" at the end, choose "Send the debug log", and send it to Josh with the
report. It holds no words that were spoken.
