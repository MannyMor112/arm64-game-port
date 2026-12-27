# Game store for the ported games

An Android app (10+) that lists the ported games, installs them and keeps them up to date, and the tool that publishes to it.
There is no server: the list is one signed file on the download site, the games are GitHub release assets.

**Status:** 1.0.0 is device-run: the owner reports that it works with Alien Arena. Logic, install flow (simulated Android) and screens are
functionally tested on the build machine. Not device-run yet: a background update of an installed game, and the store's update of itself.

**Download:** <https://mannymor112.github.io/recomp-games/#store>

| Part | Where |
|---|---|
| App (Kotlin, Compose) | [`app/`](app/) |
| Publishing tool | [`tools/store.py`](tools/store.py) (Python, no dependencies; uses `openssl`, `aapt2`, `apksigner`) |
| Entries and pictures | site repository `recomp-games`: `store/games/<id>.json`, `docs/store/img/` |
| Signed list the app reads | site repository: `docs/store/v1/catalog.json` |
| Keys | `~/.config/recomp-store/`, never in a repository |

## Publish an update of a game

```
export RECOMP_SITE=~/recomp-games
store/tools/store.py add alien-arena new.apk --notes "What is new, for players"
store/tools/store.py upload alien-arena new.apk      # needs GH_TOKEN; makes a new GitHub release
store/tools/store.py build                           # checks everything, signs the list
store/tools/store.py verify --online
cd $RECOMP_SITE && git add store docs/store && git commit -m "Store: Alien Arena …" && git push
```

Phones look twice a day and whenever the store is opened. `add` refuses what would strand players: another signing key, a lower or
reused version code, a debuggable build. Test the build on a phone first: a bad one reaches everybody, and the only way back is a
**higher** version code with the old content.

## Add a game

1. Copy [`tools/game.example.json`](tools/game.example.json) to `store/games/<id>.json` in the site repository, pictures (WebP; banner 1024x500) to `docs/store/img/`.
2. Fill in `rights`: which licence or written permission covers the **code** and which covers the **data**. `build` refuses an entry
   without it. Free to play is not free to share: demos, abandonware and fan games of someone else's brand need permission.
   A GPL game needs `sourceUrl` with the source of exactly this build.
3. For a port by someone else: publish the APK signed by its author, and note the author in `porter`. Updates must come from the same author's key.
4. `add`, `upload`, `build`, `verify --online`, push. An APK of 2 GB or more: upload parts by hand, pass them in order with `--url … --url …`.

## Update the store itself

Raise `versionCode` in `app/build.gradle.kts`, build, then `add store app-release.apk`, `upload`, `build`, push. The entry is `store/store.json`
with `id` "store", `packageName`, `name`, `summary`. The app offers its own update at the top of its list.

## Build and test

```
echo "sdk.dir=$ANDROID_HOME" > local.properties
./gradlew :app:assembleRelease :app:lintRelease                      # unsigned without the key
tools/run_tests.sh ~/recomp-games/docs/store/v1/catalog.json         # all groups at once; screens land in app/build/screens
```

On an ARM64 Linux host set `STORE_X86_JAVA` (x86-64 JDK 21) and `QEMU_LD_PREFIX`; the script's header says why.

## How it is protected

- The list is signed offline (ECDSA P-256). Someone who takes over the site or the GitHub account cannot offer another APK. An older list is refused.
- The list holds the SHA-256 of every APK and picture. Nothing is shown or installed that does not match. Android checks the app's own key on every update.
- Two list keys are built into the app. If the primary is lost or stolen: `build --key backup`, and ship a store version with a new pair.
- **Back up `~/.config/recomp-store/` offline, and the keystore of every game.** Without the store's key no store update reaches anybody;
  without a game's key that game can never be updated.
- If a list key is stolen, a forged list can still not replace an installed game (Android checks its key), but could offer new apps.

## What Android decides

- First installation of each game: Android always asks. Updates without a question need Android 12+, a game installed by this store and a recent
  target API; Android may ask anyway, then the store shows a notification. On 14+ an update waits until the game is not in use.
- Google's developer verification: from 2026-09 in some countries, wider from 2027, apps of unregistered developers get extra hurdles.
  Register `io.github.mannymor112.store` and the games' package names under the owner's account; check the current rules first.
