# Änderungen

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
