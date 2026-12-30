# E39 CLI5 VOICE1 – Sprachtest über USB

**Ziel** ist eine hörbare Ansage aus den Fahrzeuglautsprechern. Der Test fordert im BM83 einmal den gespeicherten Prompt „Connected“ in der eingestellten Sprache an. Der Hörtest im Fahrzeug steht noch aus.

## Test im geparkten E39

1. Prüfe mit `BT VERSION UART` die Ausgabe `BM83 UART: 02.06`. Für diese Version ist der Befehl dokumentiert. Die Firmware fragt die Version nicht automatisch ab.
2. Lade die [VOICE1-Datei](../releases/firmware/bluebus_1_4_43_e39_cli5_voice1.hex) über **Download raw file** herunter. Verwende wie bei [CLI5](e39-mid.md) das [BlueBus Firmware Tool](https://www.bluebus.dev/firmware) mit **Local File** und stabiler Stromversorgung. Für den Rückweg steht die [ursprüngliche CLI5-Datei](../releases/firmware/bluebus_1_4_43_e39_cli5.hex) bereit.
3. Öffne PuTTY mit 115200 Baud, 8N1, ohne Flusssteuerung. Verlasse das Menü mit **Q**. Bei `VERSION` muss über USB `Build: E39 CLI5 VOICE1` erscheinen. MID und BLE zeigen weiterhin `E39 CLI5`.
4. Wähle BlueBus als CD-Wechsler und prüfe mit leiser Musik, dass der Audioweg funktioniert. Lass die Lautstärke niedrig. Gib `BT VOICE TEST` ein und warte drei Sekunden. Das BT-Debuglog kann ausgeschaltet bleiben.
5. Notiere, ob die Ansage hörbar war, und sichere die Zeilen mit `BM83 VOICE`. Bei Stille kannst du den Versuch mit pausierter Musik wiederholen und `GET AUDIO` festhalten. Es gibt keinen automatischen zweiten Versuch.

Nur der vollständige USB-Befehl startet den Test. Während einer laufenden Anfrage, bei Anruf, offener Sprachverbindung (SCO), Sprachsteuerung, gemeldeter Fahrt oder betätigtem Anlasser wird er abgewiesen. Es gibt keine Auslösung über Schlüssel, Zündung, MID oder BLE.

## Ausgaben verstehen

| Beispiel aus der Simulation | Bedeutung |
|---|---|
| `BM83 VOICE: sent 33 01 07 (Connected)` | Der PIC24 hat den Befehl gesendet. |
| `BM83 VOICE: ACK 0x33 = 0x00 (OK)` | Der BM83 hat den Befehl angenommen. Ob Ton ankam, lässt sich nur durch Hören feststellen. |
| `BM83 VOICE: ACK 0x33 = 0x03 (invalid parameter)` | Der BM83 hat die Parameter abgelehnt. Alle ACK-Statuswerte werden mit ihrem Zahlenwert ausgegeben. |
| `BM83 VOICE: status 0x2A = 0x01 (Ready), reserved=0x00` | Optionaler TTS-Status. „Ready“ enthält keine Aussage zur Wiedergabe. |
| `BM83 VOICE: no 0x2A (optional)` | ACK erfolgreich, innerhalb von drei Sekunden kein gültiger Status beobachtet. Das ist bei diesem Befehl möglich. |
| `BM83 VOICE: ACK 0x33 timeout` | Innerhalb von drei Sekunden fehlte ein gültiges ACK für diesen Befehl. |

## Protokoll und Umfang

Quelle ist Microchips [IS2083 Turnkey v1.1.0](https://ww1.microchip.com/downloads/aemDocuments/documents/WSG/ProductDocuments/SoftwareTools/IS2083_Turnkey_v1.1.0.zip), Datei `Document/AudioUARTCommandSet_v2.06.pdf`.

* Abschnitt 5.1.45, S. 66–67 definiert `Voice_Prompt_Ind_Cmd` (0x33), Quellenauswahl (0x01) und „Connected“ (0x07). Der vollständige UART-Rahmen lautet `AA 00 03 33 01 07 C2`. Es wird keine Sprache umgestellt.
* Abschnitt 7.1, S. 161 definiert das Command-ACK (Event 0x00) mit Befehlsnummer und Status. Die CLI ordnet nur ein ACK für 0x33 dem Test zu.
* Abschnitt 7.37, S. 192 beschreibt 0x2A mit einem Statusbyte und einem reservierten Byte. Nur 0x01 bedeutet „Ready“. Die Befehlstabelle ordnet 0x2A dem TTS-Befehl 0x20 zu. Für 0x33 ist kein solches Antwortereignis zugesichert. Da 0x2A keine Befehlsnummer trägt, protokolliert die CLI die erste gültige Meldung im Testfenster nur als Beobachtung.
* Die [Protokollausgaben 2.09 und 2.10](https://ww1.microchip.com/downloads/aemDocuments/documents/WSG/ProductDocuments/SoftwareLibraries/Firmware/IS2083-Turnkey-Software-and-Tools-v1.3.1.zip) führen 0x33 auf S. 17 als reserviert. Die Empfehlung gilt für UART 2.06.

Die Änderungen betreffen die PIC24-Anwendung. Sie verwendet den bestehenden BM83-Sendeweg, die Prüfsummenprüfung und die reguläre Ereignisbestätigung. Der Test wechselt weder Audioquelle noch DSP-Eingang und sendet keine Wiedergabe- oder Lautstärkebefehle. TEL_MUTE, TEL_ON, MID, EEPROM, Bootloader und BM83-Firmware bleiben unverändert.

## Prüfergebnisse

* Zwei Builds mit XC16 2.10 und PIC24F-GA-GB_DFP 1.9.336 für den PIC24FJ1024GA606 ergaben identische HEX-Dateien. Der Linker meldete 226.272 Byte Programmspeicher und 12.914 Byte Datenspeicher.
* Der lokale Test mit dem HEX-Parser des Web-Updaters prüfte die Prüfsummen, 923 Programmierblöcke ab 0x1800, den Einstieg bei 0x2000 und alle 128 Vektorplätze gegen die Linker-Map. Die Konfigurationsbytes stimmen mit BlueBus 1.4.43 überein.
* Die UART-Simulation mit AddressSanitizer und UndefinedBehaviorSanitizer bestand. Geprüft wurden exakte Sendebytes, ACK und Status in beiden Reihenfolgen, Ablehnung, unvollständige und fehlerhafte Antworten, ausbleibende Meldungen, Zeitüberlauf, parallele Versionsabfrage und Sperren. Die simulierten Telefonausgänge, S/PDIF, Wiedergabe, DSP-Einstellung und EEPROM-Schreibzahl blieben beim Sprachtest unverändert. Kein I-Bus-Auftrag wurde eingereiht.
* Die bestehenden Tests für USB-Menü, MID, BC-Anzeige, BLE und BC127 bestanden. BLE verwirft `BT VOICE TEST`. Ein Lautsprecher oder BM83 war an der Simulation nicht beteiligt.

### Build und lokale Tests wiederholen

Mit XC16 im Suchpfad und `XC16_DFP` auf dem Unterordner `xc16` des Gerätepakets im Projektverzeichnis ausführen.

```sh
bash tests/cli/run.sh
cc -std=c11 -Wall -Wextra -Werror -Itests/ble -Ifirmware/application/lib \
  tests/ble/test.c firmware/application/lib/bt/bt_bm83_ble.c -o /tmp/bluebus-voice1-ble
/tmp/bluebus-voice1-ble
bash utility/build_application.sh
cmp firmware/application/build/xc16/bluebus.hex releases/firmware/bluebus_1_4_43_e39_cli5_voice1.hex
```

SHA-256 der VOICE1-Datei

```text
3046f62ea42ddc23a66bca2a2e61f7e69c33082b6785fa1612b10d8206a4259b
```
