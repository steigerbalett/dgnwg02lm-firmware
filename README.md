# Eigene Firmware für das Xiaomi Gateway 2 (DGNWG02LM)

**Deutsch** | [English](README.en.md)

*Custom firmware for the Wi-Fi chip (Marvell 88MW300) of the Xiaomi Gateway 2 CN (DGNWG02LM, lumi.gateway.v3): LED ring, speaker, light sensor and button in Home Assistant, without the Xiaomi cloud. The Zigbee chip (NXP JN5169) becomes a Zigbee router. Documentation in [English](README.en.md) and German, the web interface speaks both.*

Der LED-Ring wird zur Lampe, der Lautsprecher zur Sirene und spricht Ansagen, der Zigbee-Chip wird zum Router. Alles läuft im Heimnetz, ohne Cloud von Xiaomi. Home Assistant verbindet sich direkt oder über MQTT, dazu gibt es eine eigene Weboberfläche.

> **Kein offizielles Projekt** von Xiaomi, Marvell, NXP, ESPHome oder Home Assistant. Benutzung auf eigene Gefahr. Das Gateway muss einmal geöffnet werden, und das geht **nur ohne 230 V**: Versorge die offene Platine ausschließlich mit einem externen 3,3-V-Netzteil.

- **[Anleitung](docs/Anleitung.md):** öffnen, flashen, einrichten, aktualisieren
- **[Fremde Teile und Marken](THIRD_PARTY.md):** was enthalten ist, was nicht, und worauf beim Weitergeben einer fertigen `.bin` zu achten ist
- **[Aufbau, Bauen und Tests](mw320/README.md)**
- **[Router-Firmware für den Zigbee-Chip](zigbee/README.md)**
- **[Änderungen](CHANGELOG.md)**

## Funktionen

- **Licht:** RGB-Ring mit Dauerlicht, Blinken, Schnelles Blinken, Flash, Pulsieren, SOS und Regenbogen. Der Zustand übersteht einen Neustart
- **Ton:** 14 eingebaute Töne, bis zu 8 eigene mit je 41 Sekunden (Upload im Browser; 7, sobald eine Firmware über 600 KB eingespielt wurde), Sprachausgabe von Home Assistant
- **Wecker:** in Home Assistant oder der Weboberfläche gestellt, mit Sonnenaufgang auf dem Ring, lauter werdendem Ton und Schlummern. Schlummern und beenden geht mit der Taste und in Home Assistant. Er läuft auf dem Gateway selbst
- **Sensoren:** Helligkeit in Lux (vorläufige Werte, auf Wunsch abgeglichen), Taster (einfach, doppelt, lang), Zigbee-Netz, Diagnosewerte
- **Taster ohne Home Assistant:** beendet Alarmtöne und den Wecker, schaltet auf Wunsch das Licht
- **Home Assistant:** direkt über das Protokoll von ESPHome (verschlüsselt) oder über MQTT mit Discovery
- **Weboberfläche:** auf Deutsch und Englisch, mit Licht, Ton, Wecker, Zigbee, Einstellungen, Updates, Passwortschutz, Sicherung der Einstellungen und Werkseinstellungen
- **WLAN:** Einrichtungs-WLAN mit Captive Portal, öffnet sich auch, wenn das eigene WLAN länger fehlt. Hostname und Name des Geräts einstellbar
- **Updates:** Das Gateway findet neue Releases auf GitHub selbst, für sich und für den Zigbee-Chip, und installiert sie auf Wunsch, mit geprüfter Signatur. Außerdem als Datei im Browser. Zwei Bänke, Prüfung vor dem Umschalten, automatischer Rückfall auf die vorige Firmware
- **Zigbee:** Der JN5169 lässt sich über die Weboberfläche flashen und anlernen. Seine Router-Firmware liegt fertig in jedem Release, die Sendeleistung ist einstellbar. Der Router meldet sich regelmäßig beim Koordinator, die Weboberfläche zeigt, ob der antwortet. Wer kein Zigbee braucht, schaltet den Chip ganz aus
- **Optional, zuerst aus:** Nachtmodus nach Helligkeit, Warnung bei Ausfall von WLAN oder Home Assistant
- **Initial-Version:** nur WLAN-Einrichtung und Update, für das erste Flashen per SWD

### Töne

| Name in Home Assistant | mit `siren.turn_on` über MQTT | Klang | ohne Dauer |
|---|---|---|---|
| Alarm | `alarm` | Alarm, Zweiton | 60 s |
| Fire | `fire` | Feuer, drei lange Töne | 60 s |
| Siren | `sweep` | Sirene | 60 s |
| Fast siren | `yelp` | Schnelle Sirene | 60 s |
| Two-tone horn | `hilo` | Martinshorn | 60 s |
| Beep | `beep` | Piepton | 60 s |
| Alarm clock | `clock` | Wecker | 60 s |
| Doorbell | `doorbell` | Türklingel | einmal |
| Knock on the door | `knock` | Türklopfen | einmal |
| Barking dog | `dog` | Bellender Hund, viermal | einmal |
| Crowing rooster | `rooster` | Krähender Hahn | einmal |
| Gong | `gong` | Gong | einmal |
| Reminder | `reminder` | Erinnerung | einmal |
| Confirmation | `ok` | Bestätigung | einmal |

Der Lautsprecher ist klein: Ansagen, Musik, Aufnahmen und eigene Töne werden dafür angepasst, der Bass unter 360 Hz fällt weg, der Klang wird ausgeglichen und leise Stellen werden lauter (`app/src/speaker.c`).

Eigene Töne erscheinen unter ihrem Namen in derselben Liste und spielen ohne Dauer einmal. Ohne Browser: `POST /tone?name=...` mit Rohdaten (22050 Hz, mono, 16 Bit, Little Endian) und dem Header `X-DGW: 1`.

## Direkte Verbindung mit Home Assistant

Die Firmware spricht die "native API" von ESPHome (Port 6053) und meldet sich per mDNS als `dgw-<ID>.local` und unter ihrem Hostnamen. Auf dem Gateway läuft kein ESPHome.

- **Sprachausgabe:** `tts.speak` mit dem Mediaplayer "Speaker". Home Assistant wandelt den Ton in WAV mit 22050 Hz, mono um, das Gateway lädt ihn per HTTP oder HTTPS
- **HTTPS:** TLS 1.2 mit ECDHE und AES-GCM oder ChaCha20-Poly1305. Jedes Zertifikat wird angenommen, auch selbst erstellte. Der Ton ist verschlüsselt, der Server wird aber nicht geprüft. Ist die Adresse, die Home Assistant nennt, nicht erreichbar, nimmt das Gateway die, von der aus es sich verbindet
- **Aktionen:** `esphome.dgw_<id>_play_sound` (`sound`, `duration`, `volume`) und `esphome.dgw_<id>_light_signal` (`color`, `effect`, `duration`, `brightness`). Die Namen von vor 0.9.3, `ton_abspielen` und `licht_signal`, gelten weiter
- **Verschlüsselung:** `Noise_NNpsk0_25519_ChaChaPoly_SHA256`. Home Assistant vergibt den Schlüssel beim ersten Verbinden selbst

### Töne mit Auswahlliste abspielen

Die Aktion `play_sound` hat für den Ton nur ein Textfeld. Home Assistant zeigt bei Aktionen von ESPHome-Geräten keine Auswahlliste an, das Gateway kann das nicht ändern. Mit Auswahlliste geht es auf zwei Wegen:

**Mit den Entitäten des Gateways:** Bei "Sound" den Ton auswählen, dann "Siren" einschalten. Ausschalten beendet den Ton. Dauer und Lautstärke sind die üblichen. In einer Automation sind das die Aktionen `select.select_option` und `switch.turn_on`.

**Mit einem Skript:** Ton, Dauer und Lautstärke stehen dann in einer Aktion. In Home Assistant unter **Einstellungen > Automatisierungen & Szenen > Skripte** ein neues Skript anlegen, "In YAML bearbeiten" wählen und das hier einfügen:

```yaml
alias: Gateway Sound abspielen
icon: mdi:bullhorn
mode: restart
fields:
  sound:
    name: Sound
    required: true
    default: Doorbell
    selector:
      select:
        mode: dropdown
        custom_value: true  # eigene Töne lassen sich eintippen
        options:
          - Alarm
          - Fire
          - Siren
          - Fast siren
          - Two-tone horn
          - Beep
          - Alarm clock
          - Doorbell
          - Knock on the door
          - Barking dog
          - Crowing rooster
          - Gong
          - Reminder
          - Confirmation
  duration:
    name: Dauer (0 = wie üblich)
    default: 0
    selector:
      number: {min: 0, max: 600, unit_of_measurement: s}
  volume:
    name: Lautstärke (-1 = wie eingestellt)
    default: -1
    selector:
      number: {min: -1, max: 100, unit_of_measurement: "%"}
sequence:
  - action: esphome.dgw_a1b2c3_play_sound  # a1b2c3 = Geräte-ID aus der Übersicht des Gateways
    data:
      sound: "{{ sound }}"
      duration: "{{ duration | default(0) | int }}"
      volume: "{{ volume | default(-1) | int }}"
```

Danach steht das Skript in Automationen als Aktion zur Verfügung. Bei mehreren Gateways braucht jedes sein eigenes Skript mit seiner Geräte-ID.

## Flashen in zwei Stufen

1. **Initial-Version** (`dgw-initial-<Version>.bin`): einmal per SWD, dafür muss das Gateway geöffnet werden. Sie richtet das WLAN ein und nimmt Updates an, mehr nicht.
2. **Firmware** (`dgw-<Version>.bin`): im Browser, das Gehäuse bleibt zu. Alle weiteren Updates laufen auch so.

Die Initial-Version lässt sich ebenfalls im Browser einspielen. Nötig ist das nur für den Umstieg von einer sehr alten Fassung.

Beide Dateien enthalten auch die Firmware des WLAN-Chips. Neue Fassungen davon kommen also mit einem normalen Update. Der Zigbee-Chip hat eine eigene Firmware, die [Router-Firmware](docs/Anleitung.md#9-zigbee-chip) (`LumiRouter-DGNWG02LM.bin`). Das Gateway schreibt sie auf den Chip, das Gehäuse bleibt zu.

## Bauen (Linux oder WSL)

```sh
sudo apt install gcc-arm-none-eabi libnewlib-arm-none-eabi make python3 git
cd dgnwg02lm-firmware/mw320
python3 tools/holen.py      # holt vier fremde Projekte neben dieses Repo
make -j4
make -j4 INITIAL=1
```

Ergebnis: `out/dgw/dgw.bin` und `out/dgw-initial/dgw-initial.bin`. Mehr dazu in [mw320/README.md](mw320/README.md).

Die Weboberfläche liegt in `app/web/*.html`. Ihre Texte sind deutsch, die englischen stehen in `app/web/en.json`, auch die für Meldungen des Gateways. `app/web/lang.js` tauscht sie im Browser aus. Was Home Assistant zeigt, übersetzt das Gateway selbst mit derselben Tabelle (`app/src/english.c`). Nach Änderungen `python3 tools/make_page.py` ausführen, danach zeigt `python3 tests/host/test_page.py`, welche Übersetzung fehlt.

Die Router-Firmware für den Zigbee-Chip baut `python3 zigbee/bauen.py`, siehe [zigbee/README.md](zigbee/README.md).

## Releases und Prüfungen auf GitHub

- **Release:** Jeder Push wird gebaut und getestet. Steht in `mw320/Makefile` eine `VERSION`, die es noch nicht als Release gibt, entsteht auf dem Hauptzweig von selbst eins, mit der Router-Firmware für den Zigbee-Chip. Der Text kommt aus dem Abschnitt der Version in `CHANGELOG.md` und `CHANGELOG.en.md`.
- **Sicherheit:** Jede Woche und bei jedem Push prüfen CodeQL den eigenen Code und Gitleaks auf hochgeladene Passwörter. Neue Fassungen und bekannte Lücken der fremden Teile (`mw320/fremd.json`) meldet wöchentlich ein Issue. Lücken, die die Firmware nicht betreffen, kommen mit Begründung in `mw320/fremd-geprueft.json`, zum Beispiel `{"CVE-2020-1234": "SNMP wird nicht benutzt"}`.
- **Dependabot** schlägt neue Fassungen der Actions und der Python-Pakete für die Tests als Pull Request vor.
- **Signatur:** `tools/signieren.py schluessel <Ordner>` erzeugt ein Schlüsselpaar. Mit dem privaten Schlüssel als Secret `SIGNIERSCHLUESSEL` signiert der Ablauf die Firmware beider Chips in jedem Release. Der öffentliche steht in `app/src/sign_key.h` und ist Teil der Firmware. Fehlt eins von beiden, bricht der Ablauf vor dem Release ab.
- **Eigener Fork:** eigenes Schlüsselpaar erzeugen (vorher `app/src/sign_key.h` löschen) und `REPO` in `mw320/Makefile` ändern. Die Gateways suchen dann in deinem Repo. Ohne `sign_key.h` entsteht eine Firmware, die nicht auf GitHub sucht.

## Tests

```sh
python3 -m venv ../venv && ../venv/bin/pip install --require-hashes -r tests/requirements.txt    # Python 3.12
DGW_PYTHON=$PWD/../venv/bin/python tests/host/run.sh "$PWD/mw320/out/dgw/dgw.bin"
DGW_PYTHON=$PWD/../venv/bin/python tests/host/swd.sh "$PWD/mw320/out"
python3 tests/test_docs.py
```

- `run.sh` übersetzt den Quelltext für den PC und prüft jeden Teil einzeln, dazu die Verbindung mit der Bibliothek von Home Assistant, die Signatur und die Updates von einem nachgebauten GitHub (`tests/github.py`).
- `run.sh` nimmt als zweite Angabe die Router-Firmware (`mw320/out/zigbee/LumiRouter-DGNWG02LM.bin`). Ohne sie reicht den Tests ein Ersatz.
- `swd.sh` prüft die SWD-Skripte gegen einen nachgebauten Chip.
- `test_docs.py` vergleicht jede deutsche Anleitung mit ihrer englischen Fassung (`*.en.md`) und prüft die Links.
- Der fertige ARM-Code läuft in einem Emulator, siehe [mw320/README.md](mw320/README.md#tests). Vor jeder Weitergabe ausführen: Die Tests auf dem PC sehen Fehler nicht, die es nur auf dem Chip gibt.
- `sim.c` und `sim_ha.c` sind Simulatoren für die Weboberfläche und für Home Assistant.

## Werkzeuge

| Datei | Zweck |
|---|---|
| `tools/swd_flashen.py` | Firmware per SWD in Bank B schreiben und starten |
| `tools/swd_umschalten.py` | Versionen in beiden Bänken zeigen, andere Bank starten, ersten Block reparieren |
| `tools/swd_diagnose.py` | zeigt, was die laufende Firmware macht, mit IP- und MAC-Adresse |
| `tools/swd_sichern.py` | Flash bis zum Ende der zweiten Bank per SWD sichern, für den Notfall |
| `tools/swd_basis.py`, `tools/schnell/` | gemeinsamer Teil und das kleine Leseprogramm für den Chip |
| `tools/make_page.py` | baut die Weboberfläche in die Firmware ein, mit den englischen Texten |
| `tools/make_sounds.py` | baut die Aufnahmen aus `app/sounds` in die Firmware ein |
| `zigbee/bauen.py` | baut die Router-Firmware des Zigbee-Chips |
| `tools/check_mrvl.py` | prüft die fertige Firmware auf Aufbau |
| `tools/signieren.py` | Schlüssel erzeugen, Firmware signieren und prüfen |
| `mw320/tools/holen.py`, `mw320/tools/neues.py` | fremde Teile holen, nach neuen Fassungen und Lücken suchen |

`swd_diagnose.py` braucht die Adressen des jeweiligen Builds. Den Eintrag für eine selbst gebaute Firmware gibt `mw320/tests/test_diagnose.py <axf> "<Version>"` aus.

## Sicherheit

- Setze ein Web-Passwort mit mindestens 8 Zeichen. Es schützt die Weboberfläche und das Einrichtungs-WLAN. Ohne gilt dort `gateway2setup`, und das steht hier.
- Weboberfläche und MQTT sind nicht verschlüsselt.
- Firmware von GitHub spielt das Gateway nur ein, wenn sie mit dem Schlüssel des Projekts signiert und neuer als die vorhandene ist, auch auf dem Zigbee-Chip. Vorher startet nichts aus der anderen Bank, und der Zigbee-Chip bleibt, wie er ist. Dateien aus dem Browser prüft es nicht auf eine Signatur.
- Das Gateway gehört ins Heimnetz, nicht ins Internet.

## Flash-Aufteilung

| Partition | Start | Größe | nach der ersten Firmware über 600 KB |
|---|---|---|---|
| boot2 | 0x0 | 0x4000 | unverändert |
| Partitionstabellen | 0x4000, 0x5000 | je 0x1000 | unverändert |
| psm | 0x6000 | 0x4000 | unverändert |
| appfw A | 0xa000 | 0x96000 | 0x100000 |
| userdata | 0xa0000 | 0xa000 | entfällt |
| mcufw | 0xaa000 | 0x60000 | entfällt |
| wififw (unbenutzt) | 0x10a000, 0x13a000 | je 0x30000 | unverändert |
| appfw B | 0x16a000 | 0x96000 | 0x100000 |
| musicfw (eigene Töne, je 0x1c0000) | 0x200000 | 0xe00000, 8 Plätze | ab 0x3c0000, 7 Plätze |

Das Vergrößern macht `app/src/layout.c` vor dem Einspielen. Ein eigener Ton auf dem ersten Platz zieht dabei auf einen freien um.

Einstellungen liegen im psm unter dem Modul `dgw` (mqtt_host, mqtt_port, mqtt_user, mqtt_pass, web_pass, api_key, ha_direct, hostname, volume2, led, led_rgb_ord, night, night_lx, night_led, night_vol, warn, warn_wlan, warn_ha, warn_sec, warn_tone, setup_auto, setup_tmp, upd_git, btn_stop, btn_light, lux_raw, lux_ref, btn_idle, confirmed, bootcnt, rollback, tz, ntp, wk_on, wk_time, wk_days, wk_tone, wk_vol, wk_light, wk_snooze, wk_from, zb_dbm, zb_on, dev_name). Die WLAN-Daten stehen im Modul `network`.

## Lizenz und Quelle

Der eigene Code steht unter der [Apache-Lizenz 2.0](LICENSE). Du darfst ihn benutzen, ändern und weitergeben, auch in anderen Projekten. Gibst du ihn weiter, auch verändert oder als Teil von etwas anderem, müssen die Lizenz und der Hinweis aus [NOTICE](NOTICE) dabei bleiben:

> Quelle: https://github.com/steigerbalett

Auch wenn du die Firmware nur vorstellst, zum Beispiel in einem Artikel oder Video, nenne bitte diese Quelle. Für die fertigen `.bin` gilt zusätzlich ihre `LIZENZ.txt` oder `LIZENZ-ZIGBEE.txt`, für fremde Teile [THIRD_PARTY.md](THIRD_PARTY.md).
