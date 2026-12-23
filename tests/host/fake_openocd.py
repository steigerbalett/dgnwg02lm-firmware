"""Nachgebautes OpenOCD fuer die Tests der SWD-Skripte: Flash als Datei, Loeschbloecke von 64 KB,
dazu der Chip mit seinem Flash-Controller (unicorn), der tools/schnell/lesen.c wirklich ausfuehrt.
Umgebung: FLASH = Datei, FAILFILE = wenn es sie gibt, geht ein Schreibvorgang schief,
SPEED = 1 (schnelles Lesen geht), 0 (Programm bleibt haengen), falsch (liest Unsinn, ohne es zu merken),
spaeter (geht beim ersten Mal, danach nicht mehr); ABBRUCH = Adresse, bei der nach dem Loeschen
jemand Strg+C drueckt; LOG = Datei, in der steht, was gelesen und geschrieben wurde."""
import os, signal, struct, sys
F, B = os.environ["FLASH"], 0x10000
SPEED = os.environ.get("SPEED", "1")
flash = bytearray(open(F, "rb").read())
fail = os.environ.get("FAILFILE")
ram = bytearray(b"\xa5" * 0x20000)      # nach dem Einschalten steht irgendetwas darin


def log(*a):
    if os.environ.get("LOG"):
        open(os.environ["LOG"], "a").write(" ".join(map(str, a)) + "\n")


def run(pc):
    from unicorn import Uc, UC_ARCH_ARM, UC_MODE_THUMB, UC_MODE_MCLASS, UC_HOOK_INTR, UcError
    u = Uc(UC_ARCH_ARM, UC_MODE_THUMB | UC_MODE_MCLASS)
    u.mem_map(0x20000000, 0x20000)
    u.mem_write(0x20000000, bytes(ram))
    r = {0: 0x50, 4: 0x1C00, 0x1C: 0, 0x20: 0, 0x14: 0, 0x10: 0}
    st = {"at": None, "left": 0, "lag": 0}

    def rd(uc, o, size, _):
        assert size == 4, "Register nur mit 32 Bit"
        if o == 0:                      # manchmal ist das naechste Byte noch nicht da
            st["lag"] = (st["lag"] + 1) % 5
            empty = st["at"] is None or not st["left"] or (st["lag"] == 0 and SPEED != "x")
            return (r[0] & ~0x12) | 2 | (0x10 if empty else 0)
        if o == 0xC:
            assert st["left"] > 0, "zu viel gelesen"
            b = flash[st["at"]]
            st["at"] += 1
            st["left"] -= 1
            return b ^ (0x5A if SPEED == "falsch" and st["left"] % 7 == 0 else 0)
        return r[o]

    def wr(uc, o, size, v, _):
        assert size == 4 and o in r, "unbekanntes Register"
        if o == 4:
            v &= ~(1 << 9)              # Puffer geleert
            if v & 1 << 15:
                assert r[0] & 1 and r[0x10] == 3 and r[0x1C] == 0x31 and not v & (7 << 10 | 1 << 13), "nur Lesen erlaubt"
                st["at"], st["left"] = r[0x14], r[0x20]
                v &= ~(1 << 15)
        r[o] = v

    u.mmio_map(0x46010000, 0x1000, rd, None, wr, None)
    u.hook_add(UC_HOOK_INTR, lambda uc, no, _: uc.emu_stop())
    u.emu_start(pc | 1, 0, 0, 0)
    ram[:] = u.mem_read(0x20000000, 0x20000)


runs = 0
for l in open(sys.argv[2]):
    w = l.split()
    if w[:2] == ["flash", "read_bank"]:
        o, n = int(w[4], 16), int(w[5], 16)
        open(w[3], "wb").write(flash[o:o + n])
        log("langsam", o, n)
    elif w[:3] == ["flash", "write_image", "erase"]:
        d = open(w[3], "rb").read()
        o = int(w[4], 16)
        a, e = o // B * B, -(-(o + len(d)) // B) * B
        flash[a:e] = b"\xff" * (e - a)
        if os.environ.get("ABBRUCH") == w[4]:
            open(F, "wb").write(flash)
            os.kill(os.getppid(), signal.SIGINT)
            sys.exit(1)
        flash[o:o + len(d)] = d
        log("schreiben", o, len(d))
        if fail and os.path.exists(fail):
            flash[o + 0x5001] ^= 1
            os.remove(fail)
        open(F, "wb").write(flash)
    elif w[:1] == ["load_image"]:
        d = open(w[1], "rb").read()
        o = int(w[2], 16) - 0x20000000
        ram[o:o + len(d)] = d
    elif w[:1] == ["mww"]:
        struct.pack_into("<I", ram, int(w[1], 16) - 0x20000000, int(w[2], 16))
    elif w[:1] == ["resume"]:
        o, n = struct.unpack_from("<II", ram, 0x10400)
        if SPEED == "0" or (SPEED == "spaeter" and o >= 0x1000):
            print("timed out while waiting for target halted")
            sys.exit(1)
        run(int(w[1], 16))
        log("schnell", o, n)
    elif w[:1] == ["dump_image"]:
        o, n = int(w[2], 16) - 0x20000000, int(w[3], 16)
        open(w[1], "wb").write(ram[o:o + n])
