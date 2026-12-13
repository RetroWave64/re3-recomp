package com.re3thor.setup;

import android.app.Activity;
import android.content.ContentResolver;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.res.ColorStateList;
import android.database.Cursor;
import android.graphics.Color;
import android.graphics.Typeface;
import android.net.Uri;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.StatFs;
import android.provider.DocumentsContract;
import android.util.Log;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.View;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.TextView;

import com.re3thor.game.BuildConfig;
import com.re3thor.game.GameActivity;
import com.re3thor.game.GameFiles;
import com.re3thor.game.TouchPad;

import org.json.JSONObject;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;
import java.security.MessageDigest;
import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;

/**
 * The app's front door. With the game files in place (the app's external files folder) it shows
 * the start screen: Resident Evil 3, The Mercenaries (RE3_MERCE.exe, when the folder had it) and
 * the picture (640x480, the default, or 1024x768: the game's own setting in bio3.ini), making the
 * tracker's map files first if they're missing. Otherwise it asks for the user's own GOG
 * Resident Evil 3 folder (copied to the device), checks it holds the ResidentEvil3.exe this build
 * was made from, copies the game files over and makes the map files from them (MapExport).
 * Saves already in the app are never replaced.
 *
 * Only the GOG release: the Steam one's exe is wrapped in copy protection (Enigma Protector)
 * that this project doesn't remove.
 */
public final class SetupActivity extends Activity {
    /** Start with this extra set to show the setup screen even when the game is in place. */
    public static final String EXTRA_SETUP = "setup";
    private static final String TAG = "re3setup";
    private static final int PICK = 1;
    private static final int ROFS = 15;
    /** The GOG exe's PE SizeOfImage (as tools/lift.py checks), when the build has no exe hash. */
    private static final int GOG_SIZE_OF_IMAGE = 0x667000;

    /** Start-screen choices (SharedPreferences): the sharper picture, and the game played last. */
    private static final String PREFS = "start", PREF_SHARP = "sharp", PREF_LAST = "last";

    private final Handler ui = new Handler(Looper.getMainLooper());
    private SharedPreferences prefs;
    private File gameDir;
    private TextView body, status, choose;
    private ProgressBar bar;
    private Menu menu;
    private Backdrop backdrop;
    private TitleArt art;
    private boolean launching;
    private volatile boolean busy;

    @Override
    protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        gameDir = GameFiles.dir(this);
        prefs = getSharedPreferences(GameFiles.prefs(PREFS), MODE_PRIVATE);
        boolean force = getIntent().getBooleanExtra(EXTRA_SETUP, false);
        if (!force && gameReady(gameDir)) {
            boolean built = gamesBuilt();
            if (built && mapsReady(gameDir)) { showMenu(); return; }
            buildUi();
            body.setText(built ? "Making the tracker's map from your game files…"
                    : "Making the game from your game files. This takes a few minutes, once.");
            choose.setVisibility(View.GONE);
            bar.setVisibility(View.VISIBLE);
            run(() -> { if (!built) buildGames(); makeMaps(); return null; });
            return;
        }
        buildUi();
    }

    // ---------------------------------------------------------------- screens

    // The look: black, the game's own screens behind (TitleArt, from the user's game files once
    // they are in the app), blood-red titles, and a menu like the game's: spaced serif capitals,
    // the choice in white with a red glow, moved with the d-pad and taken with A (or a tap).
    private static final int RED = 0xFFC0141C, GLOW = 0xFFE0101A, DIM = 0xFF7E7A76, PALE = 0xFFD2CEC8;
    private static final Typeface SERIF = Typeface.create(Typeface.SERIF, Typeface.BOLD);

    private float dp() { return getResources().getDisplayMetrics().density; }

    /** A full-screen stage: the backdrop with the given content on top, faded in from black. */
    private FrameLayout stage(Backdrop bg, View content) {
        FrameLayout root = new FrameLayout(this);
        root.setBackgroundColor(Color.BLACK);
        root.addView(bg, new FrameLayout.LayoutParams(-1, -1));
        root.addView(content, new FrameLayout.LayoutParams(-1, -1));
        content.setAlpha(0f);
        content.animate().alpha(1f).setDuration(500).start();
        setContentView(root);
        hideBars();
        return root;
    }

    /** Reads the game's screens off the UI thread, then hands them over on it. */
    private void loadArt(java.util.function.Consumer<TitleArt> then) {
        if (art != null) { then.accept(art); return; }
        new Thread(() -> {
            TitleArt a = TitleArt.load(gameDir);
            ui.post(() -> { if (a != null) { art = a; then.accept(a); } });
        }, "titleart").start();
    }

    private void buildUi() {
        float dp = dp();
        menu = new Menu();
        backdrop = new Backdrop(this, 0.55f, false);
        if (gameReady(gameDir)) loadArt(a -> backdrop.show(a.backdrop, true));

        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setGravity(Gravity.CENTER);
        int pad = (int) (48 * dp);
        root.setPadding(pad, pad / 2, pad, pad / 2);

        TextView title = text(34, RED);
        title.setTypeface(SERIF);
        title.setLetterSpacing(0.22f);
        title.setShadowLayer(10 * dp, 0, 0, 0xFF000000);
        title.setText("RESIDENT EVIL 3");
        root.addView(title);

        TextView sub = text(15, DIM);
        sub.setTypeface(SERIF);
        sub.setLetterSpacing(0.6f);
        sub.setText("SET UP");
        root.addView(sub);

        View rule = new View(this);
        rule.setBackgroundColor(0xA0C0141C);
        LinearLayout.LayoutParams rlp = new LinearLayout.LayoutParams((int) (240 * dp), Math.max(1, (int) dp));
        rlp.topMargin = (int) (14 * dp);
        root.addView(rule, rlp);

        body = text(16, PALE);
        body.setLineSpacing(0, 1.2f);
        body.setMaxWidth((int) (720 * dp));
        body.setText("Choose the folder of your GOG copy of Resident Evil 3: the one with "
                + "ResidentEvil3.exe and Rofs1.dat in it. Copy it from your PC to this device first, "
                + "for example into Download/RE3.\n\nThe game files are copied into the app "
                + "(about 360 MB) and the tracker's map is made from them."
                + (BuildConfig.ON_DEVICE ? " Then the game is made from your ResidentEvil3.exe on "
                + "this device: a few minutes, once." : "")
                + " The Steam release "
                + "can't be used: its game program is copy-protected.");
        body.setPadding(0, (int) (18 * dp), 0, (int) (22 * dp));
        root.addView(body);

        choose = menu.add("CHOOSE FOLDER", this::pick, null, null);
        root.addView(choose);

        bar = new ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal);
        bar.setMax(1000);
        bar.setVisibility(View.GONE);
        bar.setProgressTintList(ColorStateList.valueOf(RED));
        bar.setProgressBackgroundTintList(ColorStateList.valueOf(0xFF2A2626));
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams((int) (560 * dp), (int) (6 * dp));
        lp.topMargin = (int) (22 * dp);
        root.addView(bar, lp);

        status = text(14, DIM);
        status.setPadding(0, (int) (10 * dp), 0, 0);
        root.addView(status);

        stage(backdrop, root);
        getWindow().addFlags(android.view.WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        menu.select(0);
    }

    private TextView text(int sp, int color) {
        TextView t = new TextView(this);
        t.setTextSize(TypedValue.COMPLEX_UNIT_SP, sp);
        t.setTextColor(color);
        t.setGravity(Gravity.CENTER);
        return t;
    }

    private void hideBars() {
        getWindow().setDecorFitsSystemWindows(false);
        WindowInsetsController c = getWindow().getInsetsController();
        if (c == null) return;
        c.hide(WindowInsets.Type.systemBars());
        c.setSystemBarsBehavior(WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
    }

    private void pick() {
        if (busy) return;
        // Start in Download: the picker can't use the storage root or Download itself,
        // so the game folder is one tap away from here.
        Intent i = new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE);
        i.putExtra(DocumentsContract.EXTRA_INITIAL_URI, DocumentsContract.buildDocumentUri(
                "com.android.externalstorage.documents", "primary:Download"));
        startActivityForResult(i, PICK);
    }

    @Override
    protected void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request, result, data);
        if (request != PICK || result != RESULT_OK || data == null || data.getData() == null) return;
        Uri tree = data.getData();
        choose.setEnabled(false);
        bar.setVisibility(View.VISIBLE);
        bar.setProgress(0);
        menu.refresh();
        run(() -> {
            importFrom(tree);
            ui.post(() -> loadArt(a -> backdrop.show(a.backdrop, true)));
            if (!gamesBuilt()) buildGames();
            makeMaps();
            return null;
        });
    }

    /** Runs the work off the UI thread; on success shows the start screen, on failure says why. */
    private void run(Work w) {
        busy = true;
        new Thread(() -> {
            try {
                w.run();
                ui.post(() -> { busy = false; showMenu(); });
            } catch (Exception e) {
                Log.w(TAG, "setup failed", e);
                String msg = e instanceof SetupException ? e.getMessage() : "Something went wrong: " + e;
                ui.post(() -> {
                    busy = false;
                    if (status != null) { status.setTextColor(0xFFFF6B6B); status.setText(msg); }
                    if (choose != null) { choose.setVisibility(View.VISIBLE); choose.setEnabled(true); menu.select(0); }
                    if (bar != null) bar.setVisibility(View.GONE);
                });
            }
        }, "setup").start();
    }

    private interface Work { Object run() throws Exception; }

    private static final class SetupException extends Exception {
        SetupException(String m) { super(m); }
    }

    private void say(String s) { ui.post(() -> { status.setTextColor(DIM); status.setText(s); }); }

    private void progress(long done, long total) {
        int p = total > 0 ? (int) (done * 1000 / total) : 0;
        ui.post(() -> bar.setProgress(p));
    }

    // ---------------------------------------------------------------- start screen

    private void showMenu() {
        float dp = dp();
        menu = new Menu();
        boolean merceOk = mercePlayable();
        backdrop = new Backdrop(this, 0f, true);

        LinearLayout col = new LinearLayout(this);
        col.setOrientation(LinearLayout.VERTICAL);
        col.setGravity(Gravity.CENTER_HORIZONTAL | Gravity.BOTTOM);
        col.setPadding(0, 0, 0, (int) (14 * dp));

        TextView re3 = menu.add("RESIDENT EVIL 3", () -> launch(GameActivity.EXE_RE3), null,
                () -> "Start the game.");
        TextView merce = !merceOk ? null : menu.add("THE MERCENARIES", () -> launch(GameActivity.EXE_MERCE), null,
                () -> "Operation Mad Jackal: get to the end before the clock runs out.");
        TextView options = menu.add("OPTIONS", this::showOptions, null,
                () -> "Picture, tracker, mini-map and touch controls.");
        TextView again = menu.add("SET UP AGAIN", () -> {
            startActivity(new Intent(this, SetupActivity.class).putExtra(EXTRA_SETUP, true));
            finish();
        }, null, () -> "Choose the game folder again (and copy RE3_MERCE.exe, if it is new).");

        col.addView(re3);
        if (merce != null) col.addView(merce);
        LinearLayout.LayoutParams gap = new LinearLayout.LayoutParams(-2, -2);
        gap.topMargin = (int) (8 * dp);
        col.addView(options, gap);
        col.addView(again);
        addFooter(col);

        menu.onSelect = i -> {
            if (art == null) return;
            View v = menu.items.get(i);
            if (v == merce) backdrop.show(art.merce, true);
            else if (v == re3) backdrop.show(art.re3, true);
        };
        boolean last = merce != null && GameActivity.EXE_MERCE.equals(prefs.getString(PREF_LAST, ""));
        loadArt(a -> backdrop.show(last && a.merce != null ? a.merce : a.re3, true));
        stage(backdrop, col);
        menu.select(backFromOptions ? menu.items.indexOf(options) : last ? 1 : 0);
        backFromOptions = false;
    }

    /** Set when the options page goes back, so the menu comes back with OPTIONS chosen. */
    private boolean backFromOptions;

    /** The settings, on a page of their own: the game's title art stays clear of them. */
    private void showOptions() {
        float dp = dp();
        menu = new Menu();
        backdrop = new Backdrop(this, 0.72f, true);   // the art dark behind the settings

        LinearLayout col = new LinearLayout(this);
        col.setOrientation(LinearLayout.VERTICAL);
        col.setGravity(Gravity.CENTER_HORIZONTAL | Gravity.BOTTOM);
        col.setPadding(0, 0, 0, (int) (14 * dp));

        Runnable flip = () -> {
            prefs.edit().putBoolean(PREF_SHARP, !prefs.getBoolean(PREF_SHARP, false)).apply();
            menu.refresh();
        };
        TextView picture = menu.add("", flip, flip, () -> prefs.getBoolean(PREF_SHARP, false)
                ? "Sharper models and text; the device works about three times as hard and runs warmer."
                : "About a third of the work of 1024×768: cooler, and steady in busy scenes.");
        menu.label(picture, () -> "PICTURE   " + (prefs.getBoolean(PREF_SHARP, false) ? "1024 × 768" : "640 × 480"));
        // SCREEN: how the 4:3 picture fills the wide screen (RE3_ASPECT, re3_main.c)
        java.util.function.IntSupplier aspectAt = () -> {
            int i = java.util.Arrays.asList(GameActivity.ASPECTS).indexOf(GameActivity.aspect(this));
            return i < 0 ? 0 : i;
        };
        Runnable flipAspect = () -> {
            prefs.edit().putString(GameActivity.PREF_ASPECT,
                    GameActivity.ASPECTS[(aspectAt.getAsInt() + 1) % GameActivity.ASPECTS.length]).apply();
            menu.refresh();
        };
        TextView screen = menu.add("", flipAspect, flipAspect, () -> new String[] {
                "The whole picture, stretched to fill the screen.",
                "The picture as the game drew it, with black bars at the sides.",
                "The screen filled at the right shape; the top and bottom are cut off.",
        }[aspectAt.getAsInt()]);
        menu.label(screen, () -> "SCREEN   " + new String[] { "STRETCH", "4 : 3", "ZOOM" }[aspectAt.getAsInt()]);
        // RESOLUTION: the 3D drawn 1, 2 or 3 times the picture's size on the GPU (RE3_SCALE)
        Runnable flipScale = () -> {
            prefs.edit().putInt(GameActivity.PREF_SCALE, GameActivity.scale(this) % GameActivity.SCALE_MAX + 1).apply();
            menu.refresh();
        };
        TextView resolution = menu.add("", flipScale, flipScale, () -> new String[] {
                "Models and effects drawn at the picture's own size, as the game draws them.",
                "Models and effects drawn at twice the size: smoother edges and finer detail. "
                        + "The work is the GPU's; backgrounds stay as they were made.",
                "Models and effects at three times the size: the smoothest edges. "
                        + "The GPU works hardest; backgrounds stay as they were made.",
        }[GameActivity.scale(this) - 1]);
        menu.label(resolution, () -> {
            int s = GameActivity.scale(this), w = prefs.getBoolean(PREF_SHARP, false) ? 1024 : 640, h = w * 3 / 4;
            return "RESOLUTION   " + (s == 1 ? "ORIGINAL" : s + "×  (" + w * s + " × " + h * s + ")");
        });
        // TRACKER: MAP, then STATUS, then OFF (stored as on/off and the page it opens on)
        java.util.function.IntSupplier trackerAt = () -> !prefs.getBoolean(GameActivity.PREF_TRACKER, true) ? 2
                : prefs.getBoolean(GameActivity.PREF_TRACKER_STATUS, false) ? 1 : 0;
        Runnable flipTracker = () -> {
            int next = (trackerAt.getAsInt() + 1) % 3;
            prefs.edit().putBoolean(GameActivity.PREF_TRACKER, next != 2)
                    .putBoolean(GameActivity.PREF_TRACKER_STATUS, next == 1).apply();
            menu.refresh();
        };
        String[] trackerHelp = {
                "The map, your condition and your items on the bottom screen.",
                "The bottom screen as the status screen: your condition, weapon and items. MAP turns it to the map.",
                "The bottom screen stays black. The tracker still keeps the rooms you explore." };
        TextView tracker = menu.add("", flipTracker, flipTracker, () -> trackerHelp[trackerAt.getAsInt()]);
        menu.label(tracker, () -> "TRACKER   " + new String[] { "MAP", "STATUS", "OFF" }[trackerAt.getAsInt()]);
        Runnable flipMini = () -> {
            int i = java.util.Arrays.asList(GameActivity.MINIMAPS).indexOf(GameActivity.miniMapMode(this));
            prefs.edit().putString(GameActivity.PREF_MINIMAP, GameActivity.MINIMAPS[(i + 1) % GameActivity.MINIMAPS.length]).apply();
            menu.refresh();
        };
        TextView mini = menu.add("", flipMini, flipMini, () -> {
            switch (GameActivity.miniMapMode(this)) {
                case GameActivity.MINIMAP_ON: return "The map in the top-left corner of the game. Tap it to make it bigger.";
                case GameActivity.MINIMAP_OFF: return "No map over the game.";
                default: return "The map over the game when the device has no second screen.";
            }
        });
        menu.label(mini, () -> "MINI MAP   " + GameActivity.miniMapMode(this).toUpperCase(java.util.Locale.ROOT));
        Runnable flipTouch = () -> {
            String now = TouchPad.mode(this);
            int i = java.util.Arrays.asList(TouchPad.MODES).indexOf(now);
            prefs.edit().putString(TouchPad.PREF_MODE, TouchPad.MODES[(i + 1) % TouchPad.MODES.length]).apply();
            menu.refresh();
        };
        TextView touch = menu.add("", flipTouch, flipTouch, () -> {
            switch (TouchPad.mode(this)) {
                case TouchPad.MODE_ON: return "On-screen controls always. The gear at the top changes their layout.";
                case TouchPad.MODE_OFF: return "No on-screen controls.";
                default: return "On-screen controls when no controller is connected. A touch shows them, a controller button hides them.";
            }
        });
        menu.label(touch, () -> "TOUCH   " + TouchPad.mode(this).toUpperCase(java.util.Locale.ROOT));
        Runnable flipControls = () -> {
            prefs.edit().putBoolean(GameActivity.PREF_MODERN, !prefs.getBoolean(GameActivity.PREF_MODERN, false)).apply();
            menu.refresh();
        };
        TextView controls = menu.add("", flipControls, flipControls, () -> prefs.getBoolean(GameActivity.PREF_MODERN, false)
                ? "The stick moves you the way you push it on screen. The d-pad stays tank controls."
                : "Tank controls, as the game was made: up walks forward, left and right turn.");
        menu.label(controls, () -> "CONTROLS   " + (prefs.getBoolean(GameActivity.PREF_MODERN, false) ? "MODERN" : "CLASSIC"));
        Runnable flipPerf = () -> {
            prefs.edit().putBoolean(GameActivity.PREF_PERF, !prefs.getBoolean(GameActivity.PREF_PERF, false)).apply();
            menu.refresh();
        };
        TextView perf = menu.add("", flipPerf, flipPerf, () -> prefs.getBoolean(GameActivity.PREF_PERF, false)
                ? "Frames a second and frame times in the top-right corner. The game runs at 30 (33 ms a frame)."
                : "No frame counter over the game.");
        menu.label(perf, () -> "PERFORMANCE   " + (prefs.getBoolean(GameActivity.PREF_PERF, false) ? "ON" : "OFF"));
        Runnable back = () -> { backFromOptions = true; showMenu(); };
        TextView done = menu.add("BACK", back, null, () -> "Back to the games.");
        menu.back = back;

        col.addView(picture);
        col.addView(screen);
        col.addView(resolution);
        col.addView(tracker);
        col.addView(mini);
        col.addView(touch);
        col.addView(controls);
        col.addView(perf);
        LinearLayout.LayoutParams gap = new LinearLayout.LayoutParams(-2, -2);
        gap.topMargin = (int) (8 * dp);
        col.addView(done, gap);
        addFooter(col);

        loadArt(a -> backdrop.show(a.re3, true));
        stage(backdrop, col);
        menu.select(0);
    }

    /** The help line under the menu and the keys it takes. */
    private void addFooter(LinearLayout col) {
        float dp = dp();
        TextView help = text(13, PALE);
        help.setPadding(0, (int) (10 * dp), 0, (int) (4 * dp));
        help.setMinLines(1);
        col.addView(help);
        menu.help = help;

        TextView keys = text(11, DIM);
        keys.setLetterSpacing(0.15f);
        keys.setText(menu.back != null ? "▲ ▼  MOVE      ◀ ▶  CHANGE      Ⓐ  SELECT      Ⓑ  BACK"
                : "▲ ▼  MOVE      Ⓐ  SELECT");
        col.addView(keys);
    }

    // ---------------------------------------------------------------- the menu

    /**
     * A menu like the game's: the choice glows, the d-pad (or stick) moves it, A, Start or Enter
     * takes it, left and right change a setting, and a tap does both. Android's own focus isn't
     * used: in touch mode it would need two taps.
     */
    private final class Menu {
        final List<TextView> items = new ArrayList<>();
        private final List<Runnable> takes = new ArrayList<>(), sides = new ArrayList<>();
        private final List<java.util.function.Supplier<String>> helps = new ArrayList<>(), labels = new ArrayList<>();
        TextView help;
        java.util.function.IntConsumer onSelect;
        /** B (or Back) on a page under the menu: back to it. Null on the menu itself. */
        Runnable back;
        private int sel = -1;
        private android.animation.ObjectAnimator pulse;

        TextView add(String label, Runnable take, Runnable side, java.util.function.Supplier<String> helpText) {
            float dp = dp();
            TextView t = text(20, DIM);
            t.setTypeface(SERIF);
            t.setLetterSpacing(0.2f);
            t.setText(label);
            t.setPadding((int) (24 * dp), (int) (3 * dp), (int) (24 * dp), (int) (3 * dp));
            int i = items.size();
            t.setOnClickListener(v -> { if (usable(i)) { select(i); take.run(); } });
            // A tap still works; but no Android focus, whose outline would show over the glow.
            t.setFocusable(false);
            t.setDefaultFocusHighlightEnabled(false);
            items.add(t);
            takes.add(take);
            sides.add(side);
            helps.add(helpText);
            labels.add(null);
            return t;
        }

        /** The item's text comes from this (a setting's current value). */
        void label(TextView t, java.util.function.Supplier<String> text) {
            labels.set(items.indexOf(t), text);
            t.setText(text.get());
        }

        private boolean usable(int i) {
            TextView t = items.get(i);
            return !launching && t.isEnabled() && t.getVisibility() == View.VISIBLE;
        }

        void select(int i) {
            if (i < 0 || i >= items.size()) return;
            sel = i;
            refresh();
            if (onSelect != null) onSelect.accept(i);
        }

        void refresh() {
            float dp = dp();
            for (int i = 0; i < items.size(); i++) {
                TextView t = items.get(i);
                if (labels.get(i) != null) t.setText(labels.get(i).get());
                boolean on = i == sel && t.isEnabled();
                t.setTextColor(on ? Color.WHITE : t.isEnabled() ? DIM : 0xFF4A4644);
                t.setShadowLayer(on ? 14 * dp : 4 * dp, 0, 0, on ? GLOW : 0xFF000000);
                t.setAlpha(1f);
            }
            if (pulse != null) pulse.cancel();
            if (sel >= 0 && items.get(sel).isEnabled()) {
                pulse = android.animation.ObjectAnimator.ofFloat(items.get(sel), View.ALPHA, 1f, 0.72f);
                pulse.setDuration(900);
                pulse.setRepeatCount(android.animation.ValueAnimator.INFINITE);
                pulse.setRepeatMode(android.animation.ValueAnimator.REVERSE);
                pulse.start();
            }
            if (help != null) help.setText(sel >= 0 && helps.get(sel) != null ? helps.get(sel).get() : "");
        }

        private void move(int d) {
            for (int i = sel + d; i >= 0 && i < items.size(); i += d)
                if (usable(i)) { select(i); return; }
        }

        boolean key(KeyEvent e) {
            boolean down = e.getAction() == KeyEvent.ACTION_DOWN;
            switch (e.getKeyCode()) {
                case KeyEvent.KEYCODE_DPAD_UP: if (down) move(-1); return true;
                case KeyEvent.KEYCODE_DPAD_DOWN: if (down) move(1); return true;
                case KeyEvent.KEYCODE_DPAD_LEFT:
                case KeyEvent.KEYCODE_DPAD_RIGHT:
                    if (down && e.getRepeatCount() == 0 && sel >= 0 && usable(sel) && sides.get(sel) != null) sides.get(sel).run();
                    return true;
                case KeyEvent.KEYCODE_BUTTON_A:
                case KeyEvent.KEYCODE_BUTTON_START:
                case KeyEvent.KEYCODE_ENTER:
                case KeyEvent.KEYCODE_DPAD_CENTER:
                    if (!down && sel >= 0 && usable(sel)) takes.get(sel).run();
                    return true;
                case KeyEvent.KEYCODE_BUTTON_B:
                case KeyEvent.KEYCODE_BACK:
                    if (back == null || launching) return false;
                    if (!down) back.run();
                    return true;
                default:
                    return false;
            }
        }
    }

    @Override
    public boolean dispatchKeyEvent(KeyEvent e) {
        if (menu != null && menu.key(e)) return true;
        return super.dispatchKeyEvent(e);
    }

    private void launch(String exe) {
        if (launching) return;
        launching = true;
        try {
            applyPicture(new File(gameDir, "bio3.ini"), prefs.getBoolean(PREF_SHARP, false));
        } catch (IOException e) {
            Log.w(TAG, "bio3.ini: picture size not set", e);
        }
        prefs.edit().putString(PREF_LAST, exe).apply();
        // Fade to black, as the game does between screens, then start it.
        View root = findViewById(android.R.id.content);
        root.animate().alpha(0f).setDuration(350).withEndAction(() -> {
            startActivity(new Intent(this, GameActivity.class)
                    .putExtra(GameActivity.EXTRA_EXE, exe)
                    .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));
            finish();
            overridePendingTransition(0, 0);
        }).start();
    }

    /** The Direct3D HAL device (IID_IDirect3DHALDevice, 84E63DE0-46AA-11CF-816F-0000C020156E) as the
     *  game writes a device in bio3.ini: its 16 bytes in memory order, each low digit first. It is
     *  the one device the runtime offers. */
    static final String HAL_DEVICE = "0ed36e48aa64fc1118f600000c0251e6";

    /** The game's own picture settings in bio3.ini, which it reads at start.
     *
     *  [Fullscreen] Driver, Device, Width, Height and BPP: the game takes the mode only when Driver
     *  and Device name a device it finds (Driver=NULL is the primary display); otherwise it ignores
     *  the other three and starts in 640x480 at 16-bit colour, which the renderer draws on its slow
     *  path. GOG's bio3.ini has the right Driver and Device; a bio3.ini made here, or one from
     *  elsewhere, may not, so all five are written.
     *
     *  [Video] TextureAdjust=off: "on" moves every texture half a texel (for 1999's graphics
     *  cards), so each tile of a background, mask, movie frame or text samples its neighbour's
     *  edge, and hairlines show along the tiles' edges. The renderer samples texels exactly, so it
     *  needs no adjusting. GOG's bio3.ini has it off; the game writes "on" when the file has no
     *  [Video] section, as a bio3.ini made here had none.
     *
     *  The file is also tidied: a section that appears more than once (the runtime's old ini
     *  writer added one at every write) becomes one, each key keeping its first value. */
    static void applyPicture(File ini, boolean sharp) throws IOException {
        String w = sharp ? "1024" : "640", h = sharp ? "768" : "480";
        // sections by name (lower case), in the order first seen; "" holds lines before any section
        java.util.LinkedHashMap<String, List<String>> secs = new java.util.LinkedHashMap<>();
        java.util.Map<String, String> header = new java.util.HashMap<>();
        java.util.Map<String, java.util.Set<String>> keys = new java.util.HashMap<>();
        secs.put("", new ArrayList<>());
        keys.put("", new java.util.HashSet<>());
        String cur = "";
        if (ini.isFile()) {
            for (String l : new String(MapExport.readFile(ini), StandardCharsets.ISO_8859_1).split("\r?\n", -1)) {
                String t = l.trim();
                if (t.isEmpty()) continue;
                if (t.startsWith("[")) {
                    int e = t.indexOf(']');
                    cur = (e > 0 ? t.substring(1, e) : t.substring(1)).trim().toLowerCase(java.util.Locale.ROOT);
                    if (!secs.containsKey(cur)) {
                        secs.put(cur, new ArrayList<>());
                        keys.put(cur, new java.util.HashSet<>());
                        header.put(cur, t);
                    }
                    continue;
                }
                int eq = l.indexOf('=');
                if (eq > 0 && !t.startsWith(";")) {
                    String k = l.substring(0, eq).trim().toLowerCase(java.util.Locale.ROOT);
                    if (!keys.get(cur).add(k)) continue;        // a later copy of the key: the game reads the first
                }
                secs.get(cur).add(l);
            }
        }
        // { section, key, value }
        String[][] want = {
            { "Fullscreen", "Driver", "NULL" }, { "Fullscreen", "Device", HAL_DEVICE },
            { "Fullscreen", "Width", w }, { "Fullscreen", "Height", h }, { "Fullscreen", "BPP", "32" },
            { "Video", "TextureAdjust", "off" },
        };
        for (String[] skv : want) {
            String name = skv[0].toLowerCase(java.util.Locale.ROOT);
            if (!secs.containsKey(name)) {
                secs.put(name, new ArrayList<>());
                header.put(name, "[" + skv[0] + "]");
            }
            List<String> sec = secs.get(name);
            boolean got = false;
            for (int i = 0; i < sec.size(); i++) {
                int eq = sec.get(i).indexOf('=');
                if (eq > 0 && sec.get(i).substring(0, eq).trim().equalsIgnoreCase(skv[1])) { sec.set(i, skv[1] + "=" + skv[2]); got = true; }
            }
            if (!got) sec.add(skv[1] + "=" + skv[2]);
        }
        StringBuilder s = new StringBuilder();
        for (java.util.Map.Entry<String, List<String>> e : secs.entrySet()) {
            if (!e.getKey().isEmpty()) {
                if (s.length() > 0) s.append("\r\n");
                s.append(header.get(e.getKey())).append("\r\n");
            }
            for (String l : e.getValue()) s.append(l).append("\r\n");
        }
        byte[] out = s.toString().getBytes(StandardCharsets.ISO_8859_1);
        if (ini.isFile() && java.util.Arrays.equals(out, MapExport.readFile(ini))) return;
        File tmp = new File(ini.getPath() + ".tmp");
        try (OutputStream o = new FileOutputStream(tmp)) { o.write(out); }
        if (!tmp.renameTo(ini)) {
            try (OutputStream o = new FileOutputStream(ini)) { o.write(out); }
            tmp.delete();
        }
    }

    /** RE3_MERCE.exe was copied, and its library is in the APK or made on this device. */
    private boolean mercePlayable() {
        if (!new File(gameDir, GameActivity.EXE_MERCE).isFile()) return false;
        if (BuildConfig.ON_DEVICE) return OnDeviceBuild.ready(this, OnDeviceBuild.Game.MERCE);
        return new File(getApplicationInfo().nativeLibraryDir, "libmerce.so").isFile();
    }

    // ---------------------------------------------------------------- checks

    private static boolean gameReady(File dir) {
        if (!new File(dir, "ResidentEvil3.exe").isFile()) return false;
        for (int i = 1; i <= ROFS; i++) if (!new File(dir, "Rofs" + i + ".dat").isFile()) return false;
        File[] movies = new File(dir, "zmovie").listFiles();
        return movies != null && movies.length > 0;
    }

    private static boolean mapsReady(File dir) {
        File items = new File(dir, "items");
        String[] pics = items.list();
        return new File(dir, "mapdata.json").isFile() && gamemapCurrent(new File(dir, "gamemap.json"))
                && pics != null && pics.length > 0;
    }

    /** gamemap.json is there and made by this version of MapExport (or a later one). */
    private static boolean gamemapCurrent(File f) {
        if (!f.isFile()) return false;
        try {
            JSONObject o = new JSONObject(new String(MapExport.readFile(f), StandardCharsets.UTF_8));
            return o.optInt("version") >= MapExport.GAMEMAP_VERSION;
        } catch (Exception e) {
            return false;
        }
    }

    // ---------------------------------------------------------------- import

    /** A file or folder in the chosen tree. */
    private static final class Doc {
        final String id, name; final boolean dir; final long size;
        Doc(String id, String name, boolean dir, long size) { this.id = id; this.name = name; this.dir = dir; this.size = size; }
    }

    private List<Doc> list(Uri tree, String parentId) {
        List<Doc> out = new ArrayList<>();
        Uri kids = DocumentsContract.buildChildDocumentsUriUsingTree(tree, parentId);
        String[] cols = {DocumentsContract.Document.COLUMN_DOCUMENT_ID, DocumentsContract.Document.COLUMN_DISPLAY_NAME,
                DocumentsContract.Document.COLUMN_MIME_TYPE, DocumentsContract.Document.COLUMN_SIZE};
        try (Cursor c = getContentResolver().query(kids, cols, null, null, null)) {
            while (c != null && c.moveToNext())
                out.add(new Doc(c.getString(0), c.getString(1),
                        DocumentsContract.Document.MIME_TYPE_DIR.equals(c.getString(2)), c.isNull(3) ? -1 : c.getLong(3)));
        }
        return out;
    }

    private static Doc find(List<Doc> docs, String name) {
        for (Doc d : docs) if (d.name != null && d.name.equalsIgnoreCase(name)) return d;
        return null;
    }

    private void importFrom(Uri tree) throws Exception {
        say("Looking at the folder…");
        String rootId = DocumentsContract.getTreeDocumentId(tree);
        List<Doc> top = list(tree, rootId);
        Doc exe = find(top, "ResidentEvil3.exe");
        if (exe == null)                                    // the folder above the game's?
            for (Doc d : top)
                if (d.dir) {
                    List<Doc> sub = list(tree, d.id);
                    if (find(sub, "ResidentEvil3.exe") != null) { top = sub; exe = find(sub, "ResidentEvil3.exe"); break; }
                }
        if (exe == null)
            throw new SetupException("No ResidentEvil3.exe in that folder. Choose the folder of your GOG "
                    + "Resident Evil 3 (the one with ResidentEvil3.exe and Rofs1.dat).");
        checkExe(readAll(tree, exe));
        // The Mercenaries, when the folder has it and it is the exe this build was made from.
        Doc merce = find(top, GameActivity.EXE_MERCE);
        if (merce != null && !merceAccepted(readAll(tree, merce))) {
            Log.i(TAG, "RE3_MERCE.exe isn't the one this build was made from: no Mercenaries");
            merce = null;
        }

        // what to copy: the exe, Rofs1-15, bio3.ini, zmovie/*, and saves/* when the app has none
        Map<String, Doc> copy = new LinkedHashMap<>();
        copy.put("ResidentEvil3.exe", exe);
        if (merce != null) copy.put(GameActivity.EXE_MERCE, merce);
        for (int i = 1; i <= ROFS; i++) {
            Doc r = find(top, "Rofs" + i + ".dat");
            if (r == null) throw new SetupException("Rofs" + i + ".dat is missing from that folder: the copy isn't complete.");
            copy.put("Rofs" + i + ".dat", r);
        }
        Doc ini = find(top, "bio3.ini");
        if (ini != null) copy.put("bio3.ini", ini);
        Doc zm = find(top, "zmovie");
        if (zm == null || !zm.dir) throw new SetupException("The zmovie folder (the game's movies) is missing from that folder.");
        for (Doc m : list(tree, zm.id)) if (!m.dir) copy.put("zmovie/" + m.name.toLowerCase(Locale.ROOT), m);
        Doc sv = find(top, "saves");
        boolean haveSaves = hasSaves(new File(gameDir, "saves"));
        if (sv != null && sv.dir && !haveSaves)
            for (Doc s : list(tree, sv.id)) if (!s.dir) copy.put("saves/" + s.name.toLowerCase(Locale.ROOT), s);

        long total = 0;
        for (Doc d : copy.values()) total += Math.max(d.size, 0);
        long free = new StatFs(gameDir.getPath()).getAvailableBytes();
        if (free < total + (50L << 20))
            throw new SetupException(String.format(Locale.ROOT, "Not enough space: %d MB needed, %d MB free.",
                    (total >> 20) + 50, free >> 20));

        long done = 0;
        for (Map.Entry<String, Doc> e : copy.entrySet()) {
            File dst = new File(gameDir, e.getKey());
            Doc d = e.getValue();
            say("Copying " + e.getKey() + "…");
            if (dst.isFile() && d.size >= 0 && dst.length() == d.size && !e.getKey().endsWith(".exe")) {
                done += d.size;                              // already here (an earlier, interrupted setup)
                progress(done, total);
                continue;
            }
            final long base = done;
            final long all = total;
            copyDoc(tree, d, dst, n -> progress(base + n, all));
            done += Math.max(d.size, 0);
            progress(done, total);
        }
        if (ini == null) writeDefaultIni(new File(gameDir, "bio3.ini"));
        new File(gameDir, "saves").mkdirs();
        say("Game files copied.");
        Log.i(TAG, "imported " + copy.size() + " files, " + (total >> 20) + " MB");
    }

    private static boolean hasSaves(File dir) {
        String[] names = dir.list();
        if (names != null) for (String n : names) if (n.toLowerCase(Locale.ROOT).endsWith(".sav")) return true;
        return false;
    }

    /** Only the exe this build was made from (its libmain.so is that exe, recompiled). */
    private static void checkExe(byte[] exe) throws Exception {
        String want = BuildConfig.GAME_EXE_SHA256;
        if (!want.isEmpty()) {
            MessageDigest md = MessageDigest.getInstance("SHA-256");
            StringBuilder hex = new StringBuilder();
            for (byte b : md.digest(exe)) hex.append(String.format("%02x", b));
            if (hex.toString().equals(want)) return;
        } else if (sizeOfImage(exe) == GOG_SIZE_OF_IMAGE) {
            return;
        }
        throw new SetupException("That ResidentEvil3.exe isn't the GOG one this app was built from. "
                + (sizeOfImage(exe) == GOG_SIZE_OF_IMAGE ? "It may be a different version or patched."
                : "The Steam release can't be used: its game program is copy-protected."));
    }

    private static boolean merceAccepted(byte[] exe) throws Exception {
        String want = BuildConfig.MERCE_EXE_SHA256;
        if (want.isEmpty()) return BuildConfig.ON_DEVICE && sizeOfImage(exe) == GOG_SIZE_OF_IMAGE;
        MessageDigest md = MessageDigest.getInstance("SHA-256");
        StringBuilder hex = new StringBuilder();
        for (byte b : md.digest(exe)) hex.append(String.format("%02x", b));
        return hex.toString().equals(want);
    }

    private static int sizeOfImage(byte[] d) {
        if (d.length < 0x40) return -1;
        int pe = Le.s32(d, 0x3C);
        return pe > 0 && pe + 0x54 <= d.length ? Le.s32(d, pe + 0x50) : -1;
    }

    private interface Progress { void at(long bytes); }

    private void copyDoc(Uri tree, Doc d, File dst, Progress p) throws IOException {
        dst.getParentFile().mkdirs();
        File tmp = new File(dst.getPath() + ".part");
        ContentResolver cr = getContentResolver();
        try (InputStream in = cr.openInputStream(DocumentsContract.buildDocumentUriUsingTree(tree, d.id));
             OutputStream out = new FileOutputStream(tmp)) {
            if (in == null) throw new IOException("can't open " + d.name);
            byte[] buf = new byte[1 << 20];
            long n = 0, shown = 0;
            for (int r; (r = in.read(buf)) > 0; ) {
                out.write(buf, 0, r);
                n += r;
                if (n - shown >= (4 << 20)) { p.at(n); shown = n; }
            }
        }
        if (dst.exists() && !dst.delete()) throw new IOException("can't replace " + dst);
        if (!tmp.renameTo(dst)) throw new IOException("can't write " + dst);
    }

    private byte[] readAll(Uri tree, Doc d) throws IOException {
        try (InputStream in = getContentResolver().openInputStream(DocumentsContract.buildDocumentUriUsingTree(tree, d.id))) {
            if (in == null) throw new IOException("can't open " + d.name);
            java.io.ByteArrayOutputStream out = new java.io.ByteArrayOutputStream();
            byte[] buf = new byte[1 << 16];
            for (int r; (r = in.read(buf)) > 0; ) out.write(buf, 0, r);
            return out.toByteArray();
        }
    }

    /** Only the paths the game needs, as the GOG install has them, when the copy had no bio3.ini. */
    private static void writeDefaultIni(File f) throws IOException {
        StringBuilder s = new StringBuilder("[General]\r\nSave=.\\saves\r\nRegist=.\\regist.txt\r\nMovie=.\\zmovie\r\n");
        for (int i = 1; i <= ROFS; i++) s.append("Rofs").append(i).append("=.\\rofs").append(i).append(".dat\r\n");
        try (OutputStream o = new FileOutputStream(f)) { o.write(s.toString().getBytes(StandardCharsets.US_ASCII)); }
    }

    // ---------------------------------------------------------------- the game (public APK)

    /** Every game this app can play is ready: in the APK, or (the public APK) made on this device. */
    private boolean gamesBuilt() {
        if (!BuildConfig.ON_DEVICE) return true;
        return OnDeviceBuild.ready(this, OnDeviceBuild.Game.RE3)
                && (!new File(gameDir, GameActivity.EXE_MERCE).isFile() || OnDeviceBuild.ready(this, OnDeviceBuild.Game.MERCE));
    }

    /** The public APK has no game code: it makes each game's library from its exe now in the app.
     *  Resident Evil 3 and The Mercenaries are made side by side: the lifter runs on one core
     *  each, and their compiles share one pool. The bar shows both together, the words the first
     *  game's steps until it is done. */
    private void buildGames() throws Exception {
        List<OnDeviceBuild.Game> todo = new ArrayList<>();
        if (!OnDeviceBuild.ready(this, OnDeviceBuild.Game.RE3)) todo.add(OnDeviceBuild.Game.RE3);
        if (new File(gameDir, GameActivity.EXE_MERCE).isFile() && !OnDeviceBuild.ready(this, OnDeviceBuild.Game.MERCE))
            todo.add(OnDeviceBuild.Game.MERCE);
        if (todo.isEmpty()) return;
        ui.post(() -> bar.setProgress(0));
        int n = todo.size();
        double[] frac = new double[n];
        boolean[] over = new boolean[n];
        java.util.concurrent.ExecutorService pool = OnDeviceBuild.compilePool(this);
        java.util.concurrent.ExecutorService games = java.util.concurrent.Executors.newFixedThreadPool(n);
        List<java.util.concurrent.Future<?>> running = new ArrayList<>();
        for (int i = 0; i < n; i++) {
            final int k = i;
            final OnDeviceBuild.Game g = todo.get(i);
            running.add(games.submit(() -> {
                buildGame(g, pool, new OnDeviceBuild.Progress() {
                    @Override public void step(String text) {
                        boolean mine;
                        synchronized (frac) { mine = k == 0 || over[0]; }
                        if (mine) say(text);
                    }
                    @Override public void fraction(double f) {
                        double sum = 0;
                        synchronized (frac) {
                            frac[k] = f;
                            if (f >= 1) over[k] = true;
                            for (double x : frac) sum += x;
                        }
                        progress((long) (sum / n * 1000), 1000);
                    }
                });
                return null;
            }));
        }
        try {
            for (java.util.concurrent.Future<?> f : running) f.get();
        } catch (java.util.concurrent.ExecutionException e) {
            throw e.getCause() instanceof Exception ? (Exception) e.getCause() : e;
        } finally {
            games.shutdownNow();
            pool.shutdownNow();
        }
    }

    private void buildGame(OnDeviceBuild.Game g, java.util.concurrent.ExecutorService pool,
                           OnDeviceBuild.Progress p) throws Exception {
        try {
            OnDeviceBuild.build(this, g, new File(gameDir, g.exe), pool, p);
        } catch (Exception e) {
            Log.w(TAG, "on-device build failed", e);
            throw new SetupException("Making " + (g == OnDeviceBuild.Game.RE3 ? "the game" : "The Mercenaries")
                    + " failed: " + e.getMessage()
                    + "\nThe details are in Android/data/" + getPackageName() + "/files/" + g.log + ".");
        }
    }

    // ---------------------------------------------------------------- map files

    /** The tracker's map files from the game files now in the app, keeping any room names. */
    private void makeMaps() throws Exception {
        say("Making the tracker's map…");
        Map<String, Object> names = null;
        File gm = new File(gameDir, "gamemap.json");
        if (gm.isFile()) {
            try {
                JSONObject old = new JSONObject(new String(MapExport.readFile(gm), StandardCharsets.UTF_8));
                JSONObject n = old.optJSONObject("names");
                if (n != null) {
                    Map<String, Object> m = new LinkedHashMap<>();
                    for (java.util.Iterator<String> it = n.keys(); it.hasNext(); ) {
                        String k = it.next();
                        m.put(k, n.getString(k));
                    }
                    names = new LinkedHashMap<>();
                    names.put("names", m);
                    if (old.has("names_source")) names.put("names_source", old.getString("names_source"));
                }
            } catch (Exception e) {
                Log.w(TAG, "old gamemap.json unreadable; no room names kept", e);
            }
        }
        long t0 = System.currentTimeMillis();
        MapExport.exportAll(gameDir, gameDir, names);
        Log.i(TAG, "map files made in " + (System.currentTimeMillis() - t0) + " ms" + (names != null ? ", room names kept" : ""));
    }
}
