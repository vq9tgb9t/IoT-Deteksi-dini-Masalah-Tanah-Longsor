#include <Arduino.h>
#include <Preferences.h>
#include <WiFi.h>
#include <atomic>
#include <esp_crt_bundle.h>
#include <freertos/queue.h>
#include <mqtt_client.h>
#include <time.h>
#include "MaketNetwork.h"
#include "MaketConfig.h"

namespace {
constexpr char TOPIC[] = "uas/maket/telemetry";
constexpr char THRESHOLD_TOPIC[] = "uas/maket/maket-wifi/thresholds";
esp_mqtt_client_handle_t client = nullptr;
std::atomic<bool> mqttConnected{false};
Preferences settings;
QueueHandle_t settingsQueue = nullptr;
QueueHandle_t alarmQueue = nullptr;
GyroThresholds thresholds{0, 20, 100};

bool validThresholds(const GyroThresholds &values) {
  return values.revision <= 2147483647 && values.warningTenths >= 1 &&
         values.warningTenths < values.dangerTenths && values.dangerTenths <= 2500;
}

void receiveThresholds(esp_mqtt_event_handle_t message) {
  char payload[64];
  if (!settingsQueue || message->topic_len != sizeof(THRESHOLD_TOPIC) - 1 ||
      memcmp(message->topic, THRESHOLD_TOPIC, sizeof(THRESHOLD_TOPIC) - 1) != 0 ||
      message->data_len <= 0 || message->data_len >= sizeof(payload) ||
      message->data_len != message->total_data_len) {
    return;
  }
  memcpy(payload, message->data, message->data_len);
  payload[message->data_len] = '\0';
  unsigned long revision, event, action;
  int commandLength = 0;
  if (alarmQueue && sscanf(payload, "alarm:%10lu:%10lu:%1lu%n", &revision, &event, &action,
                           &commandLength) == 3 && commandLength == message->data_len &&
      revision > 0 && action >= 1 && action <= 3) {
    const AlarmCommand command{uint32_t(revision), uint32_t(event), uint32_t(action)};
    xQueueOverwrite(alarmQueue, &command);
    return;
  }
  unsigned long warning, danger;
  int consumed = 0;
  if (sscanf(payload, "%10lu:%4lu:%4lu%n", &revision, &warning, &danger, &consumed) != 3 ||
      consumed != message->data_len) {
    return;
  }
  GyroThresholds received{uint32_t(revision), uint32_t(warning), uint32_t(danger)};
  if (validThresholds(received)) {
    xQueueOverwrite(settingsQueue, &received);
  }
}

void mqttEvent(void *, esp_event_base_t, int32_t event, void *data) {
  if (event == MQTT_EVENT_CONNECTED) {
    mqttConnected = true;
    if (esp_mqtt_client_subscribe(client, THRESHOLD_TOPIC, 1) < 0) {
      Serial.println("MQTT: gagal berlangganan ambang");
    }
    Serial.println("MQTT: EMQX terhubung");
  } else if (event == MQTT_EVENT_DATA) {
    receiveThresholds(static_cast<esp_mqtt_event_handle_t>(data));
  } else if (event == MQTT_EVENT_DISCONNECTED) {
    mqttConnected = false;
    Serial.println("MQTT: EMQX terputus");
  } else if (event == MQTT_EVENT_ERROR) {
    auto info = static_cast<esp_mqtt_event_handle_t>(data)->error_handle;
    Serial.printf("MQTT: gagal terhubung (TLS=0x%x, detail=0x%x, socket=%d)\n",
                  info->esp_tls_last_esp_err, info->esp_tls_stack_err, info->esp_transport_sock_errno);
  }
}
}

void startMaketWifi() {
  if (settings.begin("maket", false)) {
    GyroThresholds saved;
    if (settings.getBytesLength("gyro") == sizeof(saved) &&
        settings.getBytes("gyro", &saved, sizeof(saved)) == sizeof(saved) && validThresholds(saved)) {
      thresholds = saved;
    }
    settingsQueue = xQueueCreate(1, sizeof(GyroThresholds));
  }
  alarmQueue = xQueueCreate(1, sizeof(AlarmCommand));
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.onEvent([](arduino_event_id_t, arduino_event_info_t info) {
    Serial.printf("Wi-Fi: alasan putus %u\n", info.wifi_sta_disconnected.reason);
  }, ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
}

void serviceMaketNetwork() {
  GyroThresholds received;
  if (settingsQueue && xQueueReceive(settingsQueue, &received, 0) == pdTRUE &&
      received.revision > thresholds.revision) {
    if (settings.putBytes("gyro", &received, sizeof(received)) == sizeof(received)) {
      thresholds = received;
      Serial.printf("MQTT: ambang diterapkan (revisi %u)\n", unsigned(thresholds.revision));
    } else {
      Serial.println("MQTT: gagal menyimpan ambang");
    }
  }
  static bool hadWifi = false;
  static uint32_t lastRetry = millis();
  const uint32_t now = millis();
  if (WiFi.status() != WL_CONNECTED) {
    if (hadWifi) {
      Serial.println("Wi-Fi: terputus");
      hadWifi = false;
    }
    if (now - lastRetry >= 15000) {
      lastRetry = now;
      Serial.printf("Wi-Fi: mencoba ulang (status %d)\n", WiFi.status());
      WiFi.reconnect();
    }
    return;
  }
  if (!hadWifi) {
    hadWifi = true;
    Serial.printf("Wi-Fi: terhubung, IP %s\n", WiFi.localIP().toString().c_str());
    configTime(0, 0, "time.cloudflare.com", "pool.ntp.org");
  }
  if (!MQTT_WSS_URI[0] || client || time(nullptr) < 1700000000 || now - lastRetry < 2000) {
    return;
  }
  lastRetry = now;

  esp_mqtt_client_config_t config{};
  config.broker.address.uri = MQTT_WSS_URI;
  config.broker.verification.crt_bundle_attach = esp_crt_bundle_attach;
  config.credentials.username = MQTT_WSS_USERNAME;
  config.credentials.authentication.password = MQTT_WSS_PASSWORD;
  config.outbox.limit = 4096;
  client = esp_mqtt_client_init(&config);
  if (!client) {
    return;
  }
  if (esp_mqtt_client_register_event(client, MQTT_EVENT_ANY, mqttEvent, nullptr) != ESP_OK ||
      esp_mqtt_client_start(client) != ESP_OK) {
    esp_mqtt_client_destroy(client);
    client = nullptr;
    Serial.println("MQTT: gagal memulai klien");
  }
}

const GyroThresholds &maketThresholds() {
  return thresholds;
}

bool takeAlarmCommand(AlarmCommand &command) {
  return alarmQueue && xQueueReceive(alarmQueue, &command, 0) == pdTRUE;
}

void publishMaketReading(int soil, int rain, unsigned rainSeconds, const float (&gyro)[3],
                         const char *condition, const char *status, const char *orientation) {
  if (!mqttConnected || WiFi.status() != WL_CONNECTED) {
    return;
  }
  char payload[850];
  const int length = snprintf(payload, sizeof(payload),
    "{\"device_id\":\"maket-wifi\",\"simulation\":true,\"status\":\"%s\","
    "\"sensors\":{\"soil_adc\":%d,\"rain_adc\":%d,\"rain_wet_seconds\":%u,\"soil_condition\":\"%s\","
    "\"gyro_dps\":{\"x\":%.1f,\"y\":%.1f,\"z\":%.1f}},"
    "\"thresholds\":{\"revision\":%u,\"warning_tenths\":%u,\"danger_tenths\":%u},\"orientation\":%s}",
    status, soil, rain, rainSeconds, condition, gyro[0], gyro[1], gyro[2],
    unsigned(thresholds.revision), unsigned(thresholds.warningTenths), unsigned(thresholds.dangerTenths), orientation);
  if (length > 0 && length < sizeof(payload)) {
    esp_mqtt_client_enqueue(client, TOPIC, payload, length, 0, 0, true);
  }
}
