# Guide: custom firmware on the Xiaomi Gateway 2

[Deutsch](Anleitung.md) | **English**

Applies to the Chinese Gateway 2 with the model number **DGNWG02LM** (lumi.gateway.v3). The European version DGNWG05LM is a different device with a different main chip, nothing in here fits it.

The steps in short: open the gateway, write the initial version over SWD, close it, do the rest in the browser. The rest is the firmware of the gateway and the [router firmware for the Zigbee chip](#9-zigbee-chip). After that the gateway does not have to be opened again. A way back to the original firmware is not intended.

## 1. Safety

- Never connect it to 230 V while the case is open. Unplug the gateway, wait a few minutes, then open it. The open board gets its power **only from the external 3.3 V supply** at the pin header, at least 500 mA. Never 5 V. Do not use the 3.3 V output of the ST-Link as a supply, it is too weak for that. Plug the gateway in again only when the case is closed and no wires stick out any more.
- The built-in power supply sits separately in the base, with the lid open no 230 V can be touched there. So if you know what you are doing, you can also just take off the upper lid, solder the 4 wires and use the internal power supply. But never touch the lower board with the power supply - danger to life!
- **Note:** The backups contain your **Wi-Fi password and the token** of the gateway. Do not pass them on, not in an issue either.

## 2. What you need

- ST-Link V2 (a cheap clone is enough) and wires
- Optional: 3.3 V power supply with at least 500 mA
- Multimeter
- Windows PC with [Python 3](https://www.python.org/downloads/) and [OpenOCD 0.12](https://openocd.org) in `C:\openocd`. If OpenOCD is somewhere else or you use Linux, give the path in the environment variable `OPENOCD`
- from the latest release `swd-werkzeuge.zip` (scripts and initial version) and `dgw-<version>.bin` (the firmware). If you want to build them yourself, the steps are in the [README](../README.en.md#building-linux-or-wsl)

The scripts print their messages in German. This guide explains the important ones.

## 3. Connecting

Next to the Wi-Fi module MHCW02P there is a header with 2×5 contacts. The odd numbers are in one row, the even numbers in the other. Pin 1 is rectangular.

| Pin | Signal | Connect to | Pin | Signal | Connect to |
|---|---|---|---|---|---|
| **1** | SWDIO | ST-Link SWDIO | **2** | 3.3 V | stays free (or: supply + ) |
| **3** | SWCLK | ST-Link SWCLK | **4** | RX (console) | stays free |
| **5** | | stays free | **6** | GND | ST-Link GND (or: and supply − ) |
| **7** | | stays free | **8** | TX (console) | stays free |
| **9** | | stays free | **10** | Reset | loose wire, touch GND with it for a moment to reset |

Measure before you switch it on: pin 6 must have continuity to the ground of the board, for example to the bracket of the switch. There must be no short circuit between pin 2 and pin 6. If this does not fit, you are counting from the wrong end.
Measure before you plug it in: pin 6 must have no continuity to a pin of the 230 V plug -> otherwise use an external 3.3 V supply.

## 4. Backup for emergencies

Put the files from `swd-werkzeuge.zip` into a folder and open a command prompt there. Then switch on the power supply and run:

```
py swd_sichern.py
```

This writes nothing to the gateway and creates `gateway-sicherung.bin`. The boot loader is in it too. If the boot loader breaks during flashing, only this file brings it back. Keep it in a second place, it contains the Wi-Fi password and the token.

If the script does not find the gateway, a reset as in the next section helps.

## 5. Flashing the initial version

The initial version only sets up the Wi-Fi and accepts updates. The normal firmware is added in the browser afterwards.

1. Start `py swd_flashen.py` and hold the reset wire against GND for a moment so that the gateway boots again. If the script finds nothing, change the order: first the reset, then the script immediately. The right timing matters.

   Then wait for `FERTIG` (done)! This can well take a few minutes and looks as if the system had frozen. Never disconnect the power. You can stop the script with [Ctrl] + [C] (which again takes a moment) and start it again.

   **Exception:** If the note about the block with the boot loader (`Jetzt wird der Block mit dem Bootloader geschrieben`) appears, do not disconnect power or ST-Link under any circumstances, and do not stop the script any more!
2. Unplug the ST-Link, disconnect the power supply for a moment and connect it again.
3. The ring lights up blue for a moment and then a faint green: the gateway is connected to the Wi-Fi that it already knows. Your router lists it as `DGNWG02LM-XXXX`, with the last four characters of the MAC address.
4. If it does not know your Wi-Fi, it opens one of its own after about 3 minutes, see [Setting up the Wi-Fi](#7-setting-up-the-wi-fi).
5. Open `http://<IP of the gateway>/` in the browser, choose `dgw-<version>.bin`, "Install".
6. When the normal firmware is running, switch off the power supply, remove all wires, close the case. Only then plug it in again.

**The script reports an unknown boot loader (`Dieser Bootloader ist unbekannt`):** Your gateway has a different version than the one that was tested. The scripts leave the boot loader unchanged. But nobody has tried yet whether this firmware starts with it. With a backup you can try it with the option `--anderer-bootloader`.

**The script reports that block 0 is not in order (`Block 0 ist nicht in Ordnung`):** Leave the power on and run `py swd_umschalten.py reparieren sector0-vor-flashen.bin`. If this file is missing, `gateway-sicherung.bin` works too.

## 6. First start

| Ring | Meaning |
|---|---|
| faint blue | starts, connects to the Wi-Fi |
| off | connected, normal operation |
| faint green | connected (initial version only) |
| blinking yellow | Wi-Fi setup is open, or an update is running |
| blinking red | Wi-Fi connection or update has failed |
| orange | button held for 10 seconds, the Wi-Fi data is being deleted |
| blinking white, then green | button held while plugging in, see [Fallback](#fallback-and-the-other-bank) |

1. First set a **web password** with at least 8 characters under **Settings**. The user name does not matter when you log in.
2. Try colours and a tone under **Light & sound**.
3. Change the **name in the network** if you like.
4. Flash the Zigbee chip with the [router firmware](#9-zigbee-chip) if the gateway is to extend your Zigbee network.

At the top right you switch the web interface between German and English. The choice applies to this browser. In Home Assistant all names are English.

## 7. Setting up the Wi-Fi

The gateway opens the Wi-Fi `DGNWG02LM-xxxx` when it has no Wi-Fi data or when your Wi-Fi is gone for 15 minutes. By hand you open it with the button: hold it for 10 seconds until the ring turns orange. **This deletes the Wi-Fi data and the web password.**

1. Join this Wi-Fi with your phone. The password is your web password (from 8 characters), otherwise `gateway2setup`.
2. The setup appears by itself, otherwise open `http://192.168.10.1/`.
3. Choose your Wi-Fi, enter its password, "Connect". The gateway restarts.

`gateway2setup` is written in this guide and therefore known to everybody. Do not leave the gateway in this state longer than necessary.

## 8. Home Assistant

### Directly (recommended)

1. Web interface, **Settings > Home Assistant**, "Connect directly".
2. In Home Assistant the gateway appears as an ESPHome device under **Settings > Devices & services**. Add it and confirm, a key is not necessary. If it does not appear: **Add integration > ESPHome**, IP address and port `6053`.
3. Home Assistant then assigns a key by itself, from then on the connection is encrypted.

You find these entities there:

| In Home Assistant | Meaning |
|---|---|
| Light | LED ring with colour, brightness and effects |
| Speaker | speaker for announcements and music |
| Sound | the sound the siren plays |
| Siren | siren on and off |
| Illuminance | brightness of the room in lux |
| Button | short, double and long press |
| Restart | restarts the gateway |
| Firmware, Zigbee firmware | updates for the gateway and the Zigbee chip |
| Zigbee transmit power | [transmit power](#transmit-power) of the Zigbee chip |
| Zigbee chip | [Zigbee chip on and off](#turning-off-the-zigbee-chip) |
| Alarm ... | the [alarm clock](#alarm-clock) |

Disabled at first are Wi-Fi signal, Uptime, Wi-Fi interruptions, Last restart (the reason for it), Zigbee firmware, Zigbee network, Zigbee channel and the switch "Zigbee chip". You can enable them there one by one.

If you have several gateways, give each of them a name of its own under **Settings > Name**, for example "Gateway hall". It stands at the top of the web interface, and Home Assistant takes it over for the device, over MQTT too. The entities keep their IDs. If you give the name before you add the gateway, the IDs contain it, for example `light.gateway_hall_light`. If you have renamed the device in Home Assistant yourself, your name still applies there. The gateway does not learn about it, so enter it there once yourself.

```yaml
# announcement
action: tts.speak
target:
  entity_id: tts.your_tts_service
data:
  media_player_entity_id: media_player.xiaomi_gateway_2_speaker
  message: The washing machine is done.
```

```yaml
# alarm sound, a1b2c3 = device ID from the overview. All three values are necessary
action: esphome.dgw_a1b2c3_play_sound
data:
  sound: Fire
  duration: 60    # seconds, 0 = as usual for this sound
  volume: 80      # -1 = as set
```

```yaml
# light signal, afterwards the ring is as before. All four values are necessary
action: esphome.dgw_a1b2c3_light_signal
data:
  color: red          # also #ff8800 or rainbow, empty = end it
  effect: Fast blink  # Steady, Blink, Fast blink, Flash, Pulse, SOS
  duration: 10        # seconds
  brightness: 100
```
For the speech output the gateway loads the sound from Home Assistant. The address for it is under **Settings > System > Network**:

- Without https Home Assistant first takes the URL for the local network.
- With https it first takes the one for the internet. It then skips IP addresses, so enter a name, for example `https://homeassistant.local:8123`. Home Assistant has to reach the address itself too, otherwise you hear nothing. If in doubt, leave the field for the internet empty.

If the gateway cannot reach this address, it tries the one Home Assistant connects from. `https://` works too, also with a certificate of your own. The TLS profile must not allow only TLS 1.3 ("Modern v6"), the gateway cannot do that.

### Over MQTT

**Settings > Home Assistant**, choose MQTT, enter server, port, user and password. The device appears through MQTT discovery. There is no speech output here, and the connection is not encrypted.

```yaml
action: siren.turn_on
target:
  entity_id: siren.xiaomi_gateway_2_siren
data:
  tone: fire
  duration: 60
  volume_level: 0.8
```

The entity IDs may be different in your installation.

### Alarm clock

The ring slowly gets brighter like a sunrise, then the tone starts and gets louder during the first minute. You set the alarm clock in Home Assistant or in the web interface under **Alarm clock**. There you can try it as well.

| In Home Assistant | Meaning |
|---|---|
| Alarm clock | on and off. Switching it off also ends it while it is ringing |
| Alarm time | hour and minute |
| Alarm days | Once, Daily, Monday to Friday, Saturday and Sunday. "Other days" is shown there if you have chosen others in the web interface |
| Alarm ringing | it is ringing. For automations, for example for the shutters |
| Snooze alarm | button: sound off, it rings once more after the time under "Snooze". If that is 0, after 9 minutes |
| Stop alarm | button: ends the alarm, also while it snoozes. If only the light has started, it goes out, and the alarm does not ring this time |
| Alarm sound | all sounds, also your own |
| Alarm volume | applies at night too, the night mode does not turn it down |
| Wake-up light | the light starts this many minutes before the alarm time, 0 = only with the tone |
| Snooze | 0 = one press of the button ends the alarm. Otherwise it rings once more after this many minutes, a second press ends it |

Without a press it stops after 10 minutes. "Once" then switches itself off. The two buttons change nothing for the days to come, and "Snooze alarm" does nothing if nothing is ringing.

The gateway wakes you by itself, even while Wi-Fi or Home Assistant are gone. **After a power cut it does not know the time any more** and gets it from Home Assistant, otherwise after 2 minutes from a time server on the internet. Only then can it wake you again. Up to 5 minutes after the alarm time it catches up on the alarm. For important appointments do not rely on this alarm clock alone.

```yaml
# wake me at 6:30 tomorrow morning
action: time.set_value
target:
  entity_id: time.xiaomi_gateway_2_alarm_time
data:
  time: "06:30:00"
```

```yaml
# when the alarm rings, your phone gets a message with two buttons
triggers:
  - trigger: state
    entity_id: binary_sensor.xiaomi_gateway_2_alarm_ringing
    to: "on"
actions:
  - action: notify.mobile_app_your_phone
    data:
      message: The alarm is ringing.
      data:
        actions:
          - action: ALARM_SNOOZE
            title: Snooze
          - action: ALARM_STOP
            title: Stop
  - wait_for_trigger:
      - trigger: event
        event_type: mobile_app_notification_action
        event_data:
          action: ALARM_SNOOZE
        id: snooze_alarm
      - trigger: event
        event_type: mobile_app_notification_action
        event_data:
          action: ALARM_STOP
        id: stop_alarm
    timeout: "00:10:00"
    continue_on_timeout: false
  - action: button.press
    target:
      entity_id: "button.xiaomi_gateway_2_{{ wait.trigger.id }}"
```

Over MQTT the alarm time needs Home Assistant 2026.5 or newer. With older versions you set it in the web interface. The time then always comes from the time server, server and time zone are under **Settings > Time**.

### Button

Under **Settings > Button** you decide what the gateway does by itself, even when Home Assistant is not running:

- A press ends an alarm sound that is playing. This is on from the start. The gateway does not report this press.
- A short press switches the light. This is off at first.

When the alarm clock is ringing, the press always belongs to it.

### Brightness in lux

The gateway shows the brightness in lux. **The values are preliminary**, they are based on a few measurements on one device. In daylight it shows too much, and from about 500 lx on the sensor cannot tell any difference.

If your lux meter disagrees, you can calibrate: switch the ring off, measure right at the gateway and enter the value under **Settings > Brightness in lux**. The raw value has to be between 250 and 4000, so neither dark nor very bright. A lux meter is more precise than a phone app.

Below it there is a **series of measurements for the light sensor**. It saves raw values together with the values of a lux meter in a file. This will make the conversion more precise in one of the next versions.

## 9. Zigbee chip

The Zigbee chip (JN5169) is a second chip with a firmware of its own. With the Lumi Router it becomes a Zigbee router for Zigbee2MQTT or ZHA and extends the range of your network. **This cannot be undone.** Devices that were paired with the gateway are not connected any more afterwards.

The case stays closed. The firmware of the gateway writes the file to the Zigbee chip by itself, so it has to be running already. The initial version cannot do this.

### Installing it for the first time

Do this in the web interface and not with the update in Home Assistant, which lacks the checkbox from step 2.

1. Open **Zigbee > Flash the Zigbee chip** and press "Chip info". If the answer begins with `JN5169, chip ID`, the chip can be reached.
2. **Tick "Erase the Zigbee network (EEPROM)".** Data of the old firmware is still in there. The tick belongs only to the very first flashing.
3. Choose the router firmware in one of these two ways:
   - **From GitHub:** Press "Check now" under **System > Check for updates**. Then the button "Install version 26.10.0.8", or a newer one, is under **Zigbee > Flash the Zigbee chip**. The gateway loads the file by itself and checks its signature.
   - **As a file:** Download `LumiRouter-DGNWG02LM.bin` from the [latest release](https://github.com/steigerbalett/dgnwg02lm-firmware/releases/latest), "Choose file", then "Flash".
4. Wait 1 to 3 minutes and do not disconnect the power meanwhile. At the end the page says that the router is running, and "Installed" shows the new version.
5. Permit joining in Zigbee2MQTT or ZHA, then press "Start pairing" under **Pair the router** in the web interface. When it says "connected to the Zigbee network" and a channel, the router is ready.

### Transmit power

The Zigbee chip transmits with +10 dBm (10 mW), it cannot do more. Under **Zigbee > Transmit power**, or in Home Assistant with "Zigbee transmit power", you set less, down to -32 dBm. 3 dB less halve the power, with 0 dBm a tenth is left. The router stays in its network meanwhile.

This makes sense when all Zigbee devices are near or the chip disturbs your Wi-Fi. If it was too little, devices are hard to reach, or the router loses its network. Then raise the value again. This is possible at any time, because the setting goes over Wi-Fi and not over Zigbee.

The gateway remembers the value and gives it to the router again after every restart, after flashing and after pairing. Until then it transmits with +10 dBm for one minute at most. For this the Zigbee chip needs the router firmware from version 26.10.0.4 on.

### Connection to the coordinator

The router reports to the coordinator every 4 minutes, that is to Zigbee2MQTT or ZHA. The web interface shows under **Zigbee** whether it answers. If there is no answer twice, the page says for how many minutes it has been missing, and "Zigbee network" in Home Assistant changes to "disconnected".

If it is missing for half an hour, the Zigbee chip restarts by itself. It keeps its network. If you switch the coordinator off for longer, this happens only once. For all this the Zigbee chip needs the router firmware from version 26.10.0.6 on.

### Turning off the Zigbee chip

If you use the gateway only as a speaker, light or alarm clock, turn the chip off under **Zigbee > Zigbee chip**. In Home Assistant the switch "Zigbee chip" does it, it is disabled there at first. The gateway then keeps the chip in reset: its program does not run, it sends and receives nothing. Light, sound, alarm clock and Home Assistant keep running without it.

The setting is kept after a restart. Only in the first moments, until the gateway has read it, the chip may run briefly. It keeps its firmware and its network. When you turn it on again, it is back in the same network without pairing.

While it is off, Zigbee devices that were connected through this gateway have to find another way. This can take a while, and some of them you have to pair again. Zigbee2MQTT or ZHA show the router as offline. If it is to stay off for good, remove it there.

### Other Zigbee networks

The router normally does not disturb other Zigbee networks. Before it transmits it listens whether the channel is free, and it transmits only little itself. This is what to look out for:

- **Not paired:** Without a network the router searches all 16 channels every 12 seconds, and the routers and coordinators nearby answer it. This takes only a few thousandths of the air time. But it joins every network that is open for joining at that moment, also that of a neighbour or of another gateway in your home. So pair it or turn it off.
- **Near the coordinator:** If the gateway stands right next to the Zigbee stick of another network, it can disturb its reception. Keep a distance of at least one metre or lower the [transmit power](#transmit-power).
- **Same channel:** Two Zigbee networks on the same channel share the air time. Use a separate one for each.

The Wi-Fi of the gateway transmits at 2.4 GHz too. It stays on even when the Zigbee chip is off.

### Updating it later

The gateway finds new versions by itself, see [Updates](#10-updates). Do not tick "Erase the Zigbee network (EEPROM)" then: the router keeps its network and does not have to be paired again.

If loading from GitHub breaks off, the old firmware stays on the chip. If writing fails five times, the chip is empty and does not answer. It can still be flashed again at any time.

You can also build the router firmware yourself, see [zigbee/README.en.md](../zigbee/README.en.md).

## 10. Updates

### From GitHub

Once a day the gateway asks GitHub for a new release, for itself and for the Zigbee chip. If there is something new, it is shown under **System > Check for updates** and in Home Assistant as the update "Firmware" or "Zigbee-Firmware". It is only installed when you click "install" there. The gateway checks the signature of the file and refuses everything that is not from this project or not newer.

With the Zigbee chip the writing takes one to two minutes, the router is off for that time. It keeps its network.

"Check now" asks at once. If the gateway is not to open any connection to the internet, remove the tick at "Check GitHub for new firmware for the gateway and the Zigbee chip". From a version before 0.9.0 the first update still has to be done by hand:

### By hand

Web interface, **System > Firmware update**, choose the new `dgw-<version>.bin`, "Install". The gateway checks the file, writes it into the bank that is not running, verifies everything and only then restarts.

### Backing up the settings

**System > Back up the settings** saves all settings of the web interface in a file, "Restore" reads it again. Passwords, Wi-Fi data, the key of Home Assistant and your own tones are not in it.

**System > Factory settings** resets everything, if you like also your own tones and the Wi-Fi. The firmware of both chips and the Zigbee network are kept.

### Fallback and the other bank

The flash has two places for the firmware, bank A and bank B.

- If a new firmware does not get into the Wi-Fi within 10 minutes, the previous one starts again. Afterwards `http://<IP of the gateway>/log` shows what the other one reported last. Do not disconnect the power for this.
- By hand: **System > Start the other bank**. Or hold the button while plugging in until the ring turns green, then release it.
- If nothing starts any more: over SWD `py swd_umschalten.py status`, then `py swd_umschalten.py umschalten <version>` with the version that is shown there.

## 11. Limits

- The values in lux are still imprecise, see [Brightness in lux](#brightness-in-lux).
- The web interface and MQTT are not encrypted. Set a web password: whoever gets into the web interface can also install a firmware without a signature.
- The Zigbee chip can only be a router, not a coordinator.
- The gateway has no clock that keeps running without power, see [Alarm clock](#alarm-clock).
- There is no microphone built in.

## 12. Troubleshooting

| Problem | Solution |
|---|---|
| The gateway cannot be found | with the power on connect the ST-Link, start `py swd_diagnose.py`. It shows the IP and MAC address. For a firmware you have built yourself the script needs an entry, see [README](../README.en.md#tools) |
| The ring blinks red | the Wi-Fi data is wrong, [set up the Wi-Fi](#7-setting-up-the-wi-fi) |
| Web password forgotten | hold the button for 10 seconds, then set up the Wi-Fi again |
| "The gateway does not know this address" | use the IP address instead of the name or set a web password |
| Home Assistant asks for a key | close the dialog, add ESPHome by hand with the IP address and port 6053. If the key is lost: **Settings > Delete the key** |
| Update: "github.com cannot be reached" or "name github.com not found" | The gateway needs the internet for this. Check in your router whether it is blocked (parental controls) |
| Update: "The signature of the firmware is wrong" | Try again. If it stays like this, do not install it and open an issue in the repo |
| The alarm clock does not ring | Does the overview show the right time? If not, the gateway reaches neither Home Assistant nor the time server. Under **Settings > Time** your router works too, for example `fritz.box` |
| No speech output | The web interface names the reason in the overview. "Home Assistant cannot be reached at ...": check the addresses in Home Assistant, see [Home Assistant](#8-home-assistant) |
| Zigbee state "does not report its network" | The router firmware is older than 26.10.0.1, [install the newest one](#updating-it-later) |
| Zigbee firmware "newer is ..." | [Install the newest one](#updating-it-later), without "Erase the Zigbee network". This is not urgent as long as the router is running |
| Zigbee firmware "not recognised" | There is another or a very old firmware on the chip, or none. If "Chip info" shows the chip, [install the router firmware](#9-zigbee-chip) |
| "Zigbee transmit power" is unknown | The router firmware is older than 26.10.0.4, [install the newest one](#updating-it-later) |
| Zigbee2MQTT reports the router as offline, but the web interface says "connected" | [Install the newest router firmware](#updating-it-later), from 26.10.0.6 on you see [whether the coordinator answers](#connection-to-the-coordinator). If it does not, it is mostly the radio link: place the gateway differently, put a router in between or raise the [transmit power](#transmit-power) |
| Since pairing it again, the router hardly reaches the coordinator or devices nearby | With a router firmware before 26.10.0.7 a counter started again when pairing, and other devices ignored the router for hours or days. [Install the newest one](#updating-it-later), you do not have to pair again afterwards |
| Other Zigbee routers are harder to reach or go silent since the Zigbee chip is running | With a router firmware before 26.10.0.8 the gateway attracted messages over weak radio links as well. [Install the newest one](#updating-it-later). If it stays like this, place the gateway somewhere else or [turn off the Zigbee chip](#turning-off-the-zigbee-chip) |
| Zigbee: "the router firmware does not answer" | The gateway restarts the chip by itself up to three times, this takes about two minutes at most. If it stays like this, [install the router firmware](#9-zigbee-chip) |
| Zigbee chip "off" | [Turn it on](#turning-off-the-zigbee-chip) again under **Zigbee > Zigbee chip** |
| The router finds no network | Is joining still permitted in Zigbee2MQTT or ZHA? It ends there after a few minutes. The router tries again every 10 seconds |
| The ST-Link does not find the chip | Hold the reset wire against GND for a moment and start the script again right away, see [section 5](#5-flashing-the-initial-version). GND on both devices? SWDIO and SWCLK swapped? 3.3 V measured at pin 2? |
