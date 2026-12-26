package org.recomp.data;

import java.io.BufferedReader;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.io.InputStreamReader;
import java.io.RandomAccessFile;
import java.net.HttpURLConnection;
import java.net.URL;
import java.net.URLEncoder;
import java.security.MessageDigest;
import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;
import java.util.regex.Matcher;
import java.util.regex.Pattern;
import java.util.zip.Inflater;

/* Downloads the player's own copy from GOG: the player signs in on GOG's page, GOG hands out links only to owners of the game.
 * GOG stores a game as zlib chunks of up to 10 MB named by their MD5. Each chunk is checked before it is written, so a file that
 * stopped half way goes on at the last whole chunk. The list comes from gog_manifest.py (assets/gogdata.txt), which has compared it
 * with the copy that was recompiled. Plain Java without Android classes: test/run_gog.sh runs exactly this code on a computer. */
public final class GogData implements Source {
    private static final class Chunk { long packed, size; String packedMd5, md5; }
    private static final class Item { String name; long size; final List<Chunk> chunks = new ArrayList<>(); String box; long at; boolean keep; }

    /* the client id of GOG's own launcher; every open source GOG client uses it (it is not a secret of the player) */
    static final String CLIENT = "46899977096215655", CLIENT_KEY = "9d85c43b1482497dbbce61f6e4aa173a433796eeae2ca8c5f6129f2dc4de46d9";
    public static final String DONE = "https://embed.gog.com/on_login_success";
    public String authBase = "https://auth.gog.com", contentBase = "https://content-system.gog.com";
    public String title = "", product = "";
    private final Map<String, Item> items = new LinkedHashMap<>(), boxes = new LinkedHashMap<>();
    private final Map<String, Long> sizes = new LinkedHashMap<>();
    public int tries = 40;              /* failures in a row without one whole new chunk before giving up */
    public long firstWait = 1000;       /* ms, doubles up to 30 s */
    private String access;
    private List<String> links; private int link;

    /* lines: title T | product ID | file SIZE NAME | box SIZE NAME (a container of small files) | + PACKED SIZE PACKEDMD5 MD5 (chunk of
     * the file or box above) | in BOX OFFSET SIZE NAME (a small file inside a box) |
     * keep NAME (the game writes to this file: once it is there it is never replaced) */
    public static GogData parse(InputStream in) throws IOException {
        GogData g = new GogData(); Item cur = null;
        try (BufferedReader r = new BufferedReader(new InputStreamReader(in, "UTF-8"))) {
            for (String l; (l = r.readLine()) != null; ) {
                if (l.startsWith("title ")) g.title = l.substring(6);
                else if (l.startsWith("product ")) g.product = l.substring(8);
                else if (l.startsWith("file ") || l.startsWith("box ")) {
                    String[] f = l.split(" ", 3);
                    cur = new Item(); cur.size = Long.parseLong(f[1]); cur.name = safe(f[2]);
                    if (f[0].equals("box")) g.boxes.put(cur.name, cur); else { g.items.put(cur.name, cur); g.sizes.put(cur.name, cur.size); }
                } else if (l.startsWith("+ ") && cur != null) {
                    String[] f = l.split(" "); Chunk c = new Chunk();
                    c.packed = Long.parseLong(f[1]); c.size = Long.parseLong(f[2]); c.packedMd5 = f[3]; c.md5 = f[4]; cur.chunks.add(c);
                } else if (l.startsWith("in ")) {
                    String[] f = l.split(" ", 5); Item i = new Item();
                    i.box = f[1]; i.at = Long.parseLong(f[2]); i.size = Long.parseLong(f[3]); i.name = safe(f[4]);
                    g.items.put(i.name, i); g.sizes.put(i.name, i.size);
                } else if (l.startsWith("keep ")) {
                    Item i = g.items.get(l.substring(5));
                    if (i != null) { i.keep = true; g.sizes.put(i.name, -1L); }
                }
            }
        }
        return g;
    }
    private static String safe(String n) throws IOException {
        if (n.startsWith("/") || n.contains("..") || n.contains("\\")) throw new IOException("bad name " + n);
        return n;
    }

    @Override public boolean needsToken() { return true; }
    @Override public Map<String, Long> files() { return sizes; }
    private static boolean there(File dir, Item i) { File f = new File(dir, i.name); return f.isFile() && (i.keep || f.length() == i.size); }
    private static File part(File dir, Item i) { return new File(dir, i.name + ".download"); }
    private static long packed(Item i) { long n = 0; for (Chunk c : i.chunks) n += c.packed; return n; }
    /* whole chunks in the unfinished file: {count, bytes in the file, bytes downloaded for them} */
    private static long[] have(File dir, Item i) {
        long len = part(dir, i).length(), at = 0, got = 0; int n = 0;
        for (Chunk c : i.chunks) { if (at + c.size > len) break; at += c.size; got += c.packed; n++; }
        return new long[] { n, at, got };
    }
    private List<Item> todo(File dir) {
        List<Item> r = new ArrayList<>(); Map<String, Item> need = new LinkedHashMap<>();
        for (Item i : items.values()) if (!there(dir, i)) { if (i.box != null) { if (!there(dir, boxes.get(i.box))) need.put(i.box, boxes.get(i.box)); } else r.add(i); }
        r.addAll(0, need.values());
        return r;
    }
    @Override public long packedLeft(File dir) { long n = 0; for (Item i : todo(dir)) n += packed(i) - have(dir, i)[2]; return n; }

    /* ---- sign-in ---- */
    public static String loginUrl() {
        return "https://auth.gog.com/auth?client_id=" + CLIENT + "&redirect_uri=" + enc(DONE + "?origin=client") + "&response_type=code&layout=client2";
    }
    /* the code in the address GOG ends on, or null for any other address */
    public static String codeIn(String url) {
        if (url == null || !url.startsWith(DONE)) return null;
        Matcher m = Pattern.compile("[?&]code=([^&#\\s]+)").matcher(url);
        return m.find() ? m.group(1) : null;
    }
    private static String enc(String s) { try { return URLEncoder.encode(s, "UTF-8"); } catch (IOException e) { throw new RuntimeException(e); } }
    /* code -> refresh token, which is what the app keeps */
    public String login(String code) throws IOException { return token("authorization_code&code=" + enc(code) + "&redirect_uri=" + enc(DONE + "?origin=client")); }
    private String token(String grant) throws IOException {
        String j = text(authBase + "/token?client_id=" + CLIENT + "&client_secret=" + CLIENT_KEY + "&grant_type=" + grant, null);
        access = field(j, "access_token"); String r = field(j, "refresh_token");
        if (access == null || r == null) throw new IOException("GOG sent no sign-in token");
        return r;
    }
    private void refresh(Secret s) throws IOException {
        String old = s.get();
        if (old == null || old.isEmpty()) throw new AccessException("Please sign in to GOG");
        s.put(token("refresh_token&refresh_token=" + enc(old)));
    }

    private static String field(String json, String key) {
        Matcher m = Pattern.compile("\"" + key + "\"\\s*:\\s*(?:\"((?:[^\"\\\\]|\\\\.)*)\"|(-?[0-9.]+))").matcher(json);
        return !m.find() ? null : m.group(1) != null ? plain(m.group(1)) : m.group(2);
    }
    private static String plain(String s) {
        StringBuilder o = new StringBuilder();
        for (int i = 0; i < s.length(); i++) {
            char c = s.charAt(i);
            if (c != '\\' || i + 1 >= s.length()) { o.append(c); continue; }
            c = s.charAt(++i);
            if (c == 'u' && i + 4 < s.length()) { o.append((char) Integer.parseInt(s.substring(i + 1, i + 5), 16)); i += 4; } else o.append(c);
        }
        return o.toString();
    }
    /* address patterns for chunks, best first; {path} is still open */
    private void openLinks(Secret s) throws IOException {
        if (access == null) refresh(s);
        String u = contentBase + "/products/" + product + "/secure_link?generation=2&path=/&_version=2", j;
        try { j = text(u, access); }
        catch (AccessException e) {
            refresh(s);
            try { j = text(u, access); } catch (AccessException x) { throw new AccessException("This GOG account does not own " + title); }
        }
        List<String> r = new ArrayList<>();
        Matcher m = Pattern.compile("\"url_format\"\\s*:\\s*\"((?:[^\"\\\\]|\\\\.)*)\"").matcher(j), p = Pattern.compile("\"parameters\"\\s*:\\s*\\{([^}]*)\\}").matcher(j);
        for (int at = 0; m.find() && p.find(at); at = p.end()) {
            String f = plain(m.group(1));
            Matcher kv = Pattern.compile("\"(\\w+)\"\\s*:\\s*(?:\"((?:[^\"\\\\]|\\\\.)*)\"|(-?[0-9.]+))").matcher(p.group(1));
            while (kv.find()) {
                String v = kv.group(2) != null ? plain(kv.group(2)) : kv.group(3);
                f = f.replace("{" + kv.group(1) + "}", kv.group(1).equals("path") ? v.replaceAll("/+$", "") + "{chunk}" : v);
            }
            if (f.contains("{chunk}") && (f.startsWith("https://") || !contentBase.startsWith("https://"))) r.add(f);
        }
        if (r.isEmpty()) throw new IOException("GOG sent no download address");
        links = r; link = 0;
    }

    private static HttpURLConnection open(String u, String bearer) throws IOException {
        HttpURLConnection c = (HttpURLConnection) new URL(u).openConnection();
        c.setConnectTimeout(20000); c.setReadTimeout(30000);
        c.setRequestProperty("User-Agent", "recomp-download"); c.setRequestProperty("Accept-Encoding", "identity");
        if (bearer != null) { c.setInstanceFollowRedirects(false); c.setRequestProperty("Authorization", "Bearer " + bearer); }
        return c;
    }
    private static String text(String u, String bearer) throws IOException {
        HttpURLConnection c = open(u, bearer);
        int code = c.getResponseCode();
        if (code >= 400 && code < 500 && code != 408 && code != 429) { c.disconnect(); throw new AccessException("GOG refused the sign-in (" + code + "). Please sign in again."); }
        if (code != 200) { c.disconnect(); throw new IOException("GOG answered " + code); }
        ByteArrayOutputStream o = new ByteArrayOutputStream(); byte[] b = new byte[8192];
        try (InputStream in = c.getInputStream()) { for (int n; (n = in.read(b)) > 0; ) o.write(b, 0, n); }
        return o.toString("UTF-8");
    }

    /* ---- download ---- */
    private long done, total;
    @Override public void download(File dir, Secret secret, Listener l) throws IOException {
        if (!dir.isDirectory() && !dir.mkdirs()) throw new IOException("cannot create " + dir);
        List<Item> todo = todo(dir); long need = 64L << 20;
        total = 0; done = 0;
        for (Item i : items.values()) total += packed(i);
        for (Item i : boxes.values()) total += packed(i);
        done = total;
        for (Item i : todo) { long[] h = have(dir, i); done -= packed(i) - h[2]; need += i.size - h[1]; }
        if (dir.getUsableSpace() < need)
            throw new IOException(String.format("Not enough free storage: %.1f GB needed, %.1f GB free", need / 1e9, dir.getUsableSpace() / 1e9));
        l.progress("Connecting to GOG", done, total);
        for (Item i : todo) fetch(dir, i, secret, l);
        unbox(dir);
        String m = Source.firstMissing(this, dir);
        if (m != null) throw new IOException(m + " is missing after the download");
        for (Item b : boxes.values()) new File(dir, b.name).delete();
        l.progress("Ready", total, total);
    }

    private void fetch(File dir, Item i, Secret secret, Listener l) throws IOException {
        File p = part(dir, i), up = p.getParentFile(), out = new File(dir, i.name);
        if (!up.isDirectory() && !up.mkdirs()) throw new IOException("cannot create " + up);
        long[] h = have(dir, i);
        try (RandomAccessFile f = new RandomAccessFile(p, "rw")) {
            f.setLength(h[1]); f.seek(h[1]);
            for (int k = (int) h[0]; k < i.chunks.size(); k++) f.write(chunk(dir, i.chunks.get(k), secret, l));
            f.getFD().sync();
        }
        if (p.length() != i.size) { p.delete(); throw new IOException(i.name + " has the wrong size"); }
        if (out.exists() && !out.delete() || !p.renameTo(out)) throw new IOException("cannot write " + out);
    }

    private byte[] chunk(File dir, Chunk c, Secret secret, Listener l) throws IOException {
        long wait = firstWait, start = done;
        for (int failures = 0; ; ) {
            if (l.cancelled()) throw new IOException("Paused");
            HttpURLConnection h = null;
            try {
                if (links == null) openLinks(secret);
                String m = c.packedMd5;
                h = open(links.get(link % links.size()).replace("{chunk}", "/" + m.substring(0, 2) + "/" + m.substring(2, 4) + "/" + m), null);
                int code = h.getResponseCode();
                if (code == 401 || code == 403) { links = null; throw new IOException("link expired"); }    /* links live for some hours */
                if (code != 200) throw new IOException("server answered " + code);
                byte[] b = new byte[(int) c.packed]; int n = 0;
                try (InputStream in = h.getInputStream()) {
                    for (int k; n < b.length && (k = in.read(b, n, Math.min(b.length - n, 1 << 16))) > 0; ) {
                        n += k; done += k; l.progress("Downloading", done, total);
                        if (l.cancelled()) throw new IOException("Paused");
                    }
                    if (n == b.length && in.read() >= 0) throw new IOException("piece too long");
                }
                if (n < b.length) throw new IOException("connection closed early");
                if (!md5(b).equals(c.packedMd5)) throw new IOException("piece arrived damaged");
                byte[] o = new byte[(int) c.size]; Inflater z = new Inflater();
                try { z.setInput(b); int k = 0; for (int r; k < o.length && (r = z.inflate(o, k, o.length - k)) > 0; ) k += r; if (k != o.length) throw new IOException("piece too short"); }
                catch (java.util.zip.DataFormatException e) { throw new IOException("piece does not unpack"); }
                finally { z.end(); }
                if (!md5(o).equals(c.md5)) throw new IOException("piece unpacks to something else");
                h = null;                   /* keep the connection for the next chunk */
                return o;
            } catch (AccessException e) { throw e;
            } catch (IOException e) {
                done = start;
                if (l.cancelled()) throw new IOException("Paused");
                if (dir.getUsableSpace() < (16L << 20)) throw new IOException("The phone's storage is full");
                if (++failures >= tries) throw new IOException("No connection (" + e.getMessage() + ")");
                link++;                     /* GOG names several servers */
                l.progress("Waiting for the connection (" + e.getMessage() + ")", done, total);
                for (long t = 0; t < wait && !l.cancelled(); t += 100) try { Thread.sleep(Math.min(100, wait)); } catch (InterruptedException x) { throw new IOException("Paused"); }
                wait = Math.min(wait * 2, 30000);
            } finally { if (h != null) h.disconnect(); }
        }
    }

    private void unbox(File dir) throws IOException {
        for (Item i : items.values()) {
            if (i.box == null || there(dir, i)) continue;
            File tmp = part(dir, i), up = tmp.getParentFile(), out = new File(dir, i.name);
            if (!up.isDirectory() && !up.mkdirs()) throw new IOException("cannot create " + up);
            byte[] b = new byte[(int) i.size];
            try (RandomAccessFile f = new RandomAccessFile(new File(dir, i.box), "r")) { f.seek(i.at); f.readFully(b); }
            try (RandomAccessFile o = new RandomAccessFile(tmp, "rw")) { o.setLength(0); o.write(b); }
            if (!tmp.renameTo(out)) throw new IOException("cannot write " + out);
        }
    }
    private static String md5(byte[] b) throws IOException {
        try {
            StringBuilder h = new StringBuilder();
            for (byte x : MessageDigest.getInstance("MD5").digest(b)) h.append(Character.forDigit(x >> 4 & 15, 16)).append(Character.forDigit(x & 15, 16));
            return h.toString();
        } catch (java.security.NoSuchAlgorithmException e) { throw new IOException(e); }
    }
}
