#!/usr/bin/env python3
"""Eintrag und Test fuer tools/swd_diagnose.py.

Eintrag fuer BUILDS ausgeben:  test_diagnose.py <dgw.axf> "<Version>"
Test:                          test_diagnose.py <out>      (wie test_firmware.py, vorher dort der Teil einrichten)
(der Emulator ersetzt einzelne Funktionen im RAM, deshalb nimmt der Test dessen Pruefsumme)
Beim Test laeuft die Firmware im Emulator im WLAN, das Skript liest dann dessen Speicher."""
import asyncio, hashlib, os, re, shutil, subprocess, sys, tempfile, time

HERE = os.path.dirname(os.path.abspath(__file__))
TOOLS = os.path.join(HERE, "../../tools")
NAMES = ("pxReadyTasksLists xDelayedTaskList1 xDelayedTaskList2 xPendingReadyList xSuspendedTaskList pxCurrentTCB last "
         "xTickCount uxCurrentNumberOfTasks uxSchedulerSuspended uxCriticalNesting setup_mode wifi_up link_up status_mode "
         "dev_ip dev_id heap_low seen crash").split()


def entry(axf, version, code=None):
    def run(*a):
        return subprocess.run(a, capture_output=True, text=True, check=True).stdout
    nm = run("arm-none-eabi-nm", axf)
    # "last" gibt es auch im Teil fuer die Zeit, dort liegt es in .data
    sym = {n: int(re.search(rf"^([0-9a-f]+) {'[bB]' if n == 'last' else '[bBdD]'} {n}$", nm, re.M)[1], 16) for n in NAMES}
    sec = run("arm-none-eabi-readelf", "-SW", axf)
    a, off, n = (int(x, 16) for x in re.search(r" \.init\s+\w+\s+([0-9a-f]+) ([0-9a-f]+) ([0-9a-f]+)", sec).groups())
    start, _, length = (int(x, 16) for x in re.search(r" \.text\s+\w+\s+([0-9a-f]+) ([0-9a-f]+) ([0-9a-f]+)", sec).groups())
    assert a == 0x100000
    sym.update(von=start, bis=start + length, neu=1)
    code = (code or open(axf, "rb").read()[off:])[:n]
    return "    %r: (%r, 0x%x, {\n        %s}),\n" % (version, hashlib.sha256(code[0x200:]).hexdigest(), n, ", ".join(
        "%r: %s" % (k, v if k == "neu" else hex(v)) for k, v in sym.items()))


FAKE = '''
import struct, sys
m = {0x20000000: "ram", 0x100000: "code", 0x480c0000: "nv"}
for l in open(sys.argv[2]):
    assert "flash write" not in l and "erase" not in l
    w = l.strip().removeprefix("catch {").rstrip("}").split()
    if w[:1] == ["dump_image"]:
        a, n = int(w[2], 16), int(w[3], 16)
        b = open(m[a], "rb").read() if a in m else struct.pack("<I", 0x1f002501)
        assert len(b) == n
        open(w[1], "wb").write(b)
'''


async def test():
    import test_firmware as N
    d = await N.configured()
    N.expect(await N.joined(d), "im Heimnetz")
    await N.sleep(3)
    ram, code, nv = await d.flash("speicher")
    t = tempfile.mkdtemp()
    try:
        s = open(os.path.join(TOOLS, "swd_diagnose.py")).read()
        with open(t + "/swd_diagnose.py", "w") as f:
            f.write(s.replace("BUILDS = {\n", "BUILDS = {\n" + entry(os.path.join(N.OUT, "dgw-emu/dgw-emu.axf"), "Test", code), 1))
        shutil.copyfile(os.path.join(TOOLS, "swd_basis.py"), t + "/swd_basis.py")
        for n, b in (("ram", ram), ("code", code), ("nv", nv)):
            open(os.path.join(t, n), "wb").write(b)
        with open(t + "/openocd", "w") as f:
            f.write("#!" + sys.executable + FAKE)
        os.chmod(t + "/openocd", 0o755)
        r = subprocess.run([sys.executable, t + "/swd_diagnose.py"], env=dict(os.environ, OPENOCD=t + "/openocd"), capture_output=True, text=True, cwd=t)
        x = open(t + "/diagnose.txt").read() if os.path.exists(t + "/diagnose.txt") else ""
        print(x, r.stderr[-2000:])
        N.expect("Firmware Test" in x and "Absturz-Merker: 214e5552" in x, "Firmware erkannt, Merker: laeuft")
        N.expect(f"IP-Adresse {N.emu.GW}, MAC endet auf " in x and "WLAN 1/1" in x, "Adresse und WLAN")
        names = re.findall(r"^(\S.*?) +(?:bereit|wartet|wird).*Stapel frei (\d+)\n    PC ([0-9a-f]+) LR ([0-9a-f]+)", x, re.M)
        want = {"IDLE", "alive", "api", "led", "lwip", "main", "mdns", "sensor", "stream", "web", "wlan", "wlcmgr"}
        N.expect(want - {"main", "wlan", "wlcmgr"} <= {n[0] for n in names}, "alle Aufgaben: " + " ".join(n[0] for n in names))
        n = int(re.search(r"Aufgaben (\d+)", x)[1])
        N.expect(n == len(names), f"Zahl der Aufgaben stimmt: {n}")
        code_at = lambda a: 0x1f000000 <= a < 0x1f100000 or 0x100000 <= a < 0x103000
        N.expect(all(code_at(int(p, 16)) and code_at(int(l, 16) & ~1) for _, _, p, l in names if int(l, 16)), "jede steht an einer Stelle im Programm")
        N.expect("[dgw] verbunden, IP" in x and N.NET.encode() not in x.encode() and N.KEY not in x, "letzte Ausgaben, ohne WLAN-Daten")
    finally:
        shutil.rmtree(t)
    print("FEHLER" if N.FAILS else "ALLES OK: diagnose", flush=True)
    os._exit(bool(N.FAILS))


if __name__ == "__main__":
    if len(sys.argv) > 2 and sys.argv[1].endswith(".axf"):
        print(entry(sys.argv[1], sys.argv[2]), end="")
    else:
        sys.argv = [sys.argv[0], sys.argv[1], "diagnose"]
        asyncio.run(test())
