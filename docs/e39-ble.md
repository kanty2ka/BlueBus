# BlueBus im E39 – BLE-Test 1

> Für [E39 CLI5](e39-mid.md) gelten neue MID-Tasten. Der Weg zum Abgleich ist **Info → Sync → Ja**. BLE liegt unter **Menu → BT + Tel → BLE**. Die folgenden Downloads und MID-Tasten beziehen sich auf die ältere Version.

Die folgende Anleitung beschreibt die Datei BLE1. Die neuere [CLI4-Firmware mit PuTTY-Menü](e39-cli.md) unterstützt dieselben BLE-Testanfragen. Bei `VERSION` lautet ihre Build-Kennung `E39 CLI4`. Beende vorher einen laufenden MBA-Test mit `BT BLE MBA OFF`. Mit **Q** wechselst du aus dem Menü zur Kommandozeile.

Diese Testfirmware basiert auf **1.4.43** im Branch `e39-mid-dsp`. Sie nutzt den BM83 in BlueBus-Hardwareversion 2. Der erste Test funktioniert am Schreibtisch mit USB und nRF Connect. Für die MID-Taste und das Abschalten über die Zündung brauchst du später das Auto.

**Ziel** ist eine Antwort, die in nRF Connect ankommt. Der BlueBus akzeptiert nur die unten aufgeführten Anfragen. Es gibt keine Weiterleitung an die USB-Konsole, keinen Schreibzugriff auf Einstellungen und kein Firmwareupdate per Funk. Der USB-Bootloader bleibt unverändert. Die Testfunktion hat keine eigene Authentifizierung. Lass sie nur während des Tests eingeschaltet.

## Installation über USB

1. Halte die bisher funktionierende HEX-Datei für eine Rückkehr per USB bereit und notiere deine Einstellungen. Der Wechsel von 1.4.40 enthält auch die Änderungen am E39-Branch und setzt beim Versionswechsel den Headless-Modus auf Aus.
2. Lade [bluebus_1_4_43_e39_ble1.hex](../releases/firmware/bluebus_1_4_43_e39_ble1.hex) mit **Download raw file** herunter. Verwende die unveränderte Datei mit der Endung `.hex`.
3. Schließe PuTTY. Öffne in Chrome oder Edge am PC das [BlueBus Firmware Tool](https://www.bluebus.dev/firmware). Verbinde dich über **Connect Device** und wähle unter **Local File** die heruntergeladene Datei aus. Prüfe den Dateinamen vor **Flash Firmware**. Halte USB und Stromversorgung während des gesamten Vorgangs verbunden.
4. Trenne die Verbindung im Firmware Tool und öffne PuTTY wieder. Sende `VERSION`. Es müssen `BlueBus Firmware: 1.4.43` und `Build: E39 BLE1` erscheinen.

Die SHA-256-Prüfsumme der Datei lautet
`7857c5716b94ce34ee2e1f7a64f91996277af5995470213b9c890ba6f5a0b9ee`.

## Erster Test mit nRF Connect

1. Sende in PuTTY nacheinander `SET LOG BT ON` und `BT BLE CONN`. Die MID-Taste **Pair** ist dafür nicht nötig.
2. Verbinde **ein** Gerät in nRF Connect mit `BLE_BM83SDK`. Am besten beginnst du mit dem iPad, falls dort die Dienste schon sichtbar sind.
3. Öffne auf der Client-Seite den **Transparent UART**-Dienst. Aktiviere bei **TX** die Benachrichtigungen (Notify). Der Name TX ist aus Sicht des BM83 gemeint.
4. Sende zur Kontrolle in PuTTY `BT BLE STAT`. Die Folge `32 00 03 01` bestätigt Verbindung und aktiven Datendienst. `32 00 03 03` ist ebenfalls geeignet. Bei `32 00 03 00` fehlt die Aktivierung des Dienstes.
5. Schreibe bei **RX** über den Pfeil nach oben den Text `e39` im Format **UTF-8** ohne Leerzeichen und Zeilenumbruch. Alternativ sende als Byte Array `65 33 39`. Die erwartete Benachrichtigung unter **TX** lautet **Hallo E39** (`48 61 6C 6C 6F 20 45 33 39`).
6. Sende zum Beenden in PuTTY `BT BLE OFF`. Schalte mit `SET LOG BT OFF` das Protokoll wieder aus, sofern es zuvor ausgeschaltet war.

| Funktion | UUID |
|---|---|
| Transparent UART | `49535343-FE7D-4AE5-8FA9-9FAFD205E455` |
| TX · Notify einschalten | `49535343-1E4D-4BD9-BA61-23C647249616` |
| RX · Text schreiben | `49535343-8841-43F4-A8D4-ECBE34729BB3` |

| Anfrage | Erwartete Antwort |
|---|---|
| `e39` oder `E39` | `Hallo E39` |
| `VERSION` | `1.4.43 E39 BLE1` |
| `GET UI` | Gespeicherter Modus, bei MID `UI 3` |
| `GET DSP` | Gespeicherte Eingangswahl `DSP Digital`, `DSP Analog` oder `DSP Default` |

Die Werte stammen aus der BlueBus-Konfiguration. Der DSP-Wert sagt nichts darüber aus, ob der Verstärker gerade ein Signal empfängt.

### Wenn die Antwort fehlt

* Bei **No services found** zuerst andere BLE-Verbindungen zum BlueBus trennen. Die Dienste nach dem Verbinden auf der Client-Seite neu suchen. Der Reiter **Server** zeigt die lokalen Dienste des Telefons.
* Bei einem Verbindungsabbruch erneut verbinden und TX-Benachrichtigungen erneut einschalten. Falls das Gerät unsichtbar bleibt, über USB `BT BLE OFF` und anschließend `BT BLE CONN` senden.
* Bei Kanal 04 sehen die drei entscheidenden Zeilen in PuTTY so aus. Die zweite Zeile bestätigt allein den Empfang. Die dritte schickt die Antwort an den BM83. Erst die Benachrichtigung in nRF Connect bestätigt die komplette Übertragung.

```text
BM83: RX: AA 00 0A 22 04 00 00 03 00 03 65 33 39 F9
BM83: TX: AA 00 02 14 22 C8
BM83: TX: AA 00 10 12 04 00 00 09 00 09 48 61 6C 6C 6F 20 45 33 39 07
```

Wenn die dritte Zeile erscheint, prüfe auch die folgende Antwort des BM83. `00 12 00` bedeutet, dass er den Sendebefehl angenommen hat. Bei Problemen reichen die Zeilen vom Status bis zu dieser Antwort. Seriennummer, MAC-Adresse und Telefondaten bitte weglassen.

## Am MID

Im Stand, bei eingeschalteter Zündung und ohne aktives Gespräch oder Sprachsteuerung, BlueBus als Quelle auswählen. Über **Settings → BLE → Start BLE? → OK** einschalten. Zum Beenden **Settings → BLE → Stop BLE? → OK** wählen. **Back** oder zehn Sekunden ohne Bestätigung brechen die Rückfrage ab. Während der Bearbeitung einer Einstellung ist die Taste ausgeblendet. Im Hauptmenü bleibt dieselbe Taste mit **OBC** belegt.

Die Freigabe bleibt über einen Verbindungsabbruch hinweg bestehen. Sie endet bei manuellem Stopp, einer empfangenen Meldung „Zündung aus“, einem Neustart oder Abschalten des Moduls. Sie wird nicht im EEPROM gespeichert. Nach der nächsten Zündung muss BLE wieder bewusst gestartet werden.

## Prüfstand und weiterer Plan

1. Die Protokolltests am Rechner prüfen Freigabe, Datenlängen, Kanäle, Antworten und Abschalten. Der reale Rückweg zum iPad, die Trennung am BM83 und das Verhalten bei laufendem Classic-Audio stehen noch zur Prüfung aus.
2. Dieselben Anfragen unter Android und iOS prüfen. Danach Verbindungsabbrüche, Wiederanmeldung und die MID-Bedienung im E39 testen.
3. Vor einem Update per Funk Speicherplatz, Übergabe vom BM83 an den PIC24, signierte Firmware, Prüfung vor dem Löschen, Stromausfälle und Wiederherstellung per USB untersuchen. Erst nach bestandenen Tests kommt eine Schreibfunktion infrage.

### Reproduzieren unter Linux

Aus dem Stammverzeichnis des Repositorys mit einem C11-Compiler testen.

```sh
cc -std=c11 -Wall -Wextra -Werror -Itests/ble -Ifirmware/application/lib \
  tests/ble/test.c firmware/application/lib/bt/bt_bm83_ble.c -o /tmp/bluebus-ble-test
/tmp/bluebus-ble-test
```

Für den Vergleich mit BLE1 den Quellstand [8123fe2](https://github.com/kanty2ka/BlueBus/commit/8123fe2) verwenden. Für die Anwendung Microchip XC16 2.10 in den Suchpfad aufnehmen und `XC16_DFP` auf das Unterverzeichnis `xc16` von Microchip PIC24F-GA-GB_DFP 1.9.336 setzen. Das Ziel ist der PIC24FJ1024GA606.

```sh
utility/build_application.sh
cmp firmware/application/build/xc16/bluebus.hex releases/firmware/bluebus_1_4_43_e39_ble1.hex
```
