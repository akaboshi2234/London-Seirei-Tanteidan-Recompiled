package org.londonrecompiled.game;

import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.net.HttpURLConnection;
import java.net.URL;

public final class UpdateCheck {
    private UpdateCheck() {}

    public static String get(String url, String userAgent) throws IOException {
        HttpURLConnection c = (HttpURLConnection) new URL(url).openConnection();
        c.setConnectTimeout(3000);
        c.setReadTimeout(5000);
        c.setInstanceFollowRedirects(false);
        if (userAgent == null || userAgent.isEmpty()) userAgent = "LondonRecompiled";
        c.setRequestProperty("User-Agent", userAgent);
        c.setRequestProperty("Accept", "application/vnd.github+json");
        try {
            int code = c.getResponseCode();
            if (code != 200) throw new IOException("HTTP " + code);
            ByteArrayOutputStream out = new ByteArrayOutputStream();
            byte[] buf = new byte[8192];
            int n;
            try (InputStream in = c.getInputStream()) {
                while ((n = in.read(buf)) != -1) {
                    if (out.size() + n > 1024 * 1024) throw new IOException("response too large");
                    out.write(buf, 0, n);
                }
            }
            return out.toString("UTF-8");
        } finally {
            c.disconnect();
        }
    }
}