package org.pre2.definitive;

import android.content.pm.ActivityInfo;
import android.media.AudioManager;
import android.media.MediaScannerConnection;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import android.util.Log;
import android.view.KeyEvent;
import android.view.View;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.window.OnBackInvokedCallback;
import android.window.OnBackInvokedDispatcher;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;

import org.libsdl.app.SDLActivity;

/**
 * Android host for Prehistorik 2 Definitive (libmain.so, the "pre2" target).
 *
 * The native side looks for the original game files in
 * {@code <external files dir>/gamedata}
 * ({@code Android/data/<package>/files/gamedata}, visible over USB/MTP and to
 * {@code adb push}) and, before that, in the app's internal preference folder
 * ({@code <internal files dir>/gamedata}). This activity creates the external
 * folder with a hint file so that it shows up. The APK carries no game data.
 */
public final class Pre2Activity extends SDLActivity {
    private static final String TAG = "Pre2";
    private static final long BACK_HOLD_MS = 120L;

    private final Handler inputHandler = new Handler(Looper.getMainLooper());
    private Runnable unregisterBack;

    // Keep the callback class itself out of activity initialization on API 21-32.
    @android.annotation.TargetApi(Build.VERSION_CODES.TIRAMISU)
    private static final class PredictiveBack {
        static Runnable register(Pre2Activity activity) {
            OnBackInvokedDispatcher dispatcher = activity.getOnBackInvokedDispatcher();
            OnBackInvokedCallback callback = activity::forwardBack;
            dispatcher.registerOnBackInvokedCallback(
                OnBackInvokedDispatcher.PRIORITY_DEFAULT, callback);
            return () -> dispatcher.unregisterOnBackInvokedCallback(callback);
        }
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        prepareGameDataFolder();
        super.onCreate(savedInstanceState);
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
            unregisterBack = PredictiveBack.register(this);
        }
        hideSystemBars();
    }

    @Override
    protected String[] getArguments() {
        // SDL has loaded its libraries but hasn't opened playback yet. Its
        // default rate can differ from the low-latency output on Android.
        AudioManager audio = (AudioManager) getSystemService(AUDIO_SERVICE);
        if (audio != null) {
            String rate = audio.getProperty(AudioManager.PROPERTY_OUTPUT_SAMPLE_RATE);
            if (rate != null) nativeSetenv("SDL_AUDIO_FREQUENCY", rate);
        }
        return super.getArguments();
    }

    @Override
    protected String[] getLibraries() {
        return new String[] {"SDL3", "main"};
    }

    // SDL asks the host to follow unrestricted device rotation after it
    // creates the window. The game's picture is 4:3 and is shown in landscape:
    // keep the manifest's policy authoritative.
    @Override
    public void setRequestedOrientation(int requestedOrientation) {
        super.setRequestedOrientation(
            ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE);
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus) {
            hideSystemBars();
        }
    }

    @Override
    @SuppressWarnings("deprecation")
    public void onBackPressed() {
        forwardBack();
    }

    @Override
    protected void onDestroy() {
        if (unregisterBack != null) unregisterBack.run();
        super.onDestroy();
    }

    // ------------------------------------------------------------ game data

    /** Android/data/<package>/files/gamedata, created so it shows up over MTP. */
    private void prepareGameDataFolder() {
        final File root = getExternalFilesDir(null);
        if (root == null) {
            Log.w(TAG, "no external storage");
            return;
        }
        final File folder = new File(root, "gamedata");
        if (!folder.isDirectory() && !folder.mkdirs()) {
            Log.w(TAG, "could not create " + folder);
            return;
        }
        final File hint = new File(folder, "PUT_GAME_FILES_HERE.txt");
        if (hint.exists()) {
            return;
        }
        try (OutputStream out = new FileOutputStream(hint)) {
            out.write((
                "Copy the original Prehistorik 2 game files (*.SQZ and *.TRK, "
                + "the list is in docs/release/PUT_GAME_FILES_HERE.txt of the "
                + "source repository) into this folder, then restart "
                + "Prehistorik 2 Definitive.\n").getBytes(StandardCharsets.UTF_8));
        } catch (IOException e) {
            Log.w(TAG, "could not write " + hint, e);
        }
        // Make the new folder visible to MTP clients without a reboot.
        MediaScannerConnection.scanFile(
            this, new String[] {hint.getAbsolutePath()}, null, null);
    }

    // ---------------------------------------------------------------- input

    private void forwardBack() {
        // Predictive back (Android 13+) no longer sends KEYCODE_BACK to the
        // view: hand it to SDL ourselves. The program traps Back
        // (SDL_HINT_ANDROID_TRAP_BACK_BUTTON) and opens its pause dialog.
        sendKeyPress(KeyEvent.KEYCODE_BACK, BACK_HOLD_MS);
    }

    private void sendKeyPress(int keyCode, long holdMillis) {
        dispatchSyntheticKey(keyCode, KeyEvent.ACTION_DOWN);
        inputHandler.postDelayed(
            () -> dispatchSyntheticKey(keyCode, KeyEvent.ACTION_UP), holdMillis);
    }

    private void dispatchSyntheticKey(int keyCode, int action) {
        final long now = SystemClock.uptimeMillis();
        final KeyEvent event = new KeyEvent(now, now, action, keyCode, 0);
        if (mSurface != null) {
            // Feed the SDL-owned surface directly: same native keyboard path
            // as a physical keyboard, even with no focused child view.
            mSurface.onKey(mSurface, keyCode, event);
        } else {
            super.dispatchKeyEvent(event);
        }
    }

    @SuppressWarnings("deprecation")
    private void hideSystemBars() {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            getWindow().setDecorFitsSystemWindows(false);
            final WindowInsetsController controller =
                getWindow().getInsetsController();
            if (controller != null) {
                controller.hide(
                    WindowInsets.Type.statusBars() |
                    WindowInsets.Type.navigationBars());
                controller.setSystemBarsBehavior(
                    WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
            }
            return;
        }
        getWindow().getDecorView().setSystemUiVisibility(
            View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY |
            View.SYSTEM_UI_FLAG_FULLSCREEN |
            View.SYSTEM_UI_FLAG_HIDE_NAVIGATION |
            View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN |
            View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION |
            View.SYSTEM_UI_FLAG_LAYOUT_STABLE);
    }
}
