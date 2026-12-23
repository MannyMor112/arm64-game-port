# 17. Google Play release package (after the game is device-run)

**Status (v0.13):** the bundle of run 5 (Alien Arena) is **built** and gated on the build machine. The APK made from it is device-run on the S23.
An upload, Play's own checks and a run from a Play install are not recorded yet. Kit: [`kit/android-play/`](../kit/android-play/README.md).

## 1. Before you build
- **Rights.** Being allowed to play or port a game is not permission to publish it. Read the licence of the engine and of the data separately.
  A GPL engine needs corresponding source for exactly the published build. A name or logo can need permission even when the data may be shared. Tell the owner
  what is unclear; do not decide it for them.
- **Permanent choices:** application ID and signing. A new ID installs beside the sideloaded app and does not see its saves.
- **Owner only:** the Play account, declarations, the upload. Never ask for those credentials.

## 2. Requirements (checked 2026-12; check again, they change every year)
| Item | Value |
|---|---|
| Format | `.aab`, signed with an upload key; Play App Signing holds the app key |
| Target API | 36 for new apps (since 2026-08-31) |
| Page size | 16 KB `LOAD` alignment in **every** `.so`, third-party ones included |
| Size | base module 200 MB, install-time packs 1.5 GB in total (compressed) |
| Text | title 30, short description 80, full description 4,000, release notes 500 characters. Count them (`wc -m`) |
| Tests | newer personal accounts need a closed test before production: see the console |

Sources: `support.google.com/googleplay/android-developer/answer/9859372`, `.../answer/11926878`, `developer.android.com/guide/practices/page-sizes`.

## 3. Build order
1. Libraries with `-Wl,-z,max-page-size=16384` (`build_16k_libs.sh`).
2. Data in an install-time asset pack. `getAssets().open("data/...")` reads it like normal assets, so the first-run unpack code stays the same.
3. `stage_inputs.sh`, then `./gradlew :app:bundleRelease`. For 1.9 GB of data keep about 5 GB of disk free: Gradle writes an uncompressed bundle first.
4. `verify_bundle.sh FILE.aab VERSIONCODE`. It reads the bundle, not the build tree.
5. G7 from the bundle: `run_apk_bionic.sh FILE.aab`.
6. A phone run of the same bundle **before** the upload: `bundletool build-apks --mode=universal`, or Play's internal testing track.

## 4. What breaks when a sideloaded app becomes a Play app
- **JNI names contain the Java package** (A39). Renaming the package broke every native call; validate, signature, alignment and the start-up gate still
  passed. The first bundle of run 5 had this fault. Run the JNI gate on the libraries inside the bundle.
- **Back key at target API 36** (A40): on Android 16 `KEYCODE_BACK` no longer arrives.
- **Storage of settings** (A41): a phone game is swiped away, not quit.
- **The build number is in many places**: source offer in the app, licence page, notes, listing. Read it from the package or from
  `build.gradle`, or the source offer names the wrong archive (T36).
- Keep keys out of git *and* out of source archives: list the archive's content before publishing it. The owner needs a backup of the upload key.

## 5. Hand over
The `.aab` with SHA-256, the release notes, listing text and graphics, privacy page, licence page and source link, and one next step for the owner.
Label it **built**, not released.
