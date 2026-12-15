# Changelog

What changed in each version of SBTalker. The newest version is at the top.

## 1.1.2 (2026-12-15, release)

A second audit checked every Android bug fixed so far (the list is in
`ANDROID_FIXED_BUGS.md`) in all four voices of this family: Echo GPPC, Infovox 230
Reborn, Keynote Gold and SBTalker. One gap was left that could still keep a phone
silent. It is fixed here and in the other three voices. This version also has a higher
build number (version code 3), so Android installs it as an update.

What was run: the app's code with the engine in a desktop Java on this PC (204 checks,
0 failed, the whole app compiled against Android 15's own classes), the engine code of
the APK on emulated 64-bit and 32-bit ARM processors (its native libraries are byte
for byte those of 1.1.1, and the test ran again: all 16 test sentences the same as on
the PC to the sample in all four test programs), and the checks of the finished APK
(signature with the same key as the last version, Android 5.0 and later, libraries for
arm64-v8a and armeabi-v7a, version 1.1.2 and version code 3). Every Android call newer
than Android 5.0 is still behind a check of the Android version. Nothing ran on a
phone or in an Android emulator.

Only the Android app changed. The NVDA add-on in this release is 1.0.0, unchanged.

### A hung engine can no longer keep the phone silent
Since 1.1.1 a watchdog stops a request that has given no sound for 10 seconds. But it
could only ask the engine to stop. Had the engine's code been caught in a loop that
never looks at its stop flag, the request would never have ended, and every later
request would have waited behind it: the screen reader would have stayed silent until
the phone restarted. Now, if the engine still has the request 5 seconds after the
stop, the request ends with an error, so the screen reader knows and can go on; the
debug log gets a line that starts with WATCHDOG; and the app ends itself. Android
starts it again for the next request, so speech comes back by itself after about 15
seconds. No such hang is known; this is a safety net.

How to test: nothing to do on purpose. If speech ever stops and comes back after about
15 seconds, send the debug log and look in it for "WATCHDOG: the engine still has the
request".

### A higher build number, so Android installs it as an update
SBTalker 1.1.2 has version code 3 (1.1.1 had 2). Android installs it over 1.1.1 as an
update and keeps your settings.

How to test: download the APK and open it with 1.1.1 installed. Android offers to
update the app, not to install a new one, and says nothing about a different
signature. Afterwards your settings are the same, and Settings, Apps, SBTalker shows
version 1.1.2.

## 1.1.1 (2026-12-14, release)

A friend installed the engines on an Android 13 phone and lost all speech with his
screen reader. Nothing here can show what happened on that phone: there is no phone to
try it on, and the last version kept no log. At the default settings all four voices
are loud (checked on a PC), so the volume alone does not explain it. But the audit
found several faults that could leave a screen reader silent, and they are fixed here.
This version also keeps a debug log on the phone, so the next report can show what the
engine did.

What was run: the app's code with the engine in a desktop Java on this PC (195
checks, 0 failed, the whole app compiled against Android 15's own classes), the engine
code of the APK on emulated 64-bit and 32-bit ARM processors (its native libraries are byte for byte those of 1.1.0 which passed this test with 16 test sentences in all four test programs), and the checks of
the finished APK (signature with the same key as the last version, Android 5.0 and
later, libraries for arm64-v8a and armeabi-v7a, 16 KB pages). Nothing ran on a phone
or in an Android emulator.

Only the Android app changed. The NVDA add-on in this release is 1.0.0, unchanged.

### The volume can no longer be set so low that the voice is silent
In the last version the Volume setting went down to 0, and at 0 the engine made no
sound, so a screen reader that used it went silent with it. The lowest volume is now
50; the default stays 100, which is full. A lower volume saved by the last version is
spoken at 50. To make speech quieter, use the phone's own volume keys. The Engine volume steps 0 to 2 are gone too: on a
phone's speaker they are hard to hear (step 0 is 15 dB below the normal step). A
saved step from 0 to 2 is spoken at 5, the normal step. The
engine also gets its volume when it loads, before the first sound.

How to test: open the app "SBTalker", find Volume and open it: the lowest choice is 50.
Choose 50, then "Speak a test sentence": it is quieter but clear. Set it back to 100.
Then open Engine volume: the choices go from 3 to 9, and 5 is the engine's normal.

### A language the engine does not have is spoken, not refused
When an app asked for a language that SBTalker does not have, the last version refused
the request in a way that gave the asking app no proper answer, so a screen reader
could wait for it in silence. Now the request is spoken with the voice in use. Echo
GPPC already did this.

How to test: with SBTalker as the phone's voice, open a web page in a language it does
not have (for example German or Japanese) and let TalkBack read it. You hear SBTalker read it as well as it
can, and TalkBack keeps speaking afterwards.

### The screen reader is always told when speech fails
Every request now ends with sound or with an error that the asking app is told
about, so that a screen reader can change to another voice. In the last version some
failures ended a request with no answer at all, and a fault in the app's own code
ended the app. Such a fault is now written to the debug log instead.

How to test: nothing to do on purpose. Use the phone with TalkBack for some minutes.
If the voice ever stops, send the debug log (see below): an ERROR line says why.

### A stuck engine is stopped after 10 seconds
If the engine works for 10 seconds on one request without giving any sound, it is
stopped and the screen reader is told, so that the phone is not left silent. This
should never happen; if it does, the debug log has a line that starts with WATCHDOG.

How to test: nothing to do on purpose. If speech ever stops, look for WATCHDOG in the
debug log.

### Speech on the lock screen after a restart
From Android 7, an app's normal storage stays locked after a restart until the phone
is unlocked the first time. The last version kept its settings there, so Android
could not start it on the lock screen, and a screen reader that used it had no voice
there. The engine now keeps its settings in the storage that can be read before the
first unlock. Settings of the last version move there by themselves.

How to test: make SBTalker the preferred engine, turn on TalkBack and restart the
phone. Before you unlock it, TalkBack speaks the lock screen with SBTalker. Then unlock:
your settings are as you left them.

### If the engine cannot load, the app says so
If the engine could not load on a phone, the last version's screen closed with an
error. Now the app opens and says "The engine did not load on this phone", with the
debug log under it, and Android is told that the voice cannot be used.

How to test: nothing to do on a phone where it works. If the app ever shows that
message, send the debug log.

### The settings screen on Android 15
On Android 15 the settings screen began under the status bar, so its top was hidden.
Now it begins below the status bar.

How to test: on Android 15, open the app. With TalkBack, touch the top of the screen
under the status bar: you reach the app's title and its first item.

### A debug log, to find faults on a phone
The app now keeps a log of what the engine does. It is on from the start. It holds:
the phone's make, model and Android version, its processor, the volume of each sound
(accessibility, media, ring and the others), which engine is the phone's voice and
which screen reader is on, the app's settings, why the app ended the last times
(Android 11 and later), how loud a test word came out when the engine started, and one
line for each thing spoken: how many characters, which app asked, language, voice,
rate, pitch, how long until the first sound, how long the sound was, and how it
ended. It never holds the words that were spoken. It takes at most about 512 KB (two
files of 256 KB) and never leaves the phone by itself. The same lines also go to
Android's own log under the tag SpeechEngine.

At the end of the app's screen, under "Debug log": "Keep a debug log" turns it on and
off; "Send the debug log" shares it, with a report of the phone, to an e-mail or chat
app you choose; "Save the debug log to a file" writes it to a text file you choose;
"Clear the debug log" empties it.

How to test: open the app and go to "Debug log" at the end. "Keep a debug log" is
checked. Make SBTalker the phone's voice and use TalkBack for a minute. Back in the app,
choose "Send the debug log" and send it to yourself by e-mail. It starts with a report
of the phone and has a line that starts with "speak #" for each thing said; none of
the words that were spoken are in it. Then try "Save the debug log to a file" and
"Clear the debug log".

### A silent self-test when the engine starts
When the engine starts, it speaks the word "Ready." into nothing (you do not hear it)
and writes into the debug log how long the sound was and how loud. So the log shows
whether the engine makes sound at all on that phone.

How to test: send the debug log. Near its start is a line "self-test with" that ends
with "peak ... dB below full scale" and not with "SILENT".

## 1.1.0 (2026-12-14, release)

### Android app

SBTalker is now also an Android text-to-speech engine: `sbtalker-1.1.0.apk`, one APK
for 64-bit ARM (arm64-v8a) and 32-bit ARM (armeabi-v7a) phones, Android 5.0 and later.
Android can use it as the voice of the whole phone, for TalkBack and every app that
speaks. One voice, American English. Settings: speed and pitch (the engine's ten steps
each), volume, engine volume, treble tone, say a lone letter by its name, allow
embedded commands. Words are reported to Android as they are spoken (Android 8 and
later). Built with JDK 17, SDK platform 35, build-tools 35.0.0 and NDK 27.3.13750724,
and signed with the owner's test key.

Nothing has run on a phone yet. It was tested on a PC: the app's Java code, its native
layer and the engine in a desktop Java (178 checks), and the engine code that is in the
APK on emulated 64-bit and 32-bit ARM processors (the same sound as on the PC, to the
sample).

How to test: install the APK on an Android phone (allow installing from this source
when Android asks), open "SBTalker" and choose "Speak a test sentence". Then choose
"Android's text-to-speech settings", make SBTalker the preferred engine, and use
TalkBack. The steps for friends are in `android/README.md`.

### Low latency for screen readers

Speech starts as soon as the engine makes its first samples, and a stop takes effect
at the next sample. The silence before the first sound is cut and the silence after
the last is 60 ms. On the PC the first audio reached the Android layer 0.04 ms after
the request (median) and a stop returned within 1.6 ms; the engine made speech about
12,000 times faster than it plays.

How to test: on a phone with TalkBack and SBTalker, swipe quickly through a list and
type fast: each item should start speaking at once and the one before should stop at
once. On a PC: `JAVA_HOME=/path/to/jdk sh android/test/run_desktop.sh` prints the
times.

### Tempo: faster and slower speech with the pitch kept

The engine's ten speed steps reach only 1.42 times the normal speed, too slow for many
screen reader users. A new call, `sbt_set_tempo` (25 to 600 percent), changes the speed
the way the engine itself does: it leaves out whole pitch periods, or plays them twice,
so the pitch stays. 200 is twice as fast, 600 almost six times. At 100, the default, the
output is exactly the original's. Android's speech rate uses it, on top of the chosen
speed step. `nvda/dll/sbtdll.c` has the new function `sbd_set_tempo` (DLL version
0x0101); the NVDA add-on does not use it yet.

How to test: on the phone, set Android's or TalkBack's speech rate to the fastest and
the slowest; the voice should get faster or slower without getting higher or lower.
On a PC: `make driver-test` (the check "tempo 200 halves the length"), and
`make selfcheck` shows the normal output unchanged.

### Text that a screen reader sends

The new driver of the Android app (`driver/sbtdrv.c`) prepares text for the engine:
a lone letter is said by its name, the way SmoothTalker spells ("a" was read as the
word "a"); engine commands such as `<<P9>>` are read as text unless the setting allows
them, so a web page cannot change the voice; accented letters become their base
letters and signs such as the euro or the degree sign become words (a character above
ASCII made the original silent for the whole phrase); runs of blanks no longer make
long pauses.

How to test: with TalkBack, move through a text by character: letters should be named.
Read a text with accents, such as "café": it should be spoken, not skipped. On a PC:
`make driver-test`.

### Audit and checks without the original program

`AUDIT.md` reports the audit of the engine made before the port: portability, speed
range, pitch steps, faults inherited from the original, threads, and what was done
about each. `make selfcheck` compares the library's results for the seven command
files in `test/data` (12,558 results) with SHA-256 sums recorded from version 1.0.0,
without `SBTALKER.EXE`. `make driver-test` runs the driver's 43 checks.
`android/test/arm_check.sh` runs the engine on emulated ARM processors.

How to test: `make selfcheck` and `make driver-test` should print only PASS lines and
"43 checks, 0 failed".

### The repository

The README starts with a Download section with direct links to the newest APK and
NVDA add-on. GitHub showed an old, short README (`.github/README.md`) on the front
page instead of the full one; it is removed. So is `sbtalk.wav`, an empty WAV file
left over from a test. New: this changelog, `DECISIONS.md`, `NEXT_PROMPT.md`,
`.gitignore`. The release holds each file also under a name without the version
(`sbtalker.apk`, `sbtalker.nvda-addon`), which the README's links use. The NVDA add-on
is still version 1.0.0, unchanged.

How to test: open the repository on GitHub: the front page shows the full README with
the Download section, and its links download the APK and the add-on.

## 1.0.0 (2026-12-14, release)

### NVDA add-on

The first release: SBTalker, a C89 reimplementation of SmoothTalker 3.5 (the Sound
Blaster's voice of Dr. Sbaitso), as an NVDA synthesizer add-on for 32-bit and 64-bit
NVDA 2023.1 to 2026.1. It supports indexing and say all, and offers rate, pitch,
volume, engine volume and treble.

How to test: open `sbtalker-1.0.0.nvda-addon` while NVDA runs, restart NVDA, and
choose SBTalker in NVDA's speech settings.
