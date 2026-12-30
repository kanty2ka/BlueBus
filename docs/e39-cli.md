# BlueBus im E39 – PuTTY-Menü und USB-Diagnose mit CLI4

> Für [E39 CLI5](e39-mid.md) gelten neue MID-Tasten. Der Weg zum Abgleich ist **Info → Sync → Ja**. BLE liegt unter **Menu → BT + Tel → BLE**. Die folgenden Downloads und MID-Tasten beziehen sich auf die ältere Version.

**1.4.43 E39 CLI4** enthält ein deutschsprachiges Menü für die serielle USB-Konsole. Die acht Bereiche lassen sich mit einzelnen Tasten bedienen. CLI4 behebt außerdem einen Fehler beim Abschalten des MBA-Tests, der bei einer fehlenden Bestätigung des BM83 auftrat.

Die HEX-Datei aktualisiert die BlueBus-Anwendung auf dem PIC24. BM83-Firmware und USB-Bootloader bleiben unverändert. Der MBA-Test ist beim Start aus. Im normalen BLE-Modus bleiben die vier [Testanfragen](e39-ble.md) verfügbar. Über BLE meldet `VERSION` jetzt `1.4.43 E39 CLI4`. Das Menü ist nur über USB zugänglich.

## Installation über USB

1. Notiere deine Einstellungen und halte die [bisherige CLI3-Datei](../releases/firmware/bluebus_1_4_43_e39_cli3.hex) für eine Rückkehr bereit. Lade [bluebus_1_4_43_e39_cli4.hex](../releases/firmware/bluebus_1_4_43_e39_cli4.hex) mit **Download raw file** herunter.
2. Schließe PuTTY. Öffne am PC in Chrome oder Edge das [BlueBus Firmware Tool](https://www.bluebus.dev/firmware). Wähle **Connect Device → Local File**, prüfe den Dateinamen mit `_cli4.hex` und starte **Flash Firmware**. Halte USB und Stromversorgung bis zum Abschluss verbunden. Die HEX-Datei ist ausschließlich für dieses USB-Verfahren bestimmt.
3. Trenne die Verbindung im Firmware Tool. Öffne in PuTTY den bisherigen COM-Port mit **115200 Baud, 8 Datenbits, 1 Stoppbit, keine Parität und keine Flusssteuerung**. Nutze ein Fenster mit mindestens 80 Spalten und 24 Zeilen. Prüfe die Kopfzeile **BlueBus 1.4.43 E39 CLI4**. Die Tasten **1 → 1** zeigen die Hardwaredaten.

SHA-256 der CLI4-Datei
`f553dd5bc3c0e32e07acca805831f999b5f59c72749037ec0b92c6476c4a1c35`

## Das Menü bedienen

Beim Öffnen der seriellen Verbindung mit aktivem DTR wartet BlueBus kurz auf Eingaben. Bei einer ruhigen Verbindung öffnet sich das Menü automatisch. Beginnt bereits ein Skript mit der Eingabe, bleibt die klassische Konsole verfügbar. Bei einem `#` gib `MENU` ein und drücke Enter. Falls PuTTY Eingaben erst beim Drücken von Enter sendet, wähle unter **Terminal → Local line editing** und **Local echo** jeweils **Force off**.

Im Menü genügt jeweils **eine Taste ohne Enter**. **0** geht zurück, **R** zeichnet die aktuelle Seite neu und **Q** öffnet die klassische Kommandozeile. Dort gelten alle bisherigen Befehle einschließlich `HELP`. Die Menütexte verwenden ASCII, beispielsweise „Schluessel“. Der USB-Updater kann weiterhin direkt `bootloader` senden.

| Vom Hauptmenü aus | Funktion |
|---|---|
| **1 → 1** oder **1 → 3** | Hardware und Version oder Fehlerzähler und letzter Resetgrund |
| **2 → 1** oder **2 → 2** | Bluetooth-Classic-Status oder Versionsabfragen des BM83 |
| **3 → 1** oder **3 → 2** | Verbindung mit der Microchip-App erlauben oder nur die Gerätesuche aktivieren |
| **3 → 3** oder **3 → 4** | MBA-Status prüfen oder den Test beenden |
| **3 → 5**, **3 → 6**, **3 → 7** | Normales BLE für nRF Connect starten, Status abfragen, BLE beenden |
| **4 → 1** | Live-Ansicht für Telefon, Stummschaltung, Radio, DSP und CD-Wechsler |
| **4 → 2** | Audio Sync anfragen. Erst nach Anzeige der Rückfrage mit **J** bestätigen |
| **4 → 3**, **4 → 4**, **4 → 5** | DSP-Eingang auf Digital, Analog oder Standard setzen |
| **4 → 6** oder **4 → 7** | S/PDIF- oder DAC-Diagnose. Hardware 2 zeigt bei S/PDIF die Ausgänge des PIC24 und die letzte Codec-Meldung |
| **5 → 1** | Letzte Schlüsselmeldungen des Fahrzeugs |
| **6** | Auto Power Off und Self Play prüfen oder umschalten, Displaytyp und DSP-Eingang abfragen |
| **7 → 1** | Laufende Protokolle der eingeschalteten Quellen ansehen. Mit **0** zurück |
| **7 → 2** bis **7 → 5** | Bluetooth-, I-Bus-, System- oder Anzeigeprotokoll einzeln ein- oder ausschalten |
| **8 → 1** | BlueBus neu starten. Die Einstellungen bleiben erhalten |

Bei einer Rückfrage hast du zehn Sekunden Zeit. Bestätige erst nach der Anzeige mit **J** oder brich mit **N** ab. Eine zusammen eingefügte Tastenfolge einschließlich Bestätigung reicht nicht aus. Während eines Gesprächs, einer Sprachverbindung, der Sprachsteuerung, gemeldeter Fahrt oder des Anlassens sind bestätigungspflichtige Aktionen gesperrt. Starte die Bedienung im Auto nur im Stand.

Diagnosewerte beruhen auf den dem PIC24 bekannten Zuständen. Die Live-Ansicht prüft sie einmal pro Sekunde und aktualisiert das Bild bei Änderungen. Rot markiert unter anderem `TEL_MUTE=1`. Das kann während eines Anrufs normal sein. **Die Anzeige allein misst weder die Spannung am Telefonadapter noch den Ton am Verstärker.** Bei stummem FM bleib auf FM, sichere die Anzeige und reduziere die Lautstärke. Drücke in der Live-Ansicht **2**, dann nach der Rückfrage **J**. Vergleiche die Werte anschließend auf derselben Seite.

Die Menüseiten halten die laufenden Debug-Ausgaben zurück und zeigen die letzten Antwortzeilen an. Öffne **7 → 1** für die aktivierten Protokolle oder wechsle mit **Q** zur fortlaufenden klassischen Ausgabe. Beim Wechsel der Ansicht bleiben die gespeicherten Log-Einstellungen erhalten. Eine Änderung der Log-Quellen über **7 → 2** bis **7 → 5** wird nach Bestätigung gespeichert. Prüfe Protokolle vor dem Teilen auf persönliche Daten.

## Am Schreibtisch

Die folgenden Textbefehle verwendest du nach **Q** in PuTTY. Bei eingeschaltetem BlueBus mit BM83 reicht die USB-Konsole. Du brauchst weder den BMW noch eine Bluetooth-Kopplung oder ein eingeschaltetes Debug-Protokoll. Sende die Befehle einzeln und warte jeweils die Antwort ab. Groß- und Kleinschreibung sind gleichwertig.

| Befehl | Was du erfährst |
|---|---|
| `VERSION` | BlueBus-Anwendung auf dem PIC24 und Build-Kennung |
| `BT VERSION` oder `BT VERSION ALL` | Sechs Einzelabfragen an den BM83 in der Reihenfolge unten |
| `BT VERSION FW` | Firmwareversion des Bluetooth-Moduls |
| `BT VERSION DETAIL` | Ausführliche Firmwareversion einschließlich Build |
| `BT VERSION DSP` | Version des internen Audioprozessors im BM83 |
| `BT VERSION UART` | Version des seriellen Befehlsprotokolls |
| `BT VERSION IC` | Chipkennung und je nach Antwortformat benannte Versionsfelder oder zusätzliche Rohdaten |
| `BT VERSION PROJECT` | Projektkürzel der Modulfirmware, sofern verfügbar |
| `BT STATUS` | Classic-Verbindung, A2DP, AVRCP, HFP und Streaming |
| `BT BLE STAT` | BLE-Zustand und Aktivität von Transparent UART und ANCS |
| `GET DSP` | Gespeicherter Eingang für den BMW-Verstärker, etwa `Digital` |
| `HELP` | Befehlsliste für deine Hardware |

Bei den BM83-Abfragen bestätigt `OK` die Annahme durch die Konsole. Die Daten folgen in eigenen Zeilen mit `BM83`. Warte bei `BT VERSION` bis zur Zeile `BM83 PROJECT`. Die Konsole wartet je Feld maximal 1,2 Sekunden und fährt auch bei einem Fehler mit dem nächsten Feld fort.

* `rejected` enthält den Rückgabecode des Moduls. `unavailable` bedeutet, dass es keinen verwertbaren Versionswert geliefert hat.
* `timeout` bedeutet, dass die passende Antwort ausblieb. Bei `unexpected length` weicht die Länge vom erwarteten Format ab. Je nach Modulfirmware können einzelne Abfragen fehlen.
* Bei `BM83 busy` läuft noch eine Abfrage. Warte deren Abschluss ab und sende den neuen Befehl erneut.

`BT BLE STAT` fragt den Zustand ab. Zum Aktivieren dient weiterhin `BT BLE CONN`. Bei `Connected` mit `Transparent UART=inactive` besteht die Funkverbindung, der Datendienst ist aber noch inaktiv. Aktiviere in nRF Connect die Benachrichtigungen für TX und prüfe erneut. Die Abfrage allein erklärt keine leere Android-Dienstliste.

### Versionsanzeige mit UART 2.06

Bei MSPK2 1.3 kann die IC-Antwort 22 Datenbytes enthalten. Seit CLI2 zeigt die Konsole die lesbare Kennung `BM83_MSPK20` und dahinter die übrigen acht Bytes als `raw`. Eine Zuordnung der zusätzlichen Bytes zu ROM- oder DSP-Feldern ist für dieses Format ungesichert. Das dokumentierte Format mit 21 Datenbytes funktioniert weiterhin.

Als Projektkennung akzeptiert die Konsole bei laufender Projektabfrage auch drei Buchstaben ohne vorangestelltes Typbyte. `PBA` steht beim Build `01.03.0008` für die PBAP-Variante mit Telefonbuchzugriff. `BT VERSION DSP` bezieht sich dabei auf den Audioprozessor im BM83. Die Einstellung für den BMW-Verstärker liefert `GET DSP`.

### Optionaler MBA-Test mit dem iPad

**Nur am Prüfstand verbinden und beobachten.** Starte in der App kein Update, ändere keine Einstellungen und öffne keinen OTA- oder DFU-Vorgang. Der PIC24 erkennt beim Test eine bestimmte Statusanfrage, führt über BLE aber keine App-Befehle aus. Eine Verbindung kann daher bestehen, während die App noch auf Daten wartet. Die vom BM83 selbst angebotenen Dienste liegen außerhalb dieser Prüfung.

1. Trenne nRF Connect und andere BLE-Clients. Sende `BT BLE OFF`, warte eine Sekunde und prüfe mit `BT BLE STAT`, ob `Standby (00)` erscheint.
2. Sende für den **Verbindungstest direkt** `BT BLE MBA CONNECT`. Warte nach `OK` auf `BM83 MBA: CONNECT - Advertising (01), BlueBus` oder schon auf `Connected (03)`. Für die reine Gerätesuche kannst du stattdessen `BT BLE MBA ON` verwenden. Bei `FEDA scan only` nimmt das Modul keine Verbindung an. Beende einen laufenden Test vor dem Wechsel mit `BT BLE MBA OFF` und warte auf `BM83 MBA: OFF`.
3. Öffne Microchip Bluetooth Audio auf dem iPad, aktualisiere die Suche und tippe im Verbindungstest auf **BlueBus**. Beide Testmodi senden diesen Namen in der Scan-Antwort. Falls die App noch den alten Namen zeigt, prüfe die aktuellen Werbedaten mit einem zweiten Gerät in nRF Connect unter **RAW**. Die Kennung beginnt mit `14 16 DA FE 10`, der Namenseintrag mit `08 09 42 6C 75 65 42 75 73`.
4. Beobachte PuTTY und sende `BT BLE MBA STAT`. Die Meldungen sind auch ohne Debug-Protokoll lesbar.
5. Beende den Test mit `BT BLE MBA OFF`. Warte auf **`BM83 MBA: OFF`**. Danach ist BLE aus. Für den normalen Test `e39` → `Hallo E39` starte `BT BLE CONN` und aktiviere die TX-Benachrichtigungen in nRF Connect.

| PuTTY-Meldung | Bedeutung |
|---|---|
| `Advertising (01)` | Das Modul meldet aktiven Werbebetrieb. |
| `Connected (03)` | Eine BLE-Verbindung besteht. |
| `Transparent UART=active` | Der BM83 meldet den seriellen BLE-Dienst als aktiv. |
| `Read Link Status received` oder `link query=seen` | Der PIC24 hat die zur iOS-Beispiel-App passende Statusanfrage empfangen. Eine andere App-Version kann andere Anfragen senden. |
| `Disconnected - restarting advertising` | Der Client hat die Verbindung verloren oder getrennt. Das Modul wird im Verbindungstest erneut sichtbar. |

Auch `BT BLE OFF`, die Stoppfunktion am MID oder eine empfangene Meldung „Zündung aus“ beenden den Test. Im Verbindungsmodus fordert CLI4 eine Trennung ausschließlich für BLE an. Die Firmware prüft den Standby-Zustand und stellt das bekannte Profil mit Flags `1A`, dem Namen `BLE_BM83SDK` und dem normalen Werbetyp wieder her. Eigene abweichende Werbedaten kann sie nicht auslesen und rekonstruieren. Der Name für Bluetooth Classic bleibt unverändert.

CLI4 sendet Werbestopp und BLE-Trennung nacheinander. Wenn die Bestätigung des ersten Befehls ausbleibt, erscheint `stop ACK missing - checking standby`. Warte noch auf die neue Statusabfrage und die Meldung `BM83 MBA: OFF`. Bei `rejected` oder `timeout` gibt die Konsole den betroffenen Schritt aus. Bei `restore unconfirmed` bleibt der normale BLE-Start gesperrt. Trenne die App und wiederhole `BT BLE MBA OFF`. Falls die Meldung bleibt, trenne am Prüfstand nach Abschluss aller USB-Vorgänge sämtliche Stromquellen kurz und starte neu.

Der Test verwendet Servicedaten mit der Kennung `FEDA` und Kategorie 1. Die Felder für die Classic-Adresse, Lautsprechergruppe und Steuerfunktionen bleiben null. CLI2 wurde mit dem Namen `BLE_BM83SDK` auf dem iPad gefunden. Mit CLI3 öffnete sich auf dem iPad die Geräteseite. Die einzelnen App-Funktionen und Updates sind damit noch nicht bestätigt. Die Frage nach der leeren Android-GATT-Liste bleibt offen.

Grundlage sind [Microchips PIC32-Beispiel für MSPK2 1.3](https://ww1.microchip.com/downloads/aemDocuments/documents/WSG/ProductDocuments/SoftwareLibraries/Firmware/IS2083_Turnkey_1.2.0.zip) mit `BLE_SetAdvData` und der [iOS-Quellcode der MBA-App 1.6.4](https://ww1.microchip.com/downloads/aemDocuments/documents/WSG/ProductDocuments/SoftwareLibraries/Firmware/IS2083-Turnkey-Software-and-Tools-v1.3.1.zip) mit `CBController.m`, `BLEAdapter.swift` und `MyPeripheral.m` (Methode `sendReadLinkStatus`).

## Im stehenden E39

### Wenn FM und BlueBus stumm bleiben

Sende **vor dem ersten Quellenwechsel oder Neustart** in PuTTY `GET AUDIO` und dann `BT STATUS`. Notiere die Quelle und wiederhole beide Abfragen bei funktionierendem Ton mit derselben Quelle. Vergleiche insbesondere diese Werte.

* `Ignition`, `CDC`, `radio seen` und `DSP seen` zeigen den bekannten Zündungszustand, die CD-Wechslerfunktion und die vom BlueBus erkannten Geräte.
* `Call` und `SCO` zeigen Gesprächsstatus und Sprachkanal. Bei `Call=idle`, `SCO=closed` und gleichzeitig `TEL_MUTE=1` ist der Stumm-Ausgang besonders interessant.
* `TEL_ON`, `TEL_MUTE`, `TEL_AMP` und bei Hardwareversion 2 `S/PDIF` geben die Ausgangszustände des PIC24 wieder. Die tatsächliche Spannung am Telefonadapter und der Ton am Verstärker lassen sich daraus allein nicht bestimmen.
* `BM83 last codec` ist die letzte Meldung zur Abtastrate und zum Modus. Sie kann von einer früheren Wiedergabe stammen. `no report` bedeutet, dass seit dem Start noch keine solche Meldung vorliegt.

### Audio mit PuTTY neu synchronisieren

**Stelle das Auto sicher ab und drehe die Lautstärke herunter.** Der Ton kann sofort zurückkehren. Lass die betroffene Quelle gewählt, auch bei FM. Das USB-Kabel am Schreibtisch genügt für den MBA-Test. Für die Audiofunktion braucht der BlueBus den Fahrzeugbus und eine gemeldete Radio- oder Zündstellung (KLR oder KL15).

1. Sichere die Ausgabe von `GET AUDIO` und `BT STATUS` wie oben beschrieben.
2. Sende `AUDIO SYNC`. Die Rückfrage allein ändert noch nichts.
3. Sende innerhalb von **zehn Sekunden** in derselben Konsole `AUDIO SYNC OK`. Zum Abbrechen dient `AUDIO SYNC CANCEL`. Ein anderer Befehl dazwischen verwirft die Anfrage ebenfalls.
4. Warte auf `Audio sync requested`, prüfe den Ton und sende erneut `GET AUDIO`. Vergleiche insbesondere `TEL_MUTE` und `TEL_AMP`. Prüfe danach die andere Quelle.

Bei `Phone busy` ist ein Anruf, ein Sprachkanal oder die Sprachsteuerung aktiv. Bei `Stop car first` hat das Kombiinstrument zuletzt Bewegung gemeldet. `Not ready` erscheint beispielsweise bei ausgeschalteter Zündung oder während des Anlassens. Die Prüfungen basieren auf dem zuletzt empfangenen Status und ersetzen das sichere Abstellen des Fahrzeugs nicht. Bei `No pending audio sync` ist eine neue Anfrage erforderlich. Die Freigabe am MID und die in PuTTY gelten jeweils nur für die dort gestellte Frage.

**Sync** löst die vom BlueBus angeforderte Telefonstummschaltung, meldet den CD-Wechsler erneut an und fragt Radio und DSP ab. Nur bei laufender CD-Wechsler-Wiedergabe und erkanntem DSP setzt die Firmware den konfigurierten digitalen oder analogen Eingang erneut. Bei `Default` wählt das Radio. Radio und Verstärker bleiben eingeschaltet. Die Meldung bestätigt den Auftrag und erlaubt keine Aussage darüber, ob Ton am Lautsprecher ankommt.

Am MID erreichst du dieselbe Funktion über **BlueBus → Settings → Sync → OK**. Die Taste ist beim Blättern durch die Einstellungen sichtbar. Beende vorher die Bearbeitung eines Werts.

### Schlüssel vergleichen

Entriegle mit der Fernbedienung, schalte die Zündung im Stand ein und sende `GET KEY`. Wiederhole den Versuch mit einem zweiten Schlüssel und vergleiche die Zeilen über mehrere Durchgänge. Ein Motorstart ist dafür nicht nötig.

* `GM last unlock` zeigt die letzte empfangene Funkentriegelung. Der mögliche Speicherplatz 0–3 wird aus Bit 1 und 2 des Rohwerts abgeleitet. Prüfe die Zuordnung für dein Fahrzeug.
* `EWS last report` zeigt die letzte empfangene Statusmeldung der Wegfahrsperre. Der dort gemeldete Schlüsselplatz kann von der Funkfernbedienung abweichen.
* `at … ms` zählt ab BlueBus-Start. Prüfe, ob die Meldung zum aktuellen Versuch gehört. `not seen` bedeutet, dass der BlueBus noch keine passende Meldung empfangen hat. `no key` bezeichnet eine empfangene Meldung ohne Schlüssel.

Die Konsole verwendet nur bereits empfangene I-Bus-Meldungen. Die beiden Beobachtungen bleiben im Arbeitsspeicher und verfallen beim Neustart. Sie dienen zum Vergleichen. Eine Personenzuordnung oder Sprachbegrüßung ist nicht enthalten.

## Tests und Build

Die Tests unter Linux verwenden GCC mit AddressSanitizer und UndefinedBehaviorSanitizer sowie simulierte UART- und I-Bus-Nachrichten. Für den Firmware-Build werden Microchip XC16 2.10 und PIC24F-GA-GB_DFP 1.9.336 benötigt. Setze `XC16_DFP` auf das Unterverzeichnis `xc16` des Pakets. Führe die Befehle im Stammverzeichnis des CLI4-Commits aus.

```sh
bash tests/cli/run.sh
bash utility/build_application.sh
cmp firmware/application/build/xc16/bluebus.hex releases/firmware/bluebus_1_4_43_e39_cli4.hex
```
