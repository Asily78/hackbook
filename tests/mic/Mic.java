// SPDX-License-Identifier: GPL-3.0-or-later
// Records what feed.c plays and counts what is missing: Mic SECONDS. The first second is not counted, a recording has to start
import android.media.*;
public class Mic {
  public static void main(String[] a) throws Exception {
    android.os.Looper.prepareMainLooper();
    int seconds = Integer.parseInt(a[0]), rate = 48000;
    AudioFormat f = new AudioFormat.Builder().setEncoding(AudioFormat.ENCODING_PCM_FLOAT).setSampleRate(rate).setChannelIndexMask(7).build();
    android.content.Context c = (android.content.Context) Class.forName("android.app.ActivityThread").getMethod("getSystemContext").invoke(Class.forName("android.app.ActivityThread").getMethod("systemMain").invoke(null));
    AudioRecord r = new AudioRecord.Builder().setContext(c.createPackageContext("com.android.shell", 0)).setAudioSource(MediaRecorder.AudioSource.UNPROCESSED).setAudioFormat(f).setBufferSizeInBytes(rate * 12).build();
    r.startRecording();
    float[] b = new float[480 * 3];
    long got = 0, silent = 0, lost = 0, jumps = 0, last = -1;
    while (got < (long) seconds * rate) {
      int n = r.read(b, 0, b.length, AudioRecord.READ_BLOCKING);
      if (n <= 0) { System.out.println("error " + n); System.exit(1); }
      for (int i = 0; i < n; i += 3, got++) {
        long v = Math.round(b[i] * (double) (1 << 21)) - 1;
        if (got < rate) { last = v; continue; }
        if (v < 0) { silent++; continue; }
        if (last >= 0 && v != (last + 1) % (1 << 20)) { jumps++; lost += Math.floorMod(v - last - 1, 1 << 20); }
        last = v;
      }
    }
    r.stop();
    System.out.println("microphone: " + (got - rate) + " frames, " + silent + " silent, " + lost + " lost in " + jumps + " jumps");
    System.exit(0);
  }
}
