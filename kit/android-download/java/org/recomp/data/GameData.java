package org.recomp.data;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.InputStreamReader;
import java.net.HttpURLConnection;
import java.net.URL;
import java.security.MessageDigest;
import java.util.ArrayList;
import java.util.List;
import java.util.zip.Inflater;
import java.util.zip.InflaterInputStream;

/* Fetches a game's files from one zip on a web server, file by file with HTTP ranges: no second copy of the whole zip on the phone,
 * resumes where it stopped, checks the SHA-256 of every file. The list comes from make_manifest.py (assets/gamedata.txt).
 * Plain Java without Android classes, so test/run.sh runs exactly this code on a computer. */
public final class GameData implements Source {
    public static final class Item { public String name; public int method; public long offset, packed, size; public String sha; }

    public String title = "", url = "", auth = "none", tokenUrl = "", tokenHelp = "";
    public final List<Item> items = new ArrayList<>();
    public int tries = 40;              /* failures in a row without a single new byte before giving up */
    public long firstWait = 1000;       /* ms, doubles up to 30 s */

    public static GameData parse(InputStream in) throws IOException {
        GameData g = new GameData();
        try (BufferedReader r = new BufferedReader(new InputStreamReader(in, "UTF-8"))) {
            for (String l; (l = r.readLine()) != null; ) {
                int sp = l.indexOf(' ');
                if (sp < 0 || l.startsWith("#")) continue;
                String k = l.substring(0, sp), v = l.substring(sp + 1);
                switch (k) {
                    case "title": g.title = v; break;
                    case "url": g.url = v; break;
                    case "auth": g.auth = v; break;
                    case "token_url": g.tokenUrl = v; break;
                    case "token_help": g.tokenHelp = v; break;
                    case "file": {      /* method offset packed size sha256 name */
                        String[] f = v.split(" ", 6);
                        Item i = new Item();
                        i.method = Integer.parseInt(f[0]); i.offset = Long.parseLong(f[1]); i.packed = Long.parseLong(f[2]);
                        i.size = Long.parseLong(f[3]); i.sha = f[4]; i.name = f[5];
                        if (i.name.startsWith("/") || i.name.contains("..") || i.name.contains("\\")) throw new IOException("bad name " + i.name);
                        g.items.add(i);
                        break;
                    }
                    default:
                }
            }
        }
        return g;
    }

    @Override public boolean needsToken() { return auth.equals("github"); }
    @Override public java.util.Map<String, Long> files() {
        java.util.Map<String, Long> m = new java.util.LinkedHashMap<>();
        for (Item i : items) m.put(i.name, i.size);
        return m;
    }
    public List<Item> missing(File dir) {
        List<Item> m = new ArrayList<>();
        for (Item i : items) { File f = new File(dir, i.name); if (!f.isFile() || f.length() != i.size) m.add(i); }
        return m;
    }
    @Override public long packedLeft(File dir) {
        long n = 0;
        for (Item i : missing(dir)) n += Math.max(0, i.packed - part(dir, i).length());
        return n;
    }
    private static File part(File dir, Item i) { return new File(dir, i.name + ".download"); }

    @Override public void download(File dir, Secret secret, Listener l) throws IOException { download(dir, secret.get(), l); }
    public void download(File dir, String token, Listener l) throws IOException {
        if (!dir.isDirectory() && !dir.mkdirs()) throw new IOException("cannot create " + dir);
        List<Item> todo = missing(dir);
        long total = 0, done = 0, unpacked = 0, largest = 0;
        for (Item i : items) total += i.packed;
        done = total;
        for (Item i : todo) {
            long have = Math.min(part(dir, i).length(), i.packed);
            done -= i.packed - have; unpacked += i.size - have; largest = Math.max(largest, i.packed);
        }
        long need = unpacked + largest + (64L << 20);
        if (dir.getUsableSpace() < need)
            throw new IOException(String.format("Not enough free storage: %.1f GB needed, %.1f GB free", need / 1e9, dir.getUsableSpace() / 1e9));
        for (Item i : todo) {
            for (int attempt = 0; ; attempt++) {
                done = fetch(dir, i, token, l, done, total);
                l.progress("Checking " + i.name, done, total);
                if (unpack(dir, i)) break;
                done -= i.packed;
                if (attempt == 1) throw new IOException(i.name + " arrived damaged twice");
            }
        }
        l.progress("Ready", total, total);
    }

    private long fetch(File dir, Item i, String token, Listener l, long done, long total) throws IOException {
        File p = part(dir, i), up = p.getParentFile();
        if (!up.isDirectory() && !up.mkdirs()) throw new IOException("cannot create " + up);
        if (p.length() > i.packed && !p.delete()) throw new IOException("cannot replace " + p);
        p.createNewFile();
        int failures = 0; long wait = firstWait;
        while (p.length() < i.packed) {
            if (l.cancelled()) throw new IOException("Paused");
            long pos = p.length(), before = pos;
            HttpURLConnection c = null;
            try {
                c = open(i.offset + pos, i.offset + i.packed - 1, token);
                try (InputStream in = c.getInputStream(); FileOutputStream out = new FileOutputStream(p, true)) {
                    byte[] b = new byte[1 << 16];
                    for (int n; pos < i.packed && (n = in.read(b, 0, (int) Math.min(b.length, i.packed - pos))) > 0; ) {
                        out.write(b, 0, n); pos += n; done += n;
                        l.progress("Downloading", done, total);
                        if (l.cancelled()) throw new IOException("Paused");
                    }
                }
                if (pos < i.packed) throw new IOException("connection closed early");
            } catch (AccessException e) {
                throw e;
            } catch (IOException e) {
                if (l.cancelled()) throw new IOException("Paused");
                if (dir.getUsableSpace() < (16L << 20)) throw new IOException("The phone's storage is full");
                if (p.length() > before) { failures = 0; wait = firstWait; }
                if (++failures >= tries) throw new IOException("No connection (" + e.getMessage() + ")");
                done += p.length() - pos;
                l.progress("Waiting for the connection (" + e.getMessage() + ")", done, total);
                for (long t = 0; t < wait && !l.cancelled(); t += 100) try { Thread.sleep(100); } catch (InterruptedException x) { throw new IOException("Paused"); }
                wait = Math.min(wait * 2, 30000);
            } finally { if (c != null) c.disconnect(); }
        }
        return done;
    }

    /* The token goes only to the first host: storage servers that a release redirects to must not see it and refuse requests with it. */
    private HttpURLConnection open(long from, long to, String token) throws IOException {
        URL u = new URL(url); String first = u.getAuthority();
        for (int hop = 0; hop < 6; hop++) {
            HttpURLConnection c = (HttpURLConnection) u.openConnection();
            c.setInstanceFollowRedirects(false);
            c.setConnectTimeout(20000); c.setReadTimeout(30000);
            c.setRequestProperty("User-Agent", "recomp-download");
            c.setRequestProperty("Accept", "application/octet-stream");
            c.setRequestProperty("Accept-Encoding", "identity");
            c.setRequestProperty("Range", "bytes=" + from + "-" + to);
            boolean home = u.getAuthority().equals(first);
            if (home && token != null && !token.isEmpty()) c.setRequestProperty("Authorization", "Bearer " + token);
            int code = c.getResponseCode();
            if (code == 206) {
                String r = c.getHeaderField("Content-Range");
                if (r == null || !r.startsWith("bytes " + from + "-")) { c.disconnect(); throw new IOException("wrong range " + r); }
                return c;
            }
            String to2 = c.getHeaderField("Location");
            c.disconnect();
            if (code >= 300 && code < 400 && to2 != null) {
                URL next = new URL(u, to2);
                if (u.getProtocol().equals("https") && !next.getProtocol().equals("https")) throw new IOException("redirect to an insecure address");
                u = next; continue;
            }
            if (home && needsToken() && (code == 401 || code == 403 || code == 404))
                throw new AccessException(code == 401 ? "The access token is wrong or has expired" : "The access token does not allow this download (" + code + ")");
            if (code == 200) throw new IOException("server ignores ranges");
            throw new IOException("server answered " + code);
        }
        throw new IOException("too many redirects");
    }

    /* the downloaded piece is the raw zip member: unpack, compare, then put it in place in one step */
    private boolean unpack(File dir, Item i) throws IOException {
        File p = part(dir, i), tmp = new File(dir, i.name + ".unpack"), out = new File(dir, i.name);
        boolean ok = false;
        Inflater inf = i.method == 8 ? new Inflater(true) : null;
        try (InputStream raw = new FileInputStream(p);
             InputStream in = inf != null ? new InflaterInputStream(raw, inf, 1 << 16) : raw;
             FileOutputStream o = new FileOutputStream(tmp)) {
            MessageDigest md = MessageDigest.getInstance("SHA-256");
            byte[] b = new byte[1 << 18]; long n = 0;
            for (int k; (k = in.read(b)) > 0 && n <= i.size; n += k) { md.update(b, 0, k); o.write(b, 0, k); }
            StringBuilder h = new StringBuilder();
            for (byte x : md.digest()) h.append(String.format("%02x", x));
            ok = n == i.size && h.toString().equals(i.sha);
            o.getFD().sync();
        } catch (java.util.zip.ZipException | java.io.EOFException e) {
            ok = false;
        } catch (java.security.NoSuchAlgorithmException e) {
            throw new IOException(e);
        } finally { if (inf != null) inf.end(); }
        if (ok && !tmp.renameTo(out)) throw new IOException("cannot write " + out);
        if (!ok) tmp.delete();
        p.delete();
        return ok;
    }
}
