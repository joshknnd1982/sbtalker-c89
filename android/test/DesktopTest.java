import android.content.res.AssetManager;
import android.os.Build;
import android.preference.PreferenceManager;
import android.speech.tts.SynthesisCallback;
import android.speech.tts.SynthesisRequest;
import android.speech.tts.TextToSpeech;
import android.speech.tts.Voice;

import io.github.joshknnd1982.tts.DebugLog;
import io.github.joshknnd1982.tts.Engine;
import io.github.joshknnd1982.tts.EngineImpl;
import io.github.joshknnd1982.tts.TtsService;
import io.github.joshknnd1982.tts.Watchdog;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.HashSet;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.Set;

/**
 * Tests of the Android code without a phone: the app's real Java classes, the real
 * native layer and the real engine, in a desktop Java, with stand-ins for Android's
 * own classes (fakeandroid/). Run it with android/test/run_desktop.sh.
 *
 * SBTalker's own copy. It follows the test of Infovox 230 Reborn and Keynote Gold
 * (one shared file there), with the checks of SBTalker's one voice and its settings.
 */
public class DesktopTest {
	static int checks, failures;
	static Engine engine;
	static int rate;
	static final Map<String, Object> stored = PreferenceManager.stored;
	static Service app;
	static final String LONG = "This is a long sentence that keeps the engine busy for quite a while. ";

	static void check(boolean ok, String what) {
		checks++;
		if (!ok) {
			failures++;
			System.out.println("FAIL: " + what);
		}
	}

	static int peak(byte[] audio) {
		int most = 0;
		for (int i = 0; i + 1 < audio.length; i += 2)
			most = Math.max(most, Math.abs((short) ((audio[i] & 0xff) | (audio[i + 1] << 8))));
		return most;
	}

	static String repeat(String s, int times) {
		StringBuilder out = new StringBuilder();
		for (int i = 0; i < times; i++)
			out.append(s);
		return out.toString();
	}

	static boolean near(int a, int b) {
		return Math.abs(a - b) <= Math.max(a, b) / 20;
	}

	/** What one call of Engine.speak gave. */
	static class Heard implements Engine.Output {
		final ByteArrayOutputStream audio = new ByteArrayOutputStream();
		final List<int[]> ranges = new ArrayList<int[]>(); // start, end, bytes of audio before it
		final long begun = System.nanoTime();
		long first;
		int stopAt = -1, result;

		@Override
		public boolean audio(byte[] data, int length) {
			if (first == 0)
				first = System.nanoTime();
			audio.write(data, 0, length);
			return stopAt >= 0 && audio.size() >= stopAt;
		}

		@Override
		public void range(int start, int end) {
			ranges.add(new int[] {start, end, audio.size()});
		}

		byte[] bytes() {
			return audio.toByteArray();
		}

		int size() {
			return audio.size();
		}

		long ms() {
			return size() * 500L / rate;
		}
	}

	static Engine.VoiceInfo voice(String name) {
		Engine.VoiceInfo v = Engine.byName(engine.voices(), name);
		if (v == null)
			throw new IllegalStateException("no voice " + name);
		return v;
	}

	static Heard speak(String text, String voiceName, int androidRate, int androidPitch, boolean ranges) {
		Heard h = new Heard();
		h.result = engine.speak(text, voice(voiceName), androidRate, androidPitch, ranges, TtsService.prefs(app), h);
		return h;
	}

	static Heard speak(String text) {
		return speak(text, "en-US", 100, 100, false);
	}

	/** Speak text with one setting changed, then put the setting back. */
	static Heard with(String key, Object value, String text) {
		stored.put(key, value);
		Heard h = speak(text);
		stored.remove(key);
		return h;
	}

	// ---- the engine through Engine and EngineImpl ---------------------------------------------

	static void testVoices() {
		List<Engine.VoiceInfo> voices = engine.voices();
		check(voices.size() == 1, "number of voices: " + voices.size());
		Engine.VoiceInfo v = voices.get(0);
		check("en-US".equals(v.name) && "English".equals(v.label) && Locale.US.equals(v.locale), "the voice: " + v.name + ", " + v.label);
		check("eng".equals(v.iso3Language) && "USA".equals(v.iso3Country), "three-letter codes " + v.iso3Language + " " + v.iso3Country);
		check("en-US".equals(Engine.find(voices, "eng", "USA", "").name), "eng-USA is the voice en-US");
		check("en-US".equals(Engine.find(voices, "en", "US", null).name), "two-letter codes work too");
		check(Engine.find(voices, "eng", "GBR", "").name.equals("en-US"), "English of another country is the one English voice");
		check(Engine.find(voices, "deu", "DEU", "") == null && Engine.find(voices, "", "", "") == null && Engine.find(voices, null, null, null) == null,
			"a language the engine lacks has no voice");
		check(Engine.available(voices, "eng", "USA", "") == 1 && Engine.available(voices, "eng", "", "") == 0
			&& Engine.available(voices, "eng", "GBR", "") == 0 && Engine.available(voices, "deu", "", "") == -2
			&& Engine.available(voices, null, null, null) == -2, "how well a locale is covered");
		Set<String> keys = new HashSet<String>();
		for (Engine.Setting s : engine.settings()) {
			keys.add(s.key);
			check(!s.title.isEmpty() && !s.help.isEmpty() && s.def != null, "setting " + s.key + " has a title, a help text and a first value");
			if (s.type == Engine.Setting.CHOICE)
				check(s.values.length == s.labels.length && Arrays.asList(s.values).contains(s.def), "setting " + s.key + ": its first value is one of its choices");
			if (s.type == Engine.Setting.NUMBER)
				check(Integer.parseInt(s.def) >= s.min && Integer.parseInt(s.def) <= s.max, "setting " + s.key + ": its first value is in range");
		}
		check(keys.size() == engine.settings().size(), "setting keys are unique");
		check(keys.equals(new HashSet<String>(Arrays.asList("speed", "pitch", "volume", "enginevolume", "treble", "letters", "commands"))),
			"the settings: " + keys);
		check(rate == 8475, "the engine's own sample rate: " + rate);
	}

	static void testSample() {
		Engine.VoiceInfo v = voice("en-US");
		Heard h = speak(engine.sampleText(v), v.name, 100, 100, true);
		check(h.result == 0 && h.ms() > 2000 && peak(h.bytes()) > 5000, "the sample sentence is spoken (" + h.ms() + " ms, result " + h.result + ")");
		check(h.ranges.size() >= 10, "its words are reported (" + h.ranges.size() + ")");
		byte[] a = h.bytes();
		int lead = 0;
		while (lead + 1 < a.length && a[lead] == 0 && a[lead + 1] == 0)
			lead += 2;
		check(lead / 2 < 50, "no silence before the first sound: " + lead / 2 + " samples");
	}

	static void testRanges() {
		String text = "The quick brown fox, they say, jumps over the lazy dog. It works!  Yes.";
		String[] words = {"The", "quick", "brown", "fox", "they", "say", "jumps", "over", "the", "lazy", "dog", "It", "works", "Yes"};
		Heard h = speak(text, "en-US", 100, 100, true);
		List<String> got = new ArrayList<String>();
		boolean rising = true;
		int last = -1;
		for (int[] r : h.ranges) {
			got.add(text.substring(r[0], r[1]));
			rising &= r[2] >= last;
			last = r[2];
		}
		check(got.equals(Arrays.asList(words)), "each word is reported once, in order: " + got);
		check(rising && h.ranges.get(0)[2] == 0 && last < h.size(), "at rising places in the audio, the first at the start, the last before the end");
		check(h.ranges.get(4)[2] > h.ranges.get(1)[2] && h.ranges.get(13)[2] > h.size() / 2, "words in the middle are reported in the middle");
		Heard plain = speak(text);
		check(plain.ranges.isEmpty(), "no words are reported when none are wanted");
		check(Arrays.equals(plain.bytes(), h.bytes()), "reporting words does not change the speech, to the sample: " + h.ms() + " ms with, " + plain.ms() + " ms without");
		Heard empty = speak("", "en-US", 100, 100, true);
		check(empty.result == 0 && empty.size() == 0, "no text: no audio, no error");
		Heard blank = speak("  \n ", "en-US", 100, 100, true);
		check(blank.result == 0 && blank.ranges.isEmpty(), "blanks only: no words");
		Heard signs = speak("... !!! --- 42 ...", "en-US", 100, 100, true);
		check(signs.result == 0 && signs.ranges.size() == 1 && signs.ranges.get(0)[0] == 12, "signs are not words, a number is");
		// more than the engine takes at once (255 characters): every word, in order
		String many = repeat("one two three four five six seven eight nine ten. ", 12);
		Heard m = speak(many, "en-US", 100, 100, true);
		boolean order = m.ranges.size() == 120;
		for (int i = 1; order && i < m.ranges.size(); i++)
			order = m.ranges.get(i)[0] > m.ranges.get(i - 1)[0] && m.ranges.get(i)[2] >= m.ranges.get(i - 1)[2];
		check(m.result == 0 && order && m.ms() > 20000, "a long text, in pieces: " + m.ranges.size() + " words in order, " + m.ms() + " ms");
	}

	static void testStop() throws Exception {
		final String text = repeat(LONG, 600);
		Heard whole = speak(repeat(LONG, 2));
		long worst = 0;
		int hits = 0;
		for (int i = 0; i < 20; i++) {
			final long[] stopped = {0};
			final int wait = 3 + i * 4;
			Thread stopper = new Thread() {
				@Override
				public void run() {
					try {
						Thread.sleep(wait);
					} catch (InterruptedException e) {
						return;
					}
					stopped[0] = System.nanoTime();
					engine.stop();
				}
			};
			stopper.start();
			Heard h = speak(text, "en-US", 100, 100, i % 2 == 0);
			long returned = System.nanoTime();
			stopper.join();
			// the engine is fast: a text it finished before the stop came is not stopped
			check(h.result == 1 || (h.result == 0 && stopped[0] > returned), "a stop from another thread ends the speech: result " + h.result);
			if (h.result == 1) {
				hits++;
				worst = Math.max(worst, returned - stopped[0]);
			}
			Heard after = speak(repeat(LONG, 2));
			check(after.result == 0 && Arrays.equals(after.bytes(), whole.bytes()), "speech after a stop is whole, to the sample");
		}
		check(hits >= 10 && worst < 100000000L, "speak returns soon after stop: worst " + worst / 1000000.0 + " ms, " + hits + " of 20 stopped");
		System.out.println("  speak returns after stop: worst " + Math.round(worst / 10000.0) / 100.0 + " ms (" + hits + " of 20 stopped while speaking)");
		Heard h = new Heard();
		h.stopAt = 4000;
		h.result = engine.speak(text, voice("en-US"), 100, 100, true, TtsService.prefs(app), h);
		check(h.result == 1 && h.size() >= 4000 && h.size() < 4000 + 16384, "the output can stop the speech: result " + h.result + ", " + h.size() + " bytes");
		engine.stop();
		engine.stop();
		Heard after = speak(repeat(LONG, 2));
		check(after.result == 0 && Arrays.equals(after.bytes(), whole.bytes()), "a stop with nothing speaking does not harm the next speech");
	}

	static void testLatency() {
		List<Long> times = new ArrayList<Long>();
		for (String text : new String[] {"a", "Hello.", repeat("The quick brown fox jumps over the lazy dog. ", 6)})
			for (int i = 0; i < 7; i++) {
				Heard h = new Heard();
				h.stopAt = 1;
				h.result = engine.speak(text, voice("en-US"), 100, 100, true, TtsService.prefs(app), h);
				times.add(h.first - h.begun);
			}
		java.util.Collections.sort(times);
		long worst = times.get(times.size() - 1);
		check(worst < 100000000L, "first audio soon after speak: worst " + worst / 1000000.0 + " ms");
		System.out.println("  first audio after speak: median " + Math.round(times.get(times.size() / 2) / 10000.0) / 100.0 + " ms, worst "
			+ Math.round(worst / 10000.0) / 100.0 + " ms (this computer; a phone is slower)");
		// how fast the engine is: a long text, all of it
		String text = repeat("The quick brown fox jumps over the lazy dog. ", 20);
		speak(text);
		long t = System.nanoTime();
		Heard h = speak(text);
		long took = System.nanoTime() - t;
		System.out.println("  " + h.ms() + " ms of speech made in " + Math.round(took / 10000.0) / 100.0 + " ms, "
			+ (took > 0 ? h.ms() * 1000000L / took : 0) + " times faster than it plays (this computer)");
	}

	static void testSettings() {
		String text = "The quick brown fox jumps over the lazy dog.";
		Heard base = speak(text);
		check(base.result == 0 && base.ms() > 1500, "plain speech: " + base.ms() + " ms");
		Heard fast = with("speed", "9", text), slow = with("speed", "0", text);
		check(fast.size() < base.size() * 0.85 && slow.size() > base.size() * 1.2, "the speed setting: " + slow.ms() + ", " + base.ms() + ", " + fast.ms() + " ms");
		Heard twice = speak(text, "en-US", 200, 100, false), half = speak(text, "en-US", 50, 100, false);
		check(twice.size() < base.size() * 0.6 && half.size() > base.size() * 1.8, "Android's speech rate: " + half.ms() + ", " + base.ms() + ", " + twice.ms() + " ms");
		Heard six = speak(text, "en-US", 600, 100, false);
		check(six.size() < base.size() * 0.25, "up to six times faster: " + six.ms() + " ms");
		Heard top = speak(text, "en-US", 100000, 100, false), bottom = speak("Hi.", "en-US", 1, 100, false);
		check(top.result == 0 && near(top.size(), six.size()) && bottom.result == 0 && bottom.size() > 0, "rates far out of range are held to the engine's limits");
		Heard both = speak(text, "en-US", 200, 100, false);
		stored.put("speed", "9");
		Heard fastest = speak(text, "en-US", 200, 100, false);
		stored.remove("speed");
		check(fastest.size() < both.size() * 0.85, "Android's rate works on top of the speed setting: " + fastest.ms() + " ms, " + both.ms() + " ms");
		check(!Arrays.equals(with("pitch", "8", text).bytes(), base.bytes()), "the pitch setting changes the voice");
		check(!Arrays.equals(speak(text, "en-US", 100, 160, false).bytes(), base.bytes()), "Android's pitch changes the voice");
		check(Arrays.equals(speak(text, "en-US", 100, 104, false).bytes(), base.bytes()), "a pitch near 100 is the chosen pitch");
		check(speak(text, "en-US", 100, 1, false).result == 0 && speak(text, "en-US", 100, 5000, false).result == 0, "pitches far out of range are held to the engine's limits");
		check(EngineImpl.tempo(100) == 100 && EngineImpl.tempo(1) == 25 && EngineImpl.tempo(100000) == 600, "Android's rate as the engine's tempo");
		check(EngineImpl.pitchStep(5, 100) == 5 && EngineImpl.pitchStep(5, 121) == 7 && EngineImpl.pitchStep(5, 83) == 3 && EngineImpl.pitchStep(5, 1) == 0
			&& EngineImpl.pitchStep(5, 5000) == 9 && EngineImpl.pitchStep(0, 90) == 0, "Android's pitch as the engine's pitch step");
		Heard quiet = with("volume", "50", text);
		double ratio = peak(quiet.bytes()) / (double) peak(base.bytes());
		check(ratio > 0.45 && ratio < 0.55, "volume 50 halves the level: " + peak(quiet.bytes()) + " and " + peak(base.bytes()));
		check(Arrays.equals(with("volume", "0", text).bytes(), quiet.bytes()), "a stored volume of 0 is spoken at 50, never silent");
		Heard soft = with("enginevolume", "3", text);
		check(peak(soft.bytes()) < peak(base.bytes()) && soft.ms() > 1000, "the engine volume setting: " + peak(soft.bytes()) + " and " + peak(base.bytes()));
		check(Arrays.equals(with("enginevolume", "2", text).bytes(), base.bytes()) && Arrays.equals(with("enginevolume", "0", text).bytes(), base.bytes()),
			"the engine volume steps 0 to 2 are not offered: a stored one counts as the normal step");
		check(!Arrays.equals(with("treble", Boolean.TRUE, text).bytes(), base.bytes()), "the treble tone changes the voice");
		// values that cannot be: the first value is used, or the nearest allowed
		check(Arrays.equals(with("speed", "fast", text).bytes(), base.bytes()), "a speed that is not one of the choices counts as the first value");
		check(Arrays.equals(with("pitch", "17", text).bytes(), base.bytes()), "a pitch that is not one of the choices counts as the first value");
		check(Arrays.equals(with("volume", "900", text).bytes(), base.bytes()) && Arrays.equals(with("volume", "loud", text).bytes(), base.bytes()),
			"a volume above the range, or no number, counts as the highest or the first");
		// a lone letter, as a screen reader says it when it moves by character
		Heard letter = speak("a"), word = with("letters", Boolean.FALSE, "a");
		check(letter.ms() > 150 && word.ms() > 50 && !Arrays.equals(letter.bytes(), word.bytes()), "a lone letter is said by its name, unless switched off");
		check(Arrays.equals(with("commands", Boolean.TRUE, "<<~EY>>").bytes(), letter.bytes()), "the letter a sounds as SmoothTalker spells it");
		check(Arrays.equals(speak("A").bytes(), letter.bytes()), "a capital letter, the same name");
		check(Arrays.equals(speak(" a \n").bytes(), letter.bytes()), "with blanks around it, the same name");
		check(!Arrays.equals(speak("a.").bytes(), letter.bytes()), "with a sign after it, the word a");
		check(!Arrays.equals(speak("cap a").bytes(), letter.bytes()) && speak("cap a").size() > letter.size(), "cap a: cap and the letter's name");
		check(!Arrays.equals(speak("b").bytes(), letter.bytes()) && speak("z").ms() > 150, "other letters have their own names");
		// commands of the engine in the text
		String command = "<<P9>>high and <<S9>>fast";
		Heard asText = speak(command), obeyed = with("commands", Boolean.TRUE, command);
		check(!Arrays.equals(asText.bytes(), obeyed.bytes()) && Arrays.equals(speak(command).bytes(), asText.bytes()),
			"engine commands in the text are obeyed only when allowed, and do not stay on");
		check(Arrays.equals(speak(text).bytes(), base.bytes()), "after a text with commands, plain speech is the same as before");
		// characters outside the engine's alphabet
		check(Arrays.equals(speak("café naïve").bytes(), speak("cafe naive").bytes()), "accented letters are read as their base letters");
		Heard odd = speak("Café naïve “quoted” — dash … 日本語 \u0000\u0007 €5 😀", "en-US", 100, 100, true);
		check(odd.result == 0 && peak(odd.bytes()) > 5000 && odd.ms() > 2000, "accents, typographic signs and characters the engine lacks do not stop it: " + odd.ms() + " ms");
		Heard junk = speak(repeat("日本 ", 300) + "end");
		check(junk.result == 0, "a long text of characters the engine lacks");
		Heard huge = speak(repeat(LONG, 30));
		check(huge.result == 0 && huge.ms() > 60000, "a long text: " + huge.ms() / 1000 + " s");
		check(Arrays.equals(speak(text).bytes(), base.bytes()), "after all of that, plain speech is the same as before, to the sample");
	}

	// ---- the service, as Android calls it --------------------------------------------------------

	/** TtsService with its protected methods opened for the test. */
	static class Service extends TtsService {
		int available(String l, String c, String v) {
			return onIsLanguageAvailable(l, c, v);
		}

		String[] language() {
			return onGetLanguage();
		}

		int load(String l, String c, String v) {
			return onLoadLanguage(l, c, v);
		}

		void stop() {
			onStop();
		}

		void synthesize(SynthesisRequest request, SynthesisCallback callback) {
			onSynthesizeText(request, callback);
		}
	}

	/** Follows the rules of Android's own callback (PlaybackSynthesisCallback). */
	static class Callback implements SynthesisCallback {
		int max = 8192, sampleRate, format, channels, errorCode, biggest, callsAfterStop;
		boolean started, finished, failed;
		volatile boolean stopped;
		final ByteArrayOutputStream audio = new ByteArrayOutputStream();
		final List<int[]> ranges = new ArrayList<int[]>(); // frames given, start, end, frames delivered then
		final List<String> faults = new ArrayList<String>();
		final long begun = System.nanoTime();
		volatile long first;

		@Override
		public int getMaxBufferSize() {
			return max;
		}

		@Override
		public int start(int sampleRateInHz, int audioFormat, int channelCount) {
			if (stopped)
				return TextToSpeech.ERROR;
			if (started)
				faults.add("start twice");
			started = true;
			sampleRate = sampleRateInHz;
			format = audioFormat;
			channels = channelCount;
			return TextToSpeech.SUCCESS;
		}

		@Override
		public int audioAvailable(byte[] buffer, int offset, int length) {
			if (stopped) {
				callsAfterStop++;
				return TextToSpeech.ERROR;
			}
			if (!started || finished)
				faults.add("audio before start or after done");
			if (length <= 0 || length > max || (length & 1) != 0 || offset < 0 || offset + length > buffer.length)
				faults.add("bad block: offset " + offset + ", length " + length);
			if (first == 0)
				first = System.nanoTime();
			biggest = Math.max(biggest, length);
			audio.write(buffer, offset, length);
			return TextToSpeech.SUCCESS;
		}

		@Override
		public int done() {
			if (stopped)
				return TextToSpeech.ERROR;
			// done() after error() is allowed: Android's own thread calls it once
			// onSynthesizeText returns (TextToSpeechService.SynthesisSpeechItem.playImpl)
			if (!started || finished)
				faults.add("done before start or twice");
			finished = true;
			return TextToSpeech.SUCCESS;
		}

		@Override
		public void error() {
			error(TextToSpeech.ERROR_SYNTHESIS);
		}

		@Override
		public void error(int code) {
			if (finished)
				faults.add("error after done");
			failed = true;
			errorCode = code;
		}

		@Override
		public boolean hasStarted() {
			return started;
		}

		@Override
		public boolean hasFinished() {
			return finished;
		}

		@Override
		public void rangeStart(int markerInFrames, int start, int end) {
			if (!started || finished)
				faults.add("range before start or after done");
			ranges.add(new int[] {markerInFrames, start, end, audio.size() / 2});
		}
	}

	static SynthesisRequest request(String text, String voiceName, String language, String country, String variant) {
		SynthesisRequest r = new SynthesisRequest();
		r.text = text;
		r.voiceName = voiceName;
		r.language = language;
		r.country = country;
		r.variant = variant;
		return r;
	}

	static Callback run(Service service, SynthesisRequest request, int max) {
		Callback c = new Callback();
		c.max = max;
		service.synthesize(request, c);
		return c;
	}

	static void testService() throws Exception {
		Locale.setDefault(new Locale("de", "DE"));
		final Service service = new Service();
		service.onCreate();
		check(Arrays.equals(service.language(), new String[] {"eng", "USA", ""}), "on a phone in another language the service starts with its one voice: "
			+ Arrays.toString(service.language()));
		check(service.available("eng", "USA", "") == TextToSpeech.LANG_COUNTRY_AVAILABLE && service.available("eng", "", "") == TextToSpeech.LANG_AVAILABLE
			&& service.available("jpn", "JPN", "") == TextToSpeech.LANG_NOT_SUPPORTED, "onIsLanguageAvailable");
		check(service.load("eng", "GBR", "") == TextToSpeech.LANG_AVAILABLE && service.language()[0].equals("eng"), "onLoadLanguage takes English of any country");
		check(service.load("fra", "FRA", "") == TextToSpeech.LANG_NOT_SUPPORTED && service.language()[0].equals("eng"), "a language the engine lacks changes nothing");
		List<Voice> voices = service.onGetVoices();
		check(voices.size() == 1 && voices.get(0).getName().equals("en-US") && voices.get(0).getLocale().equals(Locale.US), "onGetVoices: one voice, en-US");
		check(service.onIsValidVoiceName("en-US") == TextToSpeech.SUCCESS && service.onIsValidVoiceName("nobody") == TextToSpeech.ERROR
			&& service.onIsValidVoiceName(null) == TextToSpeech.ERROR, "onIsValidVoiceName");
		check(service.onLoadVoice("en-US") == TextToSpeech.SUCCESS && service.onLoadVoice("nobody") == TextToSpeech.ERROR, "onLoadVoice");
		check("en-US".equals(service.onGetDefaultVoiceNameFor("eng", "USA", "")) && service.onGetDefaultVoiceNameFor("jpn", "", "") == null, "onGetDefaultVoiceNameFor");

		String text = "The quick brown fox jumps over the lazy dog. It works.";
		Callback c = run(service, request(text, "", "eng", "USA", ""), 8192);
		check(c.faults.isEmpty(), "the callback is used by its rules: " + c.faults);
		check(c.started && c.finished && !c.failed, "start, audio, done");
		check(c.sampleRate == rate && c.format == 2 && c.channels == 1, "audio format: " + c.sampleRate + " Hz, 16 bit, mono");
		check(c.audio.size() > rate && peak(c.audio.toByteArray()) > 5000, "audio arrives: " + c.audio.size() * 500L / rate + " ms");
		check(c.ranges.size() == 11, "each word is reported to Android: " + c.ranges.size());
		boolean exact = true;
		for (int[] r : c.ranges)
			exact &= r[0] == r[3];
		check(exact && c.ranges.size() > 10 && text.substring(c.ranges.get(1)[1], c.ranges.get(1)[2]).equals("quick") && c.ranges.get(0)[0] == 0
			&& c.ranges.get(10)[0] > c.ranges.get(5)[0], "each with the place in the audio where it starts");
		Heard direct = speak(text, "en-US", 100, 100, true);
		check(Arrays.equals(direct.bytes(), c.audio.toByteArray()), "the service gives the engine's audio, to the sample");

		Callback small = run(service, request(text, "", "eng", "USA", ""), 300);
		check(small.faults.isEmpty() && small.biggest <= 300 && small.finished, "no block is larger than Android allows: largest " + small.biggest + " of 300");
		check(Arrays.equals(small.audio.toByteArray(), c.audio.toByteArray()), "and nothing is lost by cutting blocks");

		Build.VERSION.SDK_INT = 25;
		Callback old = run(service, request(text, "", "eng", "USA", ""), 8192);
		Build.VERSION.SDK_INT = 35;
		check(old.finished && old.ranges.isEmpty() && old.audio.size() > rate, "before Android 8 no words are reported, and it speaks");

		SynthesisRequest quick = request(text, "", "eng", "USA", "");
		quick.speechRate = 300;
		Callback q = run(service, quick, 8192);
		check(q.finished && q.audio.size() < c.audio.size() * 0.45, "the request's speech rate is used: " + q.audio.size() + " and " + c.audio.size() + " bytes");
		SynthesisRequest highPitch = request(text, "", "eng", "USA", "");
		highPitch.pitch = 180;
		check(!Arrays.equals(run(service, highPitch, 8192).audio.toByteArray(), c.audio.toByteArray()), "the request's pitch is used");

		Callback named = run(service, request("One two three.", "en-US", "fra", "FRA", ""), 8192);
		check(named.finished && named.audio.size() > 0, "a voice name in the request wins over its language");
		Callback unknown = run(service, request("Hello.", "nobody", "jpn", "JPN", ""), 8192);
		check(unknown.finished && !unknown.failed && unknown.faults.isEmpty() && peak(unknown.audio.toByteArray()) > 1000,
			"a language the engine lacks is spoken with the voice in use, not refused");
		Callback byLanguage = run(service, request("Hello.", "nobody", "eng", "GBR", ""), 8192);
		check(byLanguage.finished && byLanguage.audio.size() > 0, "an unknown voice name falls back to the request's language");
		Callback nothing = run(service, request("", "", "eng", "USA", ""), 8192);
		check(nothing.finished && nothing.faults.isEmpty() && nothing.audio.size() == 0, "an empty request is done at once");
		check(run(service, request(null, "", "eng", "USA", ""), 8192).finished, "a request without text is done at once");

		// stop, as Android does it: its callback refuses all that follows, then onStop
		long worst = 0, worstFirst = 0;
		int hits = 0;
		for (int i = 0; i < 20; i++) {
			final Callback stopping = new Callback();
			final long[] at = {0};
			final int wait = 2 + i * 3;
			Thread android = new Thread() {
				@Override
				public void run() {
					try {
						Thread.sleep(wait);
					} catch (InterruptedException e) {
						return;
					}
					at[0] = System.nanoTime();
					stopping.stopped = true;
					service.stop();
				}
			};
			android.start();
			service.synthesize(request(repeat(LONG, 600), "", "eng", "USA", ""), stopping);
			long returned = System.nanoTime();
			android.join();
			boolean wasStopped = at[0] != 0 && at[0] < returned;
			if (wasStopped) {
				hits++;
				worst = Math.max(worst, returned - at[0]);
			}
			check(stopping.faults.isEmpty() && (!wasStopped || (!stopping.finished && !stopping.failed)) && stopping.callsAfterStop <= 1,
				"stopped speech: no fault, no done, no error, at most one block offered after the stop (" + stopping.callsAfterStop + ") " + stopping.faults);
			Callback next = run(service, request(text, "", "eng", "USA", ""), 8192);
			worstFirst = Math.max(worstFirst, next.first - next.begun);
			check(next.finished && Arrays.equals(next.audio.toByteArray(), c.audio.toByteArray()), "the next request is spoken whole");
		}
		check(hits >= 10 && worst < 100000000L && worstFirst < 100000000L, "stop and restart are fast (" + hits + " of 20 stopped while speaking)");
		System.out.println("  service: returns after stop in at most " + Math.round(worst / 10000.0) / 100.0 + " ms (" + hits
			+ " of 20 stopped while speaking); first audio of the next request after at most " + Math.round(worstFirst / 10000.0) / 100.0 + " ms");
		Callback refused = new Callback();
		refused.stopped = true;
		service.synthesize(request(text, "", "eng", "USA", ""), refused);
		check(refused.audio.size() == 0 && refused.callsAfterStop == 0, "a request stopped before it began makes no audio");
		service.onDestroy();
	}

	// ---- never silent: volume, watchdog, debug log ----------------------------------------------

	static void testLoudness() {
		String text = "The quick brown fox jumps over the lazy dog.";
		int full = peak(speak(text).bytes());
		check(full >= 16384, "full volume by default: peak " + full + " of 32767");
		Engine.Setting volume = null;
		for (Engine.Setting s : engine.settings())
			if (s.key.equals("volume"))
				volume = s;
		check(volume != null && volume.min >= 50 && "100".equals(volume.def), "the volume setting is 100 by default and cannot go below 50");
		int zero = peak(with("volume", "0", text).bytes()), low = peak(with("volume", "1", text).bytes());
		check(zero >= full * 4 / 10 && low >= full * 4 / 10, "a stored volume of 0 or 1 is spoken at 50: peaks " + zero + " and " + low + " of " + full);
		String report = TtsService.selfTest(engine, engine.voices().get(0), TtsService.prefs(app));
		check(report.contains("result 0") && !report.contains("SILENT") && report.contains("peak"), "the self-test speaks and measures: " + report);
		System.out.println("  " + report);
	}

	static void testWatchdog() throws Exception {
		final java.util.concurrent.atomic.AtomicInteger fired = new java.util.concurrent.atomic.AtomicInteger();
		Watchdog w = new Watchdog(100, new Runnable() {
			@Override
			public void run() {
				fired.incrementAndGet();
			}
		});
		w.begin();
		Thread.sleep(400);
		check(w.end() && fired.get() == 1, "an engine stuck without sound is stopped once: " + fired.get());
		w.begin();
		for (int i = 0; i < 8; i++) {
			Thread.sleep(40);
			w.out();
			w.in();
		}
		check(!w.end() && fired.get() == 1, "an engine that keeps giving sound is left alone");
		w.begin();
		w.out(); // Android holds the sound, as when it waits for the sound before to play
		Thread.sleep(400);
		check(!w.end() && fired.get() == 1, "time while Android holds the sound does not count");
		w.close();

		// the second stage: an engine that does not obey the stop
		final java.util.concurrent.atomic.AtomicInteger stuck = new java.util.concurrent.atomic.AtomicInteger(),
			gone = new java.util.concurrent.atomic.AtomicInteger();
		Watchdog w2 = new Watchdog(100, new Runnable() {
			@Override
			public void run() {
				stuck.incrementAndGet();
			}
		}, 150, new Runnable() {
			@Override
			public void run() {
				gone.incrementAndGet();
			}
		});
		long t0 = System.nanoTime();
		w2.begin();
		waitFor(gone, 1, 3000);
		long ms = (System.nanoTime() - t0) / 1000000;
		Thread.sleep(300);
		check(stuck.get() == 1 && gone.get() == 1 && ms >= 250, "an engine that does not obey the stop is ended once, after the stop and the grace time: "
			+ stuck.get() + " stops, " + gone.get() + " ends, after " + ms + " ms");
		w2.end();
		w2.begin();
		waitFor(stuck, 2, 3000);
		boolean obeyed = w2.end(); // the engine gave the request back soon after the stop
		Thread.sleep(400);
		check(obeyed && stuck.get() == 2 && gone.get() == 1, "an engine that obeys the stop is not ended");
		w2.begin();
		waitFor(stuck, 3, 3000);
		w2.out(); // after the stop the engine's sound is with Android, which holds it
		Thread.sleep(400);
		check(w2.end() && stuck.get() == 3 && gone.get() == 1, "time while Android holds the sound after the stop does not count");
		w2.close();

		// a stop that waits for ever (for a lock the hung engine holds) does not keep the second stage from coming
		final java.util.concurrent.CountDownLatch never = new java.util.concurrent.CountDownLatch(1);
		final java.util.concurrent.atomic.AtomicInteger ended = new java.util.concurrent.atomic.AtomicInteger();
		Watchdog w3 = new Watchdog(100, new Runnable() {
			@Override
			public void run() {
				try {
					never.await(10, java.util.concurrent.TimeUnit.SECONDS);
				} catch (InterruptedException e) {
					Thread.currentThread().interrupt();
				}
			}
		}, 150, new Runnable() {
			@Override
			public void run() {
				ended.incrementAndGet();
			}
		});
		w3.begin();
		waitFor(ended, 1, 3000);
		check(ended.get() == 1, "a stop that blocks does not keep the watchdog from ending a hung engine");
		never.countDown();
		w3.end();
		w3.close();
	}

	/** Wait until counter reaches value, at most ms milliseconds. */
	static void waitFor(java.util.concurrent.atomic.AtomicInteger counter, int value, long ms) throws InterruptedException {
		long end = System.currentTimeMillis() + ms;
		while (counter.get() < value && System.currentTimeMillis() < end)
			Thread.sleep(10);
	}

	/** A service whose watchdog is quick, and which only counts the ends of its process. */
	static class QuickService extends Service {
		final java.util.concurrent.CountDownLatch ended = new java.util.concurrent.CountDownLatch(1);
		volatile int ends;

		@Override
		protected long stuckMs() {
			return 300;
		}

		@Override
		protected long hungMs() {
			return 300;
		}

		@Override
		protected void endProcess() {
			ends++;
			ended.countDown();
		}
	}

	/** An engine that does not obey the watchdog's stop: the request is answered and the app ends. */
	static void testHung(File logs) throws Exception {
		int sdk = Build.VERSION.SDK_INT;
		Build.VERSION.SDK_INT = 35; // word places are reported, so the request can be held inside the engine
		final QuickService service = new QuickService();
		service.onCreate();
		// The request is held inside the engine's report of a word: time inside the engine,
		// as in native code caught in a loop that never looks at its stop flag.
		final java.util.concurrent.CountDownLatch release = service.ended;
		Callback held = new Callback() {
			boolean once;

			@Override
			public void rangeStart(int markerInFrames, int start, int end) {
				if (once)
					return;
				once = true;
				try {
					release.await(5, java.util.concurrent.TimeUnit.SECONDS);
				} catch (InterruptedException e) {
					Thread.currentThread().interrupt();
				}
			}
		};
		long t0 = System.nanoTime();
		service.synthesize(request(LONG + LONG, "", "eng", "USA", ""), held);
		long ms = (System.nanoTime() - t0) / 1000000;
		check(service.ends == 1, "an engine that does not obey the watchdog's stop ends the app once: " + service.ends);
		check(held.started && held.failed && held.finished && held.errorCode == TextToSpeech.ERROR_SYNTHESIS && held.faults.isEmpty(),
			"the hung request is answered with an error, then done: " + held.faults);
		check(ms >= 600 && ms < 5000, "the hung request is answered after the stop and the grace time: " + ms + " ms");
		Callback next = run(service, request("Hello.", "", "eng", "USA", ""), 8192);
		check(next.finished && !next.failed && next.audio.size() > 0 && next.faults.isEmpty() && service.ends == 1,
			"a request after it is spoken as usual (on a phone, by the new process)");
		DebugLog.flush(3000);
		String log = readFile(new File(logs, DebugLog.FILE));
		check(log.contains("WATCHDOG: the engine still has the request") && log.contains("ERROR: hung, answered by the watchdog"),
			"the log says that the engine hung and the app ended");
		service.onDestroy();
		Build.VERSION.SDK_INT = sdk;
	}

	static String readFile(File f) throws Exception {
		return f.isFile() ? new String(java.nio.file.Files.readAllBytes(f.toPath()), "UTF-8") : "";
	}

	static void testDebugLog(File dir) throws Exception {
		DebugLog.flush(3000);
		String log = readFile(new File(dir, DebugLog.FILE));
		check(log.contains("service starts") && log.contains("service ends"), "the log says when the service starts and ends");
		check(log.contains("self-test with") && !log.contains("SILENT"), "the log has the self-test at the start, with sound");
		check(log.contains("speak #") && log.contains("characters") && log.contains("first sound after") && log.contains(": done"),
			"the log has a line for each request");
		check(!log.contains("quick brown") && !log.contains("Eins zwei") && !log.contains("Hello"), "the log never holds the words that were spoken");
		check(log.contains("load language fra-FRA-:"), "the log has the languages Android asked for");
		stored.put(TtsService.DEBUG_LOG_KEY, Boolean.FALSE);
		Service quiet = new Service();
		quiet.onCreate();
		run(quiet, request("Hello.", "", "eng", "USA", ""), 8192);
		quiet.onDestroy();
		stored.remove(TtsService.DEBUG_LOG_KEY);
		DebugLog.setEnabled(true);
		DebugLog.flush(3000);
		String after = readFile(new File(dir, DebugLog.FILE));
		check(after.contains("turned off") && after.indexOf("speak #", after.indexOf("turned off")) < 0, "turned off in the settings, it writes nothing more");
		StringBuilder big = new StringBuilder();
		for (int i = 0; i < 190; i++)
			big.append('x');
		for (int i = 0; i < 3000; i++) {
			DebugLog.log(i + " " + big);
			if (i % 500 == 0)
				DebugLog.flush(3000);
		}
		DebugLog.flush(3000);
		File now = new File(dir, DebugLog.FILE), old = new File(dir, DebugLog.OLD_FILE);
		check(old.isFile() && now.length() <= DebugLog.MAX_BYTES + 120000 && old.length() <= DebugLog.MAX_BYTES + 120000,
			"the log is two files of about 256 KB at most: " + now.length() + " and " + old.length() + " bytes");
		String read = DebugLog.read(10000);
		check(read.length() <= 10100 && read.contains("2999 x"), "reading the log gives its newest part");
		DebugLog.clear();
		DebugLog.flush(3000);
		check(!old.isFile() && readFile(now).contains("cleared") && readFile(now).length() < 200, "clear deletes it");
	}

	public static void main(String[] args) throws Exception {
		long begun = System.currentTimeMillis();
		File logs = new File(System.getProperty("java.io.tmpdir"), "tts-desktop-test-log-" + System.nanoTime());
		DebugLog.open(logs);
		// name=folder: an asset folder from disk; apk=file: every asset from that APK, by
		// its exact name, as a phone reads it (run_desktop.sh with APK set)
		for (String arg : args) {
			String[] pair = arg.split("=", 2);
			if (pair[0].equals("apk"))
				AssetManager.useApk(new File(pair[1]));
			else
				AssetManager.folders.put(pair[0], new File(pair[1]));
		}
		System.out.println(AssetManager.fromApk() ? "the app's files: from the APK, by the names a phone uses" : "the app's files: from folders");
		app = new Service();
		engine = TtsService.engine(app);
		rate = engine.sampleRate();
		System.out.println("testVoices");
		testVoices();
		System.out.println("testSample");
		testSample();
		System.out.println("testRanges");
		testRanges();
		System.out.println("testStop");
		testStop();
		System.out.println("testLatency");
		testLatency();
		System.out.println("testSettings");
		testSettings();
		System.out.println("testLoudness");
		testLoudness();
		System.out.println("testWatchdog");
		testWatchdog();
		System.out.println("testHung");
		testHung(logs);
		System.out.println("testService");
		testService();
		System.out.println("testDebugLog");
		testDebugLog(logs);
		engine.close();
		System.out.println("android desktop test (" + engine.name() + ", Java " + System.getProperty("java.version") + "): " + checks + " checks, "
			+ failures + " failures, " + (System.currentTimeMillis() - begun) / 1000 + " s");
		System.exit(failures == 0 ? 0 : 1);
	}
}
