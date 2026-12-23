"""Nachgebautes GitHub fuer die Tests der Updates: Weiterleitungen, Kopfzeilen und lange Adressen wie beim echten
(gemessen am 23.12.2026), dazu der Schluessel, mit dem die Firmware der Tests unterschrieben ist."""
import http.server, os, ssl, subprocess, sys, tempfile, threading

from cryptography.hazmat.primitives.asymmetric import ec

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "../tools"))
import signieren     # noqa: E402

KEY = ec.derive_private_key(1234567, ec.SECP256R1())     # gehoert zu mw320/tests/test_key.h, kein Geheimnis
ROUTER = "LumiRouter-DGNWG02LM.bin"
NAMES = ("github.com", "release-assets.githubusercontent.com")
ASSET = "/github-production-release-asset/1234/" + "a1b2-" * 7 + "?sp=r&sv=2018-11-09&sr=b&se=2026-12-23T15%3A25%3A35Z&sig=" + "Ab%2F9" * 110


def sign(data, key=KEY):
    return signieren.sign(data, key)


class GitHub:
    def __init__(self, repo):
        self.repo, self.version, self.data, self.cut, self.how, self.asked = repo, "", b"", 0, "", []
        self.router = b""       # die Firmware des Zigbee-Chips im selben Release

    def answer(self, host, path):
        """(Status, Adresse der Weiterleitung oder None)"""
        base = f"/{self.repo}/releases/"
        if host == NAMES[0] and path.startswith(base + "latest/download/") and self.version:
            return 302, f"https://github.com{base}download/v{self.version}/" + path.rsplit("/", 1)[1]
        if host == NAMES[0] and path == f"{base}download/v{self.version}/dgw-{self.version}.bin" and self.version:
            if self.how == "kreis":
                return 302, "https://github.com" + path
            return 302, "https://release-assets.githubusercontent.com" + ASSET + ("x" * 2000 if self.how == "lang" else "")
        if host == NAMES[0] and path == f"{base}download/v{self.version}/{ROUTER}" and self.router:
            return 302, "https://release-assets.githubusercontent.com" + ASSET + ROUTER
        return (200, None) if host == NAMES[1] and path in (ASSET, ASSET + ROUTER) else (404, None)

    def server(self, ip, port, alg):
        me = self

        class Handler(http.server.BaseHTTPRequestHandler):
            protocol_version = "HTTP/1.1"

            def log_message(self, *a):
                pass

            def do_GET(self):
                host = self.headers["Host"]
                me.asked.append(host + self.path)
                code, to = me.answer(host, self.path)
                self.send_response(code)
                self.send_header("Content-Type", "text/html; charset=utf-8")
                self.send_header("Vary", "X-PJAX, X-PJAX-Container, Turbo-Visit, Turbo-Frame, X-Requested-With, Accept-Encoding, Accept, " * 2)
                self.send_header("Content-Security-Policy", "default-src 'none'; connect-src 'self' " + "location: uploads.github.com " * 150)
                if to:
                    self.send_header("Location", to)
                self.send_header("Set-Cookie", "_gh_sess=" + "x" * 900)
                d = b"" if code != 200 else me.router if self.path.endswith(ROUTER) else me.data
                self.send_header("Content-Length", str(len(d)))
                self.end_headers()
                try:
                    self.wfile.write(d[:me.cut or len(d)])
                except OSError:
                    pass
                self.close_connection = True

        srv = http.server.ThreadingHTTPServer((ip, port), Handler)
        d = tempfile.mkdtemp()
        subprocess.run(["openssl", "req", "-x509", "-newkey", *alg, "-nodes", "-keyout", d + "/k", "-out", d + "/c", "-days", "9", "-subj", "/CN=github.com"], check=True, capture_output=True)
        c = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        c.load_cert_chain(d + "/c", d + "/k")
        srv.socket = c.wrap_socket(srv.socket, server_side=True)
        threading.Thread(target=srv.serve_forever, daemon=True).start()
        return self
