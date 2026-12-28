# Custom firmware for the Xiaomi Gateway 2 (DGNWG02LM)

[Deutsch](README.md) | **English**

*For the Chinese gateway DGNWG02LM (lumi.gateway.v3) with the Wi-Fi chip Marvell 88MW300 and the Zigbee chip NXP JN5169.*

The LED ring becomes a lamp, the speaker becomes a siren and speaks announcements, the Zigbee chip becomes a router. Everything runs in your home network, without the Xiaomi cloud. Home Assistant connects directly or over MQTT, and there is a web interface as well.

> **Not an official project** of Xiaomi, Marvell, NXP, ESPHome or Home Assistant. Use it at your own risk. The gateway has to be opened once, and that is done **only without mains voltage**: power the open board exclusively from an external 3.3 V supply.

- **[Guide](docs/Anleitung.en.md):** opening, flashing, setting up, updating
- **[Third-party parts and trademarks](THIRD_PARTY.en.md):** what is included, what is not, and what to observe when you pass on a finished `.bin`
- **[Structure, building and tests](mw320/README.en.md)**
- **[Router firmware for the Zigbee chip](zigbee/README.en.md)**
- **[Changes](CHANGELOG.en.md)**

The source code, its comments and the output of the scripts are in German.

## Functions

- **Light:** RGB ring with steady light, blink, fast blink, flash, pulse, SOS and rainbow. The state survives a restart
- **Sound:** 14 built-in tones, up to 8 of your own with 41 seconds each (upload in the browser; 7 once a firmware of more than 600 KB has been installed), speech output from Home Assistant
- **Alarm clock:** set in Home Assistant or in the web interface, with a sunrise on the ring, a tone that gets louder, and snooze. You snooze and stop it with the button and in Home Assistant. It runs on the gateway itself
- **Sensors:** brightness in lux (preliminary values, can be calibrated), button (single, double, long), Zigbee network, diagnostic values
- **Button without Home Assistant:** ends alarm sounds and the alarm clock, switches the light if you want
- **Home Assistant:** directly over the protocol of ESPHome (encrypted) or over MQTT with discovery
- **Web interface:** in German and English, with light, sound, alarm clock, Zigbee, settings, updates, password protection, backup of the settings and factory settings
- **Wi-Fi:** setup Wi-Fi with captive portal, which also opens when your own Wi-Fi is gone for a longer time. The hostname and the name of the device can be changed
- **Updates:** The gateway finds new releases on GitHub by itself, for itself and for the Zigbee chip, and installs them when you tell it to, with a checked signature. Also as a file in the browser. Two banks, a check before switching, automatic fallback to the previous firmware
- **Zigbee:** The JN5169 can be flashed and paired in the web interface. Its router firmware is ready-made in every release, the transmit power can be set. The router reports to the coordinator regularly, the web interface shows whether it answers. If you do not need Zigbee, you can turn the chip off completely
- **Optional, off at first:** night mode by brightness, warning when Wi-Fi or Home Assistant fail
- **Initial version:** only Wi-Fi setup and update, for the first flashing over SWD

### Tones

| Name in Home Assistant | with `siren.turn_on` over MQTT | Sound | without a duration |
|---|---|---|---|
| Alarm | `alarm` | alarm, two tones | 60 s |
| Fire | `fire` | fire, three long tones | 60 s |
| Siren | `sweep` | rises once per second | 60 s |
| Fast siren | `yelp` | fast up and down | 60 s |
| Two-tone horn | `hilo` | two tones, as the German police | 60 s |
| Beep | `beep` | short beeps | 60 s |
| Alarm clock | `clock` | alarm clock | 60 s |
| Doorbell | `doorbell` | doorbell | once |
| Knock on the door | `knock` | knock on the door | once |
| Barking dog | `dog` | a dog, four barks | once |
| Crowing rooster | `rooster` | a rooster crows | once |
| Gong | `gong` | gong | once |
| Reminder | `reminder` | reminder | once |
| Confirmation | `ok` | confirmation | once |

The speaker is small: announcements, music, recordings and your own tones are adapted to it, the bass below 360 Hz is removed, the sound is evened out and quiet parts get louder (`app/src/speaker.c`).

Your own tones appear under their names in the same list and play once if no duration is given. Without a browser: `POST /tone?name=...` with raw data (22050 Hz, mono, 16 bit, little endian) and the header `X-DGW: 1`.

## Direct connection with Home Assistant

The firmware speaks the "native API" of ESPHome (port 6053) and announces itself over mDNS as `dgw-<ID>.local` and under its hostname. No ESPHome runs on the gateway.

- **Speech output:** `tts.speak` with the media player "Speaker". Home Assistant converts the sound to WAV with 22050 Hz, mono, the gateway loads it over HTTP or HTTPS
- **HTTPS:** TLS 1.2 with ECDHE and AES-GCM or ChaCha20-Poly1305. Every certificate is accepted, also self-signed ones. The sound is encrypted, but the server is not verified. If the address Home Assistant names cannot be reached, the gateway takes the one it connects from
- **Actions:** `esphome.dgw_<id>_play_sound` (`sound`, `duration`, `volume`) and `esphome.dgw_<id>_light_signal` (`color`, `effect`, `duration`, `brightness`). The names from before 0.9.3, `ton_abspielen` and `licht_signal`, still work
- **Encryption:** `Noise_NNpsk0_25519_ChaChaPoly_SHA256`. Home Assistant assigns the key by itself when it connects for the first time

### Playing sounds with a drop-down list

The action `play_sound` only has a text field for the sound. Home Assistant shows no drop-down list for actions of ESPHome devices, the gateway cannot change that. There are two ways to get a list:

**With the entities of the gateway:** Choose the sound in "Sound", then switch on "Siren". Switching it off ends the sound. Duration and volume are the usual ones. In an automation these are the actions `select.select_option` and `switch.turn_on`.

**With a script:** Sound, duration and volume are then in one action. In Home Assistant create a new script under **Settings > Automations & scenes > Scripts**, choose "Edit in YAML" and paste this:

```yaml
alias: Play gateway sound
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
        custom_value: true  # type in the name of your own sounds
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
    name: Duration (0 = as usual)
    default: 0
    selector:
      number: {min: 0, max: 600, unit_of_measurement: s}
  volume:
    name: Volume (-1 = as set)
    default: -1
    selector:
      number: {min: -1, max: 100, unit_of_measurement: "%"}
sequence:
  - action: esphome.dgw_a1b2c3_play_sound  # a1b2c3 = device ID from the overview of the gateway
    data:
      sound: "{{ sound }}"
      duration: "{{ duration | default(0) | int }}"
      volume: "{{ volume | default(-1) | int }}"
```

After that the script is available as an action in automations. With several gateways each one needs its own script with its device ID.

## Flashing in two stages

1. **Initial version** (`dgw-initial-<version>.bin`): once over SWD, for this the gateway has to be opened. It sets up the Wi-Fi and accepts updates, nothing more.
2. **Firmware** (`dgw-<version>.bin`): in the browser, the case stays closed. All further updates work the same way.

The initial version can be installed in the browser as well. This is only necessary when you come from a very old version.

Both files also contain the firmware of the Wi-Fi chip, so new versions of it come with a normal update. The Zigbee chip has a firmware of its own, the [router firmware](docs/Anleitung.en.md#9-zigbee-chip) (`LumiRouter-DGNWG02LM.bin`). The gateway writes it to the chip, the case stays closed.

## Building (Linux or WSL)

```sh
sudo apt install gcc-arm-none-eabi libnewlib-arm-none-eabi make python3 git
cd dgnwg02lm-firmware/mw320
python3 tools/holen.py      # fetches four foreign projects and puts them next to this repo
make -j4
make -j4 INITIAL=1
```

Result: `out/dgw/dgw.bin` and `out/dgw-initial/dgw-initial.bin`. More about it in [mw320/README.en.md](mw320/README.en.md).

The web interface is in `app/web/*.html`. Its texts are German, the English ones are in `app/web/en.json`, also those for the messages of the gateway. `app/web/lang.js` exchanges them in the browser. What Home Assistant shows is translated by the gateway itself with the same table (`app/src/english.c`). After changes run `python3 tools/make_page.py`, then `python3 tests/host/test_page.py` shows which translation is missing.

The router firmware for the Zigbee chip is built by `python3 zigbee/bauen.py`, see [zigbee/README.en.md](zigbee/README.en.md).

## Releases and checks on GitHub

- **Release:** Every push is built and tested. If `mw320/Makefile` contains a `VERSION` that has no release yet, one is created automatically on the default branch, with the router firmware for the Zigbee chip. Its text comes from the section of that version in `CHANGELOG.md` and `CHANGELOG.en.md`.
- **Security:** Every week and with every push CodeQL checks the project's own code and Gitleaks looks for uploaded passwords. An issue reports new versions and known vulnerabilities of the foreign parts (`mw320/fremd.json`) every week. Vulnerabilities that do not affect the firmware go into `mw320/fremd-geprueft.json` with a reason, for example `{"CVE-2020-1234": "SNMP is not used"}`.
- **Dependabot** suggests new versions of the actions and of the Python packages for the tests as pull requests.
- **Signature:** `tools/signieren.py schluessel <folder>` creates a key pair. With the private key as the secret `SIGNIERSCHLUESSEL` the workflow signs the firmware of both chips in every release. The public key is in `app/src/sign_key.h` and part of the firmware. If one of them is missing, the workflow stops before the release.
- **Your own fork:** create your own key pair (delete `app/src/sign_key.h` first) and change `REPO` in `mw320/Makefile`. The gateways then look in your repo. Without `sign_key.h` you get a firmware that does not look on GitHub.

## Tests

```sh
python3 -m venv ../venv && ../venv/bin/pip install --require-hashes -r tests/requirements.txt    # Python 3.12
DGW_PYTHON=$PWD/../venv/bin/python tests/host/run.sh "$PWD/mw320/out/dgw/dgw.bin"
DGW_PYTHON=$PWD/../venv/bin/python tests/host/swd.sh "$PWD/mw320/out"
python3 tests/test_docs.py
```

- `run.sh` compiles the source code for the PC and checks every part on its own, also the connection with the library of Home Assistant, the signature and the updates from a replica of GitHub (`tests/github.py`).
- `run.sh` takes the router firmware (`mw320/out/zigbee/LumiRouter-DGNWG02LM.bin`) as a second argument. Without it a substitute is enough for the tests.
- `swd.sh` checks the SWD scripts against a replica of the chip.
- `test_docs.py` compares every German document with its English version (`*.en.md`) and checks the links.
- The finished ARM code runs in an emulator, see [mw320/README.en.md](mw320/README.en.md#tests). Run it before you pass anything on: the tests on the PC do not see errors that only exist on the chip.
- `sim.c` and `sim_ha.c` are simulators for the web interface and for Home Assistant.

## Tools

| File | Purpose |
|---|---|
| `tools/swd_flashen.py` | write firmware into bank B over SWD and start it |
| `tools/swd_umschalten.py` | show the versions in both banks, start the other bank, repair the first block |
| `tools/swd_diagnose.py` | shows what the running firmware is doing, with IP and MAC address |
| `tools/swd_sichern.py` | back up the flash up to the end of the second bank over SWD, for emergencies |
| `tools/swd_basis.py`, `tools/schnell/` | common part and the small reading program for the chip |
| `tools/make_page.py` | builds the web interface into the firmware, with the English texts |
| `tools/make_sounds.py` | builds the recordings from `app/sounds` into the firmware |
| `zigbee/bauen.py` | builds the router firmware of the Zigbee chip |
| `tools/check_mrvl.py` | checks the structure of the finished firmware |
| `tools/signieren.py` | create keys, sign and check firmware |
| `mw320/tools/holen.py`, `mw320/tools/neues.py` | fetch foreign parts, look for new versions and vulnerabilities |

`swd_diagnose.py` needs the addresses of each build. `mw320/tests/test_diagnose.py <axf> "<version>"` prints the entry for a firmware you have built yourself.

## Security

- Set a web password with at least 8 characters. It protects the web interface and the setup Wi-Fi. Without it `gateway2setup` applies there, and that is written here.
- The web interface and MQTT are not encrypted.
- The gateway only installs firmware from GitHub if it is signed with the key of the project and newer than the present one, also on the Zigbee chip. Before that nothing starts from the other bank, and the Zigbee chip stays as it is. Files from the browser are not checked for a signature.
- The gateway belongs into your home network, not on the internet.

## Flash layout

| Partition | Start | Size | after the first firmware of more than 600 KB |
|---|---|---|---|
| boot2 | 0x0 | 0x4000 | unchanged |
| partition tables | 0x4000, 0x5000 | 0x1000 each | unchanged |
| psm | 0x6000 | 0x4000 | unchanged |
| appfw A | 0xa000 | 0x96000 | 0x100000 |
| userdata | 0xa0000 | 0xa000 | gone |
| mcufw | 0xaa000 | 0x60000 | gone |
| wififw (unused) | 0x10a000, 0x13a000 | 0x30000 each | unchanged |
| appfw B | 0x16a000 | 0x96000 | 0x100000 |
| musicfw (your own tones, 0x1c0000 each) | 0x200000 | 0xe00000, 8 places | from 0x3c0000, 7 places |

`app/src/layout.c` enlarges them before installing. A tone of your own in the first place moves to a free one.

The settings are in the psm under the module `dgw` (mqtt_host, mqtt_port, mqtt_user, mqtt_pass, web_pass, api_key, ha_direct, hostname, volume2, led, led_rgb_ord, night, night_lx, night_led, night_vol, warn, warn_wlan, warn_ha, warn_sec, warn_tone, setup_auto, setup_tmp, upd_git, btn_stop, btn_light, lux_raw, lux_ref, btn_idle, confirmed, bootcnt, rollback, tz, ntp, wk_on, wk_time, wk_days, wk_tone, wk_vol, wk_light, wk_snooze, wk_from, zb_dbm, zb_on, dev_name). The Wi-Fi data is in the module `network`.

## Licence and source

The project's own code is under the [Apache License 2.0](LICENSE). You may use, change and pass it on, also in other projects. If you pass it on, also changed or as part of something else, the licence and the note from [NOTICE](NOTICE) have to stay with it:

> Source: https://github.com/steigerbalett

Also if you only present the firmware, for example in an article or a video, please name this source. For the finished `.bin` files their `LIZENZ.txt` or `LIZENZ-ZIGBEE.txt` applies as well, for foreign parts [THIRD_PARTY.en.md](THIRD_PARTY.en.md).
