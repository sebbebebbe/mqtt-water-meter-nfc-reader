#pragma once
#include <stdint.h>

// Copy to config.h. GPIO numbers, not board labels. Board selects ESP8266/ESP32 pins.
static const char* WIFI_SSID = "CHANGE_ME";
static const char* WIFI_PASS = "CHANGE_ME";
static const char* MQTT_HOST = "192.168.1.10";
static const uint16_t MQTT_PORT = 1883; // Heat-meter example uses 1889; match your broker.
static const char* MQTT_USER = "water-meter";
static const char* MQTT_PASS = "CHANGE_ME";
static const char* DEVICE_ID = "water_meter";
static const char* BASE_TOPIC = "water-meter";

// Replace with your meter UID in reverse order. All zeros intentionally match no meter.
// Example: E0:01:02:03:04:05:06:07 becomes {0x07,0x06,0x05,0x04,0x03,0x02,0x01,0xE0}.
static const uint8_t EXPECTED_UID[8] = {0,0,0,0,0,0,0,0};
#if defined(ESP8266)
static const uint8_t NFC_SCK = 14, NFC_MISO = 12, NFC_MOSI = 13;
static const uint8_t NFC_NSS = 4, NFC_BUSY = 5, NFC_RST = 16;
#else
static const uint8_t NFC_SCK = 18, NFC_MISO = 19, NFC_MOSI = 23;
static const uint8_t NFC_NSS = 27, NFC_BUSY = 26, NFC_RST = 25;
#endif
// Optional ELECHOUSE CE pin; leave -1 for modules without CE.
static const int8_t NFC_CE = -1;
static const uint32_t READ_INTERVAL_MS = 6UL * 60UL * 60UL * 1000UL;
static const uint32_t READ_RETRY_MS = 15UL * 60UL * 1000UL;
// Confirm against LCD before relying on totals. Observed WM20-L format: 1 unit = 1 L.
static const uint32_t RAW_UNITS_PER_M3 = 1000;
