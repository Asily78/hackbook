// SPDX-License-Identifier: GPL-3.0-or-later
package io.github.asily78.mymac;

import android.app.Activity;
import android.app.ActivityManager;
import android.content.Intent;
import android.content.res.ColorStateList;
import android.content.res.Configuration;
import android.graphics.Typeface;
import android.os.Build;
import android.os.Bundle;
import android.os.Environment;
import android.os.Handler;
import android.os.Looper;
import android.os.StatFs;
import android.os.SystemClock;
import android.os.SystemProperties;
import android.text.Editable;
import android.text.InputFilter;
import android.text.TextWatcher;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.widget.CheckBox;
import android.widget.EditText;
import android.widget.FrameLayout;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.function.Consumer;

/** The settings of the Mac that Android does not know, and what its parts are doing. */
public final class Main extends Activity {
	private static final String[] NAMES = {"Overview", "Display", "Keyboard", "Power", "Drivers", "Updates"};
	private static final int[] ICONS = {R.drawable.mac, R.drawable.display, R.drawable.keyboard, R.drawable.battery, R.drawable.drivers, R.drawable.update};
	static final int UPDATES = 5;

	private final Handler ui = new Handler(Looper.getMainLooper());
	private final Runnable again = this::ask;
	private final ExecutorService work = Executors.newSingleThreadExecutor();
	private final List<Consumer<Map<String, String>>> parts = new ArrayList<>();
	private Map<String, String> now = new HashMap<>();
	private Look look;
	private LinearLayout page;
	private ScrollView scroll;
	private int at, shown = -1;
	private boolean visible;
	private long all, idle;
	private int load = -1;

	@Override
	protected void onCreate(Bundle state) {
		super.onCreate(state);
		at = state != null ? state.getInt("page") : getIntent().getIntExtra("page", 0);
		if (at < 0 || at >= NAMES.length)
			at = 0;
		build();
	}

	@Override
	protected void onNewIntent(Intent i) {
		super.onNewIntent(i);
		int wanted = i.getIntExtra("page", at);
		if (wanted >= 0 && wanted < NAMES.length) {
			at = wanted;
			build();
		}
	}

	@Override
	protected void onSaveInstanceState(Bundle state) {
		super.onSaveInstanceState(state);
		state.putInt("page", at);
	}

	@Override
	public void onConfigurationChanged(Configuration c) {
		super.onConfigurationChanged(c);
		build();
	}

	@Override
	protected void onResume() {
		super.onResume();
		visible = true;
		ask();
	}

	@Override
	protected void onPause() {
		super.onPause();
		visible = false;
	}

	/** Reads everything again every two seconds while somebody looks at it */
	private void ask() {
		work.execute(() -> {
			Map<String, String> m = Helper.get();
			ui.post(() -> {
				show(m);
				ui.removeCallbacks(again);
				if (visible)
					ui.postDelayed(again, 2000);
			});
		});
	}

	private void show(Map<String, String> m) {
		boolean sensor = on("touch.sensor");
		now = m;
		if (at == 4 && sensor != on("touch.sensor"))	/* The card of Touch ID is only there with a sensor */
			fill();
		long a = number("cpu.all"), i = number("cpu.idle");
		if (all > 0 && a > all)
			load = (int) (100 - 100 * (i - idle) / (a - all));
		if (a > 0) {
			all = a;
			idle = i;
		}
		for (Consumer<Map<String, String>> p : parts)
			p.accept(m);
	}

	private void set(String name, String value) {
		work.execute(() -> {
			boolean done = Helper.set(name, value);
			Map<String, String> m = Helper.get();
			ui.post(() -> {
				show(m);
				if (!done)
					android.widget.Toast.makeText(this, "The Mac did not take this setting", android.widget.Toast.LENGTH_SHORT).show();
			});
		});
	}

	private long number(String name) {
		try {
			return Long.parseLong(now.getOrDefault(name, "-1").trim());
		} catch (NumberFormatException e) {
			return -1;
		}
	}

	private boolean on(String name) {
		return number(name) > 0;
	}

	/** The level that Android shows in its status bar, so that both always say the same. -1 without a battery */
	private long charge() {
		android.content.Intent i = registerReceiver(null, new android.content.IntentFilter(android.content.Intent.ACTION_BATTERY_CHANGED));
		int level = i == null ? -1 : i.getIntExtra("level", -1), of = i == null ? 0 : i.getIntExtra("scale", 0);
		return level < 0 || of <= 0 || number("battery.capacity") < 0 ? -1 : Math.round(100. * level / of);
	}

	// The frame: a navigation rail and one page

	private void build() {
		look = new Look(this);
		LinearLayout all = look.row();
		all.setGravity(Gravity.TOP);
		all.setBackgroundColor(look.back);
		all.setOnApplyWindowInsetsListener((v, in) -> {
			android.graphics.Insets e = in.getInsets(WindowInsets.Type.systemBars() | WindowInsets.Type.captionBar());
			v.setPadding(e.left, e.top, e.right, e.bottom);
			return WindowInsets.CONSUMED;
		});
		LinearLayout rail = look.column();
		rail.setGravity(Gravity.CENTER_HORIZONTAL);
		rail.setPadding(0, look.px(20), 0, 0);
		for (int i = 0; i < NAMES.length; i++)
			rail.addView(place(i));
		all.addView(rail, new LinearLayout.LayoutParams(look.px(96), ViewGroup.LayoutParams.MATCH_PARENT));
		page = look.column();
		page.setPadding(look.px(8), look.px(20), look.px(24), look.px(32));
		scroll = new ScrollView(this);
		scroll.setVerticalScrollBarEnabled(false);
		FrameLayout middle = new FrameLayout(this);
		int most = look.px(880);
		LinearLayout inner = new LinearLayout(this) {
			@Override
			protected void onMeasure(int w, int h) {
				super.onMeasure(View.MeasureSpec.makeMeasureSpec(Math.min(most, View.MeasureSpec.getSize(w)), View.MeasureSpec.EXACTLY), h);
			}
		};
		inner.addView(page, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));
		middle.addView(inner, new FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT, Gravity.CENTER_HORIZONTAL));
		scroll.addView(middle);
		all.addView(scroll, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.MATCH_PARENT, 1));
		setContentView(all);
		int dark = WindowInsetsController.APPEARANCE_LIGHT_STATUS_BARS | WindowInsetsController.APPEARANCE_LIGHT_CAPTION_BARS;	// Dark signs on a light page
		getWindow().getInsetsController().setSystemBarsAppearance(look.dark ? 0 : dark, dark);
		fill();
	}

	private View place(int i) {
		boolean here = i == at;
		LinearLayout l = look.column();
		l.setGravity(Gravity.CENTER_HORIZONTAL);
		LinearLayout pill = look.row();
		pill.setGravity(Gravity.CENTER);
		pill.setBackground(look.touch(here ? look.second : 0, 16, look.onSecond));
		pill.addView(look.icon(ICONS[i], here ? look.onSecond : look.soft, 24));
		l.addView(pill, new LinearLayout.LayoutParams(look.px(56), look.px(32)));
		TextView t = look.words(NAMES[i], 12, here ? look.text : look.soft);
		t.setPadding(0, look.px(4), 0, look.px(16));
		t.setGravity(Gravity.CENTER);
		l.addView(t);
		l.setContentDescription(NAMES[i]);
		l.setFocusable(true);
		l.setSelected(here);
		View.OnClickListener go = v -> {
			if (at != i) {
				at = i;
				build();
			}
		};
		l.setOnClickListener(go);
		pill.setOnClickListener(go);
		pill.setFocusable(false);
		return l;
	}

	private void fill() {
		parts.clear();
		page.removeAllViews();
		TextView title = look.words(at == 0 ? Build.MODEL : NAMES[at], 32, look.text);
		title.setPadding(look.px(8), look.px(8), 0, look.px(20));
		page.addView(title);
		switch (at) {
			case 1 -> display();
			case 2 -> keyboard();
			case 3 -> power();
			case 4 -> drivers();
			case UPDATES -> updates();
			default -> overview();
		}
		for (Consumer<Map<String, String>> p : parts)
			p.accept(now);
		if (shown != at) {
			shown = at;
			page.setAlpha(0);
			page.setTranslationY(look.px(12));
			page.animate().alpha(1).translationY(0).setDuration(220).start();
		}
	}

	private LinearLayout card() {
		LinearLayout l = look.column();
		l.setPadding(look.px(24), look.px(20), look.px(24), look.px(20));
		l.setBackground(look.shape(look.card, 24));
		LinearLayout.LayoutParams p = look.wide();
		p.bottomMargin = look.px(12);
		page.addView(l, p);
		return l;
	}

	private void title(LinearLayout card, String title, String text) {
		card.addView(look.words(title, 16, look.text));
		if (text != null) {
			TextView t = look.words(text, 14, look.soft);
			t.setPadding(0, look.px(4), 0, 0);
			card.addView(t);
		}
	}

	private void change(TextView t, String s) {
		if (!s.contentEquals(t.getText()))
			t.setText(s);
	}

	// Overview

	private void overview() {
		LinearLayout top = look.row();
		top.setPadding(look.px(28), look.px(28), look.px(28), look.px(28));
		top.setBackground(look.shape(look.tint, 28));
		LinearLayout words = look.column();
		words.addView(look.words("Apple M5" + (Build.SOC_MODEL.endsWith("S") ? " Pro" : Build.SOC_MODEL.endsWith("C") ? " Max" : ""), 24, look.onTint));
		ActivityManager.MemoryInfo m = new ActivityManager.MemoryInfo();
		getSystemService(ActivityManager.class).getMemoryInfo(m);
		int gb = (int) Math.ceil(m.totalMem / 1073741824. / 8) * 8;
		StatFs disk = new StatFs(Environment.getDataDirectory().getPath());
		TextView sub = look.words(gb + " GB memory  ·  Android " + Build.VERSION.RELEASE, 14, look.onTint);
		sub.setPadding(0, look.px(6), 0, look.px(18));
		words.addView(sub);
		TextView up = look.words("", 14, look.onTint);
		words.addView(up);
		parts.add(v -> {
			long min = SystemClock.elapsedRealtime() / 60000;
			change(up, "On for " + (min < 60 ? min + " min" : min / 60 + " h " + min % 60 + " min"));
		});
		top.addView(words, look.share(1));
		ImageView mac = look.icon(R.drawable.mac, look.onTint, 112);
		top.addView(mac);
		LinearLayout.LayoutParams p = look.wide();
		p.bottomMargin = look.px(12);
		page.addView(top, p);

		LinearLayout a = pair(), b = pair();
		tile(a, R.drawable.battery, "Battery", (ring, big, small) -> {
			long n = charge();
			ring.set(n / 100f);
			change(big, n < 0 ? "–" : n + "%");
			change(small, n < 0 ? "Not found" : now.getOrDefault("battery.status", ""));
		});
		tile(a, R.drawable.chip, "Processor", (ring, big, small) -> {
			ring.set(Math.max(0, load) / 100f);
			change(big, load < 0 ? "–" : load + "%");
			change(small, number("cpu.khz") > 0 ? String.format(Locale.ROOT, "%.1f GHz, %d cores", number("cpu.khz") / 1e6, number("cpu.count")) : number("cpu.count") + " cores");
		});
		tile(a, R.drawable.warm, "Temperature", (ring, big, small) -> {
			long n = number("cpu.hottest");
			ring.set((n / 1000f - 20) / 90);
			change(big, n < 0 ? "–" : n / 1000 + "°");
			change(small, n < 0 ? "No sensor" : n > 95000 ? "Hot" : n > 70000 ? "Busy" : "Cool");
		});
		tile(b, R.drawable.memory, "Memory", (ring, big, small) -> {
			getSystemService(ActivityManager.class).getMemoryInfo(m);
			double used = (m.totalMem - m.availMem) / 1073741824.;
			ring.set((float) (used * 1073741824. / m.totalMem));
			change(big, String.format(Locale.ROOT, "%.1f GB", used));
			change(small, "of " + gb + " GB in use");
		});
		tile(b, R.drawable.storage, "Storage", (ring, big, small) -> {
			disk.restat(Environment.getDataDirectory().getPath());
			long total = disk.getTotalBytes(), free = disk.getAvailableBytes();
			ring.set(1 - (float) free / total);
			change(big, free / 1000000000 + " GB");
			change(small, "free of " + total / 1000000000 + " GB");
		});
		tile(b, R.drawable.bolt, "Power use", (ring, big, small) -> {
			long n = number("power");
			ring.set(n / 30e6f);
			change(big, n < 0 ? "–" : String.format(Locale.ROOT, "%.1f W", n / 1e6));
			change(small, n < 0 ? "No sensor" : "The whole Mac");
		});
		report();
	}

	private interface Tile { void now(Look.Ring ring, TextView big, TextView small); }

	private LinearLayout pair() {
		LinearLayout l = look.row();
		l.setPadding(0, 0, look.px(-12), 0);
		LinearLayout.LayoutParams p = look.wide();
		p.bottomMargin = look.px(12);
		page.addView(l, p);
		return l;
	}

	private void tile(LinearLayout row, int icon, String name, Tile t) {
		LinearLayout l = look.column();
		l.setPadding(look.px(20), look.px(20), look.px(20), look.px(20));
		l.setBackground(look.shape(look.card, 24));
		FrameLayout f = new FrameLayout(this);
		Look.Ring ring = new Look.Ring(look);
		f.addView(ring, new FrameLayout.LayoutParams(look.px(64), look.px(64)));
		f.addView(look.icon(icon, look.primary, 24), new FrameLayout.LayoutParams(look.px(24), look.px(24), Gravity.CENTER));
		l.addView(f, new LinearLayout.LayoutParams(look.px(64), look.px(64)));
		TextView n = look.words(name, 14, look.soft), big = look.words("–", 24, look.text), small = look.words("", 14, look.soft);
		n.setPadding(0, look.px(16), 0, look.px(2));
		small.setMaxLines(1);
		l.addView(n);
		l.addView(big);
		l.addView(small);
		parts.add(v -> t.now(ring, big, small));
		LinearLayout.LayoutParams p = look.share(1);
		p.setMarginEnd(look.px(12));
		row.addView(l, p);
	}

	// A report to the project. Nothing is sent before the tick, which is never set at first, and the click

	private String words = "", told;
	private boolean writing, agreed, sending;

	private void report() {
		LinearLayout c = card(), buttons = look.row();
		buttons.setPadding(0, look.px(16), 0, 0);
		title(c, "Report a problem", told != null ? told : "Tell the project what went wrong. After a freeze, start macOS and use Last start report in Hackbook Setup instead.");
		if (!writing) {
			buttons.addView(look.button("Write a report", false, () -> report(true, null)));
			c.addView(buttons);
			return;
		}
		EditText e = new EditText(this);
		e.setText(words);
		e.setHint("What went wrong? (optional)");
		e.setTextSize(14);
		e.setTypeface(Typeface.create("google-sans-flex", Typeface.NORMAL));
		e.setTextColor(look.text);
		e.setHintTextColor(look.soft);
		e.setBackground(look.shape(look.back, 12));
		e.setPadding(look.px(16), look.px(14), look.px(16), look.px(14));
		e.setFilters(new InputFilter[] {new InputFilter.LengthFilter(2000)});
		e.setEnabled(!sending);
		e.addTextChangedListener(new TextWatcher() {
			@Override public void beforeTextChanged(CharSequence s, int a, int b, int n) {}
			@Override public void onTextChanged(CharSequence s, int a, int b, int n) {}
			@Override public void afterTextChanged(Editable s) { words = s.toString(); }
		});
		LinearLayout.LayoutParams p = look.wide();
		p.topMargin = look.px(16);
		c.addView(e, p);
		TextView send = look.button(sending ? "Sending…" : "Send", true, this::send);
		CheckBox b = new CheckBox(this);
		b.setText("I want to send this report to the Hackbook project. It has the latest messages of the system, the model of my Mac, the state of its drivers, the version of Hackbook, and what I wrote above. "
			+ "The network names, addresses and serial numbers My Mac recognises are taken out. Only the project can read it, and it is deleted after 90 days.");
		b.setTextSize(14);
		b.setTypeface(Typeface.create("google-sans-flex", Typeface.NORMAL));
		b.setTextColor(look.text);
		b.setButtonTintList(ColorStateList.valueOf(look.primary));
		b.setPadding(look.px(8), 0, 0, 0);
		b.setChecked(agreed);
		b.setEnabled(!sending);
		b.setOnCheckedChangeListener((v, on) -> {
			agreed = on;
			ready(send);
		});
		c.addView(b, p);
		ready(send);
		buttons.addView(send);
		if (!sending)
			buttons.addView(look.button("Not now", false, () -> report(false, null)));
		c.addView(buttons);
	}

	private void ready(TextView send) {
		send.setEnabled(agreed && !sending);
		send.setAlpha(agreed && !sending ? 1 : .38f);
	}

	private void report(boolean open, String said) {
		writing = open;
		agreed = agreed && open && said != null;	/* Each report is asked for anew */
		told = said;
		if (!open)
			words = "";
		if (at == 0)
			fill();
	}

	private void send() {
		if (!agreed || sending)
			return;
		sending = true;
		fill();
		String said = words;
		new Thread(() -> {
			boolean done = false;
			try {
				StringBuilder state = new StringBuilder();
				Map<String, String> m = Helper.get();
				for (String k : new java.util.TreeSet<>(m.keySet()))
					state.append(k).append(' ').append(m.get(k)).append('\n');
				Report.send(SystemProperties.get("debug.hackbook.report", Report.PLACE), m.getOrDefault("update.version", ""), m.getOrDefault("mac.model", Build.MODEL), said, state.toString(), Helper.log());
				done = true;
			} catch (Exception e) {
				// Said below
			}
			boolean sent = done;
			ui.post(() -> {
				sending = false;
				report(!sent, sent ? "Thank you. The report was sent." : "The report was not sent. Check the internet connection and try again.");
			});
		}).start();
	}

	// Display

	private String asked, askedPorts;	/* What was answered since the start */

	private void display() {
		String state = SystemProperties.get("vendor.own.display", "off");
		if (!state.equals("on") || asked != null) {	/* Nothing to choose here as long as it works */
			LinearLayout c = card(), buttons = look.row();
			buttons.setPadding(0, look.px(16), 0, 0);
			if (asked != null)
				title(c, asked, null);
			else if (state.equals("ask")) {
				title(c, "Is the picture all right?", "The display driver is new. It changes the brightness and turns the screen off when the Mac sleeps.");
				buttons.addView(look.button("Yes", true, () -> answer("display", "keep", "The display driver stays on.")));
				buttons.addView(look.button("No", false, () -> answer("display", "off", "The next start is without the display driver.")));
				c.addView(buttons);
			} else {
				title(c, "Brightness does not work", "The display driver did not start on this Mac, so the brightness stays the same.\n\nIf the screen stays black after another try, hold the power button until the Mac turns off, and start it again.");
				buttons.addView(look.button("Try again at the next start", true, () -> answer("display", "try", "Restart when you are ready.")));
				c.addView(buttons);
			}
		}
		monitors(state.equals("on"));
		LinearLayout s = card();
		title(s, "Size, colours and night light", null);
		LinearLayout more = look.row();
		more.setPadding(0, look.px(16), 0, 0);
		more.addView(look.button("Open display settings", false, () -> open(android.provider.Settings.ACTION_DISPLAY_SETTINGS)));
		s.addView(more);
		choice("Camera zoom", "For every app that uses the camera, also video calls.", "zoom", new String[] {"100", "125", "150", "200", "300"}, new String[] {"Wide", "1.25x", "1.5x", "2x", "3x"}, "100");
	}

	/* External monitors belong to the display driver, so they come after it */
	private void monitors(boolean driver) {
		String state = SystemProperties.get("vendor.own.monitors", "off");
		LinearLayout c = card(), buttons = look.row();
		buttons.setPadding(0, look.px(16), 0, 0);
		if (askedPorts != null)
			title(c, askedPorts, null);
		else if (!driver)
			title(c, "USB-C monitors are off", "They need the display driver, and it is not on.");
		else if (state.equals("ask")) {
			title(c, "Are the screens all right?", "This start can use monitors on both USB-C ports. Without an answer the next start is without them.");
			buttons.addView(look.button("Keep it", true, () -> answer("monitors", "keep", "USB-C monitors stay on.")));
			buttons.addView(look.button("Do not use it", false, () -> answer("monitors", "off", "The next start is without USB-C monitors.")));
			c.addView(buttons);
		} else if (state.equals("on")) {
			title(c, "USB-C monitors are on", number("driver.monitors") > 1 ? "A monitor is connected." : "Connect a monitor to one of the two USB-C ports.");
			buttons.addView(look.button("Turn off", false, () -> answer("monitors", "off", "The next start is without USB-C monitors.")));
			c.addView(buttons);
		} else {
			title(c, "USB-C monitors are off", "You can try them at the next start. If the screen stays black, hold the power button until the Mac turns off. The start after that is without them.");
			buttons.addView(look.button("Try at the next start", true, () -> answer("monitors", "try", "Restart when you are ready. After the start this app asks how the screens are.")));
			c.addView(buttons);
		}
	}

	private void answer(String name, String what, String then) {
		work.execute(() -> {
			boolean done = Helper.set(name, what);
			ui.post(() -> {
				String now = done ? then : "The Mac did not take this setting.";
				if (name.equals("monitors"))
					askedPorts = now;
				else if (name.equals("touch"))
					askedFinger = now;
				else if (!name.equals("deep"))
					asked = now;
				fill();
				ask();
			});
		});
	}

	private void open(String what) {
		try {
			startActivity(new Intent(what));
		} catch (RuntimeException e) {
			android.widget.Toast.makeText(this, "These settings are not on this system", android.widget.Toast.LENGTH_SHORT).show();
		}
	}

	// Keyboard and trackpad

	private void keyboard() {
		LinearLayout c = card();
		LinearLayout l = look.row();
		LinearLayout t = look.column();
		title(t, "Light under the keys", "Option with F1 or F2 does the same");
		l.addView(t, look.share(1));
		for (String way : new String[] {"down", "up"}) {
			LinearLayout b = look.badge(way.equals("up") ? R.drawable.up : R.drawable.down, look.second, look.onSecond);
			b.setBackground(look.touch(look.second, 20, look.onSecond));
			b.setContentDescription(way.equals("up") ? "Brighter" : "Darker");
			b.setOnClickListener(v -> set("light", way));
			((LinearLayout.LayoutParams) b.getLayoutParams()).setMarginStart(look.px(8));
			l.addView(b);
		}
		c.addView(l);
		c = card();
		toggle(c, "Use F1 to F12 as function keys", "Hold fn for brightness, sound and the other symbols", "keys", "standard", "media");
		c.addView(look.gap(1, 20));
		toggle(c, "Swap Option and Command", "For fingers that are used to another keyboard", "command", "option", "command");
		choice("Click of the trackpad", null, "click", new String[] {"light", "normal", "firm"}, new String[] {"Light", "Standard", "Firm"}, "normal");
		c = card();
		title(c, "Pointer speed, scrolling and gestures", null);
		LinearLayout more = look.row();
		more.setPadding(0, look.px(16), 0, 0);
		more.addView(look.button("Open input settings", false, () -> open(android.provider.Settings.ACTION_INPUT_METHOD_SETTINGS)));
		c.addView(more);
	}

	private void toggle(LinearLayout card, String name, String text, String key, String yes, String no) {
		LinearLayout l = look.row(), t = look.column();
		title(t, name, text);
		l.addView(t, look.share(1));
		Look.Toggle s = new Look.Toggle(look);
		l.addView(s, new LinearLayout.LayoutParams(look.px(52), look.px(32)));
		l.setFocusable(true);
		l.setOnClickListener(v -> {
			s.set(!s.on);
			set(key, s.on ? yes : no);
		});
		parts.add(m -> {
			s.set(m.getOrDefault("set." + key, no).equals(yes));
			l.setContentDescription(name + (s.on ? ", on" : ", off"));
		});
		card.addView(l);
	}

	/** Material's group of connected buttons, of which one is chosen */
	private void choice(String name, String text, String key, String[] values, String[] names, String usual) {
		LinearLayout c = card();
		title(c, name, text);
		LinearLayout l = look.row();
		l.setPadding(0, look.px(16), 0, 0);
		for (int i = 0; i < values.length; i++) {
			String v = values[i];
			TextView b = look.words(names[i], 14.5f, look.onSecond);
			b.setGravity(Gravity.CENTER);
			b.setFocusable(true);
			b.setOnClickListener(x -> set(key, v));
			LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(0, look.px(44), 1);
			p.setMarginEnd(look.px(i == values.length - 1 ? 0 : 4));
			boolean[] was = {false, false};
			parts.add(m -> {
				boolean here = m.getOrDefault("set." + key, usual).equals(v);
				if (was[0] && was[1] == here)
					return;
				was[0] = true;
				was[1] = here;
				b.setSelected(here);
				b.setTextColor(here ? look.onPrimary : look.onSecond);
				b.setBackground(look.touch(here ? look.primary : look.second, here ? 22 : 10, here ? look.onPrimary : look.onSecond));
			});
			l.addView(b, p);
		}
		c.addView(l);
	}

	// Power

	private void power() {
		LinearLayout c = card();
		LinearLayout l = look.row();
		Look.Ring ring = new Look.Ring(look);
		FrameLayout f = new FrameLayout(this);
		TextView big = look.words("–", 24, look.text), state = look.words("", 16, look.text), more = look.words("", 14, look.soft);
		big.setGravity(Gravity.CENTER);
		f.addView(ring, new FrameLayout.LayoutParams(look.px(112), look.px(112)));
		f.addView(big, new FrameLayout.LayoutParams(look.px(112), look.px(112)));
		l.addView(f, new LinearLayout.LayoutParams(look.px(112), look.px(112)));
		LinearLayout t = look.column();
		t.setPadding(look.px(24), 0, 0, 0);
		t.addView(state);
		more.setPadding(0, look.px(6), 0, 0);
		t.addView(more);
		l.addView(t, look.share(1));
		c.addView(l);
		parts.add(m -> {
			long n = charge(), full = number("battery.charge_full"), made = number("battery.charge_full_design");
			ring.set(n / 100f);
			change(big, n < 0 ? "–" : n + "%");
			long left = number("battery.time_to_empty_now"), until = number("battery.time_to_full_now");
			String s = now.getOrDefault("battery.status", "No battery found");
			boolean charging = s.equals("Charging");
			long time = charging ? until : s.equals("Discharging") ? left : -1;
			change(state, time > 0 && time < 172800 ? s + ", " + time / 3600 + " h " + time / 60 % 60 + " min " + (charging ? "until full" : "left") : s);
			StringBuilder b = new StringBuilder();
			if (full > 0 && made > 0)
				b.append("Holds ").append(Math.min(100, Math.round(100. * full / made))).append("% of what it held when it was new");
			if (number("battery.cycle_count") >= 0)
				b.append("\n").append(number("battery.cycle_count")).append(" charge cycles");
			if (number("battery.temp") > 0)
				b.append("\n").append(number("battery.temp") / 10).append(" °C");
			String[] last = now.getOrDefault("sleep.last", "").split(" ");	// Seconds, tenths of a percent, light or deep
			if (last.length == 3)
				b.append("\nLast sleep: ").append(Integer.parseInt(last[1]) / 10.).append("% in ").append(Long.parseLong(last[0]) / 3600).append(" h ").append(Long.parseLong(last[0]) / 60 % 60).append(" min");
			change(more, b.toString().trim());
		});
		c = card();
		toggle(c, "Stop charging at 80%", "The battery ages more slowly", "limit", "80", "100");
		choice("Speed", "Save power keeps the processor at 60% of its speed. Full speed keeps it awake, for games on the charger.", "speed", new String[] {"save", "normal", "full"}, new String[] {"Save power", "Automatic", "Full speed"}, "normal");
		deep();
	}

	/* Deep sleep is not offered yet: a Mac that does not come back from it has to be turned off by hand. Where it is on already it can be turned off */
	private void deep() {
		if (!"yes".equals(now.get("sleep.deep")))
			return;
		LinearLayout c = card(), buttons = look.row();
		buttons.setPadding(0, look.px(16), 0, 0);
		title(c, "Deep sleep is on", "Nearly everything is off while the Mac sleeps.");
		buttons.addView(look.button("Use light sleep", false, () -> answer("deep", "off", "Light sleep is on.")));
		c.addView(buttons);
	}

	// Drivers

	private void drivers() {
		LinearLayout c = card();
		c.setPadding(look.px(12), look.px(12), look.px(12), look.px(12));
		boolean screen = !SystemProperties.get("vendor.own.display", "off").equals("off");
		driver(c, "Graphics", "driver.gpu", () -> SystemProperties.get("ro.hardware.vulkan", "").equals("aurora") ? "The GPU draws the desktop" : on("driver.gpu") ? "Found. The desktop uses it after the next start" : "The processor draws the desktop");
		driver(c, "Display", "driver.backlight", () -> on("driver.backlight") ? "Brightness and sleep" : screen ? "Running, without brightness" : "The picture of the start program");
		driver(c, "Video", "driver.video", () -> chip("video", "1080p pictures a second"));
		driver(c, "Neural Engine", "driver.neural", () -> !SystemProperties.get("vendor.own.neural", "").equals("on") ? chip("neural", "billion operations a second") : on("driver.neural") ? chip("neural", "billion operations a second") + ". Apps can use it" : "Apps can use it");
		driver(c, "Wi-Fi", "driver.wifi", () -> on("driver.wifi") ? "Ready" : "Not found");
		driver(c, "Bluetooth", "driver.bluetooth", () -> on("driver.bluetooth") ? "Ready" : "Not found");
		driver(c, "Sound", "driver.sound", () -> on("driver.sound") ? "Headphones" : "Only over USB or Bluetooth");
		driver(c, "Speakers", "driver.speakers", () -> on("driver.speakers") ? "Ready, with protection" : "Not set up");
		driver(c, "Trackpad", "driver.trackpad", () -> on("driver.trackpad") ? "Ready" : "Not found");
		driver(c, "Keyboard light", "driver.keys", () -> on("driver.keys") ? "Ready" : "Not found");
		driver(c, "Light sensor and lid", "driver.light", () -> on("driver.light") ? "Ready" : "Not found");
		driver(c, "Camera", "driver.camera", () -> on("driver.camera") ? "Ready" : "Not found");
		driver(c, "Touch ID", "driver.touch", () -> on("driver.touch") ? "Ready" : on("touch.sensor") ? "Off, see below" : "Not found");
		driver(c, "USB-C monitors", "driver.monitors", () -> number("driver.monitors") > 1 ? "Connected" : on("driver.monitors") ? "Ready" : "Off, see Display");
		finger();
		c = card();
		toggle(c, "Android's rules for apps", "Keeps every app inside what Android allows it (SELinux). New on this Mac: turn it off if an app stops working.", "protect", "on", "off");
		c = card();
		title(c, "Test video and the Neural Engine", "Gives both real work and shows above how fast they are");
		LinearLayout b = look.row();
		b.setPadding(0, look.px(16), 0, 0);
		b.addView(look.button("Test now", false, () -> new Thread(() -> Helper.tell("test")).start()));
		c.addView(b);
	}

	private String askedFinger;

	private void finger() {
		String state = SystemProperties.get("vendor.own.touch", "off");
		if (!on("touch.sensor") && state.equals("off"))
			return;
		LinearLayout c = card(), buttons = look.row();
		buttons.setPadding(0, look.px(16), 0, 0);
		if (askedFinger != null)
			title(c, askedFinger, null);
		else if (state.equals("on")) {
			title(c, "Touch ID is on", "A finger unlocks the screen. After a start Hackbook asks for your PIN or password once.");
			buttons.addView(look.button("Add a finger", true, () -> open("android.settings.FINGERPRINT_ENROLL")));
			buttons.addView(look.button("Turn off", false, () -> answer("touch", "off", "The next start is without Touch ID.")));
			c.addView(buttons);
		} else if (state.equals("failed")) {
			title(c, "Touch ID did not start", "The Secure Enclave of this Mac did not take part. Everything else works as before.");
			buttons.addView(look.button("Turn off", false, () -> answer("touch", "off", "The next start is without Touch ID.")));
			c.addView(buttons);
		} else {
			title(c, "Touch ID (experimental)", "This is new and has been tried on one Mac so far. The Secure Enclave keeps your fingers in one store for every system on this Mac. When you turn this on, Hackbook writes to that store, also to a record that was there before, and this cannot be taken back. "
				+ "Touch ID in macOS should go on working, but it may ask you to add your fingers again. Have your Mac password at hand.");
			buttons.addView(look.button("Turn on at the next start", false, () -> answer("touch", "on", "Restart when you are ready. Then add a finger here.")));
			c.addView(buttons);
		}
	}

	/** What the test after the start found, see own-chips.sh */
	private String chip(String name, String unit) {
		String s = now.getOrDefault("result." + name, "waiting");
		if (on("driver." + name)) {
			String n = s.substring(s.lastIndexOf(' ') + 1);
			return n.matches("[0-9]+") ? "Works: " + n + " " + unit : "Works";
		}
		return switch (s) {
			case "testing" -> "Being tested";
			case "failed" -> "Did not pass its test";
			case "stopped" -> "Left out, the test stopped the Mac";
			default -> "Not tested yet";
		};
	}

	// Updates

	private Update found;
	private String step;	/* What is going on, or how it ended */
	private boolean busy, searched, ready;

	private void updates() {
		LinearLayout c = card();
		String mine = now.getOrDefault("update.version", ""), next = now.getOrDefault("update.next", "");
		String[] shown = {mine + next};
		parts.add(m -> {	/* The first answer comes after the page */
			String s = now.getOrDefault("update.version", "") + now.getOrDefault("update.next", "");
			if (!s.equals(shown[0])) {
				shown[0] = s;
				ui.post(this::fill);
			}
		});
		boolean newer = found != null && found.newer(mine), fits = newer && found.kernels.contains(now.getOrDefault("update.kernel", ""));
		boolean room = newer && number("update.space") >= found.size;
		LinearLayout buttons = look.row();
		buttons.setPadding(0, look.px(16), 0, 0);
		if (busy)
			title(c, "Hackbook " + mine, step);
		else if (ready || !next.isEmpty()) {
			title(c, next.equals("-") || next.isEmpty() ? "Restart to go back" : "Restart to use Hackbook " + next, "Your files and apps stay as they are.");
			buttons.addView(look.button("Restart now", true, () -> tell("restart")));
			c.addView(buttons);
		} else if (newer && fits && room) {
			title(c, "Hackbook " + found.version + " is here", found.notes + "\n\n" + found.size / 1000000 + " MB. If it does not start, the Mac goes back to " + mine + " by itself.");
			buttons.addView(look.button("Update", true, this::install));
			c.addView(buttons);
		} else if (newer)
			title(c, "Hackbook " + found.version + " is here", found.notes + "\n\nThis one is installed from macOS. Start macOS and open the new Hackbook Setup.");
		else {
			title(c, mine.isEmpty() ? "Hackbook" : "Hackbook " + mine, step != null ? step : searched ? "This is the newest version." : "Your files and apps stay as they are when you update.");
			buttons.addView(look.button("Look for updates", true, this::search));
			c.addView(buttons);
		}
		if (now.containsKey("update.undone")) {
			c = card();
			title(c, "Hackbook " + now.get("update.undone") + " did not start", "The Mac went back to the version before it.");
		}
		c = card();
		LinearLayout l = look.row(), t = look.column();
		title(t, "Look once a day", "Only tells you. You decide when to install");
		l.addView(t, look.share(1));
		Look.Toggle s = new Look.Toggle(look);
		s.set(Daily.on(this));
		l.addView(s, new LinearLayout.LayoutParams(look.px(52), look.px(32)));
		l.setFocusable(true);
		l.setContentDescription("Look once a day");
		l.setOnClickListener(v -> {
			s.set(!s.on);
			Daily.set(this, s.on);
		});
		c.addView(l);
		if (now.containsKey("update.running") && next.isEmpty() && !busy) {
			c = card();
			title(c, "Go back", "Takes this update back and starts the version before it.");
			LinearLayout b = look.row();
			b.setPadding(0, look.px(16), 0, 0);
			b.addView(look.button("Go back", false, () -> tell("undo")));
			c.addView(b);
		}
	}

	private void tell(String word) {
		work.execute(() -> {
			boolean done = Helper.tell(word);
			Map<String, String> m = Helper.get();
			ui.post(() -> {
				step = done ? null : "The Mac did not answer.";
				ready = done && word.equals("undo");
				show(m);
				fill();
			});
		});
	}

	private void step(String s, boolean more) {
		ui.post(() -> {
			step = s;
			busy = more;
			if (at == UPDATES)
				fill();
		});
	}

	private void search() {
		step("Looking for updates…", true);
		new Thread(() -> {
			String s = null;
			try {
				found = Update.find(this);
				searched = true;
			} catch (java.security.GeneralSecurityException e) {
				s = "The update is not signed by Hackbook. It was not used.";
			} catch (Exception e) {
				s = "No connection. Try again later.";
			}
			step(s, false);
		}).start();
	}

	private void install() {
		Update u = found;
		String kernel = now.getOrDefault("update.kernel", "");
		step("Loading…", true);
		new Thread(() -> {
			String s;
			try {
				int[] was = {0};
				java.io.File f = u.load(getCacheDir(), n -> {
					if (n >= was[0] + 5) {
						was[0] = n;
						step("Loading, " + n + "%", true);
					}
				});
				step("Installing…", true);
				s = Helper.update(f, u, kernel).equals("yes") ? null : "The update could not be written. Nothing was changed.";
				f.delete();
			} catch (Exception e) {
				s = "The update did not arrive complete. Nothing was changed.";
			}
			Map<String, String> m = Helper.get();
			ui.post(() -> show(m));
			step(s, false);
		}).start();
	}

	private interface Words { String now(); }

	private void driver(LinearLayout card, String name, String key, Words words) {
		LinearLayout l = look.row();
		l.setPadding(look.px(12), look.px(10), look.px(12), look.px(10));
		FrameLayout f = new FrameLayout(this);
		TextView t = look.words(words.now(), 14, look.soft);
		int[] was = {-1};
		parts.add(m -> {
			int here = on(key) ? 1 : 0;
			if (was[0] != here) {
				was[0] = here;
				f.removeAllViews();
				f.addView(look.badge(here == 1 ? R.drawable.yes : R.drawable.no, here == 1 ? look.tint : look.high, here == 1 ? look.onTint : look.soft), new FrameLayout.LayoutParams(look.px(40), look.px(40)));
			}
			change(t, words.now());
		});
		l.addView(f, new LinearLayout.LayoutParams(look.px(40), look.px(40)));
		LinearLayout w = look.column();
		w.setPadding(look.px(16), 0, 0, 0);
		w.addView(look.words(name, 16, look.text));
		w.addView(t);
		l.addView(w, look.share(1));
		card.addView(l);
	}
}
