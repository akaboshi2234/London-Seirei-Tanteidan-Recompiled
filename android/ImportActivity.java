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
    private File marker;

    private void launch() {
        startActivity(new Intent(this, org.libsdl.app.SDLActivity.class));
        finish();
    }

    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        marker = new File(getFilesDir(), "import-v1.ok");
        if (marker.isFile()) {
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
            + "O .bin/.chd do jogo não é usado pelo Android.");
        root.addView(status);

        choose = new Button(this);
        choose.setText("Escolher arquivo");
        choose.setOnClickListener(v -> select());
        root.addView(choose);

        setContentView(root);
        if (state == null) select();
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

    @Override protected void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request, result, data);
        if (request != 1 || result != RESULT_OK || data == null) return;

        choose.setEnabled(false);
        choose.setVisibility(View.GONE);
        final String name = displayName(data);

        new Thread(() -> {
            try {
                if (isDisc(name)) {
                    throw new IOException("Este é o disco do jogo (.bin/.chd). "
                        + "O APK Android precisa do LondonData.zip gerado pelo PC.");
                }

                try (InputStream raw = getContentResolver().openInputStream(data.getData());
                     ZipInputStream zip = new ZipInputStream(new BufferedInputStream(raw));
                     BufferedReader list = new BufferedReader(new InputStreamReader(getAssets().open("private.txt")))) {
                    Map<String, String[]> expected = new HashMap<>();
                    String row;
                    while ((row = list.readLine()) != null) {
                        String[] fields = row.split(" ");
                        expected.put(fields[0], fields);
                    }

                    byte[] buffer = new byte[131072];
                    ZipEntry item;
                    while ((item = zip.getNextEntry()) != null) {
                        String entry = item.getName();
                        String[] match = expected.remove(entry);
                        if (match == null) throw new IOException("Entrada inesperada: " + entry);
                        runOnUiThread(() -> status.setText(entry));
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
                    ? "Este é o disco do jogo (.bin/.chd).\n"
                      + "O APK Android precisa do LondonData.zip gerado pelo PC.\n"
                      + "O .bin/.chd não é usado pelo Android."
                    : "Este arquivo não é um LondonData.zip.\n"
                      + "Selecione o zip de dados gerado pelo PC (não o .bin/.chd do jogo).";
                final String detail = e.getMessage() == null ? "" : "\n\nDetalhe: " + e.getMessage();
                runOnUiThread(() -> {
                    status.setText(message + detail);
                    choose.setEnabled(true);
                    choose.setVisibility(View.VISIBLE);
                });
            }
        }).start();
    }
}