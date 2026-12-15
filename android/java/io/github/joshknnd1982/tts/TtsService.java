package io.github.joshknnd1982.tts;

import android.content.Context;
import android.media.AudioFormat;
import android.os.Build;
import android.preference.PreferenceManager;
import android.speech.tts.SynthesisCallback;
import android.speech.tts.SynthesisRequest;
import android.speech.tts.TextToSpeech;
import android.speech.tts.TextToSpeechService;
import android.speech.tts.Voice;

import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.util.ArrayList;
import java.util.HashSet;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

/**
 * The engine as an Android text-to-speech service: Android can use it as the system
 * voice, and any app can speak with it.
 *
 * Android calls onSynthesizeText on one thread of its own, one request at a time.
 * The audio goes to Android block by block as the engine makes it, so speech starts
 * after the first 20 to 50 milliseconds of sound are ready. onStop comes from
 * another thread and only raises the engine's stop flag.
 */
public class TtsService extends TextToSpeechService {
	private static Engine shared;

	private Engine engine;
	private volatile Engine.VoiceInfo current;
	private ExecutorService loader;

	/** The one engine of this app's process; the settings screen uses it too. */
	public static synchronized Engine engine(Context context) {
		if (shared == null) {
			final Context app = context.getApplicationContext();
			shared = new EngineImpl(new Engine.Files() {
				@Override
				public byte[] read(String name) throws IOException {
					InputStream in = app.getAssets().open(name);
					try {
						ByteArrayOutputStream out = new ByteArrayOutputStream(1 << 20);
						byte[] buffer = new byte[65536];
						int n;
						while ((n = in.read(buffer)) > 0)
							out.write(buffer, 0, n);
						return out.toByteArray();
					} finally {
						in.close();
					}
				}
			});
		}
		return shared;
	}

	/** The stored settings as they are now. */
	@SuppressWarnings("deprecation")
	public static Engine.Prefs prefs(Context context) {
		final Map<String, ?> all = PreferenceManager.getDefaultSharedPreferences(context).getAll();
		return new Engine.Prefs() {
			@Override
			public String get(String key, String def) {
				Object value = all.get(key);
				return value == null ? def : String.valueOf(value);
			}
		};
	}

	/** The voice for the phone's own language, or the engine's first voice. */
	public static Engine.VoiceInfo defaultVoice(Engine engine) {
		Engine.VoiceInfo v = null;
		try {
			Locale locale = Locale.getDefault();
			v = Engine.find(engine.voices(), locale.getLanguage(), locale.getCountry(), "");
		} catch (RuntimeException e) {
			v = null;
		}
		return v != null ? v : engine.voices().get(0);
	}

	@Override
	public void onCreate() {
		// before super.onCreate, which already asks for the default language
		engine = engine(this);
		loader = Executors.newSingleThreadExecutor();
		current = defaultVoice(engine);
		super.onCreate();
		prepare(current);
	}

	@Override
	public void onDestroy() {
		engine.stop();
		loader.shutdown();
		super.onDestroy();
	}

	/** Load the voice's language on another thread, so that the first speech need not wait for it. */
	private void prepare(final Engine.VoiceInfo voice) {
		final Engine.Prefs prefs = prefs(this);
		try {
			loader.execute(new Runnable() {
				@Override
				public void run() {
					engine.prepare(voice, prefs);
				}
			});
		} catch (RuntimeException e) {
			// shutting down: nothing to load for
		}
	}

	@Override
	protected int onIsLanguageAvailable(String lang, String country, String variant) {
		// the same numbers as TextToSpeech.LANG_AVAILABLE and its kin
		return Engine.available(engine.voices(), lang, country, variant);
	}

	@Override
	protected String[] onGetLanguage() {
		Engine.VoiceInfo v = current;
		return new String[] {v.iso3Language, v.iso3Country, v.variant};
	}

	@Override
	protected int onLoadLanguage(String lang, String country, String variant) {
		int result = Engine.available(engine.voices(), lang, country, variant);
		if (result >= 0) {
			Engine.VoiceInfo v = Engine.find(engine.voices(), lang, country, variant);
			if (v != null) {
				current = v;
				prepare(v);
			}
		}
		return result;
	}

	@Override
	public List<Voice> onGetVoices() {
		List<Voice> out = new ArrayList<Voice>();
		for (Engine.VoiceInfo v : engine.voices())
			out.add(new Voice(v.name, v.locale, Voice.QUALITY_NORMAL, Voice.LATENCY_VERY_LOW, false, new HashSet<String>()));
		return out;
	}

	@Override
	public int onIsValidVoiceName(String name) {
		return Engine.byName(engine.voices(), name) != null ? TextToSpeech.SUCCESS : TextToSpeech.ERROR;
	}

	@Override
	public int onLoadVoice(String name) {
		Engine.VoiceInfo v = Engine.byName(engine.voices(), name);
		if (v == null)
			return TextToSpeech.ERROR;
		current = v;
		prepare(v);
		return TextToSpeech.SUCCESS;
	}

	@Override
	public String onGetDefaultVoiceNameFor(String lang, String country, String variant) {
		Engine.VoiceInfo v = Engine.find(engine.voices(), lang, country, variant);
		return v == null ? null : v.name;
	}

	@Override
	protected void onStop() {
		engine.stop();
	}

	@Override
	protected void onSynthesizeText(SynthesisRequest request, final SynthesisCallback callback) {
		Engine.VoiceInfo voice = Engine.byName(engine.voices(), request.getVoiceName());
		if (voice == null)
			voice = Engine.find(engine.voices(), request.getLanguage(), request.getCountry(), request.getVariant());
		if (voice == null) {
			callback.error(TextToSpeech.ERROR_INVALID_REQUEST);
			return;
		}
		CharSequence text = request.getCharSequenceText();
		if (text == null)
			text = "";
		if (callback.start(engine.sampleRate(), AudioFormat.ENCODING_PCM_16BIT, 1) != TextToSpeech.SUCCESS)
			return;
		final int most = Math.max(callback.getMaxBufferSize(), 2) & ~1;
		final boolean ranges = Build.VERSION.SDK_INT >= 26;
		final int[] frames = {0};
		int result = engine.speak(text, voice, request.getSpeechRate(), request.getPitch(), ranges, prefs(this), new Engine.Output() {
			@Override
			public boolean audio(byte[] data, int length) {
				for (int at = 0; at < length;) {
					int n = Math.min(most, length - at);
					if (callback.audioAvailable(data, at, n) != TextToSpeech.SUCCESS)
						return true; // stopped
					at += n;
				}
				frames[0] += length / 2;
				return false;
			}

			@Override
			public void range(int start, int end) {
				if (ranges)
					callback.rangeStart(frames[0], start, end);
			}
		});
		if (result < 0)
			callback.error(TextToSpeech.ERROR_SYNTHESIS);
		else
			callback.done();
	}
}
