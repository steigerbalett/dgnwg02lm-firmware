#!/usr/bin/env python3
"""Merkt sich Optionen fuer make: aendert die Datei nur, wenn sie anders sind.
Aufruf: merken.py <Datei> <Werte ...>"""
import os
import sys

text = " ".join(sys.argv[2:]) + "\n"
old = open(sys.argv[1]).read() if os.path.exists(sys.argv[1]) else None
if old != text:
    open(sys.argv[1], "w").write(text)
