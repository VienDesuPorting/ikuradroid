package su.viende.ikuradroid;

import android.content.Context;
import android.content.SharedPreferences;
import android.content.pm.PackageInfo;

import org.json.JSONObject;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.charset.Charset;
import java.nio.charset.CodingErrorAction;
import java.security.MessageDigest;
import java.util.ArrayList;
import java.util.Collections;
import java.util.Comparator;
import java.util.HashMap;
import java.util.Iterator;
import java.util.LinkedHashSet;
import java.util.Locale;
import java.util.Map;
import java.util.Set;

/**
 * File-system game library.
 *
 * The user picks library roots with the in-app folder browser
 * (FolderPickerActivity) after granting storage access; the absolute
 * paths are persisted as a set - every pick adds another root, so games
 * scattered across the shared storage all live in one library. The
 * engine reads files with plain stdio, so game folders are passed to it
 * as real paths - nothing is copied.
 *
 * A title can also be hidden from the list ("remove from list" in the
 * long-press menu). Hidden titles are remembered by name, and picking
 * the folder that contains them again puts them back into the library.
 *
 * Games are discovered in each root folder itself and one level below it;
 * a folder counts as a game when its contents match one of the engine
 * signatures (GAME_SIGNATURES), so Ikura GDL titles and every other
 * supported engine appear side by side. Legacy copies from the SAF era
 * (getExternalFilesDir(null)/games/<title>/) keep working and are merged
 * into the same list; saves always live in the app-private area.
 */
public final class GameLibrary {

    // Engine signatures mirrored from the native probes (ViLE::Probe* in
    // jni/vile/vile.cpp, ONScripterProbe in jni/vile/nscr/ons_glue.cpp):
    // a folder counts as a game when it contains all
    // files of one row. Names are compared case-insensitively - game data
    // comes from Windows installs where the on-disk case varies. The Will
    // family shares one signature; the exact title is picked natively by
    // archive size.
    private static final String[][] GAME_SIGNATURES = {
            {"ggd", "isf"},                         // Ikura GDL (classic data set)
            {"drssnr", "drsgrp"},                   // Ikura GDL (DRS data set)
            {"rio.arc", "chip.arc"},                // Will: Critical Point, Princess Waltz, Starry Sky, Yume Miru Kusuri, Little My Maid
            {"scene00.bdt", "indexw.dat"},          // Crowd: Tokimeki Check-in!
            {"scene00.bdt", "index.dat"},           // Crowd: XChange 1
            {"xc3.sce"},                            // Crowd: XChange 3
            {"data/images.pck", "data/data.pck"},   // JAST USA Memorial Collection
            {"sg.dl1", "wv.dl1"},                   // C-Ware: DiviDead
            {"eff", "mrs", "date"},                 // T-Love: True Love
            {"eff", "mrs", "datg"},                 // T-Love: True Love (alt. data set)
            {"mug0.dat", "mug0.lst"},               // Windy: Nocturnal Illusion
            {"may0.dat", "may0.lst"},               // Windy: Mayclub
            {"nscript.dat"},                        // NScripter/ONScripter: compiled script (Higanbana, Umineko)
            {"nscr_sec.dat"},                       // NScripter: encrypted script variant
            {"nscript.___"},                        // NScripter: legacy encrypted script
            {"0.txt"},                              // ONScripter: plain-text script
            {"00.txt"},                             // ONScripter: plain-text script (split pages)
            {"system.arc"},                         // OpenBGI (Ethornell): loose .arc volumes - the unpacked layout of localizations (Sakura no Uta RU); system.arc is the boot volume every runnable loose folder carries, the native BGIDroidProbe verifies the BGI archive headers
            {"system/ipl._bp"},                     // OpenBGI (Ethornell): fully extracted data set - the engine resolves the boot archive name as a folder (same marker the native probe checks)
            {"data.xp"},                            // OpenBGI (Ethornell): packed retail container; the native BGIDroidProbe verifies the data.xp archive header (PackFile/BURIKO ARC20) before the runtime claims the folder
    };

    // Engine family display names, index-aligned with GAME_SIGNATURES;
    // shown as the badge on library tiles (RunAdapter). These are brand
    // names, so they stay untranslated in every locale.
    private static final String[] ENGINE_FAMILIES = {
            "Ikura GDL",                            // Ikura GDL (classic data set)
            "Ikura GDL",                            // Ikura GDL (DRS data set)
            "Will",                                 // Will: Critical Point, Princess Waltz, Starry Sky, ...
            "Crowd",                                // Crowd: Tokimeki Check-in!
            "Crowd",                                // Crowd: XChange 1
            "Crowd",                                // Crowd: XChange 3
            "JAST USA",                             // JAST USA Memorial Collection
            "C-Ware",                               // C-Ware: DiviDead
            "T-Love",                               // T-Love: True Love
            "T-Love",                               // T-Love: True Love (alt. data set)
            "Windy",                                // Windy: Nocturnal Illusion
            "Windy",                                // Windy: Mayclub
            "NScripter",                            // NScripter/ONScripter: compiled script (Higanbana, Umineko)
            "NScripter",                            // NScripter: encrypted script variant
            "NScripter",                            // NScripter: legacy encrypted script
            "NScripter",                            // ONScripter: plain-text script
            "NScripter",                            // ONScripter: plain-text script (split pages)
            "BGI/Ethornell",                       // OpenBGI (Ethornell) runtime: loose .arc volumes, the unpacked localization layout
            "BGI/Ethornell",                       // OpenBGI (Ethornell) runtime: fully extracted data set, disk-fallback layout
            "BGI/Ethornell",                       // OpenBGI (Ethornell) runtime: packed data.xp container (retail), dispatched per folder
    };

    private static final String PREFS_FILE = "library";
    private static final String KEY_ROOT_PATH = "library_root";      // pre-1.9.0 single root, migrated on read
    private static final String KEY_ROOTS = "library_roots";         // StringSet of absolute paths
    private static final String KEY_HIDDEN = "hidden_titles";        // StringSet of game folder names
    private static final String KEY_DISPLAY = "display_name:";       // manual tile renames, keyed by folder name
    private static final String KEY_COVER = "cover:";                // VNDB cover metadata (JSON), keyed by folder name
    private static final String KEY_AUTOCOVER = "autocover:";        // automatic cover search already ran, keyed by folder name
    private static final String KEY_COVER_REMOVED = "cover_removed:"; // cover deleted by the user on purpose
    private static final String KEY_MATCHER_VERSION = "autocover_matcher_version";
    /**
     * Version of the automatic cover matching logic; bumped when the
     * matcher improves, so silent misses of the previous version get
     * one more try (see {@link #retryMissedAutoCovers}). Version 3:
     * NScripter tiles are searched by their script caption now (the
     * native probe in nscr/ons_title.cpp) - folders that were searched
     * by their raw folder name in earlier builds get one fresh try
     * with the real title. Version 4: the probe trims translator debris
     * off the caption (credits, patch versions, episode tags) and
     * prefers the script's versionstr title when the caption was
     * trashed - folders that were searched with the polluted caption
     * get one fresh try with the clean one. Version 5: OpenBGI tiles
     * are searched by the engine's own detection name now (the native
     * probe in bgi/bgi_glue.cpp) - folders that were searched by their
     * raw folder name get one fresh try with the real title.
     */
    private static final int AUTO_COVER_MATCHER_VERSION = 5;
    private static final String INSTALL_DIR = "games";

    private GameLibrary() {
    }

    // ------------------------------------------------------------------
    // Persisted library root
    // ------------------------------------------------------------------

    /**
     * All persisted library roots, in insertion order. The pre-1.9.0
     * single-root setting is migrated into the set on first read.
     */
    public static LinkedHashSet<String> getRoots(Context context) {
        SharedPreferences prefs = context.getSharedPreferences(PREFS_FILE, Context.MODE_PRIVATE);
        LinkedHashSet<String> roots = new LinkedHashSet<>();
        Set<String> stored = prefs.getStringSet(KEY_ROOTS, null);
        if (stored != null) {
            roots.addAll(stored);
        } else {
            String legacy = prefs.getString(KEY_ROOT_PATH, null);
            if (legacy != null) {
                roots.add(legacy);
                prefs.edit().putStringSet(KEY_ROOTS, roots).remove(KEY_ROOT_PATH).apply();
            }
        }
        return roots;
    }

    /** Adds another library root. Picking the same folder twice is a no-op. */
    public static void addRootPath(Context context, String rootPath) {
        if (rootPath == null) {
            return;
        }
        SharedPreferences prefs = context.getSharedPreferences(PREFS_FILE, Context.MODE_PRIVATE);
        LinkedHashSet<String> roots = getRoots(context);
        roots.add(rootPath);
        prefs.edit().putStringSet(KEY_ROOTS, roots).apply();
    }

    /**
     * Restores titles hidden from the list when their folder comes back:
     * un-hides the picked folder itself (when it is a game) plus every
     * game folder one level below it - exactly the titles "re-adding this
     * folder" would put back into the library.
     */
    public static void unhideUnder(Context context, String rootPath) {
        if (rootPath == null) {
            return;
        }
        SharedPreferences prefs = context.getSharedPreferences(PREFS_FILE, Context.MODE_PRIVATE);
        Set<String> hidden = prefs.getStringSet(KEY_HIDDEN, null);
        if (hidden == null || hidden.isEmpty()) {
            return;
        }
        LinkedHashSet<String> restored = new LinkedHashSet<>(hidden);
        File root = new File(rootPath);
        if (isGameFolder(root)) {
            restored.remove(root.getName());
        }
        File[] children = root.listFiles();
        if (children != null) {
            for (File dir : children) {
                if (dir.isDirectory() && isGameFolder(dir)) {
                    restored.remove(dir.getName());
                }
            }
        }
        if (restored.size() != hidden.size()) {
            prefs.edit().putStringSet(KEY_HIDDEN, restored).apply();
        }
    }

    /** Root of the legacy install area (game copies from the SAF era). */
    public static File installRoot(Context context) {
        File base = context.getExternalFilesDir(null);
        if (base == null) {
            base = context.getFilesDir();
        }
        return new File(base, INSTALL_DIR);
    }

    // ------------------------------------------------------------------
    // Fresh-install detection
    // ------------------------------------------------------------------

    /** Marker file in no_backup/ - a directory no backup transport ever
     *  includes and that the system wipes together with the app on
     *  uninstall. Its absence is the only reliable "the APK was deleted"
     *  signal the app can read back. */
    private static final String INSTALL_MARKER = "library_install_marker";

    /**
     * Records this installation as alive. Returns true when this is the
     * same install that was alive on the previous launch: either the
     * marker is already there, or the APK was updated in place (package
     * timestamps say so) and the marker was simply not yet known to the
     * older build. Returns false right after a real fresh install, when
     * any library state that made it into the prefs is stale and must
     * be dropped.
     *
     * Why the timestamps: the marker has only been written by builds
     * that already knew it, and an update keeps the app's data
     * directory - so the first launch of a new build over an older one
     * must not mistake "no marker" for a fresh install. A fresh install
     * sets firstInstallTime == lastUpdateTime; every later update bumps
     * only lastUpdateTime. When they differ, the APK was installed
     * earlier and updated now: the library state predates this build
     * and must survive.
     */
    public static boolean isSameInstall(Context context) {
        File marker = new File(context.getNoBackupFilesDir(), INSTALL_MARKER);
        if (marker.isFile()) {
            return true;
        }
        boolean freshInstall = true;
        try {
            PackageInfo info = context.getPackageManager()
                    .getPackageInfo(context.getPackageName(), 0);
            freshInstall = info.firstInstallTime == info.lastUpdateTime;
        } catch (Exception e) {
            // PackageManager being unavailable is not a reason to wipe a
            // library that may be alive: treat this launch as an update.
            freshInstall = false;
        }
        try {
            marker.createNewFile();
        } catch (IOException ignored) {
            // The reset below would then run on every launch - harmless:
            // in a truly fresh install the prefs are empty anyway.
        }
        return !freshInstall;
    }

    /**
     * Drops every persisted library state (roots, hidden titles, renames,
     * cover caches) in one clear(). Used right after a fresh install so
     * resurrected entries cannot surface games the deleted APK used to
     * know; the user's own game folders on shared storage are untouched.
     */
    public static void resetLibraryState(Context context) {
        context.getSharedPreferences(PREFS_FILE, Context.MODE_PRIVATE)
                .edit().clear().apply();
    }

    /**
     * Wipes the app-owned legacy copies in the install area. These are
     * SAF-era game copies the app made itself (never user files), so a
     * fresh install that finds any is looking at garbage the previous
     * installation left behind - exactly the "the app does not clean up
     * after itself" complaint.
     */
    public static void clearInstallArea(Context context) {
        deleteRecursively(installRoot(context));
    }

    // ------------------------------------------------------------------
    // Scanning
    // ------------------------------------------------------------------

    /**
     * Builds the library list: games under every persisted root folder
     * plus the legacy copies in the install area (merged by title, so the
     * library still works when roots are missing or unreadable). Titles
     * hidden by the user are left out. Never returns null.
     */
    public static ArrayList<RunItem> scan(Context context) {
        ArrayList<RunItem> items = new ArrayList<>();

        // A missing root (unmounted SD card, deleted folder) is kept in
        // the set: dropping it here would lose the whole root on one
        // transient failure, and an empty scan just shows the empty state.
        for (String rootPath : getRoots(context)) {
            File root = new File(rootPath);
            if (!root.isDirectory()) {
                continue;
            }
            // The root folder itself may be a game folder
            if (isGameFolder(root)) {
                addFsGame(items, root);
            }
            File[] children = root.listFiles();
            if (children != null) {
                for (File dir : children) {
                    if (dir.isDirectory() && isGameFolder(dir)) {
                        addFsGame(items, dir);
                    }
                }
            }
        }

        // Merge the legacy install area - these always work, no permission
        // is needed for the app-private files
        File[] installed = installRoot(context).listFiles();
        if (installed != null) {
            for (File dir : installed) {
                if (!dir.isDirectory() || !isGameFolder(dir)) {
                    continue;
                }
                RunItem known = findByTitle(items, dir.getName());
                if (known != null) {
                    known.setInstalledPath(dir.getAbsolutePath());
                } else {
                    RunItem item = new RunItem();
                    item.setTitle(dir.getName());
                    item.setInstalledPath(dir.getAbsolutePath());
                    item.setEngine(detectEngine(dir));
                    item.setSizeBytes(folderSize(dir));
                    items.add(item);
                }
            }
        }

        // Long-press "remove from list": hidden titles never reach the UI
        SharedPreferences prefs = context.getSharedPreferences(PREFS_FILE, Context.MODE_PRIVATE);
        Set<String> hidden = prefs.getStringSet(KEY_HIDDEN, null);
        if (hidden != null && !hidden.isEmpty()) {
            Iterator<RunItem> it = items.iterator();
            while (it.hasNext()) {
                if (hidden.contains(it.next().getTitle())) {
                    it.remove();
                }
            }
        }

        // Tile names: a manual rename wins, then the SUF startup title
        // of Ikura GDL games, then the script caption of NScripter
        // games, otherwise the plain folder name; covers
        // resolve from the cache alongside
        for (RunItem item : items) {
            item.setDisplayName(resolveDisplayName(prefs, item));
            item.setCoverPath(resolveCoverPath(context, prefs, item));
        }

        Collections.sort(items, new Comparator<RunItem>() {
            @Override
            public int compare(RunItem a, RunItem b) {
                return a.displayTitle().compareToIgnoreCase(b.displayTitle());
            }
        });
        return items;
    }

    /**
     * "Remove from list": the title disappears from the library while its
     * files stay untouched on the storage. Picking the containing folder
     * again (unhideUnder) puts the title back.
     */
    public static void setHidden(Context context, String title, boolean isHidden) {
        SharedPreferences prefs = context.getSharedPreferences(PREFS_FILE, Context.MODE_PRIVATE);
        LinkedHashSet<String> hidden = new LinkedHashSet<>();
        Set<String> stored = prefs.getStringSet(KEY_HIDDEN, null);
        if (stored != null) {
            hidden.addAll(stored);
        }
        if (isHidden) {
            hidden.add(title);
        } else {
            hidden.remove(title);
        }
        prefs.edit().putStringSet(KEY_HIDDEN, hidden).apply();
    }

    /**
     * Manual rename of a title (JoiPlay-style naming): the value is
     * stored per game folder name and shown on the tile instead of it;
     * null or a blank value drops the rename and returns the tile to
     * its automatic name (the SUF title for Ikura GDL games, otherwise
     * the folder name). The folder itself is never touched - saves,
     * hidden state and re-adding it keep working as before.
     */
    public static void setDisplayName(Context context, String folderName, String value) {
        SharedPreferences prefs = context.getSharedPreferences(PREFS_FILE, Context.MODE_PRIVATE);
        String name = value == null ? "" : value.trim();
        if (name.length() == 0) {
            prefs.edit().remove(KEY_DISPLAY + folderName).apply();
        } else {
            prefs.edit().putString(KEY_DISPLAY + folderName, name).apply();
        }
    }

    // ------------------------------------------------------------------
    // Covers: VNDB posters cached in the app-private files area
    // (VndbCover does the network work; here only storage and metadata)
    // ------------------------------------------------------------------

    /**
     * The private directory cached cover files live in (created on
     * demand); null when the storage is unavailable.
     */
    public static File coversDir(Context context) {
        File dir = new File(context.getFilesDir(), "covers");
        if (!dir.isDirectory() && !dir.mkdirs() && !dir.isDirectory()) {
            return null;
        }
        return dir;
    }

    /** Cache file of one game folder: covers/&lt;md5 of the name&gt;.jpg. */
    public static File coverFile(Context context, String folderName) {
        File dir = coversDir(context);
        if (dir == null) {
            return null;
        }
        return new File(dir, md5Hex(folderName) + ".jpg");
    }

    /**
     * Stores or drops (null/blank) the cover metadata of a game folder.
     * Like renames, covers are keyed by the folder name, so they survive
     * rescans, hiding and re-adding the folder.
     */
    public static void setCoverMeta(Context context, String folderName, String json) {
        SharedPreferences prefs = context.getSharedPreferences(PREFS_FILE, Context.MODE_PRIVATE);
        if (json == null || json.length() == 0) {
            prefs.edit().remove(KEY_COVER + folderName).apply();
        } else {
            // A cover is in place again: a later "remove cover" must be
            // a fresh deliberate decision, so forget the removed flag
            prefs.edit().putString(KEY_COVER + folderName, json)
                            .remove(KEY_COVER_REMOVED + folderName).apply();
        }
    }

    /**
     * Whether the one-time automatic cover search already ran for a
     * game folder (true also when VNDB had no single unambiguous match
     * - such tiles stay on the manual menu row; a deliberately removed
     * cover is never re-fetched by the scan either).
     */
    public static boolean autoCoverTried(Context context, String folderName) {
        SharedPreferences prefs = context.getSharedPreferences(PREFS_FILE, Context.MODE_PRIVATE);
        return prefs.getBoolean(KEY_AUTOCOVER + folderName, false);
    }

    /** Marks the automatic cover search as done for a game folder. */
    public static void markAutoCoverTried(Context context, String folderName) {
        SharedPreferences prefs = context.getSharedPreferences(PREFS_FILE, Context.MODE_PRIVATE);
        prefs.edit().putBoolean(KEY_AUTOCOVER + folderName, true).apply();
    }

    /** Marks a cover as deliberately removed by the user ("remove cover"). */
    public static void markCoverRemoved(Context context, String folderName) {
        SharedPreferences prefs = context.getSharedPreferences(PREFS_FILE, Context.MODE_PRIVATE);
        prefs.edit().putBoolean(KEY_COVER_REMOVED + folderName, true).apply();
    }

    /**
     * One-time migration after a matcher improvement: tiles the old
     * logic gave up on (marked as searched, still without a cover,
     * not user-removed) get their single silent try back. Covers
     * removed through the menu keep their marks - re-fetching them
     * would override the user's decision. Runs at most once per
     * matcher version bump; a no-op afterwards.
     */
    public static void retryMissedAutoCovers(Context context) {
        SharedPreferences prefs = context.getSharedPreferences(PREFS_FILE, Context.MODE_PRIVATE);
        if (prefs.getInt(KEY_MATCHER_VERSION, 1) >= AUTO_COVER_MATCHER_VERSION) {
            return;
        }
        SharedPreferences.Editor editor = prefs.edit();
        for (Map.Entry<String, ?> entry : prefs.getAll().entrySet()) {
            String key = entry.getKey();
            if (!key.startsWith(KEY_AUTOCOVER)
                            || !Boolean.TRUE.equals(entry.getValue())) {
                continue;
            }
            String folder = key.substring(KEY_AUTOCOVER.length());
            if (prefs.contains(KEY_COVER + folder)
                            || prefs.getBoolean(KEY_COVER_REMOVED + folder, false)) {
                continue;
            }
            editor.remove(key);
        }
        editor.putInt(KEY_MATCHER_VERSION, AUTO_COVER_MATCHER_VERSION);
        editor.apply();
    }

    /** Absolute path of the cached cover of a game folder, or null. */
    private static String resolveCoverPath(Context context, SharedPreferences prefs,
                    RunItem item) {
        String meta = prefs.getString(KEY_COVER + item.getTitle(), null);
        if (meta == null) {
            return null;
        }
        try {
            String fileName = new JSONObject(meta).optString("f", null);
            if (fileName == null || fileName.length() == 0) {
                return null;
            }
            File dir = coversDir(context);
            if (dir == null) {
                return null;
            }
            File file = new File(dir, fileName);
            return file.isFile() ? file.getAbsolutePath() : null;
        } catch (Exception e) {
            // Malformed metadata means no cover, never a crash
            return null;
        }
    }

    /** Lowercase MD5 hex of a string (cover cache file names). */
    private static String md5Hex(String text) {
        try {
            MessageDigest md = MessageDigest.getInstance("MD5");
            byte[] digest = md.digest(text.getBytes("UTF-8"));
            StringBuilder sb = new StringBuilder(digest.length * 2);
            for (byte b : digest) {
                sb.append(String.format(Locale.US, "%02x", b));
            }
            return sb.toString();
        } catch (Exception e) {
            // MD5 exists on every Android build; the fallback keeps the
            // cache file name valid even so
            return text.replaceAll("[^A-Za-z0-9._-]", "_");
        }
    }

    /**
     * Deletes a directory tree. Used by the long-press "delete from
     * device" action; fails soft - the caller reports leftovers.
     */
    public static boolean deleteRecursively(File dir) {
        if (dir == null || !dir.exists()) {
            return true;
        }
        File[] children = dir.listFiles();
        if (children != null) {
            for (File child : children) {
                deleteRecursively(child);
            }
        }
        return dir.delete();
    }

    private static void addFsGame(ArrayList<RunItem> items, File dir) {
        String name = dir.getName();
        if (name == null || name.length() == 0) {
            return;
        }
        RunItem known = findByTitle(items, name);
        if (known != null) {
            return;
        }
        RunItem item = new RunItem();
        item.setTitle(name);
        item.setSourcePath(dir.getAbsolutePath());
        item.setEngine(detectEngine(dir));
        item.setSizeBytes(folderSize(dir));
        items.add(item);
    }

    private static RunItem findByTitle(ArrayList<RunItem> items, String title) {
        for (RunItem item : items) {
            if (item.getTitle().equals(title)) {
                return item;
            }
        }
        return null;
    }

    /**
     * True when the folder matches at least one engine signature. The
     * check is deliberately looser than the native probes: a false
     * positive only means a failed launch attempt, while a false negative
     * would hide a working game from the library entirely.
     */
    public static boolean isGameFolder(File dir) {
        return detectEngine(dir) != null;
    }

    /**
     * Engine family display name matched by the signatures ("Ikura GDL",
     * "Will", ...) or null when the folder is not a game. The Java-side
     * check is deliberately looser than the native probes (see
     * isGameFolder).
     */
    public static String detectEngine(File dir) {
        if (dir == null || !dir.isDirectory()) {
            return null;
        }
        // One listing of the game folder serves every marker of every
        // signature. The old code listed the directory again for each
        // marker, so a folder with thousands of entries cost seconds
        // per detection - hard ANR food when a caller ran it on the
        // UI thread (the folder picker did, on every bound row)
        Map<String, File> children = listChildren(dir);
        for (int i = 0; i < GAME_SIGNATURES.length; i++) {
            boolean matched = true;
            for (String marker : GAME_SIGNATURES[i]) {
                if (!hasFile(children, marker)) {
                    matched = false;
                    break;
                }
            }
            if (matched) {
                return ENGINE_FAMILIES[i];
            }
        }
        return null;
    }

    /**
     * Case-insensitive lookup of relativePath ("sub/file" works)
     * against a cached listing. Only the JAST signature descends into
     * a subfolder, so deeper listings are fetched lazily - one per
     * level of an actually matched marker, never per marker.
     */
    private static boolean hasFile(Map<String, File> children, String relativePath) {
        Map<String, File> level = children;
        String[] segments = relativePath.split("/");
        for (int i = 0; i < segments.length; i++) {
            if (level == null) {
                return false;
            }
            File match = level.get(segments[i].toLowerCase(Locale.ROOT));
            if (match == null) {
                return false;
            }
            if (i == segments.length - 1) {
                return match.isFile();
            }
            level = listChildren(match);
        }
        return false;
    }

    /**
     * Case-insensitive name map of a directory's children, or null when
     * the directory cannot be read.
     */
    private static Map<String, File> listChildren(File dir) {
        File[] entries = dir.listFiles();
        if (entries == null) {
            return null;
        }
        Map<String, File> map = new HashMap<>();
        for (File entry : entries) {
            map.put(entry.getName().toLowerCase(Locale.ROOT), entry);
        }
        return map;
    }

    /**
     * Recursive byte size of a folder tree; -1 when the folder cannot be
     * read. A stat-only walk - the scan already runs off the UI thread
     * (MainActivity.rescanLibrary).
     */
    private static long folderSize(File dir) {
        File[] children = dir.listFiles();
        if (children == null) {
            return -1L;
        }
        long total = 0L;
        for (File child : children) {
            if (child.isDirectory()) {
                long sub = folderSize(child);
                if (sub > 0) {
                    total += sub;
                }
            } else {
                total += child.length();
            }
        }
        return total;
    }

    // ------------------------------------------------------------------
    // Tile names: manual renames, SUF titles and NScripter captions
    // ------------------------------------------------------------------

    /**
     * The name a tile shows, or null for the plain folder name: the
     * manual rename (setDisplayName) wins, then the SUF startup title
     * for Ikura GDL games (probeSufTitle), then the script caption for
     * NScripter games (probeNscrTitle).
     */
    private static String resolveDisplayName(SharedPreferences prefs, RunItem item) {
        String path = item.getSourcePath() != null
                        ? item.getSourcePath() : item.getInstalledPath();
        if (path == null) {
            // No folder to probe: only a manual rename can name this tile
            return prefs.getString(KEY_DISPLAY + item.getTitle(), null);
        }
        return displayNameFor(prefs, new File(path), item.getEngine());
    }

    /**
     * The tile name of one game folder - the same string the library
     * tile shows and the cover searches query: the manual rename first,
     * then the engine probe (the SUF startup title for Ikura GDL, the
     * script caption for NScripter), null for the plain folder name.
     * The engine is detected here when the caller has no RunItem yet;
     * a known engine name skips that walk.
     */
    public static String displayNameFor(SharedPreferences prefs, File dir,
                    String engine) {
        String renamed = prefs.getString(KEY_DISPLAY + dir.getName(), null);
        if (renamed != null && renamed.trim().length() > 0) {
            return renamed.trim();
        }
        if (engine == null) {
            engine = detectEngine(dir);
        }
        if ("Ikura GDL".equals(engine)) {
            return probeSufTitle(dir);
        }
        if ("NScripter".equals(engine)) {
            return probeNscrTitle(dir);
        }
        if ("BGI/Ethornell".equals(engine)) {
            return probeBgiTitle(dir);
        }
        return null;
    }

    /**
     * What the add-folder invitation calls a pick: the tile names of
     * every game the folder contributes - itself when it is a game
     * folder plus the game folders one level below it, exactly what a
     * rescan of this root adds - resolved the way the tiles show them.
     * A game whose script keeps no probeable title stands under its
     * plain folder name; null when the pick contributes no recognized
     * games at all. The probes read and decrypt script files, so this
     * belongs off the UI thread.
     */
    public static String addedGamesLabel(Context context, String rootPath) {
        if (rootPath == null) {
            return null;
        }
        File root = new File(rootPath);
        SharedPreferences prefs = context.getSharedPreferences(
                        PREFS_FILE, Context.MODE_PRIVATE);
        LinkedHashSet<String> names = new LinkedHashSet<>();
        if (isGameFolder(root)) {
            addTileName(names, prefs, root);
        }
        File[] children = root.listFiles();
        if (children != null) {
            for (File dir : children) {
                if (dir.isDirectory() && isGameFolder(dir)) {
                    addTileName(names, prefs, dir);
                }
            }
        }
        if (names.isEmpty()) {
            return null;
        }
        StringBuilder label = new StringBuilder();
        for (String name : names) {
            if (label.length() > 0) {
                label.append(", ");
            }
            label.append(name);
        }
        return label.toString();
    }

    /** Tile name of one game folder for the invitation label. */
    private static void addTileName(LinkedHashSet<String> names,
                    SharedPreferences prefs, File dir) {
        String name = displayNameFor(prefs, dir, null);
        if (name == null || name.trim().length() == 0) {
            name = dir.getName();
        }
        names.add(name);
    }

    /**
     * NScripter tile names are dug out of the script itself by the
     * native probe (jni/vile/nscr/ons_title.cpp): the "caption" command
     * of the define block - the same string the engine puts in the
     * window title - decoded from whichever of 0.txt / nscr_sec.dat /
     * nscript.dat the engine would read first, CP932 or CP1251, with
     * localization debris (", Russian Patch" tails, "by <team>"
     * credits, "v4.0" patch versions, "ep5-ep8" episode tags) trimmed
     * off so VNDB cover searches hit; when the caption carries such
     * debris, the script's "versionstr" title - the original's own
     * name - wins instead. Returns null when nothing title-like is
     * found; the tile keeps the folder name then.
     */
    private static String probeNscrTitle(File dir) {
        if (!sNativeReady) {
            return null;
        }
        try {
            String title = probeNscrTitleNative(dir.getAbsolutePath());
            return title != null && title.length() > 0 ? title : null;
        } catch (Throwable t) {
            return null;
        }
    }

    /** Native probe implementation (ons_title.cpp); UTF-8, "" when absent. */
    private static native String probeNscrTitleNative(String dir);

    /** The same probe for OpenBGI titles (jni/vile/bgi/bgi_glue.cpp): the
     *  engine's own detection weighs the game's boot program and
     *  sysprg.arc against the built-in games table, and the matched
     *  entry's launcher name becomes the tile name and the cover search
     *  term ("Sakura no Uta" of the RU repack - the folder name never
     *  matched anything). UTF-8, "" when nothing matched. */
    private static native String probeBgiTitleNative(String dir);

    /** probeBgiTitleNative guarded the way the other probes are: the
     *  library works without any probe, a missing .so or a probe that
     *  answers nothing simply leaves the folder name in place. */
    private static String probeBgiTitle(File dir) {
        if (!sNativeReady) {
            return null;
        }
        try {
            String title = probeBgiTitleNative(dir.getAbsolutePath());
            return title != null && title.length() > 0 ? title : null;
        } catch (Throwable t) {
            return null;
        }
    }

    /** libikuradroid.so is normally already loaded by SDLActivity; this
     * static load is a safety net for early library walks. Probing is
     * silently skipped when the library is unavailable. */
    private static boolean sNativeReady;

    static {
        try {
            System.loadLibrary("ikuradroid");
            sNativeReady = true;
        } catch (Throwable t) {
            sNativeReady = false;
        }
    }

    /**
     * Game title from the SUF startup-info files of an Ikura GDL folder
     * (a small Windows INI carrying a TITLE= line, read natively through
     * INIFile::Get which matches the first such line anywhere in the
     * file). Mirrors the file order of ViLE::ProbeSUF - game.suf first;
     * when several SUF files carry a title, a latin-script one wins over
     * the Japanese original, because localized releases ship an extra
     * *.suf with a romanized title next to it. Returns null when nothing
     * readable is found - the tile keeps the folder name then.
     */
    private static String probeSufTitle(File dir) {
        File[] entries = dir.listFiles();
        if (entries == null) {
            return null;
        }
        ArrayList<File> sufs = new ArrayList<>();
        for (File entry : entries) {
            if (entry.isFile() && entry.getName().toLowerCase(Locale.US)
                            .endsWith(".suf")) {
                sufs.add(entry);
            }
        }
        if (sufs.isEmpty()) {
            return null;
        }
        Collections.sort(sufs, new Comparator<File>() {
            @Override
            public int compare(File a, File b) {
                boolean ag = a.getName().equalsIgnoreCase("game.suf");
                boolean bg = b.getName().equalsIgnoreCase("game.suf");
                if (ag != bg) {
                    return ag ? -1 : 1;
                }
                return a.getName().compareToIgnoreCase(b.getName());
            }
        });
        String latin = null;
        String any = null;
        for (File suf : sufs) {
            String title = readSufTitle(suf);
            if (title == null) {
                continue;
            }
            if (any == null) {
                any = title;
            }
            if (isLatin(title)) {
                latin = title;
                break;
            }
        }
        return latin != null ? latin : any;
    }

    /** First TITLE= line of a SUF (INI) file; null when there is none. */
    private static String readSufTitle(File suf) {
        byte[] raw = readFileCapped(suf, 256 * 1024);
        if (raw == null || raw.length == 0) {
            return null;
        }
        String text = decodeLegacyText(raw);
        if (text == null) {
            return null;
        }
        for (String line : text.split("\n")) {
            line = line.trim();
            int eq = line.indexOf('=');
            if (eq <= 0) {
                continue;
            }
            String key = line.substring(0, eq).trim().toLowerCase(Locale.US);
            if (!key.equals("title")) {
                continue;
            }
            String value = line.substring(eq + 1).trim();
            if (value.length() > 0 && value.length() <= 128) {
                return value;
            }
        }
        return null;
    }

    /**
     * SUF text decoding: strict UTF-8 first (cp932 byte streams almost
     * never survive it), Shift-JIS as the fallback for Japanese
     * releases. Null when the data fits neither.
     */
    private static String decodeLegacyText(byte[] raw) {
        try {
            String text = Charset.forName("UTF-8").newDecoder()
                            .onMalformedInput(CodingErrorAction.REPORT)
                            .onUnmappableCharacter(CodingErrorAction.REPORT)
                            .decode(ByteBuffer.wrap(raw)).toString();
            if (text.startsWith("\uFEFF")) {
                text = text.substring(1);
            }
            return text;
        } catch (Exception e) {
            try {
                return new String(raw, "SHIFT_JIS");
            } catch (Exception e2) {
                return null;
            }
        }
    }

    /** Reads a small file fully, capped at capBytes; null on failure. */
    private static byte[] readFileCapped(File file, int capBytes) {
        FileInputStream in = null;
        try {
            in = new FileInputStream(file);
            ByteArrayOutputStream out = new ByteArrayOutputStream();
            byte[] buffer = new byte[8192];
            int read;
            while ((read = in.read(buffer)) != -1 && out.size() < capBytes) {
                out.write(buffer, 0, read);
            }
            return out.toByteArray();
        } catch (Exception e) {
            return null;
        } finally {
            if (in != null) {
                try {
                    in.close();
                } catch (Exception e) {
                    // Closing failures do not matter here
                }
            }
        }
    }

    /**
     * True when the string is plain ASCII (no Japanese characters).
     * Package-visible: the VNDB cover flow reuses it to leave already
     * latin tile names alone.
     */
    static boolean isLatin(String text) {
        for (int i = 0; i < text.length(); i++) {
            if (text.charAt(i) > 0x7f) {
                return false;
            }
        }
        return true;
    }
}
