"""Die Skripte tools/swd_*.py gegen ein nachgebautes OpenOCD samt Chip (fake_openocd.py).

Aufruf: test_swd.py <dgw.bin> <dgw-initial.bin> [<gateway-sicherung.bin>]     (pip install unicorn)
TEIL=klein oder TEIL=gross prueft nur eine Groesse der Baenke.
Ohne die Sicherung eines echten Gateways steht statt des Bootloaders Zufall im Flash."""
import hashlib, os, random, re, shutil, signal, struct, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
TOOLS = os.path.join(HERE, "../../tools")
sys.path[:0] = [TOOLS, os.path.join(HERE, "../../mw320/tests")]
import emu
import swd_basis
import swd_umschalten as u

FAKE = open(os.path.join(HERE, "fake_openocd.py")).read()
full, initial = (open(p, "rb").read() for p in sys.argv[1:3])
real = open(sys.argv[3], "rb").read() if len(sys.argv) > 3 else None
VERSION = re.search(rb"DGNWG02LM Firmware (\d+\.\d+\.\d+(-\w+)?)", full)[1].decode()
A, B = 0xA000, 0x16A000
END = 0x280000                  # hinter Bank B, auch wenn sie gross ist
BACKUP = "sector0-vor-flashen.bin"
OWN = {"openocd", "flash", "fail", "log", "__pycache__"}


def expect(ok, text, r=None):
    print("ok:  " if ok else "FEHLER:", text)
    if not ok:
        print(r.stdout + r.stderr if r else "")
        sys.exit(1)


def renamed(fw, version):
    """dieselbe Firmware mit einer anderen Versionsnummer gleicher Laenge, die Pruefsummen stimmen"""
    fw = bytearray(fw.replace(b"DGNWG02LM Firmware " + VERSION.encode(), b"DGNWG02LM Firmware " + version.encode()))
    for i in range(struct.unpack_from("<I", fw, 12)[0]):
        off, ln = struct.unpack_from("<II", fw, 24 + 20 * i)
        struct.pack_into("<I", fw, 36 + 20 * i, swd_basis.crc32(fw[off:off + ln]))
    return bytes(fw)


def device(in_a, in_b, start, big):
    f = bytearray(emu.new_flash(in_b, in_a)[:END])
    if big:
        f = bytearray(emu.new_flash(in_a, big=True)[:END])
        f[B:B + len(in_b)] = in_b
    rnd = random.Random(1)
    f[0:0x4000] = real[0:0x4000] if real else rnd.randbytes(0x4000)
    f[0x6000:0xA000] = rnd.randbytes(0x4000)
    f[0x160000:0x16A000] = f[0x160000:0x16A000] if big else rnd.randbytes(0xA000)
    return u.with_bank(bytes(f[:0x10000]), start) + bytes(f[0x10000:])


class Pc:
    """ein Ordner mit den Skripten"""

    def __init__(self, files=(), boot=None):
        self.t = tempfile.mkdtemp()
        for n in ("swd_basis.py", "swd_umschalten.py", "swd_flashen.py", "swd_sichern.py"):
            s = open(os.path.join(TOOLS, n), encoding="utf-8").read()
            if n == "swd_basis.py" and boot:
                old = swd_basis.BOOT2[2]
                assert s.count(old) == 1
                s = s.replace(old, hashlib.sha256(boot[swd_basis.BOOT2[0]:swd_basis.BOOT2[1]]).hexdigest())
            if n == "swd_umschalten.py":    # diese Dateien sind eine fertige Fassung
                for fw, v in ((full, VERSION), (initial, VERSION + " initial")):
                    segs = [struct.unpack_from("<II", fw, 24 + 20 * i) for i in range(struct.unpack_from("<I", fw, 12)[0])]
                    end = max(a + b for a, b in segs)
                    key = hashlib.sha256(fw[:u.HEAD] + fw[end - u.TAIL:end]).hexdigest()
                    s = re.sub(rf'    "{key}".*\n', "", s).replace("KNOWN = {", f'KNOWN = {{"{key}": ("{v}", {end}),', 1)
            self.write(n, s.encode())
        for n, d in files:
            self.write(n, d)
        self.write("openocd", ("#!" + sys.executable + "\n" + FAKE).encode())
        os.chmod(self.t + "/openocd", 0o755)

    def write(self, name, data):
        with open(os.path.join(self.t, name), "wb") as f:
            f.write(data)

    def read(self, name):
        with open(os.path.join(self.t, name), "rb") as f:
            return f.read()

    def rest(self):
        return {n for n in os.listdir(self.t) if n not in OWN and not n.startswith("swd_")}

    def run(self, script, flash, *a, speed="1", fail=False, stop=""):
        """(Ergebnis, Flash danach, Bytes je Art)"""
        self.write("flash", flash), self.write("log", b"")
        if fail:
            self.write("fail", b"")
        env = dict(os.environ, OPENOCD=self.t + "/openocd", FLASH=self.t + "/flash", FAILFILE=self.t + "/fail", LOG=self.t + "/log", SPEED=speed, ABBRUCH=stop)
        # swd.sh startet die Tests im Hintergrund, dort ist Strg+C abgeschaltet und wuerde vererbt
        r = subprocess.run([sys.executable, f"{self.t}/{script}.py", *a], env=env, capture_output=True, text=True,
                           preexec_fn=lambda: signal.signal(signal.SIGINT, signal.SIG_DFL))
        n = {"langsam": 0, "schnell": 0, "schreiben": 0}
        for l in self.read("log").decode().splitlines():
            n[l.split()[0]] += int(l.split()[2])
        return r, self.read("flash"), n


starts = lambda f: max(u.banks(u.tables(f)[2]).items(), key=lambda x: x[1][1])[0]
changed = lambda x, y: [i for i in range(0, len(x), 0x1000) if x[i:i + 0x1000] != y[i:i + 0x1000]]
OLD = renamed(full, "0.4.0") if len(VERSION) == 5 else None
OLD = OLD or renamed(full, "0.4.0" + "-" + "x" * (len(VERSION) - 6))
OLD_V = re.search(rb"DGNWG02LM Firmware (\d+\.\d+\.\d+(-\w+)?)", OLD)[1].decode()
BOOT = None if real else device(full, full, A, False)[:0x4000]

for big in (False, True) if not os.environ.get("TEIL") else (os.environ["TEIL"] == "gross",):
    size = 0x100000 if big else 0x96000
    print(f"--- Baenke mit {size // 1024} KB, " + ("Bootloader des Geraets" if real else "Zufall als Bootloader"))
    # ---- flashen
    pc = Pc([(f"dgw-initial-{VERSION.split('-')[0]}.bin", initial), ("dgw-mini-0.0.9.bin", b"alt"), (f"dgw-{VERSION}.bin", full)], BOOT)
    for name, x in (("Bank A startet", device(OLD, b"", A, big)), ("beschaedigte Firmware in Bank B startet", device(OLD, OLD[:200000], B, big))):
        for speed in ("1", "0", "falsch", "spaeter"):
            r, y, n = pc.run("swd_flashen", x, speed=speed)
            expect(r.returncode == 0 and starts(y) == B and y[B:B + len(initial)] == initial and VERSION + " initial" in r.stdout,
                   f"flashen, {name}, schnelles Lesen '{speed}': langsam {n['langsam'] // 1024}, schnell {n['schnell'] // 1024}, geschrieben {n['schreiben'] // 1024} KB", r)
            diff = changed(x, y)
            expect(all(B <= i < B + size or i in u.SLOTS for i in diff) and sum(i in u.SLOTS for i in diff) == (starts(x) == A) and (speed == "1") == (n["langsam"] < 1000),
                   "  sonst nichts geaendert (WLAN-Daten, Bootloader, Bank A)", r)
        r, y, n = pc.run("swd_flashen", x, fail=True)
        expect(r.returncode == 0 and "Versuch 2" in r.stdout and y[B:B + len(initial)] == initial, "  Schreibfehler bemerkt und wiederholt", r)
        r, y, n = pc.run("swd_flashen", x, f"dgw-{VERSION}.bin")
        expect(r.returncode == 0 and y[B:B + len(full)] == full and starts(y) == B, "  normale Firmware", r)
    x = device(OLD, b"", A, big)
    r, y, n = pc.run("swd_flashen", x, stop="0x160000")
    expect(r.returncode == 1 and starts(y) == A and y[:0x160000] == x[:0x160000] and "einfach neu starten" in r.stdout, "Strg+C beim Schreiben von Bank B: Bank A startet weiter", r)
    r, y, n = pc.run("swd_flashen", y)
    expect(r.returncode == 0 and starts(y) == B and y[B:B + len(initial)] == initial, "  zweiter Anlauf klappt", r)
    r, y, n = pc.run("swd_flashen", x, stop="0x0")
    expect(r.returncode == 1 and y[:0x10000] == b"\xff" * 0x10000 and "reparieren " + BACKUP in r.stdout and "neu starten" not in r.stdout, "Strg+C beim Block mit dem Bootloader: Hinweis auf reparieren", r)
    r, y, n = pc.run("swd_umschalten", y, "reparieren", BACKUP)
    expect(r.returncode == 0 and y[:0x10000] == x[:0x10000], "  repariert", r)
    k = b"\x55" + x[1:]
    r, y, n = pc.run("swd_flashen", k)
    expect(r.returncode == 1 and y == k, "fremder Bootloader: abgelehnt", r)
    r, y, n = pc.run("swd_flashen", k, "--anderer-bootloader")
    expect(r.returncode == 0 and starts(y) == B and y[:0x4000] == k[:0x4000], "fremder Bootloader mit Schalter: geschrieben, Bootloader bleibt", r)
    r, y, n = pc.run("swd_flashen", b"\xff" * 0x10000 + x[0x10000:], "--anderer-bootloader")
    expect(r.returncode == 1 and not n["schreiben"], "leer gelesen, auch mit Schalter: abgelehnt", r)
    for bad, text in ((full[:-1] + b"x", "beschaedigt"), (b"MZ" + bytes(9000), "keine Marvell"), (full + bytes(0x100001 - len(full)), "Groesse")):
        pc.write("x.bin", bad)
        r, y, n = pc.run("swd_flashen", x, "x.bin")
        expect(r.returncode == 1 and y == x and text in r.stdout, "abgelehnt: " + r.stdout.strip().splitlines()[-1], r)
    pc.write("x.bin", full + b"\xff" * (700000 - len(full)))
    r, y, n = pc.run("swd_flashen", x, "x.bin")
    expect((r.returncode == 0 and starts(y) == B and y[B:B + 700000] == pc.read("x.bin")) if big else (r.returncode == 1 and y == x and "Initial-Version" in r.stdout),
           "700 KB: " + ("geschrieben" if big else "abgelehnt, zuerst die Initial-Version"), r)
    expect(pc.rest() == {f"dgw-initial-{VERSION.split('-')[0]}.bin", "dgw-mini-0.0.9.bin", f"dgw-{VERSION}.bin", "x.bin", BACKUP}, "keine Reste im Ordner", r)
    # ---- umschalten
    for bad, good in ((A, B), (B, A)):
        x = device(*((OLD, full) if good == B else (full, OLD)), bad, big)
        for _ in range(3):      # die Updates seit der Installation
            x = u.with_bank(u.with_bank(x[:0x10000], good), bad) + x[0x10000:]
        r, y, n = pc.run("swd_umschalten", x, "status")
        expect(r.returncode == 0 and y == x and f"Bank {u.BANKS[good]}: {VERSION}" in r.stdout and re.search(f"Bank {u.BANKS[bad]}: {re.escape(OLD_V)} .*startet", r.stdout), f"Bank {u.BANKS[bad]} startet, status liest nur", r)
        r, y, n = pc.run("swd_umschalten", x, "umschalten", VERSION, fail=True)
        expect(r.returncode == 0 and starts(y) == good and len(changed(x, y)) == 1 and changed(x, y)[0] in u.SLOTS, "umgeschaltet, auch nach einem Schreibfehler, nur eine Tabelle geaendert", r)
        r, z, n = pc.run("swd_umschalten", y, "umschalten", VERSION)
        expect(r.returncode == 0 and z == y and "nichts zu tun" in r.stdout and n["langsam"] + n["schnell"] < len(full) + 0x4000, "zweiter Aufruf aendert nichts", r)
        r, z, n = pc.run("swd_umschalten", y, "umschalten", OLD_V)
        expect(r.returncode == 0 and starts(z) == bad, "unbekannter Build: ganz gelesen und umgeschaltet", r)
        r, y, n = pc.run("swd_umschalten", x, "umschalten", "0.3.0")
        expect(r.returncode == 1 and y == x, "andere Version: abgelehnt", r)
        for at, text in ((good + 0x24, "Pruefsumme im Kopf falsch"), (0x100, "fremder Bootloader")):
            k = bytearray(x)
            k[at] ^= 1
            r, y, n = pc.run("swd_umschalten", bytes(k), "umschalten", VERSION)
            expect(r.returncode == 1 and y == k, text + ": abgelehnt", r)
        k = x[:good + 150000] + b"\xff" * (size - 150000) + x[good + size:]
        r, y, n = pc.run("swd_umschalten", k, "umschalten", VERSION)
        expect(r.returncode == 1 and y == k, "abgebrochenes Update: abgelehnt", r)
        k = bytearray(x)
        k[u.tables(x)[0] + 9] ^= 1
        expect(starts(bytes(k)) == good, "ungueltige Tabelle wird uebergangen")
    # ---- sichern und reparieren
    for speed in ("1", "0"):
        pc = Pc(boot=BOOT)
        r, y, n = pc.run("swd_sichern", x, speed=speed)
        end = -(-(B + size) // 0x80000) * 0x80000
        expect(r.returncode == 0 and y == x and not n["schreiben"] and pc.rest() == {"gateway-sicherung.bin"} and pc.read("gateway-sicherung.bin") == x[:end], f"gesichert: {end // 1024} KB, schnelles Lesen '{speed}'", r)
    r, y, n = pc.run("swd_sichern", x)
    expect(r.returncode == 1 and "gibt es schon" in r.stdout, "eine alte Sicherung wird nicht ueberschrieben", r)
    empty = b"\xff" * 0x10000 + x[0x10000:]
    pc.write("sector0.bin", x[:0x10000])
    for name in ("gateway-sicherung.bin", "sector0.bin"):
        r, y, n = pc.run("swd_umschalten", empty, "reparieren", name)
        expect(r.returncode == 0 and y == x, f"erster Block aus {name} repariert", r)
    for bad, what in ((x[:0xFFFF], "zu kurz"), (b"\xff" * 0x10000, "leer"), (x[:0x4000] + bytes(0x2000) + x[0x6000:0x10000], "ohne Tabellen")):
        pc.write("sector0.bin", bad)
        r, y, n = pc.run("swd_umschalten", x, "reparieren", "sector0.bin")
        expect(r.returncode == 1 and y == x, f"Sicherung {what}: abgelehnt", r)
    pc = Pc(boot=BOOT)
    r, y, n = pc.run("swd_sichern", b"\xff" * END)
    expect(r.returncode == 1 and not pc.rest(), "leer gelesen: keine Sicherung", r)
print("ALLE SWD-TESTS OK")
