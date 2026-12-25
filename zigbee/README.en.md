# Router firmware for the Zigbee chip (JN5169)

[Deutsch](README.md) | **English**

The Zigbee chip gets the [Lumi Router](https://github.com/igorlistopad/Lumi-Router-JN5169) by Igor Listopad (Apache-2.0). The five patches add the Xiaomi Gateway 2 (DGNWG02LM), serial commands and the queries whether the router is in a network, with which power it transmits and which version it has. They belong to commit `b2d4e98`.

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

`--keep-cr` is important because some of the files have Windows line endings. The result is `build/LumiRouter-DGNWG02LM.bin`. Without `BUILD_DATE=20261225` it contains today's date, and its checksum is a different one.

## Version

This gives version 26.10.0.3. The queries of the network, the version and the transmit power (third to fifth patch) have not been tested on the device yet. The other two patches work. When a new version is added, its number also belongs into `JN_NEWEST` in `app/src/dgw.h` and its checksum into `SHA256SUMS`.

## Transmit power

The router transmits with +10 dBm (10 mW), which is the maximum of the JN5169 according to its data sheet. It sets the value at the start and after every join, in case the radio falls back to its default in between. More range comes from a place further away from Wi-Fi devices and metal, or from another router.

## Passing it on

Always only together with `LIZENZ-ZIGBEE.txt` from the release. The Lumi Router is under the Apache License 2.0, the SDK by NXP may only run on chips by NXP, and its notice belongs to every copy.
