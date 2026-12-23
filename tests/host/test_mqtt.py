#!/usr/bin/env python3
"""Prueft die Nachrichten von test_mqtt.c: lesbares JSON, kein Thema doppelt oder vergessen. Aufruf: test_mqtt | test_mqtt.py"""
import json, sys

lines = [x.rstrip("\n").split("\t", 1) for x in sys.stdin]
cut = [x[0] for x in lines].index("---")
sent, gone, fails = {}, lines[cut + 1:], 0


def expect(ok, what):
    global fails
    fails += not ok
    print("ok:  " if ok else "FAIL:", what)


for t, p in lines[:cut]:
    if t.endswith("/config") and not p:
        continue
    sent[t] = json.loads(p) if p[:1] == "{" else p
conf = {t: c for t, c in sent.items() if t.endswith("/config")}
expect(len(conf) == 15 and all(c["dev"]["ids"] == ["dgw_a1b2c3"] for c in conf.values()), f"{len(conf)} Entitaeten, alle Nachrichten lesbar")
expect(len({c["uniq_id"] for c in conf.values()}) == len(conf), "keine Kennung doppelt")
off = {c["name"] for t, c in conf.items() if c.get("en") is False}
expect(all(("en" in c) == (c.get("ent_cat") == "diagnostic") for c in conf.values()), "deaktiviert sind genau die Diagnose-Sensoren")
expect(off == {"WLAN-Signal", "Laufzeit", "WLAN-Abbrüche", "Letzter Neustart", "Zigbee-Firmware", "Zigbee-Kanal", "Zigbee-Netz"}, f"zuerst deaktiviert: {sorted(off)}")
z = conf["homeassistant/sensor/dgw_a1b2c3/zigbee/config"]
d = sent["dgw/a1b2c3/diag"]
expect(z["en"] is False and z["ent_cat"] == "diagnostic" and z["stat_t"] == "dgw/a1b2c3/diag" and z["val_tpl"] == "{{value_json.zigbee}}"
       and d["zigbee"] == "26.10.0.1, neuer ist 26.10.0.2", f"{z['name']}: {d['zigbee']}")
n = conf["homeassistant/binary_sensor/dgw_a1b2c3/zigbee/config"]
expect(n["dev_cla"] == "connectivity" and n["val_tpl"] == "{{value_json.net}}" and d["net"] == "ON" and d["channel"] == 15, "Zigbee-Netz: verbunden, Kanal 15")
expect(sent["dgw/leer/diag"]["net"] == "OFF" and sent["dgw/leer/diag"]["channel"] is None and sent["dgw/still/diag"]["net"] is None, "  nicht verbunden, unbekannt")
g, z = conf["homeassistant/update/dgw_a1b2c3/firmware/config"], conf["homeassistant/update/dgw_a1b2c3/zigbee/config"]
expect((g["stat_t"], g["pl_inst"], z["stat_t"], z["pl_inst"]) == ("dgw/a1b2c3/update", "update", "dgw/a1b2c3/update_zigbee", "update_zigbee"), "zwei Updates")
u = sent[z["stat_t"]]
expect((u["installed_version"], u["latest_version"], u["in_progress"], u["update_percentage"]) == ("26.10.0.1", "26.10.0.2", True, 40) and sent[g["stat_t"]]["latest_version"] == "0.9.9" and u["release_url"] is None and sent[g["stat_t"]]["release_url"].endswith("/v0.9.9"), "  mit Versionen und Fortschritt")
expect("dgw/leer/update" in sent and "dgw/leer/update_zigbee" not in sent, "  Version des Zigbee-Chips unbekannt: nichts melden")
expect({t for t, p in gone if t.endswith("/config") and not p} == set(conf), "beim Wechsel zur direkten Verbindung verschwinden alle")
sys.exit(fails > 0)
