# BlueBus im E39 – USB-Diagnose mit CLI1

**1.4.43 E39 CLI1** erweitert die USB-Konsole der BlueBus-Anwendung auf dem PIC24. Die BM83-Firmware, die Modulkonfiguration und der USB-Bootloader bleiben unverändert. Die vier bisherigen [BLE-Testanfragen](e39-ble.md) bleiben verfügbar. Über BLE meldet `VERSION` jetzt `1.4.43 E39 CLI1`. Die neuen Diagnosebefehle bedienst du in PuTTY über USB.

## Installation über USB

1. Notiere deine Einstellungen und halte die bisherige [BLE1-Datei](../releases/firmware/bluebus_1_4_43_e39_ble1.hex) für eine Rückkehr bereit. Lade [bluebus_1_4_43_e39_cli1.hex](../releases/firmware/bluebus_1_4_43_e39_cli1.hex) mit **Download raw file** herunter.
2. Schließe PuTTY. Öffne am PC in Chrome oder Edge das [BlueBus Firmware Tool](https://www.bluebus.dev/firmware). Wähle **Connect Device → Local File**, prüfe den Dateinamen mit `_cli1.hex` und starte **Flash Firmware**. Halte USB und Stromversorgung bis zum Abschluss verbunden.
3. Trenne die Verbindung im Firmware Tool. Öffne PuTTY und sende `VERSION`. Prüfe beide Angaben, `BlueBus Firmware: 1.4.43` und `Build: E39 CLI1`.

SHA-256 der CLI1-Datei
`8db171f856595d63af08cfd633b9eb8a78f0fd4fa3ca68b16b60c0d4d5aca6e6`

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
| `BT VERSION IC` | Chipkennung sowie ROM-, Segment-, Tabellen- und DSP-Angaben |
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

Die Tests unter Linux verwenden GCC mit AddressSanitizer und UndefinedBehaviorSanitizer sowie simulierte UART- und I-Bus-Nachrichten. Für den Firmware-Build werden Microchip XC16 2.10 und PIC24F-GA-GB_DFP 1.9.336 benötigt. Setze `XC16_DFP` auf das Unterverzeichnis `xc16` des Pakets. Führe die Befehle im Stammverzeichnis des CLI1-Commits aus.

```sh
bash tests/cli/run.sh
bash utility/build_application.sh
cmp firmware/application/build/xc16/bluebus.hex releases/firmware/bluebus_1_4_43_e39_cli1.hex
```
