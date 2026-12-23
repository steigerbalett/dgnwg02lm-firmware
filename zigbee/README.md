# Router-Firmware für den Zigbee-Chip (JN5169)

Der Zigbee-Chip bekommt den [Lumi Router](https://github.com/igorlistopad/Lumi-Router-JN5169) von Igor Listopad (Apache-2.0). Die vier Patches ergänzen das Xiaomi Gateway 2 (DGNWG02LM), serielle Befehle und die Abfragen, ob der Router in einem Netz ist und welche Version er hat. Sie gehören zum Stand `b2d4e98`.

```sh
git clone https://github.com/igorlistopad/Lumi-Router-JN5169
cd Lumi-Router-JN5169
git checkout b2d4e98
git am --keep-cr ../dgnwg02lm-firmware/zigbee/*.patch
make install
make BOARD=DGNWG02LM
```

`--keep-cr` ist wichtig, weil ein Teil der Dateien Windows-Zeilenenden hat. Das Ergebnis ist `build/LumiRouter-DGNWG02LM.bin`. Geflasht wird es über die Weboberfläche des Gateways, siehe [Anleitung](../docs/Anleitung.md).

Das ergibt Version 26.10.0.2. Die Abfragen des Netzes und der Version (dritter und vierter Patch) sind am Gerät noch nicht getestet. Die beiden anderen Patches laufen. Kommt eine neue Version dazu, gehört ihre Nummer auch nach `JN_NEWEST` in `app/src/dgw.h`.
