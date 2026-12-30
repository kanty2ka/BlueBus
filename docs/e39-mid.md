# BlueBus im E39 mit MID und High IKE

**1.4.43 E39 CLI5** ist eine Testversion für den PIC24 im Branch `e39-mid-dsp`. Der erste Test im Fahrzeug steht noch aus. Das PuTTY-Menü und die [USB-Diagnose](e39-cli.md) aus CLI4 bleiben erhalten. Die Firmware des BM83 und der USB-Bootloader bleiben unverändert.

## Installation über USB

1. Notiere die aktuellen Einstellungen. Lade die [CLI5-Datei](../releases/firmware/bluebus_1_4_43_e39_cli5.hex) über **Download raw file** herunter. Halte die [CLI4-Datei](../releases/firmware/bluebus_1_4_43_e39_cli4.hex) für eine Rückkehr bereit. Bei einer Rückkehr bleiben Änderungen an gemeinsamen Einstellungen erhalten.
2. Schließe PuTTY. Öffne am PC in Chrome oder Edge das [BlueBus Firmware Tool](https://www.bluebus.dev/firmware). Wähle **Connect Device → Local File**, prüfe die Endung `_cli5.hex` und starte **Flash Firmware**. Halte die Strom- und USB-Verbindung bis zum Abschluss stabil.
3. Trenne die Verbindung im Firmware Tool. Öffne PuTTY mit 115200 Baud, 8N1 und ohne Flusssteuerung. Drücke im Menü **Q** und gib `VERSION` ein. Die Kennung muss **E39 CLI5** lauten. Prüfe bei einem E39 mit MID und digitalem DSP auch `GET UI` und `GET DSP`. Bei diesem Aufbau sind UI 3 und Digital zu erwarten.

SHA-256 der CLI5-Datei

```text
5e73f8f9e39b5cbaa463be0070ac1473514f5cafcb8212ea462f662227291627
```

## Die sechs Wippen

Wähle BlueBus als CD-Wechsler. Oben laufen Titel, Interpret und gegebenenfalls Album. Die Uhr bleibt beim BMW. Eine durchgehende Beschriftung gilt für beide Seiten der Wippe.

| Wippe von links | Startseite | Nach Druck auf Info |
|---|---|---|
| 1 | Links Play/Pause, rechts Info | Links Play/Pause, rechts Song |
| 2 | Links Menu, rechts BT-Geräteliste | Wie auf der Startseite |
| 3 | Kühlmittel, etwa `KW 92C` | Koppeln oder Stopp |
| 4 | Öl, etwa `Oel 103C` | Geschwindigkeit, drücken für Song |
| 5 | Bordspannung, etwa `14,4 V` | Sync mit Bestätigung |
| 6 | Links Meta, rechts MODE | Rechts MODE |

Die Zahlen sind Beispiele. **Meta** blendet den Titel vorübergehend aus oder ein. **Info** zeigt Kühlmittel, Öl und Spannung gemeinsam in der oberen Zeile. **Song** bringt den Titel zurück. **MODE** gibt die Anzeige an das Radio ab.

Auf der Startseite wechselt jede der drei Messwippen beim Antippen zwischen Kühlmittel, Geschwindigkeit, Öl und Spannung. Die Änderung wird sofort gespeichert. Unter **Anzeige → Werte** kannst du beide Anzeigen in Ruhe zusammenstellen. Dort übernimmt **Sichern** die Auswahl und **Zurueck** verwirft den Entwurf.

## Die fünf Menübereiche

Öffne **Menu** auf der linken Seite der zweiten Wippe. In den Untermenüs führt die erste Wippe zurück. Beim Bearbeiten blätterst du mit den beiden Seiten der zweiten Wippe und bestätigst mit **Sichern**.

| Deutsch | English | Funktionen |
|---|---|---|
| Audio | Audio | Status, Sync, DSP-Eingang, Autoplay, Lautstärke bei Rückwärtsfahrt oder PDC |
| BT + Tel | BT+Phone | Profile, Geräte, Kopplung, Freisprechen, Mikrofon, Anrufpegel, Modus und BLE |
| Anzeige | Display | Sprache, Lauftext, Messwerte, BC-Doppeldruck und PDC |
| Komfort | Comfort | Komfortblinker, Standlicht, Begleitlicht, automatisches Ver- und Entriegeln |
| System | System | Versionen, I-Bus-Status, BlueBus-Neustart, Fehler und BT-Reset |

**Sprache** wechselt unmittelbar zwischen Auto, Deutsch und English. Auto folgt der in BlueBus gespeicherten Fahrzeug- oder Spracheinstellung. Andere Sprachen verwenden hier Englisch. Das MID verwendet die Schreibweisen `Oel`, `Zurueck` und `Sichern` sowie C oder F für die Temperatur. Das PuTTY-Menü bleibt deutsch.

**DSP** steht zum Ändern bereit, sobald der Verstärker erkannt wurde. Die Analogverstärkung **DAC** erscheint erst bei gespeichertem und ausgewähltem Analog-Eingang. Lass bei einem digitalen Koaxanschluss **Digital** eingestellt.

**BT + Tel → Status** zeigt Musik (A2DP), Tasten (AVRCP), Freisprechen (HFP), Sprachkanal (SCO) und den BLE-Zustand. Tippe auf die jeweilige Wippe für Details. **BT** auf der Startseite führt direkt zur Geräteliste. Ein Stern markiert das aktive Gerät. **Koppeln** kann eine bestehende Verbindung trennen. **BLE** aktiviert nach Bestätigung den BM83-Test bis zum manuellen Beenden oder der empfangenen Meldung „Zündung aus“. Die vier BLE-Testanfragen bleiben lesend. Der MBA-Test startet ausschließlich über USB.

**Komfort → Standl.** nutzt die vorhandene Funktion für Standlicht vorn oder vorn und hinten. Eine Zulassung als Tagfahrlicht folgt daraus nicht. **Licht** steuert die Begrüßung beim Aufschließen und das Heimweglicht. Weitere Hinweise zeigt **Info** beim Bearbeiten. Für **Auto-Auf → Pos. 1** verwendet der E39 den Zentralverriegelungstaster nur, wenn der zuletzt bekannte Zustand verriegelt ist.

**System → Version** zeigt BlueBus, Platine und UI. Auf Hardwareversion 2 fragen die letzten drei Wippen Firmware, internen DSP und UART des BM83 separat ab. Der BT-DSP gehört zum Bluetooth-Modul. Der Verstärker im BMW erscheint unter **I-Bus**. Die acht Seiten unter **Fehler** zeigen Resetgrund, letzten PIC24-Fehler und sechs Zähler. Sie löschen keine Daten.

**Achtung bei BT-Reset.** Auf Hardwareversion 2 fordert diese Funktion den BM83-Reset an, löscht gespeicherte Kopplungsdaten und setzt die gespeicherte Mikrofonstufe zurück. Dazu sind nacheinander **Weiter** auf Wippe 2 und **Reset** auf Wippe 5 nötig. Für eine Tonstörung ist diese Funktion nicht erforderlich.

## Messwerte über dem Lenkrad

Bei einem erkannten High IKE löst ein **Doppeldruck auf die BC-Taste innerhalb von 350 ms** die kurze Anzeige aus, auch bei FM. Standard sind 10 Sekunden. Ein weiterer Druck beendet die Einblendung. Unter **Anzeige → BC-Taste** stehen Aus, 5, 10, 15 und 30 Sekunden zur Wahl. Die Funktion hört auf die Meldungen des Kombiinstruments. Die BMW-Seiten können dabei weiterhin weiterschalten.

Unter **Anzeige → Werte → IKE >** konfigurierst du die drei Plätze im Kombiinstrument unabhängig vom MID. Die Vorschau dauert fünf Sekunden. Auf der 20-stelligen Zeile werden lange Bezeichnungen bei Bedarf gekürzt.

* **KW / ECT** kommt vom Kombiinstrument. **Oel / Oil** ist eine Schätzung aus dem Signal des thermischen Ölstandssensors. Die Bordspannung kommt vom Lichtmodul. Das Abfragen des Lichtmoduls muss dafür aktiv sein.
* **--** steht für fehlende oder veraltete Daten. Geschwindigkeit verfällt nach fünf Sekunden, Temperaturen und Spannung nach etwa 45 Sekunden.
* Rückwärtsgang, aktive Einparkhilfe, Telefon, Sprachsteuerung, Anlassen und erkannte Check-Control-Texte haben Vorrang vor den Messwerten. Interne Meldungen des Kombiinstruments sind für BlueBus nicht immer sichtbar.
* Unter **Anzeige → PDC** wählst du High IKE, MID, beide oder Aus. Das MID zeigt Abstände oben auf der Startseite, auf Info und im Menü Anzeige, sofern die BlueBus-Anzeige aktiv ist. **Vorne** und **Hinten** verwenden nur echte Sensordaten. Ohne aktuelle PDC-Meldung siehst du Striche. Nutze zum Einparken weiterhin die BMW-Warntöne und die direkte Sicht.

## Wenn FM und Bluetooth stumm sind

Stelle das Auto sicher ab und drehe die Lautstärke herunter. Falls PuTTY verbunden ist, sichere vor dem Quellenwechsel `GET AUDIO`. **Menu → Audio → Status** zeigt, ob Radio und DSP am Bus erkannt wurden, wie BlueBus TEL-Mute ansteuert und ob der S/PDIF-Sender freigegeben ist. Diese Angaben belegen keinen Ton am Lautsprecher.

1. Wähle **Info → Sync → Ja** oder **Menu → Audio → Sync → Ja**. BlueBus löst seine Telefonstummschaltung, meldet den CD-Wechsler erneut an und fragt Radio und DSP ab. Bei laufendem Wechslerbetrieb und erkanntem DSP fordert es den konfigurierten digitalen oder analogen Eingang erneut an.
2. Prüfe Bluetooth und FM getrennt. Falls nötig startet **Menu → System → Neustart → Ja** nur BlueBus neu. Kopplungen und Einstellungen bleiben dabei erhalten. Radio und BMW-Verstärker behalten ihre Stromversorgung.
3. Meldet das Radio „kein CD“ und fehlt das Menü, kannst du über USB `GET AUDIO`, `AUDIO SYNC` und innerhalb von zehn Sekunden `AUDIO SYNC OK` verwenden. Sichere bei anhaltender Störung ein Log vor dem Neustart.

Bei den Bestätigungsfragen bricht die erste Wippe ab. Nach zehn Sekunden verfällt die Frage. Starten, gemeldete Bewegung, Telefon und Sprachsteuerung sperren diese Aktionen. Der Teststand kann den sporadischen Tonausfall beim Fahrzeugstart nicht nachweisen.

## Erster Test im geparkten Fahrzeug

Prüfe zuerst Titel, Info, Song und MODE, dann die Sprache und die Anzeige der drei Messwerte. Probiere einen einzelnen BC-Druck und anschließend einen Doppeldruck bei Radio und bei BlueBus. Achte auf die Rückkehr zur BMW-Anzeige und den Vorrang der Einparkhilfe. Prüfe beim nächsten regulären Start, ob der CD-Wechsler auch nach einigen Minuten Wartezeit erkannt wird. Das automatische Abschalten wurde in CLI5 nicht geändert.

## Build und Tests

Die Tests verwenden simulierte UART- und I-Bus-Nachrichten. Der geprüfte Build verwendet XC16 2.10 mit PIC24F-GA-GB_DFP 1.9.336 und `XC16_DFP` als Pfad zum Unterordner `xc16`. Die Menütexte aus `ui/mid_menu.c` werden über `-mconst-in-data` in den Datenspeicher geladen, damit die bisherige 32-KiB-Seite für Konstanten ausreicht.

```sh
bash tests/cli/run.sh
bash utility/build_application.sh
cmp firmware/application/build/xc16/bluebus.hex releases/firmware/bluebus_1_4_43_e39_cli5.hex
```
