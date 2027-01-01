# SPDX-License-Identifier: GPL-3.0-or-later
"""The few declarations of Android this app is compiled against. Android has the real ones. No SDK is needed that way."""
import re, sys
from pathlib import Path
to = Path(sys.argv[1])
T = """
android.content.Context abstract| Intent registerReceiver(BroadcastReceiver r, IntentFilter f); final android.content.res.Resources getResources(); final int getColor(int i); <T> T getSystemService(Class<T> c); void startActivity(Intent i); public static final int MODE_PRIVATE = 0; SharedPreferences getSharedPreferences(String s, int m); android.content.pm.PackageManager getPackageManager(); String getPackageName(); java.io.File getCacheDir();
android.content.ContextWrapper extends Context|
android.view.ContextThemeWrapper extends android.content.ContextWrapper|
android.app.Activity extends android.view.ContextThemeWrapper| protected void onCreate(android.os.Bundle b); protected void onNewIntent(android.content.Intent i); protected void onSaveInstanceState(android.os.Bundle b); public void onConfigurationChanged(android.content.res.Configuration c); protected void onResume(); protected void onPause(); android.content.Intent getIntent(); void setContentView(android.view.View v); android.view.Window getWindow();
android.app.ActivityManager| void getMemoryInfo(MemoryInfo m); static class MemoryInfo { public long totalMem, availMem; }
android.content.ComponentName final| ComponentName(Context c, Class<?> k) { }
android.content.BroadcastReceiver abstract| abstract void onReceive(Context c, Intent i) ;
android.content.SharedPreferences interface| boolean getBoolean(String s, boolean b) ; Editor edit() ; interface Editor { Editor putBoolean(String s, boolean b); void apply(); }
android.content.pm.PackageManager| public static final int GET_SIGNING_CERTIFICATES = 0x8000000; PackageInfo getPackageInfo(String s, int f);
android.content.pm.PackageInfo| public SigningInfo signingInfo;
android.content.pm.SigningInfo final| Signature[] getApkContentsSigners();
android.content.pm.Signature| byte[] toByteArray();
android.app.Service abstract extends android.content.ContextWrapper|
android.app.PendingIntent final| public static final int FLAG_IMMUTABLE = 1 << 26, FLAG_UPDATE_CURRENT = 1 << 27; static PendingIntent getActivity(android.content.Context c, int r, android.content.Intent i, int f);
android.app.NotificationChannel final| NotificationChannel(String s, CharSequence n, int i) { }
android.app.NotificationManager| public static final int IMPORTANCE_DEFAULT = 3; void createNotificationChannel(NotificationChannel c); void notify(int i, Notification n);
android.app.Notification| static class Builder { public Builder(android.content.Context c, String s) { } public Builder setSmallIcon(int i) { return this; } public Builder setContentTitle(CharSequence s) { return this; } public Builder setContentText(CharSequence s) { return this; } public Builder setAutoCancel(boolean b) { return this; } public Builder setContentIntent(PendingIntent p) { return this; } public Notification build() { return null; } }
android.app.job.JobParameters|
android.app.job.JobService abstract extends android.app.Service| abstract boolean onStartJob(JobParameters p) ; abstract boolean onStopJob(JobParameters p) ; final void jobFinished(JobParameters p, boolean b);
android.app.job.JobScheduler abstract| void cancel(int i); JobInfo getPendingJob(int i); int schedule(JobInfo i);
android.app.job.JobInfo| public static final int NETWORK_TYPE_ANY = 1; static class Builder { public Builder(int i, android.content.ComponentName c) { } public Builder setPeriodic(long l) { return this; } public Builder setRequiredNetworkType(int i) { return this; } public Builder setPersisted(boolean b) { return this; } public JobInfo build() { return null; } }
android.content.IntentFilter| IntentFilter(String s);
android.content.Intent| public static final String ACTION_BATTERY_CHANGED = "android.intent.action.BATTERY_CHANGED"; Intent(String s); Intent(Context c, Class<?> k); Intent putExtra(String s, int i); int getIntExtra(String s, int d);
android.content.res.Configuration final| public int uiMode; public static final int UI_MODE_NIGHT_MASK = 48, UI_MODE_NIGHT_YES = 32;
android.content.res.Resources| Configuration getConfiguration(); android.util.DisplayMetrics getDisplayMetrics();
android.content.res.ColorStateList| static ColorStateList valueOf(int c);
android.util.DisplayMetrics| public float density;
android.graphics.Canvas| void drawArc(float a, float b, float c, float d, float e, float f, boolean g, Paint p); void drawRoundRect(float a, float b, float c, float d, float e, float f, Paint p); void drawCircle(float x, float y, float r, Paint p); void drawLine(float a, float b, float c, float d, Paint p);
android.graphics.Paint| Paint(int f); public static final int ANTI_ALIAS_FLAG = 1; void setStyle(Style s); void setStrokeCap(Cap c); void setStrokeWidth(float w); void setColor(int c); enum Style { FILL, STROKE, FILL_AND_STROKE } enum Cap { BUTT, ROUND, SQUARE }
android.graphics.Typeface| public static final int NORMAL = 0; static Typeface create(String s, int i); static Typeface create(Typeface t, int w, boolean i);
android.graphics.Insets final| private Insets() { } public final int left = zero(), top = zero(), right = zero(), bottom = zero(); private static int zero() { return 0; }
android.graphics.drawable.Drawable abstract|
android.graphics.drawable.GradientDrawable extends Drawable| void setColor(int c); void setCornerRadius(float r);
android.graphics.drawable.LayerDrawable extends Drawable| LayerDrawable(Drawable[] d);
android.graphics.drawable.RippleDrawable extends LayerDrawable| RippleDrawable(android.content.res.ColorStateList c, Drawable a, Drawable b) { super(null); }
android.view.Gravity| public static final int TOP = 48, CENTER = 17, CENTER_VERTICAL = 16, CENTER_HORIZONTAL = 1;
android.view.Window abstract| android.view.WindowInsetsController getInsetsController();
android.view.WindowInsetsController interface| int APPEARANCE_LIGHT_STATUS_BARS = 8, APPEARANCE_LIGHT_CAPTION_BARS = 256; void setSystemBarsAppearance(int a, int m) ;
android.view.WindowInsets final| private WindowInsets() { } public static final WindowInsets CONSUMED = null; android.graphics.Insets getInsets(int t); static final class Type { public static int systemBars() { return 0; } public static int captionBar() { return 0; } }
android.view.ViewPropertyAnimator| ViewPropertyAnimator alpha(float f); ViewPropertyAnimator translationY(float f); ViewPropertyAnimator setDuration(long l); void start();
android.view.View| View(android.content.Context c) { } void setEnabled(boolean b); interface OnClickListener { void onClick(View v); } interface OnApplyWindowInsetsListener { WindowInsets onApplyWindowInsets(View v, WindowInsets i); } static class MeasureSpec { public static final int EXACTLY = 1 << 30; public static int makeMeasureSpec(int s, int m) { return 0; } public static int getSize(int m) { return 0; } } void setPadding(int a, int b, int c, int d); void setBackground(android.graphics.drawable.Drawable d); void setBackgroundColor(int c); void setLayoutParams(ViewGroup.LayoutParams p); ViewGroup.LayoutParams getLayoutParams(); void setOnClickListener(OnClickListener l); void setOnApplyWindowInsetsListener(OnApplyWindowInsetsListener l); void setFocusable(boolean b); void setClickable(boolean b); void setSelected(boolean b); void setContentDescription(CharSequence s); void setAlpha(float f); void setTranslationY(float f); void setVerticalScrollBarEnabled(boolean b); ViewPropertyAnimator animate(); void invalidate(); void postInvalidateOnAnimation(); final int getWidth(); final int getHeight(); protected void onDraw(android.graphics.Canvas c); protected void onMeasure(int w, int h);
android.view.ViewGroup abstract extends View| ViewGroup(android.content.Context c) { super(c); } void addView(View v); void addView(View v, LayoutParams p); void removeAllViews(); static class LayoutParams { public static final int MATCH_PARENT = -1, WRAP_CONTENT = -2; public LayoutParams(int w, int h) { } } static class MarginLayoutParams extends LayoutParams { public int topMargin, bottomMargin; public MarginLayoutParams(int w, int h) { super(w, h); } public void setMarginStart(int m) { } public void setMarginEnd(int m) { } }
android.widget.LinearLayout extends android.view.ViewGroup| public static final int VERTICAL = 1; LinearLayout(android.content.Context c) { super(c); } void setGravity(int g); void setOrientation(int o); static class LayoutParams extends android.view.ViewGroup.MarginLayoutParams { public LayoutParams(int w, int h) { super(w, h); } public LayoutParams(int w, int h, float f) { super(w, h); } }
android.widget.FrameLayout extends android.view.ViewGroup| FrameLayout(android.content.Context c) { super(c); } static class LayoutParams extends android.view.ViewGroup.MarginLayoutParams { public LayoutParams(int w, int h) { super(w, h); } public LayoutParams(int w, int h, int g) { super(w, h); } }
android.widget.ScrollView extends FrameLayout| ScrollView(android.content.Context c) { super(c); }
android.widget.TextView extends android.view.View| TextView(android.content.Context c) { super(c); } final void setText(CharSequence s); CharSequence getText(); void setTextSize(float f); void setTextColor(int c); void setTypeface(android.graphics.Typeface t); void setLineSpacing(float a, float b); void setGravity(int g); void setMaxLines(int n); final void setHint(CharSequence s); final void setHintTextColor(int c); void setFilters(android.text.InputFilter[] f); void addTextChangedListener(android.text.TextWatcher w);
android.widget.EditText extends TextView| EditText(android.content.Context c) { super(c); }
android.widget.CompoundButton abstract extends TextView| CompoundButton(android.content.Context c) { super(c); } interface OnCheckedChangeListener { void onCheckedChanged(CompoundButton b, boolean on); } void setChecked(boolean b); void setOnCheckedChangeListener(OnCheckedChangeListener l); void setButtonTintList(android.content.res.ColorStateList c);
android.widget.CheckBox extends CompoundButton| CheckBox(android.content.Context c) { super(c); }
android.text.Editable interface| 
android.text.InputFilter interface| static class LengthFilter implements InputFilter { public LengthFilter(int n) { } }
android.text.TextWatcher interface| void beforeTextChanged(CharSequence s, int a, int b, int n) ; void onTextChanged(CharSequence s, int a, int b, int n) ; void afterTextChanged(Editable s) ;
android.widget.ImageView extends android.view.View| ImageView(android.content.Context c) { super(c); } void setImageResource(int i); void setImageTintList(android.content.res.ColorStateList c);
android.widget.Toast| public static final int LENGTH_SHORT = 0; static Toast makeText(android.content.Context c, CharSequence s, int i); void show();
android.net.LocalSocketAddress| LocalSocketAddress(String s) { }
android.net.LocalSocket implements java.io.Closeable| LocalSocket() { } void connect(LocalSocketAddress a) throws java.io.IOException; java.io.InputStream getInputStream() throws java.io.IOException; java.io.OutputStream getOutputStream() throws java.io.IOException; void close() throws java.io.IOException;
android.os.Build| public static final String MODEL = none(), SOC_MODEL = none(); private static String none() { return null; } static class VERSION { public static final String RELEASE = none(); }
android.os.Bundle final| int getInt(String s); void putInt(String s, int i);
android.os.Environment| static java.io.File getDataDirectory();
android.os.Looper final| private Looper() { } static Looper getMainLooper();
android.os.Handler| Handler(Looper l) { } final boolean post(Runnable r); final boolean postDelayed(Runnable r, long l); final void removeCallbacks(Runnable r);
android.os.StatFs| StatFs(String s) { } void restat(String s); long getTotalBytes(); long getAvailableBytes();
android.os.SystemClock final| static long elapsedRealtime();
android.os.SystemProperties| static String get(String s, String d);
android.provider.Settings final| public static final String ACTION_DISPLAY_SETTINGS = "android.settings.DISPLAY_SETTINGS", ACTION_INPUT_METHOD_SETTINGS = "android.settings.INPUT_METHOD_SETTINGS";
"""
def body(s):
    out = []; depth = 0; now = ""
    for ch in s:
        now += ch; depth += (ch == "{") - (ch == "}")
        if depth == 0 and ch in ";}" :
            out.append(now.strip()); now = ""
    return out
for line in T.strip().splitlines():
    head, rest = line.split("|", 1); name, *more = head.split(" ", 1)
    package, cls = name.rsplit(".", 1); more = more[0] if more else ""
    front = " ".join(w for w in ("abstract", "final") if re.match(rf"(.* )?{w}\b", more.split("extends")[0]))
    more = re.sub(r"^(abstract|final) ?", "", more).strip()
    kind = "interface" if more == "interface" else "class"
    text = f"package {package};\npublic {front} {kind} {cls} {'' if kind == 'interface' else more} {{\n"
    for m in body(rest):
        if not re.match(r"(public|protected|private) ", m): m = "public " + m
        if m.endswith(");") or re.search(r"\) throws [\w.]+;$", m):
            r = re.match(r"(?:public |protected |static |final )*(?:<T> )?([\w.<>\[\]]+)( \w+)?\(", m)
            if r: m = m[:-1] + (" { }" if r[2] is None else " { " + ("" if r[1] == "void" else "return false;" if r[1] == "boolean" else "return 0;" if r[1] in ("int", "long", "float") else "return null;") + " }")
        text += "\t" + m + "\n"
    p = to / package.replace(".", "/") / (cls + ".java"); p.parent.mkdir(parents=True, exist_ok=True); p.write_text(text + "}\n")
