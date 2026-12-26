package home.ganbaride;

import android.app.*;
import android.content.*;
import android.content.res.AssetManager;
import android.graphics.*;
import android.net.Uri;
import android.os.*;
import android.view.*;
import android.widget.*;
import java.io.*;

/** The app's only screen: the game's picture, the gamepad drawn over it (Pad), real controllers and keyboards, a small menu, and choosing the game file at the first start. */
public class GameActivity extends Activity implements SurfaceHolder.Callback, Choreographer.FrameCallback {
    static { System.loadLibrary("game"); }
    native boolean start(String rom, String save, String log, AssetManager assets, boolean chinese, int mode);
    native void surface(Surface s);
    native void screens(float[] rects);
    native void input(int bits);
    native void smooth(boolean on);
    native void speed(int n);
    native void pause(boolean on);
    native void vsync(long ns, float hz);
    native boolean lobby(int side, String pin);
    native void cancel();
    native boolean lost();
    native void bye();
    native boolean over();

    static final int A = 1, B = 2, SELECT = 4, START = 8, RIGHT = 16, LEFT = 32, UP = 64, DOWN = 128, SHOULDER_R = 256, SHOULDER_L = 512, X = 1024, Y = 2048, SPEED = 1 << 29;
    static final int[][] KEYS = {                        // the same places on a controller and on a keyboard as in the PC version
        {KeyEvent.KEYCODE_BUTTON_B, A}, {KeyEvent.KEYCODE_BUTTON_A, B}, {KeyEvent.KEYCODE_BUTTON_Y, X}, {KeyEvent.KEYCODE_BUTTON_X, Y}, {KeyEvent.KEYCODE_BUTTON_L1, SHOULDER_L}, {KeyEvent.KEYCODE_BUTTON_R1, SHOULDER_R}, {KeyEvent.KEYCODE_BUTTON_R2, SPEED}, {KeyEvent.KEYCODE_F, SPEED}, {KeyEvent.KEYCODE_BUTTON_START, START}, {KeyEvent.KEYCODE_BUTTON_SELECT, SELECT},
        {KeyEvent.KEYCODE_DPAD_RIGHT, RIGHT}, {KeyEvent.KEYCODE_DPAD_LEFT, LEFT}, {KeyEvent.KEYCODE_DPAD_UP, UP}, {KeyEvent.KEYCODE_DPAD_DOWN, DOWN},
        {KeyEvent.KEYCODE_D, A}, {KeyEvent.KEYCODE_S, B}, {KeyEvent.KEYCODE_W, X}, {KeyEvent.KEYCODE_A, Y}, {KeyEvent.KEYCODE_Q, SHOULDER_L}, {KeyEvent.KEYCODE_E, SHOULDER_R}, {KeyEvent.KEYCODE_ENTER, START}, {KeyEvent.KEYCODE_SHIFT_RIGHT, SELECT}};

    SharedPreferences prefs; Pad pad; SurfaceView view; View chooser; boolean running, shown, arcade, online, waiting; Thread last; int keys, stick, sent, fast; volatile int turn; TextView big, small;
    File rom() { return new File(getNoBackupFilesDir(), "game.nds"); }

    @Override protected void attachBaseContext(Context base) {      // the app's own language, whatever the phone's is: Traditional Chinese, or Japanese if chosen. The name is the one getPreferences() uses
        super.attachBaseContext(base); String name = getClass().getName(); if (name.startsWith(base.getPackageName() + ".")) name = name.substring(base.getPackageName().length() + 1);
        android.content.res.Configuration c = new android.content.res.Configuration(); c.setLocale(base.getSharedPreferences(name, MODE_PRIVATE).getBoolean("chinese", true) ? java.util.Locale.forLanguageTag("zh-Hant-HK") : java.util.Locale.JAPAN); applyOverrideConfiguration(c);
    }
    @Override protected void onCreate(Bundle b) {
        super.onCreate(b); arcade = getPackageName().endsWith(".arcade"); prefs = getPreferences(MODE_PRIVATE); getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        if (Build.VERSION.SDK_INT >= 28) { WindowManager.LayoutParams p = getWindow().getAttributes(); p.layoutInDisplayCutoutMode = Build.VERSION.SDK_INT >= 30 ? 3 : 1; getWindow().setAttributes(p); }      // draw beside the camera hole as well
        FrameLayout all = new FrameLayout(this); all.setBackgroundColor(Color.BLACK); view = new SurfaceView(this); view.getHolder().addCallback(this); all.addView(view); pad = new Pad(this); all.addView(pad); setContentView(all);
        begin();
    }
    void begin() { if (!rom().exists()) choose(R.string.choose); else if (arcade) lobby(); else play(0); }
    void play(int mode) {
        File dir = getExternalFilesDir(null); if (dir == null) dir = getFilesDir();      // can be reached over USB: Android/data/home.ganbaride/files
        smooth(prefs.getBoolean("smooth", true)); running = start(rom().getPath(), new File(dir, arcade ? "arcade.sav" : "ganbaride.sav").getPath(), new File(dir, "log.txt").getPath(), getAssets(), prefs.getBoolean("chinese", true), mode);
        if (!running) { choose(R.string.wrong); return; }
        if (chooser != null) { ((ViewGroup) chooser.getParent()).removeView(chooser); chooser = null; } hideKeyboard();
        if (view.getHolder().getSurface().isValid()) surface(view.getHolder().getSurface()); pause(!shown); pad.invalidate();
    }

    // ---- the game file ----
    void choose(int text) {
        LinearLayout box = box(); int p = dp(32); TextView t = text(box, 18, Color.WHITE); t.setText(text); t.setPadding(0, 0, 0, p);
        if (text != R.string.copying) { Button k = new Button(this); k.setText(R.string.pick); k.setOnClickListener(v -> startActivityForResult(new Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType("*/*"), 1)); box.addView(k, new LinearLayout.LayoutParams(-2, -2)); language(box); }
    }
    int dp(float v) { return Math.round(v * getResources().getDisplayMetrics().density); }
    LinearLayout box() {                                 // a column in the middle of the screen, in place of the one before
        if (chooser != null) ((ViewGroup) chooser.getParent()).removeView(chooser);
        LinearLayout box = new LinearLayout(this); box.setOrientation(LinearLayout.VERTICAL); box.setGravity(Gravity.CENTER); box.setPadding(dp(32), dp(24), dp(32), dp(24));
        ScrollView s = new ScrollView(this); s.setFillViewport(true); s.setBackgroundColor(Color.BLACK); s.addView(box, new FrameLayout.LayoutParams(-1, -2)); addContentView(chooser = s, new FrameLayout.LayoutParams(-1, -1)); return box;
    }
    TextView text(LinearLayout box, float size, int color) { TextView t = new TextView(this); t.setTextColor(color); t.setTextSize(size); t.setGravity(Gravity.CENTER); box.addView(t); return t; }

    // ---- the arcade version's start screen and lobby ----
    Button big(ViewGroup box, int text, int color, View.OnClickListener l) {
        Button b = new Button(this); b.setText(text); b.setTextColor(Color.WHITE); b.setTextSize(18); b.setAllCaps(false); android.graphics.drawable.GradientDrawable g = new android.graphics.drawable.GradientDrawable(); g.setColor(color); g.setCornerRadius(dp(8));
        b.setBackground(new android.graphics.drawable.RippleDrawable(android.content.res.ColorStateList.valueOf(0x60ffffff), g, null)); b.setOnClickListener(l); LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(dp(300), dp(54)); p.topMargin = dp(14); box.addView(b, p); return b;
    }
    void language(LinearLayout box) { Button b = new Button(this); b.setText(R.string.other); b.setAllCaps(false); b.setOnClickListener(v -> { prefs.edit().putBoolean("chinese", !prefs.getBoolean("chinese", true)).commit(); recreate(); }); LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(-2, -2); p.topMargin = dp(24); box.addView(b, p); }
    void hint(LinearLayout box, int text) { TextView t = text(box, 13, 0xffb0b0b0); t.setText(text); t.setMaxWidth(dp(300)); t.setPadding(0, dp(4), 0, 0); }
    void lobby() {
        LinearLayout box = box(); text(box, 22, Color.WHITE).setText(R.string.app_arcade);
        big(box, R.string.solo, 0xff007a3c, v -> play(1)); hint(box, R.string.solo_hint); big(box, R.string.boss, 0xffb2182b, v -> play(2)); hint(box, R.string.boss_hint); big(box, R.string.host, 0xff145ab4, v -> connect(1, "")); hint(box, R.string.host_hint);
        LinearLayout row = new LinearLayout(this); row.setGravity(Gravity.CENTER); row.setBaselineAligned(false); box.addView(row, new LinearLayout.LayoutParams(-2, -2)); final EditText pin = new EditText(this); pin.setInputType(android.text.InputType.TYPE_CLASS_NUMBER); pin.setFilters(new android.text.InputFilter[]{new android.text.InputFilter.LengthFilter(6)});
        pin.setTextColor(Color.WHITE); pin.setHintTextColor(0xff808080); pin.setHint("PIN"); pin.setTextSize(24); pin.setGravity(Gravity.CENTER); pin.setImeOptions(android.view.inputmethod.EditorInfo.IME_ACTION_GO | android.view.inputmethod.EditorInfo.IME_FLAG_NO_EXTRACT_UI); LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(dp(140), dp(54)); p.topMargin = dp(14); p.rightMargin = dp(10); row.addView(pin, p);
        final Runnable join = () -> { if (pin.length() == 6) connect(2, pin.getText().toString()); else pin.setError(getString(R.string.join_hint)); };
        big(row, R.string.join, 0xff145ab4, v -> join.run()).getLayoutParams().width = dp(150); pin.setOnEditorActionListener((v, i, e) -> { join.run(); return true; }); hint(box, R.string.join_hint);
        big(box, R.string.book, 0xff78500a, v -> play(3)); hint(box, R.string.book_hint); language(box);
    }
    void hideKeyboard() { ((android.view.inputmethod.InputMethodManager) getSystemService(INPUT_METHOD_SERVICE)).hideSoftInputFromWindow(view.getWindowToken(), 0); }
    void connect(final int side, final String pin) {
        LinearLayout box = box(); hideKeyboard(); big = text(box, 56, Color.WHITE); big.setTypeface(Typeface.MONOSPACE, Typeface.BOLD); big.setText(pin); small = text(box, 17, Color.WHITE); small.setMaxWidth(dp(320)); small.setMinLines(4); small.setPadding(0, dp(16), 0, dp(8)); small.setText(side == 1 ? R.string.opening : R.string.search);
        big(box, R.string.cancel, 0xff505050, v -> stop()); waiting = true; final int mine = ++turn; final Thread before = last;
        final android.net.wifi.WifiManager.MulticastLock all = ((android.net.wifi.WifiManager) getApplicationContext().getSystemService(WIFI_SERVICE)).createMulticastLock("lobby");      // some phones hear calls to everybody on the Wi-Fi only with this
        last = new Thread(() -> {
            try { if (before != null) before.join(); } catch (InterruptedException e) { return; }       // the one that was cancelled may still wait for the network
            if (turn != mine) return;
            try { all.acquire(); } catch (RuntimeException e) { android.util.Log.w("GanbaRide", e); }
            final boolean ok = lobby(side, pin); if (all.isHeld()) all.release();
            runOnUiThread(() -> { if (turn != mine || !ok) return; waiting = false; online = true; play(1); });
        }); last.start();
    }
    void stop() { turn++; waiting = false; cancel(); lobby(); }
    void heard(final String s) {                         // from the lobby, see net.c
        final String[] w = s.split(" "); final int i = java.util.Arrays.asList("wait", "lan", "search", "none", "found", "old", "slow").indexOf(w[0]);
        runOnUiThread(() -> { if (w[0].equals("pin")) big.setText(w[1]); if (i >= 0) small.setText(new int[]{R.string.wait, R.string.lan, R.string.search, R.string.none, R.string.found, R.string.old, R.string.slow}[i]); });
    }
    void restart() { if (online) bye(); startActivity(Intent.makeRestartActivityTask(getComponentName())); Runtime.getRuntime().exit(0); }      // the game cannot begin twice in one process
    @Override protected void onActivityResult(int request, int result, Intent data) {
        if (result != RESULT_OK || data == null || data.getData() == null) return;
        final Uri from = data.getData(); choose(R.string.copying);
        new Thread(() -> { final boolean ok = copy(from); runOnUiThread(() -> { if (isDestroyed()) return; if (ok) begin(); else choose(R.string.wrong); }); }).start();
    }
    boolean copy(Uri from) {
        File part = new File(rom().getPath() + ".part");
        try (InputStream in = getContentResolver().openInputStream(from); OutputStream out = new FileOutputStream(part)) {
            byte[] b = new byte[1 << 20]; long n = 0; int got = 0, k;
            while (got < 16 && (k = in.read(b, got, b.length - got)) > 0) got += k;
            if (got < 16 || !new String(b, 12, 4, "US-ASCII").equals("B8RJ")) { part.delete(); return false; }
            for (k = got; k > 0; k = in.read(b)) { out.write(b, 0, k); n += k; }
            out.close(); if (n >= 0x4000000 && part.renameTo(rom())) return true;
        } catch (Exception e) { android.util.Log.w("GanbaRide", e); }
        part.delete(); return false;
    }

    // ---- the picture ----
    @Override public void surfaceCreated(SurfaceHolder h) { }
    @Override public void surfaceChanged(SurfaceHolder h, int f, int w, int height) { if (Build.VERSION.SDK_INT >= 30) h.getSurface().setFrameRate(60, Surface.FRAME_RATE_COMPATIBILITY_FIXED_SOURCE); surface(h.getSurface()); }
    @Override public void surfaceDestroyed(SurfaceHolder h) { surface(null); }
    @Override public void doFrame(long ns) { if (!shown) return; if (arcade && over()) { pause(true); restart(); return; } if (online && lost()) { shown = false; pause(true); new AlertDialog.Builder(this, android.R.style.Theme_DeviceDefault_Dialog_Alert).setMessage(R.string.lost).setPositiveButton(android.R.string.ok, null).setOnDismissListener(x -> restart()).show(); return; }
        Display d = getWindowManager().getDefaultDisplay(); vsync(ns, d.getRefreshRate()); Choreographer.getInstance().postFrameCallbackDelayed(this, 500); }
    @Override protected void onResume() { super.onResume(); shown = true; pause(false); Choreographer.getInstance().postFrameCallback(this); }
    @Override protected void onPause() { shown = false; keys = stick = 0; pad.release(); pause(true); super.onPause(); }
    @Override public void onWindowFocusChanged(boolean on) {
        super.onWindowFocusChanged(on); if (!on) { keys = stick = 0; send(); return; }
        if (Build.VERSION.SDK_INT >= 30) { WindowInsetsController c = getWindow().getInsetsController(); c.setSystemBarsBehavior(WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE); c.hide(WindowInsets.Type.systemBars()); }
        else getWindow().getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY | View.SYSTEM_UI_FLAG_FULLSCREEN | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_LAYOUT_STABLE | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION);
    }
    void send() {
        final int all = keys | stick | pad.keys; input(all & ~SPEED | pad.touch);
        if ((all & ~sent & SPEED) != 0 && !online) { speed(fast = (fast + 1) % 3); pad.invalidate(); } sent = all;
    }

    // ---- controllers and keyboards ----
    @Override public boolean dispatchKeyEvent(KeyEvent e) {
        if (running) for (int[] k : KEYS) if (k[0] == e.getKeyCode()) {
            if (e.getAction() == KeyEvent.ACTION_DOWN) { keys |= k[1]; pad.hide(true); } else keys &= ~k[1];
            send(); return true;
        }
        return super.dispatchKeyEvent(e);
    }
    @Override public boolean dispatchGenericMotionEvent(MotionEvent e) {
        if (!running || !e.isFromSource(InputDevice.SOURCE_JOYSTICK) || e.getAction() != MotionEvent.ACTION_MOVE) return super.dispatchGenericMotionEvent(e);
        float x = e.getAxisValue(MotionEvent.AXIS_X) + e.getAxisValue(MotionEvent.AXIS_HAT_X), y = e.getAxisValue(MotionEvent.AXIS_Y) + e.getAxisValue(MotionEvent.AXIS_HAT_Y);
        int v = (x > .5f ? RIGHT : x < -.5f ? LEFT : 0) | (y > .5f ? DOWN : y < -.5f ? UP : 0) | (Math.max(e.getAxisValue(MotionEvent.AXIS_RTRIGGER), e.getAxisValue(MotionEvent.AXIS_GAS)) > .5f ? SPEED : 0); if (v != 0) pad.hide(true);
        if (v != stick) { stick = v; send(); } return true;
    }

    // ---- the menu ----
    @Override public void onBackPressed() { menu(); }
    void menu() {
        if (waiting) { stop(); return; }
        if (!running) { finish(); return; }
        final String[] name = {"pad", "buzz", "smooth", "chinese"}; final boolean[] on = new boolean[4]; for (int i = 0; i < 4; i++) on[i] = prefs.getBoolean(name[i], true); on[3] = !on[3];      // the last one says "Japanese"
        final boolean japanese = on[3]; pause(true);
        AlertDialog.Builder box = new AlertDialog.Builder(this, android.R.style.Theme_DeviceDefault_Dialog_Alert); if (arcade) box.setNeutralButton(R.string.back, (d, i) -> restart());
        box.setTitle(arcade ? R.string.app_arcade : R.string.app).setMultiChoiceItems(getResources().getStringArray(R.array.menu), on, (d, i, v) -> on[i] = v)
            .setPositiveButton(R.string.resume, null).setNegativeButton(R.string.quit, (d, i) -> { if (online) bye(); finishAndRemoveTask(); if (arcade) Runtime.getRuntime().exit(0); })
            .setOnDismissListener(d -> {
                SharedPreferences.Editor p = prefs.edit(); for (int i = 0; i < 4; i++) p.putBoolean(name[i], on[i] ^ i == 3); p.commit(); smooth(on[2]); pad.hide(false);
                if (on[3] != japanese) restart();      // the texts are read at the start
                if (shown) pause(false);
            }).show();
    }
}
