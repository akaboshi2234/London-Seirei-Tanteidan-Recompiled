package org.londonrecompiled.game;

import android.content.Intent;
import android.os.Build;
import android.os.Bundle;
import android.view.View;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.WindowManager;
import org.libsdl.app.SDLActivity;

public class GameActivity extends SDLActivity {
    private static GameActivity current;

    @Override protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        current = this;
        if (Build.VERSION.SDK_INT >= 28) {
            WindowManager.LayoutParams lp = getWindow().getAttributes();
            lp.layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
            getWindow().setAttributes(lp);
        }
        hideSystemBars();
    }

    @Override protected void onDestroy() {
        if (current == this) current = null;
        super.onDestroy();
    }

    private static final int REQUEST_MUSIC_FOLDER = 4701;
    private static String musicFolderUri = null;

    // Music download destination picker (SAF). The chosen tree URI is polled by
    // the native launcher; exported WAVs are copied into it by copyMusicFiles().
    public static void chooseMusicFolder() {
        GameActivity activity = current;
        if (activity == null) return;
        activity.runOnUiThread(() -> {
            Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE);
            intent.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION
                | Intent.FLAG_GRANT_WRITE_URI_PERMISSION
                | Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION);
            try {
                activity.startActivityForResult(intent, REQUEST_MUSIC_FOLDER);
            } catch (Exception ignored) {}
        });
    }

    @Override protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (requestCode == REQUEST_MUSIC_FOLDER && resultCode == RESULT_OK && data != null) {
            android.net.Uri uri = data.getData();
            if (uri != null) {
                try {
                    getContentResolver().takePersistableUriPermission(uri,
                        Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_GRANT_WRITE_URI_PERMISSION);
                } catch (Exception ignored) {}
                musicFolderUri = uri.toString();
            }
        }
    }

    public static String takeMusicFolder() {
        String uri = musicFolderUri;
        musicFolderUri = null;
        return uri;
    }

    public static void copyMusicFiles(String uri, String srcDir) {
        GameActivity activity = current;
        if (activity == null || uri == null || srcDir == null) return;
        try {
            android.net.Uri tree = android.net.Uri.parse(uri);
            String docId = android.provider.DocumentsContract.getTreeDocumentId(tree);
            android.net.Uri dir = android.provider.DocumentsContract.buildDocumentUriUsingTree(tree, docId);
            java.io.File[] files = new java.io.File(srcDir).listFiles();
            if (files == null) return;
            for (java.io.File file : files) {
                if (!file.isFile() || !file.getName().toLowerCase().endsWith(".wav")) continue;
                android.net.Uri out = android.provider.DocumentsContract.createDocument(
                    activity.getContentResolver(), dir, "audio/wav", file.getName());
                if (out == null) continue;
                try (java.io.InputStream in = new java.io.FileInputStream(file);
                     java.io.OutputStream os = activity.getContentResolver().openOutputStream(out)) {
                    if (os == null) continue;
                    byte[] buffer = new byte[1 << 16];
                    int n;
                    while ((n = in.read(buffer)) > 0) os.write(buffer, 0, n);
                }
            }
        } catch (Exception ignored) {}
    }

    public static void openMusicFolder(String uri) {
        GameActivity activity = current;
        String target = (uri != null && !uri.isEmpty()) ? uri : musicFolderUri;
        if (activity == null || target == null) return;
        activity.runOnUiThread(() -> {
            try {
                android.net.Uri tree = android.net.Uri.parse(target);
                String docId = android.provider.DocumentsContract.getTreeDocumentId(tree);
                android.net.Uri dir = android.provider.DocumentsContract.buildDocumentUriUsingTree(tree, docId);
                Intent intent = new Intent(Intent.ACTION_VIEW);
                intent.setDataAndType(dir, android.provider.DocumentsContract.Document.MIME_TYPE_DIR);
                intent.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_ACTIVITY_NEW_TASK);
                activity.startActivity(intent);
            } catch (Exception ignored) {}
        });
    }

    // Called by the native launcher from Settings > Advanced. Reopens the
    // import screen even when the recompilation marker already exists.
    public static void startImport() {
        GameActivity activity = current;
        if (activity == null) return;
        Intent intent = new Intent(activity, ImportActivity.class);
        intent.putExtra("force_import", true);
        activity.startActivity(intent);
    }

    @Override public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus) hideSystemBars();
    }

    @Override protected void onResume() {
        super.onResume();
        hideSystemBars();
    }

    private void hideSystemBars() {
        if (Build.VERSION.SDK_INT >= 30) {
            getWindow().setDecorFitsSystemWindows(false);
            WindowInsetsController controller = getWindow().getInsetsController();
            if (controller != null) {
                controller.hide(WindowInsets.Type.statusBars() | WindowInsets.Type.navigationBars());
                controller.setSystemBarsBehavior(WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
            }
        } else {
            getWindow().getDecorView().setSystemUiVisibility(
                View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY |
                View.SYSTEM_UI_FLAG_FULLSCREEN |
                View.SYSTEM_UI_FLAG_HIDE_NAVIGATION |
                View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN |
                View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION |
                View.SYSTEM_UI_FLAG_LAYOUT_STABLE);
        }
    }
}
