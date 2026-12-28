// SPDX-License-Identifier: GPL-3.0-or-later
package io.github.asily78.mymac;

import android.content.Context;
import android.content.pm.PackageManager;
import android.os.SystemProperties;
import java.io.ByteArrayInputStream;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileNotFoundException;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.net.URLConnection;
import java.security.GeneralSecurityException;
import java.security.MessageDigest;
import java.security.Signature;
import java.security.cert.CertificateFactory;
import java.util.Arrays;
import java.util.HexFormat;
import java.util.List;
import java.util.function.IntConsumer;

/** A newer hackbook on the project's page. setup/update.py makes the three files: update.txt, its signature and the system
 * itself. The signature has to be from the key this app is signed with, so it does not matter who hands the files over. */
final class Update {
	private static final String FROM = "https://github.com/Asily78/hackbook/releases/latest/download/";
	private static final int MOST = 1 << 30;

	String version = "", file = "", sum = "", notes = "";
	List<String> kernels = List.of();
	long size;

	/** The newest one, or null when nothing has been published */
	static Update find(Context c) throws IOException, GeneralSecurityException {
		byte[] text, sign;
		try {
			text = read("update.txt");
			sign = read("update.sig");
		} catch (FileNotFoundException e) {
			return null;
		}
		byte[] own = c.getPackageManager().getPackageInfo(c.getPackageName(), PackageManager.GET_SIGNING_CERTIFICATES).signingInfo.getApkContentsSigners()[0].toByteArray();
		Signature s = Signature.getInstance("SHA256withECDSA");
		s.initVerify(CertificateFactory.getInstance("X.509").generateCertificate(new ByteArrayInputStream(own)).getPublicKey());
		s.update(text);
		if (!s.verify(sign))
			throw new GeneralSecurityException();
		Update u = new Update();
		StringBuilder notes = new StringBuilder();
		for (String line : new String(text, "UTF-8").split("\n")) {
			int at = line.indexOf(' ');
			String v = line.substring(at + 1);
			switch (at < 0 ? "" : line.substring(0, at)) {
				case "version" -> u.version = v;
				case "file" -> u.file = v;
				case "sum" -> u.sum = v;
				case "size" -> u.size = Long.parseLong(v);
				case "kernels" -> u.kernels = Arrays.asList(v.split(" "));
				case "note" -> notes.append(notes.length() > 0 ? "\n" : "").append("•  ").append(v);
				default -> { }
			}
		}
		u.notes = notes.toString();
		if (!u.version.matches("[0-9.]{1,20}") || !u.file.matches("[A-Za-z0-9._-]+") || !u.sum.matches("[0-9a-f]{64}") || u.size <= 0 || u.size > MOST)
			throw new GeneralSecurityException();
		return u;
	}

	boolean newer(String than) {
		String[] a = version.split("\\."), b = than.trim().split("\\.");
		for (int i = 0; i < Math.max(a.length, b.length); i++) {
			int x = part(a, i), y = part(b, i);
			if (x != y)
				return x > y;
		}
		return false;
	}

	private static int part(String[] a, int i) {
		try {
			return i < a.length ? Integer.parseInt(a[i]) : 0;
		} catch (NumberFormatException e) {
			return 0;
		}
	}

	/** Loads the system into the app's own folder */
	File load(File folder, IntConsumer percent) throws IOException, GeneralSecurityException {
		File to = new File(folder, "update.img");
		MessageDigest d = MessageDigest.getInstance("SHA-256");
		long have = 0;
		try (InputStream in = open(file); OutputStream out = new FileOutputStream(to)) {
			byte[] b = new byte[1 << 17];
			for (int n; (n = in.read(b)) > 0 && have <= size; percent.accept((int) (100 * have / size))) {
				d.update(b, 0, n);
				out.write(b, 0, n);
				have += n;
			}
		}
		if (have != size || !HexFormat.of().formatHex(d.digest()).equals(sum)) {
			to.delete();
			throw new IOException();
		}
		return to;
	}

	private static byte[] read(String name) throws IOException {
		try (InputStream in = open(name)) {
			ByteArrayOutputStream all = new ByteArrayOutputStream();
			byte[] b = new byte[8192];
			for (int n; (n = in.read(b)) > 0 && all.size() < 1 << 16; )
				all.write(b, 0, n);
			return all.toByteArray();
		}
	}

	private static InputStream open(String name) throws IOException {
		URLConnection c = new URL(SystemProperties.get("debug.hackbook.update", FROM) + name).openConnection();	// The tests have their own
		c.setConnectTimeout(15000);
		c.setReadTimeout(30000);
		if (c instanceof HttpURLConnection h && h.getResponseCode() == 404)
			throw new FileNotFoundException();
		return c.getInputStream();
	}
}
