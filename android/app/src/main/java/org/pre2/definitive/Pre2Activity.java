package org.pre2.definitive;

import android.app.Activity;
import android.content.ActivityNotFoundException;
import android.content.Intent;
import android.graphics.Color;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.provider.DocumentsContract;
import android.util.Log;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.ScrollView;
import android.widget.TextView;

import java.io.File;
import java.io.IOException;
import java.util.concurrent.atomic.AtomicBoolean;

/**
 * The app's entry. With the game files in place it goes straight to the game ({@link GameActivity}).
 * Without them, or when the game could not use them, it asks for a ZIP file or a folder with them
 * and copies them in ({@link GameFiles}). The APK carries no game data.
 */
public final class Pre2Activity extends Activity {
    private static final String TAG = "Pre2";
    private static final int PICK_ZIP = 1;
    private static final int PICK_FOLDER = 2;
    private static final int MAX_PROBLEM_LINES = 6;

    private final AtomicBoolean cancelled = new AtomicBoolean();
    private boolean busy;
    private boolean problemShown;
    private Button zipButton;
    private Button folderButton;
    private ProgressBar bar;
    private TextView status;

    private interface Import {
        void run() throws IOException;
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        final String problem = GameFiles.takeProblem(this);
        if (problem == null && GameFiles.present(this)) {
            startGame();
            return;
        }
        // For those who copy the files by hand (android/README.md).
        final File external = GameFiles.externalFolder(this);
        if (external != null && !external.isDirectory() && !external.mkdirs()) Log.w(TAG, "could not create " + external);
        setContentView(createView());
        if (problem != null) {
            problemShown = true;
            showStatus("The game could not use its files. Please choose them again.\n\n" + shortened(problem), true);
        }
    }

    @Override
    protected void onResume() {
        super.onResume();
        // The files may have been copied by hand meanwhile.
        if (!isFinishing() && !busy && !problemShown && GameFiles.present(this)) startGame();
    }

    @Override
    protected void onDestroy() {
        cancelled.set(true);
        super.onDestroy();
    }

    // One line for each file; more than a few would push the buttons off the screen.
    private static String shortened(String problem) {
        final String[] lines = problem.split("\n");
        final StringBuilder text = new StringBuilder();
        for (int i = 0; i < lines.length && i < MAX_PROBLEM_LINES; ++i) text.append(lines[i].trim()).append('\n');
        if (lines.length > MAX_PROBLEM_LINES) text.append("and ").append(lines.length - MAX_PROBLEM_LINES).append(" more");
        return text.toString().trim();
    }

    private void startGame() {
        startActivity(new Intent(this, GameActivity.class).addFlags(Intent.FLAG_ACTIVITY_NO_ANIMATION));
        finishAndRemoveTask();
    }

    // ------------------------------------------------------------------ choose

    private void pick(String action, int request) {
        final Intent intent = new Intent(action);
        if (request == PICK_ZIP) {
            // Any type: file managers and cloud drives disagree on what a ZIP file is called.
            intent.addCategory(Intent.CATEGORY_OPENABLE).setType("*/*");
        }
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            // Begin in Download, where the files most likely are; a picker that knows better may not.
            intent.putExtra(DocumentsContract.EXTRA_INITIAL_URI,
                DocumentsContract.buildDocumentUri("com.android.externalstorage.documents", "primary:Download"));
        }
        try {
            startActivityForResult(intent, request);
        } catch (ActivityNotFoundException e) {
            final File external = GameFiles.externalFolder(this);
            showStatus("This device has no file picker. Copy the game files into this folder from a computer:\n" + external, true);
        }
    }

    @Override
    protected void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request, result, data);
        final Uri uri = data == null ? null : data.getData();
        if (result != RESULT_OK || uri == null || busy) return;
        if (request == PICK_ZIP) {
            start(() -> GameFiles.importZip(getApplicationContext(), uri, this::showProgress, cancelled));
        } else if (request == PICK_FOLDER) {
            start(() -> GameFiles.importFolder(getApplicationContext(), uri, this::showProgress, cancelled));
        }
    }

    private void start(Import work) {
        setBusy(true);
        new Thread(() -> {
            String failure = null;
            try {
                work.run();
            } catch (GameFiles.ImportException e) {
                failure = e.getMessage();
            } catch (IOException | RuntimeException e) {
                Log.w(TAG, "import failed", e);
                failure = "The files could not be copied: " + e.getMessage();
            }
            final String message = failure;
            runOnUiThread(() -> {
                if (isFinishing() || isDestroyed()) return;
                setBusy(false);
                if (message != null) showStatus(message, true);
                else startGame();
            });
        }, "game files").start();
    }

    // -------------------------------------------------------------------- view

    private void setBusy(boolean on) {
        busy = on;
        zipButton.setEnabled(!on);
        folderButton.setEnabled(!on);
        bar.setVisibility(on ? View.VISIBLE : View.GONE);
    }

    private void showProgress(String text) {
        runOnUiThread(() -> showStatus(text, false));
    }

    private void showStatus(String text, boolean problem) {
        status.setText(text);
        status.setTextColor(problem ? 0xFFFFB070 : 0xFFC8D0E0);
        status.setVisibility(View.VISIBLE);
    }

    private View createView() {
        final LinearLayout column = new LinearLayout(this);
        column.setOrientation(LinearLayout.VERTICAL);
        column.setPadding(dp(24), dp(24), dp(24), dp(24));

        addText(column, "Prehistorik 2 Definitive", 24, 0xFFFFE070);
        status = addText(column, "", 15, Color.WHITE);
        status.setVisibility(View.GONE);
        bar = new ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal);
        bar.setIndeterminate(true);
        bar.setVisibility(View.GONE);
        column.addView(bar);
        addText(column, "This app needs the files of your own copy of Prehistorik 2. Show it where they are on this "
            + "device and it copies them in. You do this only once.", 16, Color.WHITE);
        zipButton = addButton(column, "Choose a ZIP file", v -> pick(Intent.ACTION_OPEN_DOCUMENT, PICK_ZIP));
        folderButton = addButton(column, "Choose a folder", v -> pick(Intent.ACTION_OPEN_DOCUMENT_TREE, PICK_FOLDER));
        addText(column, "The files may lie in a folder inside the ZIP file or the folder you choose. Android does not "
            + "let you choose the Download folder itself, only a folder in it. A ZIP file can be anywhere.", 14, 0xFFA0A8B8);

        // At most as wide as is good to read, in the middle of a wide screen.
        final ScrollView scroll = new ScrollView(this) {
            @Override
            protected void onMeasure(int width, int height) {
                final int side = Math.max(0, (MeasureSpec.getSize(width) - dp(560)) / 2);
                final ViewGroup.MarginLayoutParams p = (ViewGroup.MarginLayoutParams) column.getLayoutParams();
                p.leftMargin = p.rightMargin = side;
                super.onMeasure(width, height);
            }
        };
        scroll.setFillViewport(true);
        scroll.setFitsSystemWindows(true);
        scroll.setBackgroundColor(0xFF101420);
        column.setGravity(Gravity.CENTER_VERTICAL);
        scroll.addView(column);
        return scroll;
    }

    private TextView addText(LinearLayout column, String text, int size, int color) {
        final TextView view = new TextView(this);
        view.setText(text);
        view.setTextSize(TypedValue.COMPLEX_UNIT_SP, size);
        view.setTextColor(color);
        view.setPadding(0, dp(6), 0, dp(10));
        column.addView(view);
        return view;
    }

    private Button addButton(LinearLayout column, String text, View.OnClickListener onClick) {
        final Button button = new Button(this);
        button.setText(text);
        button.setAllCaps(false);
        button.setTextSize(TypedValue.COMPLEX_UNIT_SP, 18);
        button.setMinHeight(dp(56));
        button.setOnClickListener(onClick);
        column.addView(button, new LinearLayout.LayoutParams(
            ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        return button;
    }

    private int dp(int value) {
        return Math.round(value * getResources().getDisplayMetrics().density);
    }
}
