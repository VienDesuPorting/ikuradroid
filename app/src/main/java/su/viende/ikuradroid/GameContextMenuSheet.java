package su.viende.ikuradroid;

import android.os.Bundle;
import android.view.LayoutInflater;
import android.view.View;
import android.view.ViewGroup;
import android.widget.TextView;

import androidx.fragment.app.FragmentManager;

import com.google.android.material.bottomsheet.BottomSheetDialogFragment;

/**
 * M3 modal bottom sheet with the per-game actions: rename / VNDB
 * cover / remove cover / hide from the list / delete. It replaced the
 * hand-anchored context popup: a long press
 * almost always happens where the thumb already rests, so the actions
 * travel down to the thumb instead of the popup traveling up to the
 * tile - and the fragile safe-area placement math is gone with it.
 *
 * The sheet must survive on its arguments alone (config change
 * recreates the fragment), so it carries the display title (header),
 * the folder name - RunItem's stable identity, a rename only changes
 * the shown label - and whether a cached cover exists. The host
 * re-resolves the RunItem by folder name when an action fires, so a
 * rescan that swapped the grid while the sheet was open can never
 * act on a stale tile.
 */
public class GameContextMenuSheet extends BottomSheetDialogFragment {

    /** Host of the sheet; implemented by MainActivity. */
    public interface Listener {
        void onGameRename(String folderName);
        void onGameCoverFetch(String folderName);
        void onGameCoverRemove(String folderName);
        void onGameHide(String folderName);
        void onGameDelete(String folderName);
    }

    private static final String ARG_TITLE = "title";
    private static final String ARG_FOLDER = "folder";
    private static final String ARG_HAS_COVER = "has_cover";

    private static final int ACTION_RENAME = 0;
    private static final int ACTION_COVER_FETCH = 1;
    private static final int ACTION_COVER_REMOVE = 2;
    private static final int ACTION_HIDE = 3;
    private static final int ACTION_DELETE = 4;

    /** Opens the sheet for a library tile. */
    public static void open(FragmentManager manager, RunItem item) {
        Bundle args = new Bundle();
        args.putString(ARG_TITLE, item.displayTitle());
        args.putString(ARG_FOLDER, item.getTitle());
        args.putBoolean(ARG_HAS_COVER, item.getCoverPath() != null);
        GameContextMenuSheet sheet = new GameContextMenuSheet();
        sheet.setArguments(args);
        sheet.show(manager, "GameContextMenuSheet");
    }

    @Override
    public View onCreateView(LayoutInflater inflater, ViewGroup container,
                             Bundle savedInstanceState) {
        View content = inflater.inflate(R.layout.sheet_game_context,
                        container, false);
        // A recreated sheet always has arguments, but stay defensive:
        // an empty bundle only blanks the header instead of crashing
        Bundle args = getArguments() != null ? getArguments() : new Bundle();
        ((TextView) content.findViewById(R.id.ctx_game_title))
                        .setText(args.getString(ARG_TITLE));
        ((TextView) content.findViewById(R.id.ctx_game_folder))
                        .setText(args.getString(ARG_FOLDER));
        // Removing a cached cover only makes sense when there is one -
        // mostly to undo a wrong automatic match
        content.findViewById(R.id.ctx_cover_remove_row).setVisibility(
                        args.getBoolean(ARG_HAS_COVER)
                                        ? View.VISIBLE : View.GONE);
        wire(content, R.id.ctx_rename_row, ACTION_RENAME);
        wire(content, R.id.ctx_cover_row, ACTION_COVER_FETCH);
        wire(content, R.id.ctx_cover_remove_row, ACTION_COVER_REMOVE);
        wire(content, R.id.ctx_hide_row, ACTION_HIDE);
        wire(content, R.id.ctx_delete_row, ACTION_DELETE);
        return content;
    }

    /**
     * Binds one action row: dismiss the sheet first, then notify the
     * host. If the host is gone (activity finishing), the action is
     * simply dropped - every action is user-initiated and repeatable.
     */
    private void wire(View content, int rowId, final int action) {
        content.findViewById(rowId).setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                dismiss();
                if (!(getActivity() instanceof Listener) || getArguments() == null) {
                    return;
                }
                Listener host = (Listener) getActivity();
                String folder = getArguments().getString(ARG_FOLDER);
                switch (action) {
                    case ACTION_RENAME:
                        host.onGameRename(folder);
                        break;
                    case ACTION_COVER_FETCH:
                        host.onGameCoverFetch(folder);
                        break;
                    case ACTION_COVER_REMOVE:
                        host.onGameCoverRemove(folder);
                        break;
                    case ACTION_HIDE:
                        host.onGameHide(folder);
                        break;
                    case ACTION_DELETE:
                        host.onGameDelete(folder);
                        break;
                }
            }
        });
    }
}
