# Third-party parts and trademarks

[Deutsch](THIRD_PARTY.md) | **English**

The project's own code in this repo is under the Apache License 2.0 (`LICENSE`), the note about the source is in `NOTICE`. Exceptions and requirements:

| Part | Where | Licence |
|---|---|---|
| BearSSL (excerpt, unchanged) | `app/bearssl` | MIT, Copyright (c) 2016 Thomas Pornin, see `app/bearssl/LICENSE.txt` |
| Numbers of the messages and fields of the ESPHome API | `app/src/api.c` | from `api.proto` of [aioesphomeapi](https://github.com/esphome/aioesphomeapi), MIT |
| Changes to the Lumi Router | `zigbee/*.patch` | Apache-2.0, like [Lumi-Router-JN5169](https://github.com/igorlistopad/Lumi-Router-JN5169) |

## Not in this repo

- **Marvell SDK** ([amazon-freertos](https://github.com/aws/amazon-freertos), `vendors/marvell`): necessary for building, but not included. The "Marvell Use License Agreement for public github" (`vendors/marvell/LICENSE`) applies. Section 2.1 (iii) allows passing it on in finished form as part of your own software for chips by Marvell. According to section 3.2 this needs a licence with at least the same protection: **every `.bin` only together with its `LIZENZ.txt`**. Taking the libraries apart is forbidden.
- **FreeRTOS** (MIT), **lwIP** (BSD) and **Eclipse Paho MQTT** (EDL 1.0): are fetched when building, their licence texts go into `LIZENZ.txt`.
- **Lumi Router** (Apache-2.0) and **NXP SDK** for the Zigbee chip: `zigbee/bauen.py` fetches them when building. NXP allows the use only on NXP chips, and the notice by NXP belongs to every copy: **`LumiRouter-DGNWG02LM.bin` only together with `LIZENZ-ZIGBEE.txt`**.

The code was written independently. Connections and settings of the hardware were determined on the author's own device as far as they are necessary for this firmware to run on it.

## Trademarks

Xiaomi, Marvell, NXP, ESPHome and Home Assistant are trademarks of their owners. The names are used here only to identify the device, the chips and suitable software. This project does not belong to any of them and is not supported by any of them. The firmware speaks the protocol of ESPHome, but it is not ESPHome.
