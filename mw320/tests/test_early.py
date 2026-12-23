#!/usr/bin/env python3
"""Rueckfall, wenn die Firmware schon beim Start stirbt (src/early.c): Der Emulator macht sie an einer
Stelle kaputt, dann muss sie von selbst in die andere Bank wechseln.

Aufruf: test_early.py <out> [andere.bin]     (root, unicorn, vorher make EMU=1 und make EMU=1 INITIAL=1)
andere.bin: fertige Firmware fuer die andere Bank, zum Beispiel eine aeltere."""
import concurrent.futures, os, subprocess, sys, time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
FAILS = []


def child(out, case, other):
    """ein Geraet, schreibt zum Schluss alles nach stdout"""
    import emu
    img = emu.images(out)
    of = {os.path.basename(a)[:-4]: b for b, a in img.items()}
    second = {"gleich": of["dgw-emu"], "leer": None, "defekt": of["dgw-initial-emu"][:-2000] + b"\0" * 2000}.get(
        other) if other in ("gleich", "leer", "defekt") else of["dgw-initial-emu"] if other == "initial" else open(other, "rb").read()
    flash = emu.new_flash(of["dgw-emu"], second)
    before = bytes(flash)
    starts, w = [], None

    def text():
        """die Ausgabe im Speicher, der Neustarts ueberlebt"""
        m = w.nvram[0x800:]
        n = int.from_bytes(m[4:8], "little")
        t = m[8:8 + 2032]
        return (t[n % 2032:] + t[:n % 2032] if n >= 2032 else t[:n]).decode("latin1")

    def show(e):
        if e[0] == "start":
            starts.append((e[1]["bank"], e[1]["version"], round(clock(), 1)))
        if e[0] == "fremd" or clock() > float(os.environ["DGW_SEK"]) or e[0] == "stand" and starts[-1][0] == "A" and other == "initial":
            changed = [hex(a) for a in range(0, len(flash), 4096) if flash[a:a + 4096] != before[a:a + 4096]]
            print(repr({"starts": starts, "text": text(), "geaendert": changed, "schreiben": w.writes}), flush=True)
            os._exit(0)
    T0 = time.time()

    def clock():
        """nach der Uhr des Geraets, sie geht auf einem langsamen Rechner langsamer"""
        return time.time() - T0 - (w.lost.value if w else 0)
    w = emu.World(flash, img, show, None, {})
    flash = w.flash
    w.run()


def run(case, other, sec=20, prio="f0", wdt="1"):
    env = dict(os.environ, DGW_KAPUTT=f"dgw-emu:{case}" if case else "", DGW_SEK=str(sec), DGW_WDT=wdt, DGW_PRIO=prio, DGW_NR=str(run.nr % 10))
    run.nr += 1
    p = subprocess.run([sys.executable, "-W", "ignore", __file__, "--kind", OUT, case or "-", other], capture_output=True, text=True, env=env, timeout=5 * sec + 60)
    try:
        return eval(p.stdout.strip().splitlines()[-1])
    except Exception:
        return {"starts": [], "text": p.stdout[-500:] + p.stderr[-1500:], "geaendert": [], "schreiben": -1}


run.nr = 0


def expect(ok, what, r):
    print(("  ok   " if ok else "  FEHLER ") + what + ("" if ok else "\n" + repr(r)[:3000]), flush=True)
    if not ok:
        FAILS.append(what)


if len(sys.argv) > 1 and sys.argv[1] == "--kind":
    child(*sys.argv[2:])
    sys.exit()

OUT, OTHER = sys.argv[1], sys.argv[2] if len(sys.argv) > 2 else "initial"
PLACES = ["CLK_Init", "boot_init", "heap_start", "vTaskStartScheduler", "log_start", "netz_start", "wmstdio_init",
          "app_psm_init", "part_init", "cfg_load", "led_init"]
# (Beschreibung, Aufruf, Pruefung), DGW_NUR=<Text> nimmt nur die mit diesem Text
jobs = []
for place in PLACES:
    for how in ("stuerzt", "haengt"):
        first = place in PLACES[:2]
        jobs.append((f"{place} {how}", (f"{place}:{how}", OTHER, 25), lambda r, n=7 if first else 4:
                     [s[0] for s in r["starts"]] == ["B"] * n + ["A"] and "Rueckfall" in r["text"]
                     and "andere Bank aktiv" in r["text"] and set(r["geaendert"]) <= {"0x4000", "0x5000"} | PSM))
PSM = {hex(a) for a in range(0x6000, 0xA000, 0x1000)}
two = lambda r: len(r["starts"]) > 100 and sum(a[0] != b[0] for a, b in zip(r["starts"], r["starts"][1:])) == 20
jobs += [("beide Baenke kaputt: 20 Wechsel, dann nicht mehr", ("heap_start:stuerzt", "gleich", 50), two),
         ("andere Bank leer: bleibt", ("heap_start:stuerzt", "leer", 8), lambda r: {s[0] for s in r["starts"]} == {"B"} and not r["geaendert"] and "keine Firmware" in r["text"]),
         ("andere Bank unvollstaendig: bleibt", ("heap_start:stuerzt", "defekt", 8), lambda r: {s[0] for s in r["starts"]} == {"B"} and not r["geaendert"] and "keine Firmware" in r["text"])]
for prio in ("e0", "f0"):
    jobs.append((f"gesund, Vorrang {prio}: ein Start, kein Wechsel, Watchdog wird bedient",
                 ("", OTHER, 16, prio, "7"), lambda r: len(r["starts"]) == 1 and not set(r["geaendert"]) - PSM))

jobs = [j for j in jobs if os.environ.get("DGW_NUR", "") in j[0]]

with concurrent.futures.ThreadPoolExecutor(int(os.environ.get("DGW_JOBS", 4))) as pool:
    work = [(what, check, pool.submit(run, *args)) for what, args, check in jobs]
    for what, check, f in work:
        r = f.result()
        expect(check(r), what + (f" ({r['starts'][-1][2]} s bis zum letzten Start)" if r["starts"] else ""), r)
print("ALLES OK" if not FAILS else f"{len(FAILS)} FEHLER: {FAILS}")
sys.exit(bool(FAILS))
