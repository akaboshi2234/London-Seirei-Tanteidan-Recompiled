package org.londonrecompiled.game;

import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.net.HttpURLConnection;
import java.net.URL;

public final class UpdateCheck {
    private UpdateCheck() {}

    public static String get(String url) throws IOException {
        HttpURLConnection c = (HttpURLConnection) new URL(url).openConnection();
        c.setConnectTimeout(8000);
        c.setReadTimeout(12000);
        c.setInstanceFollowRedirects(true);
        c.setRequestProperty("User-Agent", "LondonRecompiled/0.6.0");
        c.setRequestProperty("Accept", "application/vnd.github+json");
        try {
            int code = c.getResponseCode();
            if (code != 200) throw new IOException("HTTP " + code);
            ByteArrayOutputStream out = new ByteArrayOutputStream();
            byte[] buf = new byte[8192];
            int n;
            try (InputStream in = c.getInputStream()) {
                while ((n = in.read(buf)) != -1) out.write(buf, 0, n);
            }
            if (out.size() > 1024 * 1024) throw new IOException("response too large");
            return out.toString("UTF-8");
        } finally {
            c.disconnect();
        }
    }
}