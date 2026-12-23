# Router-Firmware für den Zigbee-Chip (JN5169)

**Deutsch** | [English](README.en.md)

Der Zigbee-Chip bekommt den [Lumi Router](https://github.com/igorlistopad/Lumi-Router-JN5169) von Igor Listopad (Apache-2.0). Die vier Patches ergänzen das Xiaomi Gateway 2 (DGNWG02LM), serielle Befehle und die Abfragen, ob der Router in einem Netz ist und welche Version er hat. Sie gehören zum Stand `b2d4e98`.

Fertig liegt sie als `LumiRouter-DGNWG02LM.bin` in jedem [Release](https://github.com/steigerbalett/dgnwg02lm-firmware/releases). Wie sie auf den Chip kommt, steht in der [Anleitung](../docs/Anleitung.md#9-zigbee-chip).

## Bauen (Linux oder WSL)

```sh
sudo apt install make python3 git curl
python3 zigbee/bauen.py
```

Das Skript holt den Lumi Router, das SDK von NXP und den Compiler, spielt die Patches ein und legt `mw320/out/zigbee/LumiRouter-DGNWG02LM.bin` ab. Die Datei ist immer Byte für Byte gleich, das Skript vergleicht sie mit `SHA256SUMS`.

Von Hand geht es so:

```sh
git clone https://github.com/igorlistopad/Lumi-Router-JN5169
cd Lumi-Router-JN5169
git checkout b2d4e98
git am --keep-cr ../dgnwg02lm-firmware/zigbee/*.patch
make install
make BOARD=DGNWG02LM
```

`--keep-cr` ist wichtig, weil ein Teil der Dateien Windows-Zeilenenden hat. Das Ergebnis ist `build/LumiRouter-DGNWG02LM.bin`. Ohne `BUILD_DATE=20261222` steht das Datum von heute darin, die Prüfsumme ist dann eine andere.

## Fassung

Das ergibt Version 26.10.0.2. Die Abfragen des Netzes und der Version (dritter und vierter Patch) sind am Gerät noch nicht getestet. Die beiden anderen Patches laufen. Kommt eine neue Version dazu, gehört ihre Nummer auch nach `JN_NEWEST` in `app/src/dgw.h` und ihre Prüfsumme nach `SHA256SUMS`.

## Weitergeben

Immer nur zusammen mit `LIZENZ-ZIGBEE.txt` aus dem Release. Der Lumi Router steht unter der Apache-Lizenz 2.0, das SDK von NXP darf nur auf Chips von NXP laufen, und sein Vermerk gehört zu jeder Kopie.
