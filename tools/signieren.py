#!/usr/bin/env python3
"""Signiert die Firmware fuer die Updates von GitHub (ab 0.9.0).

  py signieren.py schluessel <Ordner>     erzeugt einmalig das Schluesselpaar
  py signieren.py signieren <dgw.bin>     haengt die Signatur an die Datei
  py signieren.py pruefen <dgw.bin>       prueft sie

Der private Schluessel steht in gateway-signatur.pem. Er gehoert nur in das Secret SIGNIERSCHLUESSEL des
Repos und in eine Sicherung, niemals in das Repo selbst: Wer ihn hat, kann Firmware fuer dein Gateway
herausgeben. Zum Signieren kommt er aus der Umgebungsvariablen SIGNIERSCHLUESSEL.
Der oeffentliche Schluessel wird Teil der Firmware (app/src/sign_key.h).

Braucht einmalig: py -m pip install cryptography"""
import hashlib, os, sys

try:
    from cryptography.exceptions import InvalidSignature
    from cryptography.hazmat.primitives import hashes, serialization
    from cryptography.hazmat.primitives.asymmetric import ec, utils
except ImportError:
    sys.exit("Es fehlt ein Python-Paket. Bitte ausfuehren: py -m pip install cryptography")

HERE = os.path.dirname(os.path.abspath(__file__))
HEADER = os.path.join(HERE, "../app/src/sign_key.h")
MAGIC = b"DGWSIG1\0"
PRIVATE = "gateway-signatur.pem"
SHA = ec.ECDSA(utils.Prehashed(hashes.SHA256()))


def point(key):
    return key.public_bytes(serialization.Encoding.X962, serialization.PublicFormat.UncompressedPoint)


def split(data):
    """(Firmware, Signatur oder None)"""
    return (data[:-72], data[-64:]) if data[-72:-64] == MAGIC else (data, None)


def sign(data, private):
    data = split(data)[0]       # eine schon signierte Datei bekommt eine neue Signatur
    r, s = utils.decode_dss_signature(private.sign(hashlib.sha256(data).digest(), SHA))
    return data + MAGIC + r.to_bytes(32, "big") + s.to_bytes(32, "big")


def verify(data, public):
    """True, False oder None = nicht signiert"""
    data, sig = split(data)
    if not sig:
        return None
    try:
        public.verify(utils.encode_dss_signature(int.from_bytes(sig[:32], "big"), int.from_bytes(sig[32:], "big")),
                      hashlib.sha256(data).digest(), SHA)
        return True
    except InvalidSignature:
        return False


def header(public):
    p = point(public)
    rows = "\n".join("\t" + " ".join(f"0x{b:02x}," for b in p[i:i + 12]) for i in range(0, 65, 12))
    return f"/* written by tools/signieren.py: public key for the updates from GitHub */\nstatic const uint8_t sign_key[65] = {{\n{rows}\n}};\n"


def public_key():
    try:
        text = open(HEADER, encoding="utf-8").read()
    except FileNotFoundError:
        sys.exit("app/src/sign_key.h fehlt. Zuerst: py signieren.py schluessel <Ordner>")
    raw = bytes(int(x, 16) for x in text[text.index("{"):].replace(",", " ").split() if x.startswith("0x"))
    return ec.EllipticCurvePublicKey.from_encoded_point(ec.SECP256R1(), raw)


def main(a):
    if len(a) != 2 or a[0] not in ("schluessel", "signieren", "pruefen"):
        sys.exit(__doc__)
    if a[0] == "schluessel":
        path = os.path.join(a[1], PRIVATE)
        repo = os.path.realpath(os.path.join(HERE, ".."))
        if (os.path.realpath(a[1]) + os.sep).startswith(repo + os.sep):
            sys.exit("Bitte einen Ordner ausserhalb des Repos nehmen, damit der private Schluessel nie darin landet.")
        key = ec.generate_private_key(ec.SECP256R1())
        try:
            with open(os.open(path, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600), "wb") as f:
                f.write(key.private_bytes(serialization.Encoding.PEM, serialization.PrivateFormat.PKCS8, serialization.NoEncryption()))
        except FileExistsError:
            sys.exit(f"{path} gibt es schon. Ein neuer Schluessel wuerde alle Gateways mit dem alten von Updates abschneiden.")
        with open(HEADER, "w", encoding="utf-8", newline="\n") as f:
            f.write(header(key.public_key()))
        print(f"Privater Schluessel: {path}\n  Den Inhalt als Secret SIGNIERSCHLUESSEL im Repo eintragen und die Datei gut aufheben."
              f"\nOeffentlicher Schluessel: app/src/sign_key.h, gehoert in das Repo.")
        return
    data = open(a[1], "rb").read()
    if a[0] == "signieren":
        pem = os.environ.get("SIGNIERSCHLUESSEL")
        if not pem:
            sys.exit("Die Umgebungsvariable SIGNIERSCHLUESSEL ist leer.")
        key = serialization.load_pem_private_key(pem.encode(), None)
        if point(key.public_key()) != point(public_key()):
            sys.exit("Der private Schluessel passt nicht zu app/src/sign_key.h.")
        with open(a[1], "wb") as f:
            f.write(sign(data, key))
        print(f"{a[1]}: signiert")
        return
    ok = verify(data, public_key())
    print(f"{a[1]}: " + ("nicht signiert" if ok is None else "Signatur gueltig" if ok else "Signatur FALSCH"))
    sys.exit(not ok)


if __name__ == "__main__":
    main(sys.argv[1:])
