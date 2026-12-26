#!/usr/bin/env python3
"""make_manifest.py GAME.zip URL TITLE [--github OWNER/REPO] > assets/gamedata.txt

List for the in-app downloader (GameData.java): where each file sits inside the zip on the server, its size and SHA-256.
URL without --github: a plain address that answers HTTP ranges, only for files the owner has chosen to publish publicly.
Run this on the exact zip that is uploaded: a deflated zip has different member methods and offsets (T38, 2 GiB release-asset limit).
--github OWNER/REPO: the zip is an asset of a private release; URL is its API address
(https://api.github.com/repos/OWNER/REPO/releases/assets/<id>) and the owner enters a read-only token on the phone."""
import hashlib, struct, sys, urllib.parse, zipfile
a = sys.argv[1:]
repo = None
if '--github' in a: i = a.index('--github'); repo = a[i + 1]; del a[i:i + 2]
path, url, title = a
z = zipfile.ZipFile(path); raw = open(path, 'rb')
print('# made by make_manifest.py; file: method offset packed size sha256 name')
print('title', title); print('url', url); print('auth', 'github' if repo else 'none')
if repo:
    owner, name = repo.split('/')
    q = urllib.parse.urlencode({'name': title[:30] + ' phone', 'description': 'Read-only download for ' + title, 'target_name': owner,
                                'expires_in': '30', 'contents': 'read'}, quote_via=urllib.parse.quote)
    print('token_url https://github.com/settings/personal-access-tokens/new?' + q)
    print(f'token_help The game files are in your private GitHub repository {repo}. Tap "Create token": under Repository access choose '
          f'"Only select repositories" and pick {name}, then Generate token, copy it and paste it here. It can only read, stays '
          'encrypted on this phone and is needed once.')
for e in z.infolist():
    if e.is_dir(): continue
    assert e.compress_type in (0, 8) and not e.flag_bits & 1, e.filename
    raw.seek(e.header_offset); h = raw.read(30); assert h[:4] == b'PK\3\4'
    n, x = struct.unpack('<HH', h[26:30])
    s = hashlib.sha256()
    with z.open(e) as f:
        while b := f.read(1 << 20): s.update(b)
    print('file', e.compress_type, e.header_offset + 30 + n + x, e.compress_size, e.file_size, s.hexdigest(), e.filename)
