#pragma once
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "motion.h"
enum Operation { STATUS, CAL, START, STOP };
typedef struct {
  uint32_t id;
  enum Operation op;
  int after;
  float kg;
} Command;
typedef struct {
  uint32_t id, boot;
  int set, count, first;
  bool active, ready, cal, gap;
  float kg;
  const char *error;
  Rep rep;
} Reply;
extern QueueHandle_t commands, replies;
void host_start(void);