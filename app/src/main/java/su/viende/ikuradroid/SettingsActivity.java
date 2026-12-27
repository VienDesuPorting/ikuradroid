package su.viende.ikuradroid;

import android.content.ActivityNotFoundException;
import android.content.DialogInterface;
import android.content.Intent;
import android.content.res.Configuration;
import android.graphics.Typeface;
import android.net.Uri;
import android.os.Bundle;
import android.view.LayoutInflater;
import android.view.View;
import android.widget.ImageButton;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.RadioButton;
import android.widget.ScrollView;
import android.widget.TextView;
import android.widget.Toast;

import androidx.appcompat.app.AppCompatActivity;
import androidx.appcompat.app.AppCompatDelegate;
import androidx.core.graphics.Insets;
import androidx.core.view.ViewCompat;
import androidx.core.view.WindowCompat;
import androidx.core.view.WindowInsetsCompat;
import androidx.core.view.WindowInsetsControllerCompat;

import com.google.android.material.dialog.MaterialAlertDialogBuilder;

import java.io.File;
import java.io.RandomAccessFile;
import java.nio.charset.StandardCharsets;

/**
 * The settings screen: grouped option rows (scaling filter, game font,
 * app theme) plus the application rows (share the last-run log, check
 * for updates, reset). Every choice row carries a circular "?" button
 * that opens an explanation dialog, and the font picker renders name
 * and sample line in the faces themselves via Typeface.
 *
 * The stored values live in AppSettings; they travel to the engine as
 * launch arguments or as the default.ttf copied into the game folder,
 * so everything here applies on the next game start.
 */
public class SettingsActivity extends AppCompatActivity {

    /** Fixed path the engine log is written to (see SDLActivity). */
    private static final String LOG_NAME = "last-run.log";

    /** Share at most this many bytes of the log; older runs are cut. */
    private static final int LOG_TAIL_BYTES = 256 * 1024;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        // Same appearance fix as the other launcher activities:
        // this screen is edge-to-edge as well (applyInsets pads the app
        // bar under the bars) but never called setDecorFitsSystemWindows,
        // so it was missed by the appearance sweep - enforced edge-to-edge on
        // Android 15 ignores the windowLightStatusBar theme attribute,
        // leaving the status bar icons white on the light theme.
        // The uiMode check also reacts to the in-app theme toggle:
        // setDefaultNightMode recreates the activity with the new mode.
        boolean night = (getResources().getConfiguration().uiMode
                        & Configuration.UI_MODE_NIGHT_MASK)
                        == Configuration.UI_MODE_NIGHT_YES;
        WindowInsetsControllerCompat insetsController =
                        WindowCompat.getInsetsController(getWindow(),
                                        getWindow().getDecorView());
        insetsController.setAppearanceLightStatusBars(!night);
        insetsController.setAppearanceLightNavigationBars(!night);
        setContentView(R.layout.activity_settings);
        applyInsets();
        ((ImageButton) findViewById(R.id.settings_back))
                        .setOnClickListener(new View.OnClickListener() {
                @Override
                public void onClick(View v) {
                        finish();
                }
        });
        buildSections();
    }

    /** Edge-to-edge insets, the same way MainActivity pads its app bar. */
    private void applyInsets() {
        View root = findViewById(R.id.settings_root);
        final View appbar = findViewById(R.id.settings_appbar);
        if (root == null) {
                return;
        }
        ViewCompat.setOnApplyWindowInsetsListener(root,
                        new androidx.core.view.OnApplyWindowInsetsListener() {
                @Override
                public WindowInsetsCompat onApplyWindowInsets(View v,
                                WindowInsetsCompat windowInsets) {
                        Insets bars = windowInsets.getInsets(
                                        WindowInsetsCompat.Type.systemBars());
                        if (appbar != null) {
                                appbar.setPadding(0, bars.top, 0, 0);
                        }
                        v.setPadding(0, 0, 0, bars.bottom);
                        return WindowInsetsCompat.CONSUMED;
                }
        });
    }

    /** Rebuilds every section; called again after each pick to refresh values. */
    private void buildSections() {
        LinearLayout graphics = section(R.id.settings_section_graphics);
        LinearLayout font = section(R.id.settings_section_font);
        LinearLayout appearance = section(R.id.settings_section_appearance);
        LinearLayout app = section(R.id.settings_section_app);

        addChoiceRow(graphics, R.drawable.ic_menu_settings,
                        R.string.scaling_filter_label,
                        filterLabel(AppSettings.getScalingFilter(this)),
                        new View.OnClickListener() {
                @Override
                public void onClick(View v) {
                        showFilterDialog();
                }
        }, new View.OnClickListener() {
                @Override
                public void onClick(View v) {
                        showHelp(R.string.scaling_filter_help_title,
                                        R.string.scaling_filter_help_text);
                }
        });

        addChoiceRow(font, R.drawable.ic_row_font,
                        R.string.font_label,
                        AppSettings.fontName(AppSettings.getFont(this)),
                        new View.OnClickListener() {
                @Override
                public void onClick(View v) {
                        showFontDialog();
                }
        }, new View.OnClickListener() {
                @Override
                public void onClick(View v) {
                        showHelp(R.string.font_help_title,
                                        R.string.font_help_text);
                }
        });

        addChoiceRow(appearance, R.drawable.ic_row_theme,
                        R.string.theme_label,
                        themeLabel(AppSettings.getTheme(this)),
                        new View.OnClickListener() {
                @Override
                public void onClick(View v) {
                        showThemeDialog();
                }
        }, new View.OnClickListener() {
                @Override
                public void onClick(View v) {
                        showHelp(R.string.theme_help_title,
                                        R.string.theme_help_text);
                }
        });

        addChoiceRow(app, R.drawable.ic_row_share,
                        R.string.share_log, null,
                        new View.OnClickListener() {
                @Override
                public void onClick(View v) {
                        shareLog();
                }
        }, null);

        addChoiceRow(app, R.drawable.ic_row_update,
                        R.string.check_updates, null,
                        new View.OnClickListener() {
                @Override
                public void onClick(View v) {
                        openReleases();
                }
        }, null);

        addChoiceRow(app, R.drawable.ic_row_reset,
                        R.string.reset_settings, null,
                        new View.OnClickListener() {
                @Override
                public void onClick(View v) {
                        confirmReset();
                }
        }, null);
    }

    /** Clears a section container and returns it ready for rows. */
    private LinearLayout section(int containerId) {
        LinearLayout c = (LinearLayout) findViewById(containerId);
        c.removeAllViews();
        return c;
    }

    /**
     * One option row: icon + title, the current value as the subtitle
     * and (optionally) a "?" button with an explanation dialog.
     */
    private void addChoiceRow(LinearLayout section, int iconRes, int titleRes,
                    String value, View.OnClickListener click,
                    View.OnClickListener help) {
        LinearLayout row = (LinearLayout) LayoutInflater.from(this)
                        .inflate(R.layout.settings_row, section, false);
        ((ImageView) row.findViewById(R.id.settings_icon))
                        .setImageResource(iconRes);
        ((TextView) row.findViewById(R.id.settings_text)).setText(titleRes);
        TextView sub = (TextView) row.findViewById(R.id.settings_sub);
        if (value == null) {
                sub.setVisibility(View.GONE);
        } else {
                sub.setVisibility(View.VISIBLE);
                sub.setText(value);
        }
        row.setOnClickListener(click);
        View helpButton = row.findViewById(R.id.settings_help);
        if (help == null) {
                helpButton.setVisibility(View.GONE);
        } else {
                helpButton.setOnClickListener(help);
        }
        section.addView(row);
    }

    /** The "?" explanation dialog. */
    private void showHelp(int titleRes, int textRes) {
        new MaterialAlertDialogBuilder(this)
                        .setTitle(titleRes)
                        .setMessage(textRes)
                        .setPositiveButton(android.R.string.ok, null)
                        .show();
    }

    /** Filter labels: preference value -> localized picker label. */
    private String filterLabel(String filter) {
        if ("bicubic".equals(filter)) {
                return getString(R.string.scaling_filter_bicubic);
        }
        if ("xbrz".equals(filter)) {
                return getString(R.string.scaling_filter_xbrz);
        }
        return getString(R.string.scaling_filter_linear);
    }

    private void showFilterDialog() {
        final String[] values = { "linear", "bicubic", "xbrz" };
        CharSequence[] labels = {
                        getString(R.string.scaling_filter_linear),
                        getString(R.string.scaling_filter_bicubic),
                        getString(R.string.scaling_filter_xbrz)
        };
        int selected = 0;
        String current = AppSettings.getScalingFilter(this);
        for (int i = 0; i < values.length; i++) {
                if (values[i].equals(current)) {
                        selected = i;
                        break;
                }
        }
        new MaterialAlertDialogBuilder(this)
                        .setTitle(R.string.scaling_filter_label)
                        .setSingleChoiceItems(labels, selected,
                                        new DialogInterface.OnClickListener() {
                        @Override
                        public void onClick(DialogInterface dialog, int which) {
                                AppSettings.setScalingFilter(
                                                SettingsActivity.this,
                                                values[which]);
                                dialog.dismiss();
                                buildSections();
                        }
                        })
                        .setNegativeButton(android.R.string.cancel, null)
                        .show();
    }

    /** Theme labels: preference value -> localized picker label. */
    private String themeLabel(String theme) {
        if ("light".equals(theme)) {
                return getString(R.string.theme_light);
        }
        if ("dark".equals(theme)) {
                return getString(R.string.theme_dark);
        }
        return getString(R.string.theme_system);
    }

    private void showThemeDialog() {
        final String[] values = { "system", "light", "dark" };
        CharSequence[] labels = {
                        getString(R.string.theme_system),
                        getString(R.string.theme_light),
                        getString(R.string.theme_dark)
        };
        int selected = 0;
        String current = AppSettings.getTheme(this);
        for (int i = 0; i < values.length; i++) {
                if (values[i].equals(current)) {
                        selected = i;
                        break;
                }
        }
        new MaterialAlertDialogBuilder(this)
                        .setTitle(R.string.theme_label)
                        .setSingleChoiceItems(labels, selected,
                                        new DialogInterface.OnClickListener() {
                        @Override
                        public void onClick(DialogInterface dialog, int which) {
                                String theme = values[which];
                                AppSettings.setTheme(SettingsActivity.this, theme);
                                AppCompatDelegate.setDefaultNightMode(
                                                AppSettings.themeNightMode(theme));
                                dialog.dismiss();
                                buildSections();
                        }
                        })
                        .setNegativeButton(android.R.string.cancel, null)
                        .show();
    }

    /**
     * The font picker: every entry shows its name and a sample line
     * (kana, kanji, Cyrillic, Latin, digits) rendered in the very face
     * the engine will load, plus a radio mark on the current choice.
     */
    private void showFontDialog() {
        LinearLayout list = new LinearLayout(this);
        list.setOrientation(LinearLayout.VERTICAL);
        final String[] ids = AppSettings.fontIds();
        final String current = AppSettings.getFont(this);
        final androidx.appcompat.app.AlertDialog[] holder =
                        new androidx.appcompat.app.AlertDialog[1];
        for (final String id : ids) {
            LinearLayout row = (LinearLayout) LayoutInflater.from(this)
                            .inflate(R.layout.font_row, list, false);
            TextView name = (TextView) row.findViewById(R.id.font_row_name);
            TextView sample = (TextView) row.findViewById(R.id.font_row_sample);
            Typeface face = null;
            try {
                face = Typeface.createFromAsset(getAssets(),
                                AppSettings.fontAsset(id));
            } catch (Exception e) {
                // preview falls back to the system face; the file itself
                // still installs normally
            }
            if (face != null) {
                name.setTypeface(face);
                sample.setTypeface(face);
            }
            name.setText(AppSettings.fontName(id));
            sample.setText(R.string.font_sample);
            ((RadioButton) row.findViewById(R.id.font_row_radio))
                            .setChecked(id.equals(current));
            row.setOnClickListener(new View.OnClickListener() {
                @Override
                public void onClick(View v) {
                    AppSettings.setFont(SettingsActivity.this, id);
                    // The BGI/Ethornell exception travels with the pick
                    // itself: the choice takes effect for every engine
                    // but that one (a BGI folder's own font is the face
                    // its localized scripts were tuned against),
                    // so the tap answers with a notice instead of a
                    // silent no-op the user cannot explain.
                    Toast.makeText(SettingsActivity.this,
                                    R.string.font_bgi_note,
                                    Toast.LENGTH_LONG).show();
                    if (holder[0] != null) {
                        holder[0].dismiss();
                    }
                    buildSections();
                }
            });
            list.addView(row);
        }
        ScrollView scroll = new ScrollView(this);
        scroll.addView(list);
        holder[0] = new MaterialAlertDialogBuilder(this)
                        .setTitle(R.string.font_picker_title)
                        .setView(scroll)
                        .setNegativeButton(android.R.string.cancel, null)
                        .show();
    }

    /** Shares the engine log of the last game run as plain text. */
    private void shareLog() {
        File dir = getExternalFilesDir(null);
        File log = dir == null ? null : new File(dir, LOG_NAME);
        if (log == null || !log.exists() || log.length() == 0) {
            Toast.makeText(this, R.string.share_log_empty,
                            Toast.LENGTH_SHORT).show();
            return;
        }
        String text = readTail(log);
        if (text.length() == 0) {
            Toast.makeText(this, R.string.share_log_empty,
                            Toast.LENGTH_SHORT).show();
            return;
        }
        Intent send = new Intent(Intent.ACTION_SEND);
        send.setType("text/plain");
        send.putExtra(Intent.EXTRA_SUBJECT,
                        getString(R.string.share_log_title));
        send.putExtra(Intent.EXTRA_TEXT, text);
        startActivity(Intent.createChooser(send,
                        getString(R.string.share_log_title)));
    }

    /** Reads the log tail: at most LOG_TAIL_BYTES, cut at a line break. */
    private String readTail(File f) {
        try {
            RandomAccessFile raf = new RandomAccessFile(f, "r");
            try {
                long len = raf.length();
                long start = Math.max(0, len - LOG_TAIL_BYTES);
                raf.seek(start);
                byte[] buf = new byte[(int) (len - start)];
                raf.readFully(buf);
                String s = new String(buf, StandardCharsets.UTF_8);
                int nl = s.indexOf('\n'); // drop the half-cut first line
                return start > 0 && nl >= 0 ? s.substring(nl + 1) : s;
            } finally {
                raf.close();
            }
        } catch (Exception e) {
            return "";
        }
    }

    /** Opens the GitHub releases page in the browser. */
    private void openReleases() {
        try {
            startActivity(new Intent(Intent.ACTION_VIEW,
                            Uri.parse(getString(R.string.updates_url))));
        } catch (ActivityNotFoundException e) {
            // No browser on the device: show the address so it can be
            // copied at least.
            Toast.makeText(this, getString(R.string.updates_url),
                            Toast.LENGTH_LONG).show();
        }
    }

    /** Reset: confirmation, wipe, theme back to system, rows refreshed. */
    private void confirmReset() {
        new MaterialAlertDialogBuilder(this)
                        .setTitle(R.string.reset_confirm_title)
                        .setMessage(R.string.reset_confirm_text)
                        .setPositiveButton(android.R.string.ok,
                                        new DialogInterface.OnClickListener() {
                        @Override
                        public void onClick(DialogInterface dialog, int which) {
                                AppSettings.reset(SettingsActivity.this);
                                AppCompatDelegate.setDefaultNightMode(
                                                AppSettings.themeNightMode(
                                                                AppSettings.getTheme(SettingsActivity.this)));
                                buildSections();
                                Toast.makeText(SettingsActivity.this,
                                                R.string.reset_done,
                                                Toast.LENGTH_SHORT).show();
                        }
                        })
                        .setNegativeButton(android.R.string.cancel, null)
                        .show();
    }
}
