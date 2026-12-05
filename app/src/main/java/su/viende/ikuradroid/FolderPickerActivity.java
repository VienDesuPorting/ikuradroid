package su.viende.ikuradroid;

import java.io.File;
import java.util.ArrayList;
import java.util.Collections;
import java.util.Comparator;
import java.util.HashMap;
import java.util.List;
import java.util.Map;

import android.content.Intent;
import android.content.res.Configuration;
import android.os.Bundle;
import android.os.Environment;
import android.os.Parcelable;
import android.view.LayoutInflater;
import android.view.MenuItem;
import android.view.View;
import android.view.ViewGroup;
import android.widget.TextView;

import androidx.annotation.NonNull;
import androidx.appcompat.app.AppCompatActivity;
import androidx.core.graphics.Insets;
import androidx.core.view.ViewCompat;
import androidx.core.view.WindowCompat;
import androidx.core.view.WindowInsetsCompat;
import androidx.core.view.WindowInsetsControllerCompat;
import androidx.recyclerview.widget.LinearLayoutManager;
import androidx.recyclerview.widget.RecyclerView;

import com.google.android.material.appbar.MaterialToolbar;
import com.google.android.material.button.MaterialButton;

/**
 * In-app folder browser that replaces the Storage Access Framework picker.
 *
 * Lists real directories under the primary shared storage; folders
 * matching an engine signature (GameLibrary.isGameFolder) are badged -
 * the verdict is computed off the UI thread while a folder loads (see
 * FolderAdapter.rescan), never while a row binds. The selected path is
 * returned to MainActivity, which stores it as the library root - the
 * engine then reads game files from these real paths directly.
 *
 * The toolbar home button navigates one level up; upward navigation stops
 * at the storage root. Selecting the currently browsed folder is always
 * allowed: a game folder directly, its parent library folder, anything in
 * between works (GameLibrary scans the root and one level below it).
 */
public class FolderPickerActivity extends AppCompatActivity {

    public static final String EXTRA_PATH = "picked_path";

    private static final String STATE_CURRENT_DIR = "current_dir";

    private File currentDir;
    private FolderAdapter adapter;
    private View emptyView;
    private RecyclerView list;

    /** Bumped on every rescan; results of stale workers are dropped. */
    private int rescanSerial;

    /** List scroll position per visited directory, so navigating back
     * up returns to the same spot instead of the top of a long list. */
    private final Map<String, Parcelable> scrollStates = new HashMap<>();

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        WindowCompat.setDecorFitsSystemWindows(getWindow(), false);
        // Same as MainActivity: enforced edge-to-edge ignores the
        // windowLightStatusBar theme attribute, so the status/nav bar
        // icon appearance is set explicitly.
        boolean night = (getResources().getConfiguration().uiMode
                        & Configuration.UI_MODE_NIGHT_MASK)
                        == Configuration.UI_MODE_NIGHT_YES;
        WindowInsetsControllerCompat insetsController =
                        WindowCompat.getInsetsController(getWindow(),
                                        getWindow().getDecorView());
        insetsController.setAppearanceLightStatusBars(!night);
        insetsController.setAppearanceLightNavigationBars(!night);
        setContentView(R.layout.activity_folder_picker);
        applyInsets();

        MaterialToolbar toolbar = (MaterialToolbar) findViewById(R.id.toolbar);
        setSupportActionBar(toolbar);
        if (getSupportActionBar() != null) {
            getSupportActionBar().setTitle(R.string.picker_title);
            getSupportActionBar().setDisplayHomeAsUpEnabled(true);
        }

        list = (RecyclerView) findViewById(R.id.folder_list);
        list.setLayoutManager(new LinearLayoutManager(this));
        adapter = new FolderAdapter();
        list.setAdapter(adapter);

        emptyView = findViewById(R.id.picker_empty);
        MaterialButton selectButton = (MaterialButton) findViewById(R.id.button_select);
        selectButton.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                selectCurrent();
            }
        });

        File restored = savedInstanceState == null ? null
                : (File) savedInstanceState.getSerializable(STATE_CURRENT_DIR);
        if (restored != null && restored.isDirectory()) {
            currentDir = restored;
        } else {
            currentDir = startDirectory();
        }
        show();
    }

    private static File startDirectory() {
        File storage = Environment.getExternalStorageDirectory();
        if (storage == null || !storage.isDirectory()) {
            storage = new File("/storage/emulated/0");
        }
        return storage;
    }

    @Override
    protected void onSaveInstanceState(Bundle outState) {
        super.onSaveInstanceState(outState);
        outState.putSerializable(STATE_CURRENT_DIR, currentDir);
    }

    // ------------------------------------------------------------------
    // Edge-to-edge insets (Material 3)
    // ------------------------------------------------------------------

    private void applyInsets() {
        View root = findViewById(R.id.picker_root);
        View appbar = findViewById(R.id.appbar);
        if (root == null) {
            return;
        }
        ViewCompat.setOnApplyWindowInsetsListener(root, new androidx.core.view.OnApplyWindowInsetsListener() {
            @Override
            public WindowInsetsCompat onApplyWindowInsets(View v, WindowInsetsCompat windowInsets) {
                Insets bars = windowInsets.getInsets(WindowInsetsCompat.Type.systemBars());
                if (appbar != null) {
                    appbar.setPadding(0, bars.top, 0, 0);
                }
                v.setPadding(0, 0, 0, bars.bottom);
                return WindowInsetsCompat.CONSUMED;
            }
        });
    }

    // ------------------------------------------------------------------
    // Navigation
    // ------------------------------------------------------------------

    private void show() {
        if (getSupportActionBar() != null) {
            getSupportActionBar().setSubtitle(currentDir.getAbsolutePath());
        }
        adapter.rescan();
    }

    private void navigate(File dir) {
        scrollStates.put(currentDir.getAbsolutePath(),
                        list.getLayoutManager().onSaveInstanceState());
        currentDir = dir;
        show();
    }

    private void up() {
        if (currentDir.equals(startDirectory())) {
            return;
        }
        File parent = currentDir.getParentFile();
        if (parent != null && parent.canRead()) {
            navigate(parent);
        }
    }

    private void selectCurrent() {
        Intent data = new Intent();
        data.putExtra(EXTRA_PATH, currentDir.getAbsolutePath());
        setResult(RESULT_OK, data);
        finish();
    }

    @Override
    public boolean onOptionsItemSelected(MenuItem item) {
        if (item.getItemId() == android.R.id.home) {
            up();
            return true;
        }
        return super.onOptionsItemSelected(item);
    }

    // ------------------------------------------------------------------
    // Adapter
    // ------------------------------------------------------------------

    /** One browser row: a folder plus its engine-detection verdict. */
    private static class Entry {
        final File dir;
        final boolean game;

        Entry(File dir, boolean game) {
            this.dir = dir;
            this.game = game;
        }
    }

    private class FolderAdapter extends RecyclerView.Adapter<FolderAdapter.Holder> {

        private final List<Entry> entries = new ArrayList<>();

        /**
         * Loads the current directory off the UI thread. Listing it and
         * probing every child for an engine signature used to run in
         * onBindViewHolder on the main thread, so a folder with
         * thousands of entries froze the list solid and eventually
         * ANR-killed the app; a bound row now only reads the verdict
         * precomputed here. The serial drops results of workers that
         * lost the race against a newer navigation.
         */
        void rescan() {
            final int serial = ++rescanSerial;
            final File dir = currentDir;
            entries.clear();
            notifyDataSetChanged();
            new Thread(new Runnable() {
                @Override
                public void run() {
                    final ArrayList<Entry> result = new ArrayList<>();
                    File[] children = dir.listFiles();
                    if (children != null) {
                        for (File f : children) {
                            if (f.isDirectory() && !f.getName().startsWith(".")) {
                                result.add(new Entry(f, GameLibrary.isGameFolder(f)));
                            }
                        }
                        Collections.sort(result, new Comparator<Entry>() {
                            @Override
                            public int compare(Entry a, Entry b) {
                                return a.dir.getName()
                                        .compareToIgnoreCase(b.dir.getName());
                            }
                        });
                    }
                    runOnUiThread(new Runnable() {
                        @Override
                        public void run() {
                            if (serial != rescanSerial) {
                                return; // a newer rescan took over
                            }
                            entries.clear();
                            entries.addAll(result);
                            boolean empty = entries.isEmpty();
                            emptyView.setVisibility(empty ? View.VISIBLE : View.GONE);
                            list.setVisibility(empty ? View.GONE : View.VISIBLE);
                            notifyDataSetChanged();
                            Parcelable saved = scrollStates.get(
                                            dir.getAbsolutePath());
                            if (saved != null) {
                                list.getLayoutManager().onRestoreInstanceState(saved);
                            }
                        }
                    });
                }
            }).start();
        }

        @NonNull
        @Override
        public Holder onCreateViewHolder(@NonNull ViewGroup parent, int viewType) {
            View v = LayoutInflater.from(parent.getContext())
                    .inflate(R.layout.folder_item, parent, false);
            return new Holder(v);
        }

        @Override
        public void onBindViewHolder(@NonNull Holder holder, int position) {
            final Entry entry = entries.get(position);
            holder.name.setText(entry.dir.getName());
            holder.badge.setVisibility(entry.game ? View.VISIBLE : View.GONE);
            holder.itemView.setOnClickListener(new View.OnClickListener() {
                @Override
                public void onClick(View v) {
                    navigate(entry.dir);
                }
            });
        }

        @Override
        public int getItemCount() {
            return entries.size();
        }

        class Holder extends RecyclerView.ViewHolder {
            final TextView name;
            final TextView badge;

            Holder(View v) {
                super(v);
                name = (TextView) v.findViewById(R.id.folder_name);
                badge = (TextView) v.findViewById(R.id.folder_badge);
            }
        }
    }
}
