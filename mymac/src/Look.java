// SPDX-License-Identifier: GPL-3.0-or-later
package io.github.asily78.mymac;

import android.content.Context;
import android.content.res.ColorStateList;
import android.content.res.Configuration;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.RippleDrawable;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.TextView;

/** The parts of Material 3 this app needs, in the colours the person chose for the system. */
final class Look {
	final Context c;
	final boolean dark;
	final float dp;
	final int back, card, high, text, soft, line, primary, onPrimary, tint, onTint, second, onSecond, bad;
	private final Typeface normal = Typeface.create("google-sans-flex", Typeface.NORMAL);
	private final Typeface medium = Typeface.create(normal, 500, false);

	Look(Context c) {
		this.c = c;
		dark = (c.getResources().getConfiguration().uiMode & Configuration.UI_MODE_NIGHT_MASK) == Configuration.UI_MODE_NIGHT_YES;
		dp = c.getResources().getDisplayMetrics().density;
		back = color(android.R.color.system_surface_container_light, android.R.color.system_surface_dim_dark);
		card = color(android.R.color.system_surface_bright_light, android.R.color.system_surface_container_dark);
		high = color(android.R.color.system_surface_container_highest_light, android.R.color.system_surface_container_highest_dark);
		text = color(android.R.color.system_on_surface_light, android.R.color.system_on_surface_dark);
		soft = color(android.R.color.system_on_surface_variant_light, android.R.color.system_on_surface_variant_dark);
		line = color(android.R.color.system_outline_variant_light, android.R.color.system_outline_variant_dark);
		primary = color(android.R.color.system_primary_light, android.R.color.system_primary_dark);
		onPrimary = color(android.R.color.system_on_primary_light, android.R.color.system_on_primary_dark);
		tint = color(android.R.color.system_primary_container_light, android.R.color.system_primary_container_dark);
		onTint = color(android.R.color.system_on_primary_container_light, android.R.color.system_on_primary_container_dark);
		second = color(android.R.color.system_secondary_container_light, android.R.color.system_secondary_container_dark);
		onSecond = color(android.R.color.system_on_secondary_container_light, android.R.color.system_on_secondary_container_dark);
		bad = color(android.R.color.system_error_light, android.R.color.system_error_dark);
	}

	private int color(int light, int night) {
		return c.getColor(dark ? night : light);
	}

	int px(float v) {
		return Math.round(v * dp);
	}

	static int fade(int color, int alpha) {
		return color & 0xffffff | alpha << 24;
	}

	GradientDrawable shape(int color, float radius) {
		GradientDrawable d = new GradientDrawable();
		d.setColor(color);
		d.setCornerRadius(radius * dp);
		return d;
	}

	RippleDrawable touch(int color, float radius, int ink) {
		return new RippleDrawable(ColorStateList.valueOf(fade(ink, 31)), color == 0 ? null : shape(color, radius), shape(0xffffffff, radius));
	}

	/** Material type scale: size, and whether it is a headline, a title or running text */
	TextView words(String s, float size, int color) {
		TextView t = new TextView(c);
		t.setText(s);
		t.setTextSize(size);
		t.setTextColor(color);
		t.setTypeface(size == 16 || size == 14.5f ? medium : normal);
		t.setLineSpacing(0, 1.12f);
		return t;
	}

	ImageView icon(int id, int color, float size) {
		ImageView v = new ImageView(c);
		v.setImageResource(id);
		v.setImageTintList(ColorStateList.valueOf(color));
		v.setLayoutParams(new LinearLayout.LayoutParams(px(size), px(size)));
		return v;
	}

	/** An icon in a round field */
	LinearLayout badge(int id, int ground, int color) {
		LinearLayout l = row();
		l.setGravity(Gravity.CENTER);
		l.setBackground(shape(ground, 20));
		l.addView(icon(id, color, 22));
		l.setLayoutParams(new LinearLayout.LayoutParams(px(40), px(40)));
		return l;
	}

	LinearLayout row() {
		LinearLayout l = new LinearLayout(c);
		l.setGravity(Gravity.CENTER_VERTICAL);
		return l;
	}

	LinearLayout column() {
		LinearLayout l = new LinearLayout(c);
		l.setOrientation(LinearLayout.VERTICAL);
		return l;
	}

	LinearLayout.LayoutParams wide() {
		return new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
	}

	LinearLayout.LayoutParams share(float weight) {
		return new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, weight);
	}

	View gap(float w, float h) {
		View v = new View(c);
		v.setLayoutParams(new LinearLayout.LayoutParams(px(w), px(h)));
		return v;
	}

	TextView button(String s, boolean filled, Runnable r) {
		TextView t = words(s, 14.5f, filled ? onPrimary : onSecond);
		t.setGravity(Gravity.CENTER);
		t.setPadding(px(24), 0, px(24), 0);
		t.setBackground(touch(filled ? primary : second, 20, filled ? onPrimary : onSecond));
		t.setOnClickListener(v -> r.run());
		LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, px(40));
		p.setMarginEnd(px(8));
		t.setLayoutParams(p);
		t.setFocusable(true);
		return t;
	}

	/** A share of a whole as an arc, with room for something in the middle */
	static final class Ring extends View {
		private final Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
		private final Look l;
		private float part, shown;

		Ring(Look l) {
			super(l.c);
			this.l = l;
			p.setStyle(Paint.Style.STROKE);
			p.setStrokeCap(Paint.Cap.ROUND);
		}

		void set(float v) {
			part = Math.max(0, Math.min(1, v));
			invalidate();
		}

		@Override
		protected void onDraw(Canvas c) {
			float w = l.px(8), e = w / 2, gap = 14;
			shown += (part - shown) * .2f;
			if (Math.abs(part - shown) < .002f)
				shown = part;
			else
				postInvalidateOnAnimation();
			p.setStrokeWidth(w);
			p.setColor(l.primary);
			float sweep = Math.max(1, (360 - 2 * gap) * shown);
			c.drawArc(e, e, getWidth() - e, getHeight() - e, -90, sweep, false, p);
			float rest = 360 - sweep - 2 * gap;
			p.setColor(l.high);
			if (rest > 0)
				c.drawArc(e, e, getWidth() - e, getHeight() - e, -90 + sweep + gap, rest, false, p);
		}
	}

	/** Material's switch */
	static final class Toggle extends View {
		private final Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
		private final Look l;
		private float shown = -1;
		boolean on;

		Toggle(Look l) {
			super(l.c);
			this.l = l;
			p.setStrokeCap(Paint.Cap.ROUND);
		}

		void set(boolean v) {
			if (v != on || shown < 0) {
				on = v;
				if (shown < 0)
					shown = v ? 1 : 0;
				invalidate();
			}
		}

		@Override
		protected void onDraw(Canvas c) {
			float to = on ? 1 : 0, h = getHeight(), w = getWidth(), r = h / 2;
			shown += (to - shown) * .3f;
			if (Math.abs(to - shown) < .01f)
				shown = to;
			else
				postInvalidateOnAnimation();
			p.setStyle(Paint.Style.FILL);
			p.setColor(on ? l.primary : l.high);
			c.drawRoundRect(0, 0, w, h, r, r, p);
			if (!on) {
				p.setStyle(Paint.Style.STROKE);
				p.setStrokeWidth(l.px(2));
				p.setColor(l.soft);
				c.drawRoundRect(l.px(1), l.px(1), w - l.px(1), h - l.px(1), r - l.px(1), r - l.px(1), p);
				p.setStyle(Paint.Style.FILL);
			}
			float x = r + (w - h) * shown;
			p.setColor(on ? l.onPrimary : l.soft);
			c.drawCircle(x, r, l.px(8) + l.px(4) * shown, p);
			if (on) {
				p.setColor(l.primary);
				p.setStrokeWidth(l.px(2));
				c.drawLine(x - l.px(4), r, x - l.px(1), r + l.px(3), p);
				c.drawLine(x - l.px(1), r + l.px(3), x + l.px(4), r - l.px(3), p);
			}
		}
	}
}
