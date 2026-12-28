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
new = {t: sent.pop(t) for t in list(sent) if "/dgw_neu/" in t}
conf = {t: c for t, c in sent.items() if t.endswith("/config")}
expect(len(conf) == 27 and all(c["dev"]["ids"] == ["dgw_a1b2c3"] for c in conf.values()), f"{len(conf)} Entitaeten, alle Nachrichten lesbar")
expect(len({c["uniq_id"] for c in conf.values()}) == len(conf), "keine Kennung doppelt")
off = {c["name"] for t, c in conf.items() if c.get("en") is False}
expect(all(("en" in c) == (c.get("ent_cat") == "diagnostic" or c["name"] == "Zigbee chip") for c in conf.values()), "deaktiviert sind genau die Diagnose-Sensoren und der Schalter fuer den Zigbee-Chip")
expect(off == {"Wi-Fi signal", "Uptime", "Wi-Fi interruptions", "Last restart", "Zigbee firmware", "Zigbee channel", "Zigbee network", "Zigbee chip"}, f"zuerst deaktiviert: {sorted(off)}")
z = conf["homeassistant/sensor/dgw_a1b2c3/zigbee/config"]
d = sent["dgw/a1b2c3/diag"]
expect(z["en"] is False and z["ent_cat"] == "diagnostic" and z["stat_t"] == "dgw/a1b2c3/diag" and z["val_tpl"] == "{{value_json.zigbee}}"
       and d["zigbee"] == "26.10.0.1, newer is 26.10.0.2" and d["reason"] == "power turned on", f"{z['name']}: {d['zigbee']}, {d['reason']}")
n = conf["homeassistant/binary_sensor/dgw_a1b2c3/zigbee/config"]
expect(n["dev_cla"] == "connectivity" and n["val_tpl"] == "{{value_json.net}}" and d["net"] == "ON" and d["channel"] == 15, "Zigbee-Netz: verbunden, Kanal 15")
expect(sent["dgw/stumm/diag"]["net"] == "OFF" and sent["dgw/stumm/diag"]["channel"] == 15 and sent["dgw/alt/diag"]["net"] == "ON", "  der Koordinator antwortet nicht mehr: nicht verbunden; aelterer Router ohne diese Angabe: verbunden")
expect(sent["dgw/leer/diag"]["net"] == "OFF" and sent["dgw/leer/diag"]["channel"] is None and sent["dgw/still/diag"]["net"] is None, "  nicht verbunden, unbekannt")
p = conf["homeassistant/number/dgw_a1b2c3/zigbee_power/config"]
expect(p["name"] == "Zigbee transmit power" and (p["min"], p["max"], p["unit_of_meas"], p["ent_cat"], p["cmd_t"], p["val_tpl"]) == (-32, 10, "dBm", "config", "dgw/a1b2c3/zigbee/power", "{{value_json.power}}") and d["power"] == -9
       and sent["dgw/leer/diag"]["power"] is None, "Sendeleistung des Zigbee-Chips, unbekannt solange er sie nicht einstellen kann")
expect(sent["leistung"] == "-12 10 -32 99 99 99 99", f"  Befehle: {sent['leistung']}")
expect(all(c["dev"]["name"] == "Xiaomi Gateway 2" for c in conf.values()) and len(new) == 25 and all(c["dev"]["name"] == "Gateway Küche" for c in new.values()), "eigener Name: alle Entitaeten werden neu angemeldet")
expect(int(sent["block"]) < 325, f"  Beschreibung des Geraets mit dem laengsten Namen: {sent['block']} Zeichen")
o = conf["homeassistant/switch/dgw_a1b2c3/zigbee_chip/config"]
expect((o["ent_cat"], o["cmd_t"], o["stat_t"], o["val_tpl"]) == ("config", "dgw/a1b2c3/zigbee/on", "dgw/a1b2c3/diag", "{{value_json.chip}}") and d["chip"] == "ON" and sent["chip"] == "0 1 -1 -1 -1", f"Schalter fuer den Zigbee-Chip, Befehle: {sent['chip']}")
a, b = sent["dgw/aus/diag"], sent["dgw/aus/update_zigbee"]
expect((a["chip"], a["zigbee"], a["net"], a["channel"]) == ("OFF", "off", None, None) and b["installed_version"] == b["latest_version"] == "off" and b["in_progress"] is False, f"  ausgeschaltet: {a}, kein Update")
g, z = conf["homeassistant/update/dgw_a1b2c3/firmware/config"], conf["homeassistant/update/dgw_a1b2c3/zigbee/config"]
expect((g["stat_t"], g["pl_inst"], z["stat_t"], z["pl_inst"]) == ("dgw/a1b2c3/update", "update", "dgw/a1b2c3/update_zigbee", "update_zigbee"), "zwei Updates")
u = sent[z["stat_t"]]
expect((u["installed_version"], u["latest_version"], u["in_progress"], u["update_percentage"]) == ("26.10.0.1", "26.10.0.2", True, 40) and sent[g["stat_t"]]["latest_version"] == "0.9.9" and u["release_url"] is None and sent[g["stat_t"]]["release_url"].endswith("/v0.9.9"), "  mit Versionen und Fortschritt")
expect("dgw/leer/update" in sent and "dgw/leer/update_zigbee" not in sent, "  Version des Zigbee-Chips unbekannt: nichts melden")
w = {c["name"]: (t.split("/")[1], c) for t, c in conf.items() if "/wake_" in t}
s = sent["dgw/a1b2c3/wake"]
expect({n: x[0] for n, x in w.items()} == {"Alarm clock": "switch", "Alarm time": "time", "Alarm days": "select", "Alarm ringing": "binary_sensor", "Alarm sound": "select", "Alarm volume": "number", "Wake-up light": "number", "Snooze": "number", "Snooze alarm": "button", "Stop alarm": "button"}, "Wecker: zehn Entitaeten")
press = {n: w.pop(n)[1] for n in ("Snooze alarm", "Stop alarm")}
expect({n: c["cmd_t"] for n, c in press.items()} == {"Snooze alarm": "dgw/a1b2c3/wake/snooze_now", "Stop alarm": "dgw/a1b2c3/wake/stop"} and not any("stat_t" in c or "val_tpl" in c for c in press.values()), "  Schlummern und Beenden sind Knoepfe ohne Zustand")
expect(all(c["stat_t"] == "dgw/a1b2c3/wake" and c["val_tpl"][13:-2] in s and c.get("cmd_t", "") == ("" if t == "binary_sensor" else "dgw/a1b2c3/wake/" + c["val_tpl"][13:-2]) for t, c in w.values()), "  jede mit Wert und Befehl")
expect(s == {"on": "ON", "time": "06:05:00", "days": "Monday to Friday", "ringing": "ON", "tone": "Alarm clock", "volume": 60, "light": 15, "snooze": 0}, f"  {s}")
expect(s["days"] in w["Alarm days"][1]["options"] and s["tone"] in w["Alarm sound"][1]["options"] and "Türgong" in w["Alarm sound"][1]["options"], "  Tage und Ton stehen in der Auswahl")
expect(sent["befehl"] == "time=07:30:00" and sent["knopf"] == "stop=PRESS", "  Weckzeit und Knopf aus Home Assistant kommen an")
names = {c["name"] for c in conf.values()}
expect({"Light", "Siren", "Illuminance", "Button", "Restart", "Volume", "Firmware"} < names and all(n.isascii() for n in names), f"alle Namen auf Englisch: {sorted(names)}")
light = conf["homeassistant/light/dgw_a1b2c3/light/config"]
expect(light["effect_list"] == ["Steady", "Blink", "Fast blink", "Flash", "Pulse", "SOS", "Rainbow"] and sent["dgw/a1b2c3/light/state"]["effect"] == "Blink", f"Effekte: {light['effect_list']}")
expect(light["uniq_id"] == "dgw_a1b2c3_light" and w["Alarm days"][1]["uniq_id"] == "dgw_a1b2c3_wake_days", "die Kennungen sind die von frueher")
expect(sent["signal"] == "red/Blink/7/50" and sent["signal-alt"] == "rot/Blinken/8/40", "Lichtsignal mit englischen und mit den frueheren Feldern")
expect(sent["effekte"] == "10 02 10 01 01", f"Effekte in beiden Sprachen: {sent['effekte']}")
expect({t for t, p in gone if t.endswith("/config") and not p} == set(conf), "beim Wechsel zur direkten Verbindung verschwinden alle")
sys.exit(fails > 0)
