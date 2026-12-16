#!/usr/bin/env python3
"""A local web server for tests/test_app.c: every check ends in a redirect to a page named for its result, so the
test only has to read the address the browser ends on. Port 8765, this machine only."""
import gzip, http.server, pathlib

seen = set()
FORM = b"""<html><body style='margin:0'><form method='post' action='/post'>
<input type='submit' value='SEND' style='display:block;width:340px;height:200px;font-size:40px'>
<input type='hidden' name='q' value='hello world'><input type='hidden' name='n' value='5&6'></form></body></html>"""


class Handler(http.server.BaseHTTPRequestHandler):
    protocol_version = 'HTTP/1.1'

    def log_message(self, *a):
        pass

    def page(self, body, extra=()):
        self.send_response(200)
        self.send_header('Content-Type', 'text/html')
        self.send_header('Content-Length', str(len(body)))
        for k, v in extra:
            self.send_header(k, v)
        self.end_headers()
        self.wfile.write(body)

    def go(self, where, code=302, extra=()):
        self.send_response(code)
        self.send_header('Location', where)
        self.send_header('Content-Length', '0')
        for k, v in extra:
            self.send_header(k, v)
        self.end_headers()

    def do_GET(self):
        p = self.path
        seen.add(p)
        if p == '/start':     # a cookie set on a redirect must come back on the next request
            self.go('/check', extra=[('Set-Cookie', 'fruit=surf; Path=/'), ('Set-Cookie', 'other=1; Path=/')])
        elif p == '/check':
            c = self.headers.get('Cookie', '')
            self.go('/gz' if 'fruit=surf' in c and 'other=1' in c else '/cookie-missing')
        elif p == '/gz':      # a gzip page, sent because the browser said it accepts gzip
            if 'gzip' not in self.headers.get('Accept-Encoding', ''):
                return self.go('/gzip-not-offered')
            body = gzip.compress(b"<html><body><h1>gzip page</h1><img src='/gz-img'>" + b'<p>filler text</p>' * 4000 + b'</body></html>')
            self.page(body, [('Content-Encoding', 'gzip')])
        elif p == '/report':  # the picture inside the gzip page was asked for only if the page unpacked
            self.go('/img-ok' if '/gz-img' in seen else '/img-missing')
        elif p == '/video':
            self.page(b"<html><body style='margin:0'><video controls width=366><source src='/v/x.webm' type='video/webm'>"
                      b"<source src='/v/clip.mp4' type='video/mp4'>No video here</video><p>under it</p></body></html>")
        elif p.startswith('/v/'):
            self.video(p[3:])
        elif p == '/form':
            self.page(FORM)
        elif p == '/agent':
            self.go('/agent-ok' if 'FruitSurf/' in self.headers.get('User-Agent', '') else '/agent-bad')
        else:
            self.page(('<html><body><h1>%s</h1></body></html>' % p).encode())

    def video(self, name):   # clip.mp4 | tail.mp4 (its index at the end) | silent.mp4 | norange.mp4 | x.webm
        body = pathlib.Path('build/media', 'clip.mp4' if name == 'norange.mp4' else name).read_bytes()
        kind = 'video/webm' if name.endswith('webm') else 'video/mp4'
        asked = self.headers.get('Range')
        start = int(asked.split('=')[1].split('-')[0]) if asked and name != 'norange.mp4' else None
        self.send_response(200 if start is None else 206)
        self.send_header('Content-Type', kind)
        if start is not None:
            self.send_header('Content-Range', 'bytes %d-%d/%d' % (start, len(body) - 1, len(body)))
        self.send_header('Content-Length', str(len(body) - (start or 0)))
        self.end_headers()
        try:
            self.wfile.write(body[start or 0:])
        except OSError:
            self.close_connection = True   # (the player went elsewhere)

    def do_POST(self):
        body = self.rfile.read(int(self.headers.get('Content-Length', 0)))
        ok = body == b'q=hello+world&n=5%266' and self.headers.get('Content-Type', '').startswith('application/x-www-form-urlencoded')
        self.go('/post-ok' if ok else '/post-bad', 303)


class Server(http.server.ThreadingHTTPServer):
    def handle_error(self, *a):   # (a dropped connection is the player seeking)
        pass


Server(('127.0.0.1', 8765), Handler).serve_forever()
