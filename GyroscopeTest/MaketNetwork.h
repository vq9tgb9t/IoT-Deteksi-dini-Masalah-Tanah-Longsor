#pragma once
#include <stdint.h>

struct GyroThresholds {
  uint32_t revision;
  uint32_t warningTenths;
  uint32_t dangerTenths;
};

void startMaketWifi();
void serviceMaketNetwork();
const GyroThresholds &maketThresholds();
void publishMaketReading(int soil, int rain, const float (&gyro)[3],
                         const char *condition, const char *status);
