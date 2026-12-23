package com.draco74.projectdigimon;

import android.content.Context;
import android.os.Handler;
import android.os.Looper;

import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.RandomAccessFile;
import java.net.HttpURLConnection;
import java.net.URL;
import java.security.MessageDigest;

/**
 * Fetches the game data as two OBBs (each < 2 GiB: Unity's 32-bit zip reader cannot seek further).
 * Large blobs already on the phone in the previous build's OBB are copied locally instead of
 * being downloaded again, and build 2's OBBs are upgraded in place (only new bytes are fetched). Every file is resumable and SHA-256 verified before it is used.
 */
public class ObbDownloader {
    public interface Listener {
        void onProgress(String status, int percent);
        void onComplete(File obbDir);
        void onError(String message);
    }

    private static final class Obb {
        final String name, remote, sha256, prev;
        final long size, reuseAt, reuseLen, oldAt, prevSize, keep;
        Obb(String name, String remote, long size, String sha256, long reuseAt, long reuseLen, long oldAt,
            String prev, long prevSize, long keep) {
            this.remote = remote; this.prev = prev; this.prevSize = prevSize; this.keep = keep;
            this.name = name; this.size = size; this.sha256 = sha256;
            this.reuseAt = reuseAt; this.reuseLen = reuseLen; this.oldAt = oldAt;
        }
    }

    private static final String BASE_URL =
            "https://github.com/MannyMor112/recomp-games/releases/download/digimon-v1.17-build1/";
    private static final Obb[] OBBS = {
        new Obb("main.122.com.draco74.projectdigimon.obb", "main.122.com.draco74.projectdigimon.obb", 1643152965L,
            "a0a8c344f592c895e29c13abb0bf8890142d1d2275553be904ea1f20db666a91", 533695220L, 675156615L, 521361879L,
            "main.121.com.draco74.projectdigimon.obb", 1256220132L, 1256040929L),
        new Obb("patch.122.com.draco74.projectdigimon.obb", "patch.118.com.draco74.projectdigimon.obb", 1591183424L,
            "75c1ac5568a0f0177f60835ce3b1b83e556edcde05726274504fd8cef52e81ea", 140L, 1591183122L, 1196518558L,
            "patch.121.com.draco74.projectdigimon.obb", 1591183424L, 1591183424L),
    };
    private static final String OLD_OBB = "main.117.com.draco74.projectdigimon.obb";
    private static final long OLD_OBB_SIZE = 2799444582L;

    private static File dir(Context ctx) {
        File d = ctx.getObbDir();
        if (d != null && !d.exists()) d.mkdirs();
        return d;
    }

    public static boolean isObbReady(Context ctx) {
        for (Obb o : OBBS) {
            if (new File(dir(ctx), o.name).length() != o.size) return false;
        }
        return true;
    }

    public static void downloadAsync(Context ctx, Listener listener) {
        Handler main = new Handler(Looper.getMainLooper());
        new Thread(() -> {
            try {
                File dir = dir(ctx);
                if (dir == null) throw new RuntimeException("Phone storage is not available");
                File old = new File(dir, OLD_OBB);
                boolean haveOld = old.length() == OLD_OBB_SIZE;
                Progress progress = new Progress(main, listener);
                long need = 0L;
                for (Obb o : OBBS) {
                    adoptPrevious(o, dir);
                    progress.total += o.size;
                    if (new File(dir, o.name).length() != o.size) {
                        need += o.size - new File(dir, o.name + ".downloading").length();
                    }
                }
                if (dir.getUsableSpace() < need + (64L << 20)) {
                    throw new RuntimeException(String.format(
                            "Not enough free storage: %.1f GB needed, %.1f GB free",
                            need / 1e9, dir.getUsableSpace() / 1e9));
                }
                for (Obb o : OBBS) {
                    File done = new File(dir, o.name);
                    if (done.length() == o.size) { progress.done += o.size; continue; }
                    File tmp = new File(dir, o.name + ".downloading");
                    if (tmp.length() > o.size) tmp.delete();
                    progress.done += tmp.length();
                    if (haveOld) {
                        fetch(o, tmp, o.reuseAt, progress);
                        copyOld(o, old, tmp, progress);
                    }
                    fetch(o, tmp, o.size, progress);
                    progress.show("Verifying game data...", true);
                    String sha = sha256File(tmp);
                    if (!sha.equalsIgnoreCase(o.sha256)) {
                        tmp.delete();
                        throw new RuntimeException("Game data was corrupted (" + o.name + "). Tap Retry to fetch it again.");
                    }
                    if (done.exists()) done.delete();
                    if (!tmp.renameTo(done)) throw new RuntimeException("Could not save " + o.name);
                }
                old.delete(); // superseded; frees 2.8 GB
                java.util.Set<String> current = new java.util.HashSet<>();
                for (Obb o : OBBS) current.add(o.name);
                File[] all = dir.listFiles();
                if (all != null) for (File f : all) {
                    // game data of any earlier build
                    if (f.getName().matches("(main|patch)\\.\\d+\\..*\\.obb(\\.downloading)?") && !current.contains(f.getName())) f.delete();
                }
                new File(dir, OLD_OBB + ".downloading").delete();
                main.post(() -> listener.onComplete(dir));
            } catch (Throwable t) {
                String msg = t.getMessage() != null ? t.getMessage() : t.toString();
                main.post(() -> listener.onError(msg));
            }
        }, "ObbDownloader").start();
    }

    /** The first `keep` bytes of the previous build's OBB (complete or partly downloaded) are identical: turn it into our partial file. */
    private static void adoptPrevious(Obb o, File dir) throws Exception {
        File tmp = new File(dir, o.name + ".downloading");
        if (new File(dir, o.name).length() == o.size) return;
        File full = new File(dir, o.prev), part = new File(dir, o.prev + ".downloading");
        // a `keep`-sized file is one whose truncation finished but whose rename did not
        File src = full.length() == o.prevSize || full.length() == o.keep ? full : part;
        if (!src.exists() || src.length() > o.prevSize || Math.min(src.length(), o.keep) <= tmp.length()) return;
        if (src.length() > o.keep) {
            try (RandomAccessFile f = new RandomAccessFile(src, "rw")) { f.setLength(o.keep); }
        }
        tmp.delete();
        if (!src.renameTo(tmp)) throw new RuntimeException("Could not update " + o.prev);
    }

    private static final class Progress {
        final Handler main;
        final Listener listener;
        final long t0 = System.currentTimeMillis();
        long total, done, moved, last;
        Progress(Handler main, Listener listener) { this.main = main; this.listener = listener; }

        void add(int n, String what) { done += n; moved += n; show(what, false); }

        void show(String what, boolean force) {
            long now = System.currentTimeMillis();
            if (!force && now - last < 250) return;
            last = now;
            int pct = (int) (done * 100L / total);
            String msg = String.format("%s\n%.0f / %.0f MB (%.1f MB/s)", what,
                    done / 1048576.0, total / 1048576.0,
                    moved / 1048576.0 / Math.max(0.1, (now - t0) / 1000.0));
            main.post(() -> listener.onProgress(msg, pct));
        }
    }

    /** Extend tmp from the network until it is `end` bytes long. */
    private static void fetch(Obb o, File tmp, long end, Progress p) throws Exception {
        long pos = tmp.length();
        if (pos >= end) return;
        HttpURLConnection conn = openWithRedirects(BASE_URL + o.remote, pos);
        try {
            int code = conn.getResponseCode();
            if (code != 206 && !(code == 200 && pos == 0)) throw new RuntimeException("Download server error: HTTP " + code);
            try (InputStream in = conn.getInputStream(); FileOutputStream out = new FileOutputStream(tmp, true)) {
                byte[] buf = new byte[1 << 16];
                int n;
                while (pos < end && (n = in.read(buf, 0, (int) Math.min(buf.length, end - pos))) != -1) {
                    out.write(buf, 0, n);
                    pos += n;
                    p.add(n, "Downloading game data...");
                }
            }
        } finally {
            conn.disconnect();
        }
        if (pos < end) throw new RuntimeException("Connection dropped");
    }

    private static void copyOld(Obb o, File old, File tmp, Progress p) throws Exception {
        long pos = tmp.length(), end = o.reuseAt + o.reuseLen;
        if (pos < o.reuseAt || pos >= end) return;
        try (RandomAccessFile in = new RandomAccessFile(old, "r"); FileOutputStream out = new FileOutputStream(tmp, true)) {
            in.seek(o.oldAt + (pos - o.reuseAt));
            byte[] buf = new byte[1 << 20];
            while (pos < end) {
                int n = in.read(buf, 0, (int) Math.min(buf.length, end - pos));
                if (n < 0) throw new RuntimeException("Old game data is truncated");
                out.write(buf, 0, n);
                pos += n;
                p.add(n, "Reusing data already on your phone...");
            }
        }
    }

    private static HttpURLConnection openWithRedirects(String urlStr, long rangeStart) throws Exception {
        String current = urlStr;
        for (int hops = 0; hops < 8; hops++) {
            HttpURLConnection conn = (HttpURLConnection) new URL(current).openConnection();
            conn.setInstanceFollowRedirects(false);
            conn.setConnectTimeout(20000);
            conn.setReadTimeout(30000);
            conn.setRequestProperty("User-Agent", "ProjectDigimon-Android/1.17");
            if (rangeStart > 0) {
                conn.setRequestProperty("Range", "bytes=" + rangeStart + "-");
            }
            int code = conn.getResponseCode();
            if (code == 301 || code == 302 || code == 303 || code == 307 || code == 308) {
                String loc = conn.getHeaderField("Location");
                conn.disconnect();
                if (loc == null) throw new RuntimeException("Redirect missing Location");
                current = loc;
                continue;
            }
            return conn;
        }
        throw new RuntimeException("Too many redirects");
    }

    private static String sha256File(File f) throws Exception {
        MessageDigest md = MessageDigest.getInstance("SHA-256");
        try (InputStream in = new java.io.FileInputStream(f)) {
            byte[] buf = new byte[1 << 20];
            int n;
            while ((n = in.read(buf)) != -1) {
                md.update(buf, 0, n);
            }
        }
        byte[] dig = md.digest();
        StringBuilder sb = new StringBuilder(64);
        for (byte b : dig) sb.append(String.format("%02x", b & 0xff));
        return sb.toString();
    }
}
