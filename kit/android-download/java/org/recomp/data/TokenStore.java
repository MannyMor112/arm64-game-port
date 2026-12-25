package org.recomp.data;

import android.content.Context;
import android.content.SharedPreferences;
import android.security.keystore.KeyGenParameterSpec;
import android.security.keystore.KeyProperties;
import android.util.Base64;
import java.security.KeyStore;
import javax.crypto.Cipher;
import javax.crypto.KeyGenerator;
import javax.crypto.SecretKey;
import javax.crypto.spec.GCMParameterSpec;

/* The owner's access token for a private release, encrypted with a key that never leaves the phone's key store.
 * The token is typed in on the phone. It must never be built into an APK: anyone with the file could read it. */
final class TokenStore {
    private static final String KEY = "recomp-download";
    private static SharedPreferences prefs(Context c) { return c.getSharedPreferences("recomp-download", 0); }
    private static SecretKey key(boolean create) throws Exception {
        KeyStore ks = KeyStore.getInstance("AndroidKeyStore"); ks.load(null);
        SecretKey k = (SecretKey) ks.getKey(KEY, null);
        if (k != null || !create) return k;
        KeyGenerator g = KeyGenerator.getInstance(KeyProperties.KEY_ALGORITHM_AES, "AndroidKeyStore");
        g.init(new KeyGenParameterSpec.Builder(KEY, KeyProperties.PURPOSE_ENCRYPT | KeyProperties.PURPOSE_DECRYPT)
            .setBlockModes(KeyProperties.BLOCK_MODE_GCM).setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE).build());
        return g.generateKey();
    }
    static void put(Context c, String token) throws Exception {
        Cipher x = Cipher.getInstance("AES/GCM/NoPadding"); x.init(Cipher.ENCRYPT_MODE, key(true));
        prefs(c).edit().putString("iv", Base64.encodeToString(x.getIV(), 0))
            .putString("token", Base64.encodeToString(x.doFinal(token.getBytes("UTF-8")), 0)).apply();
    }
    static String get(Context c) {
        try {
            String t = prefs(c).getString("token", null), iv = prefs(c).getString("iv", null);
            SecretKey k = t == null || iv == null ? null : key(false);
            if (k == null) return null;
            Cipher x = Cipher.getInstance("AES/GCM/NoPadding");
            x.init(Cipher.DECRYPT_MODE, k, new GCMParameterSpec(128, Base64.decode(iv, 0)));
            return new String(x.doFinal(Base64.decode(t, 0)), "UTF-8");
        } catch (Exception e) { return null; }
    }
    static void clear(Context c) { prefs(c).edit().clear().apply(); }
}
