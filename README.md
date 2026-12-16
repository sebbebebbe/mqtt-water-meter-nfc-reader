# Sagemcom WM20-L NFC water meter → MQTT

Read daily water-consumption snapshots with a PN5180 NFC reader and publish them to an MQTT broker, including Homey integrations. The working setup uses an **ESP-12S Wemos D1 mini v2.2.0 (ESP8266)**. A classic ESP32 DevKit pin configuration is also included.

The reader sits outside the meter and is powered by USB. The firmware uses ISO15693 reads; it does not write meter memory, change its configuration, or require its radio AES key.

**These are stored daily snapshots, not live flow readings.** The exact daily update time is unknown. Polling more often does not make the meter update its NFC data more often. This decoder targets the observed WM20-L memory layout, not every Sagemcom meter.

## Hardware

- Wemos D1 mini ESP8266, with soldered header pins.
- PN5180-NFC SPI reader. The tested board has pins labeled `+5V +3.3V RST NSS MOSI MISO SCK BUSY GND GPIO IRQ AUX REQ`.
- USB data cable and power source, short jumper wires, and optionally a breadboard.
- Accessible Wi-Fi network and MQTT broker.
- Compatible WM20-L meter with an ISO15693 NFC tag.

Hardware operation was reported working after connecting **both +5V and +3.3V** to the reader. ESP8266 core 3.1.2 with ArduinoJson 7.4.3 and PubSubClient 2.8 was also used for local verification. Both ESP8266 and classic ESP32 builds have been compiled during development; the D1 mini is the hardware setup used here. Confirm the decoded volume against your own meter display.

## Wiring and schematic

Disconnect USB before changing wires. The tested PN5180 board needs **both supply rails**. Other PN5180 modules can differ: follow their documentation if their pinout differs. All SPI/control signals are 3.3 V.

```text
Wemos D1 mini                          PN5180-NFC
==============                        ==========
5V   -------------------------------- +5V
3V3  -------------------------------- +3.3V
GND  -------------------------------- GND
D0   (GPIO16) ------------------------ RST
D2   (GPIO4)  ------------------------ NSS / SS / CS
D7   (GPIO13) ------------------------ MOSI
D6   (GPIO12) ------------------------ MISO
D5   (GPIO14) ------------------------ SCK
D1   (GPIO5)  ------------------------ BUSY
                                      GPIO: unconnected
USB → computer or USB supply          IRQ:  unconnected
                                      AUX:  unconnected
                                      REQ:  unconnected
```

This is an electrical diagram, not the physical order of the D1 mini pins. **Reader RST goes to D0, not to the D1 mini RST pin. Never join 5V and 3.3V together or connect 5V to a signal pin.** This reader has no CE pin; keep `NFC_CE = -1`. On another module with CE, follow its enable requirements and configure it if driven by a GPIO.

| Reader signal | D1 mini label | ESP8266 GPIO | Classic ESP32 GPIO |
| --- | --- | ---: | ---: |
| SCK | D5 | 14 | 18 |
| MISO | D6 | 12 | 19 |
| MOSI | D7 | 13 | 23 |
| NSS | D2 | 4 | 27 |
| BUSY | D1 | 5 | 26 |
| RST | D0 | 16 | 25 |

ESP32-C3/C6/S3 boards need their own pin choices. On ESP8266, the library uses fixed hardware SPI pins: GPIO14/12/13.

### Breadboard connections

Each numbered row normally contains two independent groups of five connected holes, separated by the middle gap. Adjacent numbered rows are not connected. Put the D1 mini across the middle gap and connect jumpers in the same five-hole group as each intended pin.

Power rails may be split halfway, and rails on opposite sides normally are not connected. Use separate sections for **5V**, **3.3V**, and **GND**; their printed colors do not supply power. If uncertain, check continuity with power disconnected. With power on, measure at the reader for approximately 5 V and 3.3 V relative to GND.

Keep wires short. Start with the reader antenna near the location where a phone can read the meter. Adjust placement until reads are reliable before mounting it permanently.

## Arduino IDE setup

1. Install Arduino IDE and the ESP8266 board package. Add this URL under **Preferences → Additional Boards Manager URLs**:
   `https://arduino.esp8266.com/stable/package_esp8266com_index.json`
2. In Boards Manager, install **esp8266 by ESP8266 Community**. Select **LOLIN(WEMOS) D1 R2 & mini** and the board's serial port.
3. In Library Manager install **PubSubClient by Nick O'Leary 2.8** and **ArduinoJson by Benoit Blanchon 7.3.1**.
4. Copy the entire bundled [`libraries/PN5180`](libraries/PN5180) directory into your Arduino sketchbook's `libraries` directory. Find the sketchbook location under Preferences. The final path must be `libraries/PN5180/PN5180ISO15693.h`, without an extra nested directory. Use this patched library, not another similarly named download. Restart the IDE if it cannot find the library.
5. Copy [`water_meter/config.example.h`](water_meter/config.example.h) to `water_meter/config.h`. Do not overwrite an existing personal config.
6. Configure the values below, then open [`water_meter/water_meter.ino`](water_meter/water_meter.ino), Verify, and Upload.
7. Open Serial Monitor at **115200 baud**. Press reset to start a new read immediately.

A local `config.h` is required. Copy the example even for a credential-free verification build; its placeholder credentials and zero UID are intentionally unsuitable for actual readings.

### Configuration

| Setting | Meaning |
| --- | --- |
| `WIFI_SSID`, `WIFI_PASS` | Your Wi-Fi network credentials |
| `MQTT_HOST`, `MQTT_PORT` | Broker host/IP and port; default port is 1883 |
| `MQTT_USER`, `MQTT_PASS` | Broker credentials; for anonymous access set `MQTT_USER = nullptr` |
| `DEVICE_ID` | Unique MQTT client ID; use a different ID for each device |
| `BASE_TOPIC` | Topic prefix, default `water-meter` |
| `EXPECTED_UID` | Your meter's eight-byte UID in reverse/wire order |
| `NFC_*` | GPIO assignments, selected automatically for ESP8266 or ESP32 |
| `NFC_CE` | Optional enable GPIO; `-1` for the tested reader |
| `READ_INTERVAL_MS` | Six hours after a successful read |
| `READ_RETRY_MS` | Fifteen minutes after a failed read |
| `RAW_UNITS_PER_M3` | Default 1000 raw units per cubic metre; verify against the LCD |

To discover the UID, leave the zero placeholder initially and read your meter. Serial Monitor prints the detected UID followed by `wrong_tag`. Copy that UID into your private config **in reverse byte order**, then upload again. For example, `E0:01:02:03:04:05:06:07` becomes `{0x07,0x06,0x05,0x04,0x03,0x02,0x01,0xE0}`. This example is not a real configured meter.

MQTT uses unencrypted TCP on the local network. Credentials are not printed by firmware diagnostics, but logs contain network details and the meter UID. Review logs before sharing them.

### Arduino CLI

Run from the project root after installing Arduino CLI and copying/configuring `water_meter/config.h`:

```powershell
arduino-cli core update-index --additional-urls https://arduino.esp8266.com/stable/package_esp8266com_index.json
arduino-cli core install esp8266:esp8266 --additional-urls https://arduino.esp8266.com/stable/package_esp8266com_index.json
arduino-cli lib install "PubSubClient@2.8" "ArduinoJson@7.3.1"
arduino-cli compile --fqbn esp8266:esp8266:d1_mini --libraries ./libraries ./water_meter
arduino-cli upload --fqbn esp8266:esp8266:d1_mini --port COM5 ./water_meter
arduino-cli monitor --port COM5 --config baudrate=115200
```

Replace `COM5` with your actual port. For a classic ESP32, install its board package and use `esp32:esp32:esp32` (previously compiled with core 3.3.7). The ignored `.tools/` directory is a local development convenience, not part of a clone or an installation requirement.

## Reading behavior and code

1. On startup, reset the PN5180 and read its version bytes for diagnostics.
2. Configure ISO15693 and enable the RF field.
3. Inventory the tag and verify its UID.
4. Read the first 32 four-byte blocks (128 bytes) twice and require identical results.
5. Decode one unambiguous sequence of three consecutive daily records.
6. Reject a snapshot older than, or lower in total than, the last accepted snapshot in RAM.
7. Hold reader RST low (and disable CE if configured), including on failure, to switch off the RF field.
8. Cache valid readings and publish retained MQTT messages. Schedule the next attempt after six hours, or 15 minutes on failure.

The ESP stays awake to maintain Wi-Fi/MQTT. Wi-Fi retries occur every 30 seconds; MQTT connection attempts and pending publication retries use five-second intervals. NFC operations are synchronous, so diagnostics and reconnect handling can pause during a read. Network reconnects do not trigger extra NFC reads.

The cache is RAM-only: rebooting clears it. Retained broker readings can survive a device reboot and should be interpreted alongside snapshot date and status. Failed reads preserve the last valid totals. The NFC tag harvests reader energy, but whether a read wakes the meter CPU is unknown; zero meter-battery impact is not established.

### Decoder format and limitations

Each eight-byte record is `[uint32 little-endian total][BCD day][BCD month][BCD year][00]`. The decoder scans four-byte boundaries for exactly one set of three consecutive descending dates, with totals that do not decrease over time. Invalid dates, truncated records, multiple candidate sequences and decreasing totals are rejected.

The original three private 124-byte phone exports had matching overlapping data and record offsets 40, 36 and 32. File offsets are not a general guarantee of tag addresses. Personal totals and dates are not included in this repository. The default scale interprets these as litres. Verify it against your meter before relying on the results.

## MQTT topics

The example readings and dates below are fictional. Subscribe to **`water-meter/#`** to see everything. Replace this prefix if you changed `BASE_TOPIC`. All publications are retained; measurement topics require a successful decoded read.

| Topic | Payload / meaning |
| --- | --- |
| `water-meter/status` | `online`; retained Last Will `offline` on unexpected disconnect |
| `water-meter/read_status/state` | Last NFC/decoder result |
| `water-meter/volume_total/state` | Cumulative daily snapshot, m³, e.g. `123.450` |
| `water-meter/last_interval_litres/state` | Consumption between the latest two dated snapshots, e.g. `250.000` |
| `water-meter/snapshot_date/state` | Meter snapshot date, e.g. `2024-06-17` |
| `water-meter/state` | Combined JSON with total, raw total, snapshot date, interval start, interval litres, UID, status, scale, three history entries and last successful read time |

UTC read time comes from NTP and is `null` until synchronized. Snapshot date is supplied by the meter; its update time and timezone are not asserted. `ok` means a successful read, not necessarily fresh daily data. Individual topics are not updated atomically; use the combined JSON when date/value consistency matters. Online status describes the reader's broker connection, not meter health.

### Homey mapping

For the MQTT device integration that accepts capability mappings, use [`examples/homey-water-meter.json`](examples/homey-water-meter.json):

```json
{
  "meter_water": {
    "capability": "meter_water",
    "stateTopic": "water-meter/volume_total/state",
    "setTopic": "",
    "valueTemplate": "",
    "outputTemplate": "",
    "displayName": "Total vattenförbrukning",
    "units": "m³"
  }
}
```

This maps the cumulative total. `last_interval_litres/state` is a separate interval measurement, **not another cumulative counter**: use a suitable numeric capability in your particular Homey integration, with units L. Text dates/status and combined JSON also need matching capability/template support. The firmware does not publish automatic device discovery or accept control commands.

## Diagnostics and troubleshooting

Serial Monitor runs at **115200 baud**. Logs include Wi-Fi status, IP/DNS/signal strength, MQTT attempt timing and readable failure reasons, NFC pins/version bytes, each RF setup result and inventory result. Passwords are not logged.

| Symptom / status | Check |
| --- | --- |
| `ArduinoJson.h` missing | Install ArduinoJson 7.3.1 in the IDE's Library Manager |
| `PN5180ISO15693.h` missing | Copy the bundled PN5180 folder into the active sketchbook libraries directory |
| Reset around 570 ms, all-zero version bytes, RF configuration fails | This was observed with missing reader power. Check **both +5V and +3.3V**, GND, breadboard continuity, and SPI wiring. An EEPROM `OK` indicates transaction completion, not valid identification bytes |
| `reader_error` | Reader/SPI/RF setup failed before inventory; inspect the preceding failed step |
| `no_tag` | Inventory did not succeed; inspect its detailed error. Check antenna placement and ISO15693 compatibility |
| `wrong_tag` | A tag was detected but its UID differs from the configured meter |
| `read_error` / `read_timeout` | Block read failed or exceeded its time budget; inspect block number and placement |
| `memory_changed` | The two memory reads differed; wait for retry |
| `invalid_records` | Memory did not match the supported layout/date sequence |
| `regressed_records` | Snapshot date or total moved backwards relative to the RAM cache |
| `not_read` | Initial status before the first read finishes |
| MQTT network connection failed | Check Wi-Fi, host/IP, broker port and reachability |
| MQTT rejected credentials / authorization | Check broker account and permissions |
| Stable readings despite frequent polling | Expected for stored daily snapshots; watch snapshot date |

An ISO15693/ICODE test tag can exercise inventory and should produce its UID followed by `wrong_tag`. Bundled MIFARE/NTAG/ISO14443 cards are not detected by this firmware's ISO15693 scan. No tag is needed to test reader initialization and version reads. There is no simulated-reading mode in this firmware.

For temporary bench testing, set both intervals in your private config to `10UL * 1000UL`. Restore six hours / 15 minutes afterwards and upload again. A reset triggers a read immediately. A normal computer USB connection can power the setup; if supply readings are low, check the cable, hub and wiring.

## Repository structure and verification

| Path | Purpose |
| --- | --- |
| `water_meter/water_meter.ino` | NFC, networking, diagnostics, scheduling and MQTT |
| `water_meter/MeterData.h` | Standalone decoder and date validation |
| `water_meter/config.example.h` | Public configuration template |
| `libraries/PN5180/` | Vendored, patched PN5180 driver |
| `tests/decoder_test.cpp` | Synthetic decoder tests and optional private capture checks |
| `scripts/check.ps1` | Helper for the original local Windows toolchain |
| `examples/homey-water-meter.json` | Cumulative water capability mapping |

Tests run without personal captures. With a native C++ compiler:

```sh
mkdir -p build
c++ -std=c++11 tests/decoder_test.cpp -o build/decoder_test
./build/decoder_test
```

On Windows create `build` with `New-Item -ItemType Directory -Force build`, compile to `build/decoder_test.exe`, and run it. Tests cover synthetic snapshots at the observed offsets, truncation, invalid BCD/dates, ambiguity, decreasing totals, zero usage and leap/year boundaries. To additionally validate the original private captures, pass `data1.bin data2.bin data3.bin` as arguments; those files are intentionally not published.

For the original local tool installation, `./scripts/check.ps1` runs synthetic tests and builds the D1 mini using `.tools/arduino-cli.yaml`. Pass `-CliConfig` for a different CLI configuration or `-Fqbn esp32:esp32:esp32` for ESP32. Fresh clones should use the standard commands above.

Compilation and decoder tests do not establish antenna reliability, the volume scale or daily update time for another meter. Check a successful read against the LCD, observe a subsequent daily snapshot, and verify MQTT reconnect/retained-state behavior in your installation.

## Publishing and private files

`water_meter/config.h`, `.tools/`, `build/`, `reference/`, binary captures, common image formats, logs, private-key files and local agent settings are ignored. The public example has placeholder credentials and UID. Your private config is preserved locally. Firmware binaries may contain credentials and are not intended for public upload.

Before the first commit, inspect `git status --short` and `git diff --cached`. Ignore rules do not remove previously tracked files. This project does not need personal dumps or photos to build or run its synthetic tests.

No project-wide license has been selected yet. Choose one before inviting reuse or contributions. The vendored PN5180 library retains its upstream LGPL license and notices in [`libraries/PN5180/LICENSE`](libraries/PN5180/LICENSE); see [`LOCAL_CHANGES.md`](libraries/PN5180/LOCAL_CHANGES.md) for its source revision and patches.

## References and acknowledgements

- [T550 heat-meter project](https://github.com/sebbebebbe/landis-gyr-T550-heat-meter): MQTT conventions, based on revision `8d786d2e4266aaa2008dd0e152d57ae2384f7cf7`.
- [WM20-L investigation](https://github.com/Wolfrax/esp32_watermeter/blob/main/docs/findings.md): related format/scale findings.
- [PN5180 library source](https://github.com/wilson-elechouse/PN5180_ELECHOUSE): upstream of the vendored driver.
- [Wemos D1 mini pin documentation](https://docs.wemos.cc/en/latest/d1/d1_mini_3.1.0.html): D-label/GPIO mapping.
- [PN5180 supply and wiring documentation](https://docs.nanoframework.net/devicesdetails/Pn5180/README.html): both 3.3 V and 5 V supplies for this module style.
