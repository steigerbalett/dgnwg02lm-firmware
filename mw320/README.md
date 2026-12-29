# Aufbau, Bauen und Tests

**Deutsch** | [English](README.en.md)

Der Code der Firmware liegt in `../app`. Hier ist alles, was sie mit dem Marvell-SDK aus [amazon-freertos](https://github.com/aws/amazon-freertos) verbindet. Dessen Lizenz erlaubt, eine fertige `.bin` zusammen mit einem passenden Lizenztext weiterzugeben.

| Teil | Fassung |
|---|---|
| Marvell-SDK | WMSDK mw320 aus amazon-freertos, "Marvell Use License Agreement for public github" |
| FreeRTOS | FreeRTOS-Kernel V10.4.3-LTS-Patch-3, FPU wird benutzt |
| Netzwerk | lwIP 2.2.1 mit den Sicherheitskorrekturen aus `patches` |
| Firmware des WLAN-Chips | 14.88.36.p135, steckt gepackt in der `.bin` und passt genau zum Treiber daneben |
| Größe | 568 KB, Initial-Version 397 KB, Platz ist für je 1024 KB |

## Wenn eine neue Firmware nicht läuft

Kommt sie nicht ins WLAN, startet nach spätestens 10 Minuten wieder die vorige. **Strom dabei anlassen** und danach `http://<IP des Gateways>/log` öffnen: Dort steht, was die neue Firmware zuletzt gemeldet hat, ohne Name und Passwort des WLAN.

Startet sie gar nicht, zählt sie das selbst mit und wechselt nach dem vierten Versuch in die andere Bank (`src/early.c`). Das dauert ein paar Sekunden, oder etwa drei Minuten, wenn sie hängt statt abzustürzen. Es geht auch dann, wenn weder Ring noch Taste funktionieren. In der anderen Bank muss dafür eine vollständige Firmware liegen.

Meldet sich trotzdem nichts mehr: Taste beim Einstecken halten, bis der Ring grün wird, dann loslassen. Das startet die andere Bank. Per SWD zeigt `tools/swd_diagnose.py` den Zustand und dieselben Ausgaben.

## Bauen (Linux oder WSL)

```sh
sudo apt install gcc-arm-none-eabi libnewlib-arm-none-eabi make python3 git
python3 tools/holen.py
make -j4
make -j4 INITIAL=1
```

`holen.py` legt die vier fremden Projekte neben dieses Repo, genau in der Fassung aus `fremd.json`. Liegen sie woanders, nimm `holen.py <Ordner>` und `make FREMD=<Ordner>`.

Ergebnis: `out/dgw/dgw.bin` und `out/dgw-initial/dgw-initial.bin`, jeweils mit `LIZENZ.txt`. Mit GCC 13.2 aus Ubuntu 24.04 ist das Ergebnis immer Byte für Byte gleich: Das Datum darin ist das des letzten Commits, der `app` oder `mw320` geändert hat.

Eine neue Fassung herausgeben: `VERSION` im `Makefile` erhöhen, je einen Abschnitt in `CHANGELOG.md` und `CHANGELOG.en.md` schreiben, pushen.

## Weitergeben

- Immer die `.bin` **zusammen mit ihrer `LIZENZ.txt`**. Sie enthält die Bedingungen für die Teile von Marvell und die Lizenztexte aller anderen Teile.
- Die Bibliotheken und die WLAN-Firmware von Marvell nie einzeln weitergeben, nur als Teil der fertigen Firmware.
- Die geschlossenen Bibliotheken (`vendors/marvell/WMSDK/mw320/bin/libs`) nicht disassemblieren oder zerlegen, das verbietet die Lizenz.
- Das SDK enthält mit `heap_marvell.c` auch eine Datei unter der GPL. Sie wird hier nicht benutzt, `src/heap.c` ersetzt sie.

Das ist unsere Lesart der Lizenzen, keine Rechtsberatung.

## Tests

`tests/emu.py` stellt Chip, Flash, Bootloader, Ton, Zigbee-Chip und das Netz nach, darin läuft der fertige ARM-Code. Nur den WLAN-Teil von Marvell ersetzt `tests/fake_wlan.c`.

```sh
make -j4 EMU=1 && make -j4 EMU=1 INITIAL=1
sudo tests/alle.sh                                  # alles, etwa 10 Minuten. Oder einzeln:
sudo python3 tests/test_firmware.py out einrichten       # zuerst
sudo python3 tests/test_firmware.py out ha               # auch wecker, github, zigbee, zigbee_ha, update, rueckfall, wlan, initial, gross, gross_b, dauer
sudo python3 tests/test_diagnose.py out
sudo python3 tests/test_early.py out                # macht den Start an 11 Stellen kaputt
```

- Nötig sind root für eine Netzwerkkarte `tap` und die Python-Pakete aus `../tests/requirements.txt`.
- Bei einem langsamen oder ausgelasteten Rechner geht die Uhr des nachgebauten Geräts langsamer. Die Tests dauern dann länger, das Ergebnis ist dasselbe.
- Mit verschiedenen `DGW_NR=0` bis `9` laufen mehrere Teile gleichzeitig.
- `DGW_PRIO=f0` rechnet mit 4 statt 3 Bits für den Vorrang der Interrupts. Der Chip hat 3, Datenblatt und SDK nennen 4.
- `tests/test_wlanfw.c` entpackt die WLAN-Firmware mit dem Code des SDK und vergleicht sie mit dem Original.
- Den Eintrag für `tools/swd_diagnose.py` gibt `tests/test_diagnose.py <dgw.axf> "<Version>"` aus. Er gilt nur für genau diesen Build.

## Aufbau

| Datei | Zweck |
|---|---|
| `src/start.c` | Start von FreeRTOS, Absturz, Einstellungen (PSM), Ort der WLAN-Firmware |
| `src/early.c` | Rückfall in die andere Bank, wenn die Firmware nicht einmal startet |
| `src/wlan.c` | Heimnetz und Einrichtungs-WLAN über die Bibliothek `libwlcmgr.a` |
| `src/netz.c`, `inc/lwipopts.h` | Verbindung zwischen WLAN-Treiber und lwIP |
| `src/dhcpd.c` | DHCP für das Einrichtungs-WLAN |
| `src/heap.c` | freier Speicher |
| `src/log.c` | letzte Ausgaben, die einen Neustart überstehen |
| `src/wlanfw.S`, `tools/wlanfw.py` | WLAN-Firmware in der `.bin` |
| `tools/mkbin.py` | macht aus dem ELF die `.bin` für den Bootloader |
| `fremd.json`, `tools/holen.py`, `tools/neues.py` | fremde Projekte: Fassungen, holen, nach neuen und nach Lücken suchen |
| `tools/paket.py` | stellt die Dateien eines Releases zusammen |
| `tools/lizenz.py`, `LIZENZ-BIN.txt` | Lizenztext, der zu jeder `.bin` gehört |
