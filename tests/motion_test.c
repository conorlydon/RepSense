// Synthetic 100 Hz pole motion. Positive acceleration is upward.
#include "motion.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
static Motion m;
static int64_t now;
static int events;
static int warning_samples;
static float pitch;
static void samples(int n, float accel, float target) {
  for (int i = 0; i < n; i++) {
    float change = fmaxf(-.2f, fminf(.2f, target - pitch));
    pitch += change;
    now += 10000;
    float rad = pitch * .017453293f, g = 1 + accel / 9.80665f;
    Sample s = {now, g * sinf(rad), 0, g * cosf(rad), -change * 100};
    bool completed = step(&m, s);
    events += completed;
    if (completed) {
      assert(feedback_on(&m, now, now + 150000));
      assert(!feedback_on(&m, now + 150000, now + 150000));
    }
    if (feedback_on(&m, now, 0))
      warning_samples++;
  }
}
static void stroke(int ticks, int pause, float tilt) {
  samples(60, 0, 0);
  samples(ticks, -2, tilt);
  samples(ticks, 2, tilt);
  samples(pause, 0, tilt);
  samples(ticks, 2, 0);
  samples(ticks, -2, 0);
  samples(50, 0, 0);
}
static void print_rep(void) {
  Rep *r = &m.rep;
  printf("{\"seq\":1,\"ms\":%d,\"peak\":%.2f,\"high\":%.2f,\"low\":%.2f,"
         "\"trace\":[",
         r->ms, r->peak, r->high, r->low);
  for (int i = 0; i < r->n; i++)
    printf("%s[%d,%.2f]", i ? "," : "", r->time[i], r->angle[i] / 100.);
  puts("]}");
}
int main(void) {
  calibrate(&m);
  samples(110, 0, 0);
  assert(m.ready);
  samples(50, 2, 0);
  samples(50, -2, 0);
  assert(events == 0); // unrack while stopped
  arm(&m, true);
  stroke(35, 0, 0);
  assert(events == 1 && m.rep.ms >= 1390 && m.rep.ms <= 1420 &&
         m.rep.peak < .1);
  print_rep();
  stroke(35, 300, 8);
  assert(events == 2 && m.rep.ms >= 4390 && m.rep.ms <= 4420 &&
         m.rep.high > 7.5);
  assert(warning_samples > 200);
  print_rep();
  stroke(12, 0, 0);
  assert(events == 2); // partial
  samples(1300, 0, 0);
  stroke(35, 1300, 0);
  assert(events == 2); // timeout
  arm(&m, false);
  stroke(35, 0, 0);
  assert(events == 2); // rack after stop
  puts("PASS synthetic: clean, tilted paused, partial, timeout, unrack and "
       "rack");
}