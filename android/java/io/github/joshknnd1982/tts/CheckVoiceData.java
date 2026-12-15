package io.github.joshknnd1982.tts;

import android.app.Activity;
import android.content.Intent;
import android.os.Bundle;
import android.speech.tts.TextToSpeech;

import java.util.ArrayList;

/** Answers Android's question "which voices are installed?": all of them, they are in the app. */
public class CheckVoiceData extends Activity {
	@Override
	protected void onCreate(Bundle state) {
		super.onCreate(state);
		ArrayList<String> available = new ArrayList<String>();
		for (Engine.VoiceInfo v : TtsService.engine(this).voices()) {
			String code = v.iso3Language + "-" + v.iso3Country + (v.variant.isEmpty() ? "" : "-" + v.variant);
			if (!available.contains(code))
				available.add(code);
		}
		Intent result = new Intent();
		result.putStringArrayListExtra(TextToSpeech.Engine.EXTRA_AVAILABLE_VOICES, available);
		result.putStringArrayListExtra(TextToSpeech.Engine.EXTRA_UNAVAILABLE_VOICES, new ArrayList<String>());
		setResult(TextToSpeech.Engine.CHECK_VOICE_DATA_PASS, result);
		finish();
	}
}
