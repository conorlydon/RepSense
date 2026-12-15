#include "motion.h"
#include <math.h>
#include <string.h>
#define START_QUIET_ACCEL 0.22f
void calibrate(Motion *m) {
  Exercise exercise = m->exercise;
  memset(m, 0, sizeof *m);
  m->exercise = exercise;
  m->cal = 1;
}
void arm(Motion *m, bool active) {
  m->active = active;
  m->phase = 0;
  m->quiet = 0;
  m->warning = 0;
  m->curl_uses_angle = false;
  m->curl_angle_lock = false;
  m->curl_angle = m->curl_peak = 0;
}
float start_accel(Exercise exercise) {
  return exercise == BICEP_CURL ? .15f : .25f;
}
float min_travel(Exercise exercise) {
  switch (exercise) {
  case BACK_SQUAT: return .16f;
  case BICEP_CURL: return .10f;
  default: return .12f;
  }
}
static void point(Motion *m, int ms) {
  Rep *r = &m->rep;
  if (r->n < POINTS) {
    r->time[r->n] = ms;
    r->angle[r->n++] = lroundf(m->tilt * 100);
  }
}
static float curl_angle(const Motion *m) {
  float x = m->curl_start_y * m->up_z - m->curl_start_z * m->up_y;
  float y = m->curl_start_z * m->up_x - m->curl_start_x * m->up_z;
  float z = m->curl_start_x * m->up_y - m->curl_start_y * m->up_x;
  float dot = m->curl_start_x * m->up_x + m->curl_start_y * m->up_y + m->curl_start_z * m->up_z;
  return atan2f(sqrtf(x * x + y * y + z * z), dot) * 57.29578f;
}
// Choose once per calibration attempt. Rolling during a curl must never switch axes.
static Mount detect_mount(Sample s) {
  if (fabsf(s.x) > fabsf(s.z) && fabsf(s.x) > fabsf(s.y))
    return s.x > 0 ? X_UP : X_DOWN;
  if (fabsf(s.y) > fabsf(s.z))
    return s.y > 0 ? Y_UP : Y_DOWN;
  return Z_UP;
}

// Right-handed bar frame: X along the shaft, Z up at calibration.
static Sample bar_frame(Sample s, Mount mount) {
  if (mount == Z_UP)
    return s;
  float sign = (mount == X_UP || mount == Y_UP) ? 1.f : -1.f;
  if (mount == X_UP || mount == X_DOWN)
    return (Sample){.us = s.us, .x = s.y, .y = sign * s.z, .z = sign * s.x,
                    .gx = s.gy, .gy = sign * s.gz, .gz = sign * s.gx};
  return (Sample){.us = s.us, .x = s.x, .y = -sign * s.z, .z = sign * s.y,
                  .gx = s.gx, .gy = -sign * s.gz, .gz = sign * s.gy};
}

bool step(Motion *m, Sample s) {
  if (m->cal == 1)
    m->mount = detect_mount(s);
  s = bar_frame(s, m->mount);
  float norm = sqrtf(s.x * s.x + s.y * s.y + s.z * s.z);
  float pitch = atan2f(s.x, hypotf(s.y, s.z)) * 57.29578f;
  float dt = (s.us - m->last) * 1e-6f;
  m->last = s.us;
  if (m->cal) {
    // Measure the local gravity baseline while checking orientation independently.
    if (fabsf(norm - 1) > .08f || fabsf(s.gy) > 2 || fabsf(pitch) > 6 ||
        s.z < .96f * norm || dt > .03f) {
      calibrate(m);
      m->last = s.us;
      return false;
    }
    m->zero += pitch;
    m->bias += s.gy;
    m->bias_x += s.gx;
    m->bias_z += s.gz;
    m->gravity += norm;
    m->up_x += s.x / norm;
    m->up_y += s.y / norm;
    m->up_z += s.z / norm;
    if (++m->cal == 101) {
      m->zero /= 100;
      m->bias /= 100;
      m->bias_x /= 100;
      m->bias_z /= 100;
      m->up_x /= 100;
      m->up_y /= 100;
      m->up_z /= 100;
      m->gravity /= 100;
      m->rest_g = m->gravity;
      m->cal = 0;
      m->ready = true;
    }
    return false;
  }
  if (!m->ready || dt <= 0 || dt > .03f) {
    if (m->phase)
      m->outcome = REP_GAP;
    arm(m, m->active);
    return false;
  }
  float blend = dt / (.45f + dt);
  m->tilt = (1 - blend) * (m->tilt - (s.gy - m->bias) * dt) +
            blend * (pitch - m->zero);
  float radians = dt * .017453293f;
  float wx = (s.gx - m->bias_x) * radians, wy = (s.gy - m->bias) * radians;
  float wz = (s.gz - m->bias_z) * radians;
  // Rotate the estimate of world-up into the sensor frame as the bar rotates.
  float ux = m->up_x + m->up_y * wz - m->up_z * wy;
  float uy = m->up_y + m->up_z * wx - m->up_x * wz;
  float uz = m->up_z + m->up_x * wy - m->up_y * wx;
  if ((!m->active || (m->phase == 0 && m->quiet < START_QUIET_SAMPLES)) &&
      fabsf(norm - m->gravity) < .035f && fabsf(wx) + fabsf(wy) + fabsf(wz) < 10.f * radians) {
    ux += blend * (s.x / norm - ux);
    uy += blend * (s.y / norm - uy);
    uz += blend * (s.z / norm - uz);
  }
  float inverse_length = 1.f / sqrtf(ux * ux + uy * uy + uz * uz);
  m->up_x = ux * inverse_length;
  m->up_y = uy * inverse_length;
  m->up_z = uz * inverse_length;
  // Curls and squats can have appreciable horizontal acceleration.
  float vertical = m->exercise != BENCH_PRESS ?
      s.x * m->up_x + s.y * m->up_y + s.z * m->up_z : norm;
  float a = (vertical - m->rest_g) * 9.80665f;
  m->accel = a;
  if (!m->active)
    return false;
  // Use one coordinate system with the first leg moving away from zero.
  bool curl = m->exercise == BICEP_CURL;
  if (curl)
    a = -a;
  if (fabsf(m->tilt) < TILT_LIMIT)
    m->warning = 0;
  else if (!m->warning)
    m->warning = s.us;
  float previous_angle = m->curl_angle;
  bool still = fabsf(wx) + fabsf(wy) + fabsf(wz) < 8.f * radians;
  if (curl && m->quiet >= START_QUIET_SAMPLES)
    m->curl_angle = curl_angle(m);
  float onset = start_accel(m->exercise);
  if (m->phase == 0) {
    if (m->curl_angle_lock && m->curl_angle <= CURL_BOTTOM_ANGLE && still && fabsf(a) < .1f)
      m->curl_angle_lock = false;
    float angle_onset = m->curl_angle_lock ? CURL_BOTTOM_ANGLE + 1.f : CURL_START_ANGLE;
    bool angle_start = curl && m->curl_angle >= angle_onset && m->curl_angle > previous_angle;
    bool accel_start = !m->curl_angle_lock && a < -onset;
    if (m->quiet >= START_QUIET_SAMPLES && (angle_start || accel_start)) {
      m->phase = 1;
      m->start = s.us;
      m->v = m->pos = m->furthest = 0;
      m->curl_peak = 0;
      m->curl_angle_lock = false;
      memset(&m->rep, 0, sizeof m->rep);
    } else if (fabsf(a) < START_QUIET_ACCEL && (!curl || still)) {
      // Refresh the baseline while the bar is held in its starting position.
      if (m->quiet < START_QUIET_SAMPLES) {
        ++m->quiet;
        m->rest_g += .10f * (vertical - m->rest_g);
        m->curl_start_x = m->up_x;
        m->curl_start_y = m->up_y;
        m->curl_start_z = m->up_z;
      }
    } else if (m->quiet < START_QUIET_SAMPLES || (!curl && a > onset))
      m->quiet = 0;
    if (!m->phase)
      return false;
  }
  float travel = min_travel(m->exercise);
  int ms = (s.us - m->start) / 1000;
  if (ms > 12000) {
    bool enough_travel = m->curl_uses_angle || -m->furthest > travel;
    m->outcome = m->phase == 2 ? REP_NO_RETURN :
        enough_travel ? REP_NO_REVERSAL : REP_SHALLOW;
    arm(m, true);
    return false;
  }
  float previous_v = m->v;
  m->pos += m->v * dt + .5f * a * dt * dt;
  m->v += a * dt;
  m->furthest = fminf(m->furthest, m->pos);
  m->curl_peak = fmaxf(m->curl_peak, m->curl_angle);
  Rep *r = &m->rep;
  r->peak = fmaxf(r->peak, fabsf(m->tilt));
  r->low = fminf(r->low, m->tilt);
  r->high = fmaxf(r->high, m->tilt);
  if (!r->n || ms - r->time[r->n - 1] >= 100)
    point(m, ms);
  if (m->phase == 1) {
    m->curl_uses_angle = curl && m->curl_peak >= CURL_PEAK_ANGLE;
    bool turning = m->curl_uses_angle ? m->curl_angle <= m->curl_peak - CURL_TURN_ANGLE :
        m->furthest < -travel && m->v > (curl ? .04f : .08f);
    if (turning)
      m->phase = 2;
  }
  // An excursion below the minimum travel can return without counting.
  bool short_angle = curl && m->curl_peak >= CURL_START_ANGLE &&
      m->curl_angle <= CURL_START_ANGLE / 2 && m->furthest >= -travel;
  bool short_travel = m->furthest < -.01f && m->furthest >= -travel &&
      m->pos > .2f * m->furthest && fabsf(m->v) < .07f && fabsf(a) < .25f;
  if (m->phase == 1 && !m->curl_uses_angle && (short_angle || short_travel)) {
    m->outcome = REP_SHALLOW;
    arm(m, true);
    return false;
  }
  bool settled = fabsf(m->v) < .07f && fabsf(a) < .12f;
  bool reversed = previous_v > 0 && m->v <= 0;
  bool returned = m->curl_uses_angle ? m->curl_angle <= CURL_BOTTOM_ANGLE :
      m->pos > .2f * m->furthest && (settled || reversed);
  if (m->phase == 2 && returned) {
    if (r->time[r->n - 1] != ms)
      point(m, ms);
    r->ms = ms;
    m->outcome = REP_COUNTED;
    bool used_angle = m->curl_uses_angle;
    arm(m, true);
    m->quiet = START_QUIET_SAMPLES;
    m->curl_angle_lock = used_angle;
    return true;
  }
  return false;
}
bool feedback_on(const Motion *m, int64_t now, int64_t pulse_until) {
  return m->active &&
         (now < pulse_until || (now - m->last < 30000 && m->warning &&
                                m->last - m->warning >= 250000));
}
