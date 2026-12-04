package su.viende.ikuradroid;

import android.content.Context;

import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.OutputStream;

/**
 * Font bootstrap for game folders.
 *
 * The C++ engine resolves its UI/story font to an absolute path inside the
 * game folder on Android (vile.cpp, ANDROID branch: default_face =
 * "<cwd>/default.ttf") and then checks it with a plain fopen() before
 * calling TTF_OpenFont (widgets/printer.cpp SetFontFace, common/edl_gfx.cpp
 * EDL_CreateText). Plain fopen() cannot read files inside the APK, so a
 * font shipped in app assets was never seen by the engine: freshly
 * installed games rendered no text until the user copied a font by hand.
 *
 * The fix: copy the font selected in the launcher settings into the game
 * folder before the engine starts. Games that ship their own .ttf are
 * never touched; the selected face replaces only a default.ttf that is
 * provably one of the bundled faces (the byte-length check in
 * installSelectedFont), so anything placed by hand keeps winning.
 */
public final class GameFontInstaller {

    /** Installed name of the selected face (see the class comment). */
    private static final String DEFAULT_FONT = "default.ttf";

    // Engine-bundled face for DRS story text (Kana): metric-compatible with
    // Times New Roman so line wraps match the PC original. Installed on
    // every run when missing, independent of the selected-font logic below -
    // no game ships a file under this name.
    private static final String ASSET_SERIF = "LiberationSerif-Regular.ttf";

    private GameFontInstaller() {
    }

    /**
     * Makes sure the engine will find a usable font in the given game folder.
     * Idempotent and silent: any failure leaves the folder untouched and the
     * engine falls back to its own error path (no text, as before).
     *
     * @param gameDirPath absolute path of the game folder (must contain the
     *                    game files)
     */
    public static void ensureFont(Context context, String gameDirPath) {
        if (context == null || gameDirPath == null || gameDirPath.length() == 0)
            return;
        File dir = new File(gameDirPath);
        if (!dir.isDirectory())
            return;
        try {
            // DRS story face: our own asset, installed whenever missing
            installAsset(context, dir, ASSET_SERIF);
            if (hasFontOtherThanOurs(dir))
                return; // game ships its own font - never touch it
            installSelectedFont(context, dir);
        } catch (Exception e) {
            // Non-fatal: without the font the engine behaves exactly as before
        }
    }

    /**
     * Copies the font selected in the launcher settings into the game
     * folder as default.ttf. An existing default.ttf is replaced only when
     * its size matches one of the bundled faces - a hand-placed font of a
     * different size keeps winning - and the copy is skipped entirely when
     * the selected face is already in place.
     */
    private static void installSelectedFont(Context context, File dir)
            throws Exception {
        String asset = AppSettings.fontAsset(AppSettings.getFont(context));
        if (asset == null)
            return;
        File out = new File(dir, DEFAULT_FONT);
        if (out.exists() && out.length() > 0) {
            if (!isManagedLength(context, out.length()))
                return; // not one of ours - respect it
            if (out.length() == assetLength(context, asset))
                return; // the selected face is already in place
        }
        copy(context.getAssets().open(asset), out);
    }

    /** Copies one asset into the game folder unless it is already there. */
    private static void installAsset(Context context, File dir, String name)
            throws Exception {
        File out = new File(dir, name);
        if (out.exists() && out.length() > 0)
            return; // already installed by a previous run
        copy(context.getAssets().open(name), out);
    }

    /**
     * True when the folder holds a .ttf the installer does not manage.
     * default.ttf (the selected face) and LiberationSerif-Regular.ttf
     * (the DRS story face) are both ours: the serif used to trip the
     * "game ships its own font" guard, so after the very first launch
     * the face chosen in the settings never reached the engine and the
     * game kept rendering with the previously selected font (seen on
     * Heart de Roommate).
     */
    private static boolean hasFontOtherThanOurs(File dir) {
        File[] files = dir.listFiles();
        if (files == null)
            return false;
        for (File f : files) {
            String n = f.getName();
            if (f.isFile() && n.toLowerCase().endsWith(".ttf")
                            && !isManagedName(n)) {
                return true;
            }
        }
        return false;
    }

    /** True for the two file names the installer writes itself. */
    private static boolean isManagedName(String name) {
        return name.equalsIgnoreCase(DEFAULT_FONT)
                        || name.equalsIgnoreCase(ASSET_SERIF);
    }

    /** True when a byte length belongs to one of the bundled font faces. */
    private static boolean isManagedLength(Context context, long len) {
        for (String id : AppSettings.fontIds()) {
            String asset = AppSettings.fontAsset(id);
            if (asset != null && assetLength(context, asset) == len)
                return true;
        }
        return false;
    }

    /** Size of a bundled asset in bytes, or -1 when it cannot be measured. */
    private static long assetLength(Context context, String asset) {
        InputStream in = null;
        try {
            in = context.getAssets().open(asset);
            long len = in.available();
            return len > 0 ? len : -1;
        } catch (Exception e) {
            return -1;
        } finally {
            try {
                if (in != null)
                    in.close();
            } catch (Exception e) {
                // stream already gone
            }
        }
    }

    /** Streams an opened asset into a file, overwriting its contents. */
    private static void copy(InputStream in, File out) throws Exception {
        OutputStream os = new FileOutputStream(out);
        try {
            byte[] buffer = new byte[8192];
            int n;
            while ((n = in.read(buffer)) > 0)
                os.write(buffer, 0, n);
            os.flush();
        } finally {
            try {
                os.close();
            } finally {
                in.close();
            }
        }
    }
}
