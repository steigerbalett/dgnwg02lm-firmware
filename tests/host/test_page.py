#!/usr/bin/env python3
"""Jeder Text der Weboberflaeche und jede Meldung des Gateways hat eine englische Fassung (app/web/en.json)."""
import html.parser
import json
import os
import re
import sys
R = os.path.join(os.path.dirname(os.path.abspath(__file__)), "../..")
sys.path.insert(0, os.path.join(R, "tools"))
import make_page
import make_sounds

# woertlich gleich in beiden Sprachen, oder kein Text fuer Menschen
SAME = {"Name", "Port", "Hostname", "Status", "System", "Home Assistant", "Firmware", "Zigbee", "DE", "EN", "Deutsch", "English", "Gateway",
        "Xiaomi Gateway 2", "config/www", "WPA2", "WPA/WPA2", "WPA", "LED", "Server", "Orange", "Alarm", "Gong", "Flash", "pool.ntp.org",
        "192.168.1.10", "CET-1CEST,M3.5.0,M10.5.0/3", "grün", "weiß", "light blue"}
# Quelltext, dessen Meldungen auf der Weboberflaeche erscheinen koennen
SOURCES = ["web.c", "ota.c", "sign.c", "update.c", "jn5169.c", "stream.c", "sounds.c", "rescue.c", "audio.c", "led.c", "wake.c"]
# dasselbe fuer Home Assistant, dort uebersetzt sie das Gateway (app/src/english.c)
HA = ["ota.c", "sign.c", "update.c", "jn5169.c", "stream.c", "rescue.c", "audio.c", "led.c", "wake.c"]
MINI = ["ota.c", "rescue.c"]
# steht dort, aber nur in /diag, /log, im HTTP-Kopf oder in einer Adresse
NOT_SHOWN = re.compile("|".join([
    r"\n", r"^\W*$", r'^[\[{,"\]]', r"^[a-z_0-9./:-]+ ?:?$", r"\.(h|c|txt|bin)$", r"^[a-z]+/", r"^/", "HTTP/", "^https?:", "WWW-", r'\\"',
    "^(Version|Network|Power|Counter|Queue): ", "^Unknown command", "^GET ", "^User-Agent", "^Connection: ", "^on bri", "^DGNWG02LM Firmware", "^Erase$", "^Pins ", "^SS",
    "^PC 0x", "^dgw-", "^%s%s", "^(Bad Request|Unauthorized|Forbidden|Not Found|Conflict|Length Required|Payload|Request Header|Internal Server)",
    "^Das Gateway kennt diese"]))
fails = 0


def expect(ok, text):
    global fails
    fails += not ok
    print(("ok:   " if ok else "FAIL: ") + text)


class Texts(html.parser.HTMLParser):
    def __init__(self, page):
        super().__init__()
        self.skip, self.texts, self.script = 0, set(), ""
        self.feed(page)

    def handle_starttag(self, tag, attrs):
        self.skip = tag if tag in ("script", "style") else 0
        self.texts |= {v for k, v in attrs if k in ("placeholder", "title", "aria-label", "data-q") and not v.startswith("http")}

    def handle_endtag(self, tag):
        self.skip = 0

    def handle_data(self, data):
        if self.skip == "script":
            self.script += data
        elif not self.skip and re.search(r"[A-Za-z]{2}", data):
            self.texts.add(data.strip())


def calls(js):
    """die Texte in T(...), und was vom Quelltext uebrig bleibt"""
    found, rest, i = set(), "", 0
    for m in re.finditer(r"(?<![\w$.])T\(", js):
        if m.start() < i:
            continue
        rest += js[i:m.start()]
        i, deep = m.end(), 1
        while deep:
            c = js[i]
            if c == "'":
                e = re.compile(r"'((?:[^'\\]|\\.)*)'").match(js, i)
                if not js[:i].rstrip().endswith("==") and re.search(r"[a-zäöü]", e[1]):
                    found.add(e[1])
                i = e.end()
                continue
            deep += (c == "(") - (c == ")")
            i += 1
    return found, rest + js[i:]


def messages(name):
    """Zeichenketten im C-Quelltext, mit Beispielen statt %s und %d"""
    s = re.sub(r"/\*.*?\*/", " ", open(f"{R}/app/src/{name}", encoding="utf-8").read(), flags=re.S)
    for m in re.finditer(r'(?:"(?:[^"\\\n]|\\.)*"\s*)+', s):
        t = "".join(re.findall(r'"((?:[^"\\\n]|\\.)*)"', m[0]))
        t = re.sub(r"(?:\\[0-7]{3})+", lambda x: bytes(int(o, 8) for o in x[0].split("\\")[1:]).decode(), t).replace("\\n", "\n").replace("\\r", "\n")
        if re.search(r"[a-zäöü]{3}", t) and not NOT_SHOWN.search(t):
            t += "Abc" * bool(re.match(r"[A-Z_]{4}", s[m.end():]))      # dahinter steht ein Makro
            yield re.sub(r"%0?\d*l?[a-zA-Z]", lambda x: "Abc" if x[0] == "%s" else "17", t)


def lookup(en, text):
    if text in en:
        return text
    for k in en:
        if "{}" in k and re.fullmatch(re.escape(k).replace(r"\{\}", "(.+?)"), text):
            return k


def plain(texts):
    """ohne Woerter, die gleich bleiben, und Stuecke, die erst zusammen einen Text ergeben"""
    return {m for m in texts if m not in SAME and not m.startswith((", neuer", " (aktuell)", ". "))}


page = {n: open(f"{R}/app/web/{n}", encoding="utf-8").read() for n in ("index.html", "setup.html", "mini.html")}
en = json.load(open(f"{R}/app/web/en.json", encoding="utf-8"))
used = {k: set() for k in en}
for name, text in page.items():
    have = make_page.english(name)
    t = Texts(text)
    inside, rest = calls(t.script)
    missing = sorted(x for x in t.texts | inside if x not in SAME and x not in have)
    expect(not missing, f"{name}: {len(t.texts | inside)} Texte haben eine Uebersetzung {missing or ''}")
    left = [x for x in re.findall(r"'((?:[^'\\]|\\.)*)'", rest) if re.search(r"[äöüÄÖÜß]|\b(der|die|das|ist|nicht|ein|und|wird|kein|Fehler)\b", x)]
    expect(not left, f"  kein Text ohne T() {left or ''}")
    for k in used:
        used[k] |= (t.texts | inside) & set(en[k])
    if name == "setup.html":
        continue
    said = {m for f in (MINI if name == "mini.html" else SOURCES) for m in messages(f)}
    if name == "index.html":
        said |= {"26.10.0.1, neuer ist 26.10.0.2", "26.10.0.2 (aktuell)", "Fehler: keine Antwort", "Zigbee-Chip neu gestartet. Der Router laeuft", "Fertig. Altes Zigbee-Netz nicht geloescht", "erlaubt", "gestoppt", "unbekannt"}
    said = plain(said)
    missing = sorted(m for m in said if not lookup(have, m))
    expect(not missing, f"  {len(said)} Meldungen des Gateways ebenso {missing or ''}")
    for m in said:
        for k in used:
            used[k] |= {lookup(have, m)} & set(en[k])
have = make_page.english("english.h")
said = plain({m for f in HA for m in messages(f)} | {"Regenbogen"})
missing = sorted(m for m in said if m != "Fehler: Abc" and not lookup(have, m))
expect(not missing, f"Home Assistant: {len(said)} Namen und Meldungen ebenso {missing or ''}")
extra = sorted(t for k in en for t in set(en[k]) - used[k])
expect(not extra, f"keine Uebersetzung zu viel {extra or ''}")
twice = sorted(t for k in en for t in en[k] if sum(t in en[o] for o in en) > 1)
expect(not twice, f"keine doppelt {twice or ''}")
wrong = sorted(t for k in en for t, e in en[k].items() if t.count("{}") != e.count("{}") or not e or re.search(r"[äöüß]", e))
expect(not wrong, f"gleich viele Werte in beiden Sprachen {wrong or ''}")
for name, source in make_page.FILES.items():
    expect(make_page.current(name), f"{name} ist aktuell (sonst: python3 tools/make_page.py)")
expect(make_sounds.current(), "recorded.h ist aktuell (sonst: python3 tools/make_sounds.py)")
sys.exit(fails != 0)
