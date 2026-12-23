#!/usr/bin/env python3
"""Sucht fuer die fremden Teile aus fremd.json neue Fassungen und bekannte Sicherheitsluecken (OSV.dev).

Aufruf: neues.py [Bericht.md]    schreibt den Bericht. Endet mit 1, wenn es etwas zu tun gibt, mit 2 bei einem Fehler."""
import json, os, re, subprocess, sys, urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))
OSV = os.environ.get("OSV_URL", "https://api.osv.dev/v1/query")


def refs(repo):
    """{Name: Commit}"""
    out = subprocess.run(["git", "ls-remote", repo], capture_output=True, text=True, check=True, timeout=120).stdout
    r = dict(reversed(l.split("\t")) for l in out.splitlines())
    return {k.removesuffix("^{}"): r.get(k + "^{}", v) for k, v in r.items() if not k.endswith("^{}")}


def newer(p):
    """Text oder None"""
    r = refs(p["repo"])
    if "tags" not in p:
        return None if r["HEAD"] == p["commit"] else f"neuer Stand `{r['HEAD'][:10]}`, [Änderungen]({p['repo']}/compare/{p['commit'][:10]}...{r['HEAD'][:10]})"
    number = lambda t: tuple(int(x) for x in m.groups()) if (m := re.fullmatch(p["tags"], t)) else ()
    best = max((k.removeprefix("refs/tags/") for k in r if k.startswith("refs/tags/")), key=number)
    if number(best) <= number(p["tag"]):
        return None
    return f"neue Fassung [{best}]({p['repo']}/releases/tag/{best}), Commit `{r['refs/tags/' + best]}`"


def holes(p):
    """bekannte Luecken im benutzten Commit: [(Kennung, Text)]"""
    found, page = [], None
    while True:
        q = json.dumps({"commit": p["commit"], **({"page_token": page} if page else {})}).encode()
        with urllib.request.urlopen(urllib.request.Request(OSV, q, {"Content-Type": "application/json"}), timeout=60) as r:
            a = json.load(r)
        for v in a.get("vulns", []):
            if "withdrawn" not in v:
                text = v.get("summary") or v.get("details", "").strip().split("\n")[0]
                found.append((v["id"], text if len(text) < 200 else text[:197] + "..."))
        page = a.get("next_page_token")
        if not page:
            return found


def main():
    parts = json.load(open(os.path.join(HERE, "../fremd.json"), encoding="utf-8"))
    seen = reviewed()
    lines, todo, broken = [], 0, 0
    for name, p in parts.items():
        text = []
        for what, f in (("Fassung", newer), ("Lücken", holes)):
            try:
                r = f(p)
            except Exception as e:
                broken += 1
                text.append(f"{what} nicht prüfbar: {type(e).__name__}: {e}")
                continue
            if f is newer and r:
                todo += 1
                text.append(r)
            for i, t in r or [] if f is holes else []:
                if i in seen:
                    text.append(f"{i} betrifft die Firmware nicht: {seen[i]}")
                else:
                    todo += 1
                    text.append(f"**Lücke [{i}](https://osv.dev/vulnerability/{i})**: {t}")
        lines += [f"### {name}", "", f"{p['wozu']}. Benutzt: `{p.get('tag') or p['commit'][:10]}`", ""]
        lines += [f"- {t}" for t in text or ["aktuell, keine bekannte Lücke"]] + [""]
    text = "\n".join(lines)
    if len(sys.argv) > 1:
        open(sys.argv[1], "w", encoding="utf-8").write(text)
    print(text)
    sys.exit(1 if todo else 2 if broken else 0)


def reviewed():
    """fremd-geprueft.json: Luecken, die angesehen sind und die Firmware nicht betreffen {Kennung: Grund}"""
    f = os.path.join(HERE, "../fremd-geprueft.json")
    return json.load(open(f, encoding="utf-8")) if os.path.isfile(f) else {}


if __name__ == "__main__":
    main()
