package org.recomp.aa;

import android.app.Activity;
import android.content.ClipData;
import android.content.ClipboardManager;
import android.content.Context;
import android.content.Intent;
import android.graphics.Typeface;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import android.widget.Toast;
import java.io.File;
import java.io.FileOutputStream;
import java.io.RandomAccessFile;

public class LogActivity extends Activity {
    private TextView tv;
    private File logf;
    private final Handler handler = new Handler(Looper.getMainLooper());
    private String lastText = "";

    public static synchronized void jlog(File f, String s) {
        try (FileOutputStream o = new FileOutputStream(f, true)) {
            o.write((s + "\n").getBytes("UTF-8"));
        } catch (Throwable ignored) {
        }
    }

    /** First max/2 and last max/2 bytes (startup diagnostics are at the start, the latest events at the end). */
    static String tailOf(File f, int max) {
        if (!f.exists()) return "(" + f.getName() + " does not exist yet)";
        try (RandomAccessFile r = new RandomAccessFile(f, "r")) {
            long len = r.length();
            if (len <= max) {
                byte[] b = new byte[(int) len]; r.readFully(b); return new String(b, "UTF-8");
            }
            int half = max / 2;
            byte[] h = new byte[half]; r.readFully(h);
            byte[] t = new byte[half]; r.seek(len - half); r.readFully(t);
            return new String(h, "UTF-8") + "\n\n[... " + (len - max) + " bytes skipped, total " + len + " ...]\n\n" + new String(t, "UTF-8");
        } catch (Throwable e) {
            return "(read error: " + e + ")";
        }
    }

    private void refresh() {
        String s = tailOf(logf, 120000);
        if (!s.equals(lastText)) {
            lastText = s;
            tv.setText(s);
        }
    }

    private final Runnable poll = new Runnable() {
        @Override
        public void run() {
            refresh();
            handler.postDelayed(this, 1000);
        }
    };

    @Override
    protected void onCreate(Bundle b) {
        super.onCreate(b);
        String fn = getIntent() != null ? getIntent().getStringExtra("file") : null;
        logf = new File(getFilesDir(), fn != null ? fn : "aa.log");
        setTitle(logf.getName());

        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);

        LinearLayout bar = new LinearLayout(this);
        bar.setOrientation(LinearLayout.HORIZONTAL);
        Button refreshBtn = new Button(this); refreshBtn.setText("Refresh");
        Button copyBtn = new Button(this); copyBtn.setText("Copy");
        Button shareBtn = new Button(this); shareBtn.setText("Share");
        Button clearBtn = new Button(this); clearBtn.setText("Clear");
        bar.addView(refreshBtn); bar.addView(copyBtn); bar.addView(shareBtn); bar.addView(clearBtn);

        ScrollView sv = new ScrollView(this);
        tv = new TextView(this);
        tv.setTypeface(Typeface.MONOSPACE);
        tv.setTextSize(10f);
        tv.setTextIsSelectable(true);
        sv.addView(tv);

        root.addView(bar);
        root.addView(sv, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f));
        setContentView(root);

        refreshBtn.setOnClickListener(v -> refresh());
        copyBtn.setOnClickListener(v -> {
            ((ClipboardManager) getSystemService(Context.CLIPBOARD_SERVICE))
                .setPrimaryClip(ClipData.newPlainText("aa.log", tv.getText()));
            Toast.makeText(this, "Copied", Toast.LENGTH_SHORT).show();
        });
        shareBtn.setOnClickListener(v -> {
            Intent i = new Intent(Intent.ACTION_SEND);
            i.setType("text/plain");
            i.putExtra(Intent.EXTRA_SUBJECT, "Warzone 2100 recomp log");
            i.putExtra(Intent.EXTRA_TEXT, tailOf(logf, 120000));
            startActivity(Intent.createChooser(i, "Share aa.log"));
        });
        clearBtn.setOnClickListener(v -> {
            logf.delete();
            lastText = "";
            refresh();
        });

        refresh();
        handler.postDelayed(poll, 1000);
    }

    @Override
    protected void onDestroy() {
        handler.removeCallbacks(poll);
        super.onDestroy();
    }
}
