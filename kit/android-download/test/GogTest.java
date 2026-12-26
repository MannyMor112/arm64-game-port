import java.io.*; import java.util.*; import org.recomp.data.*;
public class GogTest {
    static class L implements Source.Listener { long stopAt = Long.MAX_VALUE, d, t; public void progress(String w, long d, long t) { this.d = d; this.t = t; if (d < 0 || d > t) bad++; } public boolean cancelled() { return d >= stopAt; } }
    static class S implements Source.Secret { String s; S(String s) { this.s = s; } public String get() { return s; } public void put(String x) { s = x; } }
    static int bad;
    static void is(boolean ok, String what) { System.out.println((ok ? "ok   " : "FAIL ") + what); if (!ok) System.exit(1); }
    static GogData load(String[] a) throws IOException { GogData g = GogData.parse(new FileInputStream(a[0])); g.authBase = g.contentBase = a[2]; g.firstWait = 5; return g; }
    public static void main(String[] a) throws Exception {
        File dir = new File(a[1]); GogData g = load(a); String r = "";
        is("good/code".equals(java.net.URLDecoder.decode(GogData.codeIn(GogData.DONE + "?origin=client&code=good%2Fcode"), "UTF-8")) && GogData.codeIn("https://www.gog.com/?code=x") == null, "sign-in code only from GOG's last page");
        try { g.download(dir, new S(null), new L()); } catch (Source.AccessException e) { r = "a"; } is(r.equals("a"), "asks for a sign-in");
        S s = new S(g.login("good/code")); is(s.s.equals("r0"), "code exchanged for a token");
        g = load(a);        /* a new start of the app: only the refresh token is left */
        long all = g.packedLeft(dir); L l = new L(); l.stopAt = all / 2; r = "";
        try { g.download(dir, s, l); } catch (IOException e) { r = e.getMessage(); } is(r.equals("Paused"), "pause: " + r);
        long left = g.packedLeft(dir); is(left < all && left > 0, "pause keeps whole chunks: " + left + " of " + all + " left");
        g = load(a); l = new L(); g.download(dir, s, l);
        is(Source.complete(g, dir) && l.d == l.t && bad == 0, "resumed and complete, progress never out of range");
        is(!s.s.equals("r0"), "newest refresh token is kept");
        is(g.packedLeft(dir) == 0, "nothing left to do");
        File k = new File(dir, "sub dir/s3.cfg"); byte[] old = java.nio.file.Files.readAllBytes(k.toPath());
        java.nio.file.Files.write(k.toPath(), "changed by the game".getBytes()); is(Source.complete(g, dir) && g.packedLeft(dir) == 0, "a settings file the game rewrote counts as present");
        java.nio.file.Files.write(k.toPath(), old);
        r = ""; try { load(a).download(new File(a[1] + "-poor"), new S("poor"), new L()); } catch (Source.AccessException e) { r = e.getMessage(); } is(r.contains("does not own"), "other account: " + r);
    }
}
