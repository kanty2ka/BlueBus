# BlueBus im E39 – USB-Diagnose mit CLI2

**1.4.43 E39 CLI2** korrigiert die Versionsanzeige bei BM83-Modulen mit UART 2.06 und ergänzt einen freiwilligen Test für die Gerätesuche der iPad-App Microchip Bluetooth Audio (MBA). Das Update betrifft die BlueBus-Anwendung auf dem PIC24. Die BM83-Firmware, die gespeicherte Modulkonfiguration und der USB-Bootloader bleiben unverändert.

Im normalen BLE-Modus bleiben die vier [Testanfragen](e39-ble.md) verfügbar. Über BLE meldet `VERSION` jetzt `1.4.43 E39 CLI2`. Den MBA-Test startest du ausschließlich in PuTTY über USB.

## Installation über USB

1. Notiere deine Einstellungen und halte die [bisherige CLI1-Datei](../releases/firmware/bluebus_1_4_43_e39_cli1.hex) für eine Rückkehr bereit. Lade [bluebus_1_4_43_e39_cli2.hex](../releases/firmware/bluebus_1_4_43_e39_cli2.hex) mit **Download raw file** herunter.
2. Schließe PuTTY. Öffne am PC in Chrome oder Edge das [BlueBus Firmware Tool](https://www.bluebus.dev/firmware). Wähle **Connect Device → Local File**, prüfe den Dateinamen mit `_cli2.hex` und starte **Flash Firmware**. Halte USB und Stromversorgung bis zum Abschluss verbunden. Die HEX-Datei ist ausschließlich für dieses USB-Verfahren bestimmt.
3. Trenne die Verbindung im Firmware Tool. Öffne PuTTY und sende `VERSION`. Prüfe beide Angaben, `BlueBus Firmware: 1.4.43` und `Build: E39 CLI2`.

SHA-256 der CLI2-Datei
`318117326cf02129aab740dc1a986219b254199f0780f82868ae759805c001db`

## Am Schreibtisch

Bei eingeschaltetem BlueBus mit BM83 reicht die USB-Konsole. Du brauchst weder den BMW noch eine Bluetooth-Kopplung oder ein eingeschaltetes Debug-Protokoll. Sende die Befehle einzeln und warte jeweils die Antwort ab. Groß- und Kleinschreibung sind gleichwertig.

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

Bei MSPK2 1.3 kann die IC-Antwort 22 Datenbytes enthalten. CLI2 zeigt die lesbare Kennung `BM83_MSPK20` und dahinter die übrigen acht Bytes als `raw`. Eine Zuordnung der zusätzlichen Bytes zu ROM- oder DSP-Feldern ist für dieses Format ungesichert. Das dokumentierte Format mit 21 Datenbytes funktioniert weiterhin.

Als Projektkennung akzeptiert CLI2 bei laufender Projektabfrage auch drei Buchstaben ohne vorangestelltes Typbyte. `PBA` steht beim Build `01.03.0008` für die PBAP-Variante mit Telefonbuchzugriff. `BT VERSION DSP` bezieht sich dabei auf den Audioprozessor im BM83. Die Einstellung für den BMW-Verstärker liefert `GET DSP`.

### Optionaler MBA-Test mit dem iPad

**Ziel ist ein Eintrag in der Geräteliste.** Der Test fordert einen BLE-Modus an, in dem das Modul auf Scans antwortet und keine Verbindung annimmt. Die regulären BLE-Anfragen pausieren. Es gibt keine Freigabe für Firmwareupdates, DSP-Einstellungen oder das Weiterleiten von App-Befehlen.

1. Trenne nRF Connect und andere BLE-Clients. Sende `BT BLE OFF`, warte eine Sekunde und prüfe mit `BT BLE STAT`, ob `Standby (00)` erscheint. Direkt nach einem Neustart ist der MBA-Test aus.
2. Sende `BT BLE MBA ON`. Warte nach `OK` auf **`BM83 MBA: ON - Advertising (01), FEDA scan only`**. Das bedeutet, dass der BM83 die Befehle angenommen hat und den Werbebetrieb meldet. `BT BLE MBA STAT` fragt den Zustand erneut ab.
3. Öffne Microchip Bluetooth Audio auf dem iPad, erlaube der App Bluetooth und aktualisiere die Suche. Achte auf `BLE_BM83SDK`. Die Anzeige in der Liste genügt. Starte kein Update.
4. Falls der Eintrag fehlt, prüfe parallel im Android-Scanner von nRF Connect bei **RAW** den Abschnitt mit `14 16 DA FE 10`. Du kannst dazu ohne Verbindung scannen. Fehlt der Abschnitt, protokolliere beim nächsten Versuch mit `SET LOG BT ON` die Antworten auf `BT BLE MBA ON`. Schalte das Protokoll anschließend wieder aus, sofern es zuvor aus war. Teile keine Geräteadressen oder Telefondaten.
5. Sende `BT BLE MBA OFF` und warte auf **`BM83 MBA: OFF`**. Der Test endet auch über `BT BLE OFF`, die Stoppfunktion am MID oder eine empfangene Meldung „Zündung aus“. BLE bleibt danach aus. Für das normale `e39` → `Hallo E39` starte es mit `BT BLE CONN` erneut und aktiviere die TX-Benachrichtigungen in nRF Connect.

Bei `rejected` oder `timeout` gibt die Konsole den betroffenen Schritt aus. Bei `restore unconfirmed` bleibt der normale BLE-Start gesperrt. Wiederhole `BT BLE MBA OFF`. Falls die Meldung bleibt, trenne am Prüfstand nach Abschluss aller USB-Vorgänge sämtliche Stromquellen kurz und starte neu.

Der Test überträgt Servicedaten mit der Kennung `FEDA` und Kategorie 1. Die Felder für die Classic-Adresse, Lautsprechergruppe und Steuerfunktionen bleiben null. Für die Rückkehr verwendet CLI2 das bekannte E39-Profil mit Flags `1A` und dem Namen `BLE_BM83SDK` in der Scan-Antwort. Abweichende eigene Werbedaten kann CLI2 nicht auslesen und rekonstruieren. Die App-Erkennung und das Verhalten des realen BM83 müssen noch am Gerät überprüft werden.

Grundlage sind [Microchips PIC32-Beispiel für MSPK2 1.3](https://ww1.microchip.com/downloads/aemDocuments/documents/WSG/ProductDocuments/SoftwareLibraries/Firmware/IS2083_Turnkey_1.2.0.zip) mit `BLE_SetAdvData` und der [iOS-Quellcode der MBA-App 1.6.4](https://ww1.microchip.com/downloads/aemDocuments/documents/WSG/ProductDocuments/SoftwareLibraries/Firmware/IS2083-Turnkey-Software-and-Tools-v1.3.1.zip) mit `CBController.m` und `BLEAdapter.swift`. Der Test verändert die BLE-Werbedaten. Die separate Frage nach der leeren Android-GATT-Liste bleibt offen.

## Im stehenden E39

### Wenn FM und BlueBus stumm bleiben

Sende **vor dem ersten Quellenwechsel oder Neustart** in PuTTY `GET AUDIO` und dann `BT STATUS`. Notiere die Quelle und wiederhole beide Abfragen bei funktionierendem Ton mit derselben Quelle. Vergleiche insbesondere diese Werte.

* `Ignition`, `CDC`, `radio seen` und `DSP seen` zeigen den bekannten Zündungszustand, die CD-Wechslerfunktion und die vom BlueBus erkannten Geräte.
* `Call` und `SCO` zeigen Gesprächsstatus und Sprachkanal. Bei `Call=idle`, `SCO=closed` und gleichzeitig `TEL_MUTE=1` ist der Stumm-Ausgang besonders interessant.
* `TEL_ON`, `TEL_MUTE`, `TEL_AMP` und bei Hardwareversion 2 `S/PDIF` geben die Ausgangszustände des PIC24 wieder. Die tatsächliche Spannung am Telefonadapter und der Ton am Verstärker lassen sich daraus allein nicht bestimmen.
* `BM83 last codec` ist die letzte Meldung zur Abtastrate und zum Modus. Sie kann von einer früheren Wiedergabe stammen. `no report` bedeutet, dass seit dem Start noch keine solche Meldung vorliegt.

### Schlüssel vergleichen

Entriegle mit der Fernbedienung, schalte die Zündung im Stand ein und sende `GET KEY`. Wiederhole den Versuch mit einem zweiten Schlüssel und vergleiche die Zeilen über mehrere Durchgänge. Ein Motorstart ist dafür nicht nötig.

* `GM last unlock` zeigt die letzte empfangene Funkentriegelung. Der mögliche Speicherplatz 0–3 wird aus Bit 1 und 2 des Rohwerts abgeleitet. Prüfe die Zuordnung für dein Fahrzeug.
* `EWS last report` zeigt die letzte empfangene Statusmeldung der Wegfahrsperre. Der dort gemeldete Schlüsselplatz kann von der Funkfernbedienung abweichen.
* `at … ms` zählt ab BlueBus-Start. Prüfe, ob die Meldung zum aktuellen Versuch gehört. `not seen` bedeutet, dass der BlueBus noch keine passende Meldung empfangen hat. `no key` bezeichnet eine empfangene Meldung ohne Schlüssel.

Die Konsole verwendet nur bereits empfangene I-Bus-Meldungen. Die beiden Beobachtungen bleiben im Arbeitsspeicher und verfallen beim Neustart. Sie dienen zum Vergleichen. Eine Personenzuordnung oder Sprachbegrüßung ist nicht enthalten.

## Tests und Build

Die Tests unter Linux verwenden GCC mit AddressSanitizer und UndefinedBehaviorSanitizer sowie simulierte UART- und I-Bus-Nachrichten. Für den Firmware-Build werden Microchip XC16 2.10 und PIC24F-GA-GB_DFP 1.9.336 benötigt. Setze `XC16_DFP` auf das Unterverzeichnis `xc16` des Pakets. Führe die Befehle im Stammverzeichnis des CLI2-Commits aus.

```sh
bash tests/cli/run.sh
bash utility/build_application.sh
cmp firmware/application/build/xc16/bluebus.hex releases/firmware/bluebus_1_4_43_e39_cli2.hex
```
