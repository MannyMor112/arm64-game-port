# kit/android-play/: Google Play bundle of a recompiled game (run 5, Alien Arena)

Read [references/17](../../references/17-google-play-release.md) first. State: the bundle is **built** and its gates pass;
an upload to Play and a run from a Play install are not recorded yet.

| File | What |
|---|---|
| `build.gradle`, `settings.gradle`, `app/`, `aa_data/` | AGP 8.11 project: app module + install-time asset pack. Replace `com.example.game`, the names and the version |
| `keystore.properties.example` | copy to `keystore.properties` (gitignored) and fill in. Never commit the key or the passwords |
| `java/AAActivity.java` | game activity for target API 36: Back = Esc through `OnBackInvokedCallback`, defaults passed only when the saved config lacks them |
| `scripts/build_16k_libs.sh` | third-party libraries from hashed sources with 16 KB alignment, then the game library |
| `scripts/stage_inputs.sh` | hard-links the data into the pack, writes `payload.txt`, strips the libraries, alignment gate, JNI gate |
| `scripts/verify_bundle.sh` | gates on the finished `.aab` itself: validate, manifest, signature, libraries, JNI, data, sizes |
| `scripts/make_source_archive.sh` | corresponding source for a GPL game, named after `versionCode` |

Take the other activities (launcher, touch layer, log) from `../android/aa_apk/` and rename their package. The native library
must export its JNI functions for the new package (A39; `AA_JNI(PKG)` in `../android/so_entry.c`). Copy this folder to `<project>/android/play/`;
`make_source_archive.sh` goes to `<project>/scripts/`. Create the Gradle wrapper with `gradle wrapper`.
