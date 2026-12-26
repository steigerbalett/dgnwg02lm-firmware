# Router-Firmware für den Zigbee-Chip (JN5169)

**Deutsch** | [English](README.en.md)

Der Zigbee-Chip bekommt den [Lumi Router](https://github.com/igorlistopad/Lumi-Router-JN5169) von Igor Listopad (Apache-2.0). Die sechs Patches ergänzen das Xiaomi Gateway 2 (DGNWG02LM), serielle Befehle, die Abfragen, ob der Router in einem Netz ist, mit welcher Leistung er sendet und welche Version er hat, und die einstellbare Sendeleistung. Sie gehören zum Stand `b2d4e98`.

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

`--keep-cr` ist wichtig, weil ein Teil der Dateien Windows-Zeilenenden hat. Das Ergebnis ist `build/LumiRouter-DGNWG02LM.bin`. Ohne `BUILD_DATE=20261226` steht das Datum von heute darin, die Prüfsumme ist dann eine andere.

## Fassung

Das ergibt Version 26.10.0.4. Die Abfragen des Netzes, der Version und der Sendeleistung und ihre Einstellung (dritter bis sechster Patch) sind am Gerät noch nicht getestet. Die beiden anderen Patches laufen. Kommt eine neue Version dazu, gehört ihre Nummer auch nach `JN_NEWEST` in `app/src/dgw.h` und ihre Prüfsumme nach `SHA256SUMS`.

## Sendeleistung

Der Router startet mit +10 dBm (10 mW), das ist laut Datenblatt der Höchstwert des JN5169. Er setzt den Wert beim Start und nach jedem Beitritt zum Netz, falls der Funkteil dazwischen auf seine Vorgabe zurückfällt. Mehr Reichweite bringen ein Platz weiter weg von WLAN-Geräten und Metall oder ein weiterer Router.

Der serielle Befehl `0x000B` mit einem Datenbyte (int8, -32 bis +10) stellt die Leistung in dBm ein, ohne Datenbyte liest er sie nur. Die Antwort ist zum Beispiel `Power: +03 dBm`. Der Funkteil nimmt die nächstliegende seiner 26 Stufen. Der Wert gilt bis zum nächsten Neustart des Chips, der Router speichert ihn nicht. Die Firmware des Gateways schickt ihn deshalb wieder, sobald `Network: joined 15, +10 dBm` einen anderen zeigt als eingestellt.

## Weitergeben

Immer nur zusammen mit `LIZENZ-ZIGBEE.txt` aus dem Release. Der Lumi Router steht unter der Apache-Lizenz 2.0, das SDK von NXP darf nur auf Chips von NXP laufen, und sein Vermerk gehört zu jeder Kopie.
