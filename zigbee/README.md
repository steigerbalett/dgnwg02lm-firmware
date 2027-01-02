# Router-Firmware für den Zigbee-Chip (JN5169)

**Deutsch** | [English](README.en.md)

Der Zigbee-Chip bekommt den [Lumi Router](https://github.com/igorlistopad/Lumi-Router-JN5169) von Igor Listopad (Apache-2.0). Die elf Patches ergänzen das Xiaomi Gateway 2 (DGNWG02LM), serielle Befehle, die Abfragen, ob der Router in einem Netz ist, mit welcher Leistung er sendet und welche Version er hat, die einstellbare Sendeleistung, die regelmäßige Meldung an den Koordinator, den Rahmenzähler, der beim Koppeln weiterläuft, eine strengere Bewertung schwacher Funkstrecken und die Freigabe der Nachrichtenpuffer bei voller Warteschlange. Sie gehören zum Stand `b2d4e98`.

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

`--keep-cr` ist wichtig, weil ein Teil der Dateien Windows-Zeilenenden hat. Das Ergebnis ist `build/LumiRouter-DGNWG02LM.bin`. Ohne `BUILD_DATE=20270102` steht das Datum von heute darin, die Prüfsumme ist dann eine andere.

## Fassung

Das ergibt Version 26.10.0.9. Am Gerät laufen die ersten zehn Patches. Vier Dinge sind dort noch nicht bestätigt: eine andere Sendeleistung als +10 dBm, der Rahmenzähler aus dem neunten Patch, der Nutzen der neuen Bewertung der Funkstrecken aus dem zehnten und der elfte. Kommt eine neue Version dazu, gehört ihre Nummer auch nach `JN_NEWEST` in `app/src/dgw.h` und ihre Prüfsumme nach `SHA256SUMS`.

## Sendeleistung

Der Router startet mit +10 dBm (10 mW), das ist laut Datenblatt der Höchstwert des JN5169. Er setzt den Wert beim Start und nach jedem Beitritt zum Netz, falls der Funkteil dazwischen auf seine Vorgabe zurückfällt. Mehr Reichweite bringen ein Platz weiter weg von WLAN-Geräten und Metall oder ein weiterer Router.

Der serielle Befehl `0x000B` mit einem Datenbyte (int8, -32 bis +10) stellt die Leistung in dBm ein, ohne Datenbyte liest er sie nur. Die Antwort ist zum Beispiel `Power: +03 dBm`. Der Funkteil nimmt die nächstliegende seiner 26 Stufen. Der Wert gilt bis zum nächsten Neustart des Chips, der Router speichert ihn nicht. Die Firmware des Gateways schickt ihn deshalb wieder, sobald `Network: joined 15, +10 dBm` einen anderen zeigt als eingestellt.

## Meldung an den Koordinator

Der Router meldet die Temperatur des Chips alle 4 Minuten an den Koordinator (Adresse 0x0000, Endpunkt 1) und lässt sich den Empfang bestätigen. Zigbee2MQTT hört so in jedem 10-Minuten-Fenster von ihm. Der eingestellte Bericht der Temperatur bleibt daneben bestehen, er kommt bei gleicher Temperatur nur einmal in der Stunde.

Die Antwort auf `0x0009` nennt, wie viele Meldungen in Folge unbestätigt blieben: `Network: joined 15, +10 dBm, ack 00`, vor dem ersten Ergebnis `ack --`. Nach acht startet der Chip neu, aber nur wenn der Koordinator seit dem letzten Start schon einmal geantwortet hat.

## Warteschlange

Nachrichten und andere Ereignisse gehen über eine Warteschlange vom Zigbee-Teil zur Anwendung. War sie voll, verwarf das SDK das Ereignis, gab aber den Puffer der Nachricht nicht frei. Sind alle zehn Puffer verloren, beantwortet der Router nichts mehr, obwohl er weiter Nachrichten anderer Geräte weitergibt. Mit dem Code des SDK auf dem PC lässt sich der Verlust nachstellen, am Gerät ist er nicht beobachtet.

Der siebte Patch vergrößert die Warteschlange `BDB_QUEUE_SIZE` von 3 auf 24 Plätze, der elfte gibt den Puffer frei, wenn sie trotzdem voll ist, und zählt mit. Der serielle Befehl `0x000D` antwortet zum Beispiel `Queue: max 02, over 00000, lost 00000`: die meisten Ereignisse auf einmal seit dem Start, wie viele in der alten Warteschlange keinen Platz gefunden hätten und wie viele verworfen wurden. Die Firmware des Gateways zeigt das in der Diagnose unter `[Zigbee-Chip]` als "Warteschlange".

## Rahmenzähler

Jeder gesicherte Zigbee-Rahmen trägt einen Zähler. Andere Geräte merken sich den höchsten Wert einer Adresse und verwerfen alles, was nicht darüber liegt. Bis 26.10.0.6 löschte das Koppeln über das Gateway den ganzen Speicher des Routers samt Zähler, und Geräte, die den alten Wert noch kannten, ignorierten den Router, bis er ihn wieder erreicht hatte. Das konnte Stunden oder Tage dauern. Zigbee 3.0 verlangt deshalb, dass der Zähler auch beim Zurücksetzen erhalten bleibt.

Der neunte Patch führt dafür einen eigenen Eintrag im EEPROM, der dem Zähler immer voraus ist. Er übersteht das Koppeln über den seriellen Befehl `0x0012`. Beim Entfernen in Zigbee2MQTT oder ZHA behält schon das SDK den Zähler. Fehlt er, also nach dem Update von einer älteren Version oder nach dem Löschen des EEPROM von außen, überspringt der Router einmal 1048576 Werte. Der Zähler hat 32 Bit, das reicht über 4000 Mal.

Der serielle Befehl `0x000C` liest den Zähler, die Antwort ist zum Beispiel `Counter: 0001062345`. Die Firmware des Gateways zeigt ihn in der Diagnose unter `[Zigbee-Chip]` als "Rahmenzaehler". Er darf nie kleiner werden, auch nicht durch das Koppeln.

## Bewertung der Funkstrecken

Zigbee-Router zählen auf jedem möglichen Weg die Kosten der Funkstrecken zusammen, 1 für die beste und 7 für die schlechteste, und nehmen den günstigsten Weg. Dafür teilen sie ihren Nachbarn mit, wie gut sie sie empfangen. Das SDK von NXP vergibt die 1 für alles ab einem LQI von 51, beim JN5169 sind das etwa -81 dBm. Ein Router am Rand der Reichweite sah damit aus wie einer im selben Zimmer, und andere schickten ihre Nachrichten über ihn, obwohl es bessere Wege gab.

Der zehnte Patch gibt die 1 erst ab etwa -67 dBm, die 2 ab -74 dBm und die 3 ab -84 dBm. Bei LQI 46 bis 50 wird dabei aus der 2 des SDK eine 3, darunter gelten seine Werte weiter. Dessen Grenzen für das Anlernen (3), für Wege (4) und für den Empfangsfilter (5) verschieben sich dadurch nicht, der Router verliert also keine Verbindung, die er vorher nutzen konnte.

## Weitergeben

Immer nur zusammen mit `LIZENZ-ZIGBEE.txt` aus dem Release. Der Lumi Router steht unter der Apache-Lizenz 2.0, das SDK von NXP darf nur auf Chips von NXP laufen, und sein Vermerk gehört zu jeder Kopie.
