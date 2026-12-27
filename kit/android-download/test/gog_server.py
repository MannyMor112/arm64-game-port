"""Fake GOG: /token, /products/1/secure_link, /store?t=N/aa/bb/md5. Links die after some chunks, connections are cut, pieces damaged,
one of the two named servers is down, and the first access token is refused once."""
import hashlib, http.server, json, os, socketserver, sys, urllib.parse as U
P, store = int(sys.argv[1]), sys.argv[2]; st = {"links": 0, "chunks": 0, "leak": 0, "refresh": 0}; cut = set()
class H(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    def log_message(self, *a): pass
    def out(self, code, b=b"", n=None):
        self.send_response(code); self.send_header("Content-Length", str(n or len(b))); self.end_headers(); self.wfile.write(b)
        if n and n != len(b): self.close_connection = True
    def do_GET(self):
        u = U.urlparse(self.path); q = dict(U.parse_qsl(u.query))
        if u.path == "/stats": return self.out(200, json.dumps(st).encode())
        if u.path == "/token":
            if q["grant_type"] == "authorization_code": ok = q["code"] == "good/code" and "on_login_success" in q["redirect_uri"]
            else: st["refresh"] += 1; ok = q["refresh_token"] in ("r0", f"r{st['refresh']-1}", "poor")
            if not ok: return self.out(400, b"{}")
            poor = q.get("refresh_token") == "poor"
            return self.out(200, json.dumps({"access_token": "nobody" if poor else f"a{st['refresh']}", "expires_in": 3600, "refresh_token": "poor" if poor else f"r{st['refresh']}"}).encode())
        if u.path == "/products/1/secure_link":
            if self.headers.get("Authorization") != f"Bearer a{st['refresh']}" or st["refresh"] == 1: return self.out(401)
            st["links"] += 1
            f = lambda port: {"endpoint_name": "x", "url_format": "{base_url}/store/token={token}~e={expires_at}{path}", "priority": 1,
                              "parameters": {"base_url": f"http://127.0.0.1:{port}", "path": "/p/", "token": f"L{st['links']}", "expires_at": 1790000000}}
            return self.out(200, json.dumps({"product_id": 1, "urls": [f(P), f(P + 1)]}).replace("/", "\\/").encode())
        if u.path.startswith("/store/"):
            if self.headers.get("Authorization"): st["leak"] += 1; return self.out(400)
            _, _, tok, p, x, y, h = u.path.split("/"); st["chunks"] += 1; n = st["chunks"]
            if tok != f"token=L{st['links']}~e=1790000000" or p != "p" or h[:2] != x or h[2:4] != y: return self.out(400)
            if n in (6, 15): st["links"] += 1; return self.out(403)
            b = open(f"{store}/{h}", "rb").read()
            if n in (2, 9): return self.out(200, b[:len(b) // 2], len(b))
            if n == 4: b = b[:-1] + bytes([b[-1] ^ 1])
            return self.out(200, b)
        self.out(404)
class S(socketserver.ThreadingMixIn, http.server.HTTPServer): daemon_threads = True
S(("127.0.0.1", P), H).serve_forever()
