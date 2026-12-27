package org.libsdl.app;

import android.app.Activity;
import android.app.AlertDialog;
import android.app.Dialog;
import android.app.UiModeManager;
import android.content.ClipboardManager;
import android.content.BroadcastReceiver;
import android.content.ClipData;
import android.content.Context;
import android.content.DialogInterface;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.pm.ActivityInfo;
import android.content.pm.ApplicationInfo;
import android.content.pm.PackageManager;
import android.content.res.Configuration;
import android.graphics.Bitmap;
import android.graphics.Color;
import android.graphics.PorterDuff;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.GradientDrawable;
import android.hardware.Sensor;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.Message;
import android.text.Editable;
import android.text.InputType;
import android.text.Selection;
import android.util.DisplayMetrics;
import android.util.Log;
import android.util.SparseArray;
import android.view.Display;
import android.view.Gravity;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.PointerIcon;
import android.view.Surface;
import android.view.View;
import android.view.ViewGroup;
import android.view.Window;
import android.view.WindowManager;
import android.view.inputmethod.BaseInputConnection;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.InputConnection;
import android.view.inputmethod.InputMethodManager;
import android.util.TypedValue;
import android.widget.Button;
import android.widget.EditText;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.PopupWindow;
import android.widget.RelativeLayout;
import android.widget.TextView;
import android.widget.Toast;

import com.google.android.material.bottomsheet.BottomSheetDialog;

import java.util.Hashtable;
import java.util.Locale;

import su.viende.ikuradroid.R;
import su.viende.ikuradroid.SaveLoadDialog;


/**
    SDL Activity
*/
public class SDLActivity extends Activity implements View.OnSystemUiVisibilityChangeListener {
    private static final String TAG = "SDL";
    private static final int SDL_MAJOR_VERSION = 2;
    private static final int SDL_MINOR_VERSION = 30;
    private static final int SDL_MICRO_VERSION = 12;

    // ------------------------------------------------------------------
    // IkuraDroid customization.
    //
    // The library screen passes the game folder and the savegame root
    // as intent extras. The folder becomes the process working directory
    // (nativeInit -> chdir, see jni/sdl_main/sdl_main.c), so the engine
    // keeps opening its archives with plain relative paths; the save
    // root travels to SDL_main as the "--save" argument (getArguments).
    public static String gCurrentDirectoryPath;
    public static String gCurrentSavePath;

    // The launcher's scaling filter rides along as the "--upscale"
    // argument (see getArguments; parsed in jni/vile/vile.cpp).
    public static String gUpscale;

    // Auto-skip toggle: the engine holds CTRL while the user reads the
    // in-game menu's skip entry; any touch releases it (SDLSurface).
    public static boolean skip;

    // The in-game menu lives in exactly one dialog instance; the
    // full-screen swipe gesture tracking state (see dispatchTouchEvent).
    private BottomSheetDialog mGameMenuSheet;
    // The settings stub floats a timed notice over the menu; the
    // popup and its hide callback are tracked so a repeat tap
    // restarts the 5 second window instead of stacking notices.
    private PopupWindow mSettingsNotice;
    private Runnable mSettingsNoticeHide;
    private final Handler mUiHandler = new Handler(Looper.getMainLooper());
    private boolean mSwipeTracking, mSwipeConsumed, mSwipeAborted, mSwipePassed;
    private float mSwipeStartX, mSwipeStartY;
    // True while a captured gesture has already handed its ACTION_DOWN
    // to the engine live and no UP/cancel has been sent yet (see
    // dispatchTouchEvent and sendLiveTouch/cancelEngineTouch).
    private boolean mEngineDownLive;
    // The vertical gestures may start anywhere on the screen, edges
    // included. The system keeps its own narrow bands - the gesture-nav
    // pill at the bottom edge and the notification shade behind the top
    // one - and simply never delivers touches that start there; if the
    // system claims a pull midway, the stream ends in ACTION_CANCEL and
    // the tracker drops it without any action. The touch is captured at
    // ACTION_DOWN (the engine must not see it: a background down
    // advances the text, so a leaked swipe start would skip a line) and
    // released as soon as the finger proves it is not a vertical
    // gesture: within MENU_SWIPE_SLOP_DP it is replayed as one clean tap
    // once the finger lifts; past the slop in a non-vertical direction
    // the stream is handed back to the surface from the current
    // position, so drag-hover keeps working. An upward run of at least
    // MENU_SWIPE_TRAVEL_DP (and predominantly vertical) opens the menu;
    // a downward run of the same length cancels like the Escape key of
    // the PC original (sendGameCancel). All in dp: sensorLandscape
    // windows are short, so a fraction of the height would be either
    // too small or unreachable.
    private static final float MENU_SWIPE_TRAVEL_DP = 96f;  // confirmed swipe distance
    private static final float MENU_SWIPE_SLOP_DP = 14f;    // tap-vs-drag decision
    // ------------------------------------------------------------------
/*
    // Display InputType.SOURCE/CLASS of events and devices
    //
    // SDLActivity.debugSource(device.getSources(), "device[" + device.getName() + "]");
    // SDLActivity.debugSource(event.getSource(), "event");
    public static void debugSource(int sources, String prefix) {
        int s = sources;
        int s_copy = sources;
        String cls = "";
        String src = "";
        int tst = 0;
        int FLAG_TAINTED = 0x80000000;

        if ((s & InputDevice.SOURCE_CLASS_BUTTON) != 0)     cls += " BUTTON";
        if ((s & InputDevice.SOURCE_CLASS_JOYSTICK) != 0)   cls += " JOYSTICK";
        if ((s & InputDevice.SOURCE_CLASS_POINTER) != 0)    cls += " POINTER";
        if ((s & InputDevice.SOURCE_CLASS_POSITION) != 0)   cls += " POSITION";
        if ((s & InputDevice.SOURCE_CLASS_TRACKBALL) != 0)  cls += " TRACKBALL";


        int s2 = s_copy & ~InputDevice.SOURCE_ANY; // keep class bits
        s2 &= ~(  InputDevice.SOURCE_CLASS_BUTTON
                | InputDevice.SOURCE_CLASS_JOYSTICK
                | InputDevice.SOURCE_CLASS_POINTER
                | InputDevice.SOURCE_CLASS_POSITION
                | InputDevice.SOURCE_CLASS_TRACKBALL);

        if (s2 != 0) cls += "Some_Unknown";

        s2 = s_copy & InputDevice.SOURCE_ANY; // keep source only, no class;

        if (Build.VERSION.SDK_INT >= 23) {
            tst = InputDevice.SOURCE_BLUETOOTH_STYLUS;
            if ((s & tst) == tst) src += " BLUETOOTH_STYLUS";
            s2 &= ~tst;
        }

        tst = InputDevice.SOURCE_DPAD;
        if ((s & tst) == tst) src += " DPAD";
        s2 &= ~tst;

        tst = InputDevice.SOURCE_GAMEPAD;
        if ((s & tst) == tst) src += " GAMEPAD";
        s2 &= ~tst;

        if (Build.VERSION.SDK_INT >= 21) {
            tst = InputDevice.SOURCE_HDMI;
            if ((s & tst) == tst) src += " HDMI";
            s2 &= ~tst;
        }

        tst = InputDevice.SOURCE_JOYSTICK;
        if ((s & tst) == tst) src += " JOYSTICK";
        s2 &= ~tst;

        tst = InputDevice.SOURCE_KEYBOARD;
        if ((s & tst) == tst) src += " KEYBOARD";
        s2 &= ~tst;

        tst = InputDevice.SOURCE_MOUSE;
        if ((s & tst) == tst) src += " MOUSE";
        s2 &= ~tst;

        if (Build.VERSION.SDK_INT >= 26) {
            tst = InputDevice.SOURCE_MOUSE_RELATIVE;
            if ((s & tst) == tst) src += " MOUSE_RELATIVE";
            s2 &= ~tst;

            tst = InputDevice.SOURCE_ROTARY_ENCODER;
            if ((s & tst) == tst) src += " ROTARY_ENCODER";
            s2 &= ~tst;
        }
        tst = InputDevice.SOURCE_STYLUS;
        if ((s & tst) == tst) src += " STYLUS";
        s2 &= ~tst;

        tst = InputDevice.SOURCE_TOUCHPAD;
        if ((s & tst) == tst) src += " TOUCHPAD";
        s2 &= ~tst;

        tst = InputDevice.SOURCE_TOUCHSCREEN;
        if ((s & tst) == tst) src += " TOUCHSCREEN";
        s2 &= ~tst;

        if (Build.VERSION.SDK_INT >= 18) {
            tst = InputDevice.SOURCE_TOUCH_NAVIGATION;
            if ((s & tst) == tst) src += " TOUCH_NAVIGATION";
            s2 &= ~tst;
        }

        tst = InputDevice.SOURCE_TRACKBALL;
        if ((s & tst) == tst) src += " TRACKBALL";
        s2 &= ~tst;

        tst = InputDevice.SOURCE_ANY;
        if ((s & tst) == tst) src += " ANY";
        s2 &= ~tst;

        if (s == FLAG_TAINTED) src += " FLAG_TAINTED";
        s2 &= ~FLAG_TAINTED;

        if (s2 != 0) src += " Some_Unknown";

        Log.v(TAG, prefix + "int=" + s_copy + " CLASS={" + cls + " } source(s):" + src);
    }
*/

    public static boolean mIsResumedCalled, mHasFocus;
    public static final boolean mHasMultiWindow = (Build.VERSION.SDK_INT >= 24  /* Android 7.0 (N) */);

    // Cursor types
    // private static final int SDL_SYSTEM_CURSOR_NONE = -1;
    private static final int SDL_SYSTEM_CURSOR_ARROW = 0;
    private static final int SDL_SYSTEM_CURSOR_IBEAM = 1;
    private static final int SDL_SYSTEM_CURSOR_WAIT = 2;
    private static final int SDL_SYSTEM_CURSOR_CROSSHAIR = 3;
    private static final int SDL_SYSTEM_CURSOR_WAITARROW = 4;
    private static final int SDL_SYSTEM_CURSOR_SIZENWSE = 5;
    private static final int SDL_SYSTEM_CURSOR_SIZENESW = 6;
    private static final int SDL_SYSTEM_CURSOR_SIZEWE = 7;
    private static final int SDL_SYSTEM_CURSOR_SIZENS = 8;
    private static final int SDL_SYSTEM_CURSOR_SIZEALL = 9;
    private static final int SDL_SYSTEM_CURSOR_NO = 10;
    private static final int SDL_SYSTEM_CURSOR_HAND = 11;

    protected static final int SDL_ORIENTATION_UNKNOWN = 0;
    protected static final int SDL_ORIENTATION_LANDSCAPE = 1;
    protected static final int SDL_ORIENTATION_LANDSCAPE_FLIPPED = 2;
    protected static final int SDL_ORIENTATION_PORTRAIT = 3;
    protected static final int SDL_ORIENTATION_PORTRAIT_FLIPPED = 4;

    protected static int mCurrentOrientation;
    protected static Locale mCurrentLocale;

    // Handle the state of the native layer
    public enum NativeState {
           INIT, RESUMED, PAUSED
    }

    public static NativeState mNextNativeState;
    public static NativeState mCurrentNativeState;

    /** If shared libraries (e.g. SDL or the native application) could not be loaded. */
    public static boolean mBrokenLibraries = true;

    // Main components
    protected static SDLActivity mSingleton;
    protected static SDLSurface mSurface;
    protected static DummyEdit mTextEdit;
    protected static boolean mScreenKeyboardShown;
    protected static ViewGroup mLayout;
    protected static SDLClipboardHandler mClipboardHandler;
    protected static Hashtable<Integer, PointerIcon> mCursors;
    protected static int mLastCursorID;
    protected static SDLGenericMotionListener_API12 mMotionListener;
    protected static HIDDeviceManager mHIDDeviceManager;

    // This is what SDL runs in. It invokes SDL_main(), eventually
    protected static Thread mSDLThread;

    protected static SDLGenericMotionListener_API12 getMotionListener() {
        if (mMotionListener == null) {
            if (Build.VERSION.SDK_INT >= 26 /* Android 8.0 (O) */) {
                mMotionListener = new SDLGenericMotionListener_API26();
            } else if (Build.VERSION.SDK_INT >= 24 /* Android 7.0 (N) */) {
                mMotionListener = new SDLGenericMotionListener_API24();
            } else {
                mMotionListener = new SDLGenericMotionListener_API12();
            }
        }

        return mMotionListener;
    }

    /**
     * This method returns the name of the shared object with the application entry point
     * It can be overridden by derived classes.
     */
    protected String getMainSharedObject() {
        // SDL_main (the ViLE engine entry point) lives in libikuradroid.so;
        // see jni/vile/vile.cpp (main is renamed by SDL_main.h).
        return getContext().getApplicationInfo().nativeLibraryDir + "/libikuradroid.so";
    }

    /**
     * This method returns the name of the application entry point
     * It can be overridden by derived classes.
     */
    protected String getMainFunction() {
        return "SDL_main";
    }

    /**
     * This method is called by SDL before loading the native shared libraries.
     * It can be overridden to provide names of shared libraries to be loaded.
     * The default implementation returns the defaults. It never returns null.
     * An array returned by a new implementation must at least contain "SDL2".
     * Also keep in mind that the order the libraries are loaded may matter.
     * @return names of shared libraries to be loaded (e.g. "SDL2", "main").
     */
    protected String[] getLibraries() {
        // Same set and order the 1.x build used in its static
        // initializer: dependencies before their consumers, the launch
        // glue (sdl_main) last.
        return new String[] {
            "SDL2",
            "SDL2_image",
            "SDL2_ttf",
            "SDL2_gfx",
            "mikmod",
            "smpeg2",
            "SDL2_mixer",
            "ikuradroid",
            "sdl_main"
        };
    }

    // Load the .so
    public void loadLibraries() {
       for (String lib : getLibraries()) {
          SDL.loadLibrary(lib, this);
       }
    }

    /**
     * This method is called by SDL before starting the native application thread.
     * It can be overridden to provide the arguments after the application name.
     * The default implementation returns an empty array. It never returns null.
     * @return arguments for the native application.
     */
    protected String[] getArguments() {
        // The engine parses "--save FOLDER" (vile.cpp); the working
        // directory needs no argument - nativeInit chdir'ed already.
        // Optional render settings from the launcher's settings screen
        // ride along when set; unset stays the engine default (off).
        java.util.ArrayList<String> args = new java.util.ArrayList<String>();
        args.add("--save");
        args.add(gCurrentSavePath);
        if (gUpscale != null) {
            args.add("--upscale");
            args.add(gUpscale);
        }
        // The engine log goes to a fixed path so the settings screen can
        // share exactly the last run (vile.cpp deletes a stale log itself
        // at startup, so the file always holds one run only).
        java.io.File filesDir = getExternalFilesDir(null);
        if (filesDir != null) {
            args.add("--logfile");
            args.add(new java.io.File(filesDir, "last-run.log")
                    .getAbsolutePath());
        }
        return args.toArray(new String[args.size()]);
    }

    public static void initialize() {
        // The static nature of the singleton and Android quirkyness force us to initialize everything here
        // Otherwise, when exiting the app and returning to it, these variables *keep* their pre exit values
        mSingleton = null;
        mSurface = null;
        mTextEdit = null;
        mLayout = null;
        mClipboardHandler = null;
        mCursors = new Hashtable<Integer, PointerIcon>();
        mLastCursorID = 0;
        mSDLThread = null;
        mIsResumedCalled = false;
        mHasFocus = true;
        mNextNativeState = NativeState.INIT;
        mCurrentNativeState = NativeState.INIT;
        // IkuraDroid: the skip toggle and the scaling filter must
        // not leak into the next Activity session.
        skip = false;
        gUpscale = null;
    }
    
    protected SDLSurface createSDLSurface(Context context) {
        return new SDLSurface(context);
    }

    // Setup
    @Override
    protected void onCreate(Bundle savedInstanceState) {
        Log.v(TAG, "Device: " + Build.DEVICE);
        Log.v(TAG, "Model: " + Build.MODEL);
        Log.v(TAG, "onCreate()");
        super.onCreate(savedInstanceState);

        try {
            Thread.currentThread().setName("SDLActivity");
        } catch (Exception e) {
            Log.v(TAG, "modify thread properties failed " + e.toString());
        }

        // The recents-swipe shutdown listener: EngineShutdownService's
        // onTaskRemoved (the default process) sends ACTION_QUIT_ENGINE
        // when the user closes the app from the recents list - some OEM
        // builds skip the activity's onDestroy then, and the ":game"
        // process would keep playing its music with the game still
        // running underneath. It stays registered for the activity's
        // whole lifetime (a stopped activity must still hear it: the
        // recents swipe arrives *after* onStop, exactly the moment it
        // is needed); onDestroy takes it down.
        registerRecentsShutdownReceiver();

        // Load shared libraries
        String errorMsgBrokenLib = "";
        try {
            loadLibraries();
            mBrokenLibraries = false; /* success */
        } catch(UnsatisfiedLinkError e) {
            System.err.println(e.getMessage());
            mBrokenLibraries = true;
            errorMsgBrokenLib = e.getMessage();
        } catch(Exception e) {
            System.err.println(e.getMessage());
            mBrokenLibraries = true;
            errorMsgBrokenLib = e.getMessage();
        }

        if (!mBrokenLibraries) {
            String expected_version = String.valueOf(SDL_MAJOR_VERSION) + "." +
                                      String.valueOf(SDL_MINOR_VERSION) + "." +
                                      String.valueOf(SDL_MICRO_VERSION);
            String version = nativeGetVersion();
            if (!version.equals(expected_version)) {
                mBrokenLibraries = true;
                errorMsgBrokenLib = "SDL C/Java version mismatch (expected " + expected_version + ", got " + version + ")";
            }
        }

        if (mBrokenLibraries) {
            mSingleton = this;
            AlertDialog.Builder dlgAlert  = new AlertDialog.Builder(this);
            dlgAlert.setMessage("An error occurred while trying to start the application. Please try again and/or reinstall."
                  + System.getProperty("line.separator")
                  + System.getProperty("line.separator")
                  + "Error: " + errorMsgBrokenLib);
            dlgAlert.setTitle("SDL Error");
            dlgAlert.setPositiveButton("Exit",
                new DialogInterface.OnClickListener() {
                    @Override
                    public void onClick(DialogInterface dialog,int id) {
                        // if this button is clicked, close current activity
                        SDLActivity.mSingleton.finish();
                    }
                });
           dlgAlert.setCancelable(false);
           dlgAlert.create().show();

           return;
        }

        // IkuraDroid: resolve the game folder and the savegame root from
        // the launch intent (see MainActivity.launchGame), chdir into the
        // folder natively. Must run before the SDL thread starts.
        Intent launchIntent = getIntent();
        String fName = launchIntent.getStringExtra("fname");
        String fPath = launchIntent.getStringExtra("fpath");
        gCurrentDirectoryPath = fPath + "/" + fName;

        // Savegames live IN THE GAME FOLDER (like the PC engine does it):
        // the app-private getExternalFilesDir(null) (Android/data/...)
        // is wiped by the system on uninstall, which destroyed every
        // save on reinstall. The game folders sit on real external
        // storage that survives an uninstall (the app holds
        // MANAGE_EXTERNAL_STORAGE / All-files access). If the folder
        // turns out non-writable (a read-only share, SAF-only access),
        // fall back to the old private dir: a save that cannot be
        // written at all is worse than one lost on reinstall.
        gCurrentSavePath = gCurrentDirectoryPath;
        if (!new java.io.File(gCurrentSavePath).canWrite()) {
            gCurrentSavePath = getExternalFilesDir(null).getAbsolutePath();
        }

        // One-time migration: move any saves written by older builds
        // into the private Android/data dir over to the game folder, so
        // they are visible (and survive) under the new scheme.
        java.io.File legacyDir = getExternalFilesDir(null);
        if (legacyDir != null && gCurrentSavePath.equals(gCurrentDirectoryPath)) {
            java.io.File gameDirFile = new java.io.File(gCurrentDirectoryPath);
            java.io.File[] legacyFiles = legacyDir.listFiles();
            if (legacyFiles != null) {
                for (java.io.File legacy : legacyFiles) {
                    // Savegame files carry no extension: <NativeID><index>.
                    String ln = legacy.getName();
                    if (legacy.isFile() && ln.indexOf('.') < 0
                            && ln.matches(".+\\d{3}")) {
                        java.io.File moved = new java.io.File(gameDirFile, ln);
                        if (!moved.exists()
                                && moveFileAcrossFilesystems(legacy, moved)) {
                            //noinspection ResultOfMethodCallIgnored
                            legacy.delete();
                        }
                    }
                }
            }
        }

        nativeInit(gCurrentDirectoryPath, gCurrentSavePath);

        // Set up JNI
        SDL.setupJNI();

        // Initialize SDL's static state first: initialize() deliberately
        // clears values from a previous Activity instance.
        SDL.initialize();

        // Read the new launch's render option only after that reset,
        // before SDLMain asks getArguments() for the native command line.
        gUpscale = launchIntent.getStringExtra("upscale");

        // So we can call stuff from static callbacks
        mSingleton = this;
        SDL.setContext(this);

        mClipboardHandler = new SDLClipboardHandler();

        mHIDDeviceManager = HIDDeviceManager.acquire(this);

        // Set up the surface
        mSurface = createSDLSurface(this);

        mLayout = new RelativeLayout(this);
        mLayout.addView(mSurface);

        // Get our current screen orientation and pass it down.
        mCurrentOrientation = SDLActivity.getCurrentOrientation();
        // Only record current orientation
        SDLActivity.onNativeOrientationChanged(mCurrentOrientation);

        try {
            if (Build.VERSION.SDK_INT < 24 /* Android 7.0 (N) */) {
                mCurrentLocale = getContext().getResources().getConfiguration().locale;
            } else {
                mCurrentLocale = getContext().getResources().getConfiguration().getLocales().get(0);
            }
        } catch(Exception ignored) {
        }

        setContentView(mLayout);

        // IkuraDroid: the game runs immersive - hide the status
        // and navigation bars. The old 2.0.3 glue got this for
        // free from the theme's windowFullscreen; the stock glue
        // explicitly requests a visible system UI here, which
        // overrides the theme.
        setWindowStyle(true);

        getWindow().getDecorView().setOnSystemUiVisibilityChangeListener(this);

        // Get filename from "Open with" of another application
        Intent intent = getIntent();
        if (intent != null && intent.getData() != null) {
            String filename = intent.getData().getPath();
            if (filename != null) {
                Log.v(TAG, "Got filename: " + filename);
                SDLActivity.onNativeDropFile(filename);
            }
        }
    }

    protected void pauseNativeThread() {
        mNextNativeState = NativeState.PAUSED;
        mIsResumedCalled = false;

        if (SDLActivity.mBrokenLibraries) {
            return;
        }

        SDLActivity.handleNativeState();
    }

    protected void resumeNativeThread() {
        mNextNativeState = NativeState.RESUMED;
        mIsResumedCalled = true;

        if (SDLActivity.mBrokenLibraries) {
           return;
        }

        SDLActivity.handleNativeState();
    }

    // ------------------------------------------------------------------
    // The in-game menu. BACK, MENU or the bottom-up swipe opens a
    // Material 3 bottom sheet; every engine item maps to the virtual key
    // the engine listens for (the F5/F6/F8 + CTRL mapping of the
    // original build is kept as is) - except Quit, which tears the game
    // down from the app side and never shows the engine's own
    // "Exit game?" dialog. ONScripter titles get a shaped sheet: the
    // Save/Load rows jump straight into the engine's built-in screens
    // (synthetic F6/F5), a History row sends the wheel-up protocol key
    // that opens the in-game journal, and the dead Settings stub is
    // hidden - it stays for the ViLE engines.
    // ------------------------------------------------------------------

    /** True while an ONScripter title owns the engine thread. Shapes the
     *  M3 sheet for nscr (History row, no Settings stub). Old .so builds
     *  without the hook keep the ViLE layout. */
    private boolean isOnscripterActive() {
        try {
            return nativeIsOnscripterActive();
        } catch (UnsatisfiedLinkError ignored) {
            return false;
        }
    }

    /** True while an OpenBGI title owns the engine thread (the embedded
     *  host of bgi/openbgi_host.c). Shapes the M3 sheet for BGI: Title
     *  goes through the host's command queue (the PC's F4 = WM_CLOSE),
     *  Save/Load/Log tap the game's own quick-menu buttons (the tap
     *  way - the Sakuranouta script binds no PC hotkey, its button row
     *  is the one input it listens to), and a Close-overlay row sends
     *  the ESC the PC's overlays answer to. Old .so builds without the
     *  hooks keep the ViLE layout. */
    private boolean isBgiActive() {
        try {
            return nativeIsBgiActive();
        } catch (UnsatisfiedLinkError ignored) {
            return false;
        }
    }

    /** One PC hotkey to the OpenBGI engine: the keydown and its release
     *  as one pair. The host's VkOf maps F4/F5/F6 (and every other key
     *  of the PC map) onto the engine's own virtual keys, so this is
     *  the fallback the rows use on an old .so without the queue. */
    private void bgiMenuKey(int keycode) {
        onNativeKeyDown(keycode);
        onNativeKeyUp(keycode);
    }

    private void showGameMenu() {
        // Never stack a second sheet over a live one: the dialog is
        // tracked as a field, so repeated triggers cannot pile up
        // identical copies.
        if (mGameMenuSheet != null && mGameMenuSheet.isShowing()) {
            return;
        }
        final BottomSheetDialog sheet = new BottomSheetDialog(this);
        LinearLayout root = (LinearLayout) getLayoutInflater()
                .inflate(R.layout.sheet_ingame, null);
        LinearLayout items = (LinearLayout) root.findViewById(R.id.ingame_items);

        final boolean nscrActive = isOnscripterActive();
        final boolean bgiActive = isBgiActive();
        // No Title row over a BGI title: the phone told how the game
        // answers it - the WM_CLOSE the script sees is a plain exit,
        // there is no in-game way back to the title screen, so the row
        // behaved as a second Quit. The Quit row below ends the run
        // already; the sheet over a BGI title starts at Save.
        if (!bgiActive) {
            addMenuRow(sheet, items, R.drawable.ic_ingame_title, R.string.menu_title, 0, true,
                    () -> {
                        // Title: F8 is StdTitle for ViLE and systemcall reset
                        // for ONScripter; both engines act on the keydown, the
                        // matching keyup is a no-op for them.
                        onNativeKeyDown(KeyEvent.KEYCODE_F8);
                        onNativeKeyUp(KeyEvent.KEYCODE_F8);
                    });
        }
        addMenuRow(sheet, items, R.drawable.ic_ingame_save, R.string.menu_save, 0, true,
                // Java slot dialog replaces the old F6 -> native StdSave
                // detour; the engine still does the actual save.
                () -> openSaveLoadDialog(true));
        addMenuRow(sheet, items, R.drawable.ic_ingame_load, R.string.menu_load, 0, true,
                () -> openSaveLoadDialog(false));
        if (nscrActive) {
            // In-game journal via the wheel-up protocol key: textgosub
            // titles (07th Expansion) open their own styled history on
            // WHEELUP (-2), classic titles fall back to the engine's
            // built-in lookback - the same thing a PC wheel-up does.
            addMenuRow(sheet, items, R.drawable.ic_ingame_history, R.string.menu_history, 0, true,
                    () -> {
                        onNativeKeyDown(KeyEvent.KEYCODE_H);
                        onNativeKeyUp(KeyEvent.KEYCODE_H);
                    });
        }
        if (bgiActive) {
            // The in-game backlog, opened the way the game's own quick
            // menu opens it: a tap on its «Лог» button (the host queues
            // the tap on the engine's thread).  The PC's wheel gesture
            // the touch screen has no match for, and the Sakuranouta
            // script reads its button row, not keys.
            addMenuRow(sheet, items, R.drawable.ic_ingame_history, R.string.menu_history, 0, true,
                    () -> {
                        if (!nativeBgiQuickMenu(0 /* LOG */)) {
                            shareLastRunLog(); // old .so: the launcher's log
                        }
                    });
            // «Закрыть»: the overlay-cancel (the PC's ESC over the game's
            // own screens - the backlog, the save menu, the boxes): the
            // swipe-right's equal for the touch screen, as a row, so a
            // menu never needs a gesture to be closed.  Over the plain
            // textbox it is a plain no-op (the script ignores the key).
            addMenuRow(sheet, items, R.drawable.ic_arrow_back, R.string.menu_close_overlay, 0, true,
                    () -> {
                        if (!nativeBgiCommand(2 /* ESCAPE */)) {
                            bgiMenuKey(KeyEvent.KEYCODE_ESCAPE);
                        }
                    });
        }
        if (!bgiActive) {
            // The BGI runtime's own log of the run, for every engine
            // alike: the launcher's last-run.log tail through the system
            // share sheet, exactly as the settings screen shares it.
            addMenuRow(sheet, items, R.drawable.ic_ingame_log, R.string.menu_log, 0, true,
                    () -> shareLastRunLog());
        }
        addMenuRow(sheet, items, R.drawable.ic_ingame_skip, R.string.menu_skip,
                skip ? R.string.skip_on : R.string.skip_off, true,
                () -> {
                    // Skip toggle: hold/release CTRL.
                    if (skip) {
                        onNativeKeyUp(KeyEvent.KEYCODE_CTRL_LEFT);
                    } else {
                        onNativeKeyDown(KeyEvent.KEYCODE_CTRL_LEFT);
                    }
                    skip = !skip;
                });
        if (!nscrActive) {
            // Settings is a stub for now: the row renders disabled and a
            // tap only floats a timed notice - no native options dialog.
            // nscr titles don't see it at all: their options live in the
            // game's own menu, and the dead stub only eats a row.
            addMenuRow(sheet, items, R.drawable.ic_ingame_settings, R.string.menu_settings, 0, false,
                    () -> showSettingsStubNotice());
        }
        addMenuRow(sheet, items, R.drawable.ic_ingame_quit, R.string.menu_quit, 0, true,
                () -> quitGame());

        sheet.setOnDismissListener(d -> {
            hideSettingsStubNotice();
            mGameMenuSheet = null;
        });
        // A scroll inside the sheet must never double as the sheet's own
        // hide-drag: the phone report - the list scrolled to its end, one
        // more swipe down (the finger not held) and the sheet dismissed
        // itself, because a hideable BottomSheetDialog treats any downward
        // swipe over it as the drag-out, wherever it starts.  The sheet
        // stops being hideable: it closes the M3 way instead - the scrim
        // tap or the BACK key - never an accidental fling at the bottom
        // of the row list.
        sheet.getBehavior().setHideable(false);
        mGameMenuSheet = sheet;
        sheet.setContentView(root);
        sheet.show();
    }

    /**
     * Quits straight from the app UI: finish() routes through onDestroy,
     * which stops the SDL thread cleanly. The engine never sees the
     * F9/VD_SHUTDOWN path, so its own "Exit game?" prompt
     * (dialogs/stdhalt.cpp) is not invoked - one dialog less, and the
     * exit now works identically for every engine, including the
     * Will-family titles whose shutdown dialog is unreliable.
     */
    private void quitGame() {
        // Ask the running engine to exit instead of finish()ing
        // from here. The SDL thread is alive while the menu
        // shows, so the QUIT lands in a running pump: the engine
        // saves and main() returns, and SDLMain then finishes the
        // activity through the normal path. finish() from here
        // would run the pause sequence first, and onDestroy would
        // then join a thread that is asleep on the resume
        // semaphore - the UI thread hangs and the library screen
        // comes up deaf to touches.
        if (isBgiActive()) {
            // OpenBGI: the host's own kill through the command queue -
            // the run ends at the next frame edge and the teardown is
            // OpenBGI_Stop's clean path (never a WM_CLOSE: the script
            // answers that with its own exit box and the engine then
            // sits in it forever, hanging onDestroy's join()). The
            // plain nativeSendQuit is the fallback for an old .so
            // without the queue (which itself is SDL_QUIT - the same
            // host kill now).
            if (nativeBgiCommand(1 /* QUIT */)) {
                return;
            }
        }
        nativeSendQuit();
    }

    /** The recents-swipe shutdown listener (EngineShutdownService's
     *  broadcast). Registered for the activity's whole lifetime: the
     *  recents swipe arrives after onStop, so a stop-scoped listener
     *  would be gone exactly when the broadcast needs it. A live game
     *  answers it with onDestroy's own wake pattern (QUIT, then the
     *  resume signal for the engines that sleep on the semaphore);
     *  onDestroy takes it down. */
    private BroadcastReceiver mRecentsShutdownReceiver;

    private void registerRecentsShutdownReceiver() {
        if (mRecentsShutdownReceiver != null) {
            return;
        }
        mRecentsShutdownReceiver = new BroadcastReceiver() {
            @Override
            public void onReceive(Context context, Intent intent) {
                if (su.viende.ikuradroid.EngineShutdownService.ACTION_QUIT_ENGINE
                                .equals(intent.getAction())) {
                    Log.v(TAG, "recents shutdown: quitting the engine");
                    // A paused pump sleeps on Android_ResumeSem and never
                    // looks at the event queue, so a QUIT alone cannot wake
                    // it (onDestroy's own wake pattern: QUIT first, then
                    // the resume signal). BGI runs a non-blocking pump, so
                    // its QUIT is picked up between two frames on its own.
                    nativeSendQuit();
                    nativeResume();
                    finish();
                }
            }
        };
        IntentFilter filter = new IntentFilter(
                        su.viende.ikuradroid.EngineShutdownService.ACTION_QUIT_ENGINE);
        if (Build.VERSION.SDK_INT >= 33 /* Android 13 (T) */) {
            registerReceiver(mRecentsShutdownReceiver, filter,
                            RECEIVER_NOT_EXPORTED);
        } else {
            registerReceiver(mRecentsShutdownReceiver, filter);
        }
    }

    private void unregisterRecentsShutdownReceiver() {
        if (mRecentsShutdownReceiver != null) {
            try {
                unregisterReceiver(mRecentsShutdownReceiver);
            } catch (IllegalArgumentException ignored) {
                // a race with the system's own unregister on destroy
            }
            mRecentsShutdownReceiver = null;
        }
    }

    /** Shares the launcher's log of the current run (the file the
     *  --logfile argument points the engines at): the same share sheet
     *  the settings screen builds, but for the run that is on screen
     *  right now.  An empty or missing log floats the same notice the
     *  settings screen shows. */
    private void shareLastRunLog() {
        java.io.File dir = getExternalFilesDir(null);
        java.io.File log = dir == null ? null
                : new java.io.File(dir, "last-run.log");
        if (log == null || !log.exists() || log.length() == 0) {
            toast(getString(R.string.share_log_empty));
            return;
        }
        // The tail, cut at a line break, exactly as SettingsActivity
        // reads it: a full BGI run is megabytes of frame noise, the
        // interesting part (the boot decisions, the boxes) is at the
        // end.
        byte[] raw = new byte[(int) Math.min(log.length(), 64 * 1024)];
        String text;
        try (java.io.FileInputStream in = new java.io.FileInputStream(log)) {
            long skip = log.length() - raw.length;
            while (skip > 0) {
                long n = in.skip(skip);
                if (n <= 0) break;
                skip -= n;
            }
            int read = 0;
            while (read < raw.length) {
                int n = in.read(raw, read, raw.length - read);
                if (n <= 0) break;
                read += n;
            }
            int start = 0;
            for (int i = 1; i < read; i++) {
                if (raw[i - 1] == '\n') start = i; // the first whole line
            }
            text = new String(raw, start, read - start, java.nio.charset.StandardCharsets.UTF_8);
        } catch (java.io.IOException e) {
            toast(getString(R.string.share_log_empty));
            return;
        }
        if (text.trim().isEmpty()) {
            toast(getString(R.string.share_log_empty));
            return;
        }
        android.content.Intent send = new android.content.Intent(
                android.content.Intent.ACTION_SEND);
        send.setType("text/plain");
        send.putExtra(android.content.Intent.EXTRA_SUBJECT,
                getString(R.string.share_log_title));
        send.putExtra(android.content.Intent.EXTRA_TEXT, text);
        startActivity(android.content.Intent.createChooser(send,
                getString(R.string.share_log_title)));
    }

    private void addMenuRow(final BottomSheetDialog sheet, LinearLayout items,
                            int iconRes, int labelRes, int subRes, boolean enabled,
                            final Runnable action) {
        View row = getLayoutInflater().inflate(R.layout.sheet_ingame_item, items, false);
        ImageView icon = (ImageView) row.findViewById(R.id.ingame_icon);
        TextView text = (TextView) row.findViewById(R.id.ingame_text);
        TextView sub = (TextView) row.findViewById(R.id.ingame_sub);

        icon.setImageResource(iconRes);
        // Quit is destructive - paint it with the error color, keep the
        // rest of the icons on the M3 secondary role.
        icon.setImageTintList(android.content.res.ColorStateList.valueOf(themeColor(
                labelRes == R.string.menu_quit
                        ? com.google.android.material.R.attr.colorError
                        : com.google.android.material.R.attr.colorOnSurfaceVariant)));
        text.setText(labelRes);
        if (subRes != 0) {
            sub.setText(subRes);
            sub.setVisibility(View.VISIBLE);
        }
        if (!enabled) {
            // M3 disabled content sits at 38% opacity. The tap
            // target stays live on purpose: the action decides what
            // tapping an inactive row does (the settings stub floats
            // a notice and keeps the menu open).
            final float disabledAlpha = 0.38f;
            icon.setAlpha(disabledAlpha);
            text.setAlpha(disabledAlpha);
            if (subRes != 0) {
                sub.setAlpha(disabledAlpha);
            }
        }
        row.setOnClickListener(v -> {
            if (enabled) {
                sheet.dismiss();
            }
            action.run();
        });
        items.addView(row);
    }

    /** The settings sheet item is a placeholder: a tap leaves the
     *  menu open and floats a small notice for five seconds instead
     *  of mounting any dialog. The card is built in code (no layout
     *  resource) in the M3 snackbar look - inverse surface, rounded
     *  corners. It is shown from the sheet's own window token, so it
     *  lands above the sheet and its scrim, and it dies with the
     *  sheet (the dismiss listener tears it down explicitly). */
    private void showSettingsStubNotice() {
        final BottomSheetDialog sheet = mGameMenuSheet;
        if (sheet == null || !sheet.isShowing()) {
            return;
        }
        hideSettingsStubNotice();

        float density = getResources().getDisplayMetrics().density;
        TextView note = new TextView(this);
        note.setText(R.string.menu_settings_stub);
        note.setTextSize(TypedValue.COMPLEX_UNIT_SP, 14);
        note.setTextColor(themeColor(
                com.google.android.material.R.attr.colorOnSurfaceInverse));
        int padH = (int) (16 * density);
        int padV = (int) (12 * density);
        note.setPadding(padH, padV, padH, padV);
        GradientDrawable background = new GradientDrawable();
        background.setColor(themeColor(
                com.google.android.material.R.attr.colorSurfaceInverse));
        background.setCornerRadius(16 * density);
        note.setBackground(background);

        mSettingsNotice = new PopupWindow(note,
                ViewGroup.LayoutParams.WRAP_CONTENT,
                ViewGroup.LayoutParams.WRAP_CONTENT);
        mSettingsNotice.setElevation(6 * density);
        // Centered over the menu window: the anchor view carries the
        // sheet's window token, so the notice floats above the scrim.
        mSettingsNotice.showAtLocation(sheet.getWindow().getDecorView(),
                Gravity.CENTER, 0, 0);
        mSettingsNoticeHide = mSettingsNotice::dismiss;
        mUiHandler.postDelayed(mSettingsNoticeHide, 5000);
    }

    /** Tears the stub notice down - the 5 second timer and the
     *  menu's dismiss listener both land here. */
    private void hideSettingsStubNotice() {
        if (mSettingsNoticeHide != null) {
            mUiHandler.removeCallbacks(mSettingsNoticeHide);
            mSettingsNoticeHide = null;
        }
        if (mSettingsNotice != null) {
            mSettingsNotice.dismiss();
            mSettingsNotice = null;
        }
    }

    /** Resolves a theme attribute color (M3 roles come from the activity theme). */
    private int themeColor(int attr) {
        TypedValue tv = new TypedValue();
        getTheme().resolveAttribute(attr, tv, true);
        return tv.data;
    }

    /** Small confirmation feedback after a Java-side save/load. */
    public void toast(String message) {
        Toast.makeText(this, message, Toast.LENGTH_SHORT).show();
    }

    // ------------------------------------------------------------------
    // Java save/load UI. The slot dialog reads the savegames from disk
    // itself (SaveFileRepository, no JNI in the read path); the actual
    // save/load lands on the engine thread through an SDL_USEREVENT
    // pushed by nativeSendSaveLoadEvent. ONScripter titles take their
    // own branch (the engine opens its in-game menu, see below). Falls
    // back to the classic F5/F6 hotkeys when the engine bridge is not
    // up (no engine running, or the save root is unknown) - the native
    // dialogs still work.
    // ------------------------------------------------------------------
    private void openSaveLoadDialog(boolean saveMode) {
        try {
            if (nativeIsOnscripterActive()) {
                // ONScripter titles drive their own save/load screens and
                // their state machine must be the one opening them, so the
                // native slot dialog is bypassed: F6/F5 are answered by the
                // engine's keyPressEvent and open the built-in save or load
                // screen directly - the same systemcall screens the game's
                // own menu reaches, without the pause-menu detour.
                onNativeKeyDown(saveMode ? KeyEvent.KEYCODE_F6
                                         : KeyEvent.KEYCODE_F5);
                onNativeKeyUp(saveMode ? KeyEvent.KEYCODE_F6
                                       : KeyEvent.KEYCODE_F5);
                return;
            }
        } catch (UnsatisfiedLinkError ignored) {
            // Old .so without the nscr hook - fall through to the prefix path.
        }
        // OpenBGI titles keep their saves as BGInnnn.cad in the game
        // folder and drive their own save/load screens from the script:
        // the Java slot dialog cannot serve them, and the PC's F6/F5
        // hotkeys are not bound by the Sakuranouta script - what
        // opens the screens on the PC is the quick menu's own buttons,
        // so the tap the host queues is the one input the script
        // answers (an old .so without the hook keeps the key fallback).
        if (isBgiActive()) {
            if (!nativeBgiQuickMenu(saveMode ? 1 /* SAVE */ : 2 /* LOAD */)) {
                bgiMenuKey(saveMode ? KeyEvent.KEYCODE_F6 : KeyEvent.KEYCODE_F5);
            }
            return;
        }
        String prefix = null;
        try {
            prefix = nativeGetSavePrefix();
        } catch (UnsatisfiedLinkError ignored) {
            // Old .so without the bridge - native dialogs remain.
        }
        if (prefix == null || prefix.length() == 0 || gCurrentSavePath == null) {
            onNativeKeyDown(saveMode ? KeyEvent.KEYCODE_F6 : KeyEvent.KEYCODE_F5);
            return;
        }
        showSaveLoadDialog(saveMode, prefix);
    }

    /** Mounts the slot dialog with an already resolved prefix. Split
     *  from openSaveLoadDialog so engine-initiated requests can skip
     *  the F5/F6 hotkey fallback above: that fallback bounces back
     *  into the engine and would resurface as another dialog request
     *  instead of a dialog. */
    private void showSaveLoadDialog(boolean saveMode, String prefix) {
        new SaveLoadDialog(this, saveMode, gCurrentSavePath, prefix).show();
    }

    /** JNI callback from the engine thread: the engines' own title and
     *  menu Load/Save buttons (StdTitle, StdMenu, Textview, Options,
     *  the F5/F6 hotkeys, the Ikura iop_opsl and Will OP83 opcodes)
     *  funnel into EngineVN::EventGameDialog, which now asks here for
     *  the Java slot dialog instead of mounting the native
     *  StdSave/StdLoad widgets. Runs off the UI thread, so hop over
     *  before touching any views; dropped silently when the activity
     *  is already going away - the engine keeps its state untouched. */
    public static void openSaveLoadFromEngine(final boolean saveMode) {
        final SDLActivity activity = mSingleton;
        if (activity == null || gCurrentSavePath == null) {
            return;
        }
        final String prefix = nativeGetSavePrefix();
        if (prefix == null || prefix.length() == 0) {
            return;
        }
        activity.runOnUiThread(() -> activity.showSaveLoadDialog(saveMode, prefix));
    }

    // ------------------------------------------------------------------
    // Vertical gestures.
    //
    // The bottom-up swipe opens the in-game menu; the top-down swipe
    // cancels like the Escape key / right click of the PC original.
    //
    // Rationale: gesture-nav devices have no BACK button at all, and a
    // permanent on-screen pause button would eat screen space and risk
    // mis-taps while the player is rapidly advancing text. The games
    // themselves draw windows that only close on Escape or the right
    // mouse button - input the touch screen has no equivalent for. Both
    // swipes are invisible and never collide with engine input:
    //
    //  * a gesture starting anywhere is captured at ACTION_DOWN, but
    //    the DOWN is forwarded to the engine live right away, so the
    //    hover states light up on plain taps and while a finger rests
    //    on a menu item;
    //  * a plain tap is completed with a real UP the moment the finger
    //    lifts (sendLiveTouch), so clicks anywhere in the game keep
    //    working with no added latency;
    //  * a confirmed vertical swipe, a second finger or a system cancel
    //    releases the captured stream by sending a zero-pressure
    //    synthetic UP (cancelEngineTouch) that the native pump reads as
    //    "drop the hover, commit nothing";
    //  * a horizontal drag is handed back live from the slop point
    //    without a second DOWN (the engine already has it), so
    //    drag-hover keeps working; vertical runs that never reach the
    //    travel threshold are cancelled, not clicked, on purpose;
    //  * every edge is captured: the gesture-nav pill at the bottom and
    //    the notification shade at the top keep their own narrow bands,
    //    and those touches either never reach the app or end in
    //    ACTION_CANCEL, which drops the tracker without any action;
    // ------------------------------------------------------------------

    private float menuDp(float value) {
        return value * getResources().getDisplayMetrics().density;
    }

    @Override
    public boolean dispatchTouchEvent(MotionEvent ev) {
        final int action = ev.getActionMasked();

        // A stream that was handed back mid-gesture keeps flowing through
        // the normal view path until the finger lifts.
        if (mSwipePassed) {
            if (action == MotionEvent.ACTION_UP
                    || action == MotionEvent.ACTION_CANCEL) {
                mSwipePassed = false;
                mSwipeTracking = false;
            }
            return super.dispatchTouchEvent(ev);
        }

        if (!mSwipeTracking) {
            if (action == MotionEvent.ACTION_DOWN) {
                // Capture from anywhere, edges included (see the comment
                // block above): the system zones keep their own touches,
                // everything else is a potential gesture.
                mSwipeTracking = true;
                mSwipeConsumed = false;
                mSwipeAborted = false;
                mSwipeStartX = ev.getX();
                mSwipeStartY = ev.getY();
                // Hand the DOWN to the engine the moment the finger
                // lands: hover states light up on plain taps instead of
                // only after the lift. The gesture can still claim the
                // stream later - a confirmed swipe sends a zero-pressure
                // synthetic UP that the engine reads as a cancel.
                sendLiveTouch(ev, MotionEvent.ACTION_DOWN);
                return true; // hold the stream until intent is clear
            }
        } else {
            switch (action) {
                case MotionEvent.ACTION_MOVE:
                    if (!mSwipeConsumed && !mSwipeAborted) {
                        float dx = ev.getX() - mSwipeStartX;
                        float dy = ev.getY() - mSwipeStartY; // negative = up
                        float travel = (float) Math.sqrt(dx * dx + dy * dy);
                        boolean upward = -dy > 0
                                && Math.abs(dy) > 1.5f * Math.abs(dx);
                        boolean downward = dy > 0
                                && Math.abs(dy) > 1.5f * Math.abs(dx);
                        if (upward && -dy >= menuDp(MENU_SWIPE_TRAVEL_DP)) {
                            mSwipeConsumed = true;
                            cancelEngineTouch(ev);
                            showGameMenu();
                        } else if (downward
                                && dy >= menuDp(MENU_SWIPE_TRAVEL_DP)) {
                            /* IkuraDroid: the top-down swipe no longer acts
                             * as the PC Escape / right click (it opened the
                             * engine's own rmenu system menu - a duplicate
                             * of the M3 sheet that also risked accidental
                             * triggers mid-read; the user asked it gone).
                             * It is swallowed like any other unclassified
                             * vertical run: the live DOWN is cancelled so
                             * nothing clicks, and no cancel key is sent. */
                            mSwipeConsumed = true;
                            cancelEngineTouch(ev);
                        } else if (travel >= menuDp(MENU_SWIPE_SLOP_DP)
                                && !upward && !downward) {
                            // Proven not a vertical gesture: hand the rest
                            // of the stream back, so drag-hover keeps
                            // working. The DOWN already reached the engine
                            // live, so no second DOWN is injected here.
                            mSwipeAborted = true;
                            mSwipePassed = true;
                            mEngineDownLive = false;
                        }
                    }
                    if (mSwipePassed) {
                        return super.dispatchTouchEvent(ev);
                    }
                    return true;

                case MotionEvent.ACTION_POINTER_DOWN:
                    // A second finger joined: neither menu nor replay,
                    // but keep consuming so the stream is not split. The
                    // live first-finger DOWN is cancelled so no hover
                    // state survives the dead stream.
                    mSwipeAborted = true;
                    cancelEngineTouch(ev);
                    return true;

                case MotionEvent.ACTION_UP:
                case MotionEvent.ACTION_CANCEL:
                    mSwipeTracking = false;
                    if (action == MotionEvent.ACTION_UP
                            && !mSwipeConsumed && !mSwipeAborted) {
                        float dx = ev.getX() - mSwipeStartX;
                        float dy = ev.getY() - mSwipeStartY;
                        float travel = (float) Math.sqrt(dx * dx + dy * dy);
                        if (travel < menuDp(MENU_SWIPE_SLOP_DP)) {
                            // Plain tap: the DOWN already went live, so
                            // completing it with a real UP keeps the
                            // hover visible for the whole tap.
                            sendLiveTouch(ev, MotionEvent.ACTION_UP);
                        } else {
                            // Travel past the slop that never got
                            // classified (a fizzled vertical run): drop
                            // the live DOWN, never click - replaying it
                            // as a tap would click wherever the finger
                            // happened to start.
                            cancelEngineTouch(ev);
                        }
                    } else {
                        // Swipe confirmations already cancelled the live
                        // DOWN; system cancels drop it here.
                        cancelEngineTouch(ev);
                    }
                    return true;
            }
            return true;
        }

        return super.dispatchTouchEvent(ev);
    }

    /**
     * Hands one touch event to the engine live: the DOWN the moment the
     * finger lands, the UP when a tracked gesture resolves as a plain
     * tap. Live forwarding is what makes the engine hover states light
     * up on touch instead of only after the finger lifts.
     */
    private void sendLiveTouch(MotionEvent ev, int action) {
        // SDLSurface.mWidth/mHeight are instance fields in the 2.30 glue
        if (mSurface == null || mSurface.mWidth <= 0f || mSurface.mHeight <= 0f) {
            return;
        }
        // Parity with SDLSurface.onTouch: any game touch cancels auto-skip
        if (skip) {
            onNativeKeyUp(KeyEvent.KEYCODE_CTRL_LEFT);
            skip = false;
        }
        float x = ev.getX() / mSurface.mWidth;
        float y = ev.getY() / mSurface.mHeight;
        // IkuraDroid: the native pump reads a zero-pressure FINGERUP as the
        // gesture tracker's cancel marker (drop the hover, commit nothing).
        // A live tap UP is a commit by definition, so never let a device
        // that reports 0.0 pressure on the lift turn it into a cancel.
        float p = ev.getPressure();
        if (action == MotionEvent.ACTION_UP && p <= 0f) p = 1f;
        onNativeTouch(ev.getDeviceId(), ev.getPointerId(0),
                action, x, y, p);
        mEngineDownLive = (action == MotionEvent.ACTION_DOWN);
    }

    /**
     * Cancels a live touch without clicking: a zero-pressure synthetic
     * UP that the native pump reads as "drop the hover state, commit
     * nothing". Used when the gesture tracker claims a stream whose
     * DOWN already reached the engine (menu/cancel swipe, second
     * finger, system cancel, fizzled vertical run).
     */
    private void cancelEngineTouch(MotionEvent ev) {
        if (!mEngineDownLive) {
            return;
        }
        if (mSurface == null || mSurface.mWidth <= 0f || mSurface.mHeight <= 0f) {
            mEngineDownLive = false;
            return;
        }
        float x = ev.getX() / mSurface.mWidth;
        float y = ev.getY() / mSurface.mHeight;
        onNativeTouch(ev.getDeviceId(), ev.getPointerId(0),
                MotionEvent.ACTION_UP, x, y, 0f);
        mEngineDownLive = false;
    }

    /**
     * Top-down swipe = the cancel key. The PC originals close their
     * script-drawn windows with Escape or the right mouse button, and
     * inside the engine both reduce to the same cancel signal; ESC is
     * sent literally as a KEYCODE_ESCAPE keydown+keyup pair, so both
     * the dialog cancel path and the scripts polling for the right
     * click behave exactly like on the PC. The key is released
     * immediately - nothing in the engine needs it held.
     */
    private void sendGameCancel() {
        onNativeKeyDown(KeyEvent.KEYCODE_ESCAPE);
        onNativeKeyUp(KeyEvent.KEYCODE_ESCAPE);
    }

    // Events
    @Override
    protected void onPause() {
        Log.v(TAG, "onPause()");
        super.onPause();

        if (mHIDDeviceManager != null) {
            mHIDDeviceManager.setFrozen(true);
        }
        if (!mHasMultiWindow) {
            // IkuraDroid: silence the engine mixer together with the
            // native pause (Mix_Pause*, see emixer.cpp)
            if (!SDLActivity.mBrokenLibraries) {
                pauseMixer();
            }
            // OpenBGI runs its own sound device, out of the mixer's
            // reach (openbgi_host.c): tell the host to pause it too, or
            // a swiped-away app keeps playing its music - the SDL event
            // pump of the engine loop never blocks on the pause
            // semaphore, so SDL's own background pause never fires for
            // it.  Old .so builds without the hook simply miss this.
            try {
                nativeBgiSetAudioPaused(true);
            } catch (UnsatisfiedLinkError ignored) {
            }
            pauseNativeThread();
        }
    }

    @Override
    protected void onResume() {
        Log.v(TAG, "onResume()");
        super.onResume();

        if (mHIDDeviceManager != null) {
            mHIDDeviceManager.setFrozen(false);
        }
        if (!mHasMultiWindow) {
            try {
                nativeBgiSetAudioPaused(false);
            } catch (UnsatisfiedLinkError ignored) {
            }
            resumeNativeThread();
            if (!SDLActivity.mBrokenLibraries) {
                resumeMixer();
            }
        }
    }

    @Override
    protected void onStop() {
        Log.v(TAG, "onStop()");
        super.onStop();
        if (mHasMultiWindow) {
            pauseNativeThread();
        }
    }

    @Override
    protected void onStart() {
        Log.v(TAG, "onStart()");
        super.onStart();
        if (mHasMultiWindow) {
            resumeNativeThread();
        }
    }

    public static int getCurrentOrientation() {
        int result = SDL_ORIENTATION_UNKNOWN;

        Activity activity = (Activity)getContext();
        if (activity == null) {
            return result;
        }
        Display display = activity.getWindowManager().getDefaultDisplay();

        switch (display.getRotation()) {
            case Surface.ROTATION_0:
                result = SDL_ORIENTATION_PORTRAIT;
                break;

            case Surface.ROTATION_90:
                result = SDL_ORIENTATION_LANDSCAPE;
                break;

            case Surface.ROTATION_180:
                result = SDL_ORIENTATION_PORTRAIT_FLIPPED;
                break;

            case Surface.ROTATION_270:
                result = SDL_ORIENTATION_LANDSCAPE_FLIPPED;
                break;
        }

        return result;
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        Log.v(TAG, "onWindowFocusChanged(): " + hasFocus);

        if (SDLActivity.mBrokenLibraries) {
           return;
        }

        mHasFocus = hasFocus;
        if (hasFocus) {
           // IkuraDroid: reapply the immersive style on every
           // focus gain - recents, home and dialogs strip the
           // system UI flags, and the stock glue only set them
           // once at startup.
           setWindowStyle(true);

           mNextNativeState = NativeState.RESUMED;
           SDLActivity.getMotionListener().reclaimRelativeMouseModeIfNeeded();

           SDLActivity.handleNativeState();
           nativeFocusChanged(true);

        } else {
           nativeFocusChanged(false);
           if (!mHasMultiWindow) {
               mNextNativeState = NativeState.PAUSED;
               SDLActivity.handleNativeState();
           }
        }
    }

    @Override
    public void onLowMemory() {
        Log.v(TAG, "onLowMemory()");
        super.onLowMemory();

        if (SDLActivity.mBrokenLibraries) {
           return;
        }

        SDLActivity.nativeLowMemory();
    }

    @Override
    public void onConfigurationChanged(Configuration newConfig) {
        Log.v(TAG, "onConfigurationChanged()");
        super.onConfigurationChanged(newConfig);

        if (SDLActivity.mBrokenLibraries) {
           return;
        }

        if (mCurrentLocale == null || !mCurrentLocale.equals(newConfig.locale)) {
            mCurrentLocale = newConfig.locale;
            SDLActivity.onNativeLocaleChanged();
        }
    }

    @Override
    protected void onDestroy() {
        Log.v(TAG, "onDestroy()");

        // The recents-swipe listener has served its window (the broadcast
        // answers a live activity; a destroying one ends the run itself).
        unregisterRecentsShutdownReceiver();

        // A live bottom sheet would leak its window across the finish
        // (engine-initiated exits can land here while the menu shows)
        if (mGameMenuSheet != null) {
            if (mGameMenuSheet.isShowing()) {
                mGameMenuSheet.dismiss();
            }
            mGameMenuSheet = null;
        }

        if (mHIDDeviceManager != null) {
            HIDDeviceManager.release(mHIDDeviceManager);
            mHIDDeviceManager = null;
        }

        SDLAudioManager.release(this);

        if (SDLActivity.mBrokenLibraries) {
           super.onDestroy();
           // IkuraDroid: see the process note at the bottom of
           // this method - a cached broken state must not poison
           // the next launch either.
           android.os.Process.killProcess(android.os.Process.myPid());
           return;
        }

        if (SDLActivity.mSDLThread != null) {

            // Send Quit event to "SDLThread" thread
            SDLActivity.nativeSendQuit();

            // A paused pump sleeps on Android_ResumeSem and never
            // looks at the event queue, so a QUIT alone cannot
            // wake it up. Signal the resume semaphore as well;
            // the order is deliberate - QUIT goes first, so the
            // wake path sees SDL_HasEvent(SDL_QUIT) and skips the
            // EGL context restore against the dying surface.
            SDLActivity.nativeResume();

            // Wait for "SDLThread" thread to end
            try {
                SDLActivity.mSDLThread.join();
            } catch(Exception e) {
                Log.v(TAG, "Problem stopping SDLThread: " + e);
            }
        }

        SDLActivity.nativeQuit();

        super.onDestroy();

        // IkuraDroid: the engine lives in the dedicated ":game"
        // process (see AndroidManifest). Ending the session takes
        // only the engine with it - the library runs in the default
        // process and stays fully interactive. Killing the process
        // here also gives the next title launch a virgin state: the
        // engine library was never built for a second session inside
        // one process (leftover EGL context, SDL statics and engine
        // globals turn it into a dead black screen), and this
        // restores the fresh-process guarantee the 1.x build's
        // System.exit() used to provide, without its library-wide
        // blast radius.
        android.os.Process.killProcess(android.os.Process.myPid());
    }

    @Override
    public void onBackPressed() {
        // Check if we want to block the back button in case of mouse right click.
        //
        // If we do, the normal hardware back button will no longer work and people have to use home,
        // but the mouse right click will work.
        //
        boolean trapBack = SDLActivity.nativeGetHintBoolean("SDL_ANDROID_TRAP_BACK_BUTTON", false);
        if (trapBack) {
            // Exit and let the mouse handler handle this button (if appropriate)
            return;
        }

        // Default system back button behavior.
        if (!isFinishing()) {
            super.onBackPressed();
        }
    }

    // Called by JNI from SDL.
    public static void manualBackButton() {
        mSingleton.pressBackButton();
    }

    // Used to get us onto the activity's main thread
    public void pressBackButton() {
        runOnUiThread(new Runnable() {
            @Override
            public void run() {
                if (!SDLActivity.this.isFinishing()) {
                    SDLActivity.this.superOnBackPressed();
                }
            }
        });
    }

    // Used to access the system back behavior.
    public void superOnBackPressed() {
        super.onBackPressed();
    }

    @Override
    public boolean dispatchKeyEvent(KeyEvent event) {

        if (SDLActivity.mBrokenLibraries) {
           return false;
        }

        int keyCode = event.getKeyCode();

        // IkuraDroid: BACK and MENU open the Material 3 in-game menu; the
        // event is consumed so the engine never sees it. NB:
        // dispatchKeyEvent sees BOTH the ACTION_DOWN and the ACTION_UP of
        // a single physical press - the sheet must show exactly once, on
        // the key release, the same way the platform onBackPressed fires.
        if (keyCode == KeyEvent.KEYCODE_BACK || keyCode == KeyEvent.KEYCODE_MENU) {
            if (event.getAction() == KeyEvent.ACTION_UP) {
                showGameMenu();
            }
            return true;
        }

        // Ignore certain special keys so they're handled by Android
        if (keyCode == KeyEvent.KEYCODE_VOLUME_DOWN ||
            keyCode == KeyEvent.KEYCODE_VOLUME_UP ||
            keyCode == KeyEvent.KEYCODE_CAMERA ||
            keyCode == KeyEvent.KEYCODE_ZOOM_IN || /* API 11 */
            keyCode == KeyEvent.KEYCODE_ZOOM_OUT /* API 11 */
            ) {
            return false;
        }
        return super.dispatchKeyEvent(event);
    }

    /* Transition to next state */
    public static void handleNativeState() {

        if (mNextNativeState == mCurrentNativeState) {
            // Already in same state, discard.
            return;
        }

        // Try a transition to init state
        if (mNextNativeState == NativeState.INIT) {

            mCurrentNativeState = mNextNativeState;
            return;
        }

        // Try a transition to paused state
        if (mNextNativeState == NativeState.PAUSED) {
            if (mSDLThread != null) {
                nativePause();
            }
            if (mSurface != null) {
                mSurface.handlePause();
            }
            mCurrentNativeState = mNextNativeState;
            return;
        }

        // Try a transition to resumed state
        if (mNextNativeState == NativeState.RESUMED) {
            if (mSurface.mIsSurfaceReady && mHasFocus && mIsResumedCalled) {
                if (mSDLThread == null) {
                    // This is the entry point to the C app.
                    // Start up the C app thread and enable sensor input for the first time
                    // FIXME: Why aren't we enabling sensor input at start?

                    mSDLThread = new Thread(new SDLMain(), "SDLThread");
                    mSurface.enableSensor(Sensor.TYPE_ACCELEROMETER, true);
                    mSDLThread.start();

                    // No nativeResume(), don't signal Android_ResumeSem
                } else {
                    nativeResume();
                }
                mSurface.handleResume();

                mCurrentNativeState = mNextNativeState;
            }
        }
    }

    // Messages from the SDLMain thread
    static final int COMMAND_CHANGE_TITLE = 1;
    static final int COMMAND_CHANGE_WINDOW_STYLE = 2;
    static final int COMMAND_TEXTEDIT_HIDE = 3;
    static final int COMMAND_SET_KEEP_SCREEN_ON = 5;

    protected static final int COMMAND_USER = 0x8000;

    protected static boolean mFullscreenModeActive;

    /**
     * This method is called by SDL if SDL did not handle a message itself.
     * This happens if a received message contains an unsupported command.
     * Method can be overwritten to handle Messages in a different class.
     * @param command the command of the message.
     * @param param the parameter of the message. May be null.
     * @return if the message was handled in overridden method.
     */
    protected boolean onUnhandledMessage(int command, Object param) {
        return false;
    }

    /**
     * A Handler class for Messages from native SDL applications.
     * It uses current Activities as target (e.g. for the title).
     * static to prevent implicit references to enclosing object.
     */
    protected static class SDLCommandHandler extends Handler {
        @Override
        public void handleMessage(Message msg) {
            Context context = SDL.getContext();
            if (context == null) {
                Log.e(TAG, "error handling message, getContext() returned null");
                return;
            }
            switch (msg.arg1) {
            case COMMAND_CHANGE_TITLE:
                if (context instanceof Activity) {
                    ((Activity) context).setTitle((String)msg.obj);
                } else {
                    Log.e(TAG, "error handling message, getContext() returned no Activity");
                }
                break;
            case COMMAND_CHANGE_WINDOW_STYLE:
                if (Build.VERSION.SDK_INT >= 19 /* Android 4.4 (KITKAT) */) {
                    if (context instanceof Activity) {
                        Window window = ((Activity) context).getWindow();
                        if (window != null) {
                            if ((msg.obj instanceof Integer) && ((Integer) msg.obj != 0)) {
                                int flags = View.SYSTEM_UI_FLAG_FULLSCREEN |
                                        View.SYSTEM_UI_FLAG_HIDE_NAVIGATION |
                                        View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY |
                                        View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN |
                                        View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION |
                                        View.SYSTEM_UI_FLAG_LAYOUT_STABLE | View.INVISIBLE;
                                window.getDecorView().setSystemUiVisibility(flags);
                                window.addFlags(WindowManager.LayoutParams.FLAG_FULLSCREEN);
                                window.clearFlags(WindowManager.LayoutParams.FLAG_FORCE_NOT_FULLSCREEN);
                                SDLActivity.mFullscreenModeActive = true;
                            } else {
                                int flags = View.SYSTEM_UI_FLAG_LAYOUT_STABLE | View.SYSTEM_UI_FLAG_VISIBLE;
                                window.getDecorView().setSystemUiVisibility(flags);
                                window.addFlags(WindowManager.LayoutParams.FLAG_FORCE_NOT_FULLSCREEN);
                                window.clearFlags(WindowManager.LayoutParams.FLAG_FULLSCREEN);
                                SDLActivity.mFullscreenModeActive = false;
                            }
                        }
                    } else {
                        Log.e(TAG, "error handling message, getContext() returned no Activity");
                    }
                }
                break;
            case COMMAND_TEXTEDIT_HIDE:
                if (mTextEdit != null) {
                    // Note: On some devices setting view to GONE creates a flicker in landscape.
                    // Setting the View's sizes to 0 is similar to GONE but without the flicker.
                    // The sizes will be set to useful values when the keyboard is shown again.
                    mTextEdit.setLayoutParams(new RelativeLayout.LayoutParams(0, 0));

                    InputMethodManager imm = (InputMethodManager) context.getSystemService(Context.INPUT_METHOD_SERVICE);
                    imm.hideSoftInputFromWindow(mTextEdit.getWindowToken(), 0);

                    mScreenKeyboardShown = false;

                    mSurface.requestFocus();
                }
                break;
            case COMMAND_SET_KEEP_SCREEN_ON:
            {
                if (context instanceof Activity) {
                    Window window = ((Activity) context).getWindow();
                    if (window != null) {
                        if ((msg.obj instanceof Integer) && ((Integer) msg.obj != 0)) {
                            window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
                        } else {
                            window.clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
                        }
                    }
                }
                break;
            }
            default:
                if ((context instanceof SDLActivity) && !((SDLActivity) context).onUnhandledMessage(msg.arg1, msg.obj)) {
                    Log.e(TAG, "error handling message, command is " + msg.arg1);
                }
            }
        }
    }

    // Handler for the messages
    Handler commandHandler = new SDLCommandHandler();

    // Send a message from the SDLMain thread
    boolean sendCommand(int command, Object data) {
        Message msg = commandHandler.obtainMessage();
        msg.arg1 = command;
        msg.obj = data;
        boolean result = commandHandler.sendMessage(msg);

        if (Build.VERSION.SDK_INT >= 19 /* Android 4.4 (KITKAT) */) {
            if (command == COMMAND_CHANGE_WINDOW_STYLE) {
                // Ensure we don't return until the resize has actually happened,
                // or 500ms have passed.

                boolean bShouldWait = false;

                if (data instanceof Integer) {
                    // Let's figure out if we're already laid out fullscreen or not.
                    Display display = ((WindowManager) getSystemService(Context.WINDOW_SERVICE)).getDefaultDisplay();
                    DisplayMetrics realMetrics = new DisplayMetrics();
                    display.getRealMetrics(realMetrics);

                    boolean bFullscreenLayout = ((realMetrics.widthPixels == mSurface.getWidth()) &&
                            (realMetrics.heightPixels == mSurface.getHeight()));

                    if ((Integer) data == 1) {
                        // If we aren't laid out fullscreen or actively in fullscreen mode already, we're going
                        // to change size and should wait for surfaceChanged() before we return, so the size
                        // is right back in native code.  If we're already laid out fullscreen, though, we're
                        // not going to change size even if we change decor modes, so we shouldn't wait for
                        // surfaceChanged() -- which may not even happen -- and should return immediately.
                        bShouldWait = !bFullscreenLayout;
                    } else {
                        // If we're laid out fullscreen (even if the status bar and nav bar are present),
                        // or are actively in fullscreen, we're going to change size and should wait for
                        // surfaceChanged before we return, so the size is right back in native code.
                        bShouldWait = bFullscreenLayout;
                    }
                }

                if (bShouldWait && (SDLActivity.getContext() != null)) {
                    // We'll wait for the surfaceChanged() method, which will notify us
                    // when called.  That way, we know our current size is really the
                    // size we need, instead of grabbing a size that's still got
                    // the navigation and/or status bars before they're hidden.
                    //
                    // We'll wait for up to half a second, because some devices
                    // take a surprisingly long time for the surface resize, but
                    // then we'll just give up and return.
                    //
                    synchronized (SDLActivity.getContext()) {
                        try {
                            SDLActivity.getContext().wait(500);
                        } catch (InterruptedException ie) {
                            ie.printStackTrace();
                        }
                    }
                }
            }
        }

        return result;
    }

    // C functions we call
    public static native String nativeGetVersion();
    public static native int nativeSetupJNI();
    public static native int nativeRunMain(String library, String function, Object arguments);

    // IkuraDroid natives: the launch glue (jni/sdl_main) and the engine
    // mixer (jni/vile/engine/emixer.cpp)
    public static native void nativeInit(String currentDirectoryPath, String currentSavePath);
    public static native void pauseMixer();
    public static native void resumeMixer();
    public static native void nativeLowMemory();
    public static native void nativeSendQuit();
    // Java save/load bridge (jni/vile/ikurajni.cpp)
    public static native String nativeGetSavePrefix();
    public static native void nativeSendSaveLoadEvent(int mode, int slot);
    // ONScripter runtime hook (jni/vile/nscr/ons_glue.cpp): true while an
    // ONScripter game owns the screen - Save/Load then go through the
    // engine's own menu instead of the native slot dialog.
    public static native boolean nativeIsOnscripterActive();
    // OpenBGI runtime hooks (jni/vile/bgi/bgi_glue.cpp): the same pattern.
    // nativeIsBgiActive: true while the embedded host runs a BGI title.
    // nativeBgiCommand: one-shot menu asks into the engine's frame loop
    // (0 title, 1 quit, 2 escape - the PC's ESC over the game's own
    // overlays) - false when the .so is too old to have the queue, the
    // caller then falls back to key synthesis.  nativeBgiQuickMenu taps
    // the game's own quick-menu button (0 log, 1 save, 2 load) - the
    // quick-menu tap way - the only input the Sakuranouta script listens to.  The
    // audio pause carries the app's background state over to the host's
    // own sound device.
    public static native boolean nativeIsBgiActive();
    public static native boolean nativeBgiCommand(int cmd);
    public static native boolean nativeBgiQuickMenu(int which);
    public static native void nativeBgiSetAudioPaused(boolean paused);
    public static native void nativeQuit();
    public static native void nativePause();
    public static native void nativeResume();
    public static native void nativeFocusChanged(boolean hasFocus);
    public static native void onNativeDropFile(String filename);
    public static native void nativeSetScreenResolution(int surfaceWidth, int surfaceHeight, int deviceWidth, int deviceHeight, float rate);
    public static native void onNativeResize();
    public static native void onNativeKeyDown(int keycode);
    public static native void onNativeKeyUp(int keycode);
    public static native boolean onNativeSoftReturnKey();
    public static native void onNativeKeyboardFocusLost();
    public static native void onNativeMouse(int button, int action, float x, float y, boolean relative);
    public static native void onNativeTouch(int touchDevId, int pointerFingerId,
                                            int action, float x,
                                            float y, float p);
    public static native void onNativeAccel(float x, float y, float z);
    public static native void onNativeClipboardChanged();
    public static native void onNativeSurfaceCreated();
    public static native void onNativeSurfaceChanged();
    public static native void onNativeSurfaceDestroyed();
    public static native String nativeGetHint(String name);
    public static native boolean nativeGetHintBoolean(String name, boolean default_value);
    public static native void nativeSetenv(String name, String value);
    public static native void onNativeOrientationChanged(int orientation);
    public static native void nativeAddTouch(int touchId, String name);
    public static native void nativePermissionResult(int requestCode, boolean result);
    public static native void onNativeLocaleChanged();

    /**
     * This method is called by SDL using JNI.
     */
    public static boolean setActivityTitle(String title) {
        // Called from SDLMain() thread and can't directly affect the view
        return mSingleton.sendCommand(COMMAND_CHANGE_TITLE, title);
    }

    /**
     * This method is called by SDL using JNI.
     */
    public static void setWindowStyle(boolean fullscreen) {
        // Called from SDLMain() thread and can't directly affect the view
        mSingleton.sendCommand(COMMAND_CHANGE_WINDOW_STYLE, fullscreen ? 1 : 0);
    }

    /**
     * This method is called by SDL using JNI.
     * This is a static method for JNI convenience, it calls a non-static method
     * so that is can be overridden
     */
    public static void setOrientation(int w, int h, boolean resizable, String hint)
    {
        if (mSingleton != null) {
            mSingleton.setOrientationBis(w, h, resizable, hint);
        }
    }

    /**
     * This can be overridden
     */
    public void setOrientationBis(int w, int h, boolean resizable, String hint)
    {
        int orientation_landscape = -1;
        int orientation_portrait = -1;

        /* If set, hint "explicitly controls which UI orientations are allowed". */
        if (hint.contains("LandscapeRight") && hint.contains("LandscapeLeft")) {
            orientation_landscape = ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE;
        } else if (hint.contains("LandscapeLeft")) {
            orientation_landscape = ActivityInfo.SCREEN_ORIENTATION_LANDSCAPE;
        } else if (hint.contains("LandscapeRight")) {
            orientation_landscape = ActivityInfo.SCREEN_ORIENTATION_REVERSE_LANDSCAPE;
        }

        /* exact match to 'Portrait' to distinguish with PortraitUpsideDown */
        boolean contains_Portrait = hint.contains("Portrait ") || hint.endsWith("Portrait");

        if (contains_Portrait && hint.contains("PortraitUpsideDown")) {
            orientation_portrait = ActivityInfo.SCREEN_ORIENTATION_SENSOR_PORTRAIT;
        } else if (contains_Portrait) {
            orientation_portrait = ActivityInfo.SCREEN_ORIENTATION_PORTRAIT;
        } else if (hint.contains("PortraitUpsideDown")) {
            orientation_portrait = ActivityInfo.SCREEN_ORIENTATION_REVERSE_PORTRAIT;
        }

        boolean is_landscape_allowed = (orientation_landscape != -1);
        boolean is_portrait_allowed = (orientation_portrait != -1);
        int req; /* Requested orientation */

        /* No valid hint, nothing is explicitly allowed */
        if (!is_portrait_allowed && !is_landscape_allowed) {
            if (resizable) {
                /* All orientations are allowed, respecting user orientation lock setting */
                req = ActivityInfo.SCREEN_ORIENTATION_FULL_USER;
            } else {
                /* Fixed window and nothing specified. Get orientation from w/h of created window */
                req = (w > h ? ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE : ActivityInfo.SCREEN_ORIENTATION_SENSOR_PORTRAIT);
            }
        } else {
            /* At least one orientation is allowed */
            if (resizable) {
                if (is_portrait_allowed && is_landscape_allowed) {
                    /* hint allows both landscape and portrait, promote to full user */
                    req = ActivityInfo.SCREEN_ORIENTATION_FULL_USER;
                } else {
                    /* Use the only one allowed "orientation" */
                    req = (is_landscape_allowed ? orientation_landscape : orientation_portrait);
                }
            } else {
                /* Fixed window and both orientations are allowed. Choose one. */
                if (is_portrait_allowed && is_landscape_allowed) {
                    req = (w > h ? orientation_landscape : orientation_portrait);
                } else {
                    /* Use the only one allowed "orientation" */
                    req = (is_landscape_allowed ? orientation_landscape : orientation_portrait);
                }
            }
        }

        Log.v(TAG, "setOrientation() requestedOrientation=" + req + " width=" + w +" height="+ h +" resizable=" + resizable + " hint=" + hint);
        mSingleton.setRequestedOrientation(req);
    }

    /**
     * This method is called by SDL using JNI.
     */
    public static void minimizeWindow() {

        if (mSingleton == null) {
            return;
        }

        Intent startMain = new Intent(Intent.ACTION_MAIN);
        startMain.addCategory(Intent.CATEGORY_HOME);
        startMain.setFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
        mSingleton.startActivity(startMain);
    }

    /**
     * This method is called by SDL using JNI.
     */
    public static boolean shouldMinimizeOnFocusLoss() {
/*
        if (Build.VERSION.SDK_INT >= 24) {
            if (mSingleton == null) {
                return true;
            }

            if (mSingleton.isInMultiWindowMode()) {
                return false;
            }

            if (mSingleton.isInPictureInPictureMode()) {
                return false;
            }
        }

        return true;
*/
        return false;
    }

    /**
     * This method is called by SDL using JNI.
     */
    public static boolean isScreenKeyboardShown()
    {
        if (mTextEdit == null) {
            return false;
        }

        if (!mScreenKeyboardShown) {
            return false;
        }

        InputMethodManager imm = (InputMethodManager) SDL.getContext().getSystemService(Context.INPUT_METHOD_SERVICE);
        return imm.isAcceptingText();

    }

    /**
     * This method is called by SDL using JNI.
     */
    public static boolean supportsRelativeMouse()
    {
        // DeX mode in Samsung Experience 9.0 and earlier doesn't support relative mice properly under
        // Android 7 APIs, and simply returns no data under Android 8 APIs.
        //
        // This is fixed in Samsung Experience 9.5, which corresponds to Android 8.1.0, and
        // thus SDK version 27.  If we are in DeX mode and not API 27 or higher, as a result,
        // we should stick to relative mode.
        //
        if (Build.VERSION.SDK_INT < 27 /* Android 8.1 (O_MR1) */ && isDeXMode()) {
            return false;
        }

        return SDLActivity.getMotionListener().supportsRelativeMouse();
    }

    /**
     * This method is called by SDL using JNI.
     */
    public static boolean setRelativeMouseEnabled(boolean enabled)
    {
        if (enabled && !supportsRelativeMouse()) {
            return false;
        }

        return SDLActivity.getMotionListener().setRelativeMouseEnabled(enabled);
    }

    /**
     * This method is called by SDL using JNI.
     */
    public static boolean sendMessage(int command, int param) {
        if (mSingleton == null) {
            return false;
        }
        return mSingleton.sendCommand(command, param);
    }

    /**
     * This method is called by SDL using JNI.
     */
    public static Context getContext() {
        return SDL.getContext();
    }

    /**
     * This method is called by SDL using JNI.
     */
    public static boolean isAndroidTV() {
        UiModeManager uiModeManager = (UiModeManager) getContext().getSystemService(UI_MODE_SERVICE);
        if (uiModeManager.getCurrentModeType() == Configuration.UI_MODE_TYPE_TELEVISION) {
            return true;
        }
        if (Build.MANUFACTURER.equals("MINIX") && Build.MODEL.equals("NEO-U1")) {
            return true;
        }
        if (Build.MANUFACTURER.equals("Amlogic") && Build.MODEL.equals("X96-W")) {
            return true;
        }
        return Build.MANUFACTURER.equals("Amlogic") && Build.MODEL.startsWith("TV");
    }

    public static double getDiagonal()
    {
        DisplayMetrics metrics = new DisplayMetrics();
        Activity activity = (Activity)getContext();
        if (activity == null) {
            return 0.0;
        }
        activity.getWindowManager().getDefaultDisplay().getMetrics(metrics);

        double dWidthInches = metrics.widthPixels / (double)metrics.xdpi;
        double dHeightInches = metrics.heightPixels / (double)metrics.ydpi;

        return Math.sqrt((dWidthInches * dWidthInches) + (dHeightInches * dHeightInches));
    }

    /**
     * This method is called by SDL using JNI.
     */
    public static boolean isTablet() {
        // If our diagonal size is seven inches or greater, we consider ourselves a tablet.
        return (getDiagonal() >= 7.0);
    }

    /**
     * This method is called by SDL using JNI.
     */
    public static boolean isChromebook() {
        if (getContext() == null) {
            return false;
        }
        return getContext().getPackageManager().hasSystemFeature("org.chromium.arc.device_management");
    }

    /**
     * This method is called by SDL using JNI.
     */
    public static boolean isDeXMode() {
        if (Build.VERSION.SDK_INT < 24 /* Android 7.0 (N) */) {
            return false;
        }
        try {
            final Configuration config = getContext().getResources().getConfiguration();
            final Class<?> configClass = config.getClass();
            return configClass.getField("SEM_DESKTOP_MODE_ENABLED").getInt(configClass)
                    == configClass.getField("semDesktopModeEnabled").getInt(config);
        } catch(Exception ignored) {
            return false;
        }
    }

    /**
     * This method is called by SDL using JNI.
     */
    public static DisplayMetrics getDisplayDPI() {
        return getContext().getResources().getDisplayMetrics();
    }

    /**
     * This method is called by SDL using JNI.
     */
    public static boolean getManifestEnvironmentVariables() {
        try {
            if (getContext() == null) {
                return false;
            }

            ApplicationInfo applicationInfo = getContext().getPackageManager().getApplicationInfo(getContext().getPackageName(), PackageManager.GET_META_DATA);
            Bundle bundle = applicationInfo.metaData;
            if (bundle == null) {
                return false;
            }
            String prefix = "SDL_ENV.";
            final int trimLength = prefix.length();
            for (String key : bundle.keySet()) {
                if (key.startsWith(prefix)) {
                    String name = key.substring(trimLength);
                    String value = bundle.get(key).toString();
                    nativeSetenv(name, value);
                }
            }
            /* environment variables set! */
            return true;
        } catch (Exception e) {
           Log.v(TAG, "exception " + e.toString());
        }
        return false;
    }

    // This method is called by SDLControllerManager's API 26 Generic Motion Handler.
    public static View getContentView() {
        return mLayout;
    }

    static class ShowTextInputTask implements Runnable {
        /*
         * This is used to regulate the pan&scan method to have some offset from
         * the bottom edge of the input region and the top edge of an input
         * method (soft keyboard)
         */
        static final int HEIGHT_PADDING = 15;

        public int x, y, w, h;

        public ShowTextInputTask(int x, int y, int w, int h) {
            this.x = x;
            this.y = y;
            this.w = w;
            this.h = h;

            /* Minimum size of 1 pixel, so it takes focus. */
            if (this.w <= 0) {
                this.w = 1;
            }
            if (this.h + HEIGHT_PADDING <= 0) {
                this.h = 1 - HEIGHT_PADDING;
            }
        }

        @Override
        public void run() {
            RelativeLayout.LayoutParams params = new RelativeLayout.LayoutParams(w, h + HEIGHT_PADDING);
            params.leftMargin = x;
            params.topMargin = y;

            if (mTextEdit == null) {
                mTextEdit = new DummyEdit(SDL.getContext());

                mLayout.addView(mTextEdit, params);
            } else {
                mTextEdit.setLayoutParams(params);
            }

            mTextEdit.setVisibility(View.VISIBLE);
            mTextEdit.requestFocus();

            InputMethodManager imm = (InputMethodManager) SDL.getContext().getSystemService(Context.INPUT_METHOD_SERVICE);
            imm.showSoftInput(mTextEdit, 0);

            mScreenKeyboardShown = true;
        }
    }

    /**
     * This method is called by SDL using JNI.
     */
    public static boolean showTextInput(int x, int y, int w, int h) {
        // Transfer the task to the main thread as a Runnable
        return mSingleton.commandHandler.post(new ShowTextInputTask(x, y, w, h));
    }

    public static boolean isTextInputEvent(KeyEvent event) {

        // Key pressed with Ctrl should be sent as SDL_KEYDOWN/SDL_KEYUP and not SDL_TEXTINPUT
        if (event.isCtrlPressed()) {
            return false;
        }

        return event.isPrintingKey() || event.getKeyCode() == KeyEvent.KEYCODE_SPACE;
    }

    public static boolean handleKeyEvent(View v, int keyCode, KeyEvent event, InputConnection ic) {
        int deviceId = event.getDeviceId();
        int source = event.getSource();

        if (source == InputDevice.SOURCE_UNKNOWN) {
            InputDevice device = InputDevice.getDevice(deviceId);
            if (device != null) {
                source = device.getSources();
            }
        }

//        if (event.getAction() == KeyEvent.ACTION_DOWN) {
//            Log.v("SDL", "key down: " + keyCode + ", deviceId = " + deviceId + ", source = " + source);
//        } else if (event.getAction() == KeyEvent.ACTION_UP) {
//            Log.v("SDL", "key up: " + keyCode + ", deviceId = " + deviceId + ", source = " + source);
//        }

        // Dispatch the different events depending on where they come from
        // Some SOURCE_JOYSTICK, SOURCE_DPAD or SOURCE_GAMEPAD are also SOURCE_KEYBOARD
        // So, we try to process them as JOYSTICK/DPAD/GAMEPAD events first, if that fails we try them as KEYBOARD
        //
        // Furthermore, it's possible a game controller has SOURCE_KEYBOARD and
        // SOURCE_JOYSTICK, while its key events arrive from the keyboard source
        // So, retrieve the device itself and check all of its sources
        if (SDLControllerManager.isDeviceSDLJoystick(deviceId)) {
            // Note that we process events with specific key codes here
            if (event.getAction() == KeyEvent.ACTION_DOWN) {
                if (SDLControllerManager.onNativePadDown(deviceId, keyCode) == 0) {
                    return true;
                }
            } else if (event.getAction() == KeyEvent.ACTION_UP) {
                if (SDLControllerManager.onNativePadUp(deviceId, keyCode) == 0) {
                    return true;
                }
            }
        }

        if ((source & InputDevice.SOURCE_MOUSE) == InputDevice.SOURCE_MOUSE) {
            // on some devices key events are sent for mouse BUTTON_BACK/FORWARD presses
            // they are ignored here because sending them as mouse input to SDL is messy
            if ((keyCode == KeyEvent.KEYCODE_BACK) || (keyCode == KeyEvent.KEYCODE_FORWARD)) {
                switch (event.getAction()) {
                case KeyEvent.ACTION_DOWN:
                case KeyEvent.ACTION_UP:
                    // mark the event as handled or it will be handled by system
                    // handling KEYCODE_BACK by system will call onBackPressed()
                    return true;
                }
            }
        }

        if (event.getAction() == KeyEvent.ACTION_DOWN) {
            if (isTextInputEvent(event)) {
                if (ic != null) {
                    ic.commitText(String.valueOf((char) event.getUnicodeChar()), 1);
                } else {
                    SDLInputConnection.nativeCommitText(String.valueOf((char) event.getUnicodeChar()), 1);
                }
            }
            onNativeKeyDown(keyCode);
            return true;
        } else if (event.getAction() == KeyEvent.ACTION_UP) {
            onNativeKeyUp(keyCode);
            return true;
        }

        return false;
    }

    /**
     * This method is called by SDL using JNI.
     */
    public static Surface getNativeSurface() {
        if (SDLActivity.mSurface == null) {
            return null;
        }
        return SDLActivity.mSurface.getNativeSurface();
    }

    // Input

    /**
     * This method is called by SDL using JNI.
     */
    public static void initTouch() {
        int[] ids = InputDevice.getDeviceIds();

        for (int id : ids) {
            InputDevice device = InputDevice.getDevice(id);
            /* Allow SOURCE_TOUCHSCREEN and also Virtual InputDevices because they can send TOUCHSCREEN events */
            if (device != null && ((device.getSources() & InputDevice.SOURCE_TOUCHSCREEN) == InputDevice.SOURCE_TOUCHSCREEN
                    || device.isVirtual())) {

                int touchDevId = device.getId();
                /*
                 * Prevent id to be -1, since it's used in SDL internal for synthetic events
                 * Appears when using Android emulator, eg:
                 *  adb shell input mouse tap 100 100
                 *  adb shell input touchscreen tap 100 100
                 */
                if (touchDevId < 0) {
                    touchDevId -= 1;
                }
                nativeAddTouch(touchDevId, device.getName());
            }
        }
    }

    // Messagebox

    /** Result of current messagebox. Also used for blocking the calling thread. */
    protected final int[] messageboxSelection = new int[1];

    /**
     * This method is called by SDL using JNI.
     * Shows the messagebox from UI thread and block calling thread.
     * buttonFlags, buttonIds and buttonTexts must have same length.
     * @param buttonFlags array containing flags for every button.
     * @param buttonIds array containing id for every button.
     * @param buttonTexts array containing text for every button.
     * @param colors null for default or array of length 5 containing colors.
     * @return button id or -1.
     */
    public int messageboxShowMessageBox(
            final int flags,
            final String title,
            final String message,
            final int[] buttonFlags,
            final int[] buttonIds,
            final String[] buttonTexts,
            final int[] colors) {

        messageboxSelection[0] = -1;

        // sanity checks

        if ((buttonFlags.length != buttonIds.length) && (buttonIds.length != buttonTexts.length)) {
            return -1; // implementation broken
        }

        // collect arguments for Dialog

        final Bundle args = new Bundle();
        args.putInt("flags", flags);
        args.putString("title", title);
        args.putString("message", message);
        args.putIntArray("buttonFlags", buttonFlags);
        args.putIntArray("buttonIds", buttonIds);
        args.putStringArray("buttonTexts", buttonTexts);
        args.putIntArray("colors", colors);

        // trigger Dialog creation on UI thread

        runOnUiThread(new Runnable() {
            @Override
            public void run() {
                messageboxCreateAndShow(args);
            }
        });

        // block the calling thread

        synchronized (messageboxSelection) {
            try {
                messageboxSelection.wait();
            } catch (InterruptedException ex) {
                ex.printStackTrace();
                return -1;
            }
        }

        // return selected value

        return messageboxSelection[0];
    }

    protected void messageboxCreateAndShow(Bundle args) {

        // TODO set values from "flags" to messagebox dialog

        // get colors

        int[] colors = args.getIntArray("colors");
        int backgroundColor;
        int textColor;
        int buttonBorderColor;
        int buttonBackgroundColor;
        int buttonSelectedColor;
        if (colors != null) {
            int i = -1;
            backgroundColor = colors[++i];
            textColor = colors[++i];
            buttonBorderColor = colors[++i];
            buttonBackgroundColor = colors[++i];
            buttonSelectedColor = colors[++i];
        } else {
            backgroundColor = Color.TRANSPARENT;
            textColor = Color.TRANSPARENT;
            buttonBorderColor = Color.TRANSPARENT;
            buttonBackgroundColor = Color.TRANSPARENT;
            buttonSelectedColor = Color.TRANSPARENT;
        }

        // create dialog with title and a listener to wake up calling thread

        final AlertDialog dialog = new AlertDialog.Builder(this).create();
        dialog.setTitle(args.getString("title"));
        dialog.setCancelable(false);
        dialog.setOnDismissListener(new DialogInterface.OnDismissListener() {
            @Override
            public void onDismiss(DialogInterface unused) {
                synchronized (messageboxSelection) {
                    messageboxSelection.notify();
                }
            }
        });

        // create text

        TextView message = new TextView(this);
        message.setGravity(Gravity.CENTER);
        message.setText(args.getString("message"));
        if (textColor != Color.TRANSPARENT) {
            message.setTextColor(textColor);
        }

        // create buttons

        int[] buttonFlags = args.getIntArray("buttonFlags");
        int[] buttonIds = args.getIntArray("buttonIds");
        String[] buttonTexts = args.getStringArray("buttonTexts");

        final SparseArray<Button> mapping = new SparseArray<Button>();

        LinearLayout buttons = new LinearLayout(this);
        buttons.setOrientation(LinearLayout.HORIZONTAL);
        buttons.setGravity(Gravity.CENTER);
        for (int i = 0; i < buttonTexts.length; ++i) {
            Button button = new Button(this);
            final int id = buttonIds[i];
            button.setOnClickListener(new View.OnClickListener() {
                @Override
                public void onClick(View v) {
                    messageboxSelection[0] = id;
                    dialog.dismiss();
                }
            });
            if (buttonFlags[i] != 0) {
                // see SDL_messagebox.h
                if ((buttonFlags[i] & 0x00000001) != 0) {
                    mapping.put(KeyEvent.KEYCODE_ENTER, button);
                }
                if ((buttonFlags[i] & 0x00000002) != 0) {
                    mapping.put(KeyEvent.KEYCODE_ESCAPE, button); /* API 11 */
                }
            }
            button.setText(buttonTexts[i]);
            if (textColor != Color.TRANSPARENT) {
                button.setTextColor(textColor);
            }
            if (buttonBorderColor != Color.TRANSPARENT) {
                // TODO set color for border of messagebox button
            }
            if (buttonBackgroundColor != Color.TRANSPARENT) {
                Drawable drawable = button.getBackground();
                if (drawable == null) {
                    // setting the color this way removes the style
                    button.setBackgroundColor(buttonBackgroundColor);
                } else {
                    // setting the color this way keeps the style (gradient, padding, etc.)
                    drawable.setColorFilter(buttonBackgroundColor, PorterDuff.Mode.MULTIPLY);
                }
            }
            if (buttonSelectedColor != Color.TRANSPARENT) {
                // TODO set color for selected messagebox button
            }
            buttons.addView(button);
        }

        // create content

        LinearLayout content = new LinearLayout(this);
        content.setOrientation(LinearLayout.VERTICAL);
        content.addView(message);
        content.addView(buttons);
        if (backgroundColor != Color.TRANSPARENT) {
            content.setBackgroundColor(backgroundColor);
        }

        // add content to dialog and return

        dialog.setView(content);
        dialog.setOnKeyListener(new Dialog.OnKeyListener() {
            @Override
            public boolean onKey(DialogInterface d, int keyCode, KeyEvent event) {
                Button button = mapping.get(keyCode);
                if (button != null) {
                    if (event.getAction() == KeyEvent.ACTION_UP) {
                        button.performClick();
                    }
                    return true; // also for ignored actions
                }
                return false;
            }
        });

        dialog.show();
    }

    private final Runnable rehideSystemUi = new Runnable() {
        @Override
        public void run() {
            if (Build.VERSION.SDK_INT >= 19 /* Android 4.4 (KITKAT) */) {
                int flags = View.SYSTEM_UI_FLAG_FULLSCREEN |
                        View.SYSTEM_UI_FLAG_HIDE_NAVIGATION |
                        View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY |
                        View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN |
                        View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION |
                        View.SYSTEM_UI_FLAG_LAYOUT_STABLE | View.INVISIBLE;

                SDLActivity.this.getWindow().getDecorView().setSystemUiVisibility(flags);
            }
        }
    };

    public void onSystemUiVisibilityChange(int visibility) {
        if (SDLActivity.mFullscreenModeActive && ((visibility & View.SYSTEM_UI_FLAG_FULLSCREEN) == 0 || (visibility & View.SYSTEM_UI_FLAG_HIDE_NAVIGATION) == 0)) {

            Handler handler = getWindow().getDecorView().getHandler();
            if (handler != null) {
                handler.removeCallbacks(rehideSystemUi); // Prevent a hide loop.
                handler.postDelayed(rehideSystemUi, 2000);
            }

        }
    }

    /**
     * This method is called by SDL using JNI.
     */
    public static boolean clipboardHasText() {
        return mClipboardHandler.clipboardHasText();
    }

    /**
     * This method is called by SDL using JNI.
     */
    public static String clipboardGetText() {
        return mClipboardHandler.clipboardGetText();
    }

    /**
     * This method is called by SDL using JNI.
     */
    public static void clipboardSetText(String string) {
        mClipboardHandler.clipboardSetText(string);
    }

    /**
     * This method is called by SDL using JNI.
     */
    public static int createCustomCursor(int[] colors, int width, int height, int hotSpotX, int hotSpotY) {
        Bitmap bitmap = Bitmap.createBitmap(colors, width, height, Bitmap.Config.ARGB_8888);
        ++mLastCursorID;

        if (Build.VERSION.SDK_INT >= 24 /* Android 7.0 (N) */) {
            try {
                mCursors.put(mLastCursorID, PointerIcon.create(bitmap, hotSpotX, hotSpotY));
            } catch (Exception e) {
                return 0;
            }
        } else {
            return 0;
        }
        return mLastCursorID;
    }

    /**
     * This method is called by SDL using JNI.
     */
    public static void destroyCustomCursor(int cursorID) {
        if (Build.VERSION.SDK_INT >= 24 /* Android 7.0 (N) */) {
            try {
                mCursors.remove(cursorID);
            } catch (Exception e) {
            }
        }
        return;
    }

    /**
     * This method is called by SDL using JNI.
     */
    public static boolean setCustomCursor(int cursorID) {

        if (Build.VERSION.SDK_INT >= 24 /* Android 7.0 (N) */) {
            try {
                mSurface.setPointerIcon(mCursors.get(cursorID));
            } catch (Exception e) {
                return false;
            }
        } else {
            return false;
        }
        return true;
    }

    /**
     * This method is called by SDL using JNI.
     */
    public static boolean setSystemCursor(int cursorID) {
        int cursor_type = 0; //PointerIcon.TYPE_NULL;
        switch (cursorID) {
        case SDL_SYSTEM_CURSOR_ARROW:
            cursor_type = 1000; //PointerIcon.TYPE_ARROW;
            break;
        case SDL_SYSTEM_CURSOR_IBEAM:
            cursor_type = 1008; //PointerIcon.TYPE_TEXT;
            break;
        case SDL_SYSTEM_CURSOR_WAIT:
            cursor_type = 1004; //PointerIcon.TYPE_WAIT;
            break;
        case SDL_SYSTEM_CURSOR_CROSSHAIR:
            cursor_type = 1007; //PointerIcon.TYPE_CROSSHAIR;
            break;
        case SDL_SYSTEM_CURSOR_WAITARROW:
            cursor_type = 1004; //PointerIcon.TYPE_WAIT;
            break;
        case SDL_SYSTEM_CURSOR_SIZENWSE:
            cursor_type = 1017; //PointerIcon.TYPE_TOP_LEFT_DIAGONAL_DOUBLE_ARROW;
            break;
        case SDL_SYSTEM_CURSOR_SIZENESW:
            cursor_type = 1016; //PointerIcon.TYPE_TOP_RIGHT_DIAGONAL_DOUBLE_ARROW;
            break;
        case SDL_SYSTEM_CURSOR_SIZEWE:
            cursor_type = 1014; //PointerIcon.TYPE_HORIZONTAL_DOUBLE_ARROW;
            break;
        case SDL_SYSTEM_CURSOR_SIZENS:
            cursor_type = 1015; //PointerIcon.TYPE_VERTICAL_DOUBLE_ARROW;
            break;
        case SDL_SYSTEM_CURSOR_SIZEALL:
            cursor_type = 1020; //PointerIcon.TYPE_GRAB;
            break;
        case SDL_SYSTEM_CURSOR_NO:
            cursor_type = 1012; //PointerIcon.TYPE_NO_DROP;
            break;
        case SDL_SYSTEM_CURSOR_HAND:
            cursor_type = 1002; //PointerIcon.TYPE_HAND;
            break;
        }
        if (Build.VERSION.SDK_INT >= 24 /* Android 7.0 (N) */) {
            try {
                mSurface.setPointerIcon(PointerIcon.getSystemIcon(SDL.getContext(), cursor_type));
            } catch (Exception e) {
                return false;
            }
        }
        return true;
    }

    /**
     * This method is called by SDL using JNI.
     */
    public static void requestPermission(String permission, int requestCode) {
        if (Build.VERSION.SDK_INT < 23 /* Android 6.0 (M) */) {
            nativePermissionResult(requestCode, true);
            return;
        }

        Activity activity = (Activity)getContext();
        if (activity.checkSelfPermission(permission) != PackageManager.PERMISSION_GRANTED) {
            activity.requestPermissions(new String[]{permission}, requestCode);
        } else {
            nativePermissionResult(requestCode, true);
        }
    }

    @Override
    public void onRequestPermissionsResult(int requestCode, String[] permissions, int[] grantResults) {
        boolean result = (grantResults.length > 0 && grantResults[0] == PackageManager.PERMISSION_GRANTED);
        nativePermissionResult(requestCode, result);
    }

    /**
     * This method is called by SDL using JNI.
     */
    public static int openURL(String url)
    {
        try {
            Intent i = new Intent(Intent.ACTION_VIEW);
            i.setData(Uri.parse(url));

            int flags = Intent.FLAG_ACTIVITY_NO_HISTORY | Intent.FLAG_ACTIVITY_MULTIPLE_TASK;
            if (Build.VERSION.SDK_INT >= 21 /* Android 5.0 (LOLLIPOP) */) {
                flags |= Intent.FLAG_ACTIVITY_NEW_DOCUMENT;
            } else {
                flags |= Intent.FLAG_ACTIVITY_CLEAR_WHEN_TASK_RESET;
            }
            i.addFlags(flags);

            mSingleton.startActivity(i);
        } catch (Exception ex) {
            return -1;
        }
        return 0;
    }

    /**
     * This method is called by SDL using JNI.
     */
    public static int showToast(String message, int duration, int gravity, int xOffset, int yOffset)
    {
        if(null == mSingleton) {
            return - 1;
        }

        try
        {
            class OneShotTask implements Runnable {
                String mMessage;
                int mDuration;
                int mGravity;
                int mXOffset;
                int mYOffset;

                OneShotTask(String message, int duration, int gravity, int xOffset, int yOffset) {
                    mMessage  = message;
                    mDuration = duration;
                    mGravity  = gravity;
                    mXOffset  = xOffset;
                    mYOffset  = yOffset;
                }

                public void run() {
                    try
                    {
                        Toast toast = Toast.makeText(mSingleton, mMessage, mDuration);
                        if (mGravity >= 0) {
                            toast.setGravity(mGravity, mXOffset, mYOffset);
                        }
                        toast.show();
                    } catch(Exception ex) {
                        Log.e(TAG, ex.getMessage());
                    }
                }
            }
            mSingleton.runOnUiThread(new OneShotTask(message, duration, gravity, xOffset, yOffset));
        } catch(Exception ex) {
            return -1;
        }
        return 0;
    }

    /** Moves one file, also across filesystem boundaries. File.renameTo()
     *  silently fails with EXDEV when source and target live on different
     *  volumes - which is exactly the migration case here: the legacy
     *  Android/data dir sits on emulated storage while the game folder
     *  may sit on a physical SD card. Copy the bytes over and let the
     *  caller delete the source only after the copy fully succeeded.
     *  \return True when the target now holds a complete copy */
    private static boolean moveFileAcrossFilesystems(java.io.File src,
                                                     java.io.File dst) {
        java.io.FileInputStream in = null;
        java.io.FileOutputStream out = null;
        boolean copyOk = false;
        try {
            in = new java.io.FileInputStream(src);
            out = new java.io.FileOutputStream(dst);
            byte[] buf = new byte[65536];
            int n;
            while ((n = in.read(buf)) > 0) {
                out.write(buf, 0, n);
            }
            out.getFD().sync();
            copyOk = (dst.length() == src.length());
        } catch (java.io.IOException e) {
            copyOk = false;
        } finally {
            if (in != null) {
                try { in.close(); } catch (java.io.IOException ignored) {}
            }
            if (out != null) {
                try { out.close(); } catch (java.io.IOException ignored) {}
            }
        }
        // A size mismatch means the copy is incomplete - drop it, or the
        // leftover stub would block every future migration attempt
        // (!moved.exists() gate) while the real save stays stuck in the
        // private dir that the uninstall will wipe.
        if (!copyOk) {
            //noinspection ResultOfMethodCallIgnored
            dst.delete();
        }
        return copyOk;
    }
}

/**
    Simple runnable to start the SDL application
*/
class SDLMain implements Runnable {
    @Override
    public void run() {
        // Runs SDL_main()
        String library = SDLActivity.mSingleton.getMainSharedObject();
        String function = SDLActivity.mSingleton.getMainFunction();
        String[] arguments = SDLActivity.mSingleton.getArguments();

        try {
            android.os.Process.setThreadPriority(android.os.Process.THREAD_PRIORITY_DISPLAY);
        } catch (Exception e) {
            Log.v("SDL", "modify thread properties failed " + e.toString());
        }

        Log.v("SDL", "Running main function " + function + " from library " + library);

        SDLActivity.nativeRunMain(library, function, arguments);

        Log.v("SDL", "Finished main function");

        if (SDLActivity.mSingleton != null && !SDLActivity.mSingleton.isFinishing()) {
            // Let's finish the Activity
            SDLActivity.mSDLThread = null;
            SDLActivity.mSingleton.finish();
        }  // else: Activity is already being destroyed

    }
}

/* This is a fake invisible editor view that receives the input and defines the
 * pan&scan region
 */
class DummyEdit extends View implements View.OnKeyListener {
    InputConnection ic;

    public DummyEdit(Context context) {
        super(context);
        setFocusableInTouchMode(true);
        setFocusable(true);
        setOnKeyListener(this);
    }

    @Override
    public boolean onCheckIsTextEditor() {
        return true;
    }

    @Override
    public boolean onKey(View v, int keyCode, KeyEvent event) {
        return SDLActivity.handleKeyEvent(v, keyCode, event, ic);
    }

    //
    @Override
    public boolean onKeyPreIme (int keyCode, KeyEvent event) {
        // As seen on StackOverflow: http://stackoverflow.com/questions/7634346/keyboard-hide-event
        // FIXME: Discussion at http://bugzilla.libsdl.org/show_bug.cgi?id=1639
        // FIXME: This is not a 100% effective solution to the problem of detecting if the keyboard is showing or not
        // FIXME: A more effective solution would be to assume our Layout to be RelativeLayout or LinearLayout
        // FIXME: And determine the keyboard presence doing this: http://stackoverflow.com/questions/2150078/how-to-check-visibility-of-software-keyboard-in-android
        // FIXME: An even more effective way would be if Android provided this out of the box, but where would the fun be in that :)
        if (event.getAction()==KeyEvent.ACTION_UP && keyCode == KeyEvent.KEYCODE_BACK) {
            if (SDLActivity.mTextEdit != null && SDLActivity.mTextEdit.getVisibility() == View.VISIBLE) {
                SDLActivity.onNativeKeyboardFocusLost();
            }
        }
        return super.onKeyPreIme(keyCode, event);
    }

    @Override
    public InputConnection onCreateInputConnection(EditorInfo outAttrs) {
        ic = new SDLInputConnection(this, true);

        outAttrs.inputType = InputType.TYPE_CLASS_TEXT |
                             InputType.TYPE_TEXT_FLAG_MULTI_LINE;
        outAttrs.imeOptions = EditorInfo.IME_FLAG_NO_EXTRACT_UI |
                              EditorInfo.IME_FLAG_NO_FULLSCREEN /* API 11 */;

        return ic;
    }
}

class SDLInputConnection extends BaseInputConnection {

    protected EditText mEditText;
    protected String mCommittedText = "";

    public SDLInputConnection(View targetView, boolean fullEditor) {
        super(targetView, fullEditor);
        mEditText = new EditText(SDL.getContext());
    }

    @Override
    public Editable getEditable() {
        return mEditText.getEditableText();
    }

    @Override
    public boolean sendKeyEvent(KeyEvent event) {
        /*
         * This used to handle the keycodes from soft keyboard (and IME-translated input from hardkeyboard)
         * However, as of Ice Cream Sandwich and later, almost all soft keyboard doesn't generate key presses
         * and so we need to generate them ourselves in commitText.  To avoid duplicates on the handful of keys
         * that still do, we empty this out.
         */

        /*
         * Return DOES still generate a key event, however.  So rather than using it as the 'click a button' key
         * as we do with physical keyboards, let's just use it to hide the keyboard.
         */

        if (event.getKeyCode() == KeyEvent.KEYCODE_ENTER) {
            if (SDLActivity.onNativeSoftReturnKey()) {
                return true;
            }
        }

        return super.sendKeyEvent(event);
    }

    @Override
    public boolean commitText(CharSequence text, int newCursorPosition) {
        if (!super.commitText(text, newCursorPosition)) {
            return false;
        }
        updateText();
        return true;
    }

    @Override
    public boolean setComposingText(CharSequence text, int newCursorPosition) {
        if (!super.setComposingText(text, newCursorPosition)) {
            return false;
        }
        updateText();
        return true;
    }

    @Override
    public boolean deleteSurroundingText(int beforeLength, int afterLength) {
        if (Build.VERSION.SDK_INT <= 29 /* Android 10.0 (Q) */) {
            // Workaround to capture backspace key. Ref: http://stackoverflow.com/questions>/14560344/android-backspace-in-webview-baseinputconnection
            // and https://bugzilla.libsdl.org/show_bug.cgi?id=2265
            if (beforeLength > 0 && afterLength == 0) {
                // backspace(s)
                while (beforeLength-- > 0) {
                    nativeGenerateScancodeForUnichar('\b');
                }
                return true;
           }
        }

        if (!super.deleteSurroundingText(beforeLength, afterLength)) {
            return false;
        }
        updateText();
        return true;
    }

    protected void updateText() {
        final Editable content = getEditable();
        if (content == null) {
            return;
        }

        String text = content.toString();
        int compareLength = Math.min(text.length(), mCommittedText.length());
        int matchLength, offset;

        /* Backspace over characters that are no longer in the string */
        for (matchLength = 0; matchLength < compareLength; ) {
            int codePoint = mCommittedText.codePointAt(matchLength);
            if (codePoint != text.codePointAt(matchLength)) {
                break;
            }
            matchLength += Character.charCount(codePoint);
        }
        /* FIXME: This doesn't handle graphemes, like '🌬️' */
        for (offset = matchLength; offset < mCommittedText.length(); ) {
            int codePoint = mCommittedText.codePointAt(offset);
            nativeGenerateScancodeForUnichar('\b');
            offset += Character.charCount(codePoint);
        }

        if (matchLength < text.length()) {
            String pendingText = text.subSequence(matchLength, text.length()).toString();
            for (offset = 0; offset < pendingText.length(); ) {
                int codePoint = pendingText.codePointAt(offset);
                if (codePoint == '\n') {
                    if (SDLActivity.onNativeSoftReturnKey()) {
                        return;
                    }
                }
                /* Higher code points don't generate simulated scancodes */
                if (codePoint < 128) {
                    nativeGenerateScancodeForUnichar((char)codePoint);
                }
                offset += Character.charCount(codePoint);
            }
            SDLInputConnection.nativeCommitText(pendingText, 0);
        }
        mCommittedText = text;
    }

    public static native void nativeCommitText(String text, int newCursorPosition);

    public static native void nativeGenerateScancodeForUnichar(char c);
}

class SDLClipboardHandler implements
    ClipboardManager.OnPrimaryClipChangedListener {

    protected ClipboardManager mClipMgr;

    SDLClipboardHandler() {
       mClipMgr = (ClipboardManager) SDL.getContext().getSystemService(Context.CLIPBOARD_SERVICE);
       mClipMgr.addPrimaryClipChangedListener(this);
    }

    public boolean clipboardHasText() {
       return mClipMgr.hasPrimaryClip();
    }

    public String clipboardGetText() {
        ClipData clip = mClipMgr.getPrimaryClip();
        if (clip != null) {
            ClipData.Item item = clip.getItemAt(0);
            if (item != null) {
                CharSequence text = item.getText();
                if (text != null) {
                    return text.toString();
                }
            }
        }
        return null;
    }

    public void clipboardSetText(String string) {
       mClipMgr.removePrimaryClipChangedListener(this);
       ClipData clip = ClipData.newPlainText(null, string);
       mClipMgr.setPrimaryClip(clip);
       mClipMgr.addPrimaryClipChangedListener(this);
    }

    @Override
    public void onPrimaryClipChanged() {
        SDLActivity.onNativeClipboardChanged();
    }
}

