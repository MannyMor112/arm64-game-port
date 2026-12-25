package org.recomp.tmnt2;

import android.app.Activity;
import android.content.ContentResolver;
import android.content.Context;
import android.content.Intent;
import android.database.Cursor;
import android.net.Uri;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.provider.DocumentsContract;
import android.view.Gravity;
import android.view.WindowManager;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.TextView;
import java.io.BufferedInputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.OutputStream;
import java.security.MessageDigest;
import java.util.zip.ZipEntry;
import java.util.zip.ZipInputStream;
import org.recomp.data.DownloadUi;

/* Start screen: copies the player's own game files (a folder or a zip) into the app, checks them, starts the game. */
public class MainActivity extends Activity {
    private static final int PICK_FOLDER = 1, PICK_ZIP = 2;
    /* the build that was recompiled; any other TMNT2.exe has code at different addresses */
    private static final String EXE_SHA = "a75672dbf78ccde6c18d6dc2149891101e018f971e63a5623175f01a09a67267";
    private static final String[] NAMES = { "SeData.bin", "strbgm.vas", "TMNT2V00.DAT", "TMNT2V01.DAT", "TMNT2V02.DAT",
        "TMNT2V03.DAT", "TMNT2V04.DAT", "TMNT2V05.DAT", "TMNT.DAT", "TMNTE.DAT", "TrSeData.bin", "voice0.bin", "voice1.bin",
        "voice2.bin", "WaveData.bin", "ReadMe.htm" };
    private static final long[] SIZES = { 24508, 434857984, 209088512, 205139968, 197124096, 199387136, 189691904, 79562752,
        502067200, 118784, 40960, 44236800, 45991936, 22614016, 15364096, 45981 };
    private static final int[] HEIGHT = { 1080, 720, 480, 1200 };
    private static final String[] SHAPE = { "Full screen", "16:9", "Original 4:3" };

    private final Handler ui = new Handler(Looper.getMainLooper());
    private TextView status;
    private Button renderer, play, folder, zip, res, shape, load;
    private volatile boolean busy;
    private long copied, lastShown;
    private int resIdx, shapeIdx;
    private DownloadUi dl;

    static File gameDir(Context c) { return new File(c.getFilesDir(), "game"); }

    private String missing() {
        File d = gameDir(this);
        StringBuilder s = new StringBuilder();
        for (int i = 0; i < NAMES.length; i++) if (new File(d, NAMES[i]).length() != SIZES[i]) s.append(' ').append(NAMES[i]);
        if (!new File(d, "TMNT2.exe").exists()) s.append(" TMNT2.exe");
        return s.toString();
    }

    private void say(String s) { ui.post(() -> status.setText(s)); }
    private void refresh() {
        String m = missing();
        boolean down = dl.running(), idle = !busy && !down;
        play.setEnabled(idle && m.isEmpty()); folder.setEnabled(idle); zip.setEnabled(idle);
        load.setEnabled(!busy && !m.isEmpty() && dl.available()); load.setText(down ? "Pause download" : "Download");
        String d = dl.status();
        if (!busy) status.setText(m.isEmpty() && !down ? "Game files ready." : d != null ? d
            : m.split(" ").length > NAMES.length ? "The game files are needed once: download them (1.7 GB), or import a folder or zip."
            : "Still missing:" + m);
    }

    @Override
    protected void onCreate(Bundle b) {
        super.onCreate(b);
        resIdx = Math.min(getPreferences(0).getInt("height", 0), HEIGHT.length - 1);
        shapeIdx = Math.min(getPreferences(0).getInt("shape", 0), SHAPE.length - 1);
        dl = new DownloadUi(this, gameDir(this), this::refresh);
        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setGravity(Gravity.CENTER);
        root.setBackgroundColor(0xff0c1810);
        root.setPadding(60, 30, 60, 30);
        root.addView(label("TMNT 2: Battle Nexus", 24, 0xff8fe05a));
        root.addView(label("Windows game recompiled for ARM64", 14, 0xffa0b0a0));
        status = label("", 15, 0xffe0e8e0);
        status.setPadding(0, 30, 0, 30);
        root.addView(status);
        LinearLayout row = new LinearLayout(this), row2 = new LinearLayout(this);
        play = button(row, "Play", () -> {
            int[] m = mode(); writeIni(m);
            startActivity(new Intent(this, GameActivity.class).putExtra("mode", m[0] + "x" + m[1])
                .putExtra("safe", getPreferences(0).getBoolean("safe", false)));
        });
        shape = button(row, SHAPE[shapeIdx], () -> {
            shapeIdx = (shapeIdx + 1) % SHAPE.length; shape.setText(SHAPE[shapeIdx]); res.setText(resName());
            getPreferences(0).edit().putInt("shape", shapeIdx).apply();
        });
        res = button(row, resName(), () -> {
            resIdx = (resIdx + 1) % HEIGHT.length; res.setText(resName());
            getPreferences(0).edit().putInt("height", resIdx).apply();
        });
        renderer = button(row, "", () -> {
            getPreferences(0).edit().putBoolean("safe", !getPreferences(0).getBoolean("safe", false)).apply(); rendererName();
        });
        rendererName();
        button(row, "Log", () -> startActivity(new Intent(this, LogActivity.class)));
        load = button(row2, "Download", () -> { if (dl.running()) dl.stop(); else dl.begin(true); });
        folder = button(row2, "Import folder", () -> startActivityForResult(new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE), PICK_FOLDER));
        zip = button(row2, "Import zip", () -> startActivityForResult(
            new Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType("*/*"), PICK_ZIP));
        root.addView(row); root.addView(row2);
        root.addView(label("Controls: left thumb moves, WEAK confirms, JUMP cancels, START joins and skips scenes, PAUSE pauses.\n"
            + "Controllers work too: X weak/confirm, Y strong, A jump/cancel, B shuriken, R1 dash, L1 guard, L2 swap turtle.", 13, 0xffa0b0a0));
        setContentView(root);
    }
    @Override protected void onResume() {
        super.onResume(); refresh(); dl.resume();
        if (!busy && !missing().isEmpty()) dl.begin(false);     /* first start: offer the download without a button press */
    }
    @Override protected void onPause() { dl.pause(); super.onPause(); }

    /* picture size: the chosen height, and a width that gives the chosen shape on this display */
    private int[] mode() {
        android.graphics.Point p = new android.graphics.Point();
        getWindowManager().getDefaultDisplay().getRealSize(p);
        int w = Math.max(p.x, p.y), h = Math.min(p.x, p.y), H = HEIGHT[resIdx];
        double a = shapeIdx == 0 ? Math.min(Math.max((double) w / h, 4 / 3.0), 2.4) : shapeIdx == 1 ? 16 / 9.0 : 4 / 3.0;
        return new int[] { (int) Math.round(H * a / 2) * 2, H };
    }
    private void rendererName() { renderer.setText(getPreferences(0).getBoolean("safe", false) ? "Renderer: simple" : "Renderer: fast"); }
    private String resName() { int[] m = mode(); return m[0] + "x" + m[1]; }
    private TextView label(String s, float size, int color) {
        TextView t = new TextView(this);
        t.setText(s); t.setTextSize(size); t.setTextColor(color); t.setGravity(Gravity.CENTER);
        return t;
    }
    private Button button(LinearLayout row, String s, Runnable r) {
        Button x = new Button(this);
        x.setText(s); x.setOnClickListener(v -> r.run());
        row.addView(x, new LinearLayout.LayoutParams(0, -2, 1f));
        return x;
    }

    private void writeIni(int[] m) {
        try (FileOutputStream o = new FileOutputStream(new File(gameDir(this), "TMNT2.ini"))) {
            o.write(("[SCREEN]\r\nWIDTH=" + m[0] + "\r\nHEIGHT=" + m[1] + "\r\nDEPTH=32\r\n").getBytes());
        } catch (Exception e) { LogActivity.jlog(new File(getFilesDir(), "tmnt2.log"), "ini: " + e); }
    }

    @Override
    protected void onActivityResult(int req, int result, Intent data) {
        super.onActivityResult(req, result, data);
        if (result != RESULT_OK || data == null || data.getData() == null || busy) return;
        Uri u = data.getData();
        busy = true; copied = 0; refresh();
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        new Thread(() -> {
            String end = null;
            try {
                File d = gameDir(this);
                if (!d.isDirectory() && !d.mkdirs()) throw new java.io.IOException("cannot create " + d);
                exeNote = "";
                if (req == PICK_ZIP) importZip(u); else importFolder(u, DocumentsContract.getTreeDocumentId(u), 0);
                if (!missing().isEmpty()) end = "Still missing:" + missing() + exeNote;
            } catch (Throwable t) { end = "Import failed: " + t; }
            final String e = end;
            ui.post(() -> {
                busy = false; refresh();
                getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
                if (e != null) status.setText(e);
            });
        }, "import").start();
    }

    private String exeNote = "";
    /* index into NAMES, NAMES.length for the exe, -1 for files the game does not need */
    private static int wanted(String name) {
        if (name.equalsIgnoreCase("TMNT2.exe")) return NAMES.length;
        for (int i = 0; i < NAMES.length; i++) if (NAMES[i].equalsIgnoreCase(name)) return i;
        return -1;
    }

    private void take(int idx, InputStream in) throws Exception {
        String name = idx == NAMES.length ? "TMNT2.exe" : NAMES[idx];
        File part = new File(gameDir(this), name + ".part"), out = new File(gameDir(this), name);
        MessageDigest md = MessageDigest.getInstance("SHA-256");
        byte[] buf = new byte[1 << 20];
        try (OutputStream o = new FileOutputStream(part)) {
            int n;
            while ((n = in.read(buf)) > 0) {
                o.write(buf, 0, n);
                if (idx == NAMES.length) md.update(buf, 0, n);
                copied += n;
                if (copied - lastShown > 20000000 || copied < lastShown) {
                    lastShown = copied; say("Copying " + name + "\n" + copied / 1000000 + " of about 2150 MB");
                }
            }
        }
        if (idx == NAMES.length) {
            StringBuilder h = new StringBuilder();
            for (byte x : md.digest()) h.append(String.format("%02x", x));
            if (!h.toString().equals(EXE_SHA)) {
                part.delete();
                exeNote = "\nA TMNT2.exe was found, but it is not the no-CD version this port was made from.";
                return;
            }
        }
        if (!part.renameTo(out)) throw new java.io.IOException("cannot write " + out);
    }

    private void importZip(Uri u) throws Exception {
        try (ZipInputStream z = new ZipInputStream(new BufferedInputStream(getContentResolver().openInputStream(u), 1 << 20))) {
            ZipEntry e;
            while ((e = z.getNextEntry()) != null) {
                String n = e.getName().substring(e.getName().replace('\\', '/').lastIndexOf('/') + 1);
                int idx = wanted(n);
                if (idx >= 0 && !e.isDirectory()) take(idx, z);
            }
        }
    }

    private void importFolder(Uri tree, String doc, int depth) throws Exception {
        ContentResolver r = getContentResolver();
        try (Cursor c = r.query(DocumentsContract.buildChildDocumentsUriUsingTree(tree, doc), new String[] {
                DocumentsContract.Document.COLUMN_DOCUMENT_ID, DocumentsContract.Document.COLUMN_DISPLAY_NAME,
                DocumentsContract.Document.COLUMN_MIME_TYPE }, null, null, null)) {
            while (c != null && c.moveToNext()) {
                String id = c.getString(0), name = c.getString(1);
                if (DocumentsContract.Document.MIME_TYPE_DIR.equals(c.getString(2))) {
                    if (depth < 3) importFolder(tree, id, depth + 1);
                    continue;
                }
                int idx = wanted(name);
                if (idx < 0 || (idx < NAMES.length && new File(gameDir(this), NAMES[idx]).length() == SIZES[idx])) continue;
                try (InputStream in = r.openInputStream(DocumentsContract.buildDocumentUriUsingTree(tree, id))) { take(idx, in); }
            }
        }
    }
}
