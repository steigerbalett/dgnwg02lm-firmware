#!/usr/bin/env python3
"""app/web/*.html -> app/src/page.h und page_mini.h (C-Strings). Aufruf aus dem Repo: python3 tools/make_page.py"""
import os
R = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")


def cstr(name, path):
    out = ["static const char %s[] =" % name]
    for line in open(os.path.join(R, path), encoding="utf-8"):
        line = line.strip()
        if not line:
            continue
        s, prev_oct = "", False
        for b in (line + "\n").encode("utf-8"):
            c = chr(b)
            if c == "\n":
                s += "\\n"
            elif c in '"\\?':
                s += "\\" + c
            elif 32 <= b < 127:
                s += c
            else:
                s += "\\%03o" % b
        out.append('"%s"' % s)
    return "\n".join(out) + ";\n"


FILES = {"app/src/page.h": "index.html", "app/src/page_mini.h": "mini.html"}


def build(page="index.html"):
    return ("/* erzeugt von tools/make_page.py aus app/web/, nicht von Hand aendern */\n"
            + cstr("page", "app/web/" + page) + "\n" + cstr("setup_page", "app/web/setup.html"))


if __name__ == "__main__":
    for name, page in FILES.items():
        with open(os.path.join(R, name), "w", encoding="ascii") as f:
            f.write(build(page))
