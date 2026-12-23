#!/usr/bin/env python3
"""Vergleicht jede deutsche Anleitung mit ihrer englischen Fassung (x.md und x.en.md) und prueft die Links.

Der Text darf abweichen, der Aufbau nicht: in jedem Abschnitt gleich viele Punkte, Zeilen der Tabellen und Beispiele."""
import os, re, subprocess, sys

ROOT = os.path.realpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
FAILS = []


def fail(name, text):
    FAILS.append(text)
    print(f"::warning file={name}::{text}" if os.environ.get("GITHUB_ACTIONS") else f"FAIL: {name}: {text}")


def read(name):
    with open(os.path.join(ROOT, name), encoding="utf-8") as f:
        return f.read()


def plain(text):
    return re.sub(r"^```.*?^```", "```", text, flags=re.M | re.S)


def anchors(name):
    """die Sprungmarken, die GitHub aus den Ueberschriften macht"""
    return {re.sub(r"[^\w\- ]", "", h.lower()).replace(" ", "-") for h in re.findall(r"^#+ (.*)$", plain(read(name)), re.M)}


def sections(name):
    out = []
    for part in re.split(r"^(?=#+ )", plain(read(name)), flags=re.M):
        kinds = {"Punkte": r"\s*- ", "nummerierte Punkte": r"\s*\d+\. ", "Zeilen in Tabellen": r"\|", "Beispiele": "```"}
        out.append((part.split("\n")[0], len(re.match("#*", part)[0]), {k: len(re.findall("^" + v, part, re.M)) for k, v in kinds.items()}))
    return out


def links(name):
    for to in re.findall(r"\]\(([^)\s]+)\)", plain(read(name))):
        if re.match("https?:", to):
            continue
        path, _, mark = to.partition("#")
        path = os.path.normpath(os.path.join(os.path.dirname(name), path)) if path else name
        if not os.path.exists(os.path.join(ROOT, path)):
            fail(name, f"Link auf {to}: die Datei gibt es nicht")
        elif mark and mark not in anchors(path):
            fail(name, f"Link auf {to}: den Abschnitt gibt es nicht")


files = subprocess.run(["git", "-C", ROOT, "ls-files", "-co", "--exclude-standard", "*.md"], capture_output=True, text=True, check=True).stdout.split()
files = [f for f in files if not f.startswith("app/bearssl")]
for f in files:
    links(f)
    if f.endswith(".en.md"):
        continue
    english = f[:-3] + ".en.md"
    if english not in files:
        fail(f, f"{english} fehlt")
        continue
    a, b = sections(f), sections(english)
    if len(a) != len(b):
        fail(english, f"{len(b) - 1} Abschnitte statt {len(a) - 1}")
    for (h1, l1, n1), (h2, l2, n2) in zip(a, b):
        for k in n1:
            if n1[k] != n2[k]:
                fail(english, f'"{h2}": {n2[k]} {k}, auf Deutsch sind es {n1[k]}')
        if l1 != l2:
            fail(english, f'"{h2}" steht nicht auf derselben Ebene wie "{h1}"')
            break
print(f"{len(files)} Dateien, " + (f"{len(FAILS)} Abweichungen" if FAILS else "ALLES OK"))
sys.exit(bool(FAILS))
