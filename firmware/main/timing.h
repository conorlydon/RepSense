#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef struct {
  // All times are in microseconds. Wake, processing and completion store worst cases.
  int64_t start, elapsed;
  unsigned captured, processed, shortest, longest, missed, overruns, errors, outages;
  unsigned wake, processing, completion, late, rises, led, falls, off, rejected;
} Timing;

void record_read(int64_t edge, unsigned wake, bool queued);
void record_fault(bool i2c, bool outage);
void record_result(int64_t edge, unsigned processing, unsigned completion,
                   bool rejected, bool changed, bool led);
Timing snapshot(bool reset);
