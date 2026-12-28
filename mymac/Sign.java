// SPDX-License-Identifier: GPL-3.0-or-later
import com.android.apksig.ApkSigner;
import com.android.apksig.ApkVerifier;
import java.io.File;
import java.io.FileInputStream;
import java.security.KeyStore;
import java.security.PrivateKey;
import java.security.cert.X509Certificate;
import java.util.List;

class Sign {
	public static void main(String[] a) throws Exception {
		KeyStore k = KeyStore.getInstance("PKCS12");
		k.load(new FileInputStream(a[2]), "hackbook".toCharArray());
		ApkSigner.SignerConfig who = new ApkSigner.SignerConfig.Builder("app", (PrivateKey) k.getKey("app", "hackbook".toCharArray()), List.of((X509Certificate) k.getCertificate("app"))).build();
		new ApkSigner.Builder(List.of(who)).setInputApk(new File(a[0])).setOutputApk(new File(a[1])).setV1SigningEnabled(false).setV2SigningEnabled(true).setV3SigningEnabled(true).setV4SigningEnabled(false).setAlignmentPreserved(false).build().sign();
		if (!new ApkVerifier.Builder(new File(a[1])).build().verify().isVerified())
			throw new Exception("the signature is not right");
	}
}
