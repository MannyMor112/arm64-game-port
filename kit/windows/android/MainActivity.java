package org.recomp.fc3;

import android.app.Activity;
import android.content.Intent;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.view.View;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.OutputStream;
import java.io.BufferedReader;
import java.io.FileReader;
import java.util.zip.ZipEntry;
import java.util.zip.ZipInputStream;

/* Diagnostic boot 1: unpack the game directory from the APK, start the recompiled runtime as a child process with
 * stdout/stderr going to files/log.txt from the first line, and show the log. */
public class MainActivity extends Activity {
    private TextView logView;
    private final Handler ui = new Handler(Looper.getMainLooper());
    private File logFile;

    @Override
    protected void onCreate(Bundle b) {
        super.onCreate(b);
        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        Button share = new Button(this);
        share.setText("Share log");
        share.setOnClickListener(new View.OnClickListener() {
            public void onClick(View v) {
                Intent i = new Intent(Intent.ACTION_SEND);
                i.setType("text/plain");
                i.putExtra(Intent.EXTRA_TEXT, readLog());
                startActivity(Intent.createChooser(i, "Share log"));
            }
        });
        root.addView(share, new LinearLayout.LayoutParams(-1, -2));
        ScrollView sc = new ScrollView(this);
        logView = new TextView(this);
        logView.setTextSize(9);
        sc.addView(logView);
        root.addView(sc, new LinearLayout.LayoutParams(-1, -1));
        setContentView(root);
        logFile = new File(getFilesDir(), "log.txt");
        new Thread(new Runnable() {
            public void run() {
                try {
                    runGame();
                } catch (Throwable t) {
                    append("ACTIVITY ERROR: " + t + "\n");
                }
            }
        }).start();
        ui.postDelayed(new Runnable() {
            public void run() {
                logView.setText(readLog());
                ui.postDelayed(this, 1000);
            }
        }, 1000);
    }

    private void append(String s) {
        try {
            FileOutputStream f = new FileOutputStream(logFile, true);
            f.write(s.getBytes());
            f.close();
        } catch (Exception ignored) { }
    }

    private String readLog() {
        StringBuilder sb = new StringBuilder();
        try {
            BufferedReader r = new BufferedReader(new FileReader(logFile));
            String line;
            int n = 0;
            while ((line = r.readLine()) != null && n++ < 4000) sb.append(line).append('\n');
            r.close();
        } catch (Exception e) {
            return "(no log yet)\n";
        }
        return sb.toString();
    }

    private void runGame() throws Exception {
        File dir = new File(getFilesDir(), "game");
        if (!new File(dir, ".unpacked").exists()) {
            unpack(dir);
        }
        File bin = new File(getApplicationInfo().nativeLibraryDir, "libgame.so");
        String cmd = bin.getAbsolutePath() + " " + dir.getAbsolutePath() + " 10";
        if (!bin.canExecute()) append("WARN: " + bin + " not executable\n");
        append("exec: " + cmd + "\n");
        ProcessBuilder pb = new ProcessBuilder("sh", "-c", "exec " + cmd);
        pb.directory(dir);
        pb.redirectErrorStream(true);
        pb.environment().put("LD_LIBRARY_PATH", getApplicationInfo().nativeLibraryDir);
        pb.environment().put("W32_TRACE", "1");
        Process p = pb.start();
        InputStream in = p.getInputStream();
        byte[] buf = new byte[8192];
        int n;
        while ((n = in.read(buf)) > 0) append(new String(buf, 0, n));
        append("\n[exit " + p.waitFor() + "]\n");
    }

    private void unpack(File dir) throws Exception {
        dir.mkdirs();
        ZipInputStream z = new ZipInputStream(getAssets().open("gamedir.zip"));
        ZipEntry e;
        byte[] buf = new byte[1 << 16];
        while ((e = z.getNextEntry()) != null) {
            File out = new File(dir, e.getName());
            if (e.isDirectory()) { out.mkdirs(); continue; }
            out.getParentFile().mkdirs();
            OutputStream o = new FileOutputStream(out);
            int n;
            while ((n = z.read(buf)) > 0) o.write(buf, 0, n);
            o.close();
        }
        z.close();
        new FileOutputStream(new File(dir, ".unpacked")).close();
    }
}
