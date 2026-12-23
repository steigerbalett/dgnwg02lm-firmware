"""Signatur: tools/signieren.py gegen die echte sign.c.  Aufruf: test_sign.py <test_sign>   (pip install cryptography)"""
import os, shutil, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
FAILS = []


def expect(ok, text):
    print("ok:  " if ok else "FAIL:", text)
    if not ok:
        FAILS.append(text)


with tempfile.TemporaryDirectory() as t:
    # eine Kopie, damit der Schluessel des Tests nicht im Repo landet
    os.makedirs(t + "/repo/tools"), os.makedirs(t + "/repo/app/src"), os.makedirs(t + "/geheim")
    shutil.copy(os.path.join(HERE, "../../tools/signieren.py"), t + "/repo/tools")
    pem = ""

    def tool(*a, env=None):
        r = subprocess.run([sys.executable, t + "/repo/tools/signieren.py", *a], capture_output=True, text=True, env={**os.environ, "SIGNIERSCHLUESSEL": pem} if env is None else env)
        return r.returncode, r.stdout + r.stderr

    c, o = tool("schluessel", t + "/repo/tools")
    expect(c and "ausserhalb" in o and not os.path.exists(t + "/repo/tools/gateway-signatur.pem"), "kein privater Schluessel im Repo")
    c, o = tool("schluessel", t + "/geheim")
    secret = t + "/geheim/gateway-signatur.pem"
    expect(not c and os.stat(secret).st_mode & 0o77 == 0, "Schluesselpaar erzeugt")
    expect(tool("schluessel", t + "/geheim")[0], "ein vorhandener Schluessel wird nicht ueberschrieben")
    head = open(t + "/repo/app/src/sign_key.h").read()
    key = bytes(int(x, 16) for x in head[head.index("{"):].replace(",", " ").split() if x.startswith("0x")).hex()
    expect(len(key) == 130 and key.startswith("04") and "PRIVATE" not in head, "sign_key.h enthaelt nur den oeffentlichen Schluessel")
    fw = os.urandom(300001)
    names = []

    def file(name, data):
        names.append(f"{t}/{name}")
        open(names[-1], "wb").write(data)
        return names[-1]

    a = file("dgw.bin", fw)
    expect(tool("signieren", a)[0], "ohne Secret keine Signatur")
    expect(tool("pruefen", a) == (1, f"{a}: nicht signiert\n"), "nicht signiert")
    pem = open(secret).read()
    c, o = tool("signieren", a)
    signed = open(a, "rb").read()
    expect(not c and signed[:len(fw)] == fw and len(signed) == len(fw) + 72, "signiert, die Firmware davor bleibt gleich")
    tool("signieren", a)
    again = open(a, "rb").read()
    expect(len(again) == len(signed) and not tool("pruefen", a)[0], "noch einmal signieren ersetzt die Signatur")
    want = [1, 0]
    file("ohne.bin", fw)
    for at in (0, 150000, len(fw) - 1, len(fw) + 8, len(fw) + 40, len(fw) + 71):
        b = bytearray(signed)
        b[at] ^= 1
        want.append(-1)
        file(f"x{at}.bin", b)
        expect(tool("pruefen", names[-1])[0] == 1, f"Bit an Stelle {at} geaendert: falsch")
    want += [0, 0, 0]
    file("leer.bin", b""), file("kurz.bin", b"DGWSIG1\0" + bytes(64)), file("abgeschnitten.bin", signed[:-1])
    want += [-1, -1]
    file("null.bin", fw + b"DGWSIG1\0" + bytes(64)), file("gross.bin", fw + b"DGWSIG1\0" + b"\xff" * 64)
    got = [int(x) for x in subprocess.run([sys.argv[1], key, *names], capture_output=True, text=True).stdout.split()]
    expect(got == want, f"sign.c auf dem Gateway sieht dasselbe: {got}")
    os.remove(secret), tool("schluessel", t + "/geheim")
    expect(tool("signieren", a)[0] and open(a, "rb").read() == again, "fremder Schluessel: signiert nicht")
    pem = open(secret).read()
    b = file("fremd.bin", fw)
    expect(not tool("signieren", b)[0], "andere Signatur")
    got = subprocess.run([sys.argv[1], key, b], capture_output=True, text=True).stdout.strip()
    expect(got == "-1", "mit einem anderen Schluessel signiert: falsch")
print("FEHLER" if FAILS else "ALLE SIGNATUR-TESTS OK")
sys.exit(bool(FAILS))
