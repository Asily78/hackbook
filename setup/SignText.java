// SPDX-License-Identifier: GPL-3.0-or-later
import java.io.FileInputStream;
import java.nio.file.Files;
import java.nio.file.Path;
import java.security.KeyStore;
import java.security.PrivateKey;
import java.security.Signature;

/** SignText KEY IN OUT: signs the text of an update with the key of the app */
class SignText {
	public static void main(String[] a) throws Exception {
		KeyStore k = KeyStore.getInstance("PKCS12");
		k.load(new FileInputStream(a[0]), "hackbook".toCharArray());
		Signature s = Signature.getInstance("SHA256withECDSA");
		s.initSign((PrivateKey) k.getKey("app", "hackbook".toCharArray()));
		s.update(Files.readAllBytes(Path.of(a[1])));
		Files.write(Path.of(a[2]), s.sign());
	}
}
