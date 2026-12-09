package org.skynet.app;

import android.Manifest;
import android.app.Activity;
import android.app.AlertDialog;
import android.content.ActivityNotFoundException;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.content.pm.ShortcutInfo;
import android.content.pm.ShortcutManager;
import android.net.Uri;
import android.os.Build;
import android.os.Environment;
import android.provider.Settings;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowManager;
import android.widget.ProgressBar;
import android.widget.TextView;
import java.util.Collections;
import java.util.HashSet;
import java.util.Set;
import java.util.concurrent.CountDownLatch;
import net.skynetport.skynet.BuildConfig;
import net.skynetport.skynet.R;

/**
 * The start-up setup's Android side (src/app/android_setup.cpp calls it
 * through JNI from SDL's main thread): dialogs on the UI thread, waited for;
 * All files access; the launcher's Setup shortcut. Port of the C# app's
 * Dialogs, AllFilesAccess and SetupActivity.
 *
 *   ┌──────────────────────────────────────────┐
 *   │ ─ ─ ─ ─ ─ ─ ─  ┌──────────────────────┐  │
 *   │   ╭──────╮     │ Title                │  │
 *   │   │ icon │     │ message              │  │
 *   │   ╰──────╯     │      Secondary [Main]│  │
 *   │    SKYNET      └──────────────────────┘  │
 *   └──────────────────────────────────────────┘
 */
public final class SetupUi {
    /** The All files access screen's request code ("SA"). */
    static final int SETTINGS_REQUEST = 0x5341;
    /** The storage permission's request code ("SP"). */
    static final int PERMISSION_REQUEST = 0x5350;
    /** The launcher icon's long-press Setup opens the setup menu. */
    static final String SETUP_EXTRA = "setup";

    /** FolderAccess in src/storage/storage_choice.h. */
    private static final int GRANTED = 0;
    private static final int ASKABLE = 1;
    private static final int UNAVAILABLE = 2;
    private static final int YES = 0;
    private static final int NO = 1;
    private static final int LEFT = -1;
    private static final String SHORTCUT = "setup";
    private static final String PACKAGE_SCHEME = "package:";
    /** The dialogs' width and right margin, fractions of the screen's width. */
    private static final float DIALOG_WIDTH = 0.6f;
    private static final float DIALOG_MARGIN = 0.025f;
    private static final String[] PERMISSIONS = {
        Manifest.permission.READ_EXTERNAL_STORAGE, Manifest.permission.WRITE_EXTERNAL_STORAGE};

    /** How long a switch turned on may take to reach the app once it is back. */
    private static final int GRANT_POLLS = 20;
    private static final long GRANT_POLL_MS = 100;

    private static volatile CountDownLatch accessAnswered;
    /** Dialogs waited for: answered with their fallback when the activity goes. */
    private static final Set<Waited> waiting = Collections.synchronizedSet(new HashSet<>());
    /** The settings screen is up: the activity's next resume is the user back. */
    private static volatile boolean inSettings;
    private static AlertDialog progress;
    private static Backdrop backdrop;

    private SetupUi() {
    }

    /**
     * One answer, set on the UI thread, waited for on the caller's. Cut short
     * (interrupted, the activity gone) it is the fallback: No, Leave.
     */
    private static final class Waited {
        private final CountDownLatch done = new CountDownLatch(1);
        private volatile int value;

        Waited(int fallback) {
            value = fallback;
            waiting.add(this);
        }

        void set(int answer) {
            value = answer;
            done.countDown();
        }

        void cancel() {
            done.countDown();
        }

        int await() {
            try {
                done.await();
            } catch (InterruptedException interrupted) {
                Thread.currentThread().interrupt();
            } finally {
                waiting.remove(this);
            }
            return value;
        }
    }

    /** The activity goes (SkyNetActivity.onDestroy): nothing waits for it. */
    static void release() {
        synchronized (waiting) {
            for (Waited answer : waiting) {
                answer.cancel();
            }
        }
        CountDownLatch access = accessAnswered;
        if (access != null) {
            access.countDown();
        }
        progress = null;
        backdrop = null;
    }

    /** A message with two buttons: 0 the first, 1 the second. */
    public static int ask(Activity activity, String title, String text, String yes, String no) {
        Waited answer = new Waited(NO);
        activity.runOnUiThread(() -> present(activity, builder(activity, title)
            .setMessage(text)
            .setPositiveButton(yes, (d, w) -> answer.set(YES))
            .setNegativeButton(no, (d, w) -> answer.set(NO))));
        return answer.await();
    }

    /** A message with an OK button; returns once it is tapped. */
    public static void tell(Activity activity, String title, String text) {
        Waited closed = new Waited(YES);
        activity.runOnUiThread(() -> present(activity, builder(activity, title)
            .setMessage(text)
            .setPositiveButton("OK", (d, w) -> closed.set(YES))));
        closed.await();
    }

    /** A list and a button to leave: the index tapped, or -1 for the button. */
    public static int choose(Activity activity, String title, String[] items, String leave) {
        Waited answer = new Waited(LEFT);
        activity.runOnUiThread(() -> present(activity, builder(activity, title)
            .setItems(items, (d, which) -> answer.set(which))
            .setNegativeButton(leave, (d, w) -> answer.set(LEFT))));
        return answer.await();
    }

    /** Shows or updates the progress: "MAP.210", 120 of 401; total 0 unknown. */
    public static void progress(Activity activity, String title, String what, int done, int total) {
        activity.runOnUiThread(() -> {
            if (progress == null) {
                View view = activity.getLayoutInflater().inflate(R.layout.progress, null);
                progress = present(activity, builder(activity, title).setView(view));
            }
            progress.setTitle(title);
            ((TextView) progress.findViewById(R.id.progress_label)).setText(what);
            TextView count = progress.findViewById(R.id.progress_count);
            ProgressBar bar = progress.findViewById(R.id.progress_bar);
            if (total <= 0) {
                count.setText(done > 0 ? done + " files" : "");
                bar.setIndeterminate(true);
                return;
            }
            count.setText(done + " of " + total);
            bar.setIndeterminate(false);
            bar.setMax(total);
            bar.setProgress(done);
        });
    }

    public static void progressDone(Activity activity) {
        activity.runOnUiThread(() -> {
            if (progress != null) {
                progress.dismiss();
                progress = null;
            }
        });
    }

    /** The setup ends: the backdrop goes, the game's surface shows. */
    public static void finish(Activity activity) {
        activity.runOnUiThread(() -> {
            if (backdrop != null) {
                ((ViewGroup) backdrop.getParent()).removeView(backdrop);
                backdrop = null;
            }
        });
    }

    /** Started from the launcher's Setup shortcut. */
    public static boolean menuAsked(Activity activity) {
        Intent intent = activity.getIntent();
        return intent != null && intent.getBooleanExtra(SETUP_EXTRA, false);
    }

    /** The launcher icon's long-press Setup: the setup menu. */
    static void addShortcut(Activity activity) {
        try {
            ShortcutManager manager = activity.getSystemService(ShortcutManager.class);
            if (manager == null) {
                return;
            }
            Intent intent = new Intent(activity, SkyNetActivity.class)
                .setAction(Intent.ACTION_MAIN).putExtra(SETUP_EXTRA, true);
            ShortcutInfo shortcut = new ShortcutInfo.Builder(activity, SHORTCUT)
                .setShortLabel("Setup").setLongLabel("Game folder and mods")
                .setIntent(intent).build();
            manager.setDynamicShortcuts(Collections.singletonList(shortcut));
        } catch (RuntimeException failure) {
            // No shortcut: the setup menu only shows when the data is gone.
        }
    }

    /**
     * Access to shared storage by path: All files access from Android 11,
     * the storage permission before. A store build never asks.
     */
    public static int access(Activity activity) {
        if (BuildConfig.STORE_BUILD) {
            return UNAVAILABLE;
        }
        return granted(activity) ? GRANTED : ASKABLE;
    }

    /** Asks for the access; whether it is granted once the user is back. */
    public static boolean requestAccess(Activity activity) {
        if (access(activity) != ASKABLE) {
            return access(activity) == GRANTED;
        }

        CountDownLatch answered = new CountDownLatch(1);
        accessAnswered = answered;
        activity.runOnUiThread(() -> askAccess(activity));
        try {
            answered.await();

            // The switch may reach the app a moment after it is back: never
            // ask again for what the user just granted.
            for (int i = 0; i < GRANT_POLLS && !granted(activity); i++) {
                Thread.sleep(GRANT_POLL_MS);
            }
        } catch (InterruptedException interrupted) {
            Thread.currentThread().interrupt();
        }
        return granted(activity);
    }

    /** The storage permission was answered (SkyNetActivity, Android 10 and older). */
    static void answered(int request) {
        if (request == PERMISSION_REQUEST && accessAnswered != null) {
            accessAnswered.countDown();
        }
    }

    /**
     * The activity is back in front (SkyNetActivity.onResume): the user left
     * the settings screen. Its activity result is no sign: some phones
     * answer at once, before the user touched the switch.
     */
    static void resumed() {
        if (!inSettings || accessAnswered == null) {
            return;
        }
        inSettings = false;
        accessAnswered.countDown();
    }

    private static boolean granted(Activity activity) {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            return Environment.isExternalStorageManager();
        }
        for (String permission : PERMISSIONS) {
            if (activity.checkSelfPermission(permission) != PackageManager.PERMISSION_GRANTED) {
                return false;
            }
        }
        return true;
    }

    // The app's All files access switch; some devices only have the list of apps.
    private static void askAccess(Activity activity) {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.R) {
            activity.requestPermissions(PERMISSIONS, PERMISSION_REQUEST);
            return;
        }
        inSettings = true;
        try {
            Uri app = Uri.parse(PACKAGE_SCHEME + activity.getPackageName());
            activity.startActivityForResult(
                new Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION, app), SETTINGS_REQUEST);
        } catch (ActivityNotFoundException missing) {
            try {
                activity.startActivityForResult(
                    new Intent(Settings.ACTION_MANAGE_ALL_FILES_ACCESS_PERMISSION), SETTINGS_REQUEST);
            } catch (ActivityNotFoundException none) {
                inSettings = false;
                accessAnswered.countDown();
            }
        }
    }

    private static AlertDialog.Builder builder(Activity activity, String title) {
        return new AlertDialog.Builder(activity, R.style.SkyNetDialog)
            .setTitle(title)
            .setCancelable(false);
    }

    // On the backdrop (added with the first dialog: a normal start shows none),
    // right of the icon, undimmed.
    private static AlertDialog present(Activity activity, AlertDialog.Builder builder) {
        if (backdrop == null) {
            backdrop = new Backdrop(activity);
            SkyNetActivity.layout().addView(backdrop, new ViewGroup.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
        }

        AlertDialog dialog = builder.show();
        if (dialog.getWindow() == null) {
            return dialog;
        }

        // The screen's long side: the game turns to landscape, and the first
        // dialog may come before the turn (a portrait width: a narrow dialog).
        android.util.DisplayMetrics screen = activity.getResources().getDisplayMetrics();
        int width = Math.max(activity.getWindow().getDecorView().getWidth(),
            Math.max(screen.widthPixels, screen.heightPixels));
        dialog.getWindow().clearFlags(WindowManager.LayoutParams.FLAG_DIM_BEHIND);
        dialog.getWindow().setGravity(Gravity.END | Gravity.CENTER_VERTICAL);
        WindowManager.LayoutParams attributes = dialog.getWindow().getAttributes();
        attributes.x = (int) (width * DIALOG_MARGIN);
        dialog.getWindow().setAttributes(attributes);
        dialog.getWindow().setLayout((int) (width * DIALOG_WIDTH), ViewGroup.LayoutParams.WRAP_CONTENT);
        return dialog;
    }
}
