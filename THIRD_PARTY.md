# Fremde Teile und Marken

**Deutsch** | [English](THIRD_PARTY.en.md)

Der eigene Code in diesem Repo steht unter der Apache-Lizenz 2.0 (`LICENSE`), der Hinweis auf die Quelle steht in `NOTICE`. Ausnahmen und Voraussetzungen:

| Teil | Wo | Lizenz |
|---|---|---|
| BearSSL (Auszug, unverändert) | `app/bearssl` | MIT, Copyright (c) 2016 Thomas Pornin, siehe `app/bearssl/LICENSE.txt` |
| Nummern der Nachrichten und Felder der ESPHome-API | `app/src/api.c` | aus `api.proto` von [aioesphomeapi](https://github.com/esphome/aioesphomeapi), MIT |
| Aufnahme "Bellender Hund" | `app/sounds/dog.wav`, `app/src/recorded.h` | Ausschnitt aus "Dog Barks.wav" von UnderlinedDesigns ([freesound 191687](https://freesound.org/s/191687/)), CC0 |
| Aufnahme "Krähender Hahn" | `app/sounds/rooster.wav`, `app/src/recorded.h` | Ausschnitt aus "Cock-a-doodle-doo" von cocoricosound ([freesound 208021](https://freesound.org/s/208021/)), CC0 |
| Änderungen am Lumi Router | `zigbee/*.patch` | Apache-2.0, wie [Lumi-Router-JN5169](https://github.com/igorlistopad/Lumi-Router-JN5169) |

Beide Aufnahmen stammen aus dem Teil ESC-10 der Sammlung [ESC-50](https://github.com/karolpiczak/ESC-50) von Karol J. Piczak ([CC BY 3.0](https://creativecommons.org/licenses/by/3.0/)). Sie sind gekürzt, unter 250 Hz gefiltert, auf 11025 Hz umgerechnet und für die Firmware gepackt.

## Nicht in diesem Repo

- **Marvell-SDK** ([amazon-freertos](https://github.com/aws/amazon-freertos), `vendors/marvell`): Zum Bauen nötig, aber nicht enthalten. Es gilt das "Marvell Use License Agreement for public github" (`vendors/marvell/LICENSE`). Abschnitt 2.1 (iii) erlaubt die Weitergabe in fertiger Form als Teil eigener Software für Chips von Marvell. Nach Abschnitt 3.2 gehört dazu eine Lizenz mit mindestens demselben Schutz: **jede `.bin` nur zusammen mit ihrer `LIZENZ.txt`**. Zerlegen der Bibliotheken ist verboten.
- **FreeRTOS** (MIT), **lwIP** (BSD) und **Eclipse Paho MQTT** (EDL 1.0): werden beim Bauen geholt, ihre Lizenztexte kommen in die `LIZENZ.txt`.
- **Lumi Router** (Apache-2.0) und **NXP-SDK** für den Zigbee-Chip: `zigbee/bauen.py` holt sie beim Bauen. NXP erlaubt die Nutzung nur auf NXP-Chips, und der Vermerk von NXP gehört zu jeder Kopie: **`LumiRouter-DGNWG02LM.bin` nur zusammen mit `LIZENZ-ZIGBEE.txt`**.

Der Code ist unabhängig geschrieben. Anschlüsse und Einstellungen der Hardware wurden am eigenen Gerät ermittelt, soweit sie nötig sind, damit diese Firmware darauf läuft.

## Marken

Xiaomi, Marvell, NXP, ESPHome und Home Assistant sind Marken ihrer Inhaber. Die Namen stehen hier nur, um Gerät, Chips und passende Software zu bezeichnen. Dieses Projekt gehört zu keinem dieser Anbieter und wird von keinem unterstützt. Die Firmware spricht das Protokoll von ESPHome, ist aber kein ESPHome.
