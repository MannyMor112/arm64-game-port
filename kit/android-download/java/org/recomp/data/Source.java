package org.recomp.data;

import java.io.File;
import java.io.IOException;
import java.util.Map;

/* Where the game files come from: GameData (one zip on a server) or GogData (the player's own GOG account). */
public interface Source {
    /* the server refused the stored access, or there is none */
    final class AccessException extends IOException { AccessException(String s) { super(s); } }
    interface Listener { void progress(String what, long done, long total); boolean cancelled(); }
    /* the stored secret (access token or GOG refresh token); put replaces it */
    interface Secret { String get(); void put(String s) throws IOException; }

    boolean needsToken();
    Map<String, Long> files();                      /* path below the game folder -> size, -1 if only its presence counts */
    long packedLeft(File dir);
    void download(File dir, Secret secret, Listener l) throws IOException;

    static boolean complete(Source s, File dir) { return firstMissing(s, dir) == null; }
    static String firstMissing(Source s, File dir) {
        for (Map.Entry<String, Long> e : s.files().entrySet()) {
            File f = new File(dir, e.getKey());
            if (!f.isFile() || (e.getValue() >= 0 && f.length() != e.getValue())) return e.getKey();
        }
        return null;
    }
}
