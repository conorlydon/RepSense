#pragma once
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "motion.h"
enum Operation { STATUS, CAL, START, STOP, TEST_INT };
#define ACCEL_POINTS 32
typedef struct {
  uint32_t ms;
  int16_t x, y, z;
} AccelPoint; // milligravity
typedef struct {
  uint32_t id;
  enum Operation op;
  Exercise exercise;
  // Last rep sequence received by the phone. Zero requests the first rep.
  int after;
  bool wants_accel;
  uint32_t after_accel;
  float kg;
} Command;
typedef struct {
  // Boot and set IDs tell the phone when to restart history retrieval.
  uint32_t id, boot, outages;
  int set, count, first, phase;
  Exercise exercise;
  bool active, ready, cal, gap, online;
  float kg, tilt;
  const char *error;
  Rep rep;
  bool has_accel;
  uint32_t accel_seq, accel_count;
  AccelPoint accel_points[ACCEL_POINTS];
  Sample latest;
  float accel, depth_cm, return_cm;
  float curl_angle, curl_peak;
  bool curl_uses_angle;
  int quiet;
  RepOutcome outcome;
} Reply;
extern QueueHandle_t commands, replies;
void host_start(void);
