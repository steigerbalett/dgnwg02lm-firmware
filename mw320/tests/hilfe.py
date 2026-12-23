"""Gemeinsames der Tests im Emulator: Ergebnisse, dazu ein Web-Server wie Home Assistant, mit einem Ton und der
Zigbee-Firmware"""
import http.server, io, math, ssl, struct, subprocess, tempfile, threading, wave

IP, FAILS = "127.0.0.1", []


def expect(ok, text):
    print("ok:  " if ok else "FAIL:", text, flush=True)
    if not ok:
        FAILS.append(text)


RATE = 22050


def tone(sec=2):
    b = io.BytesIO()
    w = wave.open(b, "wb")
    w.setnchannels(1), w.setsampwidth(2), w.setframerate(RATE)
    w.writeframes(b"".join(struct.pack("<h", int(20000 * math.sin(2 * math.pi * 1000 * i / RATE))) for i in range(int(RATE * sec))))
    return b.getvalue()


ZIGBEE = {"data": b"", "cuts": []}     # cuts: nach so vielen Bytes reisst die Verbindung ab


class Web(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, *a):
        pass

    def do_GET(self):
        if self.path == "/zigbee.bin":
            d, cut = ZIGBEE["data"], ZIGBEE["cuts"].pop(0) if ZIGBEE["cuts"] else 0
            self.send_response(200), self.send_header("Content-Length", str(len(d))), self.end_headers()
            try:
                self.wfile.write(d[:cut or len(d)])
            except OSError:
                self.close_connection = True
            if cut:
                self.connection.close()
            return
        d = tone(0.2 if self.path == "/kurz" else 2)
        self.send_response(200), self.send_header("Transfer-Encoding", "chunked"), self.end_headers()
        for i in range(0, len(d), 3000):
            c = d[i:i + 3000]
            self.wfile.write(b"%x\r\n" % len(c) + c + b"\r\n")
        self.wfile.write(b"0\r\n\r\n")
        self.close_connection = True


def server(port, alg=None):
    srv = http.server.ThreadingHTTPServer((IP, port), Web)
    if alg:
        d = tempfile.mkdtemp()
        subprocess.run(["openssl", "req", "-x509", "-newkey", *alg, "-nodes", "-keyout", d + "/k", "-out", d + "/c", "-days", "9", "-subj", "/CN=ha"], check=True, capture_output=True)
        c = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        c.load_cert_chain(d + "/c", d + "/k")
        srv.socket = c.wrap_socket(srv.socket, server_side=True)
    threading.Thread(target=srv.serve_forever, daemon=True).start()
