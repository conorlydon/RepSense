#include "timing.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"

// Copy/reset one coherent window across both cores. No formatting under the lock.
static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
static Timing window;
static int64_t last_edge;

static void maximum(unsigned *peak, unsigned value) {
  if (value > *peak)
    *peak = value;
}

void record_read(int64_t edge, unsigned wake, bool queued) {
  portENTER_CRITICAL(&lock);
  if (edge >= window.start) {
    if (last_edge) {
      unsigned interval = edge - last_edge;
      if (!window.shortest || interval < window.shortest)
        window.shortest = interval;
      maximum(&window.longest, interval);
      // Estimate missed 10 ms periods from the gap between successful readings.
      if (interval >= 15000)
        window.missed += (interval - 5000) / 10000;
    }
    last_edge = edge;
    window.captured++;
    window.overruns += !queued;
    maximum(&window.wake, wake);
  }
  portEXIT_CRITICAL(&lock);
}

void record_fault(bool i2c, bool outage) {
  portENTER_CRITICAL(&lock);
  window.errors += i2c;
  window.outages += outage;
  portEXIT_CRITICAL(&lock);
}

void record_result(int64_t edge, unsigned processing, unsigned completion,
                   bool rejected, bool changed, bool led) {
  portENTER_CRITICAL(&lock);
  if (edge >= window.start) {
    window.processed++;
    maximum(&window.processing, processing);
    maximum(&window.completion, completion);
    // The 10 ms deadline runs from ISR timestamp through processing and any LED write.
    window.late += completion >= 10000;
    window.rejected += rejected;
    if (changed) {
      maximum(led ? &window.led : &window.off, completion);
      if (led)
        window.rises++;
      else
        window.falls++;
    }
  }
  portEXIT_CRITICAL(&lock);
}

Timing snapshot(bool reset) {
  portENTER_CRITICAL(&lock);
  int64_t now = esp_timer_get_time();
  Timing result = window;
  result.elapsed = now - result.start;
  if (reset) {
    window = (Timing){.start = now};
    last_edge = 0;
  }
  portEXIT_CRITICAL(&lock);
  return result;
}
