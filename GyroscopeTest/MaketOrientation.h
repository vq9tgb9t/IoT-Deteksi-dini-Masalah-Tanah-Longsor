#pragma once
#include <Arduino.h>
#include <Preferences.h>
#include "MaketNetwork.h"

struct Tilt {
  float pitch;
  float roll;
};

inline Tilt tiltDifference(Tilt current, Tilt start) {
  return {current.pitch - start.pitch, remainderf(current.roll - start.roll, 360.0f)};
}

class MaketOrientation {
 public:
  void begin() {
    if (storage.begin("kemiringan", false) &&
        storage.getBytesLength("kejadian") == sizeof(saved)) {
      storage.getBytes("kejadian", &saved, sizeof(saved));
    }
  }

  void invalidate() { stableCount = 0; }
  bool active() const { return saved.active; }
  bool closingDanger() const { return waitForDangerToClear; }
  bool muted() const { return saved.muted; }

  void update(Tilt angle, bool valid, float peak, const GyroThresholds &thresholds) {
    const Tilt step = tiltDifference(angle, current);
    current = angle;
    if (valid && peak < 1 && fabsf(step.pitch) < .6f && fabsf(step.roll) < .6f) {
      if (stableCount < 3) ++stableCount;
    } else {
      invalidate();
    }

    if (!saved.ready && stable()) {
      State next = saved;
      next.reference = current;
      next.ready = true;
      persist(next);
    }
    const bool danger = peak >= thresholds.dangerTenths / 10.0f;
    if (valid && !danger) waitForDangerToClear = false;
    if (danger && !saved.active && !waitForDangerToClear) {
      State next = saved;
      ++next.event;
      next.active = true;
      next.muted = next.hasEnd = false;
      next.hasStart = saved.ready;
      next.start = saved.reference;
      // Bunyi tetap wajib saat gerak berbahaya, walau penyimpanan gagal.
      const bool recorded = persist(next);
      if (!recorded) saved = next;
    }
    AlarmCommand command;
    if (!takeAlarmCommand(command) || command.revision <= saved.revision) return;
    result = command.revision;
    accepted = false;
    if (command.event != saved.event || (command.action != 3 && (!stable() || danger))) return;

    State next = saved;
    if (command.action == 1 && saved.active && !saved.muted) {
      next.end = current;
      next.hasEnd = true;
      next.muted = true;
    } else if (command.action == 2 && (!saved.active || saved.muted)) {
      next.reference = current;
      next.ready = true;
    } else if (command.action == 3 && saved.active) {
      if (!saved.hasEnd && valid) {
        next.end = current;
        next.hasEnd = true;
      }
      next.muted = true;
      next.active = false;
    } else {
      return;
    }
    next.revision = command.revision;
    accepted = persist(next);
    if (accepted && command.action == 3) waitForDangerToClear = danger;
  }

  void format(char *buffer, size_t size, bool valid) const {
    char angle[40], reference[40], start[40], end[40];
    formatTilt(angle, current, valid);
    formatTilt(reference, saved.reference, saved.ready);
    formatTilt(start, saved.start, saved.hasStart);
    formatTilt(end, saved.end, saved.hasEnd);
    snprintf(buffer, size,
             "{\"current\":%s,\"reference\":%s,\"start\":%s,\"end\":%s,"
             "\"stable\":%s,\"active\":%s,\"muted\":%s,\"event\":%lu,"
             "\"revision\":%lu,\"result\":%lu,\"accepted\":%s}",
             angle, reference, start, end, valid && stable() ? "true" : "false",
             active() ? "true" : "false", muted() ? "true" : "false",
             (unsigned long)saved.event, (unsigned long)saved.revision,
             (unsigned long)result, accepted ? "true" : "false");
  }

 private:
  struct State {
    Tilt reference, start, end;
    uint32_t event, revision;
    bool ready, hasStart, hasEnd, active, muted;
  } saved{};
  Preferences storage;
  Tilt current{};
  uint8_t stableCount = 0;
  uint32_t result = 0;
  bool accepted = false;
  bool waitForDangerToClear = false;
  bool stable() const { return stableCount >= 3; }

  bool persist(const State &next) {
    if (storage.putBytes("kejadian", &next, sizeof(next)) != sizeof(next)) return false;
    saved = next;
    return true;
  }

  static void formatTilt(char (&buffer)[40], Tilt tilt, bool valid) {
    if (valid) snprintf(buffer, sizeof(buffer), "[%.1f,%.1f]", tilt.pitch, tilt.roll);
    else snprintf(buffer, sizeof(buffer), "null");
  }
};
