# Anleitung: eigene Firmware auf dem Xiaomi Gateway 2

**Deutsch** | [English](Anleitung.en.md)

Gilt für das chinesische Gateway 2 mit der Modellnummer **DGNWG02LM** (lumi.gateway.v3). Die europäische Ausführung DGNWG05LM ist ein anderes Gerät mit einem anderen Hauptchip, dort passt nichts davon.

Der Ablauf in Kurzform: öffnen, Initial-Version per SWD schreiben, zusammenbauen, den Rest im Browser. Das sind die Firmware des Gateways und die [Router-Firmware für den Zigbee-Chip](#9-zigbee-chip). Danach muss das Gateway nicht mehr geöffnet werden. Ein Rückweg zur ursprünglichen Firmware ist nicht vorgesehen.

## 1. Sicherheit

- Bitte nie an 230 V, solange das Gehäuse offen ist. Gateway aus der Steckdose ziehen, einige Minuten warten, dann öffnen. Die offene Platine bekommt Strom **nur vom externen 3,3-V-Netzteil** an der Stiftleiste, mindestens 500 mA. Nie 5 V. Den 3,3-V-Ausgang des ST-Link nicht zur Versorgung benutzen, er ist dafür zu schwach. Erst wieder in die Steckdose, wenn das Gehäuse geschlossen ist und keine Drähte mehr herausragen.
- Das eingebaute Netzteil sitzt getrennt im Sockel, bei offenem Deckel sind dort keine 230 V zu berühren. Wenn man also weiß was man tut, kann man auch einfach nur den oberen Deckel abnehmen, die 4 Kabel anlöten und das interne Netzteil verwenden. Aber niemals die untere Platine mit dem Netzteil berühren - Lebensgefahr!
- **Hinweis:** Die Sicherungen enthalten dein **WLAN-Passwort und den Token** des Gateways. Nicht weitergeben, auch nicht in einem Issue.

## 2. Was du brauchst

- ST-Link V2 (ein günstiger Nachbau reicht) und Kabel
- Optional: 3,3-V-Netzteil mit mindestens 500 mA
- Multimeter
- Windows-PC mit [Python 3](https://www.python.org/downloads/) und [OpenOCD 0.12](https://openocd.org) unter `C:\openocd`. Liegt OpenOCD woanders oder benutzt du Linux, gib den Pfad mit der Umgebungsvariablen `OPENOCD` an
- aus dem neuesten Release `swd-werkzeuge.zip` (Skripte und Initial-Version) und `dgw-<Version>.bin` (die Firmware). Wer sie selbst bauen will, findet die Schritte in der [README](../README.md#bauen-linux-oder-wsl)

## 3. Anschließen

Neben dem WLAN-Modul MHCW02P liegt eine Leiste mit 2×5 Kontakten. Ungerade Nummern liegen in der einen Reihe, gerade in der anderen. Pin 1 ist rechteckig.

| Pin | Signal | Verbinden mit | Pin | Signal | Verbinden mit |
|---|---|---|---|---|---|
| **1** | SWDIO | ST-Link SWDIO | **2** | 3,3 V | bleibt frei (oder: Netzteil + ) |
| **3** | SWCLK | ST-Link SWCLK | **4** | RX (Konsole) | bleibt frei |
| **5** | | bleibt frei | **6** | GND | ST-Link GND (oder: und Netzteil − ) |
| **7** | | bleibt frei | **8** | TX (Konsole) | bleibt frei |
| **9** | | bleibt frei | **10** | Reset | loses Kabel, für einen Reset kurz an GND halten |

Miss vor dem Einschalten nach: Pin 6 muss Durchgang zur Masse der Platine haben, etwa zum Halter des Schalters. Zwischen Pin 2 und Pin 6 darf kein Kurzschluss sein. Passt das nicht, zählst du vom falschen Ende.
Miss vor dem Einstecken nach: Pin 6 darf keinen Durchgang zu einem Pin des 230V Stecker haben -> Sonst externe 3,3V Netzteil verwenden.

## 4. Sicherung für den Notfall

Lege die Dateien aus `swd-werkzeuge.zip` in einen Ordner und öffne dort eine Eingabeaufforderung. Dann Netzteil einschalten und:

```
py swd_sichern.py
```

Das schreibt nichts auf das Gateway und legt `gateway-sicherung.bin` an. Darin steht auch der Bootloader. Geht er beim Flashen kaputt, holt ihn nur diese Datei zurück. Bewahre sie an einem zweiten Ort auf, sie enthält WLAN-Passwort und Token.

Findet das Skript das Gateway nicht, hilft ein Reset wie im nächsten Abschnitt.

## 5. Initial-Version flashen

Die Initial-Version richtet nur das WLAN ein und nimmt Updates an. Die normale Firmware kommt danach im Browser dazu.

1. `py swd_flashen.py` starten und kurz das Reset-Kabel an GND halten, damit das Gateway neu bootet. Findet das Skript nichts, tausche die Reihenfolge: erst Reset, dann sofort das Skript. Es kommt auf das richtige Timing an.

   Dann auf `FERTIG` warten! Das kann durchaus ein paar Minuten dauern und sieht so aus, als sei das System eingefroren. Trenne nie den Strom. Du kannst das Skript mit [Strg] + [C] abbrechen (das dauert wieder ein bisschen) und neu starten.

   **Ausnahme:** Erscheint der Hinweis auf den Block mit dem Bootloader, trenne Strom und ST-Link auf keinen Fall und brich auch nicht mehr ab!
2. ST-Link abziehen, Netzteil kurz trennen und wieder anschließen.
3. Der Ring leuchtet kurz blau und dann schwach grün: Das Gateway ist mit dem WLAN verbunden, das es schon kennt. Im Router heißt es `DGNWG02LM-XXXX`, mit den letzten vier Zeichen der MAC-Adresse.
4. Kennt es dein WLAN nicht, öffnet es nach etwa 3 Minuten ein eigenes, siehe [WLAN einrichten](#7-wlan-einrichten).
5. Im Browser `http://<IP des Gateways>/` öffnen, `dgw-<Version>.bin` wählen, "Einspielen".
6. Läuft die normale Firmware, Netzteil abschalten, alle Kabel entfernen, Gehäuse schließen. Erst dann zurück in die Steckdose.

**Meldet das Skript einen anderen Bootloader:** Dein Gateway hat einen anderen Stand als das erprobte. Die Skripte lassen den Bootloader unverändert. Ob diese Firmware damit startet, hat aber noch niemand ausprobiert. Mit einer Sicherung kannst du es mit dem Zusatz `--anderer-bootloader` versuchen.

**Meldet das Skript, dass Block 0 nicht in Ordnung ist:** Strom anlassen und `py swd_umschalten.py reparieren sector0-vor-flashen.bin` ausführen. Fehlt diese Datei, geht es auch mit `gateway-sicherung.bin`.

## 6. Erster Start

| Ring | Bedeutung |
|---|---|
| schwach blau | startet, verbindet sich mit dem WLAN |
| aus | verbunden, normaler Betrieb |
| schwach grün | verbunden (nur Initial-Version) |
| gelb blinkend | WLAN-Einrichtung offen, oder ein Update läuft |
| rot blinkend | WLAN-Verbindung oder Update fehlgeschlagen |
| orange | Taste 10 Sekunden gehalten, WLAN-Daten werden gelöscht |
| weiß blinkend, dann grün | Taste beim Einschalten gehalten, siehe [Rückfall](#rückfall-und-andere-bank) |

1. Unter **Einstellungen** zuerst ein **Web-Passwort** mit mindestens 8 Zeichen setzen. Der Benutzername ist bei der Anmeldung egal.
2. Unter **Licht & Ton** Farben und einen Ton ausprobieren.
3. Bei Bedarf den **Namen im Netzwerk** ändern.
4. Den Zigbee-Chip mit der [Router-Firmware](#9-zigbee-chip) flashen, wenn das Gateway dein Zigbee-Netz erweitern soll.

Oben rechts schaltest du die Weboberfläche zwischen Deutsch und Englisch um. Die Wahl gilt für diesen Browser. In Home Assistant heißt alles englisch.

## 7. WLAN einrichten

Das Gateway öffnet das WLAN `DGNWG02LM-xxxx`, wenn es keine WLAN-Daten hat oder dein WLAN 15 Minuten fehlt. Von Hand geht es mit der Taste: 10 Sekunden halten, bis der Ring orange wird. **Das löscht die WLAN-Daten und das Web-Passwort.**

1. Mit dem Handy in dieses WLAN gehen. Das Passwort ist dein Web-Passwort (ab 8 Zeichen), sonst `gateway2setup`.
2. Die Einrichtung erscheint von selbst, sonst `http://192.168.10.1/` öffnen.
3. WLAN wählen, Passwort eingeben, "Verbinden". Das Gateway startet neu.

`gateway2setup` steht in dieser Anleitung und ist damit bekannt. Lass das Gateway nicht länger als nötig in diesem Zustand.

## 8. Home Assistant

### Direkt (empfohlen)

1. Weboberfläche, **Einstellungen > Home Assistant**, "Direkt verbinden".
2. In Home Assistant erscheint das Gateway unter **Einstellungen > Geräte & Dienste** als ESPHome-Gerät. Hinzufügen und bestätigen, ein Schlüssel ist nicht nötig. Erscheint es nicht: **Integration hinzufügen > ESPHome**, IP-Adresse und Port `6053`.
3. Home Assistant vergibt danach von selbst einen Schlüssel, ab dann ist die Verbindung verschlüsselt.

Alles heißt dort englisch:

| In Home Assistant | Bedeutung |
|---|---|
| Light | LED-Ring mit Farbe, Helligkeit und Effekten |
| Speaker | Lautsprecher für Ansagen und Musik |
| Sound | Ton, den die Sirene spielt |
| Siren | Sirene ein und aus |
| Illuminance | Helligkeit im Raum in Lux |
| Button | Taster: kurz, doppelt, lang |
| Restart | Neustart |
| Firmware, Zigbee firmware | Updates für das Gateway und den Zigbee-Chip |
| Zigbee transmit power | [Sendeleistung](#sendeleistung) des Zigbee-Chips |
| Zigbee chip | [Zigbee-Chip ein und aus](#zigbee-chip-ausschalten) |
| Alarm ... | der [Wecker](#wecker) |

Zuerst deaktiviert sind Wi-Fi signal, Uptime, Wi-Fi interruptions (WLAN-Abbrüche), Last restart (Grund des letzten Neustarts), Zigbee firmware, Zigbee network, Zigbee channel und der Schalter "Zigbee chip". Sie lassen sich dort einzeln einschalten.

Hast du mehrere Gateways, gib jedem unter **Einstellungen > Name** einen eigenen Namen, zum Beispiel "Gateway Flur". Er steht oben in der Weboberfläche, und Home Assistant übernimmt ihn für das Gerät, auch über MQTT. Die Entitäten behalten ihre IDs. Vergibst du den Namen vor dem Hinzufügen, steht er auch in den IDs, zum Beispiel `light.gateway_flur_light`. Hast du das Gerät in Home Assistant selbst umbenannt, gilt dort weiter dein Name. Das Gateway erfährt davon nichts, trag ihn dort einmal selbst ein.

```yaml
# Ansage
action: tts.speak
target:
  entity_id: tts.dein_tts_dienst
data:
  media_player_entity_id: media_player.xiaomi_gateway_2_speaker
  message: Die Waschmaschine ist fertig.
```

```yaml
# Alarmton, a1b2c3 = Geräte-ID aus der Übersicht. Alle drei Angaben sind nötig
action: esphome.dgw_a1b2c3_play_sound
data:
  sound: Fire
  duration: 60    # Sekunden, 0 = wie üblich für diesen Ton
  volume: 80      # -1 = wie eingestellt
```

```yaml
# Lichtsignal, danach leuchtet der Ring wie vorher. Alle vier Angaben sind nötig
action: esphome.dgw_a1b2c3_light_signal
data:
  color: red          # auch #ff8800 oder rainbow, leer = beenden
  effect: Fast blink  # Steady, Blink, Fast blink, Flash, Pulse, SOS
  duration: 10        # Sekunden
  brightness: 100
```

Für die Sprachausgabe lädt das Gateway den Ton von Home Assistant. Die Adresse dafür steht unter **Einstellungen > System > Netzwerk**:

- Ohne https nimmt Home Assistant zuerst die URL für das lokale Netzwerk.
- Mit https nimmt es zuerst die für das Internet. IP-Adressen überspringt es dann, trag also einen Namen ein, zum Beispiel `https://homeassistant.local:8123`. Home Assistant muss die Adresse auch selbst erreichen, sonst bleibt es still. Im Zweifel lass das Feld für das Internet leer.

Erreicht das Gateway diese Adresse nicht, versucht es die von der aus sich Home Assistant mit ihm verbindet. `https://` geht auch mit eigenem Zertifikat. Das TLS-Profil darf nicht nur TLS 1.3 erlauben ("Modern v6"), das kann das Gateway nicht.

### Über MQTT

**Einstellungen > Home Assistant**, MQTT wählen, Server, Port, Benutzer und Passwort eintragen. Das Gerät erscheint über MQTT Discovery. Sprachausgabe gibt es hier nicht, und die Verbindung ist nicht verschlüsselt.

```yaml
action: siren.turn_on
target:
  entity_id: siren.xiaomi_gateway_2_siren
data:
  tone: fire
  duration: 60
  volume_level: 0.8
```

Die Entitäts-IDs können bei dir anders heißen.

### Wecker

Der Ring wird langsam hell wie bei einem Sonnenaufgang, dann erklingt der Ton und wird in der ersten Minute lauter. Gestellt wird der Wecker in Home Assistant oder in der Weboberfläche unter **Wecker**. Dort lässt er sich auch ausprobieren.

| In Home Assistant | Bedeutung |
|---|---|
| Alarm clock | ein und aus. Ausschalten beendet ihn auch, während er klingelt |
| Alarm time | Weckzeit, Stunde und Minute |
| Alarm days | Once (einmal), Daily (täglich), Monday to Friday, Saturday and Sunday. "Other days" steht dort, wenn du in der Weboberfläche andere gewählt hast |
| Alarm ringing | klingelt gerade, für Automationen, zum Beispiel für die Rollläden |
| Snooze alarm | Knopf: Ton aus, nach der Zeit unter "Snooze" klingelt er noch einmal. Steht dort 0, sind es 9 Minuten |
| Stop alarm | Knopf: beendet den Wecker, auch beim Schlummern. Läuft erst das Licht, geht es aus, und er klingelt diesmal nicht |
| Alarm sound | Weckton, alle Töne, auch eigene |
| Alarm volume | Lautstärke des Weckers, gilt auch nachts, der Nachtmodus dämpft sie nicht |
| Wake-up light | Wecklicht: so viele Minuten vor der Weckzeit beginnt das Licht, 0 = erst mit dem Ton |
| Snooze | Schlummern: 0 = ein Druck auf die Taste beendet den Wecker. Sonst klingelt er nach so vielen Minuten noch einmal, ein zweiter Druck beendet ihn |

Ohne Tastendruck hört er nach 10 Minuten auf. "Once" schaltet sich danach von selbst aus. Die beiden Knöpfe ändern nichts an den nächsten Tagen, und wenn nichts klingelt, tut "Snooze alarm" nichts.

Das Gateway weckt selbst, auch wenn WLAN oder Home Assistant gerade fehlen. **Nach einem Stromausfall kennt es die Uhrzeit nicht mehr** und holt sie von Home Assistant, sonst nach 2 Minuten von einem Zeitserver im Internet. Erst dann kann es wieder wecken. Bis zu 5 Minuten nach der Weckzeit holt es den Wecker nach. Verlass dich bei wichtigen Terminen nicht nur auf diesen Wecker.

```yaml
# morgen früh um 6:30 Uhr wecken
action: time.set_value
target:
  entity_id: time.xiaomi_gateway_2_alarm_time
data:
  time: "06:30:00"
```

```yaml
# klingelt der Wecker, kommt eine Nachricht mit zwei Knöpfen aufs Handy
triggers:
  - trigger: state
    entity_id: binary_sensor.xiaomi_gateway_2_alarm_ringing
    to: "on"
actions:
  - action: notify.mobile_app_dein_handy
    data:
      message: Der Wecker klingelt.
      data:
        actions:
          - action: WECKER_SCHLUMMERN
            title: Schlummern
          - action: WECKER_BEENDEN
            title: Beenden
  - wait_for_trigger:
      - trigger: event
        event_type: mobile_app_notification_action
        event_data:
          action: WECKER_SCHLUMMERN
        id: snooze_alarm
      - trigger: event
        event_type: mobile_app_notification_action
        event_data:
          action: WECKER_BEENDEN
        id: stop_alarm
    timeout: "00:10:00"
    continue_on_timeout: false
  - action: button.press
    target:
      entity_id: "button.xiaomi_gateway_2_{{ wait.trigger.id }}"
```

Über MQTT braucht die Weckzeit Home Assistant ab 2026.5. Mit älteren Fassungen stellst du sie in der Weboberfläche. Die Uhrzeit kommt dann immer vom Zeitserver, Server und Zeitzone stehen unter **Einstellungen > Uhrzeit**.

### Taster

Unter **Einstellungen > Taster** legst du fest, was das Gateway selbst macht, auch wenn Home Assistant nicht läuft:

- Ein Druck beendet einen laufenden Alarmton. Das ist von Anfang an eingeschaltet. Diesen Druck meldet das Gateway nicht.
- Ein kurzer Druck schaltet das Licht. Das ist zuerst ausgeschaltet.

Klingelt der Wecker, gehört der Druck immer ihm.

### Helligkeit in Lux

Das Gateway zeigt die Helligkeit in Lux. **Die Werte sind vorläufig**, sie beruhen auf wenigen Messungen an einem Gerät. Bei Tageslicht zeigt es zu viel an, und ab etwa 500 lx unterscheidet der Sensor nichts mehr.

Weicht dein Luxmeter ab, kannst du abgleichen: Ring ausschalten, direkt am Gateway messen und den Wert unter **Einstellungen > Helligkeit in Lux** eintragen. Der Rohwert muss dabei zwischen 250 und 4000 liegen, also weder dunkel noch sehr hell. Ein Luxmeter ist genauer als eine Handy-App.

Darunter steht eine **Messreihe für den Lichtsensor**. Sie speichert Rohwerte zusammen mit den Werten eines Luxmeters in einer Datei. Damit wird die Umrechnung in einer der nächsten Fassungen genauer.

## 9. Zigbee-Chip

Der Zigbee-Chip (JN5169) ist ein zweiter Chip mit einer eigenen Firmware. Mit dem Lumi Router wird er zum Zigbee-Router für Zigbee2MQTT oder ZHA und verlängert die Reichweite deines Netzes. **Das lässt sich nicht rückgängig machen.** Geräte, die am Gateway angelernt waren, sind danach nicht mehr verbunden.

Das Gehäuse bleibt zu. Die Firmware des Gateways schreibt die Datei selbst auf den Zigbee-Chip, sie muss also schon laufen. Die Initial-Version kann das nicht.

### Zum ersten Mal aufspielen

Mach das in der Weboberfläche und nicht über das Update in Home Assistant, dort fehlt der Haken aus Schritt 2.

1. **Zigbee > Zigbee-Chip flashen** öffnen und "Chip-Info" drücken. Beginnt die Antwort mit `JN5169, Chip-ID`, ist der Chip erreichbar.
2. **"Zigbee-Netz löschen (EEPROM)" anhaken.** Dort liegen noch Daten der alten Firmware. Der Haken gehört nur zum allerersten Flashen.
3. Die Router-Firmware auswählen, auf einem der beiden Wege:
   - **Von GitHub:** Unter **System > Nach Updates suchen** "Jetzt suchen" drücken. Danach steht unter **Zigbee > Zigbee-Chip flashen** der Knopf "Version 26.10.0.8 installieren", oder eine neuere. Das Gateway lädt die Datei selbst und prüft ihre Unterschrift.
   - **Als Datei:** `LumiRouter-DGNWG02LM.bin` aus dem [neuesten Release](https://github.com/steigerbalett/dgnwg02lm-firmware/releases/latest) herunterladen, "Datei wählen", dann "Flashen".
4. 1 bis 3 Minuten warten und so lange den Strom nicht trennen. Zum Schluss meldet die Seite, dass der Router läuft, und bei "Installiert" steht die neue Version.
5. In Zigbee2MQTT oder ZHA das Anlernen einschalten, dann in der Weboberfläche unter **Router anlernen** "Kopplung starten" drücken. Steht dort "mit dem Zigbee-Netz verbunden" und ein Kanal, ist der Router fertig.

### Sendeleistung

Der Zigbee-Chip sendet mit +10 dBm (10 mW), mehr kann er nicht. Unter **Zigbee > Sendeleistung** oder in Home Assistant mit "Zigbee transmit power" stellst du weniger ein, bis -32 dBm. 3 dB weniger halbieren die Leistung, mit 0 dBm ist es noch ein Zehntel. Der Router bleibt dabei im Netz.

Das ist sinnvoll, wenn alle Zigbee-Geräte nah sind oder der Chip dein WLAN stört. War es zu wenig, sind Geräte schlecht erreichbar, oder der Router verliert sein Netz. Stell den Wert dann wieder höher. Das geht jederzeit, denn die Einstellung läuft über das WLAN und nicht über Zigbee.

Das Gateway merkt sich den Wert und gibt ihn dem Router nach jedem Neustart, nach dem Flashen und nach dem Anlernen wieder. Bis dahin sendet er höchstens eine Minute lang mit +10 dBm. Dafür braucht der Zigbee-Chip die Router-Firmware ab Version 26.10.0.4.

### Verbindung zum Koordinator

Der Router meldet sich alle 4 Minuten beim Koordinator, also bei Zigbee2MQTT oder ZHA. Die Weboberfläche zeigt unter **Zigbee**, ob der antwortet. Bleibt die Antwort zweimal aus, steht dort, seit wie vielen Minuten sie fehlt, und "Zigbee network" in Home Assistant geht auf "getrennt".

Fehlt sie eine halbe Stunde lang, startet der Zigbee-Chip von selbst neu. Sein Netz behält er dabei. Schaltest du den Koordinator länger ab, passiert das nur einmal. Für all das braucht der Zigbee-Chip die Router-Firmware ab Version 26.10.0.6.

### Zigbee-Chip ausschalten

Nutzt du das Gateway nur als Lautsprecher, Licht oder Wecker, schalte den Chip unter **Zigbee > Zigbee-Chip** aus. In Home Assistant geht das mit dem Schalter "Zigbee chip", der dort zuerst deaktiviert ist. Das Gateway hält den Chip dann im Reset: Sein Programm läuft nicht, er sendet und empfängt nichts. Licht, Ton, Wecker und Home Assistant laufen ohne ihn weiter.

Die Einstellung gilt auch nach einem Neustart. Nur in den ersten Augenblicken, bis das Gateway sie gelesen hat, kann der Chip kurz laufen. Seine Firmware und sein Netz behält er. Schaltest du ihn wieder ein, ist er ohne Anlernen zurück im selben Netz.

Solange er aus ist, müssen sich Zigbee-Geräte, die über dieses Gateway verbunden waren, einen anderen Weg suchen. Das kann dauern, und manche musst du neu anlernen. Zigbee2MQTT oder ZHA zeigen den Router als offline. Soll er für immer aus bleiben, entferne ihn dort.

### Andere Zigbee-Netze

Der Router stört andere Zigbee-Netze im Normalfall nicht. Er hört vor dem Senden, ob der Kanal frei ist, und sendet selbst nur wenig. Darauf solltest du achten:

- **Nicht angelernt:** Ohne Netz sucht der Router alle 12 Sekunden auf allen 16 Kanälen, und die Router und Koordinatoren in der Nähe antworten ihm. Das belegt nur wenige Tausendstel der Sendezeit. Er tritt aber jedem Netz bei, das gerade zum Anlernen offen ist, auch dem eines Nachbarn oder eines anderen Gateways bei dir. Lerne ihn also an oder schalte ihn aus.
- **Nah am Koordinator:** Steht das Gateway direkt neben dem Zigbee-Stick eines anderen Netzes, kann es dessen Empfang stören. Halte mindestens einen Meter Abstand oder stell die [Sendeleistung](#sendeleistung) niedriger.
- **Gleicher Kanal:** Zwei Zigbee-Netze auf demselben Kanal teilen sich die Sendezeit. Nimm für jedes einen eigenen.

Das WLAN des Gateways funkt ebenfalls bei 2,4 GHz. Es bleibt an, auch wenn der Zigbee-Chip aus ist.

### Später aktualisieren

Neue Fassungen findet das Gateway selbst, siehe [Updates](#10-updates). Lass den Haken bei "Zigbee-Netz löschen (EEPROM)" dann weg: Der Router behält sein Netz und muss nicht neu angelernt werden.

Bricht das Laden von GitHub ab, bleibt die alte Firmware auf dem Chip. Scheitert das Schreiben fünfmal, ist der Chip leer und antwortet nicht. Er lässt sich trotzdem jederzeit neu flashen.

Selbst bauen kannst du die Router-Firmware auch, siehe [zigbee/README.md](../zigbee/README.md).

## 10. Updates

### Von GitHub

Das Gateway fragt einmal am Tag bei GitHub nach einem neuen Release, für sich und für den Zigbee-Chip. Gibt es etwas Neues, steht es unter **System > Nach Updates suchen** und in Home Assistant als Update "Firmware" oder "Zigbee-Firmware". Installiert wird erst, wenn du dort auf "installieren" klickst. Das Gateway prüft die Unterschrift der Datei und lehnt alles ab, was nicht aus diesem Projekt stammt oder nicht neuer ist.

Beim Zigbee-Chip dauert das Schreiben ein bis zwei Minuten, so lange ist der Router aus. Sein Netz behält er.

"Jetzt suchen" fragt sofort. Soll das Gateway keine Verbindung ins Internet aufbauen, nimm den Haken bei "Firmware für Gateway und Zigbee-Chip auf GitHub suchen" weg. Von einer Fassung vor 0.9.0 aus geht das erste Update noch von Hand:

### Von Hand

Weboberfläche, **System > Firmware-Update**, neue `dgw-<Version>.bin` wählen, "Installieren". Das Gateway prüft die Datei, schreibt sie in die Bank, die gerade nicht läuft, rechnet alles nach und startet erst dann neu.

### Einstellungen sichern

**System > Einstellungen sichern** speichert alle Einstellungen der Weboberfläche in einer Datei, "Zurückspielen" liest sie wieder ein. Passwörter, WLAN-Daten, der Schlüssel von Home Assistant und eigene Töne sind nicht darin.

**System > Werkseinstellungen** setzt alles zurück, auf Wunsch auch eigene Töne und das WLAN. Die Firmware beider Chips und das Zigbee-Netz bleiben.

### Rückfall und andere Bank

Der Flash hat zwei Plätze für die Firmware, Bank A und Bank B.

- Kommt eine neue Firmware nicht innerhalb von 10 Minuten ins WLAN, startet wieder die vorige. Danach steht unter `http://<IP des Gateways>/log`, was die andere zuletzt gemeldet hat. Den Strom dafür nicht trennen.
- Von Hand: **System > Andere Bank starten**. Oder die Taste beim Einstecken halten, bis der Ring grün wird, dann loslassen.
- Startet gar nichts mehr: per SWD `py swd_umschalten.py status`, danach `py swd_umschalten.py umschalten <Version>` mit der Version, die dort angezeigt wird.

## 11. Grenzen

- Die Werte in Lux sind noch ungenau, siehe [Helligkeit in Lux](#helligkeit-in-lux).
- Weboberfläche und MQTT sind nicht verschlüsselt. Setze ein Web-Passwort: Wer in die Weboberfläche kommt, kann auch eine Firmware ohne Unterschrift einspielen.
- Der Zigbee-Chip kann nur Router, nicht Koordinator.
- Das Gateway hat keine Uhr, die ohne Strom weiterläuft, siehe [Wecker](#wecker).
- Ein Mikrofon ist nicht eingebaut.

## 12. Fehlersuche

| Problem | Lösung |
|---|---|
| Gateway nicht zu finden | bei laufendem Strom ST-Link anschließen, `py swd_diagnose.py` starten. Das zeigt IP- und MAC-Adresse. Für eine selbst gebaute Firmware braucht das Skript einen Eintrag, siehe [README](../README.md#werkzeuge) |
| Ring blinkt rot | WLAN-Daten passen nicht, [WLAN einrichten](#7-wlan-einrichten) |
| Web-Passwort vergessen | Taste 10 Sekunden halten, danach WLAN neu einrichten |
| "Das Gateway kennt diese Adresse nicht" | IP-Adresse statt des Namens benutzen oder ein Web-Passwort setzen |
| Home Assistant fragt nach einem Schlüssel | Dialog schließen, ESPHome von Hand mit IP-Adresse und Port 6053 hinzufügen. Ist der Schlüssel verloren: **Einstellungen > Schlüssel löschen** |
| Update: "github.com ist nicht erreichbar" oder "Name github.com nicht gefunden" | Das Gateway braucht dafür Internet. Im Router prüfen, ob es gesperrt ist (Kindersicherung) |
| Update: "Die Unterschrift der Firmware ist falsch" | Noch einmal versuchen. Bleibt es dabei, nicht installieren und im Repo ein Issue öffnen |
| Der Wecker klingelt nicht | Steht in der Übersicht die richtige Uhrzeit? Wenn nicht, erreicht das Gateway weder Home Assistant noch den Zeitserver. Unter **Einstellungen > Uhrzeit** geht auch dein Router, zum Beispiel `fritz.box` |
| Keine Sprachausgabe | Die Weboberfläche nennt den Grund in der Übersicht. "Home Assistant ist unter ... nicht erreichbar": die Adressen in Home Assistant prüfen, siehe [Home Assistant](#8-home-assistant) |
| Zigbee-Zustand "meldet sein Netz aber nicht" | Router-Firmware ist älter als 26.10.0.1, die [neueste einspielen](#später-aktualisieren) |
| Zigbee-Firmware "neuer ist ..." | [Neueste einspielen](#später-aktualisieren), ohne "Zigbee-Netz löschen". Das ist nicht dringend, solange der Router läuft |
| Zigbee-Firmware "nicht erkannt" | Auf dem Chip ist eine andere oder sehr alte Firmware, oder keine. Zeigt "Chip-Info" den Chip an, die [Router-Firmware aufspielen](#9-zigbee-chip) |
| "Zigbee transmit power" ist unbekannt | Die Router-Firmware ist älter als 26.10.0.4, die [neueste einspielen](#später-aktualisieren) |
| Zigbee2MQTT meldet den Router als offline, die Weboberfläche zeigt aber "verbunden" | Die [neueste Router-Firmware einspielen](#später-aktualisieren), ab 26.10.0.6 siehst du, [ob der Koordinator antwortet](#verbindung-zum-koordinator). Tut er das nicht, liegt es meist an der Funkstrecke: das Gateway anders aufstellen, einen Router dazwischen setzen oder die [Sendeleistung](#sendeleistung) erhöhen |
| Seit dem neuen Anlernen erreicht der Router den Koordinator oder Geräte in der Nähe schlecht | Mit einer Router-Firmware vor 26.10.0.7 begann ein Zähler beim Koppeln von vorn, und andere Geräte ignorierten den Router stunden- oder tagelang. Die [neueste einspielen](#später-aktualisieren), neu koppeln musst du danach nicht |
| Andere Zigbee-Router sind schlechter erreichbar oder verstummen, seit der Zigbee-Chip läuft | Mit einer Router-Firmware vor 26.10.0.8 zog das Gateway auch über schwache Funkstrecken Nachrichten an. Die [neueste einspielen](#später-aktualisieren). Bleibt es dabei, das Gateway anders aufstellen oder den [Zigbee-Chip ausschalten](#zigbee-chip-ausschalten) |
| Zigbee: "Router-Firmware antwortet nicht" | Das Gateway startet den Chip bis zu dreimal selbst neu, das dauert höchstens etwa zwei Minuten. Bleibt es dabei, die [Router-Firmware aufspielen](#9-zigbee-chip) |
| Zigbee-Chip "ausgeschaltet" | Unter **Zigbee > Zigbee-Chip** wieder [einschalten](#zigbee-chip-ausschalten) |
| Der Router findet kein Netz | Ist das Anlernen in Zigbee2MQTT oder ZHA noch eingeschaltet? Es endet dort nach einigen Minuten. Der Router sucht alle 10 Sekunden weiter |
| ST-Link findet den Chip nicht | Reset-Kabel kurz an GND halten und das Skript gleich noch einmal starten, siehe [Abschnitt 5](#5-initial-version-flashen). GND an beiden Geräten? SWDIO und SWCLK vertauscht? 3,3 V an Pin 2 gemessen? |

