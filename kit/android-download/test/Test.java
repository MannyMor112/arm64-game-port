import org.recomp.data.GameData;
import java.io.*;
public class Test {
    static class L implements GameData.Listener {
        long last, stopAt = Long.MAX_VALUE; boolean stop, over;
        public void progress(String w, long d, long t) { if (System.getenv("V") != null && !w.equals("Downloading")) System.out.println(d + " " + w); if (d < 0 || d > t) over = true; last = d; if (d >= stopAt) stop = true; }
        public boolean cancelled() { return stop; }
    }
    static void check(boolean ok, String s) { System.out.println((ok ? "ok   " : "FAIL ") + s); if (!ok) System.exit(1); }
    public static void main(String[] a) throws Exception {
        GameData g; try (InputStream in = new FileInputStream(a[0])) { g = GameData.parse(in); }
        g.firstWait = 50; File dir = new File(a[1]);
        String r = "none"; try { g.download(dir, "expired", new L()); } catch (GameData.AccessException e) { r = "access"; }
        check(r.equals("access"), "refused token is reported as such");
        r = "none"; try { g.download(dir, (String) null, new L()); } catch (GameData.AccessException e) { r = "access"; }
        check(r.equals("access"), "missing token is reported as such");
        L l = new L(); l.stopAt = 300000; r = ""; try { g.download(dir, "good", l); } catch (IOException e) { r = e.getMessage(); }
        check(r.equals("Paused") && !g.missing(dir).isEmpty(), "pause keeps the partial file");
        long left = g.packedLeft(dir); long all = 0; for (GameData.Item i : g.items) all += i.packed;
        check(left < all, "resume starts at " + (all - left) + " of " + all);
        l = new L(); g.download(dir, "good", l);
        check(g.missing(dir).isEmpty() && l.last == all && !l.over, "cut, refused and damaged pieces are repaired, progress stays in range");
        int extra = 0; for (File f : dir.listFiles()) if (f.getName().contains(".download") || f.getName().contains(".unpack")) extra++;
        check(extra == 0, "no temporary files left");
        GameData off; try (InputStream in = new FileInputStream(a[0])) { off = GameData.parse(in); }
        off.url = "http://127.0.0.1:9/none"; off.firstWait = 10; off.tries = 3;
        r = ""; try { off.download(new File(a[1] + "-off"), "good", new L()); } catch (IOException e) { r = e.getMessage(); }
        check(r.startsWith("No connection"), "offline ends with a clear message: " + r);
    }
}
