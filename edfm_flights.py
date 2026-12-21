#!/usr/bin/env python3
"""Serve edfm_flights.html and relay its data requests to adsb.lol.

adsb.lol sends no CORS headers, so a browser page can't fetch from it
directly; this tiny server fetches on the page's behalf.

    python3 edfm_flights.py          # then open http://127.0.0.1:8050

The page asks for /api?nm=<radius in nautical miles>.
"""
import http.server
import pathlib
import urllib.parse
import urllib.request

PORT = 8050
EDFM_LAT, EDFM_LON = 49.472778, 8.514167
MAX_NM = 60  # 100 km is 54 nm; the page trims to the exact radius in km
API = "https://api.adsb.lol/v2/point/{lat}/{lon}/{nm}"
PAGE = pathlib.Path(__file__).with_name("edfm_flights.html")


class Handler(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        url = urllib.parse.urlsplit(self.path)
        if url.path in ("/", "/index.html"):
            self.reply(200, "text/html; charset=utf-8", PAGE.read_bytes())
        elif url.path == "/api":
            try:
                nm = int(urllib.parse.parse_qs(url.query).get("nm", ["27"])[0])
                nm = max(1, min(nm, MAX_NM))
                req = urllib.request.Request(API.format(lat=EDFM_LAT, lon=EDFM_LON, nm=nm), headers={"User-Agent": "edfm-flights/1.0"})
                with urllib.request.urlopen(req, timeout=10) as r:
                    self.reply(200, "application/json", r.read())
            except Exception as e:
                self.reply(502, "text/plain", f"adsb.lol: {e}".encode())
        else:
            self.reply(404, "text/plain", b"not found")

    def reply(self, code, ctype, body):
        self.send_response(code)
        self.send_header("Content-Type", ctype)
        self.send_header("Cache-Control", "no-store")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def log_message(self, *args):
        pass


if __name__ == "__main__":
    print(f"Flights near EDFM: http://127.0.0.1:{PORT}")
    http.server.ThreadingHTTPServer(("127.0.0.1", PORT), Handler).serve_forever()
