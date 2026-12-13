package com.re3thor.game;

import android.content.Intent;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.Process;
import android.util.Log;
import android.view.Display;
import android.view.KeyEvent;
import android.view.Window;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.WindowManager;

import com.re3thor.hud.HudPresentation;
import com.re3thor.hud.MiniMap;
import com.re3thor.hud.Tracker;

import org.libsdl.app.SDLActivity;

/** Runs the lifted game (libmain.so) on SDL2. The game files are the user's own GOG copy,
 *  copied to this app's external files folder. The tracker goes on the Thor's bottom screen. */
public class GameActivity extends SDLActivity {
    /** How long Select + Start are held to bring up the leave panel. */
    private static final long LEAVE_HOLD_MS = 1000;
    /** How long the window gets to draw its first frame, and how many restarts that may take. */
    private static final long FIRST_FRAME_MS = 5000;
    private static final int FIRST_FRAME_TRIES = 2;
    static final String EXTRA_TRIES = "tries";
    /** Which game: ResidentEvil3.exe (the default) or RE3_MERCE.exe, The Mercenaries. */
    public static final String EXTRA_EXE = "exe";
    public static final String EXE_RE3 = "ResidentEvil3.exe", EXE_MERCE = "RE3_MERCE.exe";

    private HudPresentation hud;
    private Tracker tracker;
    private android.view.View miniMap;
    private TouchPad touch;
    private final Handler ui = new Handler(Looper.getMainLooper());
    private final Runnable holdLeave = this::askLeave;
    private final Runnable drawCheck = this::checkDrawn;
    private final Window.OnFrameMetricsAvailableListener frames = (w, metrics, dropped) -> ui.post(this::firstFrame);
    private boolean selectDown, startDown, leaveArmed, drewFrame, started;

    /** Watches for Select + Start held together (the game still gets every key), and Back. */
    @Override
    public boolean dispatchKeyEvent(KeyEvent e) {
        if (touch != null && fromController(e.getSource())) touch.controllerUsed();
        int k = e.getKeyCode();
        // Back (the device's key or gesture, never the controller's B): ask whether to leave.
        // Taken when it is let go, so the panel doesn't see the same press.
        if (k == KeyEvent.KEYCODE_BACK) {
            if (e.getAction() == KeyEvent.ACTION_UP && !e.isCanceled()) askLeave();
            return true;
        }
        if (k == KeyEvent.KEYCODE_BUTTON_SELECT || k == KeyEvent.KEYCODE_BUTTON_START) {
            boolean down = e.getAction() == KeyEvent.ACTION_DOWN;
            if (k == KeyEvent.KEYCODE_BUTTON_SELECT) selectDown = down; else startDown = down;
            if (selectDown && startDown) {
                if (!leaveArmed) { leaveArmed = true; ui.postDelayed(holdLeave, LEAVE_HOLD_MS); }
            } else if (leaveArmed) {
                leaveArmed = false;
                ui.removeCallbacks(holdLeave);
            }
        }
        return super.dispatchKeyEvent(e);
    }

    @Override
    public boolean dispatchGenericMotionEvent(android.view.MotionEvent e) {
        if (touch != null && fromController(e.getSource())) touch.controllerUsed();
        return super.dispatchGenericMotionEvent(e);
    }

    private static boolean fromController(int source) {
        return (source & android.view.InputDevice.SOURCE_GAMEPAD) == android.view.InputDevice.SOURCE_GAMEPAD
                || (source & android.view.InputDevice.SOURCE_JOYSTICK) == android.view.InputDevice.SOURCE_JOYSTICK;
    }

    /**
     * The touch controls, laid out for RE3's buttons (re3_pad.c): A action and fire, X cancel
     * and run, Start aim, B the status screen, Back the map (it also skips a movie). AIM FIRE aims, then fires while
     * held.
     */
    private static TouchPad.Control[] touchControls() {
        int aim = TouchPad.bit(TouchPad.START), fire = TouchPad.bit(TouchPad.A);
        return new TouchPad.Control[] {
            TouchPad.Control.stick(0.13f, 0.66f, 0.38f),
            TouchPad.Control.button("action", "ACTION", fire, 0.90f, 0.70f, 0.19f),
            TouchPad.Control.button("run", "RUN", TouchPad.bit(TouchPad.X), 0.77f, 0.84f, 0.17f),
            TouchPad.Control.button("aim", "AIM", aim, 0.78f, 0.55f, 0.17f),
            TouchPad.Control.combo("aimfire", "AIM\nFIRE", aim, fire, 0.90f, 0.44f, 0.17f),
            TouchPad.Control.button("items", "ITEMS", TouchPad.bit(TouchPad.B), 0.94f, 0.10f, 0.12f),
            TouchPad.Control.button("map", "MAP", TouchPad.bit(TouchPad.BACK), 0.82f, 0.10f, 0.12f),
        };
    }


    private void restart(int tries) {
        closeHud();
        startActivity(new Intent(this, RestartActivity.class)
                .putExtra(RestartActivity.EXTRA_PID, Process.myPid())
                .putExtra(EXTRA_TRIES, tries)
                .putExtra(EXTRA_EXE, exe())
                .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));
        Process.killProcess(Process.myPid());
    }

    private LeaveDialog leaveDialog;

    /** The leave panel: Back, or Select + Start held. The panel takes the keys from here on, so
     *  the held pair is forgotten (their releases still reach the game, through the panel). */
    private void askLeave() {
        leaveArmed = selectDown = startDown = false;
        if (!drewFrame || (leaveDialog != null && leaveDialog.isShowing())) return;
        leaveDialog = new LeaveDialog(this, this::leave);
        leaveDialog.show();
    }

    /** Back to the app's menu (the start screen, or the Collection's): the game's process ends,
     *  and RestartActivity opens the menu once it is gone. */
    private void leave() {
        Log.i("re3", "back to the menu");
        closeHud();
        startActivity(new Intent(this, RestartActivity.class)
                .putExtra(RestartActivity.EXTRA_PID, Process.myPid())
                .putExtra(RestartActivity.EXTRA_MENU, true)
                .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));
        Process.killProcess(Process.myPid());
    }

    /**
     * Now and then the window's first frame fails to draw (the graphics driver can't map its
     * buffer); Android then keeps the game's picture hidden for as long as the app runs: a black
     * top screen with the game going on behind it. Nothing brings that window back, so the app
     * starts again: at this point the game is still at its opening.
     */
    private void checkDrawn() {
        if (drewFrame) return;
        if (!hasWindowFocus()) { ui.postDelayed(drawCheck, FIRST_FRAME_MS); return; }
        int tries = getIntent().getIntExtra(EXTRA_TRIES, 0);
        if (tries >= FIRST_FRAME_TRIES) {
            Log.w("re3", "the window has not drawn; giving up restarting");
            showHud();
            return;
        }
        Log.w("re3", "the window has not drawn: restarting");
        restart(tries + 1);
    }

    private void firstFrame() {
        if (drewFrame) return;
        drewFrame = true;
        ui.removeCallbacks(drawCheck);
        getWindow().removeOnFrameMetricsAvailableListener(frames);
        if (started) showHud();
    }

    private String exe() {
        String e = getIntent().getStringExtra(EXTRA_EXE);
        return EXE_MERCE.equals(e) ? EXE_MERCE : EXE_RE3;
    }

    /** libmain.so is Resident Evil 3, libmerce.so The Mercenaries: each its own lifted exe. */
    public static String library(String exe) { return EXE_MERCE.equals(exe) ? "merce" : "main"; }

    @Override
    protected String[] getLibraries() {
        return new String[] { "SDL2", library(exe()) };
    }

    /** The exe the host runs (re3_main.c). */
    @Override
    protected String[] getArguments() {
        return new String[] { exe() };
    }

    /** The public APK (ON_DEVICE) runs the library the setup screen made on this device. */
    private String builtGame() { return getFilesDir() + "/game/lib" + library(exe()) + ".so"; }

    @Override
    public void loadLibraries() {
        if (!BuildConfig.ON_DEVICE) { super.loadLibraries(); return; }
        org.libsdl.app.SDL.loadLibrary("SDL2", this);
        System.load(builtGame());
    }

    @Override
    protected String getMainSharedObject() {
        return BuildConfig.ON_DEVICE ? builtGame() : super.getMainSharedObject();
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        // The game's folder, for the native side: set before SDL starts the game's thread.
        try {
            android.system.Os.setenv(GameFiles.ENV_DIR, String.valueOf(GameFiles.dir(this)), true);
            android.system.Os.setenv("RE3_CONTROLS", modernControls(this) ? "modern" : "classic", true);
            android.system.Os.setenv("RE3_ASPECT", aspect(this), true);
            android.system.Os.setenv("RE3_SCALE", String.valueOf(scale(this)), true);
        } catch (android.system.ErrnoException e) {
            Log.w("game", "cannot set " + GameFiles.ENV_DIR, e);
        }
        super.onCreate(savedInstanceState);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        // Only frames the window really drew are reported.
        getWindow().addOnFrameMetricsAvailableListener(frames, ui);
        hideBars();
        if (!TouchPad.MODE_OFF.equals(TouchPad.mode(this))) {
            touch = new TouchPad(this, touchControls());
            addContentView(touch, new android.view.ViewGroup.LayoutParams(
                    android.view.ViewGroup.LayoutParams.MATCH_PARENT, android.view.ViewGroup.LayoutParams.MATCH_PARENT));
        }
        if (perfShown(this))
            addContentView(new PerfOverlay(this), new android.widget.FrameLayout.LayoutParams(
                    android.view.ViewGroup.LayoutParams.WRAP_CONTENT, android.view.ViewGroup.LayoutParams.WRAP_CONTENT,
                    android.view.Gravity.TOP | android.view.Gravity.END));
    }

    @Override
    protected void onStart() {
        super.onStart();
        started = true;
        // The tracker opens once the game's window has drawn, so the two don't start together.
        if (drewFrame) showHud();
    }

    @Override
    protected void onResume() {
        super.onResume();
        if (!drewFrame) { ui.removeCallbacks(drawCheck); ui.postDelayed(drawCheck, FIRST_FRAME_MS); }
    }

    @Override
    protected void onPause() {
        ui.removeCallbacks(drawCheck);
        super.onPause();
    }

    @Override
    protected void onStop() {
        started = false;
        closeHud();
        super.onStop();
    }

    /** The tracker's windows closed and what it recorded stored. */
    private void closeHud() {
        if (hud != null) hud.dismiss();
        hud = null;
        if (miniMap != null) {
            MiniMap.release(tracker, miniMap);
            ((android.view.ViewGroup) miniMap.getParent()).removeView(miniMap);
            miniMap = null;
        }
        if (tracker != null) tracker.stop();
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus) hideBars();
    }

    /** The tracker: on the bottom screen when there is one, and as the mini-map over the game
     *  when MINI MAP asks for it (AUTO: when there is no bottom screen). */
    private void showHud() {
        if (hud != null || miniMap != null) return;
        Display bottom = HudPresentation.findDisplay(this, getDisplay());
        String mm = miniMapMode(this);
        boolean mini = MINIMAP_ON.equals(mm) || (MINIMAP_AUTO.equals(mm) && bottom == null);
        if (bottom == null && !mini) { Log.i("re3", "no second screen and no mini-map: no tracker"); return; }
        if (tracker == null) tracker = new Tracker(this, GameFiles.dir(this));
        tracker.start();
        if (bottom != null) {
            try {
                hud = new HudPresentation(this, bottom, tracker, trackerStatus(this));
                hud.setOnDismissListener(d -> { if (hud == d) hud = null; });
                hud.show();
                if (!trackerShown(this)) hide(hud);
            } catch (WindowManager.InvalidDisplayException e) {
                Log.w("re3", "tracker could not open on display " + bottom.getDisplayId(), e);
                hud = null;
            }
        }
        if (mini) {
            miniMap = MiniMap.create(this, tracker);
            android.view.ViewGroup content = findViewById(android.R.id.content);
            // over the touch controls (clear of them): a tap on the panel is the map's, the rest goes through
            content.addView(miniMap, new android.view.ViewGroup.LayoutParams(
                    android.view.ViewGroup.LayoutParams.MATCH_PARENT, android.view.ViewGroup.LayoutParams.MATCH_PARENT));
        }
    }

    /** The start screen's settings (SharedPreferences "start", GameFiles.prefs) and its TRACKER
     *  setting: off leaves the bottom screen black. */
    public static final String PREFS = "start", PREF_TRACKER = "tracker";
    /** TRACKER STATUS: the bottom screen opens on the status page instead of the map. */
    public static final String PREF_TRACKER_STATUS = "tracker_status";

    static boolean trackerStatus(android.content.Context c) {
        return c.getSharedPreferences(GameFiles.prefs(PREFS), MODE_PRIVATE).getBoolean(PREF_TRACKER_STATUS, false);
    }
    /** MINI MAP: the tracker's map over the game, in its top-left corner. AUTO when there is no
     *  bottom screen, ON always, OFF never. */
    public static final String PREF_MINIMAP = "minimap", MINIMAP_AUTO = "auto", MINIMAP_ON = "on", MINIMAP_OFF = "off";
    public static final String[] MINIMAPS = { MINIMAP_AUTO, MINIMAP_ON, MINIMAP_OFF };

    /** SCREEN: how the game's 4:3 picture fills the screen (RE3_ASPECT, re3_main.c): stretched
     *  over all of it (the default), 4:3 with bars at the sides, or zoomed to fill it at 4:3. */
    public static final String PREF_ASPECT = "aspect";
    public static final String[] ASPECTS = { "stretch", "4:3", "zoom" };

    public static String aspect(android.content.Context c) {
        String a = c.getSharedPreferences(GameFiles.prefs(PREFS), MODE_PRIVATE).getString(PREF_ASPECT, ASPECTS[0]);
        for (String s : ASPECTS) if (s.equals(a)) return s;
        return ASPECTS[0];
    }

    /** CONTROLS: CLASSIC (tank) or MODERN, the left stick moving the character the way it
     *  points on screen (re3_pad.c, RE3_CONTROLS). Classic by default. */
    public static final String PREF_MODERN = "controls_modern";

    public static boolean modernControls(android.content.Context c) {
        return c.getSharedPreferences(GameFiles.prefs(PREFS), MODE_PRIVATE).getBoolean(PREF_MODERN, false);
    }

    /** RESOLUTION: the 3D drawn 1, 2 or 3 times the picture's size on the GPU (RE3_SCALE,
     *  re3_gles.c; pcrecomp patch 0010). 1, the game's own, by default. */
    public static final String PREF_SCALE = "scale";
    public static final int SCALE_MAX = 3;

    public static int scale(android.content.Context c) {
        int s = c.getSharedPreferences(GameFiles.prefs(PREFS), MODE_PRIVATE).getInt(PREF_SCALE, 1);
        return s < 1 ? 1 : Math.min(s, SCALE_MAX);
    }

    /** PERFORMANCE: the frame rate over the game (PerfOverlay). Off by default. */
    public static final String PREF_PERF = "perf";

    public static boolean perfShown(android.content.Context c) {
        return c.getSharedPreferences(GameFiles.prefs(PREFS), MODE_PRIVATE).getBoolean(PREF_PERF, false);
    }

    public static boolean trackerShown(android.content.Context c) {
        return c.getSharedPreferences(GameFiles.prefs(PREFS), MODE_PRIVATE).getBoolean(PREF_TRACKER, true);
    }

    public static String miniMapMode(android.content.Context c) {
        String m = c.getSharedPreferences(GameFiles.prefs(PREFS), MODE_PRIVATE).getString(PREF_MINIMAP, MINIMAP_AUTO);
        for (String s : MINIMAPS) if (s.equals(m)) return s;
        return MINIMAP_AUTO;
    }

    /** The tracker unseen: a black screen. It still follows the game, so what it keeps (the rooms
     *  explored) stays up to date for when it is shown again. */
    private static void hide(android.app.Presentation p) {
        p.getWindow().setBackgroundDrawable(new android.graphics.drawable.ColorDrawable(android.graphics.Color.BLACK));
        android.view.ViewGroup content = p.findViewById(android.R.id.content);
        if (content != null) for (int i = 0; i < content.getChildCount(); i++)
            content.getChildAt(i).setVisibility(android.view.View.INVISIBLE);
    }

    /** Full screen: the status and navigation bars away, back for a swipe from the edge. */
    private void hideBars() {
        getWindow().setDecorFitsSystemWindows(false);
        WindowInsetsController c = getWindow().getInsetsController();
        if (c == null) return;
        c.hide(WindowInsets.Type.systemBars());
        c.setSystemBarsBehavior(WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
    }
}
