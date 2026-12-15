package io.github.joshknnd1982.tts;

import android.content.Intent;
import android.content.SharedPreferences;
import android.net.Uri;
import android.os.Bundle;
import android.preference.CheckBoxPreference;
import android.preference.EditTextPreference;
import android.preference.ListPreference;
import android.preference.Preference;
import android.preference.PreferenceActivity;
import android.preference.PreferenceCategory;
import android.preference.PreferenceManager;
import android.preference.PreferenceScreen;
import android.speech.tts.TextToSpeech;
import android.text.InputType;
import android.widget.Toast;

import java.io.ByteArrayOutputStream;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;

/**
 * The settings of the engine: a plain list that a screen reader reads top to bottom.
 * Numbers are typed, choices are picked from a list. Built from Engine.settings(),
 * so both engines share this screen. The old preference classes of Android are used
 * on purpose: they need no extra library and work from Android 5 on.
 */
@SuppressWarnings("deprecation")
public class SettingsActivity extends PreferenceActivity {
	private static final int IMPORT = 1, EXPORT = 2;
	private static final String DICTIONARY = "dictionary";

	private Engine engine;
	private TextToSpeech tts;
	private boolean ttsReady;

	@Override
	protected void onCreate(Bundle state) {
		super.onCreate(state);
		engine = TtsService.engine(this);
		setTitle(engine.name());
		build();
	}

	@Override
	protected void onDestroy() {
		if (tts != null)
			tts.shutdown();
		super.onDestroy();
	}

	private void say(String message) {
		Toast.makeText(this, message, Toast.LENGTH_LONG).show();
	}

	private SharedPreferences stored() {
		return PreferenceManager.getDefaultSharedPreferences(this);
	}

	private void build() {
		PreferenceScreen screen = getPreferenceManager().createPreferenceScreen(this);
		setPreferenceScreen(screen);
		boolean hasDictionary = false;

		PreferenceCategory use = new PreferenceCategory(this);
		use.setTitle("Use");
		screen.addPreference(use);
		use.addPreference(action("Speak a test sentence", "Speaks with this engine and these settings.", new Runnable() {
			@Override
			public void run() {
				test();
			}
		}));
		use.addPreference(action("Android's text-to-speech settings",
			"Opens the place where you make " + engine.name() + " the voice of the phone.", new Runnable() {
				@Override
				public void run() {
					try {
						startActivity(new Intent("com.android.settings.TTS_SETTINGS"));
					} catch (RuntimeException e) {
						say("Open Settings, then Accessibility, then Text-to-speech output.");
					}
				}
			}));

		PreferenceCategory voice = new PreferenceCategory(this);
		voice.setTitle("Voice");
		screen.addPreference(voice);
		for (Engine.Setting s : engine.settings()) {
			if (s.key.equals(DICTIONARY))
				hasDictionary = true;
			voice.addPreference(preference(s));
		}

		PreferenceCategory more = new PreferenceCategory(this);
		more.setTitle("More");
		screen.addPreference(more);
		if (hasDictionary) {
			more.addPreference(action("Import the dictionary from a file", "Replaces the dictionary with the text of a file.", new Runnable() {
				@Override
				public void run() {
					pick(new Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType("text/*"), IMPORT);
				}
			}));
			more.addPreference(action("Export the dictionary to a file", "Writes the dictionary to a text file.", new Runnable() {
				@Override
				public void run() {
					pick(new Intent(Intent.ACTION_CREATE_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType("text/plain")
						.putExtra(Intent.EXTRA_TITLE, "dictionary.txt"), EXPORT);
				}
			}));
		}
		more.addPreference(action("Reset the settings", hasDictionary ? "Everything goes back to its first value. The dictionary is kept."
			: "Everything goes back to its first value.", new Runnable() {
				@Override
				public void run() {
					String dictionary = stored().getString(DICTIONARY, "");
					SharedPreferences.Editor editor = stored().edit().clear();
					if (!dictionary.isEmpty())
						editor.putString(DICTIONARY, dictionary);
					editor.commit();
					build();
					say("The settings are reset.");
				}
			}));
		String version = "";
		try {
			version = getPackageManager().getPackageInfo(getPackageName(), 0).versionName;
		} catch (Exception e) {
			version = "";
		}
		Preference about = new Preference(this);
		about.setTitle("About " + engine.name());
		about.setSummary("Version " + version + ". " + engine.voices().size() + " voices. Free software; the source is on GitHub, joshknnd1982.");
		about.setSelectable(false);
		more.addPreference(about);
	}

	private Preference action(String title, String summary, final Runnable run) {
		Preference p = new Preference(this);
		p.setTitle(title);
		p.setSummary(summary);
		p.setOnPreferenceClickListener(new Preference.OnPreferenceClickListener() {
			@Override
			public boolean onPreferenceClick(Preference preference) {
				run.run();
				return true;
			}
		});
		return p;
	}

	private void pick(Intent intent, int code) {
		try {
			startActivityForResult(intent, code);
		} catch (RuntimeException e) {
			say("This phone has no file picker.");
		}
	}

	private static String label(Engine.Setting s, String value) {
		for (int i = 0; i < s.values.length; i++)
			if (s.values[i].equals(value))
				return s.labels[i];
		return value;
	}

	private static String summary(Engine.Setting s, String value) {
		switch (s.type) {
		case Engine.Setting.NUMBER:
			return value + ". " + s.help + " From " + s.min + " to " + s.max + ".";
		case Engine.Setting.CHOICE:
			return label(s, value) + ". " + s.help;
		case Engine.Setting.TEXT:
			int lines = value.trim().isEmpty() ? 0 : value.trim().split("\n").length;
			return (lines == 0 ? "Empty. " : lines == 1 ? "1 line. " : lines + " lines. ") + s.help;
		default:
			return s.help;
		}
	}

	private Preference preference(final Engine.Setting s) {
		final Preference p;
		String now;
		if (s.type == Engine.Setting.SWITCH) {
			CheckBoxPreference box = new CheckBoxPreference(this);
			box.setDefaultValue(Boolean.valueOf(s.def));
			p = box;
			now = s.def;
		} else if (s.type == Engine.Setting.CHOICE) {
			ListPreference list = new ListPreference(this);
			list.setEntries(s.labels);
			list.setEntryValues(s.values);
			list.setDefaultValue(s.def);
			list.setDialogTitle(s.title);
			p = list;
			now = stored().getString(s.key, s.def);
		} else {
			EditTextPreference edit = new EditTextPreference(this);
			edit.setDefaultValue(s.def);
			edit.setDialogTitle(s.title);
			if (s.type == Engine.Setting.NUMBER) {
				edit.setDialogMessage(s.help + " Type a number from " + s.min + " to " + s.max + ".");
				edit.getEditText().setInputType(InputType.TYPE_CLASS_NUMBER);
				edit.getEditText().setSelectAllOnFocus(true);
			} else {
				edit.setDialogMessage(s.help);
				edit.getEditText().setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_MULTI_LINE
					| InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS);
				edit.getEditText().setMinLines(6);
			}
			p = edit;
			now = stored().getString(s.key, s.def);
		}
		p.setKey(s.key);
		p.setTitle(s.title);
		p.setPersistent(true);
		p.setSummary(summary(s, now));
		p.setOnPreferenceChangeListener(new Preference.OnPreferenceChangeListener() {
			@Override
			public boolean onPreferenceChange(Preference preference, Object value) {
				String text = String.valueOf(value);
				if (s.type == Engine.Setting.NUMBER) {
					int number;
					try {
						number = Integer.parseInt(text.trim());
					} catch (NumberFormatException e) {
						number = s.min - 1;
					}
					if (number < s.min || number > s.max) {
						say(s.title + ": type a number from " + s.min + " to " + s.max + ".");
						return false;
					}
				}
				preference.setSummary(summary(s, text));
				return true;
			}
		});
		return p;
	}

	/** Speak a sentence with this engine, whatever the phone's own voice is. */
	private void test() {
		if (tts != null && ttsReady) {
			speakTest();
			return;
		}
		if (tts != null)
			return; // still starting
		tts = new TextToSpeech(this, new TextToSpeech.OnInitListener() {
			@Override
			public void onInit(int status) {
				if (status != TextToSpeech.SUCCESS) {
					say("The engine did not start.");
					tts = null;
					return;
				}
				ttsReady = true;
				speakTest();
			}
		}, getPackageName());
	}

	private void speakTest() {
		Engine.VoiceInfo v = TtsService.defaultVoice(engine);
		tts.setLanguage(v.locale);
		tts.speak(engine.sampleText(v), TextToSpeech.QUEUE_FLUSH, null, "test");
	}

	@Override
	protected void onActivityResult(int request, int result, Intent data) {
		super.onActivityResult(request, result, data);
		if (result != RESULT_OK || data == null || data.getData() == null)
			return;
		Uri uri = data.getData();
		try {
			if (request == IMPORT) {
				InputStream in = getContentResolver().openInputStream(uri);
				ByteArrayOutputStream out = new ByteArrayOutputStream();
				try {
					byte[] buffer = new byte[16384];
					int n;
					while ((n = in.read(buffer)) > 0 && out.size() < (1 << 20))
						out.write(buffer, 0, n);
				} finally {
					in.close();
				}
				String text = new String(out.toByteArray(), StandardCharsets.UTF_8);
				if (text.startsWith("﻿"))
					text = text.substring(1);
				stored().edit().putString(DICTIONARY, text).commit();
				build();
				say("The dictionary was read from the file.");
			} else if (request == EXPORT) {
				OutputStream out = getContentResolver().openOutputStream(uri);
				try {
					out.write(stored().getString(DICTIONARY, "").getBytes(StandardCharsets.UTF_8));
				} finally {
					out.close();
				}
				say("The dictionary was written to the file.");
			}
		} catch (Exception e) {
			say("That did not work: " + e.getMessage());
		}
	}
}
