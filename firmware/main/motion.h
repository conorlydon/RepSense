#pragma once
#include <stdbool.h>
#include <stdint.h>
#define POINTS 122
#define START_QUIET_SAMPLES 40
#define CURL_START_ANGLE 6.f
#define CURL_PEAK_ANGLE 25.f
#define CURL_TURN_ANGLE 7.f
#define CURL_BOTTOM_ANGLE 8.f
#define TILT_LIMIT 5.f
typedef enum { BENCH_PRESS, BACK_SQUAT, BICEP_CURL } Exercise;
typedef enum {
  REP_NONE, REP_COUNTED, REP_SHALLOW, REP_NO_REVERSAL, REP_NO_RETURN, REP_GAP
} RepOutcome;
typedef struct {
  int64_t us;
  float x, y, z, gy, gx, gz;
} Sample; // g, degrees/s
typedef struct {
  int seq, ms, n;
  float peak, low, high;
  // Trace points pair elapsed milliseconds with tilt in hundredths of a degree.
  int16_t time[POINTS], angle[POINTS];
} Rep;
typedef enum { Z_UP, X_UP, X_DOWN, Y_UP, Y_DOWN } Mount;
typedef struct {
  Mount mount;
  // Rep phases are 0 waiting, 1 moving away and 2 returning.
  int phase, quiet, cal;
  Exercise exercise;
  RepOutcome outcome;
  bool ready, active, curl_uses_angle, curl_angle_lock;
  int64_t last, start, warning, next_count_us;
  float zero, bias, gravity, rest_g, tilt, accel, v, pos, furthest;
  float bias_x, bias_z, up_x, up_y, up_z;
  float curl_start_x, curl_start_y, curl_start_z, curl_angle, curl_peak;
  Rep rep;
} Motion;
void calibrate(Motion *m);
void arm(Motion *m, bool active);
float min_travel(Exercise exercise);
float start_accel(Exercise exercise);
bool step(Motion *m, Sample s);
bool feedback_on(const Motion *m, int64_t now, int64_t pulse_until);
