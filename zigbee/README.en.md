# Router firmware for the Zigbee chip (JN5169)

[Deutsch](README.md) | **English**

The Zigbee chip gets the [Lumi Router](https://github.com/igorlistopad/Lumi-Router-JN5169) by Igor Listopad (Apache-2.0). The eleven patches add the Xiaomi Gateway 2 (DGNWG02LM), serial commands, the queries whether the router is in a network, with which power it transmits and which version it has, the adjustable transmit power, the regular report to the coordinator, the frame counter that goes on when pairing, a stricter rating of weak radio links and the release of the message buffers when the queue is full. They belong to commit `b2d4e98`.

It is ready-made as `LumiRouter-DGNWG02LM.bin` in every [release](https://github.com/steigerbalett/dgnwg02lm-firmware/releases). The [guide](../docs/Anleitung.en.md#9-zigbee-chip) explains how to get it onto the chip.

## Building (Linux or WSL)

```sh
sudo apt install make python3 git curl
python3 zigbee/bauen.py
```

The script fetches the Lumi Router, the SDK by NXP and the compiler, applies the patches and writes `mw320/out/zigbee/LumiRouter-DGNWG02LM.bin`. The file is always the same byte for byte, the script compares it with `SHA256SUMS`.

By hand it works like this:

```sh
git clone https://github.com/igorlistopad/Lumi-Router-JN5169
cd Lumi-Router-JN5169
git checkout b2d4e98
git am --keep-cr ../dgnwg02lm-firmware/zigbee/*.patch
make install
make BOARD=DGNWG02LM
```

`--keep-cr` is important because some of the files have Windows line endings. The result is `build/LumiRouter-DGNWG02LM.bin`. Without `BUILD_DATE=20270102` it contains today's date, and its checksum is a different one.

## Version

This gives version 26.10.0.9. The first ten patches run on the device. Four things have not been confirmed there yet: a transmit power other than +10 dBm, the frame counter of the ninth patch, the benefit of the new rating of the radio links of the tenth, and the eleventh. When a new version is added, its number also belongs into `JN_NEWEST` in `app/src/dgw.h` and its checksum into `SHA256SUMS`.

## Transmit power

The router starts with +10 dBm (10 mW), which is the maximum of the JN5169 according to its data sheet. It sets the value at the start and after every join, in case the radio falls back to its default in between. More range comes from a place further away from Wi-Fi devices and metal, or from another router.

The serial command `0x000B` with one data byte (int8, -32 to +10) sets the power in dBm, without a data byte it only reads it. The answer is for example `Power: +03 dBm`. The radio takes the nearest of its 26 levels. The value applies until the next restart of the chip, the router does not store it. That is why the firmware of the gateway sends it again as soon as `Network: joined 15, +10 dBm` shows another one than the setting.

## Report to the coordinator

The router reports the temperature of the chip to the coordinator (address 0x0000, endpoint 1) every 4 minutes and has the reception acknowledged. So Zigbee2MQTT hears of it in every window of 10 minutes. The configured report of the temperature stays in place next to it, with an unchanged temperature it only comes once an hour.

The answer to `0x0009` names how many reports in a row have not been acknowledged: `Network: joined 15, +10 dBm, ack 00`, before the first result `ack --`. After eight the chip restarts, but only if the coordinator has answered at least once since the last start.

## Queue

Messages and other events pass through a queue from the Zigbee part to the application. When it was full, the SDK dropped the event but did not release the buffer of the message. Once all ten buffers are lost, the router does not answer anything any more, although it still passes on messages of other devices. The loss can be reproduced with the code of the SDK on a PC, it has not been observed on the device.

The seventh patch enlarges the queue `BDB_QUEUE_SIZE` from 3 to 24 places, the eleventh releases the buffer if it is full nevertheless, and counts. The serial command `0x000D` answers for example `Queue: max 02, over 00000, lost 00000`: the most events at a time since the start, how many would not have found a place in the old queue and how many were dropped. The firmware of the gateway shows this in the diagnosis under `[Zigbee-Chip]` as "Warteschlange" (queue).

## Frame counter

Every secured Zigbee frame carries a counter. Other devices remember the highest value of an address and drop everything that is not above it. Up to 26.10.0.6, pairing through the gateway erased the whole memory of the router including the counter, and devices that still knew the old value ignored the router until it had reached that value again. This could take hours or days. Zigbee 3.0 therefore demands that the counter also survives a factory reset.

For this the ninth patch keeps a record of its own in the EEPROM that is always ahead of the counter. It survives pairing with the serial command `0x0012`. When the router is removed in Zigbee2MQTT or ZHA, the SDK itself keeps the counter. If it is missing, which means after the update from an older version or after the EEPROM was erased from outside, the router skips 1048576 values once. The counter has 32 bits, this is enough for more than 4000 times.

The serial command `0x000C` reads the counter, the answer is for example `Counter: 0001062345`. The firmware of the gateway shows it in the diagnosis under `[Zigbee-Chip]` as "Rahmenzaehler" (frame counter). It must never become smaller, not even by pairing.

## Rating of the radio links

Zigbee routers add up the costs of the radio links on every possible way, 1 for the best and 7 for the worst, and take the cheapest way. For this they tell their neighbours how well they receive them. The SDK of NXP gives the 1 to everything from an LQI of 51, on the JN5169 this is about -81 dBm. A router at the edge of its range therefore looked like one in the same room, and others sent their messages through it although there were better ways.

The tenth patch gives the 1 only from about -67 dBm, the 2 from -74 dBm and the 3 from -84 dBm. At LQI 46 to 50 this turns the 2 of the SDK into a 3, below that its values still apply. Its limits for joining (3), for routes (4) and for the receive filter (5) do not move, so the router loses no link that it could use before.

## Passing it on

Always only together with `LIZENZ-ZIGBEE.txt` from the release. The Lumi Router is under the Apache License 2.0, the SDK by NXP may only run on chips by NXP, and its notice belongs to every copy.
