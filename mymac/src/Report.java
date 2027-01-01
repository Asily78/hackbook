// SPDX-License-Identifier: GPL-3.0-or-later
package io.github.asily78.mymac;

import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.OutputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.nio.charset.StandardCharsets;
import java.util.zip.Deflater;
import java.util.zip.DeflaterOutputStream;

/** Sends the latest messages of the system to the project, only after the person ticked that and clicked Send.
 * The same as setup/Sent.swift and Disk.clean in setup/Disk.swift. Nothing of Android in here, so tests/report.mjs can run it. */
final class Report {
	static final String PLACE = "https://report.hackbook-report.workers.dev/";
	private static final int MOST = 3 << 20;
	private static final String[][] RULES = {
		{"(?i)(\\b[a-z_]*ssid\\b\\s*[=:]?\\s*)\"[^\"\\n]*\"", "$1(name)"},
		{"(?i)(\\b[a-z_]*ssid\\s*[=:]\\s*)(?!\\(name\\))[^\\s,;\"}\\])]+", "$1(name)"},
		{"(?i)(?<![.\\w])(serial(?:no|[ _-]?number)?\\s*[=:]\\s*)\"?[\\w-]{6,}\"?", "$1(serial)"},
		{"(?i)(?:(?<![\\w:])|(?<=[a-z_]{3}:)|(?<=\\bid:))[0-9a-f]{2}(?::[0-9a-fx]{2}){5}(?![\\w:])", "(address)"},
		{"(?i)(?<![\\w:.])(?:2[0-9a-f]{3}|3[0-9a-f]{3}|fe80|f[cd][0-9a-f]{2})(?::[0-9a-f]{0,4}){2,7}(?![\\w:])", "(address)"},
		{"[A-Za-z0-9._%+-]+@[A-Za-z0-9-]+(?:\\.[A-Za-z0-9-]+)*\\.[A-Za-z]{2,}(?![\\w.])", "(mail)"},
	};

	static String clean(String s) {
		for (String[] r : RULES)
			s = s.replaceAll(r[0], r[1]);
		StringBuilder b = new StringBuilder();
		for (String line : s.split("\n", -1))	/* The versions of firmware look like addresses */
			b.append(b.isEmpty() ? "" : "\n").append(line.matches("(?i).*(firmware|version|\\bfw\\b|kernel|build).*") ? line : line.replaceAll("(?<![\\w.])(?:\\d{1,3}\\.){3}\\d{1,3}(?![\\w.])", "(address)"));
		return b.toString();
	}

	private static String quoted(String s) {
		StringBuilder b = new StringBuilder("\"");
		for (char c : s.toCharArray())
			if (c == '"' || c == '\\')
				b.append('\\').append(c);
			else if (c < 32)
				b.append(String.format("\\u%04x", (int) c));
			else
				b.append(c);
		return b.append('"').toString();
	}

	static void send(String place, String hackbook, String mac, String words, String state, String log) throws IOException {
		words = clean(words.substring(0, Math.min(words.length(), 2000)));
		String all = "{\"hackbook\":" + quoted(hackbook) + ",\"mac\":" + quoted(mac) + ",\"macos\":\"\",\"words\":" + quoted(words)
			+ ",\"files\":{\"State.txt\":" + quoted(clean(state)) + ",\"Now.txt\":" + quoted(clean(log)) + "}}";
		ByteArrayOutputStream packed = new ByteArrayOutputStream();
		try (OutputStream o = new DeflaterOutputStream(packed, new Deflater(9, true))) {
			o.write(all.getBytes(StandardCharsets.UTF_8));
		}
		if (packed.size() > MOST)
			throw new IOException();
		HttpURLConnection c = (HttpURLConnection) new URL(place).openConnection();
		c.setConnectTimeout(15000);
		c.setReadTimeout(30000);
		c.setRequestMethod("POST");
		c.setRequestProperty("Content-Type", "application/octet-stream");
		c.setRequestProperty("User-Agent", "Hackbook");
		c.setDoOutput(true);
		c.setFixedLengthStreamingMode(packed.size());
		try (OutputStream o = c.getOutputStream()) {
			packed.writeTo(o);
		}
		if (c.getResponseCode() != 200)
			throw new IOException();
	}
}
