// WM20-L NFC -> MQTT. MQTT conventions follow sebbebebbe/landis-gyr-T550-heat-meter.
// No NFC writes, mailbox commands, or meter configuration changes.
#if defined(ESP8266)
#include <ESP8266WiFi.h>
#else
#include <WiFi.h>
#endif
#include <PubSubClient.h>
#include <ArduinoJson.h>
#include <PN5180ISO15693.h>
#include <time.h>
#include "MeterData.h"
// Copy config.example.h to config.h before compiling.
#include "config.h"

static_assert(RAW_UNITS_PER_M3 > 0, "Volume scale must be positive");
static WiFiClient network;
static PubSubClient mqtt(network);
static PN5180ISO15693 nfc(NFC_NSS, NFC_BUSY, NFC_RST);
static MeterData::Snapshot snapshot{};
static bool haveSnapshot = false, pending = true;
static const char* readStatus = "not_read";
static uint32_t lastRead = 0, nextInterval = READ_INTERVAL_MS, lastPublish = 0;
static bool firstRead = true;
static char lastReadUtc[25] = "";

static String topic(const char* suffix) { return String(BASE_TOPIC) + "/" + suffix; }
static bool publish(const char* suffix, const String& value) {
  return mqtt.publish(topic(suffix).c_str(), value.c_str(), true);
}
static String uidString(const uint8_t* uid) {
  char text[24];
  snprintf(text, sizeof(text), "%02X:%02X:%02X:%02X:%02X:%02X:%02X:%02X",
           uid[7],uid[6],uid[5],uid[4],uid[3],uid[2],uid[1],uid[0]);
  return String(text);
}
static void readerOff() {
  // Hardware reset forces RF off even if the SPI transaction failed.
  digitalWrite(NFC_RST, LOW);
  digitalWrite(NFC_NSS, HIGH);
  if (NFC_CE >= 0) digitalWrite(NFC_CE, LOW);
}
static bool readWindow(uint8_t* bytes, const uint8_t* uid, uint32_t started) {
  for (uint8_t block = 0; block < 32; ++block) {
    if (millis() - started > 12000) { readStatus = "read_timeout"; return false; }
    auto rc = nfc.readSingleBlock(uid, block, bytes + 4 * block, 4);
    if (rc != ISO15693_EC_OK) {
      Serial.printf("[nfc] block %u failed: %s\n", block, nfc.strerror(rc));
      readStatus = "read_error";
      return false;
    }
    mqtt.loop();
    yield();
  }
  return true;
}
static bool readerStep(const char* step, bool ok) {
  Serial.printf("[nfc] %s: %s; BUSY=%d, RST=%d, NSS=%d\n", step,
                ok ? "OK" : "FAILED", digitalRead(NFC_BUSY),
                digitalRead(NFC_RST), digitalRead(NFC_NSS));
  if (!ok) readStatus = "reader_error";
  return ok;
}
static bool collectSnapshot(MeterData::Snapshot& result) {
  if (NFC_CE >= 0) { digitalWrite(NFC_CE, HIGH); delay(10); }
  Serial.println("[nfc] resetting PN5180");
  uint32_t resetStarted = millis();
  nfc.reset();
  Serial.printf("[nfc] reset returned after %lu ms (not a success confirmation)\n",
                (unsigned long)(millis() - resetStarted));
  uint8_t versions[6]{};
  if (!readerStep("read PN5180 version EEPROM over SPI",
                  nfc.readEEprom(PRODUCT_VERSION, versions, sizeof(versions)))) return false;
  Serial.printf("[nfc] raw version bytes: product=%02X %02X, firmware=%02X %02X, EEPROM=%02X %02X\n",
                versions[0], versions[1], versions[2], versions[3], versions[4], versions[5]);
  bool allZero = true, allFF = true;
  for (uint8_t b : versions) { allZero &= b == 0; allFF &= b == 0xFF; }
  if (allZero || allFF) {
    Serial.println("[nfc] suspicious version response; check power, ground, SPI wiring and module enable");
  }
  // Same sequence as the bundled setupRF(), with each result checked and logged.
  if (!readerStep("load ISO15693 RF configuration", nfc.loadRFConfig(0x0d, 0x8d))) return false;
  if (!readerStep("enable RF field", nfc.setRF_on())) return false;
  if (!readerStep("set Idle/StopCom", nfc.writeRegisterWithAndMask(SYSTEM_CONFIG, 0xfffffff8))) return false;
  if (!readerStep("set Transceive", nfc.writeRegisterWithOrMask(SYSTEM_CONFIG, 0x00000003))) return false;
  Serial.println("[nfc] scanning for ISO15693 tag (MIFARE/NTAG cards are not detected by this scan)");
  uint8_t uid[8]{};
  auto inventoryResult = nfc.getInventory(uid);
  Serial.printf("[nfc] inventory result: %s (%d)\n", nfc.strerror(inventoryResult), (int)inventoryResult);
  if (inventoryResult != ISO15693_EC_OK) { readStatus = "no_tag"; return false; }
  Serial.println(String("[nfc] UID ") + uidString(uid));
  if (memcmp(uid, EXPECTED_UID, 8)) {
    Serial.println(String("[nfc] tag detected, but expected meter UID ") + uidString(EXPECTED_UID));
    readStatus = "wrong_tag"; return false;
  }
  // Read only the first 128 bytes, containing all three observed records.
  // Two identical passes avoid accepting a partially updated midnight snapshot.
  uint8_t first[128], second[128];
  uint32_t started = millis();
  if (!readWindow(first, uid, started) || !readWindow(second, uid, started)) return false;
  if (memcmp(first, second, sizeof(first))) { readStatus = "memory_changed"; return false; }
  if (!MeterData::decode(first, sizeof(first), result)) { readStatus = "invalid_records"; return false; }
  if (haveSnapshot &&
      (MeterData::ordinal(result.records[0].date) < MeterData::ordinal(snapshot.records[0].date) ||
       result.records[0].raw < snapshot.records[0].raw)) {
    readStatus = "regressed_records"; return false;
  }
  readStatus = "ok";
  return true;
}
static void readMeter() {
  Serial.println("[nfc] reading snapshot");
  MeterData::Snapshot candidate{};
  bool ok = collectSnapshot(candidate);
  readerOff(); // Every exit path, including errors, disables the RF field.
  if (ok) {
    snapshot = candidate;
    haveSnapshot = true;
    time_t now = time(nullptr);
    lastReadUtc[0] = 0;
    if (now > 1700000000) {
      struct tm utc;
      gmtime_r(&now, &utc);
      strftime(lastReadUtc, sizeof(lastReadUtc), "%Y-%m-%dT%H:%M:%SZ", &utc);
    }
    char snapshotDate[11];
    MeterData::formatDate(snapshot.records[0].date, snapshotDate, sizeof(snapshotDate));
    Serial.printf("[meter] date=%s, raw=%lu, assumed m3=%.3f, offset=%u\n", snapshotDate,
                  (unsigned long)snapshot.records[0].raw,
                  double(snapshot.records[0].raw) / RAW_UNITS_PER_M3, unsigned(snapshot.offset));
  }
  Serial.printf("[meter] status=%s; RF off\n", readStatus);
  nextInterval = ok ? READ_INTERVAL_MS : READ_RETRY_MS;
  lastRead = millis();
  firstRead = false;
  pending = true;
}
static bool publishState() {
  bool ok = publish("status", "online");
  ok = publish("read_status/state", readStatus) && ok;
  if (!haveSnapshot) return ok;
  char date[11], previous[11];
  MeterData::formatDate(snapshot.records[0].date, date, sizeof(date));
  MeterData::formatDate(snapshot.records[1].date, previous, sizeof(previous));
  double total = double(snapshot.records[0].raw) / RAW_UNITS_PER_M3;
  double litres = double(snapshot.records[0].raw - snapshot.records[1].raw) * 1000 / RAW_UNITS_PER_M3;
  ok = publish("volume_total/state", String(total, 3)) && ok;
  ok = publish("last_interval_litres/state", String(litres, 3)) && ok;
  ok = publish("snapshot_date/state", date) && ok;
  JsonDocument doc;
  doc["uid"] = uidString(EXPECTED_UID);
  doc["volume_total_m3"] = total;
  doc["raw_total"] = snapshot.records[0].raw;
  doc["snapshot_date"] = date;
  doc["interval_start_date"] = previous;
  doc["last_interval_litres"] = litres;
  doc["read_status"] = readStatus;
  if (*lastReadUtc) doc["last_successful_read_utc"] = lastReadUtc;
  else doc["last_successful_read_utc"] = nullptr;
  doc["raw_units_per_m3"] = RAW_UNITS_PER_M3;
  for (unsigned i = 0; i < 3; ++i) {
    char d[11]; MeterData::formatDate(snapshot.records[i].date, d, sizeof(d));
    doc["history"][i]["date"] = d;
    doc["history"][i]["raw_total"] = snapshot.records[i].raw;
  }
  String payload;
  serializeJson(doc, payload);
  ok = publish("state", payload) && ok; // Atomic date + value for consumers needing consistency.
  return ok;
}
static const char* wifiStatusName(int status) {
  switch (status) {
    case WL_IDLE_STATUS: return "idle / connecting";
    case WL_NO_SSID_AVAIL: return "SSID unavailable";
    case WL_SCAN_COMPLETED: return "scan completed";
    case WL_CONNECTED: return "connected";
    case WL_CONNECT_FAILED: return "connection failed";
    case WL_CONNECTION_LOST: return "connection lost";
    case WL_DISCONNECTED: return "disconnected";
    default: return "unknown";
  }
}
static const char* mqttStateName(int state) {
  switch (state) {
    case MQTT_CONNECTION_TIMEOUT: return "broker response timed out";
    case MQTT_CONNECTION_LOST: return "connection lost";
    case MQTT_CONNECT_FAILED: return "network connection failed (check host, port and reachability)";
    case MQTT_DISCONNECTED: return "disconnected";
    case MQTT_CONNECTED: return "connected";
    case MQTT_CONNECT_BAD_PROTOCOL: return "broker rejected protocol version";
    case MQTT_CONNECT_BAD_CLIENT_ID: return "broker rejected client ID";
    case MQTT_CONNECT_UNAVAILABLE: return "broker unavailable";
    case MQTT_CONNECT_BAD_CREDENTIALS: return "broker rejected credentials";
    case MQTT_CONNECT_UNAUTHORIZED: return "broker denied authorization";
    default: return "unknown";
  }
}
static void connectNetwork() {
  static uint32_t wifiAttempt = 0, mqttAttempt = 0;
  static uint32_t mqttAttemptCount = 0;
  static bool mqttWasConnected = false, waitingForWifi = false;
  const bool mqttIsConnected = mqtt.connected();
  if (mqttWasConnected && !mqttIsConnected) {
    Serial.printf("[mqtt] uptime=%lu ms, disconnected: %s (%d)\n",
                  (unsigned long)millis(), mqttStateName(mqtt.state()), mqtt.state());
  }
  mqttWasConnected = mqttIsConnected;
  static int previousStatus = -1;
  const int status = WiFi.status();
  if (status != previousStatus) {
    Serial.printf("[wifi] uptime=%lu ms, status=%s (%d)\n",
                  (unsigned long)millis(), wifiStatusName(status), status);
    previousStatus = status;
    if (status == WL_CONNECTED) {
      Serial.printf("[wifi] SSID=%s, IP=%s, gateway=%s, subnet=%s\n",
                    WiFi.SSID().c_str(), WiFi.localIP().toString().c_str(),
                    WiFi.gatewayIP().toString().c_str(), WiFi.subnetMask().toString().c_str());
      Serial.printf("[wifi] DNS=%s, RSSI=%ld dBm, channel=%d\n",
                    WiFi.dnsIP().toString().c_str(), (long)WiFi.RSSI(), (int)WiFi.channel());
    }
  }
  if (status != WL_CONNECTED) {
    if (!waitingForWifi) {
      Serial.println("[mqtt] waiting for Wi-Fi before connecting to broker");
      waitingForWifi = true;
    }
    if (millis() - wifiAttempt >= 30000) {
      wifiAttempt = millis();
      Serial.printf("[wifi] retrying SSID=%s after 30s; current status=%s\n",
                    WIFI_SSID, wifiStatusName(status));
      const bool accepted = WiFi.reconnect();
      Serial.printf("[wifi] reconnect request %s\n", accepted ? "accepted" : "failed to start");
    }
    return;
  }
  waitingForWifi = false;
  if (mqttIsConnected || millis() - mqttAttempt < 5000) return;
  mqttAttempt = millis();
  Serial.printf("[mqtt] attempt=%lu, broker=%s:%u, client ID=%s, authentication=%s\n",
                (unsigned long)++mqttAttemptCount, MQTT_HOST, (unsigned)MQTT_PORT,
                DEVICE_ID, MQTT_USER ? "username/password configured" : "none");
  const uint32_t connectStarted = millis();
  if (mqtt.connect(DEVICE_ID, MQTT_USER, MQTT_PASS, topic("status").c_str(), 1, true, "offline")) {
    mqttWasConnected = true;
    Serial.printf("[mqtt] connected in %lu ms; base topic=%s; retained state queued\n",
                  (unsigned long)(millis() - connectStarted), BASE_TOPIC);
    Serial.printf("[mqtt] Last Will: topic=%s, payload=offline, QoS=1, retained=true\n",
                  topic("status").c_str());
    pending = true;
  } else {
    Serial.printf("[mqtt] connection failed after %lu ms: %s (%d); attempt interval=5s\n",
                  (unsigned long)(millis() - connectStarted), mqttStateName(mqtt.state()), mqtt.state());
  }
}
void setup() {
  Serial.begin(115200);
  Serial.println("\n[boot] WM20-L NFC -> MQTT");
  Serial.printf("[nfc] GPIO pins: SCK=%u MISO=%u MOSI=%u NSS=%u BUSY=%u RST=%u CE=%d\n",
                NFC_SCK, NFC_MISO, NFC_MOSI, NFC_NSS, NFC_BUSY, NFC_RST, NFC_CE);
  if (NFC_CE >= 0) { pinMode(NFC_CE, OUTPUT); digitalWrite(NFC_CE, LOW); }
  nfc.begin(NFC_SCK, NFC_MISO, NFC_MOSI, NFC_NSS);
  readerOff();
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  Serial.printf("[wifi] connecting to SSID=%s; MAC=%s; retry interval=30s\n",
                WIFI_SSID, WiFi.macAddress().c_str());
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  configTime(0, 0, "pool.ntp.org", "time.cloudflare.com");
  mqtt.setServer(MQTT_HOST, MQTT_PORT);
  mqtt.setKeepAlive(30);
  mqtt.setSocketTimeout(3);
  if (!mqtt.setBufferSize(2048)) Serial.println("[mqtt] buffer allocation failed");
}
void loop() {
  connectNetwork();
  mqtt.loop();
  // NFC collection continues while the network is down; latest valid snapshot is cached in RAM.
  if (firstRead || millis() - lastRead >= nextInterval) readMeter();
  if (mqtt.connected() && millis() - lastPublish >= 5000) {
    lastPublish = millis();
    if (pending) pending = !publishState();
  }
  delay(10);
}
