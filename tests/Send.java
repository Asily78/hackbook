// SPDX-License-Identifier: GPL-3.0-or-later
// Sends a made-up report the way My Mac does. Send ADDRESS   (tests/report.mjs starts it)
package io.github.asily78.mymac;

public final class Send {
	public static void main(String[] a) {
		String[][] all = {{"bd_addr:11:22:33:44:55:66, id:11:22:33:44:55:66", "bd_addr:(address), id:(address)"}, {"SSID=\"My home\" ssid: cafe", "SSID=(name) ssid: (name)"},
			{"serial number: ABCDEF12345", "serial number: (serial)"}, {"to 192.168.1.20 now\nfirmware 1.2.3.4", "to (address) now\nfirmware 1.2.3.4"}, {"fe80::1234:5678 a.b@c.example.com", "(address) (mail)"}};
		for (String[] s : all)
			if (!Report.clean(s[0]).equals(s[1])) {
				System.out.println("not clean: " + Report.clean(s[0]));
				return;
			}
		try {
			Report.send(a[0], "27.2", "MacBook Air", "It froze \"twice\"\\\nö a@b.example.com", "driver.gpu yes\n", "wlan0 11:22:33:44:55:66\n\u0001".repeat(5000));
			System.out.println("sent");
		} catch (java.io.IOException e) {
			System.out.println("not sent");
		}
	}
}
