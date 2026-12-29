View this project on [CADLAB.io](https://cadlab.io/project/1479).

# BlueBus

BlueBus is a Bluetooth interface module for BMW vehicles equipped with the I-Bus. It emulates a CD changer on the I-Bus to provide seamless Bluetooth audio, hands-free telephony, and comfort feature integration while maintaining full compatibility with original vehicle systems.

## Supported Vehicles

BlueBus is compatible with BMW vehicles using the I-Bus architecture:

| Platform | Models | Years |
|----------|--------|-------|
| E38 | 7 Series | 1994-2001 |
| E39 | 5 Series | 1995-2004 |
| E46 | 3 Series | 1997-2006 |
| E52 | Z8 | 2000-2003 |
| E53 | X5 | 1999-2006 |
| E83 | X3 | 2003-2010 |
| E85 | Z4 | 2003-2008 |
| E86 | Z4 | 2005-2008 |
| R50/R52/R53 | MINI | 2000-2006 |

## Features

### Bluetooth Audio
* A2DP streaming with high-quality audio output over AAC
* AVRCP metadata display (artist, title, album) on vehicle screens
* Full playback control via vehicle buttons

### Hands-Free Telephony
* HFP (Hands-Free Profile) with factory microphone integration
* Caller ID display on vehicle screen
* Answer/end calls via vehicle controls
* Telephone LED control (Red = Device Disconnected, Green = Connected)
* Voice recognition support via Siri / Google Assistant
* Emulation of OE telephone system (Minus the Menus, for now)

### Vehicle Integration
* Native DSP compatibility (analog and S/PDIF inputs)
* On-Board Computer data display (coolant temp, ambient temp, oil temp)
* GPS time synchronization for vehicles with factory Nav
* Park Distance Control integration

### Comfort Features
* Auto-lock at configurable speed threshold
* Auto-unlock on ignition off
* Comfort turn signals (Tap to signal)
* Parking lamp control

### System
* Firmware upgradable via USB
* Multi-language support (9 languages)
* Up to 8 paired Bluetooth devices

## Supported Display Units

| Unit | Description | Display |
|------|-------------|---------|
| BMBT | Board Monitor (Navigation) | Full graphical menus |
| MID | Multi-Information Display | 24-character single line |
| CD53 | Business CD Radio | 11-character single line |
| MIR | Multi-Information Radio | Single line display |

### E39 USB diagnostics

The [CLI4 guide](docs/e39-cli.md) covers USB installation, querying the
BM83 with `BT VERSION`, checking Classic and BLE connections, and using
`GET AUDIO`, `GET DSP` and `GET KEY` in a parked car. These commands
read settings and status without changing the BM83 firmware.

With PuTTY at 115200 baud (8N1), the German menu opens on an idle DTR
connection. Press one key at a time without Enter. Use **4 → 1** for
live audio diagnostics, **7 → 1** for enabled logs or **Q** for the
text CLI. Type `MENU` and press Enter to reopen the menu. The live
audio page uses local status, without polling the car. From this page,
**2** asks to resync. Lower the volume and confirm with **J** or cancel
with **N**. Prompts expire after 10 seconds.

For Microchip Bluetooth Audio on the iPad, start with BLE off. Use
`BT BLE MBA ON` over USB for discovery alone or `BT BLE MBA CONNECT`
to allow a connection. Both tests temporarily advertise as **BlueBus**.
`BT BLE MBA STAT` reports the link state. `BT BLE MBA OFF` ends the
test and restores the bench module's `BLE_BM83SDK` advertising profile.
CLI4 separates advertising stop from BLE disconnect and checks for
standby even if the BM83 omits the stop acknowledgement.
The tests are off at boot. The PIC24 does not forward app commands or
provide an OTA update.

### MID temperature display

Select BlueBus (CD changer) and press **OBC** beside **Pair** on the
BlueBus menu. Pressing **Meta** twice from the main menu also opens this
view. Press **Back**, **Meta** or **OBC** to return.

On a display reading `Cool:92C Oil:-- S:0`, coolant is 92 °C, no oil
temperature is available and the car is stationary. Speed follows the
cluster's distance setting. A measured zero appears as `0C` in Celsius.

* **Cool** comes from the instrument cluster. With the page open and the key
  in the accessory or run position, BlueBus requests an update if necessary
  at most once every 15 seconds.
* **Oil** is an estimate based on the thermal oil level sensor signal from
  the light module. It needs a valid signal and normal light module polling.
  A missing signal or an estimate outside −40 to 200 °C displays as `--`.
  This view does not change the light module polling setting.

BlueBus clears stale readings after about 45 seconds. If **Oil** stays
blank, check a log with the engine running for the light module responses
starting with `D0 23 3F A0`. Bytes 23 and 24 (counting from zero) carry
the signal. Two zero bytes give no usable estimate.

### Audio recovery via USB or MID

If both FM and BlueBus fall silent, park and lower the volume. Before a
source change, run `GET AUDIO` over USB. Request the same **Sync** action
as on the MID with `AUDIO SYNC`, then confirm within 10 seconds with
`AUDIO SYNC OK`. Use `AUDIO SYNC CANCEL` to cancel. Compare `GET AUDIO`
before and after. The USB action works with FM selected and requires
accessory or run ignition. It is unavailable over BLE.

To use the MID instead, select BlueBus (CD changer), open
**Settings** and choose a soft key while browsing the settings list.

* **Sync** releases the BlueBus phone mute, announces the CD changer again
  and polls the radio and DSP. During CD changer playback it reapplies the
  configured Digital or Analog input when the DSP is detected. Default leaves
  input selection to the radio. This does not power-cycle the radio or DSP.
* **Boot** restarts BlueBus only. Bluetooth disconnects briefly. Settings
  and pairings are retained. Reselect the CD changer if needed.

Press **OK** to confirm or **Back** to cancel. The question expires after
10 seconds. Both actions are hidden while editing a setting and blocked
during calls, voice sessions, engine cranking or reported vehicle movement.
They require a responsive BlueBus menu. **Sync requested** confirms the
request only. Check both Bluetooth and FM to verify that audio has returned.

## Hardware

### Core Components
| Component | Description |
|-----------|-------------|
| PIC24FJ1024GA606 | 16-bit MCU @ 16MHz, 1MB Flash |
| BM83 | Microchip Bluetooth 5.0 Module |
| Melexis TH3122.4 | I-Bus Transceiver |

### Audio Chain
| Component | Description |
|-----------|-------------|
| PCM5122 | Line-Level DAC, 2.1V RMS, 113 dB SNR |
| DIT4096 | S/PDIF Encoder |
| PAM8406 | 5W Class-D/Class-AB Amplifier |

### Interfaces
| Component | Description |
|-----------|-------------|
| FT231XS | USB to UART (firmware updates) |


## Configuration

Settings are stored in EEPROM and can be configured through the vehicle display menus. Categories include:

* **Audio** - DAC gain, DSP input source, volume offsets
* **Telephony** - HFP mode, microphone gain, volume
* **Comfort** - Auto-lock speed, blinker count, lighting options
* **UI** - Language, temperature units, display preferences
* **Navigation** - Auto-zoom, map display mode

