#!/usr/bin/env python3
"""app/web/*.html -> app/src/page.h und page_mini.h, dazu english.h. Aufruf aus dem Repo: python3 tools/make_page.py

Jede Seite bekommt app/web/lang.js und daraus app/web/en.json, den englischen Text zu jedem deutschen. Die grosse
Seite liegt gepackt im Flash, jeder Browser packt sie selbst aus. Die beiden kleinen bleiben lesbar: Die Einrichtung
oeffnen auch die einfachen Browser, mit denen sich ein Telefon in einem WLAN anmeldet. In english.h stehen die Texte,
die Home Assistant zu sehen bekommt, die uebersetzt das Gateway selbst (app/src/english.c)."""
import gzip
import json
import os
import re
R = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
HEAD = "/* erzeugt von tools/make_page.py aus app/web/, nicht von Hand aendern */\n"
# welche Abschnitte von en.json eine Seite braucht: "ota" sind die Meldungen, die es auch in der Initial-Version gibt,
# "ha" die Namen und Meldungen, die auch in Home Assistant erscheinen
PARTS = {"english.h": ("ota", "ha"), "index.html": ("all", "index.html", "ota", "ha", "gateway"), "mini.html": ("all", "mini.html", "ota"), "setup.html": ("all", "setup.html")}


def read(name):
    with open(os.path.join(R, "app/web", name), encoding="utf-8") as f:
        return f.read()


def english(name):
    en = json.loads(read("en.json"))
    return {k: v for part in PARTS[name] for k, v in en[part].items()}


def page(name):
    """die Seite, wie der Browser sie bekommt"""
    en = json.dumps(english(name), ensure_ascii=False, separators=(",", ":"))
    s = read(name).replace("/*lang.js*/", read("lang.js").replace("/*en.json*/{}", en))
    return "".join(line.strip() + "\n" for line in s.splitlines() if line.strip()).encode()


def quoted(line):
    s = ""
    for b in line.encode():
        c = chr(b)
        if c == "\n":
            s += "\\n"
        elif c in '"\\?':
            s += "\\" + c
        elif 32 <= b < 127:
            s += c
        else:
            s += "\\%03o" % b
    return '"%s"' % s


def text(var, data):
    out = ["static const char %s[] =" % var]
    out += [quoted(line + "\n") for line in data.decode().splitlines()]
    return "\n".join(out) + ";\n"


def table():
    """fuer english.c: zuerst die festen Texte, dann die mit Werten, denn {} passt auf vieles"""
    en = sorted(english("english.h").items(), key=lambda t: "{}" in t[0])
    values = max(k.count("{}") for k, _ in en)
    rows = "".join("{ %s,\n  %s },\n" % (quoted(k), quoted(v)) for k, v in en)
    return "#define TEXTS %d\n#define VALUES %d\nstatic const char *const texts[TEXTS][2] = {\n%s};\n" % (len(en), values, rows)


def packed(var, data):
    b = gzip.compress(data, 9, mtime=0)
    lines = (",".join(map(str, b[i:i + 32])) for i in range(0, len(b), 32))
    return "static const unsigned char %s[] = {	/* gzip */\n%s\n};\n" % (var, ",\n".join(lines))


FILES = {"app/src/page.h": "index.html", "app/src/page_mini.h": "mini.html", "app/src/english.h": None}


def build(name):
    main = FILES[name]
    if not main:
        return HEAD + table()
    return HEAD + (packed if main == "index.html" else text)("page", page(main)) + "\n" + text("setup_page", page("setup.html"))


def current(name):
    """gepackt wird nicht ueberall gleich, der Inhalt zaehlt"""
    with open(os.path.join(R, name), encoding="ascii") as f:
        have, want = f.read(), build(name)
    data = []
    for s in (have, want):
        m = re.search(r"\{\t/\* gzip \*/\n([\d,\n]*)\n\};", s)
        data.append((s.replace(m[0], ""), gzip.decompress(bytes(map(int, m[1].replace("\n", "").split(","))))) if m else s)
    return data[0] == data[1]


if __name__ == "__main__":
    for n in FILES:
        c = build(n)
        with open(os.path.join(R, n), "w", encoding="ascii") as f:
            f.write(c)
