"""Test server: /asset needs the token and redirects to a second host (port+1), which refuses requests that carry the token,
cuts connections, sends one damaged piece and goes away for a moment."""
import http.server, socketserver, sys, threading, time
P = int(sys.argv[1]); data = open(sys.argv[2], 'rb').read(); st = {'n': 0, 'bad': 0, 'leak': 0, 'max': 0}
class H(http.server.BaseHTTPRequestHandler):
    protocol_version = 'HTTP/1.1'
    def log_message(self, *a): pass
    def end(self, code, **h):
        self.send_response(code); [self.send_header(k.replace('_', '-'), v) for k, v in h.items()]
        self.send_header('Content-Length', '0'); self.end_headers()
    def do_GET(self):
        if self.server.server_address[1] == P:
            if self.path == '/stats': 
                b = repr(st).encode(); self.send_response(200); self.send_header('Content-Length', str(len(b))); self.end_headers(); self.wfile.write(b); return
            if self.headers.get('Authorization') != 'Bearer good': return self.end(401)
            return self.end(302, Location=f'http://127.0.0.1:{P+1}/blob')
        if self.headers.get('Authorization'): st['leak'] += 1; return self.end(400)
        st['n'] += 1; n = st['n']
        if n in (3, 4): return self.end(503)
        a, b = map(int, self.headers['Range'][6:].split('-')); d = data[a:b + 1]
        self.send_response(206); self.send_header('Content-Range', f'bytes {a}-{b}/{len(data)}'); self.send_header('Content-Length', str(len(d))); self.end_headers()
        if n == 1 or n == 6: d = d[:len(d) // 3]; self.close_connection = True      # cut
        if n == 5: d = bytes([d[0] ^ 255]) + d[1:]; st['bad'] += 1                    # damaged
        self.wfile.write(d)
class S(socketserver.ThreadingMixIn, http.server.HTTPServer): daemon_threads = True
b = S(('127.0.0.1', P + 1), H); threading.Thread(target=b.serve_forever, daemon=True).start()
S(('127.0.0.1', P), H).serve_forever()
