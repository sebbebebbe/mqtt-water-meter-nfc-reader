# Vendored PN5180 library

Source: https://github.com/wilson-elechouse/PN5180_ELECHOUSE
Commit: c413f0a91e8efa317256afb1e3bba074d3f122dc (version 2.2.0).
The upstream LGPL license and copyright notices are retained.

Local changes for this reader:
- ESP8266 uses fixed hardware SPI pins instead of the ESP32-specific SPI.begin overload.
- Propagate readData SPI failures instead of returning stale buffer contents.
- Propagate register/RF command failures and initialize status registers on failure.
- Track ISO15693 response length; validate inventory and single-block response lengths.
- Clear IRQ state before each ISO15693 request; propagate send/register errors.
- Reject empty, oversized, CRC/protocol-error and collision responses.

Use this copy when building, rather than installing another similarly named library.
