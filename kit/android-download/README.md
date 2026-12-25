# kit/android-download - the app fetches the game files itself (rule 21)

Use this in every port that needs game data. The APK stays small and holds no game files; after installation the start screen offers the download, a foreground
service carries on with the app closed or the screen off, and the notification shows progress with a Pause button.

| File | Role |
|---|---|
| `make_manifest.py` | game zip + address -> `assets/gamedata.txt`: position, size and SHA-256 of every file in the zip |
| `java/org/recomp/data/GameData.java` | the download: one HTTP range per file, resume, retry with back-off, hash check, atomic rename. No Android classes |
| `DownloadService.java` | `dataSync` foreground service, wake and Wi-Fi lock, notification |
| `DownloadUi.java`, `TokenStore.java` | first-start offer, metered-network question, token entry, status text; token encrypted with the phone's key store |
| `test/run.sh` | runs `GameData.java` against a server that cuts, refuses, damages and redirects (3 s). Run it after any change |

## Steps
1. Zip the files the game needs (`zip -r`, stored or deflate, no top folder). Put it where the owner is allowed to have it.
2. `python3 make_manifest.py game.zip URL "Title" > gamedata.txt`; add `--github OWNER/REPO` for a private release asset
   (URL `https://api.github.com/repos/OWNER/REPO/releases/assets/ID`). Copy the result to the APK's `assets/`.
3. Copy `java/` into the app. In the start activity: `dl = new DownloadUi(this, gameDir, this::refresh)`; `dl.resume()` and `dl.begin(false)` in `onResume`,
   `dl.pause()` in `onPause`, a button calling `dl.begin(true)` or `dl.stop()`, and `dl.status()` in the status line. Example:
   `kit/windows/d3d9-game/android/java/MainActivity.java`. Keep "Import folder / zip" as the way without a network.
4. Manifest: INTERNET, ACCESS_NETWORK_STATE, WAKE_LOCK, FOREGROUND_SERVICE, FOREGROUND_SERVICE_DATA_SYNC, POST_NOTIFICATIONS, and
   `<service android:name="org.recomp.data.DownloadService" android:exported="false" android:foregroundServiceType="dataSync" />`.
5. Before release: run `test/run.sh`, then download the real file once with `GameData` on the computer.

## Rules
- **Game data needs the owner's decision.** If the owner asks for a public download, publish the zip as a public release asset and use `auth none`; credit
  the rights holders and offer a takedown. Otherwise use a private release of the owner and the owner's own token. Release assets are capped at 2 GiB:
  use a deflated zip and generate the manifest from the exact zip you upload (T38).
- **No token in the APK.** Anyone with the file could read it. The owner creates a read-only, single-repository, expiring token (the app opens the prefilled
  GitHub page) and pastes it once.
- The token goes only to the first host. Release downloads redirect to a storage server that must not see it.
- `applicationId` and signing key must stay the same between builds: an update then keeps the downloaded files.
