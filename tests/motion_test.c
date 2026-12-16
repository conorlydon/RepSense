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
    Sample s = {now, g * sinf(rad), 0, g * cosf(rad), -change * 100, 0, 0};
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
static void continuous_set(Exercise exercise, float rest_shift) {
  Motion detector = {0};
  int64_t us = 0;
  calibrate(&detector);
  for (int i = 0; i < 110; i++)
    step(&detector, (Sample){us += 10000, 0, 0, .956f, 1.6f, 0, 0});
  assert(detector.ready);
  detector.exercise = exercise;
  arm(&detector, true);
  float rest = .956f + rest_shift;
  for (int i = 0; i < 80; i++)
    assert(!step(&detector, (Sample){us += 10000, 0, 0, rest, 1.6f, 0, 0}));

  // A 22 cm descent and return at two seconds per leg, linked without a pause.
  const float pi = 3.14159265f, accel = .22f * pi * pi / 8;
  int completed = 0;
  for (int i = 0; i < 1200; i++) {
    float a = -accel * cosf(pi * (i % 400 + .5f) / 200);
    completed += step(&detector, (Sample){us += 10000, 0, 0, rest + a / 9.80665f, 1.6f, 0, 0});
  }
  for (int i = 0; i < 80; i++)
    completed += step(&detector, (Sample){us += 10000, 0, 0, rest, 1.6f, 0, 0});
  assert(completed == 3);
}
static void curl_arc(Exercise exercise, int expected) {
  Motion detector = {0};
  int64_t us = 0;
  calibrate(&detector);
  for (int i = 0; i < 110; i++)
    step(&detector, (Sample){us += 10000, 0, 0, .956f, 1.6f, 0, 0});
  assert(detector.ready);
  detector.exercise = exercise;
  arm(&detector, true);
  for (int i = 0; i < 80; i++)
    step(&detector, (Sample){us += 10000, 0, 0, .956f, 1.6f, 0, 0});

  // A 30 cm arm radius, with the sensor rolling about the shaft as the bar arcs.
  const float pi = 3.14159265f, radius = .30f, sweep = 2.25f, base = .15f;
  int completed = 0;
  for (int rep = 0; rep < 3; rep++) {
    for (int i = 0; i < 200; i++) {
      float t = i * .01f;
      float roll = .5f * sweep * (1 - cosf(pi * t));
      float velocity = .5f * sweep * pi * sinf(pi * t);
      float accel = .5f * sweep * pi * pi * cosf(pi * t);
      float theta = base + roll;
      float y = radius * (-sinf(theta) * velocity * velocity + cosf(theta) * accel) / 9.80665f;
      float z = .956f + radius * (cosf(theta) * velocity * velocity + sinf(theta) * accel) / 9.80665f;
      Sample sample = {us += 10000, 0, cosf(roll) * y + sinf(roll) * z,
                       -sinf(roll) * y + cosf(roll) * z, 1.6f, velocity * 57.29578f, 0};
      completed += step(&detector, sample);
      if (exercise == BICEP_CURL && i == 100)
        assert(completed == rep); // only the first half has occurred
    }
    for (int i = 0; i < 45; i++)
      completed += step(&detector, (Sample){us += 10000, 0, 0, .956f, 1.6f, 0, 0});
  }
  assert(completed == expected);
}
static void curl_angle_wave(float sweep, int expected) {
  Motion detector = {.exercise = BICEP_CURL};
  int64_t us = 0;
  calibrate(&detector);
  for (int i = 0; i < 110; i++)
    step(&detector, (Sample){us += 10000, 0, 0, .956f, 1.6f, 0, 0});
  assert(detector.ready);
  arm(&detector, true);
  for (int i = 0; i < 80; i++)
    assert(!step(&detector, (Sample){us += 10000, 0, 0, .956f, 1.6f, 0, 0}));

  // An angular wave with no detectable linear acceleration, repeated without a pause.
  const float omega = 3.14159265f / 2;
  int completed = 0;
  for (int i = 0; i < 1200; i++) {
    float t = .01f * (i % 400);
    float roll = .5f * sweep * (1 - cosf(omega * t));
    float rate = .5f * sweep * omega * sinf(omega * t) * 57.29578f;
    Sample sample = {us += 10000, 0, .956f * sinf(roll), .956f * cosf(roll), 1.6f, rate, 0};
    completed += step(&detector, sample);
    if (expected && i % 400 == 200) {
      assert(detector.phase == 1 && detector.curl_uses_angle && completed == i / 400);
      assert(detector.curl_peak > 65.f);
    }
    if (expected && i % 400 == 260)
      assert(detector.phase == 2 && completed == i / 400);
  }
  assert(completed == expected);
}
static void curl_without_rotation(void) {
  Motion detector = {.exercise = BICEP_CURL};
  int64_t us = 0;
  calibrate(&detector);
  for (int i = 0; i < 110; i++)
    step(&detector, (Sample){us += 10000, 0, 0, .956f, 1.6f, 0, 0});
  arm(&detector, true);
  for (int i = 0; i < 80; i++)
    assert(!step(&detector, (Sample){us += 10000, 0, 0, .956f, 1.6f, 0, 0}));

  int completed = 0;
  for (int i = 0; i < 400; i++) {
    float a = .20f * cosf(3.14159265f * (i + .5f) / 200);
    completed += step(&detector, (Sample){us += 10000, 0, 0, .956f + a / 9.80665f, 1.6f, 0, 0});
  }
  for (int i = 0; i < 45; i++)
    completed += step(&detector, (Sample){us += 10000, 0, 0, .956f, 1.6f, 0, 0});
  assert(completed == 1);
}
static void edge_mount(bool x_vertical, int sign) {
  Motion detector = {0};
  calibrate(&detector);
  Sample s = {.x = x_vertical ? sign : 0, .y = x_vertical ? 0 : sign};
  for (int i = 0; i < 110; i++) {
    s.us += 10000;
    step(&detector, s);
  }
  assert(detector.ready && fabsf(detector.tilt) < .01f);
  // Raise the right end by 10 degrees in half a second.
  s.gz = x_vertical ? -20 * sign : 20 * sign;
  for (int i = 1; i <= 50; i++) {
    float angle = i * .2f * .017453293f;
    s.x = x_vertical ? sign * cosf(angle) : sinf(angle);
    s.y = x_vertical ? sinf(angle) : sign * cosf(angle);
    s.us += 10000;
    step(&detector, s);
  }
  assert(fabsf(detector.tilt - 10) < .05f);
  // A different axis becoming vertical during motion must not change the mount.
  Mount initial = detector.mount;
  step(&detector, (Sample){.us = s.us + 10000, .z = 1});
  assert(detector.mount == initial);
}

int main(void) {
  edge_mount(true, 1);
  edge_mount(true, -1);
  edge_mount(false, 1);
  edge_mount(false, -1);
  continuous_set(BENCH_PRESS, -.004f);
  continuous_set(BENCH_PRESS, .004f);
  continuous_set(BACK_SQUAT, .004f);
  curl_arc(BICEP_CURL, 3);
  curl_arc(BENCH_PRESS, 0);
  curl_angle_wave(1.25f, 3);
  curl_angle_wave(.25f, 0);
  curl_without_rotation();
  Motion bench = {0};
  calibrate(&bench);
  for (int i = 1; i <= 110; i++)
    step(&bench, (Sample){i * 10000, -.007f, .012f, -.956f, 1.6f, 0, 0});
  assert(!bench.ready);
  for (int i = 111; i <= 220; i++)
    step(&bench, (Sample){i * 10000, -.007f, .012f, .956f, 1.6f, 0, 0});
  assert(bench.ready && fabsf(bench.gravity - .956f) < .001f);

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
  assert(events == 2 && m.outcome == REP_SHALLOW);
  samples(1300, 0, 0);
  stroke(35, 1300, 0);
  assert(events == 2 && m.outcome == REP_NO_REVERSAL);
  arm(&m, false);
  stroke(35, 0, 0);
  assert(events == 2); // rack after stop
  // Each cycle takes 1.2 s. Ignore the second without delaying the third.
  arm(&m, true);
  samples(60, 0, 0);
  for (int i = 0; i < 3; i++) {
    samples(30, -2, 0);
    samples(60, 2, 0);
    samples(30, -2, 0);
    samples(1, 0, 0);
    assert(events == (i == 2 ? 4 : 3));
    assert(m.phase == 0);
  }
  puts("PASS synthetic: bench press, back squat, curl arc, partial, timeout, unrack and rack");
}
