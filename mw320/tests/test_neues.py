#!/usr/bin/env python3
"""tools/neues.py gegen nachgebaute Repos und einen nachgebauten Dienst fuer Sicherheitsluecken"""
import http.server, json, os, shutil, subprocess, sys, tempfile, threading

SCRIPT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "../tools/neues.py")
ANSWERS = {}        # {Commit: Antwort oder Liste von Seiten}


class Osv(http.server.BaseHTTPRequestHandler):
    def log_message(self, *a):
        pass

    def do_POST(self):
        q = json.loads(self.rfile.read(int(self.headers["Content-Length"])))
        r = ANSWERS.get(q["commit"], {})
        b = json.dumps(r[int(q.get("page_token", 0))] if isinstance(r, list) else r).encode()
        self.send_response(200)
        self.send_header("Content-Length", str(len(b)))
        self.end_headers()
        self.wfile.write(b)


def git(d, *a):
    return subprocess.run(["git", "-C", d, "-c", "user.name=x", "-c", "user.email=x@x", *a], check=True, capture_output=True, text=True).stdout.strip()


def repo(tags):
    d, commits = tempfile.mkdtemp(dir=T), []
    git(d, "init", "-q")
    for t in tags:
        git(d, "commit", "--allow-empty", "-qm", t or "x")
        commits.append(git(d, "rev-parse", "HEAD"))
        if t:
            git(d, "tag", "-a", t, "-m", t)
    return d, commits


def run(parts, url=None, seen=None):
    json.dump(parts, open(T + "/mw320/fremd.json", "w"))
    json.dump(seen or {}, open(T + "/mw320/fremd-geprueft.json", "w"))
    env = {**os.environ, "OSV_URL": url or f"http://127.0.0.1:{srv.server_port}/", "no_proxy": "*"}
    r = subprocess.run([sys.executable, T + "/mw320/tools/neues.py", T + "/bericht.md"], env=env, capture_output=True, text=True)
    return r.returncode, open(T + "/bericht.md", encoding="utf-8").read()


def expect(ok, text, r):
    print("ok:  " if ok else "FAIL:", text)
    if not ok:
        sys.exit(str(r))


with tempfile.TemporaryDirectory() as T:
    srv = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Osv)
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    os.makedirs(T + "/mw320/tools")
    shutil.copy(SCRIPT, T + "/mw320/tools")
    a, (v2, v10, _) = repo(["V1-2", "V1-10", "V2-1"])
    b, (head,) = repo([None])

    def parts(tag, commit):
        return {"a": {"wozu": "A", "repo": a, "commit": commit, "tag": tag, "tags": "V1-(\\d+)"}, "b": {"wozu": "B", "repo": b, "commit": head}}

    r = run(parts("V1-10", v10))
    expect(r[0] == 0 and r[1].count("aktuell") == 2, "alles aktuell", r)
    r = run(parts("V1-2", v2))
    expect(r[0] == 1 and "[V1-10]" in r[1] and v10 in r[1] and "V2-1" not in r[1], "neue Fassung, nur aus der passenden Reihe", r)
    git(b, "commit", "--allow-empty", "-qm", "neu")
    r = run(parts("V1-10", v10))
    expect(r[0] == 1 and "neuer Stand" in r[1], "neuer Commit in einem Repo ohne Fassungen", r)
    git(b, "reset", "-q", "--hard", head)
    ANSWERS[v10] = [{"vulns": [{"id": "CVE-1", "summary": "kaputt"}, {"id": "CVE-9", "withdrawn": "2020"}], "next_page_token": "1"},
                    {"next_page_token": "2"}, {"vulns": [{"id": "CVE-2", "details": "x" * 500}]}]
    r = run(parts("V1-10", v10))
    expect(r[0] == 1 and "CVE-1" in r[1] and "CVE-2" in r[1] and "CVE-9" not in r[1], "Luecken auf drei Seiten, ohne die zurueckgezogene", r)
    r = run(parts("V1-10", v10), seen={"CVE-1": "wird nicht benutzt", "CVE-2": "auch nicht"})
    expect(r[0] == 0 and "wird nicht benutzt" in r[1], "beide angesehen: nichts zu tun, der Grund steht im Bericht", r)
    r = run(parts("V1-10", v10), "http://127.0.0.1:1/")
    expect(r[0] == 2 and "nicht prüfbar" in r[1], "Dienst nicht erreichbar: Fehler statt 'alles aktuell'", r)
    print("ALLE NEUES-TESTS OK")
