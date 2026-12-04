package su.viende.ikuradroid;

import java.io.File;
import java.util.ArrayList;
import java.util.Locale;

import android.Manifest;
import android.content.DialogInterface;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.graphics.Bitmap;
import android.graphics.Color;
import android.graphics.drawable.ColorDrawable;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Environment;
import android.provider.Settings;
import android.util.Log;
import android.view.Gravity;
import android.view.LayoutInflater;
import android.view.View;
import android.view.ViewGroup;
import android.widget.EditText;
import android.widget.FrameLayout;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.PopupWindow;
import android.widget.ScrollView;
import android.widget.TextView;
import android.widget.Toast;

import androidx.appcompat.app.AlertDialog;
import androidx.appcompat.app.AppCompatActivity;
import androidx.core.app.ActivityCompat;
import androidx.core.content.ContextCompat;
import androidx.core.graphics.Insets;
import androidx.core.view.ViewCompat;
import androidx.core.view.WindowCompat;
import androidx.core.view.WindowInsetsCompat;
import androidx.recyclerview.widget.GridLayoutManager;
import androidx.recyclerview.widget.RecyclerView;

import com.google.android.material.appbar.MaterialToolbar;
import com.google.android.material.bottomsheet.BottomSheetDialog;
import com.google.android.material.dialog.MaterialAlertDialogBuilder;

public class MainActivity extends AppCompatActivity
{
        /** Single logcat tag for the whole VNDB cover pipeline. */
        private static final String LOG_TAG = "VndbCover";

        private static final int REQUEST_PICK_FOLDER = 42;
        private static final int REQUEST_STORAGE_ACCESS = 43;

        private RunAdapter ra;
        private View mEmptyState;
        private volatile boolean autoCoverRunning;
        // Action to rerun once storage access has been granted
        private Runnable mPendingAfterGrant;

        @Override
        protected void onCreate(Bundle savedInstanceState) {
                super.onCreate(savedInstanceState);

                // Edge-to-edge on every supported version.
                WindowCompat.setDecorFitsSystemWindows(getWindow(), false);
                setContentView(R.layout.main);
                applyInsets();

                MaterialToolbar toolbar = (MaterialToolbar) findViewById(R.id.toolbar);
                setSupportActionBar(toolbar);
                if (getSupportActionBar() != null) {
                        getSupportActionBar().setTitle(R.string.app_name);
                        // Branding of the 2026 revival; the original visual_android VK
                        // public is an independent project (see README / Provenance).
                        getSupportActionBar().setSubtitle("VienDesu! Porting Team");
                }

                // The app-bar menu is a hand-rolled popup in the tile
                // context menu style; the stock overflow looked alien next
                // to it (and carried no icons)
                View moreButton = findViewById(R.id.menu_more);
                if (moreButton != null) {
                        moreButton.setOnClickListener(new View.OnClickListener() {
                                @Override
                                public void onClick(View v) {
                                        showToolbarMenu(v);
                                }
                        });
                }

                final RecyclerView recyclerView = (RecyclerView) findViewById(R.id.my_recycler_view);
                recyclerView.setLayoutManager(new GridLayoutManager(this, spanCountForLibrary()));
                ra = new RunAdapter(new RunAdapter.OnGameClickListener() {
                        @Override
                        public void onGameClick(RunItem item) {
                                onGameClicked(item);
                        }
                }, new RunAdapter.OnGameLongClickListener() {
                        @Override
                        public void onGameLongClick(RunItem item, View anchor) {
                                showGameContextMenu(item, anchor);
                        }
                });
                recyclerView.setAdapter(ra);

                mEmptyState = findViewById(R.id.empty_state);
                View pickButton = findViewById(R.id.button_pick_folder);
                if (pickButton != null) {
                        pickButton.setOnClickListener(new View.OnClickListener() {
                                @Override
                                public void onClick(View v) {
                                        pickFolder();
                                }
                        });
                }
        }

        // ------------------------------------------------------------------
        // Edge-to-edge insets (Material 3)
        // ------------------------------------------------------------------

        private void applyInsets() {
                View root = findViewById(R.id.main_root);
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
        // Library scanning
        // ------------------------------------------------------------------

        private void rescanLibrary() {
                new Thread(new Runnable() {
                        @Override
                        public void run() {
                                // Storage scans are slow; the scan runs off the UI thread
                                final ArrayList<RunItem> dataset = GameLibrary.scan(MainActivity.this);
                                runOnUiThread(new Runnable() {
                                        @Override
                                        public void run() {
                                                if (ra == null) {
                                                        return;
                                                }
                                                ra.swapArray(dataset);
                                                ra.notifyDataSetChanged();
                                                updateEmptyState();
                                                // New tiles without a cover
                                                // get one silent VNDB try
                                                startAutoCoverFetch();
                                        }
                                });
                        }
                }).start();
        }

        private void updateEmptyState() {
                if (mEmptyState == null || ra == null) {
                        return;
                }
                boolean empty = ra.getItemCount() == 0;
                mEmptyState.setVisibility(empty ? View.VISIBLE : View.GONE);
                findViewById(R.id.my_recycler_view).setVisibility(empty ? View.GONE : View.VISIBLE);
        }

        /**
         * Library columns from the available width (about 160 dp per
         * tile): two on a phone, three or four on tablets and in
         * landscape - instead of a hardcoded count for every device.
         */
        private int spanCountForLibrary() {
                float density = getResources().getDisplayMetrics().density;
                float widthDp = getResources().getDisplayMetrics().widthPixels / density;
                return Math.max(2, Math.min(4, (int) (widthDp / 160f)));
        }

        // ------------------------------------------------------------------
        // Game launch
        // ------------------------------------------------------------------

        private void onGameClicked(final RunItem item) {
                if (item == null) {
                        return;
                }
                // Real folder first; the legacy app-private copy as a fallback
                String path = item.getSourcePath() != null ? item.getSourcePath() : item.getInstalledPath();
                if (path == null) {
                        return;
                }
                launchGame(path);
        }

        private void launchGame(String gamePath) {
                File game = new File(gamePath);
                if (!game.isDirectory()) {
                        Toast.makeText(this, R.string.game_gone, Toast.LENGTH_LONG).show();
                        return;
                }
                GameFontInstaller.ensureFont(this, game.getAbsolutePath());
                // The engine contract (sdl_main.c): chdir(fpath + "/" + fname),
                // saves keep going to the app-private files root.
                Intent intent = new Intent(this, org.libsdl.app.SDLActivity.class);
                intent.putExtra("fname", game.getName());
                intent.putExtra("fpath", game.getParent());

                // Linear is SDL's default. Experimental filters are passed
                // explicitly and take effect on the next game launch.
                String filter = getScalingFilter();
                if (!"linear".equals(filter)) {
                        intent.putExtra("upscale", filter);
                }
                startActivity(intent);
        }

        // ------------------------------------------------------------------
        // Storage access (real paths instead of SAF)
        // ------------------------------------------------------------------

        private boolean hasStorageAccess() {
                if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
                        return Environment.isExternalStorageManager();
                }
                return ContextCompat.checkSelfPermission(this,
                                Manifest.permission.READ_EXTERNAL_STORAGE) == PackageManager.PERMISSION_GRANTED
                                && ContextCompat.checkSelfPermission(this,
                                Manifest.permission.WRITE_EXTERNAL_STORAGE) == PackageManager.PERMISSION_GRANTED;
        }

        /** Runs the action now, or after the user grants storage access. */
        private void ensureStorageAccess(Runnable action) {
                if (hasStorageAccess()) {
                        action.run();
                        return;
                }
                mPendingAfterGrant = action;
                if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
                        new MaterialAlertDialogBuilder(this)
                                        .setTitle(R.string.storage_access_title)
                                        .setMessage(R.string.storage_access_message)
                                        .setPositiveButton(android.R.string.ok, new DialogInterface.OnClickListener() {
                                                @Override
                                                public void onClick(DialogInterface dialog, int which) {
                                                        requestAllFilesAccess();
                                                }
                                        })
                                        .setNegativeButton(android.R.string.cancel, null)
                                        .show();
                } else {
                        ActivityCompat.requestPermissions(this, new String[] {
                                        Manifest.permission.READ_EXTERNAL_STORAGE,
                                        Manifest.permission.WRITE_EXTERNAL_STORAGE },
                                        REQUEST_STORAGE_ACCESS);
                }
        }

        private void requestAllFilesAccess() {
                try {
                        Intent intent = new Intent(
                                        Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION,
                                        Uri.parse("package:" + getPackageName()));
                        startActivity(intent);
                        return;
                } catch (Exception e) {
                        // Some builds do not resolve the app-specific screen -
                        // fall back to the generic all-files-access list
                }
                try {
                        startActivity(new Intent(Settings.ACTION_MANAGE_ALL_FILES_ACCESS_PERMISSION));
                } catch (Exception e) {
                        Toast.makeText(this, R.string.storage_settings_unavailable,
                                        Toast.LENGTH_LONG).show();
                }
        }

        @Override
        public void onRequestPermissionsResult(int requestCode, String[] permissions, int[] grantResults) {
                super.onRequestPermissionsResult(requestCode, permissions, grantResults);
                if (requestCode != REQUEST_STORAGE_ACCESS) {
                        return;
                }
                boolean granted = grantResults.length > 0;
                for (int result : grantResults) {
                        granted &= result == PackageManager.PERMISSION_GRANTED;
                }
                if (granted && mPendingAfterGrant != null) {
                        Runnable action = mPendingAfterGrant;
                        mPendingAfterGrant = null;
                        action.run();
                } else if (!granted) {
                        Toast.makeText(this, R.string.storage_access_denied, Toast.LENGTH_LONG).show();
                }
        }

        // ------------------------------------------------------------------
        // Folder picking
        // ------------------------------------------------------------------

        private void pickFolder() {
                ensureStorageAccess(new Runnable() {
                        @Override
                        public void run() {
                                startActivityForResult(
                                                new Intent(MainActivity.this, FolderPickerActivity.class),
                                                REQUEST_PICK_FOLDER);
                        }
                });
        }

        @Override
        protected void onActivityResult(int requestCode, int resultCode, Intent data) {
                super.onActivityResult(requestCode, resultCode, data);
                String path = data == null ? null : data.getStringExtra(FolderPickerActivity.EXTRA_PATH);
                if (requestCode != REQUEST_PICK_FOLDER || path == null) {
                        return;
                }
                // Every pick adds another root; re-picking a folder also
                // puts back the titles the user removed from the list
                GameLibrary.addRootPath(this, path);
                GameLibrary.unhideUnder(this, path);
                rescanLibrary();
                offerAddAnother(path);
        }

        /**
         * After a pick: the "add one more folder" invitation. The message
         * names the games the way the library tiles will - the script
         * caption of NScripter games, the SUF title of Ikura GDL games,
         * the plain folder name only when nothing probeable exists - not
         * the raw folder name. The name resolution reads and decrypts
         * script files, so it runs off the UI thread like every other
         * library walk.
         */
        private void offerAddAnother(final String path) {
                final String folderName = new File(path).getName();
                new Thread(new Runnable() {
                        @Override
                        public void run() {
                                String resolved = GameLibrary.addedGamesLabel(
                                                                MainActivity.this, path);
                                final String label = resolved != null
                                                                && resolved.trim().length() > 0
                                                                ? resolved.trim()
                                                                : folderName;
                                runOnUiThread(new Runnable() {
                                        @Override
                                        public void run() {
                                                showAddedDialog(label);
                                        }
                                });
                        }
                }).start();
        }

        /** The invitation itself; the caller resolved the label off the
         * UI thread and this runs back on it. */
        private void showAddedDialog(String label) {
                if (isFinishing() || isDestroyed()) {
                        return;
                }
                new MaterialAlertDialogBuilder(this)
                                .setTitle(R.string.library_added_title)
                                .setMessage(getString(R.string.library_added_message, label))
                                .setPositiveButton(R.string.library_add_more,
                                                new DialogInterface.OnClickListener() {
                                        @Override
                                        public void onClick(DialogInterface dialog, int which) {
                                                pickFolder();
                                        }
                                })
                                .setNegativeButton(android.R.string.ok, null)
                                .show();
        }

        // ------------------------------------------------------------------
        // Long-press context menu (remove from list / delete from device)
        // ------------------------------------------------------------------

        private void showGameContextMenu(final RunItem item, View anchor) {
                if (item == null) {
                        return;
                }
                // Hand-rolled popup instead of the stock PopupMenu: the menu
                // opens BELOW the tile on a compact rounded panel
                // (game_context_popup.xml + bg_game_context.xml)
                final View content = LayoutInflater.from(this)
                                .inflate(R.layout.game_context_popup, null);
                final PopupWindow popup = new PopupWindow(content,
                                ViewGroup.LayoutParams.WRAP_CONTENT,
                                ViewGroup.LayoutParams.WRAP_CONTENT, true);
                // Transparent background keeps the rounded panel look while
                // focusable=true dismisses on an outside tap or on Back
                popup.setBackgroundDrawable(new ColorDrawable(Color.TRANSPARENT));
                popup.setElevation(getResources().getDisplayMetrics().density * 8f);
                content.findViewById(R.id.ctx_rename_row).setOnClickListener(
                                new View.OnClickListener() {
                                        @Override
                                        public void onClick(View v) {
                                                popup.dismiss();
                                                showRenameDialog(item);
                                        }
                                });
                content.findViewById(R.id.ctx_cover_row).setOnClickListener(
                                new View.OnClickListener() {
                                        @Override
                                        public void onClick(View v) {
                                                popup.dismiss();
                                                startCoverFetch(item);
                                        }
                                });
                // Removing a cover only makes sense when there is one
                final View coverRemoveRow = content.findViewById(
                                R.id.ctx_cover_remove_row);
                coverRemoveRow.setVisibility(item.getCoverPath() != null
                                ? View.VISIBLE : View.GONE);
                coverRemoveRow.setOnClickListener(new View.OnClickListener() {
                        @Override
                        public void onClick(View v) {
                                popup.dismiss();
                                removeCover(item);
                        }
                });
                content.findViewById(R.id.ctx_hide_row).setOnClickListener(
                                new View.OnClickListener() {
                                        @Override
                                        public void onClick(View v) {
                                                popup.dismiss();
                                                hideGame(item);
                                        }
                                });
                content.findViewById(R.id.ctx_delete_row).setOnClickListener(
                                new View.OnClickListener() {
                                        @Override
                                        public void onClick(View v) {
                                                popup.dismiss();
                                                confirmDeleteGame(item);
                                        }
                                });
                // Clip the row ripples to the rounded outline
                content.setClipToOutline(true);

                // Anchor the panel to the tile, never to the screen edge.
                // showAsDropDown lets the window manager clamp the popup
                // into the (edge-to-edge) display frame, which parks it on
                // the navbar whenever the tile sits on the last grid row.
                // The placement is computed against the safe area instead:
                // right below the card when it fits there, otherwise
                // flipped above the card - attached to the tile either way.
                content.measure(View.MeasureSpec.UNSPECIFIED,
                                View.MeasureSpec.UNSPECIFIED);
                final int popupWidth = content.getMeasuredWidth();
                final int popupHeight = content.getMeasuredHeight();
                final int[] anchorPos = new int[2];
                anchor.getLocationOnScreen(anchorPos);
                final int anchorLeft = anchorPos[0];
                final int anchorTop = anchorPos[1];
                final int anchorBottom = anchorPos[1] + anchor.getHeight();
                // The root view is padded by the system-bar insets
                // (applyInsets), so its padded bounds are the safe area:
                // the panel must stay inside them, clear of the navbar.
                final View root = findViewById(R.id.main_root);
                int safeLeft = anchorLeft;
                int safeTop = anchorTop;
                int safeRight = anchorLeft + anchor.getWidth();
                int safeBottom = anchorBottom;
                if (root != null) {
                        final int[] rootPos = new int[2];
                        root.getLocationOnScreen(rootPos);
                        safeLeft = rootPos[0];
                        safeTop = rootPos[1];
                        safeRight = rootPos[0] + root.getWidth();
                        safeBottom = rootPos[1] + root.getHeight()
                                        - root.getPaddingBottom();
                }
                int x = anchorLeft;
                if (x + popupWidth > safeRight) {
                        // Last column: keep the panel inside the safe frame
                        x = safeRight - popupWidth;
                }
                if (x < safeLeft) {
                        x = safeLeft;
                }
                int y;
                if (anchorBottom + popupHeight <= safeBottom) {
                        // The designed spot: right below the card
                        y = anchorBottom;
                } else {
                        // No room under the tile (last row): flip above
                        // the card, still attached to it
                        y = anchorTop - popupHeight;
                        if (y < safeTop) {
                                y = safeTop;
                        }
                }
                popup.showAtLocation(anchor, Gravity.NO_GRAVITY, x, y);
        }

        // ------------------------------------------------------------------
        // "Rename": edits the display title of a tile (JoiPlay-style
        // manual naming). The folder on disk keeps its name, so saves,
        // hidden state and re-adding the folder are unaffected. An empty
        // field returns the tile to its automatic title (the SUF name of
        // Ikura GDL games, otherwise the folder name).
        // ------------------------------------------------------------------

        private void showRenameDialog(final RunItem item) {
                final EditText input = new EditText(this);
                input.setSingleLine(true);
                String current = item.displayTitle();
                input.setText(current);
                input.setSelection(current.length());

                // Dialogs have no free padding for raw views: wrap the
                // field so the text does not touch the rounded corners
                final float density = getResources().getDisplayMetrics().density;
                final FrameLayout holder = new FrameLayout(this);
                holder.setPadding((int) (density * 24f), (int) (density * 8f),
                                (int) (density * 24f), 0);
                holder.addView(input, new FrameLayout.LayoutParams(
                                ViewGroup.LayoutParams.MATCH_PARENT,
                                ViewGroup.LayoutParams.WRAP_CONTENT));

                new MaterialAlertDialogBuilder(this)
                                .setTitle(R.string.ctx_rename_title)
                                .setMessage(R.string.ctx_rename_message)
                                .setView(holder)
                                .setPositiveButton(android.R.string.ok,
                                                new DialogInterface.OnClickListener() {
                                        @Override
                                        public void onClick(DialogInterface dialog,
                                                                        int which) {
                                                applyRename(item,
                                                                input.getText().toString());
                                        }
                                })
                                .setNegativeButton(android.R.string.cancel, null)
                                .show();
        }

        private void applyRename(RunItem item, String value) {
                String name = value == null ? "" : value.trim();
                if (name.length() == 0 || name.equals(item.getTitle())) {
                        // Blank or identical to the folder name: the
                        // automatic title (SUF name or folder) takes over
                        GameLibrary.setDisplayName(this, item.getTitle(), null);
                        item.setDisplayName(null);
                } else {
                        GameLibrary.setDisplayName(this, item.getTitle(), name);
                        item.setDisplayName(name);
                }
                // Redraw in place: re-sort by the new title, no storage walk
                ra.sortByDisplayTitle();
                ra.notifyDataSetChanged();
                // Any confirmed name is also the entry point for the
                // cover: VNDB is searched by it right away, even when the
                // name equals the folder one (no fetch on reset)
                if (name.length() > 0) {
                        startCoverFetch(item);
                }
        }

        // ------------------------------------------------------------------
        // "VNDB cover": searches VNDB (kana API, anonymous) by the tile's
        // display title - the string "Rename" sets, so manual naming and
        // cover fetching share one source of truth. One hit downloads
        // silently, several open the pick dialog, none shows a toast.
        // A confirmed match also latinizes the tile name when the current
        // one carries Japanese script (a SUF startup title, say).
        // The cover caches in the app-private files area and survives
        // rescans like the rename does; re-fetching goes through the
        // same menu row.
        // ------------------------------------------------------------------

        private void startCoverFetch(final RunItem item) {
                Toast.makeText(this, R.string.cover_searching,
                                Toast.LENGTH_SHORT).show();
                final String query = item.displayTitle();
                new Thread(new Runnable() {
                        @Override
                        public void run() {
                                // null means the request failed (its own
                                // toast); an empty list is a genuine no-hit
                                final ArrayList<VndbCover.Candidate> found =
                                                VndbCover.search(query);
                                Log.d(LOG_TAG, "manual search \"" + query
                                                + "\": " + (found == null
                                                ? "request failed"
                                                : found.size() + " hit(s)"));
                                // Pick-dialog thumbnails decode here too, so
                                // the dialog opens with everything ready
                                final Bitmap[] thumbs = new Bitmap[found == null
                                                                ? 0 : found.size()];
                                for (int i = 0; found != null
                                                                && i < found.size(); i++) {
                                        thumbs[i] = VndbCover.thumb(found.get(i));
                                }
                                runOnUiThread(new Runnable() {
                                        @Override
                                        public void run() {
                                                if (isFinishing() || isDestroyed()) {
                                                        return;
                                                }
                                                if (found == null) {
                                                        Toast.makeText(MainActivity.this,
                                                                        R.string.cover_fail,
                                                                        Toast.LENGTH_LONG).show();
                                                } else if (found.isEmpty()) {
                                                        Toast.makeText(MainActivity.this,
                                                                        getString(R.string.cover_none, query),
                                                                        Toast.LENGTH_LONG).show();
                                                } else if (found.size() == 1) {
                                                        boolean renamed =
                                                                        applyVndbTitle(item,
                                                                                        found.get(0));
                                                        downloadCover(item,
                                                                        found.get(0), renamed);
                                                } else {
                                                        showCoverPicker(item, found, thumbs);
                                                }
                                        }
                                });
                        }
                }).start();
        }

        private void showCoverPicker(final RunItem item,
                        final ArrayList<VndbCover.Candidate> candidates,
                        final Bitmap[] thumbs) {
                final LinearLayout list = new LinearLayout(this);
                list.setOrientation(LinearLayout.VERTICAL);
                LayoutInflater inflater = LayoutInflater.from(this);
                for (int i = 0; i < candidates.size(); i++) {
                        final VndbCover.Candidate candidate = candidates.get(i);
                        final View row = inflater.inflate(
                                        R.layout.cover_candidate_row, list, false);
                        ImageView thumb = (ImageView) row.findViewById(
                                        R.id.cover_thumb);
                        Bitmap bitmap = thumbs[i];
                        if (bitmap != null) {
                                thumb.setImageBitmap(bitmap);
                        }
                        TextView title = (TextView) row.findViewById(
                                        R.id.cover_candidate_title);
                        title.setText(candidate.title != null
                                                        ? candidate.title : candidate.altTitle);
                        TextView sub = (TextView) row.findViewById(
                                        R.id.cover_candidate_sub);
                        sub.setText(candidateSubtitle(candidate));
                        row.setOnClickListener(new View.OnClickListener() {
                                @Override
                                public void onClick(View v) {
                                        if (row.getTag() instanceof AlertDialog) {
                                                ((AlertDialog) row.getTag()).dismiss();
                                        }
                                        boolean renamed = applyVndbTitle(item,
                                                        candidate);
                                        downloadCover(item, candidate, renamed);
                                }
                        });
                        list.addView(row);
                }
                final ScrollView scroll = new ScrollView(this);
                scroll.addView(list);
                final AlertDialog dialog = new MaterialAlertDialogBuilder(this)
                                .setTitle(R.string.cover_pick_title)
                                .setView(scroll)
                                .setNegativeButton(android.R.string.cancel, null)
                                .show();
                // Rows close the dialog through the tag (the builder runs
                // before the dialog reference exists)
                for (int i = 0; i < list.getChildCount(); i++) {
                        list.getChildAt(i).setTag(dialog);
                }
        }

        /** "English title · 1998 · v145" style picker sub line. */
        private static String candidateSubtitle(VndbCover.Candidate candidate) {
                StringBuilder sb = new StringBuilder();
                if (candidate.altTitle != null
                                && !candidate.altTitle.equals(candidate.title)) {
                        sb.append(candidate.altTitle);
                }
                if (candidate.released != null
                                && candidate.released.length() >= 4) {
                        if (sb.length() > 0) {
                                sb.append(" · ");
                        }
                        sb.append(candidate.released.substring(0, 4));
                }
                if (candidate.vndbId != null) {
                        if (sb.length() > 0) {
                                sb.append(" · ");
                        }
                        sb.append(candidate.vndbId);
                }
                return sb.toString();
        }

        /**
         * A confirmed VNDB match also fixes the tile name when the
         * current one is not latin-script (a Japanese SUF startup title,
         * say): the VNDB main title is romanized, so a mixed-script
         * "Crescendo〜永遠だと思っていたあの頃〜…" becomes its romaji
         * form. Latin names stay untouched - a manually typed "Critical
         * Point" must not grow into "Rinkaiten ~Critical Point~".
         * Returns true when the name was changed.
         */
        private boolean applyVndbTitle(RunItem item,
                        VndbCover.Candidate candidate) {
                String title = candidate.title;
                if (title == null) {
                        return false;
                }
                title = title.trim();
                String current = item.displayTitle();
                if (title.length() == 0 || title.equals(current)
                                || GameLibrary.isLatin(current)
                                || !GameLibrary.isLatin(title)) {
                        return false;
                }
                GameLibrary.setDisplayName(this, item.getTitle(), title);
                item.setDisplayName(title);
                // Redraw in place: re-sort by the new title, no storage walk
                ra.sortByDisplayTitle();
                ra.notifyDataSetChanged();
                return true;
        }

        /**
         * @param renamed whether applyVndbTitle changed the tile name,
         *                so the toast can say both were saved
         */
        private void downloadCover(final RunItem item,
                        final VndbCover.Candidate candidate,
                        final boolean renamed) {
                new Thread(new Runnable() {
                        @Override
                        public void run() {
                                final File cover = VndbCover.download(
                                                MainActivity.this, item.getTitle(), candidate);
                                if (cover == null) {
                                        Log.d(LOG_TAG, "cover download failed for \""
                                                        + item.getTitle() + "\"");
                                } else {
                                        Log.i(LOG_TAG, "cover saved for \""
                                                        + item.getTitle() + "\"");
                                }
                                runOnUiThread(new Runnable() {
                                        @Override
                                        public void run() {
                                                if (isFinishing() || isDestroyed()) {
                                                        return;
                                                }
                                                if (cover == null) {
                                                        Toast.makeText(MainActivity.this,
                                                                        R.string.cover_fail,
                                                                        Toast.LENGTH_LONG).show();
                                                        return;
                                                }
                                                // Same orphan hazard as the
                                                // auto flow: re-target the
                                                // live tile of the dataset
                                                RunItem live = liveTile(
                                                                item.getTitle());
                                                if (live != null) {
                                                        live.setCoverPath(
                                                                        cover.getAbsolutePath());
                                                        ra.notifyDataSetChanged();
                                                }
                                                Toast.makeText(MainActivity.this,
                                                                renamed ? R.string.cover_saved_title
                                                                                : R.string.cover_saved,
                                                                Toast.LENGTH_SHORT).show();
                                        }
                                });
                        }
                }).start();
        }

        // ------------------------------------------------------------------
        // Automatic covers: every (re)scan gives each tile without a
        // cached cover exactly one silent VNDB search by its display
        // title. A single hit downloads and applies - latinizing the
        // tile name the same way the manual flow does. Several hits
        // still auto-pick on a specific enough title match, checked
        // by falling specificity: English release title, romaji main
        // title, main title + subtitle ("Crescendo" - three VNs are
        // named exactly that, only the D.O. classic adds "~Eien da
        // to...~"); otherwise the tile stays silent - pick dialogs
        // would spam a fresh scan, the manual menu row covers it.
        // A searched tile is marked, so rescans never hammer the
        // API again; a failed request marks nothing and retries on
        // the next scan. Tiles whose scan request arrived while a
        // fetch pass was still running are re-checked when it ends,
        // so adding games back-to-back never leaves one behind.
        // Logcat tag "VndbCover" follows the whole pipeline.
        // ------------------------------------------------------------------

        /** Tiles eligible for a silent auto-fetch right now. */
        private ArrayList<RunItem> pendingCoverTiles() {
                ArrayList<RunItem> out = new ArrayList<>();
                if (ra == null) {
                        return out;
                }
                for (RunItem item : ra.datasetSnapshot()) {
                        if (item.getCoverPath() == null
                                        && !GameLibrary.autoCoverTried(this,
                                                        item.getTitle())
                                        && item.displayTitle().trim()
                                                        .length() >= 2) {
                                out.add(item);
                        }
                }
                return out;
        }

        /**
         * The tile of the current dataset for a folder name. Fetch
         * threads hold items captured earlier: a rescan swaps the
         * dataset (and its RunItem objects) while a download is in
         * flight, so updating the captured item would paint an orphan
         * and the cover would only show up on the next rescan - the
         * visual update must go to the live object.
         */
        private RunItem liveTile(String folderName) {
                if (ra == null) {
                        return null;
                }
                for (RunItem item : ra.datasetSnapshot()) {
                        if (folderName.equals(item.getTitle())) {
                                return item;
                        }
                }
                return null;
        }

        private void startAutoCoverFetch() {
                // One-time migration: after a matcher improvement the
                // silent misses of the old logic (marked, still without
                // a cover, not user-removed) get their single try back
                GameLibrary.retryMissedAutoCovers(this);
                ArrayList<RunItem> pending = pendingCoverTiles();
                if (pending.isEmpty()) {
                        Log.d(LOG_TAG, "auto-cover scan: no tiles to fetch");
                        return;
                }
                if (autoCoverRunning) {
                        // The running pass re-checks for late tiles when
                        // it is done, so nothing is lost here
                        Log.d(LOG_TAG, "auto-cover scan: fetch already "
                                        + "running - tiles re-checked after");
                        return;
                }
                Log.d(LOG_TAG, "auto-cover scan: " + pending.size()
                                + " tile(s) to fetch");
                autoCoverRunning = true;
                new Thread(new Runnable() {
                        @Override
                        public void run() {
                                try {
                                        ArrayList<RunItem> queue = pending;
                                        // Three passes at most: the follow-ups
                                        // pick up tiles that arrived while a
                                        // pass was running, but a tile that
                                        // keeps failing (offline) must wait
                                        // for the next scan like before
                                        for (int pass = 0; !queue.isEmpty()
                                                        && pass < 3
                                                        && !isFinishing()
                                                        && !isDestroyed(); pass++) {
                                                for (final RunItem item : queue) {
                                                        if (isFinishing() || isDestroyed()) {
                                                                return;
                                                        }
                                                        autoCoverOne(item);
                                                        // A small pause between
                                                        // tiles keeps a fresh
                                                        // multi-game library well
                                                        // inside the anonymous
                                                        // API budget
                                                        Thread.sleep(1000);
                                                }
                                                // Latecomers: tiles whose scan
                                                // request arrived while this
                                                // pass was running got dropped
                                                queue = pendingCoverTiles();
                                                if (!queue.isEmpty()) {
                                                        Log.d(LOG_TAG, "auto-cover: "
                                                                        + queue.size() + " tile(s) "
                                                                        + "missed by the scan - extra pass");
                                                }
                                        }
                                } catch (InterruptedException e) {
                                        Thread.currentThread().interrupt();
                                } finally {
                                        autoCoverRunning = false;
                                }
                        }
                }).start();
        }

        /**
         * Searches, marks and (on a confident match) downloads for one
         * tile. A single hit is confident; among several hits exactly
         * one candidate named like the query still is (see
         * {@link #exactTitleMatch}); everything else stays silent.
         */
        private void autoCoverOne(final RunItem item) {
                final String query = item.displayTitle().trim();
                Log.d(LOG_TAG, "auto-cover: searching \"" + query + "\"");
                ArrayList<VndbCover.Candidate> found = VndbCover.search(query);
                if (found == null) {
                        // The first request after a cold app start can
                        // fail on its own (DNS and friends); one
                        // immediate retry keeps that from costing a
                        // whole scan cycle
                        Log.d(LOG_TAG, "auto-cover: request failed, retrying once");
                        try {
                                Thread.sleep(3000);
                        } catch (InterruptedException e) {
                                Thread.currentThread().interrupt();
                                return;
                        }
                        found = VndbCover.search(query);
                }
                if (found == null) {
                        // Network trouble: no mark, the next scan retries
                        Log.d(LOG_TAG, "auto-cover: request failed twice, "
                                        + "retrying on the next scan");
                        return;
                }
                GameLibrary.markAutoCoverTried(MainActivity.this,
                                item.getTitle());
                VndbCover.Candidate candidate = found.size() == 1
                                ? found.get(0)
                                : exactTitleMatch(found, query);
                if (candidate == null) {
                        if (found.isEmpty()) {
                                Log.d(LOG_TAG, "auto-cover: no hits for \""
                                                + query + "\"");
                        } else {
                                Log.d(LOG_TAG, "auto-cover: " + found.size()
                                                + " hits for \"" + query
                                                + "\", no unambiguous title "
                                                + "match - left to the user");
                        }
                        return;
                }
                Log.d(LOG_TAG, "auto-cover: picked " + candidate.vndbId
                                + " \"" + candidate.title + "\"");
                final VndbCover.Candidate picked = candidate;
                final File cover = VndbCover.download(MainActivity.this,
                                item.getTitle(), picked);
                Log.d(LOG_TAG, "auto-cover: download "
                                + (cover == null ? "failed" : "done")
                                + " for \"" + item.getTitle() + "\"");
                runOnUiThread(new Runnable() {
                        @Override
                        public void run() {
                                if (isFinishing() || isDestroyed()) {
                                        return;
                                }
                                // A rescan may have swapped the dataset
                                // while this download was in flight -
                                // the captured item would be an orphan
                                RunItem live = liveTile(item.getTitle());
                                if (live == null) {
                                        return;
                                }
                                applyVndbTitle(live, picked);
                                if (cover != null) {
                                        live.setCoverPath(cover.getAbsolutePath());
                                        ra.notifyDataSetChanged();
                                }
                        }
                });
        }

        /**
         * Among several hits, the one candidate the query names
         * unambiguously, by specificity: 1) the candidate whose
         * official English release title equals the query, 2) the
         * candidate whose romaji main title equals the query, 3) the
         * candidate whose main title is the query plus a subtitle
         * ("Crescendo" - three VNDB entries carry that exact name,
         * but only the D.O. classic is "Crescendo ~Eien da to...~").
         * A tier with several matches falls through to the next one;
         * nothing specific enough stays silent - such a pick would
         * be as ambiguous as the name itself.
         */
        private static VndbCover.Candidate exactTitleMatch(
                        ArrayList<VndbCover.Candidate> found, String query) {
                String wanted = query.trim().toLowerCase(Locale.US);
                ArrayList<VndbCover.Candidate> tier =
                                titledLike(found, wanted, true, false);
                if (tier.size() == 1) {
                        return tier.get(0);
                }
                tier = titledLike(found, wanted, false, false);
                if (tier.size() == 1) {
                        return tier.get(0);
                }
                tier = titledLike(found, wanted, false, true);
                return tier.size() == 1 ? tier.get(0) : null;
        }

        /**
         * Candidates whose English release title (true) or main title
         * (false) equals the wanted name - or, with prefix, starts
         * with it followed by a subtitle separator.
         */
        private static ArrayList<VndbCover.Candidate> titledLike(
                        ArrayList<VndbCover.Candidate> found, String wanted,
                        boolean englishTitle, boolean prefix) {
                ArrayList<VndbCover.Candidate> out = new ArrayList<>();
                for (int i = 0; i < found.size(); i++) {
                        VndbCover.Candidate candidate = found.get(i);
                        String title = englishTitle ? candidate.altTitle
                                        : candidate.title;
                        if (title == null) {
                                continue;
                        }
                        String norm = title.trim().toLowerCase(Locale.US);
                        boolean match = prefix
                                        ? norm.startsWith(wanted)
                                                        && hasSubtitle(norm,
                                                                        wanted.length())
                                        : norm.equals(wanted);
                        if (match) {
                                out.add(candidate);
                        }
                }
                return out;
        }

        /**
         * Whether the main title continues after the query with a
         * subtitle: optional spaces, then "~", ":" or "(" - as in
         * "Crescendo ~Eien...~" or "Clannad: ..."; a plain
         * continuation word ("Crescendo Moon") does not count.
         */
        private static boolean hasSubtitle(String norm, int at) {
                int i = at;
                while (i < norm.length() && norm.charAt(i) == ' ') {
                        i++;
                }
                if (i >= norm.length()) {
                        return false;
                }
                char c = norm.charAt(i);
                return c == '~' || c == ':' || c == '(';
        }

        // ------------------------------------------------------------------
        // "Remove cover": drops the cached poster (file + metadata) of a
        // tile - the escape hatch for a wrong automatic match. The folder
        // keeps its "cover was searched for" mark plus a "user removed"
        // flag, so neither the scan nor the one-time matcher migration
        // re-fetches over the user's decision; the menu row stays for a
        // deliberate re-fetch.
        // ------------------------------------------------------------------

        private void removeCover(final RunItem item) {
                String path = item.getCoverPath();
                GameLibrary.setCoverMeta(this, item.getTitle(), null);
                GameLibrary.markCoverRemoved(this, item.getTitle());
                item.setCoverPath(null);
                if (path != null) {
                        // The cache file is app-private; failure is harmless
                        new File(path).delete();
                }
                ra.notifyDataSetChanged();
        }

        // ------------------------------------------------------------------
        // About modal: the same rounded-panel look as the tile context
        // menu (about_popup.xml + bg_game_context.xml), centered on a dim
        // backdrop. Tap outside or Back dismisses; the panel itself
        // consumes its own taps so they do not fall through to the dim.
        // ------------------------------------------------------------------
        private void showAboutPopup() {
                final View content = LayoutInflater.from(this)
                                .inflate(R.layout.about_popup, null);
                final PopupWindow popup = new PopupWindow(content,
                                ViewGroup.LayoutParams.MATCH_PARENT,
                                ViewGroup.LayoutParams.MATCH_PARENT, true);
                // Transparent background keeps the rounded panel look while
                // focusable=true dismisses on an outside tap or on Back
                popup.setBackgroundDrawable(new ColorDrawable(Color.TRANSPARENT));

                TextView version = (TextView) content.findViewById(R.id.about_version);
                String verName;
                try {
                        verName = getPackageManager()
                                        .getPackageInfo(getPackageName(), 0).versionName;
                } catch (Exception e) {
                        verName = "?";
                }
                version.setText(getString(R.string.app_name) + " " + verName);

                // Keep the panel inside the window on short screens: the
                // scroll view absorbs the overflow once the measured panel
                // would cover more than 82% of the popup height.
                final View panel = content.findViewById(R.id.about_panel);
                final View scroll = content.findViewById(R.id.about_scroll);
                content.post(new Runnable() {
                        @Override
                        public void run() {
                                int maxH = (int) (content.getHeight() * 0.82f);
                                if (panel.getHeight() > maxH && scroll.getHeight() > 0) {
                                        scroll.getLayoutParams().height = Math.max(0,
                                                        maxH - (panel.getHeight()
                                                                        - scroll.getHeight()));
                                        scroll.requestLayout();
                                }
                        }
                });

                content.setOnClickListener(new View.OnClickListener() {
                        @Override
                        public void onClick(View v) {
                                popup.dismiss();
                        }
                });
                panel.setOnClickListener(new View.OnClickListener() {
                        @Override
                        public void onClick(View v) {
                                // Consume: panel taps must not reach the dim backdrop
                        }
                });
                popup.showAtLocation(findViewById(R.id.main_root),
                                Gravity.CENTER, 0, 0);
        }

        /** "Remove from list": files stay; re-adding the folder restores it. */
        private void hideGame(RunItem item) {
                GameLibrary.setHidden(this, item.getTitle(), true);
                rescanLibrary();
                Toast.makeText(this, R.string.ctx_hidden_toast, Toast.LENGTH_SHORT).show();
        }

        /** "Delete from device": destructive - ask before wiping the files. */
        private void confirmDeleteGame(final RunItem item) {
                new MaterialAlertDialogBuilder(this)
                                .setTitle(R.string.ctx_delete_title)
                                .setMessage(getString(R.string.ctx_delete_message, item.displayTitle()))
                                .setPositiveButton(R.string.ctx_delete_confirm,
                                                new DialogInterface.OnClickListener() {
                                        @Override
                                        public void onClick(DialogInterface dialog, int which) {
                                                deleteGame(item);
                                        }
                                })
                                .setNegativeButton(android.R.string.cancel, null)
                                .show();
        }

        private void deleteGame(final RunItem item) {
                ensureStorageAccess(new Runnable() {
                        @Override
                        public void run() {
                                // Storage I/O stays off the UI thread; the scan
                                // afterwards rebuilds the visible list
                                new Thread(new Runnable() {
                                        @Override
                                        public void run() {
                                                final boolean deleted = deleteGameFiles(item);
                                                runOnUiThread(new Runnable() {
                                                        @Override
                                                        public void run() {
                                                                Toast.makeText(MainActivity.this,
                                                                                deleted ? R.string.ctx_deleted_toast
                                                                                                : R.string.ctx_delete_failed_toast,
                                                                                Toast.LENGTH_LONG).show();
                                                                rescanLibrary();
                                                        }
                                                });
                                        }
                                }).start();
                        }
                });
        }

        /** Deletes both copies of the game: the fs folder and the legacy copy. */
        private static boolean deleteGameFiles(RunItem item) {
                boolean ok = true;
                String source = item.getSourcePath();
                if (source != null) {
                        ok &= GameLibrary.deleteRecursively(new File(source));
                }
                String installed = item.getInstalledPath();
                if (installed != null) {
                        ok &= GameLibrary.deleteRecursively(new File(installed));
                }
                return ok;
        }

        // ------------------------------------------------------------------
        // Toolbar menu: the same compact rounded panel as the tile context
        // menu (menu_toolbar_popup.xml + bg_game_context.xml), anchored
        // below the app bar and right-aligned to the "more" button
        // ------------------------------------------------------------------

        private void showToolbarMenu(View anchor) {
                final View content = LayoutInflater.from(this)
                                .inflate(R.layout.menu_toolbar_popup, null);
                final PopupWindow popup = new PopupWindow(content,
                                ViewGroup.LayoutParams.WRAP_CONTENT,
                                ViewGroup.LayoutParams.WRAP_CONTENT, true);
                // Transparent background keeps the rounded panel look while
                // focusable=true dismisses on an outside tap or on Back
                popup.setBackgroundDrawable(new ColorDrawable(Color.TRANSPARENT));
                popup.setElevation(getResources().getDisplayMetrics().density * 8f);

                content.findViewById(R.id.menu_engines_row).setOnClickListener(
                                new View.OnClickListener() {
                                        @Override
                                        public void onClick(View v) {
                                                popup.dismiss();
                                                startActivity(new Intent(MainActivity.this,
                                                                EnginesActivity.class));
                                        }
                                });
                content.findViewById(R.id.menu_folder_row).setOnClickListener(
                                new View.OnClickListener() {
                                        @Override
                                        public void onClick(View v) {
                                                popup.dismiss();
                                                pickFolder();
                                        }
                                });
                content.findViewById(R.id.menu_settings_row).setOnClickListener(
                                new View.OnClickListener() {
                                        @Override
                                        public void onClick(View v) {
                                                popup.dismiss();
                                                showSettingsSheet();
                                        }
                                });
                content.findViewById(R.id.menu_about_row).setOnClickListener(
                                new View.OnClickListener() {
                                        @Override
                                        public void onClick(View v) {
                                                popup.dismiss();
                                                showAboutPopup();
                                        }
                                });
                // Clip the row ripples to the rounded outline
                content.setClipToOutline(true);

                // Right-align the panel under the anchor, clamped into the
                // safe area (the root view is padded by the system-bar
                // insets, so its padded bounds are the safe frame)
                content.measure(View.MeasureSpec.UNSPECIFIED,
                                View.MeasureSpec.UNSPECIFIED);
                final int popupWidth = content.getMeasuredWidth();
                final int popupHeight = content.getMeasuredHeight();
                final int[] anchorPos = new int[2];
                anchor.getLocationOnScreen(anchorPos);
                final int anchorRight = anchorPos[0] + anchor.getWidth();
                final int anchorBottom = anchorPos[1] + anchor.getHeight();
                final View root = findViewById(R.id.main_root);
                int safeLeft = anchorRight - popupWidth;
                int safeRight = anchorRight;
                int safeBottom = anchorBottom + popupHeight;
                if (root != null) {
                        final int[] rootPos = new int[2];
                        root.getLocationOnScreen(rootPos);
                        safeLeft = rootPos[0];
                        safeRight = rootPos[0] + root.getWidth();
                        safeBottom = rootPos[1] + root.getHeight()
                                        - root.getPaddingBottom();
                }
                int x = anchorRight - popupWidth;
                if (x < safeLeft) {
                        x = safeLeft;
                }
                if (x + popupWidth > safeRight) {
                        x = safeRight - popupWidth;
                }
                int y = anchorBottom;
                if (y + popupHeight > safeBottom) {
                        // No room below the app bar: flip above it
                        y = anchorPos[1] - popupHeight;
                }
                popup.showAtLocation(anchor, Gravity.NO_GRAVITY, x, y);
        }

        // ------------------------------------------------------------------
        // Settings sheet: engine options. The scaling filter row shows
        // the current choice as its subtitle; a tap opens the picker and
        // the option travels to SDL_main as a command line argument and
        // takes effect the next time a game starts.
        // ------------------------------------------------------------------

        private void showSettingsSheet() {
                final BottomSheetDialog sheet = new BottomSheetDialog(this);
                LinearLayout root = (LinearLayout) LayoutInflater.from(this)
                                .inflate(R.layout.sheet_settings, null);
                LinearLayout items = (LinearLayout) root
                                .findViewById(R.id.settings_items);

                addSettingsChoiceRow(items, R.string.scaling_filter_label,
                                getScalingFilterLabel(getScalingFilter()),
                                new View.OnClickListener() {
                        @Override
                        public void onClick(View v) {
                                showScalingFilterDialog((TextView) v.findViewById(R.id.settings_sub));
                        }
                });

                sheet.setContentView(root);
                sheet.show();
        }

        private void addSettingsChoiceRow(LinearLayout items, int titleRes,
                        String subtitle, View.OnClickListener listener) {
                View row = LayoutInflater.from(this)
                                .inflate(R.layout.sheet_settings_item, items, false);
                ((ImageView) row.findViewById(R.id.settings_icon))
                                .setImageResource(R.drawable.ic_menu_settings);
                ((TextView) row.findViewById(R.id.settings_text))
                                .setText(titleRes);
                TextView sub = (TextView) row.findViewById(R.id.settings_sub);
                sub.setVisibility(View.VISIBLE);
                sub.setText(subtitle);
                row.setOnClickListener(listener);
                items.addView(row);
        }

        private void showScalingFilterDialog(final TextView subtitle) {
                final String[] values = { "linear", "bicubic", "xbrz" };
                CharSequence[] labels = {
                                getString(R.string.scaling_filter_linear),
                                getString(R.string.scaling_filter_bicubic),
                                getString(R.string.scaling_filter_xbrz)
                };
                int selected = 0;
                String current = getScalingFilter();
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
                                                setScalingFilter(values[which]);
                                                subtitle.setText(getScalingFilterLabel(values[which]));
                                                dialog.dismiss();
                                        }
                                })
                                .setNegativeButton(android.R.string.cancel, null)
                                .show();
        }

        private static final String PREFS_SETTINGS = "settings";
        private static final String KEY_SHARPNESS = "sharpness"; // legacy preference
        private static final String KEY_SCALING_FILTER = "scaling_filter";

        private String getScalingFilter() {
                android.content.SharedPreferences prefs =
                                getSharedPreferences(PREFS_SETTINGS, MODE_PRIVATE);
                if (prefs.contains(KEY_SCALING_FILTER)) {
                        String value = prefs.getString(KEY_SCALING_FILTER, "linear");
                        return value == null ? "linear" : value;
                }
                // Migrate the former on/off xBRZ switch without changing
                // the user's choice on the first launch after this update.
                return prefs.getBoolean(KEY_SHARPNESS, false) ? "xbrz" : "linear";
        }

        private void setScalingFilter(String filter) {
                getSharedPreferences(PREFS_SETTINGS, MODE_PRIVATE).edit()
                                .putString(KEY_SCALING_FILTER, filter)
                                .remove(KEY_SHARPNESS)
                                .apply();
        }

        private String getScalingFilterLabel(String filter) {
                if ("bicubic".equals(filter)) {
                        return getString(R.string.scaling_filter_bicubic);
                }
                if ("xbrz".equals(filter)) {
                        return getString(R.string.scaling_filter_xbrz);
                }
                return getString(R.string.scaling_filter_linear);
        }

        // Returning from the storage settings screen or from a finished
        // SDLActivity must rerun the pending action and rescan the library
        @Override
        protected void onResume() {
                super.onResume();
                if (!GameLibrary.isSameInstall(this)) {
                        // A genuine fresh install (the APK was deleted):
                        // any library state that made it here was
                        // resurrected by a backup transport - "old novels
                        // reappear, the centered add button is gone".
                        // GameLibrary discriminates via the package
                        // timestamps, so an in-place update from an older
                        // build never reaches this branch - its library
                        // is alive. Drop the stale prefs and the leftover
                        // app-owned install copies, so the library really
                        // starts empty. The user's own game folders on
                        // shared storage are never touched.
                        GameLibrary.resetLibraryState(this);
                        GameLibrary.clearInstallArea(this);
                }
                if (mPendingAfterGrant != null && hasStorageAccess()) {
                        Runnable action = mPendingAfterGrant;
                        mPendingAfterGrant = null;
                        action.run();
                }
                rescanLibrary();
        }
}
