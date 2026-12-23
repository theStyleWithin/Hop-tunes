// SPDX-License-Identifier: LicenseRef-REE-2.0
package io.github.thestylewithin.hoptunes;

import android.app.PendingIntent;
import android.app.PictureInPictureParams;
import android.app.RemoteAction;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.graphics.drawable.Icon;
import java.util.ArrayList;
import java.util.List;
import android.content.res.Configuration;
import android.hardware.input.InputManager;
import android.os.Build;
import android.util.Rational;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;

import org.qtproject.qt.android.bindings.QtActivity;

// The app's activity: Qt's own, plus game controllers. Android delivers a controller's buttons as key events and its
// sticks, d-pad hat and analog triggers as motion events; here they become the same plain action names the desktop
// Gamepad class uses ("left" "right" "up" "down" "a" "b" "x" "y" "lb" "rb" "lt" "rt" "start" "back") and are handed
// to C++ (Gamepad::fromJava). The events are only taken away from the rest of the app while a game is listening, so
// a controller still moves around the normal screens. A keyboard is never touched: its keys go to Qt as before.
public class HopActivity extends QtActivity {
    private static volatile boolean sListening = false;
    private static volatile HopActivity sInstance = null;
    private InputManager mInputManager;
    private final Handler mHandler = new Handler(Looper.getMainLooper());
    private String mLastReported = null;
    private boolean mResumed = false;
    // Android takes a moment to finish recognising a controller (it can announce it before its buttons are listed), and a
    // clip-on one such as the Red Magic Gravity X more than most. So the activity also looks every 300 ms while it is in
    // front, and tells the app the moment the list changes, instead of waiting only for Android's announcement.
    private final Runnable mPoll = new Runnable() {
        @Override public void run() {
            if (!mResumed) return;
            report();
            mHandler.postDelayed(this, 300);
        }
    };
    private InputManager.InputDeviceListener mListener;

    // the analog axes seen as pressed (edge detection), so a trigger or the d-pad hat makes one press, not a stream
    private boolean mLeft, mRight, mUp, mDown, mLt, mRt;

    // ---- picture in picture: a stream's video pops out into a small window over the home screen and other apps ----
    // The system owns that window (the person drags it where they like and can pinch it a little bigger or smaller); the app only
    // says "a stream is playing, it may pop out" (setPip) and is told when it has (nativePip), so it can show only the picture.
    private static volatile boolean sPipAllowed = false;
    private static int sPipW = 16, sPipH = 9;
    private static native void nativePip(boolean inPip);                       // App::setInPictureInPicture
    private static native void nativePipToggle();                              // the small window's play/pause button (App::pipToggle)
    private static native void nativePipClosed();                              // the small window was closed with its X (App::pipClosed)
    private static native void nativeLife(String what);                        // a line for the diagnostics log (settings > diagnostics)

    // what the activity is going through, written to the diagnostics log: after a crash "copy last run" then shows what happened right before it
    private static void life(String what) {
        try { nativeLife(what); } catch (Throwable ignored) { }
    }

    // called from C++: a stream is (or is no longer) playing and may pop out; w:h is the picture's shape
    public static void setPip(boolean allowed, int w, int h) {
        sPipAllowed = allowed;
        if (w > 0 && h > 0) { sPipW = w; sPipH = h; }
        final HopActivity a = sInstance;
        if (a == null) return;
        a.runOnUiThread(new Runnable() { @Override public void run() { a.applyPipParams(); } });
    }

    // the small window's own play/pause button: Android shows it on the window, a tap comes back here as a broadcast
    private static final String PIP_TOGGLE = "io.github.thestylewithin.hoptunes.PIP_TOGGLE";
    private static volatile boolean sPipPlaying = true;
    private BroadcastReceiver mPipReceiver;

    // called from C++: the stream's picture is playing / paused (the button shows pause / play)
    public static void setPipPlaying(boolean playing) {
        sPipPlaying = playing;
        final HopActivity a = sInstance;
        if (a == null) return;
        a.runOnUiThread(new Runnable() { @Override public void run() { a.applyPipParams(); } });
    }

    // called from C++: sound is playing (music, or a stream) or has stopped: keeps the app alive in the background while it plays
    // The service is started at once, but only stopped after the sound has been off for a while, and never within seconds of being started: Android
    // crashes an app that stops a service right after startForegroundService() (it must reach startForeground() first), and a picture that is rebuilt
    // (turning the phone) makes the sound flicker off and on.
    private static boolean sServiceStarted = false;
    private static long sServiceStartedAt = 0;
    private final Runnable mStopService = new Runnable() {
        @Override public void run() {
            final long since = android.os.SystemClock.elapsedRealtime() - sServiceStartedAt;
            if (since < 8000) { mHandler.postDelayed(this, 8000 - since); return; }
            try { stopService(new Intent(HopActivity.this, HopPlaybackService.class)); sServiceStarted = false; life("android: playback service stopped"); }
            catch (Throwable t) { life("android: playback service stop refused: " + t); }
        }
    };
    public static void setPlaybackService(final boolean on) {
        final HopActivity a = sInstance;
        if (a == null) return;
        a.runOnUiThread(new Runnable() { @Override public void run() {
            try {
                a.mHandler.removeCallbacks(a.mStopService);
                if (on) {
                    if (!sServiceStarted) {
                        final Intent i = new Intent(a, HopPlaybackService.class);
                        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) a.startForegroundService(i); else a.startService(i);
                        sServiceStarted = true;
                        sServiceStartedAt = android.os.SystemClock.elapsedRealtime();
                        life("android: playback service started");
                    }
                } else if (sServiceStarted) a.mHandler.postDelayed(a.mStopService, 6000);
            } catch (Throwable t) { life("android: playback service " + (on ? "start" : "stop") + " refused: " + t); }
        } });
    }

    // called from C++: pop out now (the "pop out" button); false when this Android cannot
    public static boolean enterPipNow() {
        final HopActivity a = sInstance;
        if (a == null || Build.VERSION.SDK_INT < Build.VERSION_CODES.O || !sPipAllowed) return false;
        a.runOnUiThread(new Runnable() { @Override public void run() { a.enterPip(); } });
        return true;
    }

    public static boolean pipSupported() { return Build.VERSION.SDK_INT >= Build.VERSION_CODES.O; }

    private PictureInPictureParams pipParams() {
        PictureInPictureParams.Builder b = new PictureInPictureParams.Builder().setAspectRatio(new Rational(sPipW, sPipH));
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) b.setAutoEnterEnabled(sPipAllowed);   // Android 12+: the home gesture pops it out smoothly
        try {
            final int icon = getResources().getIdentifier(sPipPlaying ? "ic_pip_pause" : "ic_pip_play", "drawable", getPackageName());
            if (icon != 0) {
                final PendingIntent tap = PendingIntent.getBroadcast(this, 0, new Intent(PIP_TOGGLE).setPackage(getPackageName()), PendingIntent.FLAG_IMMUTABLE | PendingIntent.FLAG_UPDATE_CURRENT);
                final String label = sPipPlaying ? "pause" : "play";
                final List<RemoteAction> actions = new ArrayList<RemoteAction>();
                actions.add(new RemoteAction(Icon.createWithResource(this, icon), label, label, tap));
                b.setActions(actions);
            }
        } catch (Throwable ignored) { }
        return b.build();
    }

    private void applyPipParams() {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.O) return;
        try { setPictureInPictureParams(pipParams()); } catch (Throwable ignored) { }
    }

    private void enterPip() {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.O || !sPipAllowed) return;
        try { enterPictureInPictureMode(pipParams()); } catch (Throwable ignored) { }
    }

    @Override
    protected void onUserLeaveHint() {      // the home button or an app switch: pop the stream out instead of letting it go
        super.onUserLeaveHint();
        if (sPipAllowed && Build.VERSION.SDK_INT >= Build.VERSION_CODES.O && Build.VERSION.SDK_INT < Build.VERSION_CODES.S) enterPip();
    }

    @Override
    public void onPictureInPictureModeChanged(boolean isInPictureInPictureMode, Configuration newConfig) {
        super.onPictureInPictureModeChanged(isInPictureInPictureMode, newConfig);
        life("android: picture in picture " + (isInPictureInPictureMode ? "on" : "off"));
        try { nativePip(isInPictureInPictureMode); } catch (Throwable ignored) { }
    }

    @Override
    protected void onStart() { life("android: onStart"); super.onStart(); }

    // Closing the small window with its X stops the activity while it is still "in picture in picture": the stream is told to let go
    // (App::pipClosed) before the window's surface goes, instead of the video being torn down under the stopping window.
    @Override
    protected void onStop() {
        final boolean closedSmallWindow = Build.VERSION.SDK_INT >= Build.VERSION_CODES.O && isInPictureInPictureMode();
        life("android: onStop" + (closedSmallWindow ? " (the small window was closed)" : ""));
        if (closedSmallWindow) { try { nativePipClosed(); } catch (Throwable ignored) { } }
        super.onStop();
    }

    @Override
    public void onTrimMemory(int level) { life("android: onTrimMemory " + level); super.onTrimMemory(level); }

    @Override
    public void onLowMemory() { life("android: onLowMemory"); super.onLowMemory(); }

    private static native void nativeAction(String action, boolean down);   // Gamepad::fromJava
    private static native void nativeRaw(String text);                      // for the diagnostics page
    private static native void nativeDevice(String name);                   // "" = none connected

    // called from C++ (Gamepad::setListening)
    public static void setListening(boolean on) { sListening = on; }

    // called from C++: the name of the first game controller that is connected, or ""
    public static String controllerName() {
        for (int id : InputDevice.getDeviceIds()) {
            InputDevice d = InputDevice.getDevice(id);
            if (d != null && isController(d)) return d.getName();
        }
        return "";
    }

    private static boolean isController(InputDevice d) {
        final int s = d.getSources();
        return !d.isVirtual() && ((s & InputDevice.SOURCE_GAMEPAD) == InputDevice.SOURCE_GAMEPAD
                || (s & InputDevice.SOURCE_JOYSTICK) == InputDevice.SOURCE_JOYSTICK);
    }

    private static boolean fromController(int source) {
        return (source & InputDevice.SOURCE_GAMEPAD) == InputDevice.SOURCE_GAMEPAD
                || (source & InputDevice.SOURCE_JOYSTICK) == InputDevice.SOURCE_JOYSTICK
                || (source & InputDevice.SOURCE_DPAD) == InputDevice.SOURCE_DPAD;
    }

    private static String actionFor(int keyCode) {
        switch (keyCode) {
            case KeyEvent.KEYCODE_DPAD_LEFT:  return "left";
            case KeyEvent.KEYCODE_DPAD_RIGHT: return "right";
            case KeyEvent.KEYCODE_DPAD_UP:    return "up";
            case KeyEvent.KEYCODE_DPAD_DOWN:  return "down";
            case KeyEvent.KEYCODE_BUTTON_A:   return "a";
            case KeyEvent.KEYCODE_BUTTON_B:   return "b";
            case KeyEvent.KEYCODE_BUTTON_X:   return "x";
            case KeyEvent.KEYCODE_BUTTON_Y:   return "y";
            case KeyEvent.KEYCODE_BUTTON_L1:  return "lb";
            case KeyEvent.KEYCODE_BUTTON_R1:  return "rb";
            case KeyEvent.KEYCODE_BUTTON_L2:  return "lt";
            case KeyEvent.KEYCODE_BUTTON_R2:  return "rt";
            case KeyEvent.KEYCODE_BUTTON_START:  return "start";
            case KeyEvent.KEYCODE_BUTTON_SELECT: return "back";
            default: return null;
        }
    }

    @Override
    public void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        sInstance = this;
        life("android: onCreate");
        mPipReceiver = new BroadcastReceiver() {
            @Override public void onReceive(Context c, Intent i) { try { nativePipToggle(); } catch (Throwable ignored) { } }
        };
        final IntentFilter pipFilter = new IntentFilter(PIP_TOGGLE);
        if (Build.VERSION.SDK_INT >= 33) registerReceiver(mPipReceiver, pipFilter, 4 /* RECEIVER_NOT_EXPORTED */);
        else registerReceiver(mPipReceiver, pipFilter);
        final Thread.UncaughtExceptionHandler previous = Thread.getDefaultUncaughtExceptionHandler();
        Thread.setDefaultUncaughtExceptionHandler(new Thread.UncaughtExceptionHandler() {   // a Java crash leaves its reason in the log
            @Override public void uncaughtException(Thread t, Throwable e) {
                life("android: crash in thread " + t.getName() + ": " + e);
                if (previous != null) previous.uncaughtException(t, e);
            }
        });
        mInputManager = (InputManager) getSystemService(INPUT_SERVICE);
        if (mInputManager != null) {
            mListener = new InputManager.InputDeviceListener() {
                @Override public void onInputDeviceAdded(int id) { report(); }
                @Override public void onInputDeviceRemoved(int id) { report(); }
                @Override public void onInputDeviceChanged(int id) { report(); }
            };
            mInputManager.registerInputDeviceListener(mListener, null);
        }
        report();
    }

    @Override
    public void onDestroy() {
        life("android: onDestroy");
        if (mPipReceiver != null) { try { unregisterReceiver(mPipReceiver); } catch (Throwable ignored) { } mPipReceiver = null; }
        if (mInputManager != null && mListener != null) mInputManager.unregisterInputDeviceListener(mListener);
        if (sInstance == this) sInstance = null;
        super.onDestroy();
    }

    private void report() {
        final String name = controllerName();
        if (name.equals(mLastReported)) return;          // nothing new
        mLastReported = name;
        try { nativeDevice(name); } catch (UnsatisfiedLinkError e) { mLastReported = null; /* native side not ready yet: try again */ }
    }

    @Override
    protected void onResume() {
        life("android: onResume");
        super.onResume();
        mResumed = true;
        report();
        mHandler.removeCallbacks(mPoll);
        mHandler.postDelayed(mPoll, 300);
    }

    @Override
    protected void onPause() {
        life("android: onPause");
        mResumed = false;
        mHandler.removeCallbacks(mPoll);
        super.onPause();
    }

    private static void send(String action, boolean down, String raw) {
        try { nativeRaw(raw); nativeAction(action, down); } catch (UnsatisfiedLinkError e) { /* not ready */ }
    }

    @Override
    public boolean dispatchKeyEvent(KeyEvent e) {
        if (fromController(e.getSource())) {
            final String action = actionFor(e.getKeyCode());
            if (action != null) {
                final boolean down = e.getAction() == KeyEvent.ACTION_DOWN;
                if (!(down && e.getRepeatCount() > 0)) {   // the C++ side makes its own auto-repeat
                    send(action, down, (down ? "down " : "up ") + KeyEvent.keyCodeToString(e.getKeyCode()) + " -> " + action);
                }
                if (sListening) return true;                // a game is listening: the rest of the app does not see it
            }
        }
        return super.dispatchKeyEvent(e);
    }

    @Override
    public boolean dispatchGenericMotionEvent(MotionEvent e) {
        if (fromController(e.getSource()) && e.getAction() == MotionEvent.ACTION_MOVE) {
            final float hx = e.getAxisValue(MotionEvent.AXIS_HAT_X), hy = e.getAxisValue(MotionEvent.AXIS_HAT_Y);
            final float sx = e.getAxisValue(MotionEvent.AXIS_X), sy = e.getAxisValue(MotionEvent.AXIS_Y);
            final float lt = Math.max(e.getAxisValue(MotionEvent.AXIS_LTRIGGER), e.getAxisValue(MotionEvent.AXIS_BRAKE));
            final float rt = Math.max(e.getAxisValue(MotionEvent.AXIS_RTRIGGER), e.getAxisValue(MotionEvent.AXIS_GAS));
            final boolean left = hx < -0.5f || sx < -0.6f, right = hx > 0.5f || sx > 0.6f;
            final boolean up = hy < -0.5f || sy < -0.6f, down = hy > 0.5f || sy > 0.6f;
            final boolean ltd = lt > 0.5f, rtd = rt > 0.5f;
            if (left != mLeft)   { mLeft = left;   send("left", left, "axis left " + (left ? "on" : "off")); }
            if (right != mRight) { mRight = right; send("right", right, "axis right " + (right ? "on" : "off")); }
            if (up != mUp)       { mUp = up;       send("up", up, "axis up " + (up ? "on" : "off")); }
            if (down != mDown)   { mDown = down;   send("down", down, "axis down " + (down ? "on" : "off")); }
            if (ltd != mLt)      { mLt = ltd;      send("lt", ltd, "axis L2 " + (ltd ? "on" : "off")); }
            if (rtd != mRt)      { mRt = rtd;      send("rt", rtd, "axis R2 " + (rtd ? "on" : "off")); }
            if (sListening) return true;
        }
        return super.dispatchGenericMotionEvent(e);
    }

    // ---- the game shelf: the games installed on this phone (called from C++, App::refreshAndroidGames) ----
    // Only apps with a launcher icon are looked at (that is the visibility Android 11 and newer gives without the broad "see every app" permission),
    // and of those only the ones Android itself marks as games. Nothing leaves the phone. Each game's icon is drawn to a small PNG in `iconDir`
    // so the shelf can show it as the cover. Returns a JSON array: [{"package","label","installer","icon"}].
    public static String installedGames(String iconDir) {
        final org.json.JSONArray out = new org.json.JSONArray();
        try {
            final HopActivity a = sInstance;
            if (a == null) return "[]";
            final android.content.pm.PackageManager pm = a.getPackageManager();
            final Intent launcher = new Intent(Intent.ACTION_MAIN).addCategory(Intent.CATEGORY_LAUNCHER);
            final List<android.content.pm.ResolveInfo> apps = pm.queryIntentActivities(launcher, 0);
            final java.io.File dir = new java.io.File(iconDir);
            dir.mkdirs();
            final java.util.HashSet<String> seen = new java.util.HashSet<String>();
            for (android.content.pm.ResolveInfo ri : apps) {
                if (out.length() >= 2000) break;
                final android.content.pm.ApplicationInfo ai = ri.activityInfo.applicationInfo;
                final String pkg = ai.packageName;
                if (pkg == null || pkg.equals(a.getPackageName()) || !seen.add(pkg)) continue;
                boolean game = false;
                if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) game = ai.category == android.content.pm.ApplicationInfo.CATEGORY_GAME;
                if (!game) game = (ai.flags & android.content.pm.ApplicationInfo.FLAG_IS_GAME) != 0;   // older apps say it this way
                if (!game) continue;
                String installer = "";
                try {
                    if (Build.VERSION.SDK_INT >= 30) { final String s = pm.getInstallSourceInfo(pkg).getInstallingPackageName(); if (s != null) installer = s; }
                    else { final String s = pm.getInstallerPackageName(pkg); if (s != null) installer = s; }
                } catch (Throwable t) { }
                String iconPath = "";
                try {
                    final java.io.File f = new java.io.File(dir, pkg + ".png");
                    final long updated = pm.getPackageInfo(pkg, 0).lastUpdateTime;
                    if (!f.exists() || f.lastModified() < updated) {
                        final android.graphics.drawable.Drawable d = ri.loadIcon(pm);
                        final int sz = 192;
                        final android.graphics.Bitmap bmp = android.graphics.Bitmap.createBitmap(sz, sz, android.graphics.Bitmap.Config.ARGB_8888);
                        final android.graphics.Canvas cv = new android.graphics.Canvas(bmp);
                        d.setBounds(0, 0, sz, sz);
                        d.draw(cv);
                        final java.io.FileOutputStream os = new java.io.FileOutputStream(f);
                        try { bmp.compress(android.graphics.Bitmap.CompressFormat.PNG, 100, os); } finally { os.close(); }
                        bmp.recycle();
                    }
                    iconPath = f.getAbsolutePath();
                } catch (Throwable t) { }
                final org.json.JSONObject o = new org.json.JSONObject();
                o.put("package", pkg);
                o.put("label", String.valueOf(ri.loadLabel(pm)));
                o.put("installer", installer);
                o.put("icon", iconPath);
                out.put(o);
            }
        } catch (Throwable t) { life("android: listing installed games failed: " + t); }
        return out.toString();
    }
}
