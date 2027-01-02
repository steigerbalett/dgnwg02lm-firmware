#!/usr/bin/env python3
"""Die ganze Firmware im Emulator (emu.py): Einrichtung wie mit einem Handy,
Weboberflaeche, Home Assistant, Ton, Update und Rueckfall.

Aufruf: test_firmware.py <out> <Teil>     (root, unicorn, aioesphomeapi, vorher make EMU=1 und make EMU=1 INITIAL=1)
Teile: einrichten (zuerst, die anderen nehmen dessen Einstellungen), ha, zigbee, zigbee_ha, update, github, rueckfall, wlan, initial, gross, gross_b, dauer, wecker.
Mit verschiedenen DGW_NR=0..9 gleichzeitig. DGW_ALIGN=1 prueft auch die Ausrichtung im Speicher (langsamer).
DGW_RUNDEN=40 macht den Teil dauer laenger."""
import asyncio, base64, datetime, hashlib, json, math, multiprocessing, os, queue, re, select, socket, struct, sys, tempfile, threading, time, urllib.request, wave, zoneinfo

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import emu
import hilfe as T

T.IP = emu.PC
OUT, PART = sys.argv[1], sys.argv[2]
NET, KEY = 'Büro "3" \\ Süd', 'geh"eim\\ß%&+1'
expect, FAILS = T.expect, T.FAILS


def device(flash, img, out, cmd, pcm, first, lost):
    test = multiprocessing.parent_process()

    def show(e):
        if e[0] == "stand" and not test.is_alive():
            os._exit(1)
        out.put((time.time(),) + e)
    w = emu.World(bytearray(flash), img, show, cmd, {NET: KEY}, pcm, lost)
    for k, v in first:
        cmd.put((k, v))
    w.run()


def recording(name):
    """eine Aufnahme, wie speaker.c sie formt: ohne Bass, um 900 Hz leiser, die Hoehen lauter"""
    with wave.open(f"{HERE}/../../app/sounds/{name}.wav") as f:
        v, rate = struct.unpack(f"<{f.getnframes()}h", f.readframes(f.getnframes())), f.getframerate()
    for kind, hz, q, db in (("bass", 360, 0.5411961, 0), ("bass", 360, 1.306563, 0), ("senke", 900, 0.9, -4), ("hoehen", 2200, 0.7071, 4)):
        w, g = 2 * math.pi * hz / rate, 10 ** (db / 40)
        c, al, out = math.cos(w), math.sin(w) / 2 / q, []
        r = 2 * math.sqrt(g) * al
        b, a = {"bass": (((1 + c) / 2, -1 - c, (1 + c) / 2), (1 + al, -2 * c, 1 - al)),
                "senke": ((1 + al * g, -2 * c, 1 - al * g), (1 + al / g, -2 * c, 1 - al / g)),
                "hoehen": ((g * (g + 1 + (g - 1) * c + r), -2 * g * (g - 1 + (g + 1) * c), g * (g + 1 + (g - 1) * c - r)),
                           (g + 1 - (g - 1) * c + r, 2 * (g - 1 - (g + 1) * c), g + 1 - (g - 1) * c - r))}[kind]
        x1 = x2 = y1 = y2 = 0
        for x in v:
            y = (b[0] * x + b[1] * x1 + b[2] * x2 - a[1] * y1 - a[2] * y2) / a[0]
            x2, x1, y2, y1 = x1, x, y1, y
            out.append(y)
        v = out
    return v


def like(a, b):
    """wie sehr sich zwei Toene gleichen, 1 = ganz. In Stuecken von 23 ms: die Lautstaerke regelt speaker.c nach"""
    got = every = 0
    for i in range(0, min(len(a), len(b)) - 256, 256):
        p, q = a[i:i + 256], b[i:i + 256]
        ab, aa, bb = (sum(x * y for x, y in zip(*z)) for z in ((p, q), (p, p), (q, q)))
        got += ab * (aa / bb) ** 0.5 if bb else 0
        every += aa
    return got / every if len(b) >= len(a) else 0


def newer(fw):
    """(Version, dieselbe Firmware mit dieser Nummer), genauso lang und mit richtigen Pruefsummen"""
    old = re.search(rb"DGNWG02LM Firmware ([0-9][0-9.]+)", fw)[1]
    new = b"9.9." + b"9" * (len(old) - 4)
    b = bytearray(fw.replace(b"DGNWG02LM Firmware " + old, b"DGNWG02LM Firmware " + new))
    for i in range(struct.unpack_from("<I", b, 12)[0]):
        _, at, n, _, _ = struct.unpack_from("<5I", b, 20 + 20 * i)
        struct.pack_into("<I", b, 36 + 20 * i, emu.crc(b[at:at + n]))
    return new.decode(), bytes(b)


class Dev:
    def __init__(self, image="dgw-emu", other=None, psm=None, first=(), big=False):
        self.img = emu.images(OUT)
        self.bin = {os.path.basename(a)[:-4]: b for b, a in self.img.items()}
        if "dgw-emu" in self.bin:
            self.newer, self.bin["neuer"] = newer(self.bin["dgw-emu"])
            self.img[self.bin["neuer"]] = os.path.join(OUT, "dgw-emu/dgw-emu.axf")
        flash = emu.new_flash(self.bin[image], other, big)
        if psm is not None:
            flash[emu.PSM:emu.PSM + len(psm)] = psm
        self.out, self.cmd, self.lines = multiprocessing.Queue(), multiprocessing.Queue(), []
        self.pcm = tempfile.mktemp()
        self.lost = multiprocessing.Value("d", 0.0, lock=False)
        self.p = multiprocessing.Process(target=device, args=(flash, self.img, self.out, self.cmd, self.pcm, first, self.lost), daemon=True)
        self.p.start()
        threading.Thread(target=self.reader, daemon=True).start()

    def reader(self):
        while True:
            e = self.out.get()
            self.lines.append(e)
            if os.environ.get("DGW_LOG") and e[1] not in ("pwm", "flash", "zigbee-flash"):
                print(f"      {e[0] - T0:7.2f} {e[1]}: {str(e[2])[:900]}", flush=True)

    def mark(self):
        return len(self.lines)

    def find(self, kind, text="", since=0):
        return next((e for e in self.lines[since:] if e[1] == kind and text in str(e[2])), None)

    def crashes(self):
        return [e[2] for e in self.lines if e[1] == "absturz"]

    async def until(self, kind, text="", sec=20, since=0):
        end, n = clock() + sec, len(self.crashes())
        while clock() < end:
            e = self.find(kind, text, since)
            if e:
                return e
            if len(self.crashes()) > n:
                return None
            await asyncio.sleep(0.05)
        return None

    def do(self, k, v=None):
        self.cmd.put((k, v))

    async def flash(self, which="flash"):
        n = self.mark()
        self.do(which)
        return (await self.until(which, since=n))[2]


T0 = time.time()
DEVS = []


def clock():
    """Die Fristen laufen nach der Uhr des Geraets. Auf einem langsamen Rechner bleibt sie immer wieder stehen."""
    return time.time() - sum(d.lost.value for d in DEVS)


async def sleep(sec):
    end = clock() + sec
    while (left := end - clock()) > 0:
        await asyncio.sleep(left)


def http(path, post=None, host=emu.GW, card=None, head=(), timeout=40):
    """(Status, Inhalt)"""
    s = socket.socket()
    s.settimeout(3 * timeout)       # fuer langsame Rechner
    if card:
        s.setsockopt(socket.SOL_SOCKET, socket.SO_BINDTODEVICE, card.encode())
    s.connect((host, 80))
    h = [("Host", host), ("Connection", "close"), *head] + ([("X-DGW", "1")] if post is not None else [])
    if post is not None and "Content-Length" not in dict(h):
        h.append(("Content-Length", len(post)))
    s.sendall(f"{'GET' if post is None else 'POST'} {path} HTTP/1.1\r\n".encode() + "".join(f"{a}: {b}\r\n" for a, b in h).encode() + b"\r\n" + (post or b""))
    b = b""
    try:
        while c := s.recv(65536):
            b += c
    except ConnectionResetError:
        pass
    s.close()
    a, _, d = b.partition(b"\r\n\r\n")
    return int(a.split()[1]) if a else 0, d


async def web(*a, **k):
    return await asyncio.to_thread(http, *a, **k)


def lease(kind, xid, mac, ask=None, server=None):
    """DHCP-Anfrage eines Handys"""
    d = struct.pack(">BBBBIHH", 1, 1, 6, 0, xid, 0, 0x8000) + bytes(16) + mac + bytes(10 + 192) + b"\x63\x82\x53\x63" + bytes((53, 1, kind))
    if ask:
        d += b"\x32\x04" + socket.inet_aton(ask) + b"\x36\x04" + socket.inet_aton(server)
    d += b"\x0c\x05Handy\x37\x03\x01\x03\x06\xff"
    f = emu.World.udp(("0.0.0.0", 68), ("255.255.255.255", 67), d.ljust(300, b"\0"))
    return b"\xff" * 6 + mac + f[12:]


def options(d):
    o, i = {}, 240
    while i < len(d) and d[i] != 255:
        if d[i] == 0:
            i += 1
            continue
        o[d[i]] = d[i + 2:i + 2 + d[i + 1]]
        i += 2 + d[i + 1]
    return o


async def setup_like_a_phone(d):
    """Einrichtungs-WLAN: Adresse holen, Seite aufrufen, WLAN eingeben"""
    expect(await d.until("text", "Einrichtungs-WLAN offen", 15), "Einrichtungs-WLAN geht ohne Zutun auf")
    e = d.find("wlan_start_network")
    expect(e and e[2] == b"DGNWG02LM-b2c3|gateway2setup|4", f"Name, Passwort, WPA2: {e and e[2]}")
    seen = []
    for i in range(3):
        mac = bytes((2, 0, 0, 0, 0, 0x10 + i))
        n = d.mark()
        d.do("frame", (1, lease(1, 0x1234 + i, mac)))
        a = await d.until("dhcp-antwort", since=n, sec=5)
        o = options(a[2])
        ip = socket.inet_ntoa(a[2][16:20])
        n = d.mark()
        d.do("frame", (1, lease(3, 0x1234 + i, mac, ip, "192.168.10.1")))
        a2 = await d.until("dhcp-antwort", since=n, sec=5)
        o2 = options(a2[2])
        seen.append(ip)
        expect(o[53] == b"\x02" and o2[53] == b"\x05" and a2[2][16:20] == a[2][16:20] and a2[2][28:34] == mac and o2[1] == b"\xff\xff\xff\0" and o2[3] == o2[6] == bytes((192, 168, 10, 1)) and 51 in o2,
               f"Handy {i + 1} bekommt {ip}, Router und DNS 192.168.10.1")
    expect(len(set(seen)) == 3, "jedes Handy bekommt eine eigene Adresse")
    await sleep(1.5)
    u = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    u.setsockopt(socket.SOL_SOCKET, socket.SO_BINDTODEVICE, emu.AP.encode())
    u.settimeout(30)
    q = b"\x12\x34\x01\0\0\x01\0\0\0\0\0\0\x07example\x03com\0\0\x01\0\x01"
    u.sendto(q, ("192.168.10.1", 53))
    a = await asyncio.to_thread(u.recv, 500)
    expect(a[-4:] == bytes((192, 168, 10, 1)), "jeder Name fuehrt zum Gateway (Captive Portal)")
    ap = dict(host="192.168.10.1", card=emu.AP)
    for path in ("/", "/generate_204", "/hotspot-detect.html"):
        c, b = await web(path, **ap)
        expect(c == 200 and b"</html>" in b, f"Einrichtungsseite bei {path} ({len(b)} Bytes)")
    c, b = await web("/sys/scan", **ap)
    l = json.loads(b)["networks"]
    expect([x["ssid"] for x in l] == ["Heim", 'Küche "5"', "offen"] and l[0]["rssi"] == -50, f"Liste der WLANs: {l}")
    c, b = await web("/sys/network", json.dumps({"ssid": NET, "security": 4, "key": "kurz"}).encode(), **ap)
    expect(c == 400, "zu kurzes Passwort: " + b.decode())
    n = d.mark()
    c, b = await web("/sys/network", json.dumps({"ssid": NET, "security": 4, "key": "falsches Passwort"}).encode(), **ap)
    expect(c == 200 and (await d.until("verbinden", "False", 8, n)) and await d.until("text", "getrennt", 8, n), "falsches Passwort: Verbindung klappt nicht")
    await sleep(0.5)
    c, b = await web("/", **ap)
    expect(c == 200, "die Seite geht danach weiter")
    n = d.mark()
    c, b = await web("/sys/network", json.dumps({"ssid": NET, "security": 4, "key": KEY}, ensure_ascii=False).encode(), **ap)
    expect(c == 200, "richtige Daten: " + b.decode())
    expect(await d.until("verbinden", "True", 8, n), "WLAN-Name und Passwort mit Sonderzeichen kommen richtig an")
    e = await d.until("dhcp", "suchen", 8, n)
    expect(e and e[2]["name"] == "DGNWG02LM-B2C3", f"DHCP-Anfrage nennt dem Router den Namen: {e and e[2]['name']}")
    expect(await d.until("text", "WLAN eingerichtet, Neustart", 10, n), "eingerichtet")
    return n


async def joined(d, since=0, sec=25):
    e = await d.until("text", "verbunden, IP " + emu.GW, sec, since)
    if e:       # die Weboberflaeche startet erst danach
        boot = max(i for i, x in enumerate(d.lines) if x[1] == "start")
        await d.until("text", f"[web] http://{emu.GW}/", 10, boot)
        await sleep(0.3)
    return e


def store(**kv):
    """Einstellungen fuer den Start: wie von der Einrichtung geschrieben, aber ohne sie"""
    f = os.path.join(tempfile.gettempdir(), f"dgw-psm-{emu.NR}.bin")
    return open(f, "rb").read() if os.path.isfile(f) else None


async def configured(image="dgw-emu", other=None, first=(), big=False):
    """Geraet mit eingerichtetem WLAN: die Einstellungen stammen aus einer echten Einrichtung"""
    f = os.path.join(OUT, "psm-eingerichtet.bin")
    d = Dev(image, other, open(f, "rb").read(), first, big)
    return d


async def part_einrichten():
    d = Dev()
    n = await setup_like_a_phone(d)
    e = await d.until("start", since=n, sec=20)
    expect(e, "startet neu")
    ok = await joined(d, n)
    expect(ok, f"danach im Heimnetz ({ok and ok[0] - e[0]:.1f} s nach dem Einschalten)")
    c, b = await web("/status")
    s = json.loads(b)
    expect(c == 200 and re.match(r"\d+\.\d+\.\d+", s["version"]), f"Weboberflaeche: {s}")
    f = await d.flash()
    open(os.path.join(OUT, "psm-eingerichtet.bin"), "wb").write(f[emu.PSM:emu.PSM + 0x4000])
    return d


async def wait(d, f, sec=20):
    end = clock() + sec
    while clock() < end and not d.crashes():
        if f():
            return True
        await sleep(0.05)
    return False


async def session(d, psk, text):
    """verbindet sich wie Home Assistant: (Client, {Name: Schluessel}, {Schluessel: Zustand}, Aktionen)"""
    import aioesphomeapi as E
    st = {}
    c = E.APIClient(emu.GW, 6053, None, noise_psk=psk, timezone="Europe/Berlin")
    await asyncio.wait_for(c.connect(login=True), 90)
    i = await c.device_info()
    ents, svcs = await c.list_entities_services()
    by = {e.object_id: e.key for e in ents}
    c.subscribe_states(lambda s: st.__setitem__(s.key, s))
    ok = await wait(d, lambda: by["licht"] in st and by["lautsprecher"] in st)
    if text or not ok:
        expect(ok and i.name == "dgw-a1b2c3" and i.mac_address == "04:CF:8C:A1:B2:C3", f"{text}: {i.name} {i.esphome_version}, {len(ents)} Entitaeten")
    return c, by, st, svcs


async def set_key():
    """der Schluessel, den Home Assistant beim ersten Verbinden vergibt"""
    import aioesphomeapi as E
    zero = E.APIClient(emu.GW, 6053, None, noise_psk=E.ZERO_NOISE_PSK)
    await zero.connect(login=True)
    key = base64.b64encode(os.urandom(32)).decode()
    ok = await zero.noise_encryption_set_key(key.encode())
    await zero.disconnect(force=True)
    await sleep(0.5)
    return key if ok else None


async def part_ha():
    import aioesphomeapi as E
    d = await configured()
    expect(await joined(d), "im Heimnetz")

    c, by, st, svcs = await session(d, None, "unverschluesselt")
    await c.disconnect()
    key = await set_key()
    expect(key, "Home Assistant setzt seinen Schluessel")
    c, by, st, svcs = await session(d, key, "verschluesselt")
    L, M = by["licht"], by["lautsprecher"]
    await sleep(1)
    wall = datetime.datetime.now(zoneinfo.ZoneInfo("Europe/Berlin")).replace(tzinfo=None)
    got = json.loads((await web("/status"))[1]).get("time", "")
    expect(got and abs((datetime.datetime.strptime(got, "%Y-%m-%d %H:%M") - wall).total_seconds()) < 90, f"Uhrzeit aus Home Assistant: {got}")

    async def raw(low, high):
        async def look():
            return low <= json.loads((await web("/status"))[1])["raw"] <= high
        t = clock()
        while not await look() and clock() - t < 25:
            await sleep(0.5)
        return await look(), json.loads((await web("/status"))[1])["raw"]
    d.cmd.put(("light", 17653))
    expect(*(lambda r: (r[0], f"Lichtsensor: heller Raum, Rohwert {r[1]}"))(await raw(1280, 1300)))
    d.cmd.put(("light", 3000))
    await sleep(0.5)
    j = json.loads((await web("/test/lux", b""))[1])
    g = j.get("gain", [{}] * 3)
    expect(j["ok"] and [round(x["avg10"] / 1000) for x in g] == [15, 30, 60] and all(x["n"] > 50 and 0.85 < x["min"] * 10 / x["avg10"] < 0.95 and 1.05 < x["max"] * 10 / x["avg10"] < 1.15 for x in g), f"Lux-Messreihe: {g}")
    d.cmd.put(("light", 0))
    expect(*(lambda r: (r[0], f"Lichtsensor: dunkel, Rohwert {r[1]}"))(await raw(0, 0)))
    c.light_command(L, state=True, brightness=0.5, rgb=(1.0, 0.5, 0.0), color_brightness=0.8)
    expect(await wait(d, lambda: st[L].state and abs(st[L].brightness - 0.5) < 0.01 and abs(st[L].green - 0.5) < 0.01), "Licht: Farbe und Helligkeit")
    c.light_command(L, state=True, effect="Rainbow")
    expect(await wait(d, lambda: st[L].effect == "Rainbow"), "Effekt Regenbogen")
    n = os.path.getsize(d.pcm)
    await c.execute_service(svcs[0], {"sound": "beep", "duration": 1, "volume": 30})
    expect(await wait(d, lambda: os.path.getsize(d.pcm) - n > 60000), "Aktion: Ton")
    await sleep(1)
    T.server(8197)
    T.server(8196, ["rsa:2048"])
    T.server(8194, ["ec", "-pkeyopt", "ec_paramgen_curve:prime256v1"])
    for url in (f"http://{emu.PC}:8197/", f"https://{emu.PC}:8196/", f"https://{emu.PC}:8194/", "http://homeassistant.local:8197/", f"http://{emu.PC.rsplit('.', 1)[0]}.77:8197/api/"):      # unter der letzten ist niemand
        n, seen, t = os.path.getsize(d.pcm), [], clock()
        c.media_player_command(M, media_url=url, announcement=True)

        def done():
            seen.append(int(st[M].state))
            return 2 in seen and seen[-1] == 1
        ok = await wait(d, done, 60)
        await sleep(0.3)
        with open(d.pcm, "rb") as f:
            f.seek(n)
            b = f.read()
        s = struct.unpack(f"<{len(b) // 2}h", b[:len(b) & ~1])
        loud = [i for i, v in enumerate(s) if abs(v) > 300]
        sec = (loud[-1] - loud[0]) / 44100 if loud else 0
        up = sum(a < 0 <= b for a, b in zip(s[loud[0]:loud[-1]], s[loud[0] + 1:loud[-1]])) / sec if loud else 0
        expect(ok and abs(sec - 2) < 0.05 and abs(up - 1000) < 5, f"Ansage {url}: {sec:.2f} s, {up:.0f} Hz ({clock() - t:.1f} s)")
    # Wecker stellen und ausprobieren
    k = {n: by[n] for n in ("wecker", "weckzeit", "wecktage", "weckton", "wecklicht", "wecker_lautstaerke", "schlummern", "wecker_klingelt")}
    c.time_command(k["weckzeit"], 6, 15, 0)
    c.select_command(k["wecktage"], "Saturday and Sunday")
    c.select_command(k["weckton"], "Gong")
    c.number_command(k["wecklicht"], 25)
    c.number_command(k["wecker_lautstaerke"], 45)
    c.switch_command(k["wecker"], True)
    ok = await wait(d, lambda: st[k["wecker"]].state and st[k["wecker_lautstaerke"]].state == 45, 10)
    s = json.loads((await web("/status"))[1])
    expect(ok and (st[k["weckzeit"]].hour, st[k["weckzeit"]].minute, st[k["wecktage"]].state, st[k["weckton"]].state, st[k["wecklicht"]].state) == (6, 15, "Saturday and Sunday", "Gong", 25)
           and datetime.datetime.strptime(s["next"], "%Y-%m-%d %H:%M").isoweekday() > 5 and s["next"].endswith("06:15"), f"Wecker gestellt, naechster Termin {s['next']}")
    await web("/test/wake?on=1", b"")
    ok = await wait(d, lambda: st[k["wecker_klingelt"]].state and st[by["sirene"]].state, 8)
    c.switch_command(k["wecker"], False)
    expect(ok and await wait(d, lambda: not st[k["wecker_klingelt"]].state and not st[by["sirene"]].state, 8), "  klingelt zur Probe, Ausschalten beendet ihn")
    n = d.mark()
    await web("/test/wake?on=1", b"")
    ok = await wait(d, lambda: st[k["wecker_klingelt"]].state, 8)
    c.button_command(by["wecker_schlummern"])
    ok = ok and await wait(d, lambda: not st[k["wecker_klingelt"]].state and not st[by["sirene"]].state, 8)
    s = json.loads((await web("/status"))[1])
    c.button_command(by["wecker_beenden"])
    await sleep(2.5)
    expect(ok and s["wake"] == 3 and json.loads((await web("/status"))[1])["wake"] == 0 and not d.find("start", since=n), "  mit den Knoepfen in Home Assistant schlummern und beenden")
    # der Taster beendet den Alarm und schaltet das Licht
    S, B = by["sirene"], by["taster"]

    async def press():
        d.do("button", 0)
        await sleep(0.25)
        d.do("button", 1)
    c.switch_command(S, True)
    expect(await wait(d, lambda: st[S].state), "Alarm laeuft")
    await press()
    ok = await wait(d, lambda: not st[S].state, 5)
    await sleep(1)
    expect(ok and B not in st, "ein Druck beendet ihn, Home Assistant sieht nur das")
    c.light_command(L, state=False)
    await wait(d, lambda: not st[L].state)
    await press()
    expect(await wait(d, lambda: B in st, 5) and st[B].event_type == "single" and not st[L].state, "der naechste ist ein normaler Druck")
    x, _ = await web("/config", b"btn_light=1")
    await press()
    expect(x == 200 and await wait(d, lambda: st[L].state, 5), "auf Wunsch schaltet er das Licht")
    # Verbindungen, die einfach weg sind, und falsche Schluessel
    for i in range(3):
        bad = E.APIClient(emu.GW, 6053, None, noise_psk=base64.b64encode(os.urandom(32)).decode())
        try:
            await bad.connect(login=True)
            expect(False, "falscher Schluessel angenommen")
        except E.APIConnectionError:
            pass
        await bad.disconnect(force=True)
    await c.disconnect(force=True)
    c, by, st, svcs = await session(d, key, "wieder verbunden")
    n = d.mark()
    c.button_command(by["neustart"])
    expect(await d.until("start", since=n, sec=15) and await joined(d, n), "Neustart-Knopf, danach wieder im Heimnetz")
    await c.disconnect(force=True)
    c, by, st, svcs = await session(d, key, "der Schluessel gilt auch nach dem Neustart")
    await c.disconnect()
    return d


async def part_zigbee():
    d = await configured()
    expect(await joined(d), "im Heimnetz")
    expect([e[2] for e in d.lines if e[1] == "zigbee"] == ["Neustart"], "startet den Zigbee-Chip einmal")
    key = await set_key()
    ha, by, st, _ = await session(d, key, "")
    seen, z = [], by["zigbee_firmware"]
    ha.subscribe_states(lambda s: seen.append(s.state) if s.key == z and seen[-1:] != [s.state] else None)
    expect(await wait(d, lambda: seen[-1:] == ["26.10.0.9 (up to date)"], 30), f"Zigbee-Firmware in Home Assistant, ohne dass jemand die Weboberflaeche oeffnet: {seen}")
    c, b = await web("/jn5169/net")
    expect(c == 200 and json.loads(b) == {"net": "joined", "ch": 15, "ver": "26.10.0.9 (aktuell)", "dbm": 10, "can": 1, "quiet": 0}, "Zustand des Zigbee-Netzes, Version: " + b.decode())
    p = by["zigbee_sendeleistung"]
    expect(await wait(d, lambda: st[p].state == 10 and not st[p].missing_state, 10), "Sendeleistung in Home Assistant: +10 dBm")
    ha.number_command(p, -5)
    expect(await wait(d, lambda: st[p].state == -5, 10) and [e[2] for e in d.lines if e[1] == "zigbee"] == ["Neustart", "Sendeleistung -5"], "  auf -5 dBm gestellt, der Chip bekommt es einmal")
    c, b = await web("/jn5169/reset", b"")
    await sleep(1)
    c, b = await web("/jn5169/net")
    expect(json.loads(b)["dbm"] == -5 and [e[2] for e in d.lines if e[1] == "zigbee"][-2:] == ["Neustart", "Sendeleistung -5"], "  nach dem Neustart des Chips gleich wieder: " + b.decode())
    net = by["zigbee_netz"]
    expect(await wait(d, lambda: net in st and st[net].state is True, 10), "Sensor Zigbee-Netz: verbunden")
    d.cmd.put(("zigbee-ack", b"03"))
    expect(await wait(d, lambda: st[net].state is False, 90) and d.find("text", "Der Koordinator antwortet dem Router nicht"), "  der Koordinator antwortet dem Router seit drei Fragen nicht: aus, von selbst bemerkt")
    c, b = await web("/jn5169/net")
    expect(json.loads(b)["net"] == "joined" and json.loads(b)["quiet"] == 12, "  auf der Seite seit 12 Minuten: " + b.decode())
    d.cmd.put(("zigbee-ack", b"00"))
    await sleep(1)
    await web("/jn5169/net")
    expect(await wait(d, lambda: st[net].state is True, 10), "  antwortet wieder: an")
    c, b = await web("/jn5169/info", b"")
    expect(c == 200 and b"0x1000b686" in b and b"00158d0001020304" in b, "Zigbee-Chip im Programmiermodus: " + b.decode())
    # am Anfang nie 0xff, das hiesse fuer den nachgebauten Chip: leer
    body = b"\x12" + os.urandom(11999) + b"\xff" * 600 + os.urandom(1000)
    t = clock()
    n = os.path.getsize(d.pcm)
    c, b = await web("/test/siren?tone=alarm&sec=5", b"")
    expect(c == 200, "Sirene an: " + b.decode())
    c, b = await web("/jn5169", b"\x0f\x03\x00\x0b" + body, timeout=90)
    await sleep(max(0, t + 6 - clock()))
    expect(c == 200 and b"geschrieben" in b and b"Router laeuft" in b, f"Zigbee-Firmware geschrieben, waehrend ein Ton spielt ({clock() - t:.1f} s): " + b.decode())
    sec = (os.path.getsize(d.pcm) - n) / 2 / 44100
    expect(4.9 < sec < 6, f"der Ton lief dabei {sec:.2f} s durch")
    f = await d.flash("zigbee-flash")
    expect(bytes(f[:len(body)]) == body and set(f[len(body):]) == {255}, "Inhalt im Zigbee-Chip stimmt")
    expect(not d.find("zigbee", "gestoert"), "keine gestoerte Anfrage")
    expect(await wait(d, lambda: seen[-2:] == ["not recognised", "26.10.0.9 (up to date)"], 30), f"der Sensor folgt dem Flashen: {seen}")
    await ha.disconnect(force=True)
    c, b = await web("/jn5169/net")
    expect(json.loads(b) == {"net": "joined", "ch": 15, "ver": "26.10.0.9 (aktuell)", "dbm": -5, "can": 1, "quiet": 0}, "Router laeuft wieder, mit der eingestellten Sendeleistung")
    # ganz ausschalten: der Chip bleibt im Reset, auch ueber einen Neustart des Gateways
    async def pins():
        return await d.flash("zigbee-pins")
    n = d.mark()
    c, b = await web("/config", b"zb_on=0")
    was, off = await pins(), {"net": "off", "ch": 0, "ver": "ausgeschaltet"}
    c, b = await web("/jn5169/net")
    expect(was == (1, 0) and json.loads(b) == off, f"ausgeschaltet, Boot und Reset {was}: " + b.decode())
    c, b = await web("/jn5169/reset", b"")
    expect(c == 500 and b"ausgeschaltet" in b and await pins() == (1, 0) and not d.find("zigbee", since=n), "  neu starten geht dann nicht: " + b.decode())
    c, b = await web("/reboot", b"")
    await d.until("start", since=n, sec=20)
    expect(await joined(d, n) and await pins() == (1, 0) and not d.find("zigbee", since=n), "  auch nach dem Neustart des Gateways aus")
    ha, by, st, _ = await session(d, key, "")
    k = by["zigbee_chip"]
    expect(await wait(d, lambda: k in st and st[k].state is False and z in st and st[z].state == "off", 10), "  Home Assistant sieht es")
    ha.switch_command(k, True)
    ok = await wait(d, lambda: st[k].state is True and st[z].state == "26.10.0.9 (up to date)" and st[net].state is True, 40)
    expect(ok and await pins() == (1, 1) and [e[2] for e in d.lines[n:] if e[1] == "zigbee"] == ["Neustart", "Sendeleistung -5"], "  aus Home Assistant wieder ein: verbunden, mit der eingestellten Sendeleistung")
    # neu anlernen: der Router vergisst sein Netz selbst, sein Zaehler geht weiter, der Programmiermodus wird nicht gebraucht
    count = lambda b: int(re.search(rb"Rahmenzaehler (\d+)", b)[1])
    was, n = count((await web("/diag"))[1]), d.mark()
    c, b = await web("/jn5169/pair", b"")
    expect(c == 200 and b"sucht jetzt" in b and [e[2] for e in d.lines[n:] if e[1] == "zigbee"] == ["Netz geloescht"], "Kopplung: " + b.decode())
    await sleep(1)
    c, b = await web("/jn5169/net")
    expect(json.loads(b)["net"] == "search" and await wait(d, lambda: st[net].state is False, 10), "  sucht ein Netz: " + b.decode())
    d.cmd.put(("zigbee-net", b"joined 20"))
    await sleep(1)
    c, b = await web("/jn5169/net")
    c2, diag = await web("/diag")
    now = count(diag)
    expect(c2 == 200 and b"\nWarteschlange: hoechstens 2 von 24, 0 mal mehr als 3, 0 verworfen\n" in diag, "  die Diagnose zeigt die Warteschlange des Routers")
    expect(json.loads(b) == {"net": "joined", "ch": 20, "ver": "26.10.0.9 (aktuell)", "dbm": -5, "can": 1, "quiet": 0} and now >= was > 0, f"  neues Netz, Zaehler {was} -> {now}: " + b.decode())
    await ha.disconnect(force=True)
    # bleibt beim Einschalten stumm: das Gateway startet ihn selbst neu
    d.cmd.put(("zigbee-stumm", 2))
    n = d.mark()
    await web("/reboot", b"")
    await d.until("start", since=n, sec=20)
    expect(await joined(d, n), "Gateway neu gestartet, der Zigbee-Chip bleibt stumm")
    c, b = await web("/jn5169/net")
    expect(json.loads(b) == {"net": "none", "ch": 0, "ver": "nicht erkannt", "retry": 1}, "  die Seite sagt es: " + b.decode())
    ok = await wait(d, lambda: d.find("text", "antwortet wieder", since=n), 90)
    c, b = await web("/jn5169/net")
    expect(ok and [e[2] for e in d.lines[n:] if e[1] == "zigbee"] == ["Neustart", "Neustart", "Neustart", "Sendeleistung -5"] and json.loads(b)["net"] == "joined", "  nach zwei Neustarts von selbst verbunden: " + b.decode())
    c, b = await web("/diag")
    expect(b"2 mal neu gestartet, weil keine Antwort kam\n" in b and b"erste Antwort nach " in b, "  steht in der Diagnose")
    c, b = await web("/status")
    expect(c == 200, "Weboberflaeche geht")
    return d


async def part_zigbee_ha():
    """Firmware des Zigbee-Chips von GitHub, aus Home Assistant installiert"""
    sys.path.insert(0, os.path.join(HERE, "../../tests"))
    import github
    import aioesphomeapi as E
    d = await configured()
    expect(await joined(d), "im Heimnetz")
    names(github.NAMES)
    gh = github.GitHub("steigerbalett/dgnwg02lm-firmware").server(emu.PC, 443, ["ec", "-pkeyopt", "ec_paramgen_curve:prime256v1"])
    gh.version = d.newer
    fw = b"\x0f\x03\x00\x0b" + os.urandom(9000) + b"lumi.gw_router.v1" + os.urandom(3000) + b"Version: 26.10.0.10\0" + os.urandom(8000)
    gh.router = github.sign(fw)
    await web("/update/check?what=zigbee", b"")
    PSK = [await set_key()]
    ha, by, st, _ = await session(d, PSK[0], "")
    z, k = by["zigbee_firmware"], by["zigbee_update"]
    expect(await wait(d, lambda: k in st and st[k].latest_version == "26.10.0.10" and st[k].current_version == "26.10.0.9", 40), f"Home Assistant zeigt das Update: {st[k].current_version} -> {st[k].latest_version}")
    expect(await wait(d, lambda: st[by["zigbee_netz"]].state is True and st[by["zigbee_kanal"]].state == 15, 10), "Sensoren: verbunden, Kanal 15")
    gh.cut = 15000
    seen, t = [], clock()
    ha.subscribe_states(lambda s: seen.append(s.progress) if s.key == k and s.in_progress else None)
    ha.update_command(k, E.UpdateCommand.INSTALL)
    expect(await wait(d, lambda: st[k].in_progress), "Installation beginnt")
    ok = await wait(d, lambda: d.find("text", "Verbindung unterbrochen"), 40)
    c, b = await web("/jn5169/net")
    expect(ok and json.loads(b)["net"] == "joined" and not d.find("zigbee", "Programmiermodus"), f"Verbindung reisst beim Laden ab ({clock() - t:.1f} s): der Chip ist unberuehrt, " + b.decode())
    expect(await wait(d, lambda: not st[k].in_progress), "  und Home Assistant sieht das Ende")
    gh.cut = 0
    d.cmd.put(("zigbee-fehler", 12000))
    ha.update_command(k, E.UpdateCommand.INSTALL)
    ok = await wait(d, lambda: d.find("text", "[update] Schreiben bei"), 60)
    expect(ok, f"Schreiben scheitert nach dem Loeschen ({clock() - t:.1f} s)")
    # in der Pause vor dem zweiten Versuch: alle anderen Wege zum Chip sind frei, der Neustart wartet
    c, b = await web("/jn5169/net")
    expect(c == 200 and json.loads(b)["net"] == "none", "der leere Chip antwortet nicht: " + b.decode())
    c, b = await web("/reboot", b"")
    n = d.mark()
    e = await d.until("text", "geschrieben", 60, n)
    expect(e and not d.find("start", since=n), f"zweiter Versuch gelingt von selbst, der gewuenschte Neustart wartet darauf ({clock() - t:.1f} s, Fortschritt bis {max(seen):.0f} %)")
    f = await d.flash("zigbee-flash")
    expect(bytes(f[:len(fw)]) == fw[4:] + b"\xff" * 4 and not d.find("zigbee", "gestoert"), "Inhalt im Zigbee-Chip stimmt")
    expect(await d.until("start", since=n, sec=20) and await joined(d, n), "danach startet das Gateway neu")
    await ha.disconnect(force=True)
    c, b = await web("/jn5169/net")
    expect(json.loads(b) == {"net": "joined", "ch": 15, "ver": "26.10.0.10", "dbm": 10, "can": 1, "quiet": 0}, "Router laeuft: " + b.decode())
    zero = E.APIClient(emu.GW, 6053, None, noise_psk=PSK[0])
    await zero.connect(login=True)
    zero.subscribe_states(lambda s: st.__setitem__(s.key, s))
    st.clear()
    expect(await wait(d, lambda: k in st and z in st and st[k].current_version == st[k].latest_version == st[z].state == "26.10.0.10", 30), f"Home Assistant sieht die neue Version: {st[k].current_version}")
    # die naechste, diesmal ohne Neustart dazwischen
    gh.router = github.sign(fw.replace(b"26.10.0.10", b"26.10.1.0"))
    await web("/update/check?what=zigbee", b"")
    expect(await wait(d, lambda: st[k].latest_version == "26.10.1.0", 20), "naechste Version gefunden")
    n, t = d.mark(), clock()
    zero.update_command(k, E.UpdateCommand.INSTALL)
    expect(await wait(d, lambda: st[k].current_version == "26.10.1.0" and st[z].state == "26.10.1.0" and st[by["zigbee_netz"]].state is True, 60) and not d.find("start", since=n), f"  und installiert, das Gateway laeuft weiter ({clock() - t:.1f} s)")
    await zero.disconnect(force=True)
    return d


async def part_update():
    d = await configured()
    expect(await joined(d), "im Heimnetz, Bank B")
    fw = d.bin["dgw-emu"]
    c, b = await web("/ota", fw[:-1] + b"x", timeout=90)
    expect(c == 400 and not d.find("neustart"), "beschaedigte Datei abgelehnt: " + b.decode())
    n, t = d.mark(), clock()
    c, b = await web("/ota", fw, timeout=90)
    expect(c == 200, f"Update angenommen ({clock() - t:.1f} s): " + b.decode())
    e = await d.until("start", since=n, sec=20)
    expect(e and e[2]["bank"] == "A", f"startet aus der anderen Bank: {e and e[2]}")
    expect(await joined(d, n), "neue Firmware ist im Heimnetz")
    f = await d.flash()
    expect(bytes(f[emu.A_START:emu.A_START + len(fw)]) == fw, "Bank A ist gleich der Datei")
    c, b = await web("/status")
    expect(json.loads(b).get("confirmed") in (0, None), f"noch nicht bestaetigt: {b.decode()[:300]}")
    d.do("fast", True)
    expect(await d.until("text", "bestaetigt", 60, n), "nach einer Minute mit WLAN bestaetigt")
    d.do("fast", False)
    n = d.mark()
    c, b = await web("/rollback", b"", timeout=60)
    e = await d.until("start", since=n, sec=20)
    expect(c == 200 and e and e[2]["bank"] == "B", "Bankwechsel ueber die Weboberflaeche: " + b.decode())
    expect(await joined(d, n), "wieder im Heimnetz")
    return d


def names(which):
    """DNS-Server auf dem PC, kennt nur diese Namen"""
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.bind((emu.PC, 53))

    def run():
        while True:
            q, a = s.recvfrom(600)
            n, i = [], 12
            while q[i]:
                n.append(q[i + 1:i + 1 + q[i]].decode())
                i += 1 + q[i]
            ok = ".".join(n) in which and q[i + 1:i + 3] == b"\0\x01"
            s.sendto(q[:2] + (b"\x81\x80" if ok else b"\x81\x83") + b"\0\x01" + (b"\0\x01" if ok else b"\0\0") + bytes(4) + q[12:i + 5]
                     + (b"\xc0\x0c\0\x01\0\x01\0\0\0\x3c\0\x04" + socket.inet_aton(emu.PC) if ok else b""), a)
    threading.Thread(target=run, daemon=True).start()


async def part_github():
    """Update aus den Releases auf GitHub, mit dem fertigen Code: Namen, https, Weiterleitungen, Unterschrift"""
    sys.path.insert(0, os.path.join(HERE, "../../tests"))
    import github
    from cryptography.hazmat.primitives.asymmetric import ec
    d = await configured()
    expect(await joined(d), "im Heimnetz, Bank B")
    names(github.NAMES)
    gh = github.GitHub("steigerbalett/dgnwg02lm-firmware").server(emu.PC, 443, ["ec", "-pkeyopt", "ec_paramgen_curve:prime256v1"])
    slow = []

    async def result(text, sec=40, what=0):
        t = clock()
        while clock() - t < sec:
            t1 = clock()
            u = json.loads((await web("/status", timeout=100))[1])
            slow.append(clock() - t1)
            if text in u["upd"][what]["msg"] and u["upd"][what]["pct"] < 0:
                return u
            await sleep(0.3)
        expect(False, f"{text}: {u['upd'][what]}")
        return u
    gh.version = d.newer
    c, b = await web("/update/check", b"")
    u = await result(d.newer)
    expect(c == 200 and u["upd"][0]["new"] and u["notes"].endswith("/releases/tag/v" + d.newer), f"neue Version gefunden: {u['notes']}")
    fw = d.bin["neuer"]
    gh.data = github.sign(fw, ec.generate_private_key(ec.SECP256R1()))
    n, t = d.mark(), clock()
    c, b = await web("/update/install", b"")
    u = await result("Unterschrift der Firmware ist falsch", 150)
    f = await d.flash()
    expect(c == 200 and not d.find("neustart", since=n) and f[emu.A_START:emu.A_START + 200] == b"\xff" * 200 and f[emu.A_START + 200:emu.A_START + 9000] == fw[200:9000], f"mit fremdem Schluessel unterschrieben: {u['upd'][0]['msg']} ({clock() - t:.1f} s), aus Bank A kann nichts starten")
    # der Emulator schreibt 10 bis 20 Mal langsamer als der Chip, die Pausen in ota.c sind aber gleich lang
    expect(len(slow) > 4, f"  die Weboberflaeche antwortet waehrenddessen, laengstens nach {max(slow):.1f} s ({len(slow)} Mal gefragt)")
    c, b = await web("/rollback", b"", timeout=60)
    expect(c != 200, "  auch nicht von Hand: " + b.decode())
    # der Zigbee-Chip aus demselben Release, mit einer Datei so gross wie die echte
    zb = b"\x0f\x03\x00\x0b" + os.urandom(90000) + b"lumi.gw_router.v1" + os.urandom(60000) + b"Version: 26.10.0.10\0" + os.urandom(5000)
    gh.router = github.sign(zb, ec.generate_private_key(ec.SECP256R1()))
    await web("/update/check?what=zigbee", b"")
    u = await result("26.10.0.10", what=1)
    expect(u["upd"][1]["new"], "neue Zigbee-Firmware gefunden: " + u["upd"][1]["msg"])
    n = d.mark()
    await web("/update/install?what=zigbee", b"")
    u = await result("Unterschrift der Firmware ist falsch", 100, 1)
    expect(not d.find("zigbee", "Programmiermodus"), "  mit fremdem Schluessel unterschrieben: der Chip bleibt unberuehrt")
    gh.router = github.sign(zb)
    t = clock()
    await web("/update/install?what=zigbee", b"")
    u = await result("geschrieben", 200, 1)
    f = await d.flash("zigbee-flash")
    expect(bytes(f[:len(zb)]) == zb[4:] + b"\xff" * 4, f"  richtige Unterschrift: {u['upd'][1]['msg']} ({clock() - t:.1f} s), die Unterschrift selbst kommt nicht in den Chip")
    c, b = await web("/jn5169/net")
    expect(json.loads(b) == {"net": "joined", "ch": 15, "ver": "26.10.0.10", "dbm": 10, "can": 1, "quiet": 0} and not d.find("start", since=n), "  Router laeuft, das Gateway auch: " + b.decode())
    low = [min(e[2]["heap"]) if isinstance(e[2]["heap"], (list, tuple)) else e[2]["heap"] for e in d.lines[n:] if e[1] == "stand" and e[2]["heap"]]
    print("      freier Speicher dabei mindestens", min(low) if low else "?")
    gh.data = github.sign(fw)
    n, t = d.mark(), clock()
    c, b = await web("/update/install", b"")
    e = await d.until("start", since=n, sec=150)
    expect(c == 200 and e and e[2]["bank"] == "A", f"richtige Unterschrift: startet aus Bank A ({clock() - t:.1f} s)")
    expect(await joined(d, n), "im Heimnetz")
    f = await d.flash()
    expect(bytes(f[emu.A_START:emu.A_START + len(gh.data)]) == gh.data and d.find("text", "Firmware " + d.newer, n), f"  mit Version {d.newer}")
    return d


class Broker:
    """so viel MQTT-Server, wie das Gateway braucht"""
    def __init__(self):
        self.got, self.subs, self.to = {}, [], None
        s = socket.create_server((emu.PC, 1883))
        threading.Thread(target=lambda: [self.serve(s.accept()[0]) for _ in range(9)], daemon=True).start()

    def serve(self, c):
        f = c.makefile("rb")
        while k := f.read(1):
            n = sh = 0
            while (b := f.read(1)[0]) & 128:
                n, sh = n | (b & 127) << sh, sh + 7
            p = f.read(n | b << sh)
            if k[0] >> 4 == 1:
                self.will = b"offline" in p
                c.sendall(b"\x20\x02\0\0")
                self.to = c
            elif k[0] >> 4 == 3:
                t = 2 + struct.unpack(">H", p[:2])[0]
                self.got[p[2:t].decode()] = p[t:].decode()
            elif k[0] >> 4 == 8:
                i = 2
                while i < len(p):
                    t = i + 2 + struct.unpack(">H", p[i:i + 2])[0]
                    self.subs.append(p[i + 2:t].decode())
                    i = t + 1
                c.sendall(bytes((0x90, 2 + len(self.subs))) + p[:2] + bytes(len(self.subs)))
            elif k[0] >> 4 == 12:
                c.sendall(b"\xd0\0")

    def send(self, topic, text):
        p = struct.pack(">H", len(topic)) + topic.encode() + text.encode()
        self.to.sendall(bytes((0x30, len(p))) + p)


def time_server(at):
    """Zeitserver auf dem PC: bei der ersten Frage ist es at"""
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.bind((emu.PC, 123))
    asked = []

    def run():
        while True:
            q, a = s.recvfrom(100)
            asked.append(clock())
            now = at + clock() - asked[0]
            s.sendto(b"\x24\x02\0\0" + bytes(36) + struct.pack(">II", int(now) + 2208988800, int(now % 1 * 2**32)), a)
    threading.Thread(target=run, daemon=True).start()
    return asked


async def part_wecker():
    """Der Wecker ueber MQTT, die Uhrzeit kommt vom Zeitserver: Mittwoch, 8. Juli 2026, kurz vor 7 Uhr Sommerzeit"""
    d = await configured()
    expect(await joined(d), "im Heimnetz")
    names({"zeit.lan"})
    broker, asked = Broker(), time_server(datetime.datetime(2026, 7, 8, 4, 59, 35, tzinfo=datetime.timezone.utc).timestamp())
    n = d.mark()
    c, b = await web("/config", f"ha_direct=0&mqtt_host={emu.PC}&ntp=zeit.lan&wk_on=1&wk_time=420&wk_days=8&wk_light=1&wk_vol=100&wk_tone=alarm".encode())
    expect(c == 200 and await d.until("start", since=n, sec=15) and await joined(d, n), "umgestellt auf MQTT, Neustart")
    status = lambda: broker.got.get("dgw/a1b2c3/wake", "{}")
    red = lambda since: [e[2][1] for e in d.lines[since:] if e[1] == "pwm" and e[2][0] == 3]
    expect(await wait(d, lambda: "ringing" in status(), 20), f"Wecker im MQTT-Server: {status()}")
    conf = {t: json.loads(p) for t, p in broker.got.items() if t.endswith("/config") and p}
    expect(sum("/wake_" in t for t in conf) == 10 and "dgw/a1b2c3/wake/+" in broker.subs and broker.will, f"{len(conf)} Entitaeten, {len(broker.subs)} Themen bestellt")
    for _ in range(20):
        s = json.loads((await web("/status"))[1])
        if "time" in s:
            break
        await sleep(0.5)
    expect(asked and s.get("time", "").startswith("2026-07-08 06:59") and s.get("next") == "2026-07-08 07:00", f"Uhrzeit vom Zeitserver: {s.get('time')}, naechster Wecker {s.get('next')}")
    m = d.mark()
    await sleep(6)      # etwa alle 1,3 s eine Stufe
    up = red(m)
    a, pcm = d.mark(), os.path.getsize(d.pcm)
    expect(await wait(d, lambda: json.loads(status())["ringing"] == "ON", 40), "klingelt")
    off = clock() - asked[0] - 25
    await wait(d, lambda: red(m)[-1] == 32000, 2)       # die Meldung kommt kurz vor der letzten Stufe
    r = red(m)
    expect(-1 < off < 6 and len(up) > 2 and all(x <= y for x, y in zip(r, r[1:])) and r[-1] == 32000, f"  um 7 Uhr ({off:+.1f} s), vorher wird der Ring in {len(r)} Schritten hell, {len(up)} davon in 6 s: {r}")
    await sleep(6)
    with open(d.pcm, "rb") as f:
        f.seek(pcm)
        b = f.read()
    v = struct.unpack(f"<{len(b) // 2}h", b[:len(b) & ~1])
    v = v[next(i for i, x in enumerate(v) if x):]
    top = [max(map(abs, v[i:i + 22050])) for i in range(0, len(v) - 22050, 22050)]
    expect(len(top) > 3 and 900 < top[0] < 1150 and all(x < y for x, y in zip(top, top[1:])), f"  der Ton wird lauter: {top}")
    d.do("button", 0)
    await sleep(0.25)
    d.do("button", 1)
    expect(await wait(d, lambda: json.loads(status())["ringing"] == "OFF", 8) and "dgw/a1b2c3/button" not in broker.got, "  die Taste beendet ihn")
    await sleep(0.5)
    s = json.loads((await web("/status"))[1])
    expect(s["next"] == "2026-07-15 07:00" and not s["wake"] and not s["siren"] and red(m)[-1] == 0, f"  Ring aus, naechster Termin {s['next']}")
    for k, v in (("time", "05:45:00"), ("days", "T\u00e4glich"), ("tone", "Gong"), ("volume", "35"), ("light", "0"), ("snooze", "9")):
        broker.send("dgw/a1b2c3/wake/" + k, v)
    want = {"on": "ON", "time": "05:45:00", "days": "Daily", "ringing": "OFF", "tone": "Gong", "volume": 35, "light": 0, "snooze": 9}
    expect(await wait(d, lambda: json.loads(status()) == want, 10), f"  aus Home Assistant neu gestellt: {status()}")
    await web("/test/wake?on=1", b"")
    ok = await wait(d, lambda: json.loads(status())["ringing"] == "ON", 8)
    broker.send("dgw/a1b2c3/wake/snooze_now", "PRESS")
    ok = ok and await wait(d, lambda: json.loads(status())["ringing"] == "OFF", 8)
    s = json.loads((await web("/status"))[1])
    broker.send("dgw/a1b2c3/wake/stop", "PRESS")
    await sleep(2.5)
    expect(ok and s["wake"] == 3 and json.loads((await web("/status"))[1])["wake"] == 0 and json.loads(status()) == want, "  schlummern und beenden aus Home Assistant")
    busy, n, end = [True], 0, clock() + 6

    def flood():        # ein Thread liest von der Verbindung, waehrend der des Webservers darauf sendet
        while busy:
            broker.send("dgw/a1b2c3/cmd", "nichts")
            time.sleep(0.003)
    th = threading.Thread(target=flood, daemon=True)
    th.start()
    while clock() < end and not d.crashes():
        n += 1
        await web(f"/test/led?r=255&bri={n % 200 + 1}", b"")
    busy.clear()
    th.join()
    expect(n > 20 and await wait(d, lambda: json.loads(broker.got["dgw/a1b2c3/light/state"])["brightness"] == n % 200 + 1, 5), f"  {n}-mal gesendet, waehrend viele Nachrichten kommen")
    await web("/test/led?on=0", b"")
    for name, sec in (("dog", 4), ("rooster", 5)):
        pcm = os.path.getsize(d.pcm)
        broker.send("dgw/a1b2c3/siren/set", json.dumps({"state": "ON", "tone": name, "volume_level": 0.5}))
        await sleep(sec)
        with open(d.pcm, "rb") as f:
            f.seek(pcm)
            b = f.read()
        v = struct.unpack(f"<{len(b) // 2}h", b[:len(b) & ~1])
        a = next((i for i, x in enumerate(v) if x), 0)      # die ersten Werte der Aufnahme sind fast 0
        want = recording(name)
        near = max(like(want, v[i::4]) for i in range(max(0, a - 40), a + 8))
        expect(near > 0.98, f"  Ton {name}: gleicht der Aufnahme zu {near * 100:.1f} %")
    n = d.mark()
    await web("/reboot", b"")
    expect(await d.until("start", since=n, sec=15) and await joined(d, n), "Neustart")
    s = json.loads((await web("/status"))[1])
    expect((s["cfg"]["wk_time"], s["cfg"]["wk_days"], s["cfg"]["wk_tone"], s["cfg"]["wk_snooze"]) == (345, 127, "gong", 9), "  der Wecker ist noch gestellt")
    return d


async def large(d, bank, start):
    """700 KB einspielen und daraus starten. Hinten steht Zufall, damit die Datei den ganzen Platz braucht."""
    fw = d.bin["dgw-emu"]
    big = fw + os.urandom(700000 - len(fw))
    n, t = d.mark(), clock()
    c, b = await web("/ota", big, timeout=100)
    expect(c == 200, f"700 KB fuer Bank {bank} angenommen ({clock() - t:.1f} s): " + b.decode())
    e = await d.until("start", since=n, sec=20)
    expect(e and e[2]["bank"] == bank, f"startet daraus: {e and e[2]}")
    expect(await joined(d, n), "im Heimnetz, die WLAN-Firmware wurde gefunden")
    f = await d.flash()
    expect(emu.bank_size(f) == 0x100000 and f[start:start + len(big)] == big, "Baenke gross, Inhalt gleich der Datei")
    return f


async def part_gross_b():
    """dasselbe, wenn die Baenke schon gross sind: in Bank B, ohne die laufende Bank A anzufassen"""
    d = await configured(big=True)
    expect(await joined(d), "im Heimnetz, Bank A")
    old = (await d.flash())[emu.A_START:0x10A000]
    f = await large(d, "B", emu.B_START)
    expect(f[emu.A_START:0x10A000] == old, "Bank A unveraendert, sie bleibt der Rueckfall")
    return d


async def part_gross():
    """Firmware ueber 600 KB: Die laufende vergroessert dafuer zuerst die Baenke (app/src/layout.c)"""
    d = await configured()
    expect(await joined(d), "im Heimnetz, Bank B")
    pcm = bytes(i * 7 & 255 for i in range(20000))
    for name in ("Erster", "Zweiter"):
        c, b = await web("/tone?name=" + name, pcm)
        expect(c == 200, f"eigener Ton {name}: " + b.decode())
    f = await d.flash()
    expect(emu.bank_size(f) == emu.BANK and f[0x200000:0x200004] == b"DGW1", "Baenke noch klein, der erste Ton liegt im ersten Platz")
    f = await large(d, "A", emu.A_START)
    expect(all(x == 255 for x in f[0x10A000:0x16A000]), "Partition wififw nicht angefasst")
    c, b = await web("/tones")
    own = json.loads(b)
    expect(own["slots"] == 7 and sorted(t["name"] for t in own["own"]) == ["Erster", "Zweiter"], f"beide Toene sind noch da: {own['own']}")
    expect(sum(f[a + 0x1000:a + 0x1000 + len(pcm)] == pcm for a in range(0x3C0000, 0x1000000, 0x1C0000)) == 2, "  mit richtigem Inhalt")
    c, b = await web("/ota", b"MRVL", head=[("Content-Length", 0x100001)], timeout=20)
    expect(c == 400 and b"max 1048576" in b, "zu grosse Datei abgelehnt: " + b.decode())
    return d


async def part_rueckfall():
    # eine Firmware, die nie ins WLAN kommt: nach 10 Minuten zurueck
    d = await configured()
    expect(await joined(d), "im Heimnetz, Bank B")
    n = d.mark()
    c, b = await web("/ota", d.bin["dgw-emu"], timeout=90)
    d.do("wlans", {})
    e = await d.until("start", since=n, sec=20)
    expect(c == 200 and e and e[2]["bank"] == "A", "Update in Bank A, das WLAN ist weg")
    d.do("fast", True)
    n = d.mark()
    e = await d.until("start", since=n, sec=170)
    expect(e and e[2]["bank"] == "B", f"ohne WLAN nach 10 Minuten zurueck in Bank B ({e and d.find('stand', since=n) and ''})")
    d.do("fast", False)
    d.do("wlans", {NET: KEY})
    expect(await joined(d, n, 40), "die alte Firmware ist wieder im Heimnetz")
    c, b = await web("/log")
    b = b.decode()
    starts = [i for i in range(len(b)) if b.startswith("DGNWG02LM Firmware", i)]
    old = b[:starts[-1]] if starts else ""
    expect(c == 200 and "[wlan] verbinde" in old and "Rueckfall" in old,
           "/log zeigt noch, was die andere Firmware zuletzt ausgegeben hat: " + repr(old[-300:]))
    expect("with *" in b and NET not in b and KEY not in b, "Name und Passwort des WLAN stehen nicht darin")
    # eine, die viermal nacheinander nicht fertig startet
    await sleep(1)
    n = d.mark()
    c, b = await web("/ota", d.bin["dgw-emu"], timeout=90)
    e = await d.until("start", since=n, sec=20)
    expect(c == 200 and e and e[2]["bank"] == "A", "noch ein Update in Bank A")
    d.do("wlans", {})
    banks = []
    for i in range(5):
        n, t = d.mark(), clock()
        # erst abstuerzen lassen, wenn der Start gezaehlt ist, sonst trifft es auf einem langsamen Rechner den Rueckfall selbst
        while clock() - t < 15 and not d.find("start", since=n) and not d.find("text", "[wlan] Firmware bei", n):
            await sleep(0.1)
        e = d.find("start", since=n)
        if not e:
            d.do("reset", "Test")
            e = await d.until("start", since=n, sec=15)
        banks.append(e[2]["bank"])
        if banks[-1] == "B":
            break
    expect(banks[-1] == "B" and 3 <= len(banks) <= 4, f"viermal abgestuerzt: zurueck in Bank B ({' '.join(banks)})")
    d.do("wlans", {NET: KEY})
    return d


async def part_wlan():
    d = await configured()
    expect(await joined(d), "im Heimnetz")
    n = d.mark()
    d.do("event", 3)
    expect(await d.until("text", "WLAN-Verbindung verloren", 10, n), "WLAN weg")
    e = await joined(d, n, 30)
    expect(e, "verbindet sich wieder")
    c, b = await web("/status")
    expect(c == 200, "Weboberflaeche geht")
    # Router ohne DHCP-Server
    n = d.mark()
    d.do("dhcp", {"on": False})
    d.do("event", 3)
    expect(await d.until("dhcp", "suchen", 30, n), "fragt nach einer Adresse")
    d.do("fast", True)
    expect(await d.until("text", "getrennt, Grund", 60, n), "keine Adresse: versucht es neu")
    n = d.mark()
    d.do("dhcp", {"on": True, "lease": 120})
    expect(await joined(d, n, 40), "Adresse da, sobald der Router antwortet")
    n = d.mark()
    k = await d.until("dhcp", "anfordern", 60, n)
    expect(k, "erneuert die Adresse vor dem Ablauf")
    d.do("fast", False)
    await sleep(1)
    c, b = await web("/status")
    expect(c == 200, "Weboberflaeche geht weiter")
    n = d.mark()
    c, b = await web("/wlan", b"", timeout=30)
    return d


async def part_dauer():
    """viele Runden, die Uhr laeuft dabei ueber (nach 49,7 Tagen): der Speicher darf nicht weniger werden"""
    import aioesphomeapi as E
    d = await configured(first=[("ticks", 2 ** 32 - 25000)])
    expect(await joined(d), "im Heimnetz")
    key = await set_key()
    T.server(8196, ["ec", "-pkeyopt", "ec_paramgen_curve:prime256v1"])
    heap, rounds = [], int(os.environ.get("DGW_RUNDEN", 10))
    for i in range(rounds):
        c, by, st, svcs = await session(d, key, "")
        L, M = by["licht"], by["lautsprecher"]
        c.light_command(L, state=True, rgb=(i % 2, 1.0, 0.0), effect="Rainbow" if i % 3 else "Pulse")
        n, t = os.path.getsize(d.pcm), clock()
        c.media_player_command(M, media_url=f"https://{emu.PC}:8196/", announcement=True)
        ok = await wait(d, lambda: os.path.getsize(d.pcm) - n > 150000, 30)
        ok = ok and await wait(d, lambda: int(st[M].state) == 1, 10)
        for path in ("/", "/status", "/diag", "/jn5169/net", "/gibtsnicht"):
            a, b = await web(path)
            ok = ok and a == (404 if "nicht" in path else 200) and len(b) > 10
        bad = E.APIClient(emu.GW, 6053, None, noise_psk=base64.b64encode(os.urandom(32)).decode())
        try:
            await bad.connect(login=True)
            ok = False
        except E.APIConnectionError:
            pass
        await bad.disconnect(force=True)
        s = socket.create_connection((emu.GW, 80))      # haengt und verschwindet
        s.sendall(b"POST /ota HTTP/1.1\r\nX-DGW: 1\r\nContent-Length: 400000\r\n\r\n" + b"MRVL" * 99)
        s.close()
        await c.disconnect(force=i % 2 > 0)
        if i % 4 == 3:
            n = d.mark()
            d.do("event", 3)
            ok = ok and await joined(d, n, 30)
        await sleep(2.2)
        e = [e[2] for e in d.lines if e[1] == "stand"][-1]
        heap.append(e["heap"][0])
        expect(ok, f"Runde {i + 1} ({clock() - t:.1f} s): {heap[-1]} Bytes frei, Uhr {e['ticks']}")
    expect([e[2] for e in d.lines if e[1] == "stand"][-1]["ticks"] < 2 ** 31, "die Uhr ist uebergelaufen")
    half = len(heap) // 2
    expect(max(heap[half:]) >= max(heap[1:half]) - 200, f"der freie Speicher bleibt gleich: {heap}")
    return d


async def part_initial():
    d = Dev("dgw-initial-emu")
    n = await setup_like_a_phone(d)
    expect(await d.until("start", since=n, sec=20) and await joined(d, n), "nach der Einrichtung im Heimnetz")
    c, b = await web("/")
    expect(c == 200 and b"Initial-Version" in b, f"Weboberflaeche ({len(b)} Bytes)")
    fw = d.bin["dgw-emu"]
    c, b = await web("/ota", fw[:-1] + b"x", timeout=90)
    expect(c == 400, "beschaedigte Datei abgelehnt: " + b.decode())
    n, t = d.mark(), clock()
    c, b = await web("/ota", fw, timeout=90)
    e = await d.until("start", since=n, sec=20)
    expect(c == 200 and e and e[2]["bank"] == "A" and "initial" not in e[2]["version"], f"normale Firmware eingespielt ({clock() - t:.1f} s)")
    expect(await joined(d, n), "sie uebernimmt das WLAN")
    return d


async def limited(part, sec):
    t, end = asyncio.ensure_future(part), clock() + sec
    while not t.done():
        await asyncio.wait({t}, timeout=1)
        if not t.done() and clock() > end:
            t.cancel()
            raise TimeoutError(f"nach {sec} s nicht fertig")
    return t.result()


async def main():
    d = None
    try:
        d = await limited(globals()["part_" + PART](), 280)
    except Exception as e:
        import traceback
        traceback.print_exc()
        expect(False, f"{type(e).__name__}: {e}")
        if not DEVS:        # kein Geraet, zum Beispiel fehlen die Einstellungen aus dem Teil einrichten
            print("FEHLER", flush=True)
            os._exit(1)
    d = DEVS[-1]
    s = next((e[2] for e in reversed(d.lines) if e[1] == "stand"), None)
    if s:
        for k, (a, b) in sorted(s["stapel"].items()):
            expect(a <= b * 0.85, f"Stapel {k}: {a} von {b} Bytes")
        expect(s["heap"][1] > 40000, f"freier Speicher: {s['heap'][0]}, am wenigsten {s['heap'][1]} Bytes")
    expect(not d.crashes(), "kein Absturz" + "".join("\n      " + str(x) for x in d.crashes()[:4]))
    if os.environ.get("DGW_LOG"):
        open(os.environ["DGW_LOG"], "w").write("".join(f"{e[0] - T0:7.2f} {e[1]}: {str(e[2])[:300]}\n" for e in d.lines if e[1] not in ("flash", "zigbee-flash")))
    if FAILS:
        print("\n".join(f"      {e[0] - T0:7.2f} {e[1]}: {str(e[2])[:300]}" for e in d.lines if e[1] not in ("pwm", "stand", "flash", "zigbee-flash", "dhcp-antwort"))[-6000:], flush=True)
    print("FEHLER" if FAILS else f"ALLES OK: {PART} ({time.time() - T0:.0f} s, die Uhr stand {d.lost.value:.0f} s)", flush=True)
    d.p.kill()
    os._exit(bool(FAILS))

_init = Dev.__init__


def init(self, *a, **k):
    DEVS.append(self)
    _init(self, *a, **k)


Dev.__init__ = init

if __name__ == "__main__":
    asyncio.run(main())
