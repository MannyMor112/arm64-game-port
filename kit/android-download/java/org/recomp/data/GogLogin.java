package org.recomp.data;

import android.app.Activity;
import android.app.AlertDialog;
import android.app.Dialog;
import android.os.Handler;
import android.os.Looper;
import android.view.ViewGroup;
import android.webkit.CookieManager;
import android.webkit.WebResourceRequest;
import android.webkit.WebView;
import android.webkit.WebViewClient;

/* GOG's own sign-in page in a full-screen window. The app never sees the password: it takes the code from the address GOG ends on,
 * exchanges it for a sign-in token and keeps that encrypted (TokenStore). */
final class GogLogin {
    interface Result { void done(boolean ok); }
    static void show(Activity a, GogData g, Result r) {
        Dialog d = new Dialog(a, android.R.style.Theme_DeviceDefault_Light_NoActionBar);
        WebView w = new WebView(a);
        w.getSettings().setJavaScriptEnabled(true); w.getSettings().setDomStorageEnabled(true);
        Handler ui = new Handler(Looper.getMainLooper());
        boolean[] over = { false };
        w.setWebViewClient(new WebViewClient() {
            private boolean check(String url) {
                String code = GogData.codeIn(url);
                if (code == null || over[0]) return false;
                over[0] = true; w.stopLoading();
                new Thread(() -> {
                    String err = null;
                    try { TokenStore.put(a, g.login(code)); } catch (Exception e) { err = e.getMessage(); }
                    final String m = err;
                    ui.post(() -> {
                        d.dismiss();
                        if (m != null && !a.isFinishing()) new AlertDialog.Builder(a).setTitle("GOG sign-in failed").setMessage(m).setPositiveButton("OK", null).show();
                        r.done(m == null);
                    });
                }, "gog-login").start();
                return true;
            }
            @Override public boolean shouldOverrideUrlLoading(WebView v, WebResourceRequest q) { return check(q.getUrl().toString()); }
            @Override public void onPageStarted(WebView v, String url, android.graphics.Bitmap b) { check(url); }
        });
        d.setContentView(w, new ViewGroup.LayoutParams(-1, -1));
        d.setOnCancelListener(x -> { over[0] = true; r.done(false); });
        d.setOnDismissListener(x -> { CookieManager.getInstance().removeAllCookies(null); w.destroy(); });
        d.show();
        w.loadUrl(GogData.loginUrl());
    }
}
