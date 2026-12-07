#include "motion.h"
#include <math.h>
#include <string.h>
void calibrate(Motion *m) {
  memset(m, 0, sizeof *m);
  m->cal = 1;
}
void arm(Motion *m, bool active) {
  m->active = active;
  m->phase = 0;
  m->quiet = 0;
  m->warning = 0;
}
static void point(Motion *m, int ms) {
  Rep *r = &m->rep;
  if (r->n < POINTS) {
    r->time[r->n] = ms;
    r->angle[r->n++] = lroundf(m->tilt * 100);
  }
}
bool step(Motion *m, Sample s) {
  float norm = sqrtf(s.x * s.x + s.y * s.y + s.z * s.z);
  float pitch = atan2f(s.x, hypotf(s.y, s.z)) * 57.29578f;
  float dt = (s.us - m->last) * 1e-6f;
  m->last = s.us;
  if (m->cal) {
    if (fabsf(norm - 1) > .035f || fabsf(s.gy) > 2 || fabsf(pitch) > 6 ||
        s.z < .96f || dt > .03f) {
      calibrate(m);
      m->last = s.us;
      return false;
    }
    m->zero += pitch;
    m->bias += s.gy;
    m->gravity += norm;
    if (++m->cal == 101) {
      m->zero /= 100;
      m->bias /= 100;
      m->gravity /= 100;
      m->cal = 0;
      m->ready = true;
    }
    return false;
  }
  if (!m->ready || dt <= 0 || dt > .03f) {
    arm(m, m->active);
    return false;
  }
  float blend = dt / (.45f + dt);
  m->tilt = (1 - blend) * (m->tilt - (s.gy - m->bias) * dt) +
            blend * (pitch - m->zero);
  if (!m->active)
    return false;
  if (fabsf(m->tilt) < TILT_LIMIT)
    m->warning = 0;
  else if (!m->warning)
    m->warning = s.us;
  // Vertical translation model: acceleration magnitude tracks apparent weight.
  float a = (norm - m->gravity) * 9.80665f;
  if (m->phase == 0) {
    if (fabsf(a) < .22f) {
      if (m->quiet < 40)
        ++m->quiet;
    } else if (m->quiet >= 40 && a < -START_ACCEL) {
      m->phase = 1;
      m->start = s.us;
      m->v = m->pos = m->bottom = 0;
      memset(&m->rep, 0, sizeof m->rep);
    } else if (m->quiet < 40 || a > START_ACCEL)
      m->quiet = 0;
    if (!m->phase)
      return false;
  }
  int ms = (s.us - m->start) / 1000;
  if (ms > 12000) {
    arm(m, true);
    return false;
  }
  m->pos += m->v * dt + .5f * a * dt * dt;
  m->v += a * dt;
  m->bottom = fminf(m->bottom, m->pos);
  Rep *r = &m->rep;
  r->peak = fmaxf(r->peak, fabsf(m->tilt));
  r->low = fminf(r->low, m->tilt);
  r->high = fmaxf(r->high, m->tilt);
  if (!r->n || ms - r->time[r->n - 1] >= 100)
    point(m, ms);
  if (m->phase == 1 && m->bottom < -MIN_TRAVEL_M && m->v > .08f)
    m->phase = 2;
  // A shallow excursion returning to the top is a rejected partial.
  if (m->phase == 1 && m->bottom < -.01f && m->bottom >= -MIN_TRAVEL_M &&
      m->pos > .2f * m->bottom && fabsf(m->v) < .07f && fabsf(a) < .25f) {
    arm(m, true);
    return false;
  }
  if (m->phase == 2 && m->pos > .2f * m->bottom && fabsf(m->v) < .07f &&
      fabsf(a) < .25f) {
    if (r->time[r->n - 1] != ms)
      point(m, ms);
    r->ms = ms;
    arm(m, true);
    return true;
  }
  return false;
}
bool feedback_on(const Motion *m, int64_t now, int64_t pulse_until) {
  return m->active &&
         (now < pulse_until || (now - m->last < 30000 && m->warning &&
                                m->last - m->warning >= 250000));
}
