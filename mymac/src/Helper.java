// SPDX-License-Identifier: GPL-3.0-or-later
package io.github.asily78.mymac;

import android.net.LocalSocket;
import android.net.LocalSocketAddress;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.util.HashMap;
import java.util.Map;

/** Talks to system/mac.c. Never on the main thread. */
final class Helper {
	static Map<String, String> get() {
		Map<String, String> all = new HashMap<>();
		for (String line : ask("get").split("\n")) {
			int at = line.indexOf(' ');
			if (at > 0)
				all.put(line.substring(0, at), line.substring(at + 1));
		}
		return all;
	}

	static boolean set(String name, String value) {
		return ask("set " + name + " " + value).startsWith("yes");
	}

	/** One word: undo, test or restart */
	static boolean tell(String word) {
		return ask(word).startsWith("yes");
	}

	/** The latest messages of the system, for Report */
	static String log() {
		return ask("log");
	}

	/** Hands over a new system. What went wrong, or "yes" */
	static String update(File f, Update u, String kernel) {
		return ask("update " + u.size + " " + u.sum + " " + u.version + " " + kernel, f).trim();
	}

	private static String ask(String what) {
		return ask(what, null);
	}

	private static String ask(String what, File more) {
		try (LocalSocket s = new LocalSocket()) {
			s.connect(new LocalSocketAddress("hackbook.mymac"));
			s.getOutputStream().write((what + "\n").getBytes());
			if (more != null)
				try (InputStream f = new FileInputStream(more)) {
					f.transferTo(s.getOutputStream());
				} catch (IOException e) {
					// The helper has already said why it stopped
				}
			InputStream in = s.getInputStream();
			ByteArrayOutputStream all = new ByteArrayOutputStream();
			byte[] b = new byte[4096];
			for (int n; (n = in.read(b)) > 0; )
				all.write(b, 0, n);
			return all.toString();
		} catch (IOException e) {
			return "";
		}
	}
}
