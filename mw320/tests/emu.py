"""Der ganze Chip im Emulator: die fertige Firmware mit echtem FreeRTOS, echtem lwIP und den
Bibliotheken des SDK fuer Einstellungen und Partitionen. Nachgestellt sind der Startcode im Flash,
die Treiber und das WLAN: fake_wlan.c gibt jedes Paket an eine virtuelle Netzwerkkarte (TAP) weiter.
Von dort reden der PC und der echte Client von Home Assistant mit dem Geraet.

Braucht Linux mit /dev/net/tun und root, dazu pip install unicorn."""
import errno, collections, ctypes, fcntl, threading, hashlib, json, math, os, re, socket, struct, subprocess, sys, time, traceback, types, zlib

NR = int(os.environ.get("DGW_NR", 0))           # mehrere Tests gleichzeitig: jeder hat seine Nummer
STA, AP = f"dgw{NR}h", f"dgw{NR}e"              # Netzwerkkarten: Heimnetz, Einrichtungs-WLAN
PC, GW = f"10.77.{NR}.1", f"10.77.{NR}.2"       # Heimnetz: der PC und das Geraet
AP_PC = "192.168.10.77"                         # der PC im Einrichtungs-WLAN
MAC = bytes.fromhex("04cf8ca1b2c3")
BANK = 0x96000                  # so gross sind die Baenke zuerst
FLASH = 0x1000000
A_START, B_START, PSM = 0xA000, 0x16A000, 0x6000
XIP = 0x1F000000


def crc(b):
    return zlib.crc32(b, 0xFFFFFFFF) ^ 0xFFFFFFFF


def tap(name, ip):
    fd = os.open("/dev/net/tun", os.O_RDWR | os.O_NONBLOCK)
    for i in range(50):         # der Test davor gibt sein Netz manchmal erst nach einem Moment frei
        try:
            fcntl.ioctl(fd, 0x400454CA, struct.pack("16sH", name.encode(), 0x1002))     # TUNSETIFF, TAP ohne Kopf
            break
        except OSError as e:
            if e.errno != errno.EBUSY or i == 49:
                raise
            time.sleep(0.2)
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    for call, a in ((0x8916, ip), (0x891C, "255.255.255.0")):                   # Adresse, Maske
        fcntl.ioctl(s, call, struct.pack("16sHH4s8x", name.encode(), socket.AF_INET, 0, socket.inet_aton(a)))
    fcntl.ioctl(s, 0x8914, struct.pack("16sH14x", name.encode(), 0x1043))       # an, mit Multicast
    s.close()
    return fd


def table(gen, entries):
    """Partitionstabelle: (Art, Name, Start, Groesse, Nummer)"""
    head = struct.pack("<4sHHI", b"WMPT", 1, len(entries), gen)
    body = b"".join(struct.pack("<BB8sxxIII", t, 0, n.encode(), a, s, g) for t, n, a, s, g in entries)
    return (head + struct.pack("<I", crc(head)) + body + struct.pack("<I", crc(body))).ljust(0x1000, b"\xff")


def new_flash(image, other=None, big=False):
    """Flash wie auf dem Geraet: das Image in Bank B, dazu eine zweite Firmware in Bank A.
    big = mit grossen Baenken wie nach layout.c, das Image in Bank A"""
    f = bytearray(b"\xff" * FLASH)
    if big:
        f[0x5000:0x6000] = table(9, [(0, "boot2", 0, 0x6000, 1), (4, "psm", PSM, 0x4000, 1), (1, "appfw", A_START, 0x100000, 9), (2, "wififw", 0x10A000, 0x30000, 1),
                                     (2, "wififw", 0x13A000, 0x30000, 1), (1, "appfw", B_START, 0x100000, 8), (7, "musicfw", 0x3C0000, 0xC40000, 1)])
        f[A_START:A_START + len(image)] = image
        return f
    f[0x4000:0x5000] = table(3, [(0, "boot2", 0, 0x6000, 1), (4, "psm", PSM, 0x4000, 1), (1, "appfw", A_START, BANK, 5), (6, "userdata", 0xA0000, 0xA000, 1),
                                 (5, "mcufw", 0xAA000, 0x60000, 1), (2, "wififw", 0x10A000, 0x30000, 1), (2, "wififw", 0x13A000, 0x30000, 1),
                                 (1, "appfw", B_START, BANK, 6), (7, "musicfw", 0x200000, 0xE00000, 1)])
    f[B_START:B_START + len(image)] = image
    if other:
        f[A_START:A_START + len(other)] = other
    return f


def bank_size(flash):
    """Groesse der Baenke nach der neueren Tabelle, 0x96000 oder 0x100000"""
    best = 0, 0
    for at in (0x4000, 0x5000):
        magic, _, n, gen, c = struct.unpack_from("<4sHHII", flash, at)
        if magic == b"WMPT" and crc(flash[at:at + 12]) == c and gen > best[0]:
            best = gen, max(struct.unpack_from("<I", flash, at + 32 + 24 * i)[0] for i in range(n) if flash[at + 18 + 24 * i:].startswith(b"appfw"))
    return best[1]


CLOSED = "libpsm.a", "libpart.a", "libwlcmgr.a", "libwifidriver.a"


def pairs(axf):
    """Befehle, die der Chip nur bei durch 4 teilbarer Adresse kann, der Emulator aber immer: (Adresse, Register,
    Abstand). Nur im offenen Code: die Lizenz des SDK verbietet, seine fertigen Bibliotheken zu zerlegen."""
    closed, sec = [], []
    for m in re.finditer(r"^ \.\S+\s+0x([0-9a-f]+)\s+0x([0-9a-f]+) (\S+)$", open(axf[:-4] + ".map").read(), re.M):
        if m[3].split("(")[0].endswith(CLOSED) and int(m[2], 16):
            closed.append((int(m[1], 16), int(m[1], 16) + int(m[2], 16)))
    assert closed or "libpsm" not in open(axf[:-4] + ".map").read()
    for l in subprocess.run(["arm-none-eabi-objdump", "-h", axf], capture_output=True, text=True, check=True).stdout.splitlines():
        p = l.split()
        if len(p) == 7 and p[0].isdigit():
            sec.append([int(p[3], 16), int(p[3], 16) + int(p[2], 16)])
        elif sec and "CODE" not in l and "ALLOC" in l:
            sec.pop()
    open_, r = [], []
    for a, e in sec:
        for x, y in sorted(closed):
            if a < y and x < e:
                open_.append((a, x))
                a = y
        open_.append((a, e))
    for a, e in open_:
        if a < e:
            t = subprocess.run(["arm-none-eabi-objdump", "-d", f"--start-address={a:#x}", f"--stop-address={e:#x}", axf], capture_output=True, text=True, check=True).stdout
            for m in re.finditer(r"^\s*([0-9a-f]+):\t[0-9a-f ]+\t(ldrd|strd|ldrex|strex|v?ldm|v?stm|vldr|vstr)\S*\t(.*)$", t, re.M):
                q = re.search(r"\[(\w+)(?:, #(-?\d+)\])?", m[3]) if "m" not in m[2][1:] else re.match(r"(\w+)", m[3])
                if q[1] not in ("sp", "pc"):
                    r.append((int(m[1], 16), {"sl": "R10", "fp": "R11", "ip": "R12", "lr": "LR"}.get(q[1], q[1].upper()), int(q[2] or 0) if q.lastindex > 1 else 0))
    return r


class Crash(Exception):
    pass


class Reboot(Exception):
    pass


class Spi:
    """Der Flash-Chip W25Q128 am QSPI-Baustein (0x46010000), dazu der Baustein, der ihn als
    Programmspeicher einblendet (0x44003000). Solange der Treiber direkt mit dem Flash redet, ist
    der Programmspeicher weg: Code oder Tabellen von dort waeren dann ein Absturz."""
    CNTL, CONF, DOUT, DIN, INSTR, ADDR, HDRCNT, DINCNT = 0, 4, 8, 0xC, 0x10, 0x14, 0x1C, 0x20
    ID = int(os.environ.get("DGW_FLASH", "ef4018"), 16)       # c84018 = GigaDevice, schreibt den Status anders

    def __init__(self, chip, bank):
        self.c, self.w = chip, chip.w
        self.q, self.f = {0x24: 0}, {0: 0x80000000 | 1 << 30 | 0xC, 0xC: 8, 0x18: bank}
        self.out, self.inp, self.writing = [], collections.deque(), False
        self.sr, self.wel, self.busy = 0x200, False, 0.0
        self.open = True

    def read(self, u, off, size, _):
        if off == self.CNTL:
            return self.q.get(0, 0) & 1 | 2 | (0 if self.inp else 0x10) | 0x40
        if off == self.DIN:
            return self.inp.popleft() if self.inp else 0
        return self.q.get(off, 0)

    def write(self, u, off, size, v, _):
        if off == self.CONF:
            if v & 0x4000:
                self.finish()
            if v & 0x8000 and not v & 0x4000:
                if self.f[0] >> 31:
                    self.c.fail("QSPI benutzt, waehrend der Programmspeicher eingeblendet ist")
                self.writing, self.out = bool(v & 0x2000), []
                if not self.writing:
                    # Laenge 0: liest weiter, bis der Baustein aus ist
                    self.inp = collections.deque(self.answer(self.q.get(self.DINCNT, 0) or 0x4000))
            v &= ~0xC200
        elif off == self.DOUT:
            self.out.append(v & 255)
        elif off == self.CNTL and not v & 1:
            self.finish()
            self.inp.clear()
        self.q[off] = v

    def code(self):
        n = self.q.get(self.HDRCNT, 0)
        return self.q.get(self.INSTR, 0) & 255 if n & 3 else None

    def answer(self, n):
        op, a = self.code(), self.q.get(self.ADDR, 0) & FLASH - 1
        busy = self.w.now() < self.busy
        if op == 0x05:
            return [self.sr & 0xFC | (2 if self.wel else 0) | busy] * min(n, 8)
        if op == 0x35:
            return [self.sr >> 8] * n
        if busy:
            self.c.fail(f"Flash-Befehl {op:#x}, waehrend der Flash noch arbeitet")
        if op == 0x9F:
            return list(self.ID.to_bytes(3, "big"))[:n]
        if op == 0x4B:
            return list(range(1, n + 1))
        if op in (0x03, 0x0B, 0x3B, 0xBB, 0x6B, 0xEB):
            if op in (0x6B, 0xEB) and not self.sr & 0x200:
                self.c.fail("Lesen mit vier Leitungen ohne QE")
            return self.w.flash[a:a + n]
        self.c.fail(f"unbekannter Flash-Befehl {op}")
        return [0] * n

    def finish(self):
        """Ende eines Schreibbefehls"""
        if not self.writing:
            return
        self.writing, d = False, self.out
        op, a = self.code(), self.q.get(self.ADDR, 0) & FLASH - 1
        if op == 0xFF or op is None:        # Dauerlesen beenden
            return
        if self.w.now() < self.busy:
            self.c.fail(f"Flash-Befehl {op:#x}, waehrend der Flash noch arbeitet")
        if op in (0x06, 0x50):
            self.wel = True
        elif op == 0x04:
            self.wel = False
        elif not self.wel:
            self.c.fail(f"Flash-Befehl {op:#x} ohne Freigabe zum Schreiben")
        elif op == 0x01:
            if self.ID >> 16 == 0xC8:
                if len(d) > 1:
                    self.c.fail("GigaDevice nimmt mit 0x01 nur ein Byte")
                self.sr = self.sr & 0xFF00 | d[0]
            else:
                self.sr = d[0] | (d[1] << 8 if len(d) > 1 else 0)
            self.wel = False
        elif op == 0x31:
            self.sr = self.sr & 0xFF | d[0] << 8
            self.wel = False
        elif op in (0x20, 0x52, 0xD8, 0x02, 0x32):
            self.wel = False
            n, ms = {0x20: (4096, 45), 0x52: (0x8000, 120), 0xD8: (0x10000, 150)}.get(op, (len(d), 0.4))
            if op in (0x02, 0x32):
                if a % 256 + n > 256:
                    self.c.fail("Schreiben ueber eine Seite hinaus")
                self.c.may(a, n)
                old = self.w.flash[a:a + n]
                if not PSM <= a < PSM + 0x4000 and any(x != 255 for x in old):
                    self.c.fail("Flash beschrieben, ohne zu loeschen")
                self.w.flash[a:a + n] = bytes(x & y for x, y in zip(d, old))
                self.w.writes += 1
            else:
                a &= -n
                self.c.may(a, n)
                self.w.flash[a:a + n] = b"\xff" * n
            self.busy = self.w.now() + ms / 1000
            self.c.window(a, n)
        else:
            self.c.fail(f"unbekannter Flash-Befehl {op:#x}")

    def cread(self, u, off, size, _):
        return self.f.get(off, 0)

    def cwrite(self, u, off, size, v, _):
        if off == 0:
            if v & 15 == 0xC or v & 15 == 0xD:
                self.f[8] = 1           # Dauerlesen beendet
            v &= ~(1 << 29)
            if bool(v >> 31) != self.open:
                self.open = bool(v >> 31)
                u.mem_protect(XIP, 0x100000, 7 if self.open else 0)     # eine Bank
        elif off == 8:
            v = self.f.get(8, 0) & ~v
        self.f[off] = v


class Dma:
    """DMA-Baustein (0x44000000): spielt die Bloecke fuer den Lautsprecher mit 44100 Hz ab, Interrupt am Ende.
    Die Firmware darf einen Block nicht mehr anfassen, solange er laeuft."""
    IRQ = 8
    SSP1_DATA = 0x460D0010

    def __init__(self, chip):
        self.c, self.w, self.q = chip, chip.w, {}
        self.now, self.end = {}, 0.0        # laufende Bloecke: {Kanal: (Ende, Adresse, Inhalt)}

    def read(self, u, off, size, _):
        return self.q.get(off, 0)

    def write(self, u, off, size, v, _):
        if off in (4, 0xC, 0x14, 0x1C):     # Zustand: 1 schreiben loescht
            v = self.q.get(off, 0) & ~v
        ch, reg = divmod(off - 0x100, 0x30)
        if 0 <= ch < 32 and reg == 0x10:
            if v >> 31 and not self.q.get(off, 0) >> 31:
                self.start(ch, off - 0x10)
            elif not v >> 31:
                self.now.pop(ch, None)
        self.q[off] = v

    def start(self, ch, base):
        src, dst, a = (self.q.get(base + i, 0) for i in (0, 4, 8))
        n = a & 0x1FFF
        if (a >> 13 & 3, a >> 17 & 3, a >> 29 & 3, self.q.get(base + 12, 0) & 63) != (3, 1, 2, 13) or n % 8 or dst != self.SSP1_DATA:
            return self.c.fail(f"DMA falsch eingestellt: {src:#x} {dst:#x} {a:#x}")
        t = self.w.now()
        self.end = (self.end if t - self.end < 0.05 else t) + n / 8 / 44100
        self.now[ch] = self.end, src, self.c.mem(src, n)

    def step(self):
        for ch, (end, src, d) in list(self.now.items()):
            if self.w.now() >= end:
                del self.now[ch]
                if self.c.mem(src, len(d)) != d:
                    self.c.log("absturz", "Tonblock geaendert, waehrend er gespielt wird")
                self.w.pcm(b"".join(d[i + 2:i + 4] for i in range(0, len(d), 8)))
                self.q[0x110 + 0x30 * ch] &= 0x7FFFFFFF
                self.q[0xC] = self.q.get(0xC, 0) | 1 << ch
        return self.q.get(0xC, 0) & self.q.get(8, 0)

    def due(self):
        return min((e[0] for e in self.now.values()), default=math.inf)


class Uart:
    """Serielle Schnittstelle mit 64 Bytes Puffer je Richtung und echter Geschwindigkeit"""
    def __init__(self, chip, irq, far=None):
        self.c, self.w, self.far, self.IRQ = chip, chip.w, far, irq
        self.q, self.end = {}, 0.0
        self.rx = collections.deque()       # (Zeit, Byte), was die Gegenstelle schickt
        if far:
            far.line = self

    def baud(self):
        """aus Teiler und Taktquelle, bei 200 MHz Systemtakt"""
        n = self.q.get("dll", 0) & 255 | (self.q.get("dlh", 0) & 255) << 8
        slow = self.c.r32(0x480A0088) >> self.IRQ - 18 & 1 ^ 1
        div = self.c.r32(0x480A0080 + 4 * slow)
        return 200e6 * (div & 0x7FF) / (div >> 11 & 0x1FFF or 1) / 16 / n if n and div & 0x7FF else 1.0

    def ready(self):
        """Bytes im Empfangspuffer"""
        t, n = self.w.now(), 0
        for e in self.rx:
            if e[0] > t:
                break
            n += 1
        if n > 64:
            self.c.log("absturz", "Empfangspuffer der seriellen Schnittstelle uebergelaufen")
            for _ in range(n - 64):
                self.rx.popleft()
        return min(n, 64)

    def read(self, u, off, size, _):
        if off == 0 and not self.q.get(0xC, 0) & 0x80:
            return self.rx.popleft()[1] if self.ready() else 0
        if off == 8:
            return 0xC4 if self.ready() and self.q.get(4, 0) & 1 else 0xC1
        if off == 0x14:
            left = (self.end - self.w.now()) * self.baud() / 10
            return (1 if self.ready() else 0) | (0x20 if left <= 32 else 0) | (0x40 if left <= 0 else 0)
        return self.q.get({0: "dll", 4: "dlh"}.get(off, off) if self.q.get(0xC, 0) & 0x80 else off, 0)

    def write(self, u, off, size, v, _):
        if off < 8 and self.q.get(0xC, 0) & 0x80:
            self.q["dll" if off == 0 else "dlh"] = v
        elif off == 0:
            if not self.q.get(4, 0) & 0x40:
                self.c.fail("serielle Schnittstelle ist aus")
            t = self.w.now()
            self.end = max(self.end, t) + 10 / self.baud()
            if (self.end - t) * self.baud() / 10 > 65:
                self.c.fail("Sendepuffer der seriellen Schnittstelle uebergelaufen")
            if self.far:
                self.far.byte(v & 255, self.baud())
        elif off == 8:
            if v & 2:
                self.rx.clear()
        else:
            self.q[off] = v

    def answer(self, d, wait=0.0):
        t = max(self.end + wait, self.w.now(), self.rx[-1][0] if self.rx else 0)
        for i, b in enumerate(d):
            self.rx.append((t + (i + 1) * 10 / self.baud(), b))

    def step(self):
        return self.ready() and self.q.get(4, 0) & 0x41 == 0x41

    def due(self):
        return self.rx[0][0] if self.rx else math.inf


class Zigbee:
    """Der JN5169: Programmiermodus mit 38400 Baud, Router-Firmware mit 115200. Das Auslesen ist gesperrt."""
    def __init__(self, world):
        self.w, self.line, self.pins = world, None, [1, 1]
        self.flash, self.net, self.written = bytearray(b"\xff" * 0x80000), b"joined 15", False
        self.power = 10
        self.boot, self.buf, self.up, self.version = False, b"", 0.0, b"26.10.0.9"
        self.ack = b"00"        # so oft hat der Koordinator zuletzt nicht geantwortet
        self.count = 1062345    # Rahmenzaehler, bleibt beim Koppeln
        self.hang = self.hangs = 0      # haengt, und so oft beim naechsten Start
        self.bad = self.next = 0        # ab dieser Adresse scheitert das Schreiben, next = nach dem naechsten Loeschen

    def pin(self, no, level):
        if no == 1 and level and not self.pins[1]:
            self.boot, self.buf = not self.pins[0], b""
            self.w.log("zigbee", "Programmiermodus" if self.boot else "Neustart")
            if not self.boot:
                self.hang = self.hangs > 0
                self.hangs -= self.hang
            if not self.boot and self.written:      # ein leerer Chip antwortet nicht
                m = re.search(rb"Version: ([0-9.]+)", self.flash)
                self.version = m[1] if m else b"" if self.flash[0] == 255 else b"26.10.0.9"
            self.power = 10
            self.up = self.w.now() + 0.5
        self.pins[no] = level

    def byte(self, b, baud):
        if not self.pins[1] or abs(baud / (38400 if self.boot else 115200) - 1) > 0.03:
            return
        if self.hang and not self.boot:
            return
        self.buf += bytes((b,))
        if self.boot:
            if len(self.buf) == self.buf[0] + 1:
                f, self.buf = self.buf, b""
                self.frame(f[1], f[2:-1], f)
        elif b == 3:
            f, self.buf = self.buf[self.buf.rfind(b"\1") + 1:-1], b""
            f = re.sub(rb"\x02(.)", lambda m: bytes((m[1][0] ^ 16,)), f, flags=re.S)
            dbm = lambda: b"%+03d dBm" % self.power
            if self.w.now() > self.up and len(f) == 6 and f[1] == 0x0B and f[3] == 1 and f[1] ^ f[3] ^ f[4] ^ f[5] == 0:
                self.power = min(10, int.from_bytes(f[5:], "little", signed=True))
                self.w.log("zigbee", f"Sendeleistung {self.power}")
                self.line.answer(b"Power: " + dbm(), 0.003)
            elif self.w.now() > self.up and len(f) == 5 and self.version:
                if f[1] == 0x12:
                    self.w.log("zigbee", "Netz geloescht")
                    self.net, self.power, self.count, self.up = b"searching", 10, self.count + 8192, self.w.now() + 0.5
                self.line.answer(b"Erase PDM......." if f[1] == 0x12 else b"Counter: %010d" % self.count if f[1] == 12 else b"Queue: max 02, over 00000, lost 00000" if f[1] == 13 else b"Network: " + self.net + b", " + dbm() + b", ack " + self.ack if f[1] == 9 else b"Version: " + self.version if f[1] == 10 else b"Unknown command.", 0.003)

    def frame(self, kind, d, f):
        x = 0
        for b in f:
            x ^= b
        if x:
            return self.w.log("zigbee", "gestoerte Anfrage")
        a, wait, r = int.from_bytes(d[:4], "little"), 0.002, b"\0"
        if kind == 0x32:
            r += bytes.fromhex("1000b68600000000")
        elif kind == 0x25:
            r += b"\xcc\xee"
        elif kind == 0x1F:
            r += b"\xff\xff\xff\xde" if a == 0x01001510 else bytes.fromhex("00158d0001020304")[:d[4]]
        elif kind == 0x07:
            self.flash[:], wait, self.written = b"\xff" * len(self.flash), 1.0, True
            self.bad, self.next = self.next, 0
        elif kind == 0x09 and 0 < self.bad <= a:
            r = b"\xff"
        elif kind == 0x09:
            self.flash[a:a + len(d) - 4], wait = d[4:], 0.004
        elif kind in (0x0B, 0x36):
            r = b"\xf7"
        elif kind != 0x2C:
            r = b"\xff"
        r = bytes((len(r) + 2, kind + 1)) + r
        for b in r:
            x ^= b
        self.line.answer(r + bytes((x,)), wait)


class Regs:
    """Immer dieselben Register in einem Zug. Ueber die Python-Funktionen von Unicorn kosten sie die
    meiste Rechenzeit, und auf einem langsamen Rechner reicht die dann nicht mehr."""

    def __init__(self, chip, names):
        n = len(names)
        self.v = (ctypes.c_uint32 * n)()
        a = ctypes.addressof(self.v)
        self.args = chip.u._uch, (ctypes.c_int * n)(*(chip.r[x] for x in names)), (ctypes.c_void_p * n)(*range(a, a + 4 * n, 4)), n
        self.lib = chip.lib

    def read(self):
        self.lib.uc_reg_read_batch(*self.args)
        return self.v[:]

    def write(self, v):
        """der Reihe nach"""
        self.v[:] = v
        self.lib.uc_reg_write_batch(*self.args)


class Chip:
    """Ein Start des Geraets, vom Einschalten bis zum naechsten Neustart"""
    ICSR, VTOR, AIRCR = 0xED04, 0xED08, 0xED0C
    # Vorrang der Interrupts: Das Geraet hat 3 Bits (am Geraet bestaetigt), Datenblatt und SDK
    # nennen 4. Die Firmware muss auch damit laufen (DGW_PRIO=f0).
    PRIO = int(os.environ.get("DGW_PRIO", "e0"), 16)

    def __init__(self, world, axf, bank):
        import unicorn as U, unicorn.arm_const as A
        self.U, self.w, self.bank = U, world, bank
        self.log = world.log
        reg = lambda n: getattr(A, "UC_ARM_REG_" + n)
        self.r = {n: reg(n) for n in "SP LR PC XPSR MSP PSP CONTROL IPSR BASEPRI PRIMASK FPSCR".split()}
        self.r.update({f"R{i}": reg(f"R{i}") for i in range(13)})
        self.r.update({f"S{i}": reg(f"S{i}") for i in range(16)})
        self.sym, self.funcs = {}, []
        for line in subprocess.run(["arm-none-eabi-nm", axf], capture_output=True, text=True, check=True).stdout.splitlines():
            p = line.split()
            if len(p) == 3:
                self.sym.setdefault(p[2], int(p[0], 16) & ~1 if p[1] in "tTwW" else int(p[0], 16))
                if p[1] in "tTwW":
                    self.funcs.append((int(p[0], 16) & ~1, p[2]))
        self.funcs.sort()
        u = self.u = U.Uc(U.UC_ARCH_ARM, U.UC_MODE_THUMB | U.UC_MODE_MCLASS)
        u.ctl_set_cpu_model(A.UC_CPU_ARM_CORTEX_M4)
        self.lib = sys.modules["unicorn.unicorn_py3.unicorn"].uclib
        self.one, self.word = ctypes.c_uint32(), ctypes.create_string_buffer(4)
        first, fp = ["R0", "R1", "R2", "R3", "R12", "LR"], [f"S{i}" for i in range(16)] + ["FPSCR"]
        self.masks = Regs(self, ["IPSR", "BASEPRI", "PRIMASK"])
        self.now, self.fpu = Regs(self, first + ["PC", "XPSR", "CONTROL", "SP"]), Regs(self, fp)
        self.into = Regs(self, ["SP", "CONTROL", "IPSR", "LR", "PC"])
        self.back = {(sp, f): Regs(self, ["IPSR", "CONTROL", sp] + first + f * fp + ["XPSR", "PC"]) for sp in ("PSP", "MSP") for f in (0, 1)}
        for a, s in ((0x100000, 0x60000), (XIP, 0x100000), (XIP + 0x100000, FLASH - 0x100000), (0x20000000, 0x20000), (0x40000000, 0x4000000), (0x44001000, 0x2000), (0x44004000, 0x200C000), (0x46011000, 0x2F000), (0x46041000, 0x7F000), (0x460C1000, 0x9F3F000)):
            u.mem_map(a, s)
        self.spi = Spi(self, bank)
        self.last = self.skip = self.trap = None
        self.registers(0x46010000, 0x1000, self.spi.read, self.spi.write)
        self.registers(0x44003000, 0x1000, self.spi.cread, self.spi.cwrite)
        self.dev = [Dma(self), Uart(self, 18), Uart(self, 19, world.zigbee)]
        for a, d in zip((0x44000000, 0x46040000, 0x460C0000), self.dev):
            self.registers(a, 0x1000, d.read, d.write)
        self.irqs = set()
        u.mem_write(0x100000, b"\xc3" * 0x60000)        # RAM ist nach dem Einschalten nicht leer
        u.mem_write(0x20000000, b"\xc3" * 0x20000)
        u.mem_write(0x480C0000, world.nvram)
        self.registers(0xE0000000, 0x100000, self.scs_read, self.scs_write)
        self.scs = {}
        self.pend, self.vtor = set(), 0
        self.load(world.flash, bank)
        u.hook_add(U.UC_HOOK_INTR, self.on_intr)
        u.hook_add(U.UC_HOOK_MEM_INVALID, self.on_invalid)
        hooks = {}
        for n in dir(self):
            if n.startswith("h_") and n[2:] in self.sym:
                hooks[self.sym[n[2:]]] = getattr(self, n)
        for n, a in self.sym.items():
            if re.match(r"(CLK_|GPIO_P|GPIO_S|GPIO_W|PMU_|gpt_drv_|ADC_)", n) and a not in hooks and not re.match("CLK_(Get|Set)?UART", n):
                hooks[a] = (lambda v: lambda: v)(1 if n in ("CLK_GetClkStatus", "gpt_drv_open") else 0)
        # Ersatz fuer ganze Funktionen: SVC an ihrem Anfang. Ein Hook wuerde uebergangen, wenn genau dann
        # die Scheibe endet. Wer nur zusieht (Zuschauer), kommt mit einem Hook aus.
        watch = {self.sym[n]: getattr(self, "w_" + n) for n in ("wmprintf", "xTaskCreate", "vTaskDelete", "xPortStartScheduler") if n in self.sym}
        self.svc = hooks
        for a in hooks:
            u.mem_write(a, b"\xff\xdf")
        for a, f in watch.items():
            u.hook_add(U.UC_HOOK_CODE, self.on_hook, f, begin=a, end=a)
        i = self.sym["prvIdleTask"]
        u.hook_add(U.UC_HOOK_CODE, self.on_idle, begin=i, end=min(a for a, _ in self.funcs if a > i) - 1)
        for a, base, off in pairs(axf) if os.environ.get("DGW_ALIGN") else ():
            u.hook_add(U.UC_HOOK_CODE, self.on_pair, (base, off), begin=a, end=a)
        # nach jedem Freigeben der Interrupts nachsehen, ob einer wartet
        code = bytes(u.mem_read(0x100000, 0x60000)), bytes(u.mem_read(XIP, 0x100000))
        for base, c in zip((0x100000, XIP), code):
            for m in re.finditer(rb"[\x80-\x8f]\xf3\x11\x88", c):
                if not m.start() & 1:
                    u.hook_add(U.UC_HOOK_CODE, self.on_open, begin=base + m.start() + 4, end=base + m.start() + 4)
        self.intr = self.fault = None
        self.tasks, self.stacks, self.gone = {}, {}, set()
        self.idle = self.late = self.since = 0
        self.fed = world.now()
        self.wdt, self.wdt_time = False, 40
        # DGW_KAPUTT="dgw-emu:boot_init:haengt": diese Firmware kommt nur bis zu dieser Funktion
        name, func, how = (os.environ.get("DGW_KAPUTT") or "::").split(":")
        if name and name == os.path.basename(axf)[:-4]:
            u.mem_write(self.sym[func], {"haengt": b"\xfe\xe7", "stuerzt": b"\x00\xde"}[how])

    def registers(self, base, size, read, write):
        """Haelt der Emulator waehrend eines Zugriffs an, macht er den Befehl danach noch einmal.
        Darum merkt sich last den letzten Zugriff, und go() bringt den Befehl selbst zu Ende."""
        def r(u, off, n, _):
            v = read(u, off, n, None)
            self.last = base + off, 0, v
            return v

        def w(u, off, n, v, _):
            self.last = base + off, 1, v
            write(u, off, n, v, None)
        self.u.mmio_map(base, size, r, None, w, None)

    def access(self):
        """Der Lade- oder Speicherbefehl, der als naechster kommt: (Adresse, Schreiben, Zielregister, Laenge)"""
        h, h2 = struct.unpack("<HH", self.mem(self.get("PC"), 4))
        g = lambda i: self.get(f"R{i}") if i < 13 else self.get("SP") if i == 13 else 0
        if h >> 12 == 6:
            return g(h >> 3 & 7) + (h >> 6 & 31) * 4, not h & 0x800, h & 7, 2
        if h >> 12 == 5 and h & 0x0600 == 0:
            return g(h >> 3 & 7) + g(h >> 6 & 7) & 0xFFFFFFFF, not h & 0x800, h & 7, 2
        if h >> 4 in (0xF8C, 0xF8D):
            return g(h & 15) + (h2 & 0xFFF) & 0xFFFFFFFF, h >> 4 == 0xF8C, h2 >> 12, 4
        if h >> 4 in (0xF84, 0xF85):
            i = h2 & 255
            a = (g(h2 & 15) << (h2 >> 4 & 3)) if not h2 & 0x800 else 0 if not h2 & 0x400 else i if h2 & 0x200 else -i
            if h2 & 0x900 != 0x900:     # ohne Zurueckschreiben der Adresse
                return g(h & 15) + a & 0xFFFFFFFF, h >> 4 == 0xF84, h2 >> 12, 4
        return None

    # ---- Startcode im Flash

    def load(self, flash, start):
        magic, sig, _, n, entry = struct.unpack_from("<4sIIII", flash, start)
        if magic != b"MRVL" or sig != 0x2E9CF17B:
            raise Crash(f"in der Bank {start:#x} ist keine Firmware")
        for i in range(n):
            _, off, size, to, c = struct.unpack_from("<IIIII", flash, start + 20 + 20 * i)
            d = bytes(flash[start + off:start + off + size])
            if crc(d) != c:
                raise Crash(f"Pruefsumme in Bank {start:#x} falsch")
            self.u.mem_write(to, d)
        # der Rest des Programmspeichers zeigt den Flash ab dem Anfang der Bank
        self.u.mem_write(XIP, bytes(flash[start:]))
        self.entry = entry

    def window(self, a, n):
        """Flash geaendert: auch im eingeblendeten Programmspeicher"""
        i = max(a, self.bank)
        if i < a + n:
            self.u.mem_write(XIP + i - self.bank, bytes(self.w.flash[i:a + n]))

    # ---- Register und Speicher

    def get(self, n):
        self.lib.uc_reg_read(self.u._uch, self.r[n], ctypes.byref(self.one))
        return self.one.value

    def set(self, n, v):
        self.one.value = v
        self.lib.uc_reg_write(self.u._uch, self.r[n], ctypes.byref(self.one))

    def arg(self, i):
        return self.get(f"R{i}") if i < 4 else self.r32(self.get("SP") + 4 * (i - 4))

    def mem(self, a, n):
        return bytes(self.u.mem_read(a, n)) if n else b""

    def r32(self, a):
        if self.lib.uc_mem_read(self.u._uch, a, self.word, 4):
            raise Crash(f"Lesen bei {a:#x}")
        return int.from_bytes(self.word.raw, "little")

    def w32(self, a, v):
        self.u.mem_write(a, struct.pack("<I", v & 0xFFFFFFFF))

    def s(self, a):
        b = b""
        while not b.endswith(b"\0"):
            b += self.mem(a + len(b), 1)
        return b[:-1].decode("utf8", "replace")

    def where(self, a):
        n = hex(a)
        for x, name in self.funcs:
            if x > a:
                break
            n = f"{name}+0x{a - x:x}"
        return n

    def var(self, n):
        return self.r32(self.sym[n]) if n in self.sym else None

    # ---- Systemregister: Interrupts, Neustart, Taktzaehler

    def scs_read(self, u, off, size, _):
        if off == self.ICSR:
            return (0x10000000 if 14 in self.pend else 0) | self.get("IPSR")
        if off == 0xE018:       # SysTick->VAL
            return int(time.time() * 1e9 / 5) % 200000
        if off == 0x1004:       # DWT->CYCCNT
            return int(time.time() * 2e8) & 0xFFFFFFFF
        v = 0
        for i in range(size):
            v |= self.scs.get(off + i, 0) << 8 * i
        return v

    def scs_write(self, u, off, size, v, _):
        if off == self.ICSR and v & 1 << 28:
            self.pend.add(14)
            u.emu_stop()
        elif off == self.AIRCR and v >> 16 == 0x5FA and v & 5:
            self.fault = Reboot("Neustart")
            u.emu_stop()
        if 0xE100 <= off < 0xE140 or 0xE180 <= off < 0xE1C0:    # Interrupts einzeln an und aus
            bits = {(off & 0x3F) * 8 + i for i in range(32) if v >> i & 1}
            self.irqs = self.irqs - bits if off & 0x80 else self.irqs | bits
        for i in range(size):
            b = v >> 8 * i & 255
            if 0xE400 <= off + i < 0xE800 or 0xED18 <= off + i < 0xED24:
                b &= self.PRIO
            self.scs[off + i] = b
        if off == self.VTOR:
            self.vtor = v

    def on_intr(self, u, no, _):
        self.intr = no
        u.emu_stop()

    def on_invalid(self, u, kind, a, size, value, _):
        if a < 0xFFFFFF00:
            self.fault = Crash(f"Zugriff auf {a:#x}")
        return False

    def on_open(self, u, a, size, _):
        if (self.pend or time.time() > self.until and time.clock_gettime(self.clock) > self.share) and not any(self.masks.read()):
            u.emu_stop()

    def on_pair(self, u, a, size, x):
        v = self.get(x[0]) + x[1]
        if v & 3:
            self.fail(f"Doppelwort bei ungerader Adresse {v:#x}")

    def on_hook(self, u, a, size, f):
        if self.skip == (a, self.get("SP")):    # der Ersatz war schon dran, jetzt die Funktion selbst
            self.skip = None
            return
        self.trap = a, f
        u.emu_stop()

    def replaced(self, a):
        """Die Aufgabe hat eine Funktion mit Ersatz (h_...) aufgerufen"""
        self.set("R0", (self.svc[a]() or 0) & 0xFFFFFFFF)
        self.set("PC", self.get("LR"))

    def enter(self, no):
        """Ausnahme beginnen: Register auf den Stapel, wie es der Chip macht"""
        *frame, xpsr, c, sp = self.now.read()
        ret = 0xFFFFFFF9 | (4 if c & 2 else 0)
        frame.append((xpsr | 1 << 24) & ~0x3FF)
        if c & 4:
            frame += self.fpu.read() + [0]
            ret &= ~0x10
        new = sp - 4 * len(frame)
        if new & 4:
            new -= 4
            frame[7] |= 1 << 9
        self.u.mem_write(new, struct.pack(f"<{len(frame)}I", *frame))
        self.into.write([new, c & 1, no, ret, self.r32(self.vtor + 4 * no)])

    def leave(self, ret):
        bank = "PSP" if ret & 4 else "MSP"
        sp = self.get(bank)
        n = 8 if ret & 0x10 else 26
        f = struct.unpack(f"<{n}I", self.mem(sp, 4 * n))
        control = self.get("CONTROL") & 1 | (2 if ret & 4 else 0) | (0 if ret & 0x10 else 4)
        self.back[bank, int(n > 8)].write([0, control, sp + 4 * n + (4 if f[7] & 1 << 9 else 0), *f[:6], *f[8:25], f[7] & ~0x3FF, f[6]])

    # ---- Ablauf

    # Eine Scheibe endet aus dem Programm heraus: beim Freigeben der Interrupts oder im Leerlauf. Haelt man
    # sie von aussen an, darf das nicht in ihrem ersten Moment passieren: Unicorn vergisst dann das Anhalten,
    # laeuft weiter und ruft ab da keinen Hook mehr auf. Ein Taskwechsel kaeme zu spaet. Darum haelt watch()
    # nur langes Rechnen an, wenn der Emulator schon Rechenzeit verbraucht hat, und zwar mit der GIL in der
    # Hand, damit nicht gerade die naechste Scheibe beginnt.

    def watch(self, clock):
        lib = ctypes.PyDLL(self.lib._name)
        lib.uc_emu_stop.argtypes = [ctypes.c_void_p]
        while self.alive:
            time.sleep(0.002)
            x = self.slice
            if x and time.time() > x[0] and time.clock_gettime(clock) - x[1] > 0.002:
                lib.uc_emu_stop(self.u._uch)

    def on_idle(self, u, a, size, _):
        self.loops += 1
        if self.loops > 20:
            u.emu_stop()

    def run(self):
        self.set("MSP", 0x20001000)
        self.set("PC", self.entry & ~1)
        self.alive, self.slice, self.loops = True, None, 0
        self.clock = self.w.clock = time.pthread_getcpuclockid(threading.get_ident())
        self.w.mark, self.w.used = time.time(), time.clock_gettime(self.clock)
        tick, seen, checked = self.w.time(), 0, 0
        threading.Thread(target=self.watch, args=(self.clock,), daemon=True).start()
        while True:
            now, used = self.w.time(), self.w.used
            if now >= tick:
                if 15 not in self.pend:
                    self.since = used
                off = used - self.since         # so lange sind die Interrupts aus
                late = now - tick - 0.05
                if late > 0:        # der Rechner kommt nicht nach: Die Uhr des Geraets bleibt so lange stehen
                    if off < 0.002:
                        self.w.lost.value += late
                        now -= late
                    else:
                        tick += late
                if not off or off > 0.002:      # nach 2 ms fallen auch im Geraet Ticks weg
                    tick += 0.001
                if self.scs.get(0xE010, 0) & 1:
                    self.late = max(self.late, off)
                    if off > 1:
                        self.log("absturz", "Interrupts sind aus: " + self.state())
                        raise Reboot("haengt")
                    self.pend.add(15)
            if now - seen > 0.5:
                seen = now
                self.look()
            if self.wdt and self.w.now() - self.fed > self.wdt_time:
                self.log("absturz", "Watchdog: " + self.state())
                raise Reboot("Watchdog")
            self.w.step(self)
            for d in self.dev:
                if d.step() and d.IRQ in self.irqs:
                    self.pend.add(16 + d.IRQ)
            if self.pend and not any(self.masks.read()):
                if self.get("XPSR") & 0x0600FC00:
                    self.go(count=1)    # mitten in einem IT-Block: erst zu Ende
                    continue
                no = min(self.pend)
                self.pend.discard(no)
                self.enter(no)
                while self.get("IPSR"):     # bis zum Ende der Interruptroutine
                    self.go()
                if no == 14:
                    self.switched()
                continue
            wait = tick - self.w.time()
            if not self.pend and self.var("xSchedulerRunning") == 1 and self.var("pxCurrentTCB") == self.var("xIdleTaskHandle"):
                self.go()
                if self.pend:
                    continue
                if now - checked > 0.2:
                    checked = now
                    if bad := self.check():
                        self.log("absturz", bad)
                        raise Reboot("Speicher zerstoert")
                if self.w.fast and self.var("xNextTaskUnblockTime") - self.var("xTickCount") > 1:
                    # Zeitraffer: bis kurz vor die naechste Aufgabe springen, wie vTaskStepTick
                    n = min(self.var("xNextTaskUnblockTime") - self.var("xTickCount") - 1, 100)
                    n = max(0, min(n, int((min(d.due() for d in self.dev) - self.w.now()) * 1000)) if any(d.due() < math.inf for d in self.dev) else n)
                    self.w32(self.sym["xTickCount"], self.var("xTickCount") + n)
                    self.w.skipped += n / 1000
                    tick = self.w.time()
                elif wait > 0.0002 and not self.w.fast:
                    self.idle += wait
                    wait = max(0, tick - self.w.time())
                    time.sleep(wait)
                    self.w.mark += wait
                    self.w.time(0.001)
                elif self.w.fast:
                    self.w.skipped += max(0, wait)
                    tick = self.w.time()
            else:
                # auch im Rueckstand etwas rechnen, sonst kommt vor lauter Uhrticks keine Aufgabe mehr voran
                self.go(max(wait, 0), share=0.0006)

    def go(self, sec=0.05, count=0, share=0):
        """rechnet sec Sekunden lang, aber mindestens share Sekunden Rechenzeit"""
        pc = self.get("PC")
        self.intr = self.fault = self.last = None
        used = time.clock_gettime(self.clock)
        self.loops, self.until, self.share = 0, time.time() + sec, used + share
        self.slice = self.until, used
        try:
            self.u.emu_start(pc | 1, 0xFFFFFFF0, count=count)
        except self.U.UcError as e:
            if self.intr is None and self.fault is None:
                self.fault = Crash(str(e))
        self.slice = None
        pc = self.get("PC")
        if self.last and pc < 0xFFFFFF00 and not self.fault:
            x = self.access()
            if x and x[:2] == self.last[:2]:
                if not x[1]:
                    self.set(f"R{x[2]}", self.last[2])
                pc += x[3]
                self.set("PC", pc)
        if self.trap and not self.fault:
            if pc == self.trap[0]:
                self.trap[1]()
                self.skip = pc, self.get("SP")
            self.trap = None
        if self.fault:
            if isinstance(self.fault, Reboot):
                raise self.fault
            self.log("absturz", f"{self.fault}, " + self.state())
            self.enter(3)       # rescue.c merkt sich die Stelle und startet neu
        elif pc >= 0xFFFFFF00:
            self.leave(pc | 1)
        elif self.intr == 2 and pc - 2 in self.svc:
            self.replaced(pc - 2)
        elif self.intr == 2:
            self.enter(11)
        elif self.intr is not None:
            self.log("absturz", f"Ausnahme {self.intr}, " + self.state())
            self.enter(3)

    def state(self):
        pc, lr = self.get("PC"), self.get("LR")
        t = self.var("pxCurrentTCB")
        name = self.mem(t + 52, 16).split(b"\0")[0].decode("latin1") if t and 0x100000 <= t < 0x20020000 else "Start"
        st = self.mem(self.get("SP"), 256) if 0x100000 <= self.get("SP") < 0x2001FF00 else b""
        calls = [self.where(v & ~1) for v in struct.unpack(f"<{len(st) // 4}I", st) if v & 1 and (0x100000 < v < 0x120000 or XIP < v < XIP + 0x100000)]
        return f"Aufgabe {name}, PC {self.where(pc)}, LR {self.where(lr & ~1)}, davor {', '.join(calls[:12])}"

    def w_xPortStartScheduler(self):
        if self.get("CONTROL") & 4:
            self.log("absturz", "FPU benutzt, bevor FreeRTOS sie einschaltet")
        self.w32(self.sym["xTickCount"], self.w.ticks)      # Stand der Uhr beim Start

    # ---- Stapel und Speicher messen

    def switched(self):
        t = self.var("pxCurrentTCB")
        if t not in self.tasks and t not in self.gone:
            self.tasks[t] = self.mem(t + 52, 16).split(b"\0")[0].decode("latin1"), self.r32(t + 48)

    def w_xTaskCreate(self):
        self.stacks[self.s(self.arg(1))] = 4 * (self.arg(2) & 0xFFFF)
        self.gone.clear()

    def w_vTaskDelete(self):
        self.look()
        t = self.arg(0) or self.var("pxCurrentTCB")
        self.tasks.pop(t, None)
        self.gone.add(t)

    def look(self):
        for name, base in self.tasks.values():
            size = self.stacks.get(name, 1024)
            b = self.mem(base, size)
            used = size - (len(b) - len(b.lstrip(b"\xa5")))
            old = self.w.stack.get(name, (0, 0))
            self.w.stack[name] = max(old[0], used), size
        if "xFreeBytesRemaining" in self.sym:
            self.w.heap = self.var("xFreeBytesRemaining"), self.var("xMinimumEverFreeBytesRemaining")

    def check(self):
        """Sind die Verwaltung des Speichers und die Listen von FreeRTOS heil? Nur, wenn gerade nichts laeuft."""
        for a, e in (("_heap_start", "_heap_end"), ("_heap_2_start", "_heap_2_end")):
            a, e = self.sym[a] + 7 & ~7, self.sym[e]
            d, i, last = self.mem(a, e - a), 0, 0
            while n := struct.unpack_from("<I", d, i + 4)[0] & 0x7FFFFFFF:
                if n % 8 or i + n + 8 > len(d):
                    return f"Speicherblock bei {a + i:#x} zerstoert ({d[i:i + 8].hex()}), davor {a + last:#x}"
                i, last = i + n, i
            if i < len(d) - 24:
                return f"Speicherblock bei {a + i:#x} zerstoert, davor {a + last:#x}"
        for t, (name, _) in self.tasks.items():
            for item, what in (t + 4, "Zustand"), (t + 24, "Ereignis"):
                l = self.r32(item + 16)
                if l:
                    p, seen = l + 8, []
                    while p not in seen and len(seen) < 40:
                        seen.append(p)
                        p = self.r32(p + 4)
                    if p != l + 8 or item not in seen or len(seen) != self.r32(l) + 1 or self.r32(l + 8) != 0xFFFFFFFF:
                        return f"Liste {l:#x} von {name} ({what}) zerstoert: {self.r32(l)} Eintraege, {[hex(x) for x in seen[:6]]}"
        return None

    # ---- WLAN: fake_wlan.c ruft diese Funktionen

    def h_emu_rx(self):
        d = self.w.receive()
        if d is None:
            return 0
        to, frame = d
        self.u.mem_write(self.arg(0), struct.pack("<BBH", 0, to, len(frame)) + frame)
        self.w32(self.arg(2), to)
        return 4 + len(frame)

    def h_emu_tx(self):
        self.w.sent(self.arg(2), self.mem(self.arg(0), self.arg(1)))

    def h_emu_wait(self):
        return 50 if self.w.fast else 2

    def h_emu_event(self):
        return self.w.event()

    def h_emu_call(self):
        self.w.called(self.s(self.arg(0)), self.mem(self.arg(1), self.arg(2)))

    # ---- Flash

    def fail(self, text):
        self.fault = Crash(text)
        self.u.emu_stop()

    def may(self, a, n):
        """nur Einstellungen, Partitionstabellen und die andere Bank"""
        other = A_START + B_START - self.bank
        size = bank_size(self.w.flash)
        tones = 0x200000 if size == BANK else 0x3C0000
        if not any(x <= a <= a + n <= x + s for x, s in ((0x4000, 0x2000), (PSM, 0x4000), (other, size), (tones, FLASH - tones))):
            self.fail(f"Schreiben im Flash bei {a:#x}, {n} Bytes")

    # ---- uebrige Treiber

    def h_CRC_Calculate(self):
        return crc(self.mem(self.arg(0), self.arg(1)))

    def h_PMU_GetLastResetCause(self):
        return self.w.cause

    def h_GPIO_ReadPinLevel(self):
        return {5: self.w.button}.get(self.arg(0), 0)

    def h_gpt_drv_pwm(self):
        self.log("pwm", [self.arg(1), self.arg(2), self.arg(3)])

    def w_wmprintf(self):
        i = iter(range(1, 12))

        def f(m):
            v = self.arg(next(i))
            return self.s(v) if m[1] == "s" else chr(v) if m[1] == "c" else f"{v:x}" if m[1] in "xp" else str(v - (v >> 31 << 32) if m[1] == "d" else v)
        t = re.sub(r"%[-0-9.]*l?([dusxcp])", f, self.s(self.arg(0))).strip()
        if t:
            self.log("text", t)

    def h_WDT_Init(self):
        # 2^(16 + n) Takte mit 50 MHz, DGW_WDT = kuerzere Zeit fuer Tests
        self.wdt_time = float(os.environ.get("DGW_WDT") or 2 ** (16 + self.mem(self.arg(0), 1)[0]) / 50e6)

    def h_WDT_Enable(self):
        self.wdt, self.fed = True, self.w.now()

    def h_WDT_RestartCounter(self):
        self.fed = self.w.now()

    # Lichtsensor: w.light bei Verstaerkung 1, mit dem Flackern einer Lampe. Der Treiber des SDK laeuft mit,
    # nur die Register fehlen. Im Dunkeln misst der Chip knapp unter null, oben hoert er erst ueber 32767 auf
    # (am Geraet gesehen: 35306). Das genaue Ende ist eine Annahme.
    gain, adc_on, adc_n = 1, False, 0

    def h_ADC_Init(self):
        self.gain = self.mem(self.arg(1) + 2, 1)[0]     # adcGainSel

    def h_ADC_Enable(self):
        self.adc_on = True

    def h_ADC_Disable(self):
        self.adc_on = False

    def h_ADC_GetStatus(self):
        return 1

    def h_ADC_GetConversionResult(self):
        self.adc_n += 1
        v = self.w.light * (1 + (self.adc_n % 21 - 10) / 100) * 2 ** self.gain / 2 - 15 if self.adc_on else 0
        return min(int(v), 36000) & 0xffff

    def h_CLK_GetSystemClk(self):
        return 200000000

    def h_GPIO_WritePinOutput(self):
        if self.arg(0) < 2:
            self.w.zigbee.pin(self.arg(0), self.arg(1))


class World:
    """Alles um den Chip herum: Flash, Netz, Router, Taste. Ueberlebt Neustarts."""

    def __init__(self, flash, images, out, commands=None, wlans=None, pcm=None, lost=None):
        self.flash, self.images, self.out, self.commands = flash, images, out, commands
        self.wlans = wlans or {}        # {Name: Passwort}
        self.nvram = bytes(0x1000)
        self.fast, self.skipped, self.ticks = False, 0.0, 0
        self.lost, self.last = types.SimpleNamespace(value=0.0) if lost is None else lost, 0.0    # so viele Sekunden stand die Uhr
        self.clock = None
        self.mark = self.used = 0
        self.cause, self.button, self.light = 0, 1, 0
        self.stack, self.heap = {}, None
        self.writes = 0
        self.pcm_file = open(pcm, "ab") if pcm else None
        self.tap = {0: tap(STA, PC), 1: tap(AP, AP_PC)}
        self.dhcp = {"on": True, "lease": 86400}
        self.zigbee = Zigbee(self)
        self.power()

    def now(self):
        self.last = max(self.last, self.time() + self.skipped)
        return self.last

    def time(self, late=None):
        """Die Uhr des Rechners, ohne die Zeit, in der andere Programme den Prozessor hatten. So merkt das
        Geraet nichts von ihnen. late: so spaet darf es nach dem Schlafen sein"""
        now, used = time.time(), time.clock_gettime(self.clock) if self.clock else 0
        x = now - self.mark - (used - self.used)
        if late is not None and x < late or not self.clock:
            x = 0
        elif x > 0:
            self.lost.value += x
        self.mark, self.used = now, used
        return now - self.lost.value

    def power(self):
        self.rx, self.events = collections.deque(), []
        self.linked = self.uap = False
        self.t0 = self.reported = time.time()

    def log(self, kind, data):
        self.out((kind, data))

    def pcm(self, d):
        if self.pcm_file:
            self.pcm_file.write(d)
            self.pcm_file.flush()

    def run(self):
        """bis zum Ende: startet nach jedem Neustart die Firmware, die an der Reihe ist"""
        try:
            while True:
                bank = self.active()
                d = bytes(self.flash[bank:bank + bank_size(self.flash)])
                axf = next((a for b, a in self.images.items() if d.startswith(b)), None)
                m = re.search(rb"DGNWG02LM Firmware ([\w.-]+(?: minimal| initial)?)", d)
                self.log("start", {"bank": "A" if bank == A_START else "B", "version": m[1].decode() if m else None, "grund": self.cause})
                if not axf:
                    self.log("fremd", "Firmware ohne .axf, hier endet der Emulator")
                    return
                c = Chip(self, axf, bank)
                try:
                    c.run()
                except Reboot as e:
                    c.alive = 0
                    self.log("neustart", str(e))
                    self.cause = 32 if "Watchdog" in str(e) else 1 << 17
                    self.nvram = c.mem(0x480C0000, 0x1000)
                self.power()
        except Exception:
            self.log("absturz", traceback.format_exc())

    def active(self):
        """Welche Bank ist dran? Der Startcode nimmt die neuere Partitionstabelle und die neuere
        Firmware darin. Der Firmware hinterlaesst er seine Wahl bei 0x480C0024: Bit 0-1 die Bank, Bit 8 die Tabelle."""
        best = None
        for slot in (0x4000, 0x5000):
            magic, _, n, gen, c = struct.unpack_from("<4sHHII", self.flash, slot)
            body = bytes(self.flash[slot + 16:slot + 16 + 24 * n]) if n < 100 else b""
            if magic == b"WMPT" and crc(bytes(self.flash[slot:slot + 12])) == c and struct.unpack_from("<I", self.flash, slot + 16 + 24 * n)[0] == crc(body):
                if best is None or gen > best[0]:
                    best = gen, [struct.unpack_from("<BB8sxxIII", body, 24 * i) for i in range(n)], slot
        banks = [e for e in best[1] if e[2].startswith(b"appfw")]
        i = max(range(len(banks)), key=lambda i: banks[i][5])
        self.nvram = self.nvram[:0x24] + struct.pack("<I", i | (0x100 if best[2] == 0x5000 else 0)) + self.nvram[0x28:]
        return banks[i][3]

    def step(self, chip):
        """nach jeder Scheibe: Befehle vom Test, ab und zu ein Bericht"""
        now = time.time()
        if now - self.reported > 1:
            self.reported = now
            if not chip.idle and not self.fast:
                self.log("beschaeftigt", chip.state())
            self.log("stand", {"stapel": self.stack, "heap": self.heap, "leerlauf": round(chip.idle, 2), "gesperrt": round(chip.late, 3), "flash": hashlib.sha256(bytes(self.flash[A_START:A_START + BANK])).hexdigest()[:16], "schreiben": self.writes, "ticks": chip.var("xTickCount"), **{n: chip.var(n) for n in os.environ.get("DGW_VAR", "").split()}})
            chip.idle = chip.late = 0
        while self.commands is not None and not self.commands.empty():
            k, v = self.commands.get()
            if k == "event":
                if v == 3:
                    self.linked = False
                self.later(0, v)
            elif k == "frame":
                self.rx.append(v)
            elif k == "dhcp":
                self.dhcp.update(v)
            elif k == "wlans":
                self.wlans = v
            elif k == "button":
                self.button = v
            elif k == "fast":
                self.fast = v
            elif k == "light":
                self.light = v
            elif k == "ticks":
                self.ticks = v
            elif k == "reset":
                raise Reboot(v)
            elif k == "flash":
                self.log(k, bytes(self.flash))
            elif k == "zigbee-flash":
                self.log(k, bytes(self.zigbee.flash))
            elif k == "zigbee-pins":
                self.log(k, tuple(self.zigbee.pins))
            elif k == "zigbee-net":
                self.zigbee.net = v
            elif k == "zigbee-ack":
                self.zigbee.ack = v
            elif k == "zigbee-stumm":
                self.zigbee.hangs = v
            elif k == "zigbee-fehler":
                self.zigbee.next = v
            elif k == "speicher":
                self.log(k, (chip.mem(0x20000000, 0x20000), chip.mem(0x100000, 0x60000), chip.mem(0x480C0000, 0x1000)))

    # ---- Netz

    def later(self, sec, what):
        self.events.append((self.now() + sec, what))

    def event(self):
        for e in self.events:
            if self.now() >= e[0]:
                self.events.remove(e)
                return e[1]
        return 0

    def called(self, what, data):
        if what == "wlan_connect":
            ssid, key, sec = data.decode("utf8", "replace").rsplit("|", 2) if data.count(b"|") > 1 else ("", "", "")
            ok = self.wlans.get(ssid) == key
            self.log("verbinden", {"bekannt": ok, "art": sec})
            self.linked = ok
            self.later(0.5, 2 if ok else 5)
            return
        self.log(what, data)
        if what == "wlan_init":
            self.later(0.3, 1)
        elif what == "wlan_start_network":
            self.uap = True
            self.later(0.2, 4)

    def receive(self):
        if self.rx:
            return self.rx.popleft()
        for i, fd in self.tap.items():
            try:
                d = os.read(fd, 1600)
            except BlockingIOError:
                continue
            if self.uap if i else self.linked:
                return i, d
        return None

    def sent(self, to, f):
        if not (self.uap if to else self.linked):
            return
        os.write(self.tap[to], f)
        if f[12:14] != b"\x08\0" or f[23] != 17:
            return
        port = struct.unpack_from(">H", f, 36)[0]
        if port == 67 and not to:
            self.router(f[42:])
        elif to and struct.unpack_from(">H", f, 34)[0] == 67:
            self.log("dhcp-antwort", f[42:])
        elif port == 5353 and b"\x0dhomeassistant\x05local\0\0\x01" in f[42:] and not f[44] & 0x80:
            self.rx.append((0, self.udp((PC, 5353), ("224.0.0.251", 5353), b"\0\0\x84\0\0\0\0\x01\0\0\0\0\x0dhomeassistant\x05local\0\0\x01\x80\x01\0\0\0\x78\0\x04" + socket.inet_aton(PC))))

    @staticmethod
    def udp(src, dst, d):
        ip = struct.pack(">BBHHHBBH4s4s", 0x45, 0, 28 + len(d), 0, 0, 64, 17, 0, socket.inet_aton(src[0]), socket.inet_aton(dst[0]))
        s = sum(struct.unpack(">10H", ip))
        s = ~((s & 0xFFFF) + (s >> 16)) & 0xFFFF
        to = b"\xff" * 6 if dst[0] == "255.255.255.255" else b"\x01\0\x5e\0\0\xfb" if dst[0][0] == "2" else MAC
        return to + bytes.fromhex("020000000077") + b"\x08\0" + ip[:10] + struct.pack(">H", s) + ip[12:] + struct.pack(">HHHH", src[1], dst[1], 8 + len(d), 0) + d

    def router(self, q):
        """DHCP-Server im Heimnetz"""
        o, i = {}, 240
        while i < len(q) and q[i] != 255:
            if q[i]:
                o[q[i]] = q[i + 2:i + 2 + q[i + 1]]
                i += 1 + q[i + 1]
            i += 1
        kind = o[53][0]
        self.log("dhcp", {"art": {1: "suchen", 3: "anfordern", 7: "zurueckgeben"}.get(kind, kind), "name": o.get(12, b"").decode()})
        if not self.dhcp["on"] or kind not in (1, 3):
            return
        lease = self.dhcp["lease"]
        a = bytes((2, 1, 6, 0)) + q[4:12] + bytes(4) + socket.inet_aton(GW) + bytes(8) + q[28:44] + bytes(192) + b"\x63\x82\x53\x63"
        a += bytes((53, 1, 2 if kind == 1 else 5)) + b"\x36\x04" + socket.inet_aton(PC) + b"\x33\x04" + struct.pack(">I", lease)
        a += b"\x3a\x04" + struct.pack(">I", lease // 2) + b"\x3b\x04" + struct.pack(">I", lease * 7 // 8)
        a += b"\x01\x04\xff\xff\xff\0\x03\x04" + socket.inet_aton(PC) + b"\x06\x04" + socket.inet_aton(PC) + b"\xff"
        self.rx.append((0, self.udp((PC, 67), ("255.255.255.255", 68), a)))


def images(out):
    """alle gebauten Images: {Inhalt der .bin: .axf}"""
    r = {}
    for n in os.listdir(out):
        b, a = (os.path.join(out, n, n + e) for e in (".bin", ".axf"))
        if os.path.isfile(b):
            r[open(b, "rb").read()] = a
    return r


if __name__ == "__main__":      # zum Ausprobieren: emu.py <out> <image> [Sekunden]
    img = images(sys.argv[1])
    main = next(b for b, a in img.items() if os.path.basename(a) == sys.argv[2] + ".axf")
    end = time.time() + float((sys.argv[3:] or [20])[0])

    def show(e):
        print(f"{time.time() - T0:7.3f} {e[0]:14} {str(e[1])[:1500]}", flush=True)
        if time.time() > end:
            os._exit(0)
    T0 = time.time()
    if os.environ.get("PROFIL"):
        import cProfile, signal
        p = cProfile.Profile()
        signal.signal(signal.SIGALRM, lambda *a: (p.disable(), p.print_stats("tottime"), os._exit(0)))
        signal.alarm(int(os.environ["PROFIL"]))
        p.enable()
    World(new_flash(main), img, show).run()
