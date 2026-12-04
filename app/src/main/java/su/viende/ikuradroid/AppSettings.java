package su.viende.ikuradroid;

import android.content.Context;
import android.content.SharedPreferences;

import androidx.appcompat.app.AppCompatDelegate;

/**
 * Launcher settings shared by the whole app: the library screen
 * (launch arguments), the settings screen, the font bootstrap
 * (GameFontInstaller) and the day/night mode applied at startup
 * (IkuraApplication). The values travel to the engine as launch
 * arguments or as files copied into the game folder, so everything
 * here takes effect on the next game start unless noted otherwise.
 */
public final class AppSettings {

    private static final String PREFS = "settings";

    /** Legacy on/off xBRZ switch of the pre-filter UI; migrated on read. */
    private static final String KEY_SHARPNESS = "sharpness";
    private static final String KEY_SCALING_FILTER = "scaling_filter";
    private static final String KEY_FONT = "font";
    private static final String KEY_THEME = "theme";

    // Font ids stored in the preference; the entries pair an id with the
    // bundled asset (copied into the game folder as default.ttf by
    // GameFontInstaller) and a display name for the picker.
    public static final String FONT_DEFAULT = "dejavu";
    public static final String FONT_NOTO = "noto-sans-sc";
    public static final String FONT_LXGW = "lxgw-wenkai";

    private static final String[][] FONTS = {
                    { FONT_DEFAULT, "default.ttf", "DejaVu Sans" },
                    { FONT_NOTO, "fonts/NotoSansSC-Regular.ttf", "Noto Sans SC" },
                    { FONT_LXGW, "fonts/LXGWWenKai-Regular.ttf", "LXGW WenKai" },
    };

    private AppSettings() {
    }

    private static SharedPreferences prefs(Context c) {
        return c.getSharedPreferences(PREFS, Context.MODE_PRIVATE);
    }

    /** Scaling filter id: linear (default), bicubic or xbrz. */
    public static String getScalingFilter(Context c) {
        SharedPreferences p = prefs(c);
        if (p.contains(KEY_SCALING_FILTER)) {
            String value = p.getString(KEY_SCALING_FILTER, "linear");
            if ("bicubic".equals(value) || "xbrz".equals(value)) {
                return value;
            }
            return "linear";
        }
        // Migrate the former on/off xBRZ switch without changing the
        // user's choice on the first launch after this update.
        return p.getBoolean(KEY_SHARPNESS, false) ? "xbrz" : "linear";
    }

    public static void setScalingFilter(Context c, String filter) {
        prefs(c).edit().putString(KEY_SCALING_FILTER, filter).apply();
    }

    /** Selected game font id; see FONTS for the valid values. */
    public static String getFont(Context c) {
        String value = prefs(c).getString(KEY_FONT, FONT_DEFAULT);
        return fontAsset(value) != null ? value : FONT_DEFAULT;
    }

    public static void setFont(Context c, String id) {
        prefs(c).edit().putString(KEY_FONT, id).apply();
    }

    /** Bundled asset path for a font id, or null for an unknown id. */
    public static String fontAsset(String id) {
        for (String[] f : FONTS) {
            if (f[0].equals(id)) {
                return f[1];
            }
        }
        return null;
    }

    /** Display name for a font id ("DejaVu Sans" style), or the id. */
    public static String fontName(String id) {
        for (String[] f : FONTS) {
            if (f[0].equals(id)) {
                return f[2];
            }
        }
        return id;
    }

    /** All valid font ids in picker order. */
    public static String[] fontIds() {
        String[] ids = new String[FONTS.length];
        for (int i = 0; i < FONTS.length; i++) {
            ids[i] = FONTS[i][0];
        }
        return ids;
    }

    /** App theme: "system" (default), "light" or "dark". */
    public static String getTheme(Context c) {
        String value = prefs(c).getString(KEY_THEME, "system");
        return "light".equals(value) || "dark".equals(value) ? value : "system";
    }

    public static void setTheme(Context c, String theme) {
        prefs(c).edit().putString(KEY_THEME, theme).apply();
    }

    /** Maps a theme value onto an AppCompatDelegate night mode. */
    public static int themeNightMode(String theme) {
        if ("light".equals(theme)) {
            return AppCompatDelegate.MODE_NIGHT_NO;
        }
        if ("dark".equals(theme)) {
            return AppCompatDelegate.MODE_NIGHT_YES;
        }
        return AppCompatDelegate.MODE_NIGHT_FOLLOW_SYSTEM;
    }

    /** Wipes every setting back to its default (the reset row). */
    public static void reset(Context c) {
        prefs(c).edit().clear().apply();
    }
}
