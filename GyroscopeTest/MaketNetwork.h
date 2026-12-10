#pragma once
#include <stdint.h>

struct GyroThresholds {
  uint32_t revision;
  uint32_t warningTenths;
  uint32_t dangerTenths;
};

struct AlarmCommand {
  uint32_t revision;
  uint32_t event;
  uint32_t action;
};

bool takeAlarmCommand(AlarmCommand &command);
void startMaketWifi();
void serviceMaketNetwork();
const GyroThresholds &maketThresholds();
void publishMaketReading(int soil, int rain, unsigned rainSeconds, const float (&gyro)[3],
                         const char *condition, const char *status, const char *orientation);
