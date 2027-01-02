# Changes

[Deutsch](CHANGELOG.md) | **English**

## 0.9.14

- **No message buffer is lost any more:** When more events arrived in the Zigbee chip at once than its queue can hold, the SDK of NXP dropped them but did not release the buffer of the message. In the worst case the router did not answer any more until the next restart. From router firmware 26.10.0.9 on the buffer is released. Since 26.10.0.5 the larger queue had already made this case very unlikely
- **Measuring the queue:** Under `[Zigbee-Chip]`, `/diag` shows the highest fill level ("Warteschlange") since the last start of the Zigbee chip. For this, bring the Zigbee chip to 26.10.0.9 under **Zigbee > Flash the Zigbee chip**, nothing has to be paired again
- **Corrected:** Removing the router in Zigbee2MQTT or ZHA has always kept the frame counter. Only "Start pairing" set it back before 26.10.0.7. The section on 0.9.11 was wrong about this

## 0.9.13

- **The Zigbee router no longer pushes itself forward:** So far it gave the best rating to every radio link from about -81 dBm. Other routers therefore sent their messages through the gateway even when the connection barely held and better ways existed. From router firmware 26.10.0.8 on, the best rating starts at about -67 dBm. Links that could be used before can still be used, and nothing has to be paired again
- **Update the Zigbee chip as well:** The new router firmware does not come with the update of the gateway, you install it afterwards under **Zigbee > Flash the Zigbee chip**

## 0.9.12

- **Zigbee chip after power-on:** Sometimes the Zigbee chip stayed silent after power-on and only came back to the network after a click on "Only restart". The gateway now restarts it by itself when it has not answered for 15 seconds. It tries this three times. The chip keeps its network
- **No double start any more:** With the power the Zigbee chip used to start running before the gateway started it properly. Now the gateway holds it from the first moment until it is ready
- **Display and diagnosis:** The web interface asks a silent chip every 5 seconds instead of once a minute. `/diag` shows when it answered for the first time and how often the gateway has restarted it

## 0.9.11

- **Pairing no longer sets the router back:** Every Zigbee message carries a counter, and other devices drop everything that is not above the value they heard last. "Start pairing" used to set it to zero. Devices that still knew the old value then ignored the router for hours or days. From router firmware 26.10.0.7 on the counter goes on. At the first start it jumps ahead once, far enough that the effects of earlier pairings are over as well. The router does not have to be paired again for this
- **Pairing without the programming mode:** The gateway asks the router to forget its network by itself. It only erases the memory of the Zigbee chip if the router does not answer
- **Diagnosis:** `/diag` shows the "Rahmenzaehler" (frame counter) under `[Zigbee-Chip]`. It must never become smaller

## 0.9.10

- **Security in the network part:** lwIP, the network part of the firmware, has closed several holes since its last version 2.2.1 but has not released a new version yet. Nine of these fixes are now in the firmware. Without them, a device in the same network could use deliberately malformed packets (ARP, IP, TCP, DHCP) to make the gateway read beyond the end of a packet or to upset a connection. No case of anybody using this is known. Operation and settings stay the same

## 0.9.9

- **Turning off the Zigbee chip:** If you use the gateway only as a speaker, light or alarm clock, you can turn the Zigbee chip off completely under **Zigbee > Zigbee chip**. It then sends and receives nothing any more, also after a restart. It keeps its firmware and its network. Home Assistant has the switch "Zigbee chip" for this, directly and over MQTT. It is disabled there at first
- **Guide:** The new section "Other Zigbee networks" describes when the router can disturb other networks and what helps against it

## 0.9.8

- **The router now really reports to the coordinator:** The router firmware 26.10.0.5 never sent its report every 4 minutes. The web interface therefore showed for example "the coordinator has not answered for 8 minutes", and "Zigbee network" in Home Assistant changed to "disconnected", although the connection was fine. When the router and the coordinator had nothing to say to each other for half an hour, the Zigbee chip could restart for no reason. From router firmware 26.10.0.6 on the report arrives. The router keeps its network and does not have to be paired again
- **No wrong display with 26.10.0.5:** If this version still runs on the Zigbee chip, the gateway does not use its counter any more
- **MQTT does not get stuck any more:** When a message from the broker arrived at the very moment the gateway was sending something itself, the gateway could get stuck or restart. This only affected the connection over MQTT, not the direct connection to Home Assistant

## 0.9.7

- **The router stays online in Zigbee2MQTT:** Zigbee2MQTT takes a router for offline when it has not heard of it for 10 minutes and it does not answer a query either. The router firmware 26.10.0.5 therefore reports to the coordinator every 4 minutes. If the coordinator does not answer for half an hour, the Zigbee chip restarts and keeps its network. A queue is larger as well: when it overflowed, the router could fall silent for good although it was still connected
- **Shows whether the coordinator answers:** "Connected" only meant that the router had been paired once. From router firmware 26.10.0.5 on, the web interface shows under **Zigbee** whether the coordinator answers and if not, for how many minutes. "Zigbee network" in Home Assistant then changes to "disconnected"
- **Sound adjusted with a recording:** The speaker emphasises tones around 900 Hz and is too quiet above 2 kHz. Both are evened out now, which makes speech clearer. The bass is removed below 360 Hz instead of 300 Hz, because the speaker is quiet there and distorts
- **No more updates from an address of your own:** Updates come from GitHub or as a file in the browser. The fields for addresses of your own, for example in the folder `www` of Home Assistant, are gone. An address entered there has no effect any more. If you had switched off the search on GitHub, switch it on again under **System > Check for updates**
- **English web interface:** "Check for updates" and "Check now" instead of "Look for updates" and "Look now"

## 0.9.6

- **Transmit power of the Zigbee chip can be set:** from -32 to +10 dBm, in the web interface under **Zigbee > Transmit power** and in Home Assistant with "Zigbee transmit power", directly and over MQTT. It starts with +10 dBm as before, the maximum of the chip. The gateway remembers the value and gives it to the router again after every restart, after flashing and after pairing
- **Router firmware 26.10.0.4 for the Zigbee chip:** Without it the transmit power cannot be set. Do not tick "Erase the Zigbee network (EEPROM)" when you update, then the router stays paired
- **A name of its own for the gateway:** You give it one under **Settings > Name**, for example "Gateway hall". It stands at the top of the web interface and in the browser tab, and Home Assistant takes it over for the device. The entities keep their IDs

## 0.9.5

- **Better sound on the small speaker:** Announcements, music, your own tones and recordings lose the bass below 300 Hz, which the speaker cannot play and which only causes distortion. Quiet parts are raised up to twice the level, a limiter keeps loud parts below the previous limit. Speech gets louder and clearer, and S sounds are kept
- **Tones revised:** The two-tone horn now has overtones instead of a low hum, the knock on the door and the alarm clock are louder, fire and beep start softly. If the alarm clock is too loud for you now, lower "Alarm volume"
- **Router firmware 26.10.0.3 for the Zigbee chip:** It transmits with +10 dBm as before, the chip cannot do more. What is new is that it sets the value again after every join and reports it. The web interface shows it next to the channel. Do not tick "Erase the Zigbee network (EEPROM)" when you update, then the router stays paired

## 0.9.4

- **Snooze and stop the alarm clock from Home Assistant:** There are two new buttons for it, "Snooze alarm" and "Stop alarm", directly and over MQTT. It snoozes for the time under "Snooze", with 0 for 9 minutes. "Stop alarm" also works while only the light has started, then the alarm does not ring this time. The days to come stay as they are
- **New sounds:** a barking dog (Barking dog, `dog`) and a crowing rooster (Crowing rooster, `rooster`), both real recordings
- **Removed:** Air raid siren (`airraid`) and Error (`error`). Automations with these sounds need another one, otherwise they stay silent, over MQTT you hear "Alarm". If one of them was set as the alarm sound, "Alarm clock" rings now, for the warnings it is "Alarm"
- The guide shows an automation that lets you snooze or stop the alarm from your phone

## 0.9.3

- **Home Assistant in English:** Names, sounds, effects, alarm days and states are now English there, directly and over MQTT. The entities keep their IDs and their history, only newly added gateways get English IDs
- **What you have to change:** Automations that choose a sound or the alarm days with `select.select_option` need the English name, for example `Fire` instead of `Feuer`. The same goes for automations that compare such texts
- New actions `play_sound` and `light_signal`. The previous ones, `ton_abspielen` and `licht_signal`, still work and understand both languages
- **Speech output with https:** Home Assistant then first tells the gateway its external address. If that one cannot be reached at home, the gateway now takes the one Home Assistant connects from. The error message names the address

## 0.9.2

- **Web interface in English:** At the top right you switch between German and English, also in the Wi-Fi setup and in the initial version. When you open it for the first time, the language follows your browser. The names in Home Assistant and the diagnostics stay German
- **Router firmware for the Zigbee chip from GitHub:** From now on it is ready-made in every release. The gateway looks for it once a day as well, shows it in the web interface and in Home Assistant and installs it at the press of a button. It has to be signed just like the firmware of the gateway
- **Safer when flashing the Zigbee chip from the network:** The gateway first loads the complete file and checks it, only then does it erase the chip. If the connection breaks off, the router keeps running
- **Guide:** Installing the router firmware is described step by step. README and all guides are available in English too
- The firmware is 19 KB smaller in spite of the second language, because the web interface is now packed inside it

## 0.9.1

- **Alarm clock with light and sound:** The ring slowly gets brighter before the alarm time, then the tone starts and gets louder during the first minute. You set time, days, tone, volume, duration of the light and snooze in Home Assistant or in the web interface. A press of the button ends the alarm
- The alarm clock runs on the gateway itself, even while Wi-Fi or Home Assistant are gone. If a short power cut has swallowed an alarm, it catches up on it up to 5 minutes later
- **Time:** With MQTT, or if Home Assistant does not answer for 2 minutes after the start, the gateway asks a time server. Server and time zone can be set
- New entities: Wecker, Weckzeit, Wecktage, Wecker klingelt, Weckton, Wecker-Lautstärke, Wecklicht vorher, Schlummern (alarm clock, time, days, ringing, tone, volume, light before, snooze)

## 0.9.0

- **Updates from GitHub:** The gateway asks for a new release once a day and shows it in the web interface and in Home Assistant, with a link to the changes. It is installed at the press of a button. Switch it off under System, "Look for updates". An address of your own still works and is then used instead of GitHub
- **Signature:** Firmware from GitHub has to be signed with the key of this project and has to be newer than the running one. Until that is checked, nothing can start from the other bank
- **Brightness in lux:** Instead of the raw value the gateway shows lux. The conversion is preliminary and too high in daylight, it will become more precise in a later version
- **Night mode:** The limit is now in lux and is 3 at first. The old default 10 was below what the sensor delivers in the dark, so the night mode never switched on. A limit you have set yourself is converted
- The light sensor can only be calibrated in the range in which it is suitable for that. An old calibration outside of it is dropped
- The speaker and the updates follow redirects of the server, error messages name the server

## 0.8.3

First version in this repo. The README says what it can do. New compared with the private versions:

- **Light sensor:** Bright rooms showed the raw value 0, now it is right again. The sensor now measures in two ranges and reaches 4800 instead of 1200
- **Series of measurements for the light sensor:** "Measure" restarted the gateway instead of measuring. The series only stays until the curve of the sensor is known
- **New tone "Türklopfen"** (knock on the door), deeper than in the preliminary version 0.8.2. "Westminster" and "Für Elise" are gone
- "Fehler" (error) and "Erinnerung" (reminder) have different notes because they were distorted on the speaker. All melodies fade out more cleanly
- The search for a microphone connector is gone
- `/diag` also shows the measured values of the light sensor
