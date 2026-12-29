#!/usr/bin/env python3
"""Holt die fremden Teile der Firmware genau in der Fassung aus fremd.json, mit den Korrekturen aus patches.

Aufruf: holen.py [Ordner]     ohne Ordner: neben dem Repo, dort sucht sie auch das Makefile"""
import hashlib, json, os, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))
PARTS = os.path.join(HERE, "../fremd.json")


def parts():
    with open(PARTS, encoding="utf-8") as f:
        return json.load(f)


def git(folder, *a):
    subprocess.run(["git", "-C", folder, "-c", "advice.detachedHead=false", *a], check=True)


def head(folder):
    r = subprocess.run(["git", "-C", folder, "rev-parse", "HEAD"], capture_output=True, text=True)
    return r.stdout.strip() if not r.returncode and os.path.isdir(os.path.join(folder, ".git")) else None


def patch(folder, name, p):
    """Korrekturen, die es in der benutzten Fassung noch nicht gibt. Die Summe steht in fremd.json, damit
    ein geaenderter Patch auch den Cache auf GitHub erneuert"""
    f = os.path.abspath(os.path.join(HERE, "../patches", p["patch"]))
    with open(f, "rb") as d:
        if hashlib.sha256(d.read()).hexdigest() != p["patch-sha256"]:
            sys.exit(f"{p['patch']}: andere Summe als in fremd.json")
    fits = lambda *a: not subprocess.run(["git", "-C", folder, "apply", "--check", *a, f], capture_output=True).returncode
    if fits("--reverse"):
        return                  # ist schon drin
    if not fits():
        sys.exit(f"{name}: {p['patch']} passt nicht. Den Ordner {folder} loeschen und noch einmal holen")
    git(folder, "apply", f)


def fetch(folder, name):
    p = parts()[name]
    if head(folder) != p["commit"]:
        os.makedirs(folder, exist_ok=True)
        if not os.path.isdir(os.path.join(folder, ".git")):
            git(folder, "init", "-q")
            git(folder, "remote", "add", "origin", p["repo"])
        if "nur" in p:
            git(folder, "sparse-checkout", "set", p["nur"])
        git(folder, "fetch", "-q", "--depth", "1", "--filter=blob:none", "origin", p["commit"])
        git(folder, "checkout", "-q", p["commit"])
    if head(folder) != p["commit"]:
        sys.exit(f"{name}: nicht die Fassung aus fremd.json")
    if "patch" in p:
        patch(folder, name, p)
    print(f"{name}: {p.get('tag') or p['commit'][:10]}{' + ' + p['patch'] if 'patch' in p else ''}")


def main(target):
    for name, p in parts().items():
        if p["laden"]:
            fetch(os.path.join(target, name), name)


if __name__ == "__main__":
    main(sys.argv[1] if len(sys.argv) > 1 else os.path.join(HERE, "../../.."))
