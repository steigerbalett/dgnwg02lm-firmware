# Änderungen

**Deutsch** | [English](CHANGELOG.en.md)

## 0.9.14

- **Kein Nachrichtenpuffer geht mehr verloren:** Kamen im Zigbee-Chip mehr Ereignisse auf einmal an, als seine Warteschlange fasst, verwarf das SDK von NXP sie, gab aber den Puffer der Nachricht nicht frei. Im schlimmsten Fall antwortete der Router bis zum nächsten Neustart nicht mehr. Ab Router-Firmware 26.10.0.9 wird der Puffer frei. Seit 26.10.0.5 war dieser Fall durch die größere Warteschlange schon sehr unwahrscheinlich
- **Messung der Warteschlange:** Unter `/diag` steht bei `[Zigbee-Chip]`, wie voll sie seit dem letzten Start des Zigbee-Chips höchstens war. Dafür den Zigbee-Chip unter **Zigbee > Zigbee-Chip flashen** auf 26.10.0.9 bringen, neu anlernen musst du nichts
- **Berichtigt:** Beim Entfernen in Zigbee2MQTT oder ZHA blieb der Rahmenzähler schon immer erhalten. Nur "Kopplung starten" hat ihn vor 26.10.0.7 zurückgesetzt. Im Abschnitt zu 0.9.11 stand es falsch

## 0.9.13

- **Der Zigbee-Router drängt sich nicht mehr vor:** Bisher bewertete er jede Funkstrecke ab etwa -81 dBm mit der Bestnote. Andere Router schickten ihre Nachrichten deshalb auch dann über das Gateway, wenn die Verbindung kaum noch hielt und es bessere Wege gab. Ab Router-Firmware 26.10.0.8 gibt es die Bestnote erst ab etwa -67 dBm. Verbindungen, die vorher nutzbar waren, bleiben nutzbar, und neu anlernen musst du nichts
- **Dafür auch den Zigbee-Chip aktualisieren:** Die neue Router-Firmware kommt nicht mit dem Update des Gateways, du installierst sie danach unter **Zigbee > Zigbee-Chip flashen**

## 0.9.12

- **Zigbee-Chip nach dem Einschalten:** Es kam vor, dass der Zigbee-Chip nach dem Einschalten stumm blieb und erst nach einem Klick auf "Nur neu starten" wieder im Netz war. Das Gateway startet ihn jetzt selbst neu, wenn er 15 Sekunden lang nicht antwortet. Es versucht das dreimal. Sein Netz behält der Chip dabei
- **Kein doppelter Start mehr:** Mit dem Strom lief der Zigbee-Chip bisher schon an, bevor das Gateway ihn richtig gestartet hat. Jetzt hält es ihn vom ersten Augenblick an fest, bis es so weit ist
- **Anzeige und Diagnose:** Die Weboberfläche fragt einen stummen Chip alle 5 Sekunden statt einmal je Minute. Unter `/diag` steht, wann er zum ersten Mal geantwortet hat und wie oft das Gateway ihn neu gestartet hat

## 0.9.11

- **Koppeln wirft den Router nicht mehr zurück:** Jede Zigbee-Nachricht trägt einen Zähler, und andere Geräte verwerfen alles, was nicht über dem zuletzt gehörten Wert liegt. "Kopplung starten" hat ihn bisher auf null gesetzt. Geräte, die den alten Wert noch kannten, ignorierten den Router dann stunden- oder tagelang. Ab Router-Firmware 26.10.0.7 läuft der Zähler weiter. Beim ersten Start springt er einmal so weit vor, dass auch die Folgen früherer Kopplungen vorbei sind. Der Router muss dafür nicht neu angelernt werden
- **Koppeln ohne Programmiermodus:** Das Gateway bittet den Router, sein Netz selbst zu vergessen. Den Speicher des Zigbee-Chips löscht es nur noch, wenn der Router nicht antwortet
- **Diagnose:** Unter `/diag` steht bei `[Zigbee-Chip]` der "Rahmenzaehler". Er darf nie kleiner werden

## 0.9.10

- **Sicherheit im Netzwerkteil:** lwIP, der Netzwerkteil der Firmware, hat seit seiner letzten Fassung 2.2.1 mehrere Lücken geschlossen, aber noch keine neue Fassung herausgegeben. Neun dieser Korrekturen stecken jetzt in der Firmware. Ohne sie konnte ein Gerät im selben Netz mit absichtlich falsch gebauten Paketen (ARP, IP, TCP, DHCP) erreichen, dass das Gateway über das Ende eines Pakets hinaus liest oder eine Verbindung aus dem Tritt kommt. Dass das jemand ausgenutzt hat, ist nicht bekannt. Bedienung und Einstellungen bleiben gleich

## 0.9.9

- **Zigbee-Chip ausschalten:** Wer das Gateway nur als Lautsprecher, Licht oder Wecker nutzt, schaltet den Zigbee-Chip unter **Zigbee > Zigbee-Chip** ganz aus. Er sendet und empfängt dann nichts mehr, auch nach einem Neustart. Seine Firmware und sein Netz behält er. In Home Assistant gibt es dafür den Schalter "Zigbee chip", direkt und über MQTT. Er ist dort zuerst deaktiviert
- **Anleitung:** Der neue Abschnitt "Andere Zigbee-Netze" beschreibt, wann der Router andere Netze stören kann und was dagegen hilft

## 0.9.8

- **Der Router meldet sich jetzt wirklich beim Koordinator:** Die Router-Firmware 26.10.0.5 hat ihre Meldung alle 4 Minuten nie gesendet. Die Weboberfläche zeigte deshalb zum Beispiel "der Koordinator antwortet seit 8 Minuten nicht", und "Zigbee network" in Home Assistant ging auf "getrennt", obwohl die Verbindung in Ordnung war. Blieb es zwischen Router und Koordinator eine halbe Stunde lang still, konnte der Zigbee-Chip ohne Grund neu starten. Ab Router-Firmware 26.10.0.6 kommt die Meldung an. Der Router behält sein Netz und muss nicht neu angelernt werden
- **Keine falsche Anzeige mit 26.10.0.5:** Läuft auf dem Zigbee-Chip noch diese Version, wertet das Gateway ihren Zähler nicht mehr aus
- **MQTT bleibt nicht mehr hängen:** Kam eine Nachricht vom Broker genau dann an, wenn das Gateway selbst etwas sendete, konnte es hängen bleiben oder neu starten. Das betraf nur die Verbindung über MQTT, nicht die direkte Verbindung zu Home Assistant

## 0.9.7

- **Router bleibt in Zigbee2MQTT online:** Zigbee2MQTT hält einen Router für offline, wenn es 10 Minuten nichts von ihm hört und er dann auch auf eine Nachfrage nicht antwortet. Die Router-Firmware 26.10.0.5 meldet sich deshalb alle 4 Minuten beim Koordinator. Antwortet der eine halbe Stunde lang nicht mehr, startet der Zigbee-Chip neu und behält dabei sein Netz. Außerdem ist eine Warteschlange größer: Lief sie über, konnte der Router auf Dauer verstummen, obwohl er weiter verbunden war
- **Anzeige, ob der Koordinator antwortet:** "Verbunden" hieß bisher nur, dass der Router einmal angelernt wurde. Ab Router-Firmware 26.10.0.5 zeigt die Weboberfläche unter **Zigbee**, ob der Koordinator antwortet und wenn nicht, seit wie vielen Minuten. "Zigbee network" in Home Assistant geht dann auf "getrennt"
- **Klang nach einer Aufnahme abgestimmt:** Der Lautsprecher betont die Töne um 900 Hz und ist über 2 kHz zu leise. Beides wird jetzt ausgeglichen, Sprache wird dadurch deutlicher. Der Bass fällt schon unter 360 Hz weg statt unter 300 Hz, denn dort ist der Lautsprecher leise und verzerrt
- **Keine Updates mehr von einer eigenen Adresse:** Updates kommen von GitHub oder als Datei im Browser. Die Felder für eigene Adressen, zum Beispiel im Ordner `www` von Home Assistant, sind weg. Eine dort eingetragene Adresse hat keine Wirkung mehr. Wer die Suche auf GitHub abgeschaltet hatte, schaltet sie unter **System > Nach Updates suchen** wieder ein
- **Englische Weboberfläche:** "Check for updates" und "Check now" statt "Look for updates" und "Look now"

## 0.9.6

- **Sendeleistung des Zigbee-Chips einstellbar:** von -32 bis +10 dBm, in der Weboberfläche unter **Zigbee > Sendeleistung** und in Home Assistant mit "Zigbee transmit power", direkt und über MQTT. Von Anfang an bleibt es bei +10 dBm, dem Höchstwert des Chips. Das Gateway merkt sich den Wert und gibt ihn dem Router nach jedem Neustart, nach dem Flashen und nach dem Anlernen wieder
- **Router-Firmware 26.10.0.4 für den Zigbee-Chip:** Ohne sie lässt sich die Sendeleistung nicht einstellen. Beim Aktualisieren den Haken bei "Zigbee-Netz löschen (EEPROM)" weglassen, dann bleibt der Router angelernt
- **Eigener Name für das Gateway:** Unter **Einstellungen > Name** gibst du ihm einen, zum Beispiel "Gateway Flur". Er steht oben in der Weboberfläche und im Browser-Tab, und Home Assistant übernimmt ihn für das Gerät. Die Entitäten behalten ihre IDs

## 0.9.5

- **Besserer Klang auf dem kleinen Lautsprecher:** Ansagen, Musik, eigene Töne und Aufnahmen verlieren den Bass unter 300 Hz, den der Lautsprecher nicht wiedergeben kann und der nur verzerrt. Leises wird bis zu doppelt so laut ausgesteuert, ein Begrenzer hält laute Stellen unter der bisherigen Grenze. Sprache klingt dadurch lauter und klarer, S-Laute bleiben erhalten
- **Töne überarbeitet:** Das Martinshorn hat jetzt Obertöne statt eines tiefen Brummens, Türklopfen und Wecker sind lauter, Feuer und Piepton setzen weich ein. Wem der Wecker nun zu laut ist, der stellt "Alarm volume" niedriger
- **Router-Firmware 26.10.0.3 für den Zigbee-Chip:** Sie sendet wie bisher mit +10 dBm, mehr kann der Chip nicht. Neu ist, dass sie den Wert nach jedem Beitritt zum Netz noch einmal setzt und meldet. Die Weboberfläche zeigt ihn neben dem Kanal. Beim Aktualisieren den Haken bei "Zigbee-Netz löschen (EEPROM)" weglassen, dann bleibt der Router angelernt

## 0.9.4

- **Wecker aus Home Assistant schlummern und beenden:** Dafür gibt es zwei neue Knöpfe, "Snooze alarm" und "Stop alarm", direkt und über MQTT. Geschlummert wird so lange, wie unter "Snooze" steht, bei 0 sind es 9 Minuten. "Stop alarm" geht auch, solange nur das Licht läuft, dann klingelt der Wecker diesmal nicht. Die nächsten Tage bleiben, wie sie sind
- **Neue Töne:** ein bellender Hund (Barking dog, `dog`) und ein krähender Hahn (Crowing rooster, `rooster`), beides echte Aufnahmen
- **Entfernt:** Luftalarm (Air raid siren, `airraid`) und Fehler (Error, `error`). Automationen mit diesen Tönen brauchen einen anderen, sonst bleibt es dort still, über MQTT kommt "Alarm". War einer davon als Weckton eingestellt, klingelt jetzt "Wecker", bei den Warnungen "Alarm"
- Die Anleitung zeigt eine Automation, mit der du den Wecker vom Handy aus schlummern lässt oder beendest

## 0.9.3

- **Home Assistant auf Englisch:** Namen, Töne, Effekte, Wecktage und Zustände heißen dort jetzt englisch, direkt und über MQTT. Die Entitäten behalten ihre IDs und ihren Verlauf, nur neu hinzugefügte Gateways bekommen englische IDs
- **Das musst du anpassen:** Automationen, die mit `select.select_option` einen Ton oder die Wecktage auswählen, brauchen den englischen Namen, zum Beispiel `Fire` statt `Feuer`. Dasselbe gilt, wenn eine Automation solche Texte vergleicht
- Neue Aktionen `play_sound` und `light_signal`. Die bisherigen, `ton_abspielen` und `licht_signal`, gelten weiter und verstehen beide Sprachen
- **Sprachausgabe bei https:** Home Assistant nennt dem Gateway dann zuerst seine externe Adresse. Ist sie im Heimnetz nicht erreichbar, nimmt das Gateway jetzt die, von der aus sich Home Assistant mit ihm verbindet. Die Fehlermeldung nennt die Adresse

## 0.9.2

- **Weboberfläche auf Englisch:** Oben rechts schaltest du zwischen Deutsch und Englisch um, auch in der WLAN-Einrichtung und der Initial-Version. Beim ersten Öffnen richtet sich die Sprache nach dem Browser. Die Namen in Home Assistant und die Diagnose bleiben deutsch
- **Router-Firmware für den Zigbee-Chip von GitHub:** Sie liegt ab jetzt fertig in jedem Release. Das Gateway sucht sie einmal am Tag mit, zeigt sie in der Weboberfläche und in Home Assistant an und installiert sie auf Knopfdruck. Sie muss genauso signiert sein wie die Firmware des Gateways
- **Sicherer beim Flashen des Zigbee-Chips aus dem Netz:** Das Gateway lädt die Datei erst vollständig und prüft sie, dann löscht es den Chip. Bricht die Verbindung ab, läuft der Router weiter
- **Anleitung:** Das Aufspielen der Router-Firmware ist Schritt für Schritt beschrieben. README und alle Anleitungen gibt es auch auf Englisch
- Die Firmware ist trotz der zweiten Sprache 19 KB kleiner, weil die Weboberfläche jetzt gepackt darin liegt

## 0.9.1

- **Wecker mit Licht und Ton:** Der Ring wird vor der Weckzeit langsam hell, dann erklingt der Ton und wird in der ersten Minute lauter. Weckzeit, Tage, Ton, Lautstärke, Dauer des Lichts und Schlummern stellst du in Home Assistant oder in der Weboberfläche. Ein Druck auf die Taste beendet den Wecker
- Der Wecker läuft auf dem Gateway selbst, auch wenn WLAN oder Home Assistant gerade fehlen. Einen, den ein kurzer Stromausfall verschluckt hat, holt er bis zu 5 Minuten später nach
- **Uhrzeit:** Mit MQTT, oder wenn Home Assistant nach dem Start 2 Minuten lang nicht antwortet, fragt das Gateway einen Zeitserver. Server und Zeitzone sind einstellbar
- Neue Entitäten: Wecker, Weckzeit, Wecktage, Wecker klingelt, Weckton, Wecker-Lautstärke, Wecklicht vorher, Schlummern

## 0.9.0

- **Updates von GitHub:** Das Gateway fragt einmal am Tag nach einem neuen Release und zeigt es in der Weboberfläche und in Home Assistant an, mit einem Link zu den Änderungen. Installiert wird auf Knopfdruck. Abschalten unter System, "Nach Updates suchen". Eine eigene Adresse geht weiterhin und gilt dann statt GitHub
- **Signatur:** Firmware von GitHub muss mit dem Schlüssel dieses Projekts signiert und neuer als die laufende sein. Bis das geprüft ist, kann aus der anderen Bank nichts starten
- **Helligkeit in Lux:** Statt des Rohwerts zeigt das Gateway Lux. Die Umrechnung ist vorläufig und bei Tageslicht zu hoch, sie wird in einer späteren Fassung genauer
- **Nachtmodus:** Die Grenze ist jetzt in Lux und steht zuerst auf 3. Die alte Vorgabe 10 lag unter dem, was der Sensor im Dunkeln liefert, der Nachtmodus ging damit nie an. Eine selbst eingestellte Grenze wird umgerechnet
- Den Lichtsensor abgleichen geht nur noch in dem Bereich, in dem er dafür taugt. Ein alter Abgleich außerhalb davon entfällt
- Der Lautsprecher und die Updates folgen Weiterleitungen des Servers, Fehlermeldungen nennen den Server beim Namen

## 0.8.3

Erste Fassung in diesem Repo. Was sie kann, steht in der README. Neu gegenüber den privaten Fassungen:

- **Lichtsensor:** Helle Räume zeigten den Rohwert 0, jetzt stimmt er wieder. Der Sensor misst nun in zwei Bereichen und reicht bis 4800 statt 1200
- **Messreihe für den Lichtsensor:** "Messen" startete das Gateway neu statt zu messen. Die Messreihe bleibt nur, bis die Kennlinie des Sensors feststeht
- **Neuer Ton "Türklopfen"**, tiefer als in der Vorabfassung 0.8.2. "Westminster" und "Für Elise" sind entfallen
- "Fehler" und "Erinnerung" haben andere Noten, weil sie auf dem Lautsprecher zerrten. Alle Melodien klingen sauberer aus
- Die Suche nach einem Anschluss für ein Mikrofon ist entfallen
- `/diag` zeigt auch die Messwerte des Lichtsensors
