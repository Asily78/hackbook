// SPDX-License-Identifier: GPL-3.0-or-later
package io.github.asily78.mymac;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.job.JobInfo;
import android.app.job.JobParameters;
import android.app.job.JobScheduler;
import android.app.job.JobService;
import android.content.BroadcastReceiver;
import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;

/** Looks for an update once a day and says so. It loads nothing by itself. */
public final class Daily extends JobService {
	private static final String KEPT = "app", ON = "search";

	/** Starts it when Android has started */
	public static final class Start extends BroadcastReceiver {
		@Override
		public void onReceive(Context c, Intent i) {
			plan(c);
		}
	}

	static boolean on(Context c) {
		return c.getSharedPreferences(KEPT, Context.MODE_PRIVATE).getBoolean(ON, true);
	}

	static void set(Context c, boolean on) {
		c.getSharedPreferences(KEPT, Context.MODE_PRIVATE).edit().putBoolean(ON, on).apply();
		plan(c);
	}

	private static void plan(Context c) {
		JobScheduler all = c.getSystemService(JobScheduler.class);
		if (!on(c))
			all.cancel(1);
		else if (all.getPendingJob(1) == null)
			all.schedule(new JobInfo.Builder(1, new ComponentName(c, Daily.class)).setPeriodic(24 * 3600000L).setRequiredNetworkType(JobInfo.NETWORK_TYPE_ANY).setPersisted(true).build());
	}

	@Override
	public boolean onStartJob(JobParameters p) {
		new Thread(() -> {
			try {
				Update u = Update.find(this);
				String now = Helper.get().getOrDefault("update.version", "");
				if (u != null && !now.isEmpty() && u.newer(now))
					say(u.version);
			} catch (Exception e) {
				// Tomorrow again
			}
			jobFinished(p, false);
		}).start();
		return true;
	}

	@Override
	public boolean onStopJob(JobParameters p) {
		return false;
	}

	private void say(String version) {
		NotificationManager m = getSystemService(NotificationManager.class);
		m.createNotificationChannel(new NotificationChannel("updates", "Updates", NotificationManager.IMPORTANCE_DEFAULT));
		Intent i = new Intent(this, Main.class).putExtra("page", Main.UPDATES);
		m.notify(1, new Notification.Builder(this, "updates").setSmallIcon(R.drawable.update).setContentTitle("Hackbook " + version + " is here").setContentText("Click to see what is new")
			.setAutoCancel(true).setContentIntent(PendingIntent.getActivity(this, 0, i, PendingIntent.FLAG_IMMUTABLE | PendingIntent.FLAG_UPDATE_CURRENT)).build());
	}
}
