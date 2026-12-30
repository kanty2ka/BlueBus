# E39 CLI5 VOICE2 – Testton und Sprachansage über USB

[VOICE2 für den PIC24 herunterladen](../releases/firmware/bluebus_1_4_43_e39_cli5_voice2.hex) und **Download raw file** wählen. Die drei Tests vergleichen einen kurzen Ton und zwei Wege zur Ansage „Connected“. Die Lautsprecherausgabe muss noch im Fahrzeug geprüft werden.

## Test im geparkten Fahrzeug

1. Prüfe mit `BT VERSION UART`, ob der BM83 `02.06` meldet. Auf diese Protokollversion beziehen sich die Tests. Die Firmware fragt die Version nicht automatisch ab.
2. Schließe PuTTY. Installiere wie bei [CLI5](e39-mid.md) die Datei mit der Endung `_cli5_voice2.hex` über **Connect Device → Local File → Flash Firmware** im [BlueBus Firmware Tool](https://www.bluebus.dev/firmware). Halte Strom und USB stabil. Für den Rückweg stehen [CLI5](../releases/firmware/bluebus_1_4_43_e39_cli5.hex) und [VOICE1](../releases/firmware/bluebus_1_4_43_e39_cli5_voice1.hex) bereit.
3. Trenne die Verbindung im Firmware Tool. Öffne PuTTY mit 115200 Baud, 8N1, ohne Flusssteuerung. Verlasse das Menü mit **Q**. `VERSION` zeigt über USB `Build: E39 CLI5 VOICE2`. MID und BLE zeigen weiterhin `E39 CLI5`.
4. Wähle BlueBus als CD-Wechsler und lass Musik **leise** laufen. Warte, bis die Verbindung stabil ist. Notiere `GET AUDIO` vor dem ersten Test. Das BT-Debuglog kann ausgeschaltet bleiben.
5. Gib die Befehle einzeln ein. Warte jeweils **drei Sekunden bis zur Zeile `done`**. Notiere für jeden Versuch, ob Ton oder Sprache hörbar war und ob die Musik unverändert weiterlief, leiser wurde oder aussetzte. Sichere die Zeilen mit `BM83 TONE` oder `BM83 VOICE` und danach `GET AUDIO`.

| Reihenfolge | USB-Befehl | Anforderung an den BM83 | Vollständiger UART-Rahmen |
|---|---|---|---|
| 1 | `BT TONE TEST` | 1 kHz für 100 ms | `AA 00 03 13 02 03 E5` |
| 2 | `BT VOICE DIRECT` | Gespeicherter Eintrag `VP_CONNECTED` | `AA 00 03 13 02 85 63` |
| 3 | `BT VOICE TEST` | Quellenauswahl „Connected“ wie bei VOICE1 | `AA 00 03 33 01 07 C2` |

Jeder gültige USB-Befehl sendet genau eine Anfrage. Es gibt keine automatische Wiederholung und keine Auslösung über Schlüssel, Zündung, MID oder BLE. Während des Testfensters werden weitere Testbefehle verworfen. Auch Anruf, offener Sprachkanal (SCO), Sprachsteuerung, gemeldete Fahrt und betätigter Anlasser sperren die Auslösung.

## Die Ausgabe einordnen

| Beobachtung | Bedeutung |
|---|---|
| `sent` | Der PIC24 hat die Anfrage gesendet. |
| `ACK 0x33 = 0x00 (OK)` | Der BM83 hat die Quellenauswahl angenommen. Die Hörprobe bleibt entscheidend. |
| `ACK 0x13 = 0x00 (OK) [opcode only]` | Der BM83 quittiert nur die Befehlsnummer. Auch Bluetooth-Verbindungssteuerung verwendet 0x13. Bei `[multiple ACKs]` oder einem Verbindungswechsel den Test später manuell wiederholen. |
| `ACK 0x13 = 0x03 (invalid parameter)` | Der BM83 meldet einen Parameterfehler. `timeout` bedeutet, dass die passende Quittung im Testfenster fehlte. |
| `status 0x2A = 0x01 (Ready)` | Optionale TTS-Meldung ohne Befehlsnummer. Sie bestätigt keine hörbare Wiedergabe. |
| `0x2D 8 kHz (rate=00 mode=07) S/PDIF=reset` | Der BM83 meldet den Tonmodus. Der PIC24 hält den digitalen Ausgang im Reset. |
| `0x2D 44.1 kHz (rate=06 mode=04) S/PDIF=enabled` | Der BM83 meldet A2DP und der PIC24 gibt den Ausgang frei. |
| `done (no 0x2D)` | Während der drei Sekunden wurde keine neue Codec-Meldung verarbeitet. `GET AUDIO` zeigt weiterhin die zuletzt gemeldeten Werte. |

Modus `07` steht für Ton, `08` für Sprachansage und `04` für A2DP. Der [bestehende E39-Handler](../firmware/application/handler/handler_bt.c#L817-L832) setzt den S/PDIF-Sender bei eingeschalteter Zündung und gemeldeten Raten ungleich 44,1 kHz zurück. Die CLI liest den Steuerausgang nach diesem Handler aus. Sie misst kein Signal am Koaxkabel. Ein kurzer Wechsel kann bei zwei einzelnen `GET AUDIO`-Abfragen unbemerkt bleiben.

Ein hörbarer Testton bei stummer Ansage grenzt die Suche auf Unterschiede zwischen Ton und Sprache ein. Bleiben beide stumm, reichen die ACKs allein für eine Aussage über die gespeicherten Sprachdaten oder die Ursache im Audioweg nicht aus.

## Protokoll und Umfang

Grundlage ist Microchips [IS2083 Turnkey v1.1.0](https://ww1.microchip.com/downloads/aemDocuments/documents/WSG/ProductDocuments/SoftwareTools/IS2083_Turnkey_v1.1.0.zip), Datei `Document/AudioUARTCommandSet_v2.06.pdf`.

* Abschnitt 5.1.17, S. 33–35 definiert die Tonfunktion 0x13 mit Typ 0x02, den Testton 0x03 und den gespeicherten Spracheintrag 0x85.
* Abschnitt 5.1.45, S. 66–67 beschreibt bei 0x33 die Quellenauswahl 0x01 mit „Connected“ 0x07. Die Sprache bleibt unverändert. Die [Ausgaben 2.09 und 2.10](https://ww1.microchip.com/downloads/aemDocuments/documents/WSG/ProductDocuments/SoftwareLibraries/Firmware/IS2083-Turnkey-Software-and-Tools-v1.3.1.zip) führen 0x33 auf S. 17 als reserviert.
* Abschnitt 7.1, S. 161 beschreibt das ACK mit Befehlsnummer und Status. Abschnitte 7.37 und 7.38, S. 192–193 beschreiben die Ereignisse 0x2A und 0x2D. Die Befehlstabelle ordnet 0x2A dem TTS-Befehl 0x20 zu. Für die drei Tests ist diese Meldung nicht zugesichert.

Die Änderungen an der PIC24-Anwendung beschränken sich auf die USB-CLI. Sie verwenden die vorhandenen BM83-Funktionen. Die Tests schreiben weder TEL_MUTE noch TEL_ON, verändern keine DSP-Einstellung und senden keine Wiedergabe-, Lautstärke- oder I-Bus-Befehle. MID, EEPROM, Bootloader und BM83-Firmware bleiben unverändert.

## Prüfergebnisse

* Zwei Builds mit XC16 2.10 und PIC24F-GA-GB_DFP 1.9.336 für den PIC24FJ1024GA606 ergaben bytegleiche HEX-Dateien. Der Linker meldete 227.226 Byte Programmspeicher und 12.920 Byte Datenspeicher.
* Der lokale Test mit dem HEX-Parser des Web-Updaters prüfte die Prüfsummen, 927 Programmierblöcke ab 0x1800, den Einstieg bei 0x2000 und alle 128 Vektorplätze gegen die Linker-Map. Die Konfigurationsbytes stimmen mit BlueBus 1.4.43 überein.
* Die UART-Simulation mit AddressSanitizer und UndefinedBehaviorSanitizer prüfte die drei vollständigen Rahmen, die Sperren, fehlende, mehrfache, fehlerhafte und verspätete Antworten sowie den Timerüberlauf. Die Tests für USB-Menü, MID, BC-Anzeige, BLE und BC127 bestanden. Alle drei Befehle blieben über BLE wirkungslos.
* Der Test mit dem originalen E39-Handler bestätigte den simulierten Wechsel von 44,1 kHz über 8 kHz zurück zu 44,1 kHz. Eine simulierte Sprachmeldung mit 44,1 kHz ließ S/PDIF freigegeben. Die Testbefehle selbst veränderten weder die Telefonausgänge noch den DSP-Eingang oder den EEPROM-Schreibzähler. Diese Messungen stammen aus der Simulation.

### Build und lokale Tests wiederholen

Mit XC16 im Suchpfad und `XC16_DFP` auf dem Unterordner `xc16` des Gerätepakets im Projektverzeichnis ausführen.

```sh
bash tests/cli/run.sh
cc -std=c11 -Wall -Wextra -Werror -Itests/ble -Ifirmware/application/lib \
  tests/ble/test.c firmware/application/lib/bt/bt_bm83_ble.c -o /tmp/bluebus-voice2-ble
/tmp/bluebus-voice2-ble
bash utility/build_application.sh
cmp firmware/application/build/xc16/bluebus.hex releases/firmware/bluebus_1_4_43_e39_cli5_voice2.hex
```

SHA-256 der VOICE2-Datei

```text
5f7e20854c4615ccc767cedeab38b67ca1bf16469fef4505dd94786643c6a67d
```
