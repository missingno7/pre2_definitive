package org.pre2.definitive;

import android.content.ContentResolver;
import android.content.Context;
import android.database.Cursor;
import android.net.Uri;
import android.os.Build;
import android.provider.DocumentsContract;
import android.text.TextUtils;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileNotFoundException;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;
import java.util.ArrayDeque;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Enumeration;
import java.util.HashMap;
import java.util.HashSet;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.Set;
import java.util.concurrent.atomic.AtomicBoolean;
import java.util.zip.ZipEntry;
import java.util.zip.ZipException;
import java.util.zip.ZipFile;

/**
 * The user's original game files: whether the app has them, and copying them in from a ZIP file or
 * a folder the user picked.
 *
 * The native side reads {@code <internal files dir>/gamedata} when it exists, otherwise
 * {@code <external files dir>/gamedata} (src/shell/main.cpp, find_game_data). An import goes to the
 * internal one: every device can write it, and no other app can damage it. It is put in place only
 * when all files are there, so a failed import changes nothing.
 */
final class GameFiles {
    /** What went wrong, in words for the user. */
    static final class ImportException extends IOException {
        ImportException(String message) {
            super(message);
        }
    }

    interface Progress {
        void show(String text);
    }

    private interface Source {
        InputStream open() throws IOException;
    }

    private static final String FOLDER = "gamedata";
    // Written by the native side when it cannot use the files (src/shell/main.cpp).
    private static final String PROBLEM_FILE = "gamedata_problem.txt";

    // The game's files have at most about 100 KB; the bounds only keep a wrong pick from filling the device.
    private static final long MAX_FILE = 16L << 20;
    private static final long MAX_ZIP = 1L << 30;
    private static final int MAX_DEPTH = 8;
    private static final int MAX_FOLDERS = 3000;

    private GameFiles() {}

    /** The names of all files the game needs (kGameFiles of src/assets/integrity.hpp, by app/build.gradle). */
    private static List<String> names(Context context) {
        return Arrays.asList(context.getString(R.string.game_files).split(" "));
    }

    /** Whether the folder the native side will read has every file. */
    static boolean present(Context context) {
        File folder = new File(context.getFilesDir(), FOLDER);
        if (!folder.isDirectory()) folder = externalFolder(context);
        final String[] files = folder == null ? null : folder.list();
        if (files == null) return false;
        final Set<String> have = new HashSet<>();
        for (String file : files) have.add(file.toUpperCase(Locale.ROOT));
        return have.containsAll(names(context));
    }

    /** Android/data/&lt;package&gt;/files/gamedata, for those who copy the files over USB or with adb. */
    static File externalFolder(Context context) {
        final File root = context.getExternalFilesDir(null);
        return root == null ? null : new File(root, FOLDER);
    }

    static boolean hasProblem(Context context) {
        return new File(context.getFilesDir(), PROBLEM_FILE).exists();
    }

    /** What the native side found wrong with the files when it last started, once; null when nothing. */
    static String takeProblem(Context context) {
        final File file = new File(context.getFilesDir(), PROBLEM_FILE);
        if (!file.exists()) return null;
        String text = "";
        try (InputStream in = new FileInputStream(file)) {
            final ByteArrayOutputStream out = new ByteArrayOutputStream();
            copy(in, out, MAX_FILE);
            text = new String(out.toByteArray(), StandardCharsets.UTF_8).trim();
        } catch (IOException e) {
            text = e.toString();
        }
        file.delete();
        return text;
    }

    // ------------------------------------------------------------------ import

    static void importZip(Context context, Uri zip, Progress progress, AtomicBoolean cancelled) throws IOException {
        progress.show("Reading the ZIP file\u2026");
        final File copy = new File(context.getCacheDir(), "import.zip");
        try {
            // A copy, because ZipFile reads the archive's directory at its end, which a stream cannot.
            try (InputStream in = open(context.getContentResolver(), zip); OutputStream out = new FileOutputStream(copy)) {
                if (!copy(in, out, MAX_ZIP)) throw new ImportException("That file is far too large to be Prehistorik 2.");
            }
            try (ZipFile archive = openZip(copy)) {
                final Finder finder = new Finder(names(context));
                final Enumeration<? extends ZipEntry> entries = archive.entries();
                while (entries.hasMoreElements()) {
                    final ZipEntry entry = entries.nextElement();
                    if (entry.isDirectory()) continue;
                    final String path = entry.getName().replace('\\', '/');
                    final int slash = path.lastIndexOf('/');
                    finder.add(path.substring(0, slash + 1), path.substring(slash + 1), () -> archive.getInputStream(entry));
                }
                install(context, finder.best("that ZIP file"), progress, cancelled);
            } catch (ZipException e) {
                throw new ImportException("That is not a ZIP file this app can read. If the game is in another kind of "
                    + "archive, in an installer, or in a ZIP with a password, unpack it first and choose the folder.");
            }
        } finally {
            copy.delete();
        }
    }

    static void importFolder(Context context, Uri tree, Progress progress, AtomicBoolean cancelled) throws IOException {
        progress.show("Looking for the game files\u2026");
        final ContentResolver resolver = context.getContentResolver();
        final Finder finder = new Finder(names(context));
        // Breadth first, so that the picked folder itself is looked at before what lies in it.
        final ArrayDeque<String> folders = new ArrayDeque<>();
        final ArrayDeque<Integer> depths = new ArrayDeque<>();
        folders.add(DocumentsContract.getTreeDocumentId(tree));
        depths.add(0);
        for (int seen = 0; !folders.isEmpty() && seen < MAX_FOLDERS && !finder.complete(); ++seen) {
            if (cancelled.get()) return;
            final String folder = folders.remove();
            final int depth = depths.remove();
            final Uri children = DocumentsContract.buildChildDocumentsUriUsingTree(tree, folder);
            try (Cursor c = resolver.query(children, new String[] {
                    DocumentsContract.Document.COLUMN_DOCUMENT_ID,
                    DocumentsContract.Document.COLUMN_DISPLAY_NAME,
                    DocumentsContract.Document.COLUMN_MIME_TYPE}, null, null, null)) {
                while (c != null && c.moveToNext()) {
                    final String id = c.getString(0);
                    if (DocumentsContract.Document.MIME_TYPE_DIR.equals(c.getString(2))) {
                        if (depth < MAX_DEPTH) {
                            folders.add(id);
                            depths.add(depth + 1);
                        }
                    } else if (c.getString(1) != null) {
                        final Uri file = DocumentsContract.buildDocumentUriUsingTree(tree, id);
                        finder.add(folder, c.getString(1), () -> open(resolver, file));
                    }
                }
            } catch (RuntimeException e) {   // providers throw what they like; one bad subfolder is not the end
                if (depth == 0) throw new ImportException("That folder cannot be read (" + e.getMessage() + ").");
            }
        }
        install(context, finder.best("that folder"), progress, cancelled);
    }

    /** Game files by the folder they lie in. The best folder is used alone: two releases never mix. */
    private static final class Finder {
        private final List<String> wanted;
        private final Map<String, Map<String, Source>> folders = new HashMap<>();
        private Map<String, Source> best = new HashMap<>();

        Finder(List<String> wanted) {
            this.wanted = wanted;
        }

        void add(String folder, String file, Source source) {
            final String name = file.toUpperCase(Locale.ROOT);
            if (!wanted.contains(name)) return;
            Map<String, Source> found = folders.get(folder);
            if (found == null) {
                found = new HashMap<>();
                folders.put(folder, found);
            }
            found.put(name, source);
            if (found.size() > best.size()) best = found;
        }

        boolean complete() {
            return best.size() == wanted.size();
        }

        Map<String, Source> best(String where) throws ImportException {
            if (complete()) return best;
            if (best.isEmpty()) {
                throw new ImportException("There are no Prehistorik 2 files in " + where
                    + ". The game's files are called ALLFONTS.SQZ, BACK0.SQZ, BOULA.TRK and so on.");
            }
            final List<String> missing = new ArrayList<>();
            for (String name : wanted) if (!best.containsKey(name)) missing.add(name);
            throw new ImportException("Only " + best.size() + " of the " + wanted.size() + " game files are in " + where
                + ". Missing: " + TextUtils.join(", ", missing) + ".");
        }
    }

    private static void install(Context context, Map<String, Source> files, Progress progress, AtomicBoolean cancelled)
            throws IOException {
        final File target = new File(context.getFilesDir(), FOLDER);
        final File incoming = new File(context.getFilesDir(), FOLDER + ".new");
        deleteFolder(incoming);
        if (!incoming.mkdirs()) throw new IOException("cannot create " + incoming);
        try {
            int done = 0;
            for (Map.Entry<String, Source> file : files.entrySet()) {
                if (cancelled.get()) return;
                progress.show("Copying the game files: " + ++done + " of " + files.size());
                try (InputStream in = file.getValue().open();
                     FileOutputStream out = new FileOutputStream(new File(incoming, file.getKey()))) {
                    if (!copy(in, out, MAX_FILE)) {
                        throw new ImportException(file.getKey() + " is far too large to be the game's file.");
                    }
                    out.getFD().sync();   // on the disk before it replaces what is there
                }
            }
            deleteFolder(target);
            if (!incoming.renameTo(target)) throw new IOException("cannot create " + target);
        } finally {
            deleteFolder(incoming);
        }
    }

    // ----------------------------------------------------------------- helpers

    private static ZipFile openZip(File file) throws IOException {
        // Names that are not UTF-8 (old archivers) must not make the archive unreadable.
        return Build.VERSION.SDK_INT >= Build.VERSION_CODES.N
            ? new ZipFile(file, StandardCharsets.ISO_8859_1) : new ZipFile(file);
    }

    private static InputStream open(ContentResolver resolver, Uri uri) throws IOException {
        try {
            final InputStream in = resolver.openInputStream(uri);
            if (in != null) return in;
        } catch (RuntimeException e) {
            throw new IOException(e.getMessage(), e);
        }
        throw new FileNotFoundException(uri.toString());
    }

    /** False when there is more than {@code max} to copy. */
    private static boolean copy(InputStream in, OutputStream out, long max) throws IOException {
        final byte[] buffer = new byte[1 << 16];
        long total = 0;
        for (int n; (n = in.read(buffer)) > 0; ) {
            total += n;
            if (total > max) return false;
            out.write(buffer, 0, n);
        }
        return true;
    }

    private static void deleteFolder(File folder) {
        final File[] files = folder.listFiles();
        if (files != null) for (File file : files) file.delete();
        folder.delete();
    }
}
