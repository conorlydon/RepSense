#pragma once
#include <stdbool.h>
#include <stdint.h>
#define POINTS 122
#define MIN_TRAVEL_M 0.12f
#define START_ACCEL 0.55f
#define TILT_LIMIT 5.f
typedef struct {
  int64_t us;
  float x, y, z, gy;
} Sample; // g, degrees/s
typedef struct {
  int seq, ms, n;
  float peak, low, high;
  int16_t time[POINTS], angle[POINTS];
} Rep;
typedef struct {
  int phase, quiet, cal;
  bool ready, active;
  int64_t last, start, warning;
  float zero, bias, gravity, tilt, v, pos, bottom;
  Rep rep;
} Motion;
void calibrate(Motion *m);
void arm(Motion *m, bool active);
bool step(Motion *m, Sample s);
bool feedback_on(const Motion *m, int64_t now, int64_t pulse_until);
