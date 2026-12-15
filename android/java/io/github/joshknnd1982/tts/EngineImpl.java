package io.github.joshknnd1982.tts;

import java.util.ArrayList;
import java.util.Collections;
import java.util.List;

/**
 * SBTalker for Android: SmoothTalker 3.5 (the Sound Blaster's SBTALKER) on
 * driver/sbtdrv. One voice, American English. The settings are those of the NVDA
 * add-on, plus the engine's own ten speed and pitch steps.
 *
 * Android's speech rate (100 is normal) is the engine's tempo: it leaves out or
 * repeats whole pitch periods, the engine's own way of changing speed, so the pitch
 * stays and at 100 the sound is the original's. Android's pitch moves the engine's
 * pitch step: each step is about 10 percent.
 */
public final class EngineImpl extends Engine {
	// driver/sbtdrv.h
	private static final int SPEED = 0, PITCH = 1, ENGINE_VOLUME = 2, TONE = 3, TEMPO = 4;
	private static final int CFG_TRIM_START = 0, CFG_END_PAUSE_MS = 1, CFG_RAW_COMMANDS = 2, CFG_SAMPLE_RATE = 3, CFG_LETTERS = 4;
	private static final int END_PAUSE_MS = 60;
	private static final int SAMPLE_RATE = 8475;
	/** The engine's pitch steps are about this far apart (measured: AUDIT.md, "Pitch"). */
	private static final double PITCH_STEP = 1.1;

	private static final String[] STEPS = {"0", "1", "2", "3", "4", "5", "6", "7", "8", "9"};

	private static String[] stepLabels(String low, String high) {
		String[] labels = STEPS.clone();
		labels[0] = "0, " + low;
		labels[5] = "5, the engine's normal";
		labels[9] = "9, " + high;
		return labels;
	}

	public static final Setting SPEED_SETTING = Setting.choice("speed", "Speed", "5", STEPS, stepLabels("slowest", "fastest"),
		"SmoothTalker's own ten speeds. Android's speech rate, and the rate of a screen reader, work on top of this one: "
			+ "up to six times faster, or four times slower, with the pitch kept.");
	public static final Setting PITCH_SETTING = Setting.choice("pitch", "Pitch", "5", STEPS, stepLabels("lowest", "highest"),
		"SmoothTalker's own ten pitches. Android's pitch setting moves the voice up or down from this one.");
	public static final Setting VOLUME = Setting.number("volume", "Volume", 100, 50, 100,
		"Loudness of the speech. 100 is full. It cannot be set below 50, so that a screen reader is never left silent; "
			+ "make speech quieter with the phone's own volume keys.");
	/** The engine's volume steps that are offered: 0 to 2 are too quiet for a phone's speaker. */
	private static final String[] VOLUME_STEPS = {"3", "4", "5", "6", "7", "8", "9"};
	public static final Setting ENGINE_VOLUME_SETTING = Setting.choice("enginevolume", "Engine volume", "5", VOLUME_STEPS,
		new String[] {"3, the quietest", "4", "5, the engine's normal", "6", "7", "8", "9, loudest, distorted"},
		"The engine's own volume step, as in the original: 5 is normal, 6 to 9 are louder and distort. "
			+ "The original's steps 0 to 2 are left out: they are too quiet to hear well on a phone.");
	public static final Setting TREBLE = Setting.toggle("treble", "Treble tone", false,
		"SmoothTalker's treble tone: a brighter, thinner voice.");
	public static final Setting LETTERS = Setting.toggle("letters", "Say a lone letter by its name", true,
		"When the whole text is one letter, as when a screen reader moves by character, say the letter's name the way "
			+ "SmoothTalker spells. When this is off, a lone a is read as the word a.");
	public static final Setting COMMANDS = Setting.toggle("commands", "Allow embedded commands", false,
		"SmoothTalker commands are written in double angle brackets, such as <<P7>> for pitch 7. When this is off they are "
			+ "read as text, so that a web page cannot change the voice.");

	private final List<VoiceInfo> voices = new ArrayList<VoiceInfo>();
	private final List<Setting> settings = new ArrayList<Setting>();
	private final Object lock = new Object();
	private volatile long handle;

	public EngineImpl(Files files) {
		int n = NativeEngine.languages();
		for (int lang = 0; lang < n; lang++)
			voices.add(voice(NativeEngine.language(lang, 0), NativeEngine.language(lang, 1), "", "", lang, 0));
		Collections.addAll(settings, SPEED_SETTING, PITCH_SETTING, VOLUME, ENGINE_VOLUME_SETTING, TREBLE, LETTERS, COMMANDS);
	}

	@Override
	public String name() {
		return "SBTalker";
	}

	@Override
	public int sampleRate() {
		return SAMPLE_RATE;
	}

	@Override
	public List<VoiceInfo> voices() {
		return voices;
	}

	@Override
	public List<Setting> settings() {
		return settings;
	}

	@Override
	public String sampleText(VoiceInfo voice) {
		return "Hello, I am SBTalker, the SmoothTalker voice. This is a test of the speech engine.";
	}

	/** The one engine, made at the first need. Call with lock held. */
	private long open() {
		if (handle == 0)
			handle = NativeEngine.open();
		return handle;
	}

	@Override
	public void prepare(VoiceInfo voice, Prefs prefs) {
		synchronized (lock) {
			long h = open();
			// the volume is the user's (full by default) from the moment the engine is made
			if (h != 0)
				NativeEngine.setVolume(h, number(prefs, VOLUME));
		}
	}

	/** Android's rate (percent, 100 normal) as the engine's tempo, 25..600. */
	public static int tempo(int rate) {
		return clamp(rate, 25, 600);
	}

	/** The engine's pitch step for the chosen step and Android's pitch (percent, 100 normal). */
	public static int pitchStep(int chosen, int pitch) {
		double steps = Math.log(Math.max(pitch, 1) / 100.0) / Math.log(PITCH_STEP);
		return clamp(chosen + (int) Math.round(steps), 0, 9);
	}

	@Override
	public int speak(CharSequence text, VoiceInfo voice, int rate, int pitch, boolean ranges, Prefs prefs, Output out) {
		synchronized (lock) {
			long h = open();
			if (h == 0)
				return -3;
			NativeEngine.config(h, CFG_TRIM_START, 1);
			NativeEngine.config(h, CFG_END_PAUSE_MS, END_PAUSE_MS);
			NativeEngine.config(h, CFG_RAW_COMMANDS, isOn(prefs, COMMANDS) ? 1 : 0);
			NativeEngine.config(h, CFG_SAMPLE_RATE, 0);
			NativeEngine.config(h, CFG_LETTERS, isOn(prefs, LETTERS) ? 1 : 0);
			NativeEngine.setVolume(h, number(prefs, VOLUME));
			NativeEngine.set(h, SPEED, Integer.parseInt(choice(prefs, SPEED_SETTING)));
			NativeEngine.set(h, PITCH, pitchStep(Integer.parseInt(choice(prefs, PITCH_SETTING)), pitch));
			NativeEngine.set(h, ENGINE_VOLUME, Integer.parseInt(choice(prefs, ENGINE_VOLUME_SETTING)));
			NativeEngine.set(h, TONE, isOn(prefs, TREBLE) ? 1 : 0);
			NativeEngine.set(h, TEMPO, tempo(rate));
			int r = NativeEngine.begin(h);
			if (r < 0)
				return r;
			List<int[]> words = new ArrayList<int[]>();
			NativeEngine.Sink sink = sink(out, words);
			if (r == 0)
				r = feed(h, text, ranges, words, sink);
			int ended = NativeEngine.end(h, sink);
			return r != 0 ? r : ended;
		}
	}

	@Override
	public void stop() {
		long h = handle;
		if (h != 0)
			NativeEngine.abort(h);
	}

	@Override
	public void close() {
		synchronized (lock) {
			long h = handle;
			handle = 0;
			if (h != 0)
				NativeEngine.close(h);
		}
	}
}
