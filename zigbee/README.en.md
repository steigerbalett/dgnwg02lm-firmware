# Router firmware for the Zigbee chip (JN5169)

[Deutsch](README.md) | **English**

The Zigbee chip gets the [Lumi Router](https://github.com/igorlistopad/Lumi-Router-JN5169) by Igor Listopad (Apache-2.0). The seven patches add the Xiaomi Gateway 2 (DGNWG02LM), serial commands, the queries whether the router is in a network, with which power it transmits and which version it has, the adjustable transmit power and the regular report to the coordinator. They belong to commit `b2d4e98`.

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

`--keep-cr` is important because some of the files have Windows line endings. The result is `build/LumiRouter-DGNWG02LM.bin`. Without `BUILD_DATE=20261226` it contains today's date, and its checksum is a different one.

## Version

This gives version 26.10.0.6. The first seven patches run on the device. Two things have not been confirmed there yet: a transmit power other than +10 dBm, and the report to the coordinator, which the router only really sends with the eighth patch. When a new version is added, its number also belongs into `JN_NEWEST` in `app/src/dgw.h` and its checksum into `SHA256SUMS`.

## Transmit power

The router starts with +10 dBm (10 mW), which is the maximum of the JN5169 according to its data sheet. It sets the value at the start and after every join, in case the radio falls back to its default in between. More range comes from a place further away from Wi-Fi devices and metal, or from another router.

The serial command `0x000B` with one data byte (int8, -32 to +10) sets the power in dBm, without a data byte it only reads it. The answer is for example `Power: +03 dBm`. The radio takes the nearest of its 26 levels. The value applies until the next restart of the chip, the router does not store it. That is why the firmware of the gateway sends it again as soon as `Network: joined 15, +10 dBm` shows another one than the setting.

## Report to the coordinator

The router reports the temperature of the chip to the coordinator (address 0x0000, endpoint 1) every 4 minutes and has the reception acknowledged. So Zigbee2MQTT hears of it in every window of 10 minutes. The configured report of the temperature stays in place next to it, with an unchanged temperature it only comes once an hour.

The answer to `0x0009` names how many reports in a row have not been acknowledged: `Network: joined 15, +10 dBm, ack 00`, before the first result `ack --`. After eight the chip restarts, but only if the coordinator has answered at least once since the last start.

The seventh patch also enlarges the queue `BDB_QUEUE_SIZE` from 3 to 24 places. When it was full, the SDK dropped the message but did not release its buffer. After ten lost buffers the router would not have answered anything any more, although it still passes on messages of other devices. This is concluded from the source code and not reproduced on the device.

## Passing it on

Always only together with `LIZENZ-ZIGBEE.txt` from the release. The Lumi Router is under the Apache License 2.0, the SDK by NXP may only run on chips by NXP, and its notice belongs to every copy.
