#!/usr/bin/env bash
# deliver_private_release.sh OWNER/REPO TAG FILE [ASSET_NAME] - hand a device build (APK > 100 MB, proprietary data
# inside) to the owner as a prerelease asset of a PRIVATE GitHub repo, then download it back and compare sha256.
#
# Why (runs 3-4): GitHub refuses files > 100 MB in git, LFS needs a client and has a bandwidth quota, CI artifacts hit
# storage quotas (T8). A release asset in a private repo allows 2 GB, is visible only to people with repo access,
# and the owner installs it from the release page while signed in on the phone.
# Safety: refuses unless the API says the repo is private. Never prints the token. Token: $GH_TOKEN (contents:write).
# Output: the release page URL and the verified sha256 (put both in the DEVLOG).
set -euo pipefail
[ $# -ge 3 ] || { sed -n 2,9p "$0"; exit 2; }
REPO=$1 TAG=$2 FILE=$3 NAME=${4:-$(basename "$3")}
[ -n "${GH_TOKEN:-}" ] || { [ -f ~/.config/agent-env/env.sh ] && . ~/.config/agent-env/env.sh; }
[ -n "${GH_TOKEN:-}" ] || { echo "GH_TOKEN is empty" >&2; exit 1; }
API=https://api.github.com
H=(-H "Authorization: Bearer $GH_TOKEN" -H "Accept: application/vnd.github+json")
TMP=$(mktemp -d); trap 'rm -rf "$TMP"' EXIT

priv=$(curl -sf "${H[@]}" "$API/repos/$REPO" | python3 -c 'import json,sys; print(json.load(sys.stdin)["private"])')
[ "$priv" = "True" ] || { echo "REFUSED: $REPO is not private" >&2; exit 1; }

want=$(sha256sum "$FILE" | cut -d' ' -f1)
if ! curl -sf "${H[@]}" "$API/repos/$REPO/releases/tags/$TAG" > "$TMP/rel.json"; then
    python3 -c 'import json,sys; print(json.dumps({"tag_name": sys.argv[1], "name": sys.argv[1], "prerelease": True,
        "body": "Private device build. sha256 " + sys.argv[2]}))' "$TAG" "$want" > "$TMP/req.json"
    curl -sf "${H[@]}" -X POST "$API/repos/$REPO/releases" --data @"$TMP/req.json" > "$TMP/rel.json"
fi
rid=$(python3 -c 'import json,sys; print(json.load(open(sys.argv[1]))["id"])' "$TMP/rel.json")
page=$(python3 -c 'import json,sys; print(json.load(open(sys.argv[1]))["html_url"])' "$TMP/rel.json")
# replace an asset of the same name
old=$(python3 -c 'import json,sys; r=json.load(open(sys.argv[1])); print(next((a["id"] for a in r.get("assets",[]) if a["name"]==sys.argv[2]), ""))' "$TMP/rel.json" "$NAME")
[ -z "$old" ] || curl -sf "${H[@]}" -X DELETE "$API/repos/$REPO/releases/assets/$old"
curl -sf "${H[@]}" -H "Content-Type: application/octet-stream" --data-binary @"$FILE" \
    "https://uploads.github.com/repos/$REPO/releases/$rid/assets?name=$NAME" > "$TMP/asset.json"
aid=$(python3 -c 'import json,sys; print(json.load(open(sys.argv[1]))["id"])' "$TMP/asset.json")
curl -sfL -H "Authorization: Bearer $GH_TOKEN" -H "Accept: application/octet-stream" \
    "$API/repos/$REPO/releases/assets/$aid" -o "$TMP/back"
got=$(sha256sum "$TMP/back" | cut -d' ' -f1)
[ "$got" = "$want" ] || { echo "FAIL: downloaded sha256 $got != $want" >&2; exit 1; }
echo "delivered: $page  asset=$NAME  sha256=$want (downloaded back: identical)"
