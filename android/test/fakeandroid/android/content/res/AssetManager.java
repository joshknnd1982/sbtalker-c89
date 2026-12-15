package android.content.res;

import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.util.HashMap;
import java.util.Map;

/** Assets come from folders on disk: asset folder name to real folder. */
public class AssetManager {
	public static final Map<String, File> folders = new HashMap<String, File>();

	public InputStream open(String name) throws IOException {
		int slash = name.indexOf('/');
		File folder = slash < 0 ? null : folders.get(name.substring(0, slash));
		if (folder == null)
			throw new IOException("no asset " + name);
		return new FileInputStream(new File(folder, name.substring(slash + 1)));
	}
}
