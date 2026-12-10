#include <Wire.h>
#include <algorithm>
#include <atomic>
#include "SoilModel.h"
#include "MaketNetwork.h"
#include "MaketConfig.h"
#include "RainTimer.h"
#include "MaketOrientation.h"
#include "esp32-hal-alloc-bt-classic-mem.h"
#include "esp_a2dp_api.h"
#include "esp_a2dp_legacy_api.h"

constexpr int MPU_SDA_PIN = 21;
constexpr int MPU_SCL_PIN = 22;
constexpr int SOIL_PIN = 34;
constexpr int RAIN_PIN = 35;
constexpr int BUZZER_PIN = 13;
constexpr int RAIN_WET_ADC = 2924;
constexpr uint8_t ACCEL_X_HIGH = 0x3B;
MaketOrientation orientation;
constexpr uint8_t WHO_AM_I = 0x75;
constexpr uint8_t POWER_MANAGEMENT = 0x6B;
constexpr uint8_t GYRO_CONFIG = 0x1B;
constexpr uint8_t GYRO_X_HIGH = 0x43;
constexpr float COUNTS_PER_DPS = 131.0f;
constexpr int BASELINE_SAMPLES = 100;
constexpr int SAMPLES_PER_REPORT = 10;
constexpr uint32_t GYRO_RETRY_MS = 2000;
constexpr uint32_t BLUETOOTH_TIMEOUT_MS = 15000;
constexpr uint32_t BLUETOOTH_RETRY_MS = 3000;

esp_bd_addr_t speakerAddress = MAKET_SPEAKER_MAC;
std::atomic<esp_a2d_connection_state_t> speakerState{ESP_A2D_CONNECTION_STATE_DISCONNECTED};
std::atomic<bool> a2dpReady{false};
bool bluetoothActive = false;
bool bluetoothStopping = false;
uint32_t bluetoothIdleSince = 0;
uint32_t lastConnectionAttempt = 0;
uint32_t bluetoothStopStarted = 0;

uint8_t sensorAddress = 0;
float zeroRate[3] = {};

bool readRegisters(uint8_t address, uint8_t reg, uint8_t *values, size_t count) {
  Wire.beginTransmission(address);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0 || Wire.requestFrom(address, count) != count) {
    return false;
  }
  for (size_t index = 0; index < count; ++index) {
    values[index] = Wire.read();
  }
  return true;
}

bool writeRegister(uint8_t reg, uint8_t value) {
  Wire.beginTransmission(sensorAddress);
  Wire.write(reg);
  Wire.write(value);
  uint8_t actual;
  return Wire.endTransmission() == 0 &&
         readRegisters(sensorAddress, reg, &actual, 1) && actual == value;
}

bool readGyroscope(float rates[3]) {
  uint8_t raw[6];
  if (!readRegisters(sensorAddress, GYRO_X_HIGH, raw, sizeof(raw))) {
    return false;
  }
  for (int axis = 0; axis < 3; ++axis) {
    const uint16_t word = (uint16_t(raw[2 * axis]) << 8) | raw[2 * axis + 1];
    rates[axis] = int16_t(word) / COUNTS_PER_DPS;
  }
  return true;
}

bool readTilt(Tilt &tilt) {
  uint8_t raw[6];
  if (!readRegisters(sensorAddress, ACCEL_X_HIGH, raw, sizeof(raw))) return false;
  float axes[3];
  for (int axis = 0; axis < 3; ++axis) {
    axes[axis] = int16_t((uint16_t(raw[2 * axis]) << 8) | raw[2 * axis + 1]) / 16384.0f;
  }
  const float x = axes[0], y = axes[1], z = axes[2];
  const float gravity = sqrtf(x*x + y*y + z*z);
  if (gravity < .85f || gravity > 1.15f) return false;
  tilt = {atan2f(-x, hypotf(y, z)) * RAD_TO_DEG, atan2f(y, z) * RAD_TO_DEG};
  return true;
}

enum class AlarmStatus { Safe, Warning, Danger, GyroFault };
void serviceBuzzer(AlarmStatus status, uint32_t now);
bool calibrate(AlarmStatus alarm);

bool calibrate(AlarmStatus alarm) {
  Serial.println("CALIBRATION: keep the sensor still for 2 seconds");
  float sum[3] = {};
  float low[3] = {250, 250, 250};
  float high[3] = {-250, -250, -250};
  for (int sample = 0; sample < BASELINE_SAMPLES; ++sample) {
    float rates[3];
    if (!readGyroscope(rates)) {
      sensorAddress = 0;
      Serial.println("ERROR: MPU6050 gagal dibaca saat kalibrasi; akan dicoba ulang");
      return false;
    }
    for (int axis = 0; axis < 3; ++axis) {
      sum[axis] += rates[axis];
      low[axis] = min(low[axis], rates[axis]);
      high[axis] = max(high[axis], rates[axis]);
    }
    serviceBluetoothAudio(millis());
    serviceBuzzer(alarm, millis());
    delay(20);
  }
  for (int axis = 0; axis < 3; ++axis) {
    if (high[axis] - low[axis] > 5.0f) {
      Serial.println("ERROR: kalibrasi MPU6050 tidak stabil; diamkan sensor untuk percobaan berikutnya");
      return false;
    }
  }
  for (int axis = 0; axis < 3; ++axis) {
    zeroRate[axis] = sum[axis] / BASELINE_SAMPLES;
  }
  Serial.printf("BASELINE dps X=%.2f Y=%.2f Z=%.2f\n", zeroRate[0], zeroRate[1], zeroRate[2]);
  return true;
}

bool calibrated = false;

int medianAdc(const int (&values)[SAMPLES_PER_REPORT]) {
  int sorted[SAMPLES_PER_REPORT];
  std::copy(std::begin(values), std::end(values), sorted);
  std::sort(std::begin(sorted), std::end(sorted));
  const int middle = SAMPLES_PER_REPORT / 2;
  return lrintf((sorted[middle - 1] + sorted[middle]) / 2.0f);
}

void serviceBuzzer(AlarmStatus status, uint32_t now) {
  static AlarmStatus previous = AlarmStatus::Safe;
  static uint32_t started = 0;
  if (status != previous) {
    previous = status;
    started = now;
  }
  const uint32_t elapsed = now - started;
  const uint32_t faultPhase = elapsed % 2000;
  const bool faultSound = faultPhase < 180 || (faultPhase >= 360 && faultPhase < 540);
  const bool sound = status == AlarmStatus::Danger ? elapsed % 300 < 150
                    : status == AlarmStatus::GyroFault ? faultSound
                    : status == AlarmStatus::Warning && elapsed % 1500 < 150;
  digitalWrite(BUZZER_PIN, sound ? HIGH : LOW);
}

int32_t fillBluetoothTone(uint8_t *buffer, int32_t length) {
  constexpr float fullTurn = 6.283185307f;
  constexpr float phaseStep = fullTurn * 440.0f / 44100.0f;
  static float phase = 0;
  if (length <= 0) {
    phase = 0;
    return 0;
  }
  int32_t offset = 0;
  for (; offset + 4 <= length; offset += 4) {
    const int16_t sample = sinf(phase) * 12000.0f;
    const int16_t stereoFrame[] = {sample, sample};
    memcpy(buffer + offset, stereoFrame, sizeof(stereoFrame));
    phase += phaseStep;
    if (phase >= fullTurn) {
      phase -= fullTurn;
    }
  }
  return offset;
}

void onBluetoothAudioEvent(esp_a2d_cb_event_t event, esp_a2d_cb_param_t *data) {
  if (event == ESP_A2D_CONNECTION_STATE_EVT) {
    const auto state = data->conn_stat.state;
    if (speakerState.exchange(state) != state) {
      if (state == ESP_A2D_CONNECTION_STATE_CONNECTED) {
        Serial.println("A2DP ACOME A5 CONNECTED");
        esp_a2d_media_ctrl(ESP_A2D_MEDIA_CTRL_CHECK_SRC_RDY);
      } else if (state == ESP_A2D_CONNECTION_STATE_DISCONNECTED) {
        Serial.println("A2DP ACOME A5 DISCONNECTED");
      }
    }
  } else if (event == ESP_A2D_PROF_STATE_EVT) {
    a2dpReady = data->a2d_prof_stat.init_state == ESP_A2D_INIT_SUCCESS;
  } else if (event == ESP_A2D_MEDIA_CTRL_ACK_EVT &&
             data->media_ctrl_stat.cmd == ESP_A2D_MEDIA_CTRL_CHECK_SRC_RDY &&
             data->media_ctrl_stat.status == ESP_A2D_MEDIA_CTRL_ACK_SUCCESS) {
    esp_a2d_media_ctrl(ESP_A2D_MEDIA_CTRL_START);
  } else if (event == ESP_A2D_AUDIO_STATE_EVT && data->audio_stat.state == ESP_A2D_AUDIO_STATE_STARTED) {
    Serial.println("A2DP TEST TONE STARTED");
  }
}

void stopBluetoothAudio() {
  btBluedroidHostRelease();
  btBluedroidHostFinalize();
  bluetoothActive = false;
  Serial.println(btStarted() ? "ERROR: Bluetooth controller still active" : "A2DP OFF");
}

void startBluetoothAudio() {
  if (!btBluedroidHostAcquire()) {
    Serial.println("ERROR: Bluetooth startup failed");
    return;
  }
  if (esp_a2d_register_callback(onBluetoothAudioEvent) != ESP_OK ||
      esp_a2d_source_register_data_callback(fillBluetoothTone) != ESP_OK ||
      esp_a2d_source_init() != ESP_OK) {
    Serial.println("ERROR: A2DP initialization failed");
    stopBluetoothAudio();
    return;
  }
  bluetoothIdleSince = millis();
  lastConnectionAttempt = bluetoothIdleSince - BLUETOOTH_RETRY_MS;
  bluetoothActive = true;
  Serial.println("A2DP ACOME A5 WAITING (15000 ms)");
}

void serviceBluetoothAudio(uint32_t now) {
  if (!bluetoothActive) {
    return;
  }
  if (bluetoothStopping) {
    if (!a2dpReady || now - bluetoothStopStarted >= 2000) {
      stopBluetoothAudio();
    }
    return;
  }
  const auto state = speakerState.load();
  if (state == ESP_A2D_CONNECTION_STATE_CONNECTED) {
    bluetoothIdleSince = now;
    return;
  }
  if (now - bluetoothIdleSince >= BLUETOOTH_TIMEOUT_MS) {
    Serial.println("A2DP TIMEOUT (15000 ms without connection)");
    if (esp_a2d_source_deinit() == ESP_OK) {
      bluetoothStopping = true;
      bluetoothStopStarted = now;
    } else {
      stopBluetoothAudio();
    }
    return;
  }
  if (a2dpReady && state == ESP_A2D_CONNECTION_STATE_DISCONNECTED &&
      now - lastConnectionAttempt >= BLUETOOTH_RETRY_MS) {
    lastConnectionAttempt = now;
    if (esp_a2d_source_connect(speakerAddress) == ESP_OK) {
      Serial.println("A2DP ACOME A5 CONNECTING");
    }
  }
}

bool setupSensors() {
  static bool busReady = false;
  if (!busReady) {
    busReady = Wire.begin(MPU_SDA_PIN, MPU_SCL_PIN);
    if (!busReady) {
      Serial.println("ERROR: inisialisasi I2C gagal; akan dicoba ulang");
      return false;
    }
  }
  if (sensorAddress != 0) {
    return true;
  }
  for (uint8_t address = 0x68; address <= 0x69; ++address) {
    uint8_t identity;
    if (readRegisters(address, WHO_AM_I, &identity, 1) && identity == 0x68) {
      sensorAddress = address;
      break;
    }
  }
  if (sensorAddress == 0) {
    Serial.println("ERROR: MPU6050 tidak ditemukan; akan dicoba ulang");
    return false;
  }
  if (!writeRegister(POWER_MANAGEMENT, 0x01) || !writeRegister(GYRO_CONFIG, 0x00)) {
    Serial.println("ERROR: konfigurasi MPU6050 gagal; akan dicoba ulang");
    sensorAddress = 0;
    return false;
  }
  delay(200);
  return true;
}

void setup() {
  pinMode(BUZZER_PIN, OUTPUT);
  digitalWrite(BUZZER_PIN, LOW);
  Serial.begin(115200);
  analogReadResolution(12);
  delay(1500);
  orientation.begin();
  const auto startupAlarm = orientation.active() && !orientation.muted() ? AlarmStatus::Danger : AlarmStatus::Safe;
  calibrated = setupSensors() && calibrate(startupAlarm);
  startMaketWifi();
  if (ENABLE_BLUETOOTH_SPEAKER) startBluetoothAudio();
}

void loop() {
  static float peakRate[3] = {};
  static int soilSamples[SAMPLES_PER_REPORT];
  static int rainSamples[SAMPLES_PER_REPORT];
  static RainTimer rainTimer;
  static int reportSamples = 0;
  static uint32_t lastGyroAttempt = millis();
  static bool warningActive = false;
  const unsigned long now = millis();
  serviceBluetoothAudio(now);
  serviceMaketNetwork();
  const int soil = analogRead(SOIL_PIN);
  const int rain = analogRead(RAIN_PIN);
  Serial.printf("ADC mentah  Soil (GPIO%d)=%d  Rain (GPIO%d)=%d  t_ms=%lu\n",
                SOIL_PIN, soil, RAIN_PIN, rain, now);
  const bool manualCalibration = Serial.read() == 'c';
  if (manualCalibration || (!calibrated && now - lastGyroAttempt >= GYRO_RETRY_MS)) {
    reportSamples = 0;
    orientation.invalidate();
    const auto recoveryAlarm = orientation.active() ? (orientation.muted() ? AlarmStatus::Safe : AlarmStatus::Danger) : AlarmStatus::GyroFault;
    serviceBuzzer(recoveryAlarm, millis());
    calibrated = setupSensors() && calibrate(recoveryAlarm);
    lastGyroAttempt = millis();
    return;
  }
  if (calibrated) {
    float rates[3];
    if (readGyroscope(rates)) {
      soilSamples[reportSamples] = soil;
      rainSamples[reportSamples] = rain;
      for (int axis = 0; axis < 3; ++axis) {
        const float rate = rates[axis] - zeroRate[axis];
        if (reportSamples == 0 || fabsf(rate) > fabsf(peakRate[axis])) {
          peakRate[axis] = rate;
        }
      }
      if (++reportSamples == SAMPLES_PER_REPORT) {
        Serial.printf("Puncak gyro (dps)  X=%+6.1f  Y=%+6.1f  Z=%+6.1f\n",
                      peakRate[0], peakRate[1], peakRate[2]);
        const float peakDps = roundf(10 * max(fabsf(peakRate[0]),
                                              max(fabsf(peakRate[1]), fabsf(peakRate[2])))) / 10;
        const auto &thresholds = maketThresholds();
        Tilt angle{};
        const bool tiltValid = readTilt(angle);
        orientation.update(angle, tiltValid, peakDps, thresholds);
        char orientationPayload[430];
        orientation.format(orientationPayload, sizeof(orientationPayload), tiltValid);
        const int medianSoil = medianAdc(soilSamples);
        const int medianRain = medianAdc(rainSamples);
        const int soilIndex = (100 * (4095 - medianSoil) + 4094) / 4095;
        const SoilCondition condition = SOIL_BY_INDEX[soilIndex];
        const bool gyroWarning = peakDps >= thresholds.warningTenths / 10.0f;
        const bool rainWet = medianRain < RAIN_WET_ADC;
        const unsigned rainSeconds = rainTimer.update(rainWet, millis());
        warningActive = gyroWarning || rainSeconds >= 120 || condition == SoilCondition::Wet;
        const char *soilLabel = condition == SoilCondition::Wet ? "basah"
                              : condition == SoilCondition::Moist ? "lembap" : "kering";
        const char *status = orientation.active() ? "bahaya" : warningActive ? "waspada" : "aman";
        Serial.printf("Model tanah=%s | Status=%s\n", soilLabel, status);
        Serial.printf("Indikator: gyro=%.1f dps | pelat=%s\n",
                      peakDps, rainWet ? "basah" : "kering");
        publishMaketReading(medianSoil, medianRain, rainSeconds, peakRate, soilLabel, status, orientationPayload);
        reportSamples = 0;
      }
    } else {
      reportSamples = 0;
      orientation.invalidate();
      calibrated = false;
      sensorAddress = 0;
      lastGyroAttempt = millis();
      Serial.println("ERROR: MPU6050 terputus; akan dicoba ulang");
    }
  }
  serviceBuzzer(orientation.active() ? (orientation.muted() ? AlarmStatus::Safe : AlarmStatus::Danger) :
                !calibrated ? AlarmStatus::GyroFault :
                warningActive && !orientation.closingDanger() ? AlarmStatus::Warning : AlarmStatus::Safe, millis());
  delay(100);
}
