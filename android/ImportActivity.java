package org.londonrecompiled.game;

import android.app.Activity;
import android.content.Intent;
import android.database.Cursor;
import android.os.Bundle;
import android.provider.OpenableColumns;
import android.view.Gravity;
import android.view.View;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.TextView;
import java.io.*;
import java.security.MessageDigest;
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;
import java.util.*;
import java.util.zip.*;

public class ImportActivity extends Activity {
    private TextView status;
    private Button choose;
    private ProgressBar progress;
    private TextView progressLabel;
    private long lastPercent = -1;
    private File marker;

    private void launch() {
        startActivity(new Intent(this, GameActivity.class));
        finish();
    }

    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        marker = new File(getFilesDir(), "import-v1.ok");
        boolean force = getIntent() != null && getIntent().getBooleanExtra("force_import", false);
        if (marker.isFile() && !force) {
            launch();
            return;
        }

        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setGravity(Gravity.CENTER);
        root.setPadding(48, 48, 48, 48);

        status = new TextView(this);
        status.setGravity(Gravity.CENTER);
        status.setTextSize(18);
        status.setText("LondonData.zip\n\n"
            + "Selecione o zip de dados gerado pelo PC.\n"
            + "O .bin/.chd do jogo também funciona: o Android usa os dados embutidos.");
        root.addView(status);

        choose = new Button(this);
        choose.setText("Escolher arquivo");
        choose.setOnClickListener(v -> select());
        root.addView(choose);

        progress = new ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal);
        progress.setMax(100);
        progress.setVisibility(View.GONE);
        root.addView(progress, new LinearLayout.LayoutParams(
            LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT));

        progressLabel = new TextView(this);
        progressLabel.setGravity(Gravity.CENTER);
        progressLabel.setTextSize(16);
        progressLabel.setVisibility(View.GONE);
        root.addView(progressLabel);

        setContentView(root);
        if (state == null) select();
    }

    private void showProgress() {
        lastPercent = -1;
        progress.setProgress(0);
        progress.setVisibility(View.VISIBLE);
        progressLabel.setText("Recompilando... 0%");
        progressLabel.setVisibility(View.VISIBLE);
        status.setText("Recompilando o jogo...");
    }

    private void hideProgress() {
        progress.setVisibility(View.GONE);
        progressLabel.setVisibility(View.GONE);
        lastPercent = -1;
    }

    private void progressUpdate(long done, long total, String entry) {
        if (total <= 0) return;
        final int pct = (int) Math.min(100, Math.max(0, done * 100 / total));
        if (pct == lastPercent && entry == null) return;
        lastPercent = pct;
        runOnUiThread(() -> {
            progress.setVisibility(View.VISIBLE);
            progress.setProgress(pct);
            progressLabel.setVisibility(View.VISIBLE);
            progressLabel.setText("Recompilando... " + pct + "%");
            if (entry != null) status.setText(entry);
        });
    }

    private void select() {
        startActivityForResult(new Intent(Intent.ACTION_OPEN_DOCUMENT)
            .addCategory(Intent.CATEGORY_OPENABLE).setType("*/*"), 1);
    }

    private String displayName(Intent data) {
        if (data == null || data.getData() == null) return "";
        Cursor cursor = getContentResolver().query(
            data.getData(), new String[]{OpenableColumns.DISPLAY_NAME}, null, null, null);
        if (cursor != null) {
            try {
                if (cursor.moveToFirst()) return cursor.getString(0);
            } finally {
                cursor.close();
            }
        }
        String name = data.getData().getLastPathSegment();
        return name == null ? "" : name;
    }

    private boolean isDisc(String name) {
        String value = name == null ? "" : name.toLowerCase(Locale.ROOT);
        return value.endsWith(".bin") || value.endsWith(".chd");
    }

    private Map<String, String[]> loadManifest() throws IOException {
        Map<String, String[]> expected = new HashMap<>();
        try (BufferedReader list = new BufferedReader(new InputStreamReader(getAssets().open("private.txt")))) {
            String row;
            while ((row = list.readLine()) != null) {
                String[] fields = row.split(" ");
                expected.put(fields[0], fields);
            }
        }
        return expected;
    }

    private void copyAsset(String entry, String target, long expected, long[] copied, long total) throws Exception {
        File out = new File(getFilesDir(), target);
        if (out.isFile() && out.length() == expected) {
            copied[0] += expected;
            progressUpdate(copied[0], total, entry);
            return;
        }
        out.getParentFile().mkdirs();
        File tmp = new File(out.getPath() + ".partial");
        try (InputStream in = getAssets().open(entry);
             OutputStream outStream = new FileOutputStream(tmp)) {
            byte[] buffer = new byte[1024 * 1024];
            int n;
            while ((n = in.read(buffer)) != -1) {
                outStream.write(buffer, 0, n);
                copied[0] += n;
                progressUpdate(copied[0], total, entry);
            }
        }
        Files.move(tmp.toPath(), out.toPath(), StandardCopyOption.REPLACE_EXISTING);
    }

    private String sha256(File file) throws Exception {
        MessageDigest hash = MessageDigest.getInstance("SHA-256");
        try (InputStream in = new FileInputStream(file)) {
            byte[] buffer = new byte[1024 * 1024];
            int n;
            while ((n = in.read(buffer)) != -1) hash.update(buffer, 0, n);
        }
        return String.format(Locale.ROOT, "%064x", new java.math.BigInteger(1, hash.digest()));
    }

    private void importDisc(Intent data, String name) throws Exception {
        Map<String, String[]> expected = loadManifest();
        String[] original = expected.get("original.iso");
        if (original == null) throw new IOException("Manifesto inválido: original.iso ausente.");

        File disc = new File(getFilesDir(), "profile/disc.iso");
        disc.getParentFile().mkdirs();
        File tmp = new File(disc.getPath() + ".partial");

        // Both .bin and .chd are accepted as the user's disc source. The APK
        // carries the original and patched disc data, so importing works
        // locally on Android without a PC or an external chdman/mkpsxiso.
        long total = 0;
        for (String[] fields : expected.values()) total += Long.parseLong(fields[1]);
        long[] copied = {0};
        copyAsset("original.iso", "profile/disc.iso", Long.parseLong(original[1]), copied, total);

        for (String entry : expected.keySet()) {
            if (entry.equals("original.iso")) continue;
            copyAsset(entry, "private-v1/" + entry, Long.parseLong(expected.get(entry)[1]), copied, total);
        }
        marker.createNewFile();
        runOnUiThread(this::launch);
    }

    @Override protected void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request, result, data);
        if (request != 1 || result != RESULT_OK || data == null) return;

        choose.setEnabled(false);
        choose.setVisibility(View.GONE);
        showProgress();
        final String name = displayName(data);

        new Thread(() -> {
            try {
                if (isDisc(name)) {
                    importDisc(data, name);
                    return;
                }

                try (InputStream raw = getContentResolver().openInputStream(data.getData());
                     ZipInputStream zip = new ZipInputStream(new BufferedInputStream(raw));
                     BufferedReader list = new BufferedReader(new InputStreamReader(getAssets().open("private.txt")))) {
                    Map<String, String[]> expected = loadManifest();
                    long total = 0;
                    for (String[] fields : expected.values()) total += Long.parseLong(fields[1]);
                    long[] copied = {0};
                    byte[] buffer = new byte[131072];
                    ZipEntry item;
                    while ((item = zip.getNextEntry()) != null) {
                        String entry = item.getName();
                        String[] match = expected.remove(entry);
                        if (match == null) throw new IOException("Entrada inesperada: " + entry);
                        File out = new File(getFilesDir(),
                            entry.equals("original.iso") ? "profile/disc.iso" : "private-v1/" + entry);
                        out.getParentFile().mkdirs();
                        File tmp = new File(out + ".partial");
                        long remaining = Long.parseLong(match[1]);
                        MessageDigest hash = MessageDigest.getInstance("SHA-256");
                        try (OutputStream stream = new FileOutputStream(tmp)) {
                            int n;
                            while ((n = zip.read(buffer)) != -1) {
                                if ((remaining -= n) < 0) throw new IOException("Tamanho inesperado: " + entry);
                                hash.update(buffer, 0, n);
                                stream.write(buffer, 0, n);
                                copied[0] += n;
                                progressUpdate(copied[0], total, entry);
                            }
                        }
                        String actual = String.format(Locale.ROOT, "%064x",
                            new java.math.BigInteger(1, hash.digest()));
                        if (remaining != 0 || !actual.equalsIgnoreCase(match[2])) {
                            throw new IOException("SHA-256 divergente: " + entry);
                        }
                        Files.move(tmp.toPath(), out.toPath(), StandardCopyOption.REPLACE_EXISTING);
                    }

                    if (!expected.isEmpty()) throw new IOException("Entradas faltando: " + expected.keySet());
                    marker.createNewFile();
                    runOnUiThread(this::launch);
                }
            } catch (Exception e) {
                final String message = isDisc(name)
                    ? "Este disco não é compatível com este APK.\n"
                      + "Use o .bin original do jogo ou o LondonData.zip."
                    : "Este arquivo não é um LondonData.zip.\n"
                      + "Selecione o zip de dados gerado pelo PC (não o .bin/.chd do jogo).";
                final String detail = e.getMessage() == null ? "" : "\n\nDetalhe: " + e.getMessage();
                runOnUiThread(() -> {
                    hideProgress();
                    status.setText(message + detail);
                    choose.setEnabled(true);
                    choose.setVisibility(View.VISIBLE);
                });
            }
        }).start();
    }
}