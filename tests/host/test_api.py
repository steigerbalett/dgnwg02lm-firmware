"""Prueft das Protokoll mit aioesphomeapi, der Bibliothek von Home Assistant.

Aufruf: test_api.py <dgw_sim_ha>   (pip install aioesphomeapi)
"""
import asyncio, atexit, base64, datetime, http.server, io, json, math, os, re, signal, ssl, struct, subprocess, sys, tempfile, threading, time, urllib.error, urllib.parse, urllib.request, wave, zoneinfo
import aioesphomeapi as E
from aioesphomeapi.api_pb2 import TextCommandRequest
from cryptography.hazmat.primitives.asymmetric import ec

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
from github import NAMES, GitHub, sign     # noqa: E402

# der Teil github() laeuft als eigener Prozess gleichzeitig mit dem Rest, mit einem zweiten Gateway
PART = sys.argv[2] if len(sys.argv) > 2 else ""
IP, SPK = ("127.0.0.2", "/tmp/dgw_speaker2.pcm") if PART else ("127.0.0.1", "/tmp/dgw_speaker.pcm")
MAKEFILE = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../mw320/Makefile"), encoding="utf-8").read()
VERSION = re.search(r"^VERSION \?= (\S+)", MAKEFILE, re.M)[1]
NEXT = VERSION.split(".")[0] + ".99.0"
FAILS = []


def expect(ok, text):
    print("ok:  " if ok else "FAIL:", text)
    if not ok:
        FAILS.append(text)


def tone(hz, sec, rate=22050, ch=1):
    b = io.BytesIO()
    w = wave.open(b, "wb")
    w.setnchannels(ch), w.setsampwidth(2), w.setframerate(rate)
    w.writeframes(b"".join(struct.pack("<h", int(20000 * math.sin(2 * math.pi * hz * i / rate))) * ch for i in range(int(rate * sec))))
    return b.getvalue()


FILE = {"data": b"", "cut": 0}


ZB = {"data": b"", "cuts": [], "asked": 0}     # Zigbee-Firmware, cuts: hier reisst die Verbindung ab


def router(version, more=b""):
    import random
    r = random.Random(2)
    return b"\x0f\x03\x00\x0b" + more + r.randbytes(90000) + b"lumi.gw_router.v1" + r.randbytes(60000) + b"Version: " + version.encode() + b"\0" + r.randbytes(50000)


def image(version):
    import random
    r = random.Random(1)
    return r.randbytes(120000) + b"\r\n[dgw] DGNWG02LM Firmware " + version.encode() + b" (" + r.randbytes(180000)


class Web(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, *a):
        pass

    def do_GET(self):
        p = self.path
        if p == "/weiter":
            self.send_response(301), self.send_header("Location", f"http://{IP}:8199/kurz"), self.send_header("Content-Length", "0"), self.end_headers()
            return
        if p == "/404":
            self.send_response(404), self.send_header("Content-Length", "0"), self.end_headers()
            return
        if p == "/local/zigbee.bin":
            d, cut = ZB["data"], ZB["cuts"].pop(0) if ZB["cuts"] else 0
            ZB["asked"] += 1
            self.send_response(200), self.send_header("Content-Length", str(len(d))), self.end_headers()
            try:
                self.wfile.write(d[:cut or len(d)])
            except OSError:
                self.close_connection = True
            if cut:
                self.connection.close()
            return
        if p == "/local/dgw.bin":
            d = FILE["data"]
            try:
                self.send_response(200), self.send_header("Content-Length", str(len(d))), self.end_headers()
                self.wfile.write(d[:FILE["cut"] or len(d)])
                if FILE["cut"]:
                    self.connection.close()
            except OSError:     # nach der Version hoert das Gateway auf
                self.close_connection = True
            return
        p = p.removeprefix("/api")
        d = tone(1000, 2) if p != "/stereo" else tone(1000, 1, 44100, 2)
        if p == "/lang":
            d = tone(700, 60)
        if p == "/kurz":
            d = tone(1000, 0.2)
        if p == "/mp3":
            d = b"ID3" + bytes(3000)
        if p == "/strom":  # wie ffmpeg in eine Pipe: Laenge unbekannt, Zusatzblock
            d = d[:4] + b"\xff\xff\xff\xff" + d[8:36] + b"LIST" + struct.pack("<I", 5) + b"abcde\0" + b"data\xff\xff\xff\xff" + d[44:]
        self.send_response(200)
        if p == "/laenge":
            self.send_header("Content-Length", str(len(d))), self.end_headers(), self.wfile.write(d)
            return
        self.send_header("Transfer-Encoding", "chunked"), self.end_headers()
        i, k = 0, 0
        try:
            while i < len(d):
                n = [1, 700, 4096, 2047, 333][k % 5]
                c = d[i:i + n]
                self.wfile.write(b"%x\r\n" % len(c) + c + b"\r\n")
                i, k = i + n, k + 1
                if p == "/ruckelt" and i > 45000 and not getattr(self, "slept", 0):
                    self.slept = 1
                    time.sleep(1.5)
                if p == "/abriss" and i > 60000:
                    self.connection.close()
                    return
            self.wfile.write(b"0\r\n\r\n")
        except OSError:
            pass


HA = "ECDHE-ECDSA-AES256-GCM-SHA384:ECDHE-RSA-AES256-GCM-SHA384:ECDHE-ECDSA-CHACHA20-POLY1305:ECDHE-RSA-CHACHA20-POLY1305:ECDHE-ECDSA-AES128-GCM-SHA256:ECDHE-RSA-AES128-GCM-SHA256"


def tls_server(port, alg, chain, ciphers, least=ssl.TLSVersion.TLSv1_2):
    """chain: das Zertifikat ist von einer eigenen CA unterschrieben und die CA wird mitgeschickt"""
    d = tempfile.mkdtemp()
    new = ["-newkey", alg] if alg.startswith("rsa") else ["-newkey", "ec", "-pkeyopt", "ec_paramgen_curve:" + alg[3:]]
    run = lambda *a: subprocess.run(["openssl", *a], cwd=d, check=True, stderr=subprocess.DEVNULL)
    if chain:
        run("req", "-x509", *new, "-nodes", "-keyout", "ca.key", "-out", "ca.crt", "-days", "1", "-subj", "/CN=Eigene CA")
        run("req", *new, "-nodes", "-keyout", "k.pem", "-out", "c.csr", "-subj", "/CN=homeassistant.local")
        run("x509", "-req", "-in", "c.csr", "-CA", "ca.crt", "-CAkey", "ca.key", "-CAcreateserial", "-days", "1", "-out", "c.pem")
        open(d + "/c.pem", "a").write(open(d + "/ca.crt").read())
    else:
        run("req", "-x509", *new, "-nodes", "-keyout", "k.pem", "-out", "c.pem", "-days", "1", "-subj", "/CN=homeassistant.local")
    x = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    x.minimum_version = least
    x.set_ciphers(ciphers)
    x.load_cert_chain(d + "/c.pem", d + "/k.pem")
    srv = http.server.ThreadingHTTPServer((IP, port), Web)
    srv.socket = x.wrap_socket(srv.socket, server_side=True)
    srv.handle_error = lambda *a: None
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    return srv


def spk(start=0):
    d = open(SPK, "rb").read()[start * 2:]
    return struct.unpack("<%dh" % (len(d) // 2), d)


def size():
    return os.path.getsize(SPK) // 2


def freq(s):
    return sum(a < 0 <= b for a, b in zip(s, s[1:])) * 44100 / max(1, len(s))


def loud(s):
    """laengster zusammenhaengend klingender Teil"""
    idx = [i for i, v in enumerate(s) if abs(v) > 200]
    return (idx[0], idx[-1]) if idx else (0, 0)


async def encryption(log):
    """Schluessel wie Home Assistant setzen, benutzen und loeschen"""
    key, key2 = (base64.b64encode(os.urandom(32)).decode() for _ in range(2))

    async def fails(psk, kind, text):
        x = E.APIClient(IP, 6053, None, noise_psk=psk)
        try:
            await x.connect(login=True)
            await x.disconnect()
            expect(False, text)
        except E.APIConnectionError as err:
            expect(type(err) is kind, f"{text}: {type(err).__name__}")

    status = lambda: json.load(urllib.request.urlopen(f"http://{IP}:8180/status"))
    gone = asyncio.Event()

    async def stop(expected):
        gone.set()

    plain = E.APIClient(IP, 6053, None)
    await plain.connect(on_stop=stop, login=True)
    plain.subscribe_states(lambda s: None)
    await asyncio.sleep(0.3)
    expect(status()["enc"] == 0 and status()["cfg"]["key_set"] == 0, "Status: unverschluesselt")
    zero = E.APIClient(IP, 6053, None, noise_psk=E.ZERO_NOISE_PSK)
    await zero.connect(login=True)
    try:
        await asyncio.wait_for(zero.list_entities_services(), 1)
        expect(False, "Schluessel 0 darf nichts lesen")
    except (E.APIConnectionError, TimeoutError):
        expect(True, "Verbindung mit Schluessel 0 kann nur den Schluessel setzen")
    expect(not await zero.noise_encryption_set_key(E.ZERO_NOISE_PSK.encode()), "Schluessel aus Nullen abgelehnt")
    expect(not await zero.noise_encryption_set_key(b"kaputt"), "kaputter Schluessel abgelehnt")
    expect(await zero.noise_encryption_set_key(key.encode()), "Schluessel gesetzt")
    await zero.disconnect(force=True)
    await asyncio.wait_for(gone.wait(), 3)
    expect(True, "alte Verbindungen beendet")
    await fails(None, E.RequiresEncryptionAPIError, "unverschluesselt geht nicht mehr")
    await fails(key2, E.InvalidEncryptionKeyAPIError, "falscher Schluessel")
    await fails(E.ZERO_NOISE_PSK, E.InvalidEncryptionKeyAPIError, "Schluessel 0 geht nicht mehr")
    n = E.APIClient(IP, 6053, None, noise_psk=key, expected_name="dgw-a1b2c3", expected_mac="04cf8ca1b2c3")
    await n.connect(login=True)
    i = await n.device_info()
    ents, _ = await n.list_entities_services()
    st = {}
    n.subscribe_states(lambda s: st.__setitem__(s.key, s))
    L = next(e for e in ents if e.object_id == "licht").key
    n.light_command(L, state=True, rgb=(0.0, 1.0, 0.0), brightness=1.0)
    await asyncio.sleep(0.4)
    expect(i.name == "dgw-a1b2c3" and not i.api_encryption_provisionable and len(ents) == 25 and st[L].green == 1 and "rgb=0,255,0" in log[-1], "verschluesselt: Liste, Zustand, Licht")
    expect(status()["enc"] == 1 and status()["cfg"]["key_set"] == 1, "Status: verschluesselt")
    n._connection.send_message(TextCommandRequest(state="x" * 3000))
    n.light_command(L, state=False)
    await asyncio.sleep(0.4)
    expect("an=0" in log[-1], "nach einer zu langen verschluesselten Nachricht geht es weiter")
    expect(await n.noise_encryption_set_key(key2.encode()), "Schluessel gewechselt")
    await asyncio.sleep(0.5)
    await fails(key, E.InvalidEncryptionKeyAPIError, "alter Schluessel gilt nicht mehr")
    n = E.APIClient(IP, 6053, None, noise_psk=key2)
    await n.connect(login=True)
    expect(await n.noise_encryption_set_key(b""), "Verschluesselung ausschalten (Integration entfernt)")
    await asyncio.sleep(0.5)
    p = E.APIClient(IP, 6053, None)
    await p.connect(login=True)
    expect((await p.device_info()).api_encryption_provisionable and await p.noise_encryption_set_key(key.encode()), "aeltere Home-Assistant-Version: Schluessel ueber die offene Verbindung")
    await asyncio.sleep(0.5)
    n = E.APIClient(IP, 6053, None, noise_psk=key)
    await n.connect(login=True)
    await n.disconnect()
    req = urllib.request.Request(f"http://{IP}:8180/ha/forget-key", b"", {"X-DGW": "1"})
    expect(json.load(urllib.request.urlopen(req))["ok"] and status()["cfg"]["key_set"] == 0, "Schluessel in der Weboberflaeche geloescht")
    await fails(key, E.EncryptionPlaintextAPIError, "Home Assistant erfaehrt davon")


async def update(log):
    """Update aus Home Assistant, Datei wie unter /config/www"""
    def web(path, data=b""):
        r = urllib.request.Request(f"http://{IP}:8180{path}", data, {"X-DGW": "1"})
        try:
            return json.load(urllib.request.urlopen(r))
        except urllib.error.HTTPError as e:
            return json.load(e)

    status = lambda: json.load(urllib.request.urlopen(f"http://{IP}:8180/status"))

    async def until(f, sec=8):
        t = time.time()
        while not f() and time.time() - t < sec:
            await asyncio.sleep(0.05)
        return f()

    async def connect(which="firmware"):
        """alte Verbindung ist getrennt, weil sich die Liste aendert"""
        await asyncio.sleep(0.6)
        x, st, hist = E.APIClient(IP, 6053, None), {}, []
        await x.connect(login=True)
        e = [e for e in (await x.list_entities_services())[0] if e.object_id == which]
        x.subscribe_states(lambda s: (st.__setitem__(s.key, s), hist.append(s) if isinstance(s, E.UpdateState) else 0))
        return x, e, st, hist

    tls_server(8297, "rsa:2048", 1, HA)
    # Firmware des Zigbee-Chips
    ZB["data"] = router("26.10.0.4", b"erst kaputt")       # der erste Versuch zu schreiben scheitert
    expect(web("/config", f"upd_zb=https://{IP}:8297/local/zigbee.bin".encode())["ok"], "Adresse der Zigbee-Firmware gespeichert")
    x, e, st, hist = await connect("zigbee_update")
    expect(len(e) == 1 and not e[0].disabled_by_default and e[0].name == "Zigbee firmware", "zweite Update-Entitaet erscheint")
    k = e[0].key
    ok = await until(lambda: k in st and st[k].latest_version == "26.10.0.4")
    expect(ok and st[k].current_version == "26.10.0.1" and not st[k].in_progress, f"neue Version angeboten: {st[k].current_version} -> {st[k].latest_version}")
    ZB.update(cuts=[120000], asked=0)
    hist.clear(), log.clear()
    x.update_command(k, E.UpdateCommand.INSTALL)
    ok = await until(lambda: hist and hist[-1].in_progress) and await until(lambda: not st[k].in_progress)
    expect(ok and not any(s.startswith("ZB") for s in log) and "unterbrochen" in status()["upd"][1]["msg"] and st[k].current_version == "26.10.0.1", "Verbindung reisst ab: der Chip behaelt seine Firmware")
    ZB["asked"] = 0
    hist.clear()
    x.update_command(k, E.UpdateCommand.INSTALL)
    ok = await until(lambda: "ZB abgebrochen" in log)
    expect(ok and status()["upd"][1]["pct"] >= 0 and status()["upd"][0]["pct"] < 0, "Schreiben scheitert: der Chip ist leer, es geht von selbst weiter")
    expect(not web("/factory")["ok"] and not web("/update/install")["ok"], "  waehrenddessen nichts anderes")
    ok = await until(lambda: "26.10.0.4" == st[k].current_version and not st[k].in_progress)
    n = 0
    for b in ZB["data"]:
        n = (n * 31 + b) & 0xFFFFFFFF
    p = [h.progress for h in hist if h.in_progress and h.has_progress]
    expect(ok and f"ZB fertig, Summe {n}" in log and ZB["asked"] == 1 and "Neustart" not in log and max(p) >= 70, f"zweiter Versuch gelingt, ohne neu zu laden, Fortschritt bis {max(p):.0f} %, das Gateway laeuft weiter: {status()['upd'][1]['msg']}")
    expect(st[k].title == "Zigbee firmware" and st[k].release_summary == "JN5169 written and checked (155000 bytes). The router is running", f"  in Home Assistant: {st[k].release_summary}")
    d = {e.object_id: e.key for e in (await x.list_entities_services())[0]}
    expect(await until(lambda: st[d["zigbee_firmware"]].state == "26.10.0.4 (up to date)" and st[d["zigbee_netz"]].state is True), "  der Sensor zeigt die neue Version")
    k2 = d["zigbee_sendeleistung"]
    expect(await until(lambda: st[k2].state == 10 and not st[k2].missing_state), "Sendeleistung: mit der neuen Router-Firmware einstellbar, +10 dBm")
    for v, want in ((-5, -5), (3.4, 3), (-32, -32), (10, 10), (11, 10), (-33, 10), (float("nan"), 10), (0, 0)):
        x.number_command(k2, v)
        await asyncio.sleep(0.3)
        expect(await until(lambda: st[k2].state == want) and status()["cfg"]["zb_dbm"] == want, f"  {v} -> {st[k2].state:+.0f} dBm")
    ZB["data"] = image("9.9.9")
    x.update_command(k, E.UpdateCommand.CHECK)
    expect(await until(lambda: "keine Router-Firmware" in status()["upd"][1]["msg"]) and not status()["upd"][1]["new"], "Gateway-Firmware an dieser Adresse: " + status()["upd"][1]["msg"])
    await x.disconnect()
    expect(web("/config", b"upd_zb=")["ok"], "Adresse geloescht")
    for url in (f"http://{IP}:8199", f"https://{IP}:8297"):
        FILE.update(name="neu", data=image(NEXT), cut=0)
        expect(web("/config", f"upd_url={url}/local/dgw.bin".encode())["ok"], f"Adresse {url}/local/dgw.bin gespeichert")
        x, e, st, hist = await connect()
        expect(len(e) == 1 and not e[0].disabled_by_default and e[0].device_class == "firmware", "Update-Entitaet erscheint")
        k = e[0].key
        ok = await until(lambda: k in st and st[k].latest_version == NEXT)
        expect(ok and st[k].current_version == VERSION and not st[k].in_progress, f"neue Version angeboten: {st[k].current_version} -> {st[k].latest_version}")
        FILE.update(data=image("0.6.6"))
        x.update_command(k, E.UpdateCommand.CHECK)
        expect(await until(lambda: "0.6.6" in status()["upd"][0]["msg"]) and await until(lambda: st[k].latest_version == VERSION) and not status()["upd"][0]["new"], "aeltere Datei: kein Update, weder hier noch im Browser")
        FILE.update(data=b"\x00" * 5000)
        x.update_command(k, E.UpdateCommand.CHECK)
        expect(await until(lambda: "keine Firmware" in status()["upd"][0]["msg"]), "andere Datei: " + status()["upd"][0]["msg"])
        FILE.update(data=image(NEXT), cut=100000)
        hist.clear()
        x.update_command(k, E.UpdateCommand.INSTALL)
        await until(lambda: hist and hist[-1].in_progress)
        ok = await until(lambda: not st[k].in_progress)
        expect(ok and "unterbrochen" in status()["upd"][0]["msg"] and "OTA abgebrochen" in log, "Verbindung reisst ab: " + status()["upd"][0]["msg"])
        FILE.update(data=bytes(200000), cut=0)
        x.update_command(k, E.UpdateCommand.INSTALL)
        await until(lambda: "anderes Geraet" in status()["upd"][0]["msg"])
        expect("anderes Geraet" in status()["upd"][0]["msg"] and "Neustart" not in log, "fremde Firmware: " + status()["upd"][0]["msg"])
        if url.startswith("http:"):     # nach dem Einspielen kommt der Neustart, also nur einmal
            await x.disconnect()
            continue
        FILE.update(data=image(NEXT))
        hist.clear(), log.clear()
        x.update_command(k, E.UpdateCommand.INSTALL)
        await asyncio.sleep(0.2)
        m = [e for e in (await x.list_entities_services())[0] if e.object_id == "lautsprecher"][0].key
        x.media_player_command(m, media_url=f"http://{IP}:8199/kurz")
        await until(lambda: "Neustart" in log)
        s = 0
        for b in FILE["data"]:
            s = (s * 31 + b) & 0xFFFFFFFF
        p = [h.progress for h in hist if h.in_progress and h.has_progress]
        expect("Neustart" in log and f"OTA {len(FILE['data'])} Bytes, Summe {s}, ok" in log and len(p) > 5 and p == sorted(p), f"installiert, Fortschritt {p[:3]} ... {p[-1]:.0f} %, Ansage dazwischen stoert nicht")
        await x.disconnect()
        await asyncio.sleep(0.8)
    expect(web("/config", b"upd_url=")["ok"], "Adresse geloescht")
    x, e, st, hist = await connect()
    expect(len(e) == 1 and not status()["upd"][0]["new"], "ohne eigene Adresse sucht das Gateway wieder auf GitHub")
    await x.disconnect()
    expect(web("/config", b"upd_git=0")["ok"], "auch das abgeschaltet")
    x, e, st, hist = await connect()
    expect(not e and not [e for e in (await x.list_entities_services())[0] if isinstance(e, E.UpdateInfo)], "beide Update-Entitaeten verschwinden wieder")
    await x.disconnect()


async def github():
    """Updates aus den Releases: das Gateway fragt nach der neuesten Version und nimmt nur, was unterschrieben ist"""
    gh = GitHub("test/repo")
    gh.server("127.0.0.1", 8443, ["ec", "-pkeyopt", "ec_paramgen_curve:prime256v1"])
    log = []
    sim = subprocess.Popen([sys.argv[1], IP, SPK, "0"], stdout=subprocess.PIPE, text=True, env={**os.environ, "DGW_PSM": tempfile.mkdtemp() + "/psm"})
    atexit.register(sim.kill)
    threading.Thread(target=lambda: [log.append(line.strip()) for line in sim.stdout], daemon=True).start()
    await asyncio.sleep(1)
    status = lambda: json.load(urllib.request.urlopen(f"http://{IP}:8180/status"))

    def web(path, data=b""):
        try:
            return json.load(urllib.request.urlopen(urllib.request.Request(f"http://{IP}:8180{path}", data, {"X-DGW": "1"})))
        except urllib.error.HTTPError as e:
            return json.load(e)

    async def until(f, sec=15):
        t = time.time()
        while not f() and time.time() - t < sec:
            await asyncio.sleep(0.05)
        return f()

    async def look(text):
        web("/update/check")
        return await until(lambda: text in status()["upd"][0]["msg"])

    async def install(text):
        log.clear()
        web("/update/install")
        ok = await until(lambda: text in status()["upd"][0]["msg"] and status()["upd"][0]["pct"] < 0)
        return ok and "Neustart" not in log and not any("ok" in s for s in log if s.startswith("OTA"))

    s = status()
    expect(s["cfg"]["upd_git"] == 1 and s["repo"] == "test/repo" and not s["upd"][0]["new"] and not s["notes"], "von Anfang an eingeschaltet, noch nichts gesucht")
    x, st = E.APIClient(IP, 6053, None), {}
    await x.connect(login=True)
    k = [e for e in (await x.list_entities_services())[0] if e.object_id == "firmware"][0].key
    x.subscribe_states(lambda s: st.__setitem__(s.key, s))
    expect(await look("github.com antwortet mit 404"), "noch kein Release: " + status()["upd"][0]["msg"])
    expect(not web("/update/install")["ok"], "  installieren geht dann nicht")
    gh.version = VERSION
    expect(await look(f"Version {VERSION} gefunden") and not status()["upd"][0]["new"] and not web("/update/install")["ok"], "das neueste Release laeuft schon: kein Update")
    gh.version = NEXT
    ok = await look(f"Version {NEXT} gefunden")
    page = f"https://github.com/test/repo/releases/tag/v{NEXT}"
    expect(ok and status()["upd"][0]["new"] and status()["notes"] == page and gh.asked[-1] == "github.com/test/repo/releases/latest/download/SHA256SUMS.txt", "neues Release gefunden, nichts geladen")
    expect(await until(lambda: st[k].latest_version == NEXT) and st[k].release_url == page, "  Home Assistant zeigt es, mit der Seite dazu: " + st[k].release_url)
    # die Firmware des Zigbee-Chips aus demselben Release
    z = [e for e in (await x.list_entities_services())[0] if e.object_id == "zigbee_update"][0].key

    async def zigbee(path, text):
        web(path + "zigbee")
        return await until(lambda: text in status()["upd"][1]["msg"] and status()["upd"][1]["pct"] < 0)

    expect(await zigbee("/update/check?what=", "github.com antwortet mit 404") and not status()["upd"][1]["new"], "Release ohne Zigbee-Firmware: " + status()["upd"][1]["msg"])
    zb = router("26.10.0.4")
    gh.router = sign(zb)
    gh.asked.clear()
    expect(await zigbee("/update/check?what=", "Version 26.10.0.4 gefunden") and status()["upd"][1]["new"] and gh.asked[0] == "github.com/test/repo/releases/latest/download/LumiRouter-DGNWG02LM.bin" and len(gh.asked) == 3, "Zigbee-Firmware gefunden")
    expect(await until(lambda: st[z].latest_version == "26.10.0.4") and st[z].current_version == "26.10.0.1", "  Home Assistant zeigt sie")
    log.clear()
    bad = {"ohne Unterschrift": (zb, "nicht unterschrieben"), "mit einem fremden Schluessel": (sign(zb, ec.generate_private_key(ec.SECP256R1())), "Unterschrift"), "ein Byte anders": (gh.router[:9999] + b"\0" + gh.router[10000:], "Unterschrift"),
           "eine alte mit gueltiger Unterschrift": (sign(router("26.9.0.0")), "nicht neuer"), "die Firmware des Gateways": (sign(image(NEXT)[100000:200000]), "keine Router-Firmware")}
    good = gh.router
    for name, (gh.router, text) in bad.items():
        expect(await zigbee("/update/install?what=", text) and not any(s.startswith("ZB") for s in log), f"  {name}: abgelehnt, der Chip bleibt wie er ist ({status()['upd'][1]['msg']})")
    gh.router = good
    n = 0
    for b in zb:
        n = (n * 31 + b) & 0xFFFFFFFF
    expect(await zigbee("/update/install?eeprom=1&what=", "geschrieben") and f"ZB fertig, Summe {n}" in log and f"ZB Anfang {len(zb)}, Netz geloescht" in log and "Neustart" not in log, "  installiert, ohne die Unterschrift dahinter: " + status()["upd"][1]["msg"])
    expect(await until(lambda: st[z].current_version == "26.10.0.4" and not st[z].in_progress) and not status()["upd"][1]["new"], "  danach ist nichts Neues mehr da")
    good = sign(image(NEXT))
    bad = {"ohne Unterschrift": (image(NEXT), "Unterschrift falsch"), "mit einem fremden Schluessel": (sign(image(NEXT), ec.generate_private_key(ec.SECP256R1())), "Unterschrift falsch"),
           "ein Byte anders": (good[:9999] + bytes([good[9999] ^ 1]) + good[10000:], "Unterschrift falsch"), "eine alte Firmware mit gueltiger Unterschrift": (sign(image("0.8.9")), "nicht neuer"),
           "dieselbe Version": (sign(image(VERSION)), "nicht neuer"), "gar keine Firmware": (sign(bytes(5000)), "nicht neuer")}
    for name, (gh.data, text) in bad.items():
        expect(await install(text), f"{name}: abgelehnt ({status()['upd'][0]['msg']})")
    gh.data = good
    for gh.how, text in (("kreis", "zu viele Weiterleitungen"), ("lang", "Adresse zu lang")):
        expect(await install(text), f"Weiterleitung {gh.how}: {status()['upd'][0]['msg']}")
    gh.how, gh.cut = "", 100000
    expect(await install("unterbrochen"), "Verbindung reisst ab: " + status()["upd"][0]["msg"])
    gh.cut = 0
    # der Ton von Home Assistant geht weiter, auch ueber eine Weiterleitung
    m = [e for e in (await x.list_entities_services())[0] if e.object_id == "lautsprecher"][0].key
    x.media_player_command(m, media_url=f"http://{IP}:8199/weiter")
    expect(await until(lambda: status()["net"]) and await until(lambda: not status()["net"]) and status()["tts"] == "ok", "Ton ueber eine Weiterleitung: " + status()["tts"])
    log.clear(), gh.asked.clear()
    x.update_command(k, E.UpdateCommand.INSTALL)
    ok = await until(lambda: "Neustart" in log, 30)
    expect(ok and any(s.startswith(f"OTA {len(good)} Bytes") and s.endswith("ok") for s in log) and [a.split("/")[0] for a in gh.asked] == list(NAMES), f"aus Home Assistant installiert, ueber {' und '.join(a.split('/')[0] for a in gh.asked)}")
    await x.disconnect()
    sim.kill()


WAKE = ("wecker", "weckzeit", "wecktage", "wecker_klingelt", "weckton", "wecker_lautstaerke", "wecklicht", "schlummern")
PRESS = ("wecker_schlummern", "wecker_beenden")


async def wake(sim, log):
    """Der Wecker, ganz aus Home Assistant bedient. Damit niemand warten muss, bekommt das Gateway eine Zeitzone,
    in der es gleich 7 Uhr ist."""
    def web(path, data=b""):
        return json.load(urllib.request.urlopen(urllib.request.Request(f"http://{IP}:8180{path}", data, {"X-DGW": "1"})))

    def status():
        return json.load(urllib.request.urlopen(f"http://{IP}:8180/status"))

    def clock(at):
        """stellt die Uhr des Gateways auf at Sekunden nach Mitternacht"""
        d = int(at - time.time()) % 86400
        d -= 86400 if d > 43200 else 0
        zone = f"<X>{'-' if d >= 0 else '+'}{abs(d) // 3600}:{abs(d) // 60 % 60:02d}:{abs(d) % 60:02d}"
        web("/config", urllib.parse.urlencode({"tz": zone}).encode())

    async def until(f, sec=8):
        end = time.time() + sec
        while time.time() < end and not f():
            await asyncio.sleep(0.05)
        return f()

    c = E.APIClient(IP, 6053, None, timezone="Europe/Berlin")
    await c.connect(login=True)
    ents, _ = await c.list_entities_services()
    by, st, ev = {e.object_id: e for e in ents}, {}, []
    c.subscribe_states(lambda s: (ev.append if isinstance(s, E.Event) else lambda x: st.__setitem__(x.key, x))(s))
    await asyncio.sleep(0.4)
    k = {n: by[n].key for n in (*WAKE, *PRESS, "sirene")}
    val = lambda n: st[k[n]].state
    peak = lambda x: max(map(abs, x))
    sun = lambda: [x for x in log if x.startswith("SONNE")][-1]
    expect([type(by[n]).__name__ for n in WAKE] == ["SwitchInfo", "TimeInfo", "SelectInfo", "BinarySensorInfo", "SelectInfo", "NumberInfo", "NumberInfo", "NumberInfo"], "Wecker: " + ", ".join(by[n].name for n in WAKE))
    t = st[k["weckzeit"]]
    expect(not val("wecker") and (t.hour, t.minute) == (7, 0) and val("wecktage") == "Monday to Friday" and val("weckton") == "Alarm clock" and [val(n) for n in WAKE[5:]] == [60, 15, 0] and val("wecker_klingelt") is False, "  Vorgaben: aus, 7:00, Montag bis Freitag, 60 %, 15 min Licht, kein Schlummern")
    expect(by["wecktage"].options == ["Once", "Daily", "Monday to Friday", "Saturday and Sunday", "Other days"] and by["weckton"].options == by["ton"].options and (by["wecklicht"].max_value, by["schlummern"].max_value, by["wecker_lautstaerke"].max_value) == (60, 30, 100), "  Auswahl und Grenzen")
    c.time_command(k["weckzeit"], 7, 5, 0)
    c.select_command(k["wecktage"], "Once")
    c.select_command(k["weckton"], "Alarm")
    c.number_command(k["wecker_lautstaerke"], 100)
    c.number_command(k["wecklicht"], 1)
    c.switch_command(k["wecker"], True)
    await asyncio.sleep(0.5)
    t, s = st[k["weckzeit"]], status()
    expect(val("wecker") and (t.hour, t.minute) == (7, 5) and val("wecktage") == "Once" and val("weckton") == "Alarm" and val("wecker_lautstaerke") == 100 and val("wecklicht") == 1, "  aus Home Assistant gestellt")
    expect(s["cfg"]["wk_time"] == 425 and s["cfg"]["wk_days"] == 0 and s["cfg"]["wk_tone"] == "alarm" and s["next"].endswith("07:05"), f"  die Weboberflaeche sieht dasselbe, naechster Termin {s['next']}")
    clock(7 * 3600 + 4 * 60 + 50)
    expect(await until(lambda: any(x.startswith("SONNE") for x in log), 3) and not val("wecker_klingelt"), "  das Licht beginnt vor dem Ton")
    clock(7 * 3600 + 4 * 60 + 58)
    a = size()
    expect(await until(lambda: val("wecker_klingelt")) and val("sirene") and "SONNE 255" in log, "  klingelt, Home Assistant sieht es")
    await asyncio.sleep(4.5)
    x = spk(a)
    n = len(x) // 4
    expect(n > 22050 and peak(x[:n]) < peak(x[-n:]) * 0.85 and abs(freq(x[-17000:]) - 865) < 110, f"  der Ton wird lauter ({peak(x[:n])}, dann {peak(x[-n:])})")
    ev.clear()
    sim.send_signal(signal.SIGUSR1)
    expect(await until(lambda: not val("wecker_klingelt") and not val("wecker") and sun() == "SONNE 0") and not ev and "next" not in status(), "  die Taste beendet ihn, danach ist er aus (einmal)")
    c.number_command(k["schlummern"], 5)
    c.select_command(k["wecktage"], "Daily")
    c.switch_command(k["wecker"], True)
    await asyncio.sleep(0.3)
    clock(7 * 3600 + 4 * 60 + 58)
    await until(lambda: val("wecker_klingelt"))
    sim.send_signal(signal.SIGUSR1)
    expect(await until(lambda: not val("wecker_klingelt") and not val("sirene")) and status()["wake"] == 3 and val("wecker"), "  mit Schlummern: ein Druck macht nur den Ton aus")
    c.switch_command(k["wecker"], False)
    expect(await until(lambda: status()["wake"] == 0 and sun() == "SONNE 0"), "  Schalter in Home Assistant aus: ganz beendet")
    web("/test/wake?on=1")
    expect(await until(lambda: val("wecker_klingelt")), "  Ausprobieren in der Weboberflaeche")
    c.switch_command(k["sirene"], False)
    expect(await until(lambda: status()["wake"] == 0 and not val("wecker_klingelt")), "  Sirene in Home Assistant aus: beendet")
    expect([(type(by[n]).__name__, by[n].name, by[n].entity_category) for n in PRESS] == [("ButtonInfo", n, 0) for n in ("Snooze alarm", "Stop alarm")], "  zwei Knoepfe: " + ", ".join(by[n].name for n in PRESS))
    web("/test/wake?on=1")
    await until(lambda: val("wecker_klingelt"))
    c.button_command(k["wecker_schlummern"])
    expect(await until(lambda: not val("wecker_klingelt") and not val("sirene")) and status()["wake"] == 3, "  Schlummern in Home Assistant: der Ton ist aus")
    c.button_command(k["wecker_beenden"])
    expect(await until(lambda: status()["wake"] == 0 and sun() == "SONNE 0"), "  Beenden in Home Assistant")
    web("/test/wake?on=1")
    await until(lambda: val("wecker_klingelt"))
    c.button_command(k["wecker_beenden"])
    expect(await until(lambda: status()["wake"] == 0 and not val("wecker_klingelt") and not val("sirene")), "  auch gleich, ohne Schlummern")
    n = log.count("Neustart")
    c.button_command(4711)
    await asyncio.sleep(1.5)
    expect(log.count("Neustart") == n and status()["wake"] == 0, "  ein unbekannter Knopf startet das Gateway nicht neu")
    c.select_command(k["wecktage"], "Other days")
    c.select_command(k["weckton"], "gibt es nicht")
    c.number_command(k["wecklicht"], 61)
    c.number_command(k["schlummern"], -4)
    await asyncio.sleep(0.4)
    expect(val("wecktage") == "Daily" and val("weckton") == "Alarm" and val("wecklicht") == 60 and val("schlummern") == 0, "  unmoegliche Werte")
    web("/config", b"wk_time=425&wk_days=20")
    await asyncio.sleep(0.4)
    expect(val("wecktage") == "Other days", "  Tage aus der Weboberflaeche stehen dort als Eigene Tage")
    await c.disconnect()


async def main():
    srv = http.server.ThreadingHTTPServer((IP, 8199), Web)
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    if PART:
        await github()
        return bool(FAILS)
    second = subprocess.Popen([sys.executable, "-W", "ignore", __file__, sys.argv[1], "github"], stdout=subprocess.PIPE, text=True)
    sim = subprocess.Popen([sys.argv[1], IP, SPK, "0"], stdout=subprocess.PIPE, text=True)
    SIM = [sim]
    atexit.register(lambda: SIM[0].kill())

    def start_again(psm=None):
        """Neustart mit den gespeicherten Einstellungen, ohne Angabe mit einer leeren Datei dafuer"""
        SIM[0].kill(), SIM[0].wait()
        psm = psm or tempfile.mkdtemp() + "/psm"
        SIM[0] = subprocess.Popen([sys.argv[1], IP, SPK, "0"], stdout=subprocess.DEVNULL, env={**os.environ, "DGW_PSM": psm})
        for _ in range(100):
            try:
                urllib.request.urlopen(f"http://{IP}:8180/status").close()
                break
            except urllib.error.HTTPError:
                break
            except OSError:
                time.sleep(0.05)
        return psm

    log = []
    threading.Thread(target=lambda: [log.append(x.strip()) for x in sim.stdout], daemon=True).start()
    await asyncio.sleep(0.5)
    st, ev = {}, []
    c = E.APIClient(IP, 6053, None, client_info="test")
    await c.connect(login=True)
    i = await c.device_info()
    expect(i.name == "dgw-a1b2c3" and i.mac_address == "04:CF:8C:A1:B2:C3" and i.esphome_version == VERSION and i.api_encryption_supported and i.api_encryption_provisionable and i.webserver_port == 80 and i.friendly_name == "Xiaomi Gateway 2", f"Geraet: {i.name} {i.mac_address} {i.model} {i.manufacturer} {i.friendly_name} API {c.api_version}")
    ents, svcs = await c.list_entities_services()
    by = {e.object_id: e for e in ents}
    expect(set(by) == {"licht", "lautsprecher", "ton", "sirene", "helligkeit", "taster", "neustart", "wlan_signal", "laufzeit", "wlan_abbrueche", "letzter_neustart", "zigbee_firmware", "zigbee_netz", "zigbee_kanal", "zigbee_sendeleistung", "firmware", "zigbee_update", *WAKE, *PRESS} and len(svcs) == 4 and all(e.name.isascii() for e in ents), "Entitaeten: " + ", ".join(f"{type(e).__name__}={e.name}" for e in ents))
    expect(by["licht"].effects == ["Steady", "Blink", "Fast blink", "Flash", "Pulse", "SOS", "Rainbow"] and by["licht"].supported_color_modes == [35], f"Effekte {by['licht'].effects}")
    expect(len(by["ton"].options) == 14 and {"Knock on the door", "Barking dog", "Crowing rooster"} < set(by["ton"].options) and all(o.isascii() for o in by["ton"].options), f"Toene {by['ton'].options}")
    f = by["lautsprecher"].supported_formats
    expect([(x.format, x.sample_rate, x.num_channels, x.purpose, x.sample_bytes) for x in f] == [("wav", 22050, 1, 0, 2), ("wav", 22050, 1, 1, 2)], f"Formate, Funktionen {E.MediaPlayerEntityFeature(by['lautsprecher'].feature_flags)!r}")
    off = {e.object_id for e in ents if e.disabled_by_default}
    expect(off == {"wlan_signal", "laufzeit", "wlan_abbrueche", "letzter_neustart", "zigbee_firmware", "zigbee_netz", "zigbee_kanal"} and all(by[k].entity_category == E.EntityCategory.DIAGNOSTIC for k in off), "Diagnose-Sensoren sind da, aber deaktiviert, alles andere aktiviert")
    svc, sig, old, old_sig = svcs
    expect([(s.name, [a.name for a in s.args]) for s in svcs] == [("play_sound", ["sound", "duration", "volume"]), ("light_signal", ["color", "effect", "duration", "brightness"]), ("ton_abspielen", ["ton", "dauer", "lautstaerke"]), ("licht_signal", ["farbe", "effekt", "dauer", "helligkeit"])],
           f"Aktionen, die frueheren Namen gelten weiter: {[s.name for s in svcs]}")

    def on_state(s):
        (ev.append if isinstance(s, E.Event) else lambda x: st.__setitem__(x.key, x))(s)

    c.subscribe_states(on_state)
    await asyncio.sleep(0.4)
    L, M, T, S, X = (by[k].key for k in ("licht", "lautsprecher", "ton", "sirene", "helligkeit"))
    expect(st[X].state == 214 and st[T].state == "Alarm" and st[S].state is False and abs(st[M].volume - 0.6) < 1e-6 and st[M].state == 1, "Zustaende beim Start")

    D = [st[by[k].key] for k in ("wlan_signal", "laufzeit", "wlan_abbrueche", "letzter_neustart")]
    expect(D[0].state == -61 and D[1].state > 0 and D[2].state == 0 and D[3].state == "power turned on", f"Diagnose-Werte: {[x.state for x in D]}")
    Z = [st[by[k].key] for k in ("zigbee_firmware", "zigbee_netz", "zigbee_kanal")]
    expect(Z[0].state == "26.10.0.1, newer is 26.10.0.4" and isinstance(Z[1], E.BinarySensorState) and Z[1].state is True and by["zigbee_netz"].device_class == "connectivity" and Z[2].state == 15 and not Z[2].missing_state, f"Zigbee: {[x.state for x in Z]}")
    p = by["zigbee_sendeleistung"]
    expect((p.name, p.min_value, p.max_value, p.step, p.unit_of_measurement, p.entity_category) == ("Zigbee transmit power", -32, 10, 1, "dBm", E.EntityCategory.CONFIG) and st[p.key].missing_state, "Sendeleistung: Router 26.10.0.1 kann sie nicht einstellen, kein Wert")
    await c.execute_service(sig, {"color": "red", "effect": "", "duration": 10, "brightness": 100})
    await c.execute_service(old_sig, {"farbe": "grün", "effekt": "SOS", "dauer": 3, "helligkeit": 40})
    await c.execute_service(sig, {"color": "", "effect": "", "duration": 0, "brightness": 0})
    await asyncio.sleep(0.4)
    expect(log[-3:] == ["SIGNAL red//10/100", "SIGNAL grün/SOS/3/40", "SIGNAL //0/0"], f"Lichtsignal: {log[-3:]}")
    c.light_command(L, state=True, brightness=0.5, rgb=(1.0, 0.5, 0.0), color_brightness=0.8)
    await asyncio.sleep(0.4)
    expect(log[-1] == "LED an=1 bri=128 rgb=204,102,0 fx=steady regenbogen=0" and st[L].state and abs(st[L].color_brightness - 0.8) < 0.01, "Licht: " + log[-1])
    for name in ("Rainbow", "Fast blink", "Regenbogen"):
        c.light_command(L, effect=name)
        await asyncio.sleep(0.3)
        rainbow = name != "Fast blink"
        expect(f"fx={'steady' if rainbow else 'fast'} regenbogen={rainbow:d}" in log[-1] and "an=1" in log[-1] and st[L].effect == ("Rainbow" if rainbow else name), f"Effekt {name}")
    c.light_command(L, effect="SOS", state=True)
    await asyncio.sleep(0.3)
    expect("fx=sos regenbogen=0" in log[-1], "Effekt SOS")
    c.light_command(L, state=False)
    await asyncio.sleep(0.3)
    expect("an=0" in log[-1] and "rgb=204,102,0" in log[-1] and st[L].state is False, "Licht aus, Farbe bleibt")

    for k in range(400):
        c.light_command(L, state=False)
        await asyncio.sleep(0.003)
    try:
        await c.device_info()
        expect(True, "viele Befehle nacheinander, Verbindung bleibt")
    except E.APIConnectionError as x:
        expect(False, f"Verbindung bleibt bei vielen Befehlen: {x}")
        return True

    sim.send_signal(signal.SIGUSR1)
    await asyncio.sleep(0.3)
    expect([e.event_type for e in ev] == ["single"], "Taster-Ereignis")
    urllib.request.urlopen(urllib.request.Request(f"http://{IP}:8180/config", b"btn_light=1", {"X-DGW": "1"}))
    sim.send_signal(signal.SIGUSR1)
    await asyncio.sleep(0.4)
    led = [x for x in log if x.startswith("LED")][-1]
    expect("an=1" in led and "rgb=204,102,0" in led and st[L].state is True and len(ev) == 2, f"Taster schaltet das Licht, Home Assistant sieht es: {led}, {len(ev)} Ereignisse")
    urllib.request.urlopen(urllib.request.Request(f"http://{IP}:8180/config", b"btn_light=0", {"X-DGW": "1"}))

    async def play(path, wait=30, announce=True, **k):
        """spielt ab, gibt Werte des Lautsprechers und gesehene Zustaende zurueck"""
        a, seen, t0 = size(), [], time.time()
        c.media_player_command(M, media_url=path if "://" in path else f"http://{IP}:8199{path}", announcement=announce, **k)
        while time.time() - t0 < wait:
            await asyncio.sleep(0.05)
            if not seen or seen[-1] != st[M].state:
                seen.append(st[M].state)
            if len(seen) > 1 and seen[-1] == 1:
                break
        return spk(a), [int(x) for x in seen], time.time() - t0

    def tts():
        return json.load(urllib.request.urlopen(f"http://{IP}:8180/status"))["tts"]

    for path in ("/laenge", "/chunked", "/strom"):
        s, seen, dt = await play(path)
        a, b = loud(s)
        d = s[a:b]
        expect(abs(freq(d) - 1000) < 3 and abs(len(d) / 44100 - 2) < 0.05 and 5750 < max(map(abs, s)) <= 5900 and 2 in seen and 4 not in seen and seen[-1] == 1 and tts() == "ok",
               f"{path}: {len(d) / 44100:.2f} s, {freq(d):.0f} Hz, Spitze {max(map(abs, s))}, Zustaende {seen}, fertig nach {dt:.1f} s")
        jumps = sum(abs(y - x) > 1000 for x, y in zip(d, d[1:]))
        expect(jumps == 0, "  ohne Luecken und Spruenge")
    s, seen, dt = await play("/kurz")
    expect(abs(len(range(*loud(s))) / 44100 - 0.2) < 0.02, "sehr kurze Ansage wird gespielt")
    s, seen, dt = await play("/ruckelt")
    a, b = loud(s)
    d = [v for v in s[a:b]]
    quiet = sum(1 for i in range(0, len(d) - 512, 512) if max(map(abs, d[i:i + 512])) == 0)
    expect(quiet > 5 and abs((len(d) - quiet * 512) / 44100 - 2) < 0.1, f"stockendes Netz: Pause {quiet * 512 / 44100:.2f} s, nichts verloren")
    s, seen, dt = await play("/chunked", announce=False)
    expect(2 in seen, "Medien ohne Ansage")
    for path, text in (("/404", "404"), ("/stereo", "Tonformat"), ("/mp3", "keine WAV"), ("ftp://ha/x", "nicht mit http"), (f"https://{IP}:8199/x", "scheitert"), (f"http://{IP}:1/x", "nicht erreichbar"), ("/abriss", "unterbrochen")):
        s, seen, dt = await play(path, wait=9 if path == "/abriss" else 1.5)
        expect(text in tts() and seen[-1] == 1, f"{path}: {tts()} ({dt:.1f} s)")
    s, seen, dt = await play("http://homeassistant.local:8199/kurz")
    expect(tts() == "ok" and max(map(abs, s)) > 3000, "Name .local: Adresse von Home Assistant genommen")
    # mit https nennt Home Assistant zuerst seine externe Adresse, und die geht im Haus oft nicht ("extern": dort ist niemand)
    s, seen, dt = await play("http://ha.extern.test:8199/api/kurz")
    expect(tts() == "ok" and max(map(abs, s)) > 3000, "externe Adresse nicht erreichbar: dieselbe Adresse wie die Verbindung von Home Assistant genommen")
    usual = http.server.ThreadingHTTPServer((IP, 8123), Web)
    threading.Thread(target=usual.serve_forever, daemon=True).start()
    s, seen, dt = await play("http://ha.extern.test:81/api/kurz")
    expect(tts() == "ok" and max(map(abs, s)) > 3000, "  im Router ein anderer Port: dort den ueblichen genommen")
    usual.shutdown(), usual.server_close()
    s, seen, dt = await play("http://ha.extern.test:82/api/kurz", wait=1.5)
    expect(tts() == "Fehler: Home Assistant ist unter ha.extern.test:82 nicht erreichbar" and seen[-1] == 1, f"  auch dort niemand: {tts()}")
    s, seen, dt = await play("http://radio.extern.test:8199/kurz", wait=1.5)
    expect("radio.extern.test:8199 nicht erreichbar" in tts(), f"  eine fremde Adresse bleibt, wie sie ist: {tts()}")

    # https mit selbst erstellten Zertifikaten, Verfahren wie Home Assistant ("modern")
    for no, (alg, chain, ciphers) in enumerate((("rsa:2048", 0, HA), ("rsa:4096", 1, HA), ("ec:prime256v1", 0, HA), ("ec:secp384r1", 1, HA), ("rsa:2048", 0, "ECDHE-RSA-AES128-GCM-SHA256"), ("rsa:2048", 0, "ECDHE-RSA-AES256-GCM-SHA384"), ("ec:prime256v1", 0, "ECDHE-ECDSA-CHACHA20-POLY1305"))):
        t = tls_server(8300 + no, alg, chain, ciphers)
        s, seen, dt = await play(f"https://{IP}:{8300 + no}/strom")
        a, b = loud(s)
        d = s[a:b]
        expect(tts() == "ok" and abs(freq(d) - 1000) < 3 and abs(len(d) / 44100 - 2) < 0.05 and sum(abs(y - x) > 1000 for x, y in zip(d, d[1:])) == 0, f"https, {alg}, {ciphers.split(':')[0] if ciphers != HA else 'wie Home Assistant'}: {tts()}, {len(d) / 44100:.2f} s, {freq(d):.0f} Hz")
        if no == 0:
            s, seen, dt = await play(f"https://homeassistant.local:{8300 + no}/laenge")
            expect(tts() == "ok" and max(map(abs, s)) > 3000, "https mit Name .local")
            s, seen, dt = await play(f"https://{IP}:{8300 + no}/abriss", wait=9)
            expect("unterbrochen" in tts(), f"https, Verbindung reisst ab: {tts()}")
            s, seen, dt = await play(f"https://{IP}:{8300 + no}/404", wait=1.5)
            expect("404" in tts(), f"https, 404: {tts()}")
            c.media_player_command(M, media_url=f"https://{IP}:{8300 + no}/lang")
            await asyncio.sleep(1.5)
            s, seen, dt = await play("/laenge")
            expect(dt < 4 and tts() == "ok", f"neue Ansage loest https ab ({dt:.1f} s)")
    t = tls_server(8390, "rsa:2048", 0, HA, ssl.TLSVersion.TLSv1_3)
    s, seen, dt = await play(f"https://{IP}:8390/laenge", wait=1.5)
    expect("nur TLS 1.3" in tts() and tts().endswith("waehlen"), f"Server nur mit TLS 1.3: {tts()}")

    # Stopp, neue Ansage loest alte ab, Lautstaerke im Lauf
    a = size()
    c.media_player_command(M, media_url=f"http://{IP}:8199/lang", announcement=False)
    await asyncio.sleep(2)
    c.media_player_command(M, volume=0.2)
    await asyncio.sleep(1)
    s = spk(a)
    v2 = max(map(abs, s[-10000:]))
    expect(max(map(abs, s)) > 5750 and 1900 < v2 < 2000 and abs(st[M].volume - 0.2) < 0.001, f"Lautstaerke aendert sich beim Abspielen ({v2})")
    c.media_player_command(M, volume=0.0)
    await asyncio.sleep(0.4)
    expect(max(map(abs, spk(size() - 4000))) == 0 and st[M].volume == 0, "Lautstaerke 0")
    c.media_player_command(M, volume=0.6)
    s, seen, dt = await play("/laenge")
    d = s[-60000:]
    expect(abs(freq(s[loud(d)[0] + len(s) - 60000:loud(d)[1] + len(s) - 60000]) - 1000) < 5 and dt < 4, f"neue Ansage loest die alte ab ({dt:.1f} s)")
    c.media_player_command(M, media_url=f"http://{IP}:8199/lang")
    await asyncio.sleep(1.5)
    c.media_player_command(M, command=E.MediaPlayerCommand.STOP)
    await asyncio.sleep(0.5)
    a = size()
    await asyncio.sleep(0.4)
    expect(size() - a < 1500 and st[M].state == 1, "Stopp")

    # Sirene, Auswahl, Aktion
    a = size()
    c.select_command(T, "Alarm clock")
    c.switch_command(S, True)
    await asyncio.sleep(0.6)
    expect(st[T].state == "Alarm clock" and st[S].state and abs(freq(spk(a)[loud(spk(a))[0]:][:2500]) - 2093) < 60, "Sirene mit gewaehltem Ton")
    a = size()
    s, seen, dt = await play("/kurz")
    await asyncio.sleep(0.8)
    expect(st[S].state is True and size() - a > 30000, "nach der Ansage geht der Alarm weiter")
    ev.clear()
    sim.send_signal(signal.SIGUSR1)
    await asyncio.sleep(0.5)
    a = size()
    await asyncio.sleep(0.4)
    expect(st[S].state is False and size() - a < 1500, "Sirene am Taster beendet, Home Assistant sieht es")
    expect(not ev, "  ohne Taster-Ereignis")
    a = size()
    await c.execute_service(svc, {"sound": "Beep", "duration": 1, "volume": 30})
    await asyncio.sleep(1.8)
    s = spk(a)
    expect(st[S].state is False and abs((loud(s)[1] - loud(s)[0]) / 44100 - 0.95) < 0.15 and 2900 < max(map(abs, s)) <= 3000, "Aktion: 1 s Piepton mit 30 %")
    a = size()
    await c.execute_service(old, {"ton": "Gong", "dauer": 0, "lautstaerke": -1})
    await asyncio.sleep(1)
    expect(st[S].state and max(map(abs, spk(a))) > 5000, "Aktion: Gong, Standardwerte")
    c.switch_command(S, False)
    a = size()
    await c.execute_service(svc, {"sound": "beep", "duration": 1, "volume": 0})
    await asyncio.sleep(1.6)
    expect(max(map(abs, spk(a)[3000:] or [1])) == 0, "Aktion: Lautstaerke 0 ist still")

    # eigener Ton: Liste neu, Verbindung wird sauber beendet
    gone = asyncio.Event()
    c2 = E.APIClient(IP, 6053, None)

    async def stop(expected):
        gone.expected = expected
        gone.set()

    await c2.connect(on_stop=stop, login=True)
    urllib.request.urlopen(urllib.request.Request(f"http://{IP}:8180/tone?name=Haust%C3%BCr%20offen", tone(500, 1)[44:], {"X-DGW": "1"}))
    await asyncio.wait_for(gone.wait(), 3)
    expect(gone.expected, "neuer Ton: Verbindung sauber getrennt")
    await asyncio.sleep(0.5)
    c = E.APIClient(IP, 6053, None)
    await c.connect(login=True)
    ents, svcs = await c.list_entities_services()
    expect("Haustür offen" in next(e for e in ents if e.object_id == "ton").options, "neuer Ton in der Liste")
    st.clear()
    c.subscribe_states(on_state)
    c.select_command(T, "Haustür offen")
    a = size()
    c.switch_command(S, True)
    await asyncio.sleep(1.6)
    s = spk(a)
    s = s[loud(s)[0]:loud(s)[1]]
    expect(st[T].state == "Haustür offen" and abs(freq(s) - 500) < 5 and abs(len(s) / 44100 - 1) < 0.05, "eigener Ton ueber die Sirene")

    # fremde und kaputte Daten
    async def raw(data, wait=0.4):
        r, w = await asyncio.open_connection(IP, 6053)
        w.write(data)
        await asyncio.sleep(wait)
        try:
            out = await asyncio.wait_for(r.read(4000), 0.5)
        except (TimeoutError, asyncio.TimeoutError):
            out = None
        w.close()
        return out

    expect((await raw(b"\x01\x00\x00")) == b"\x01\x00\x19\x01dgw-a1b2c3\x0004cf8ca1b2c3\x00", "Verschluesselung gewuenscht: Name und MAC")
    try:
        n = E.APIClient(IP, 6053, None, noise_psk="QRTIErOb/fcE9Ukd/5qA3RGYMn0Y+p06U58SCtOXvPc=")
        await n.connect()
        expect(False, "Noise")
    except E.APIConnectionError as x:
        expect(isinstance(x, E.EncryptionPlaintextAPIError), f"  ohne Schluessel im Gateway: {type(x).__name__}")
    hello = b"\x00\x00\x01"
    out = await raw(b"\x00\xd0\x86\x03\x41" + bytes(50000) + hello)
    expect(out and out[2] == 2, "zu lange Nachricht wird uebersprungen")
    import random
    random.seed(4)
    for _ in range(60):
        await raw(hello + b"\x00" + bytes([40, random.choice([32, 33, 42, 54, 65, 62 + 100])]) + random.randbytes(40), 0.01)
    for _ in range(40):
        await raw(random.randbytes(200), 0.01)
    for _ in range(40):
        await raw(b"\x01\x00\x00\x01\x00\x31\x00" + random.randbytes(random.choice([48, 60])), 0.01)
    ha = E.APIClient(IP, 6053, None)
    await ha.connect(login=True)
    ha.subscribe_states(lambda s: None)
    await asyncio.sleep(0.5)
    many = [await asyncio.open_connection(IP, 6053) for _ in range(6)]
    await asyncio.sleep(0.3)
    try:
        ok = (await ha.device_info()).name == "dgw-a1b2c3"
        await ha.disconnect()
    except E.APIConnectionError:
        ok = False
    expect(ok, "sechs stumme Verbindungen verdraengen Home Assistant nicht")
    for r, w in many:
        w.close()
    c = E.APIClient(IP, 6053, None)
    await c.connect(login=True)
    expect(sim.poll() is None and (await c.device_info()).name == "dgw-a1b2c3", "nach Zufallsdaten und vielen Verbindungen weiter erreichbar")
    ents, _ = await c.list_entities_services()
    stop2 = asyncio.Event()

    async def s3(e):
        stop2.set()

    await wake(SIM[0], log)
    await update(log)
    log.clear()
    await encryption(log)
    for zone in ("Asia/Tokyo", "Europe/Berlin"):
        c = E.APIClient(IP, 6053, None, timezone=zone)
        await c.connect(login=True)
        c.subscribe_states(lambda s: None)
        await asyncio.sleep(0.5)
        wall = datetime.datetime.now(zoneinfo.ZoneInfo(zone)).replace(tzinfo=None)
        got = json.load(urllib.request.urlopen(f"http://{IP}:8180/status")).get("time", "")
        expect(got and abs((datetime.datetime.strptime(got, "%Y-%m-%d %H:%M") - wall).total_seconds()) < 90, f"Uhrzeit aus Home Assistant, {zone}: {got}")
        await c.disconnect()
    c = E.APIClient(IP, 6053, None)
    await c.connect(login=True)
    c.button_command(next(e for e in ents if e.object_id == "neustart").key)
    await asyncio.sleep(0.8)
    expect("Neustart" in log, "Neustart-Knopf")
    # eigener Name: Home Assistant verbindet sich neu und liest ihn dabei
    post = lambda data: json.load(urllib.request.urlopen(urllib.request.Request(f"http://{IP}:8180/config", data, {"X-DGW": "1"})))
    for name in ("Gateway Küche", ""):
        gone = asyncio.Event()

        async def stopped(expected):
            gone.set()
        c = E.APIClient(IP, 6053, None)
        await c.connect(on_stop=stopped, login=True)
        expect(post(b"dev_name=" + urllib.parse.quote(name).encode())["ok"], f"Name {name!r} gespeichert")
        await asyncio.wait_for(gone.wait(), 5)
        await asyncio.sleep(0.3)
        c = E.APIClient(IP, 6053, None)
        await c.connect(login=True)
        i = await c.device_info()
        expect(i.friendly_name == (name or "Xiaomi Gateway 2") and i.name == "dgw-a1b2c3", f"  Home Assistant liest: {i.friendly_name} ({i.name})")
        await c.disconnect()
    # Werkseinstellungen: alles, was gespeichert ist, gilt nach dem Neustart nicht mehr
    web = lambda path, data=b"": json.load(urllib.request.urlopen(urllib.request.Request(f"http://{IP}:8180{path}", data, {"X-DGW": "1"})))
    status = lambda: json.load(urllib.request.urlopen(f"http://{IP}:8180/status"))
    new = b"wk_on=1&wk_time=300&wk_days=65&wk_tone=gong&wk_vol=11&wk_light=7&wk_snooze=3&ntp=fritz.box&tz=UTC0&volume=33&night=1&warn=1&warn_tone=gong&btn_stop=0&btn_light=1&hostname=Flur&upd_url=http%3A%2F%2Fha%2Fx&upd_git=0&lux_raw=400&lux_ref=500&night_lx=77&zb_dbm=-7&dev_name=Gateway%20K%C3%BCche&web_pass=geheim"
    before = start_again()
    first = status()["cfg"]
    web("/config", new)
    start_again(before)
    r = urllib.request.Request(f"http://{IP}:8180/status", headers={"Authorization": "Basic " + base64.b64encode(b"admin:geheim").decode()})
    kept = json.load(urllib.request.urlopen(r))["cfg"]
    expect(kept["volume"] == 33 and kept["hostname"] == "Flur" and kept["btn_light"] == 1 and kept["lux_ref"] == 500 and kept["night_lx"] == 77 and (kept["zb_dbm"], kept["dev_name"]) == (-7, "Gateway Küche") and (kept["wk_on"], kept["wk_time"], kept["wk_days"], kept["wk_tone"], kept["wk_vol"], kept["wk_light"], kept["wk_snooze"], kept["ntp"], kept["tz"]) == (1, 300, 65, "gong", 11, 7, 3, "fritz.box", "UTC0"), "Einstellungen ueberleben den Neustart")
    r = urllib.request.Request(f"http://{IP}:8180/factory", b"", {"X-DGW": "1", "Authorization": r.headers["Authorization"]})
    expect(json.load(urllib.request.urlopen(r))["ok"], "Werkseinstellungen")
    start_again(before)
    expect(status()["cfg"] == first, "  danach ist alles wie neu, auch ohne Web-Passwort")
    # die Grenze fuer den Nachtmodus war bis 0.8.3 ein Rohwert
    for old, want in (("", 3), ("dgw.night_lux=10\n", 3), ("dgw.night_lux=50\n", 1), ("dgw.night_lux=421\n", 5), ("dgw.night_lux=77\ndgw.lux_raw=400\ndgw.lux_ref=500\n", 77), ("dgw.night_lux=77\ndgw.night_lx=8\n", 8)):
        psm = tempfile.mkdtemp() + "/psm"
        open(psm, "w").write(old)
        start_again(psm)
        expect(status()["cfg"]["night_lx"] == want, f"Nachtgrenze aus {old.split()}: {want} lx")
    start_again(before)
    # Sicherung zurueckspielen, wie die Weboberflaeche
    web("/config", urllib.parse.urlencode({k: v for k, v in kept.items() if not k.endswith("_set")}).encode())
    expect({**status()["cfg"], "web_pass_set": 1} == kept, "  die Sicherung stellt alles wieder her, nur das Passwort nicht")
    SIM[0].kill(), SIM[0].wait()
    print(second.communicate()[0], end="")
    if second.returncode:
        FAILS.append("github")
    print("FEHLER" if FAILS else "ALLE API-TESTS OK")
    return bool(FAILS)


sys.exit(asyncio.run(main()))
