#include "board.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "shared.h"
#include <inttypes.h>
#include <math.h>
#include <stdatomic.h>

QueueHandle_t commands, replies;
static QueueHandle_t samples;
static TaskHandle_t reader;
static i2c_master_dev_handle_t imu;
static Motion motion;
static Sample latest;
static AccelPoint accel_points[ACCEL_POINTS];
static uint32_t accel_seq;
static int64_t next_accel_sample;
#define HISTORY 16
static Rep history[HISTORY];
static uint32_t boot;
static int set, count;
static float kg;
static atomic_uint captured, missed, overruns, errors, max_interval,
    min_interval = UINT32_MAX;
static atomic_uint max_delay, max_led, late;
static atomic_bool online;
static void maximum(atomic_uint *field, unsigned value) {
  // Each statistic has exactly one writer.
  if (value > atomic_load(field))
    atomic_store(field, value);
}
static void edge(void *unused) {
  BaseType_t wake = pdFALSE;
  vTaskNotifyGiveFromISR(reader, &wake);
  if (wake)
    portYIELD_FROM_ISR();
}
static esp_err_t reg_write(uint8_t reg, uint8_t val) {
  uint8_t bytes[] = {reg, val};
  return i2c_master_transmit(imu, bytes, 2, 8);
}
static esp_err_t setup_sensor(void) {
  i2c_master_bus_handle_t bus;
  i2c_master_bus_config_t cfg = {.i2c_port = 0,
                                 .sda_io_num = SDA_PIN,
                                 .scl_io_num = SCL_PIN,
                                 .clk_source = I2C_CLK_SRC_DEFAULT,
                                 .glitch_ignore_cnt = 7,
                                 .flags.enable_internal_pullup = true};
  ESP_ERROR_CHECK(i2c_new_master_bus(&cfg, &bus));
  for (unsigned attempt = 0; i2c_master_probe(bus, MPU_ADDR, 8) != ESP_OK;
       attempt++) {
    if (attempt % 10 == 0)
      ESP_LOGW("MPU", "No ACK at 0x%02x: check AD0, 3V3, SDA/SCL", MPU_ADDR);
    vTaskDelay(pdMS_TO_TICKS(500));
  }
  i2c_device_config_t dev = {.device_address = MPU_ADDR,
                             .scl_speed_hz = 400000};
  ESP_ERROR_CHECK(i2c_master_bus_add_device(bus, &dev, &imu));
  uint8_t who = 0, reg = 0x75;
  esp_err_t err = i2c_master_transmit_receive(imu, &reg, 1, &who, 1, 8);
  if (err != ESP_OK || who != 0x68) {
    ESP_LOGE("MPU", "WHO_AM_I=0x%02x expected 0x68 (%s)", who,
             esp_err_to_name(err));
    return ESP_FAIL;
  }
  // Reset stale configuration after a board-only reset.
  if (reg_write(0x6b, 0x80) != ESP_OK)
    return ESP_FAIL;
  vTaskDelay(pdMS_TO_TICKS(100));
  const uint8_t settings[][2] = {{0x6b, 1}, {0x1a, 3}, {0x19, 9},
                                 {0x1b, 0}, {0x1c, 0}, {0x37, 0x10}};
  for (unsigned i = 0; i < sizeof settings / 2; i++)
    if (reg_write(settings[i][0], settings[i][1]) != ESP_OK)
      return ESP_FAIL;
  return ESP_OK;
}
static int16_t word(uint8_t *p) { return (int16_t)((p[0] << 8) | p[1]); }
static void acquire(void *unused) {
  if (setup_sensor() != ESP_OK) {
    vTaskDelete(NULL);
    return;
  }
  reader = xTaskGetCurrentTaskHandle();
  gpio_config_t pin = {.pin_bit_mask = 1ULL << INT_PIN,
                       .mode = GPIO_MODE_INPUT,
                       .intr_type = GPIO_INTR_POSEDGE};
  ESP_ERROR_CHECK(gpio_config(&pin));
  ESP_ERROR_CHECK(gpio_install_isr_service(0));
  ESP_ERROR_CHECK(gpio_isr_handler_add(INT_PIN, edge, NULL));
  ESP_ERROR_CHECK(reg_write(0x38, 1));
  int64_t last = 0;
  for (;;) {
    unsigned n = ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(50));
    if (!n) {
      online = false;
      continue;
    }
    uint8_t reg = 0x3b, b[14];
    int64_t now = esp_timer_get_time();
    if (last) {
      unsigned dt = now - last;
      maximum(&max_interval, dt);
      if (dt < min_interval)
        min_interval = dt;
      unsigned periods = (dt + 5000) / 10000;
      missed += (periods > n ? periods : n) - 1;
    }
    last = now;
    if (i2c_master_transmit_receive(imu, &reg, 1, b, sizeof b, 8) != ESP_OK) {
      errors++;
      online = false;
      continue;
    }
    Sample s = {now, word(b) / 16384.f, word(b + 2) / 16384.f,
                word(b + 4) / 16384.f, word(b + 10) / 131.f,
                word(b + 8) / 131.f, word(b + 12) / 131.f};
    captured++;
    online = true;
    if (!xQueueSend(samples, &s, 0))
      overruns++;
  }
}
static void command(Command c) {
  Reply r = {.id = c.id, .boot = boot};
  if (c.op == CAL && !motion.active && online)
    calibrate(&motion);
  else if (c.op == START && motion.ready && !motion.active && online) {
    motion.exercise = c.exercise;
    arm(&motion, true);
    motion.outcome = REP_NONE;
    set++;
    count = 0;
    kg = c.kg;
  } else if (c.op == STOP)
    arm(&motion, false);
  else if (c.op != STATUS)
    r.error = "Command unavailable in current state";
  else if (!online)
    r.error = "Sensor offline: check USB log and INT wiring";
  r.set = set;
  r.count = count;
  r.kg = kg;
  r.active = motion.active;
  r.ready = motion.ready;
  r.cal = motion.cal != 0;
  r.online = online;
  r.phase = motion.phase;
  r.exercise = motion.exercise;
  r.tilt = motion.tilt;
  if (c.wants_accel && r.online && latest.us &&
      esp_timer_get_time() - latest.us <= 100000) {
    r.has_accel = true;
    r.latest = latest;
    r.accel_seq = accel_seq;
    const uint32_t available = accel_seq < ACCEL_POINTS ? accel_seq : ACCEL_POINTS;
    const uint32_t pending = c.after_accel <= accel_seq ? accel_seq - c.after_accel : available;
    r.accel_count = pending < available ? pending : available;
    for (uint32_t i = 0; i < r.accel_count; i++)
      r.accel_points[i] = accel_points[(accel_seq - r.accel_count + i) % ACCEL_POINTS];
    r.accel = motion.accel;
    r.depth_cm = motion.phase ? -100.f * motion.furthest : 0;
    r.return_cm = motion.phase == 2 ? fmaxf(0, 100.f * (.2f * motion.furthest - motion.pos)) : 0;
    r.curl_angle = motion.curl_angle;
    r.curl_peak = motion.curl_peak;
    r.curl_uses_angle = motion.curl_uses_angle;
    r.quiet = motion.quiet;
    r.outcome = motion.outcome;
  }
  r.first = count > HISTORY ? count - HISTORY + 1 : 1;
  if (c.op == STATUS && c.after < count) {
    int seq = c.after + 1;
    if (seq < r.first) {
      seq = r.first;
      r.gap = true;
    }
    r.rep = history[(seq - 1) % HISTORY];
  }
  xQueueOverwrite(replies, &r);
}
static void process(void *unused) {
  int64_t until = 0;
  int64_t next_cal_log = 0;
  bool led = false;
  for (;;) {
    Command c;
    if (xQueueReceive(commands, &c, 0))
      command(c);
    Sample s;
    bool got = xQueueReceive(samples, &s, pdMS_TO_TICKS(15));
    if (got) {
      latest = s;
      if (s.us >= next_accel_sample) {
        accel_points[accel_seq++ % ACCEL_POINTS] = (AccelPoint){
            s.us / 1000, lroundf(s.x * 1000), lroundf(s.y * 1000), lroundf(s.z * 1000)};
        next_accel_sample = s.us - s.us % 40000 + 40000;
      }
      unsigned delay = esp_timer_get_time() - s.us;
      maximum(&max_delay, delay);
      if (delay > 10000)
        late++;
      int64_t previous_cal_sample = motion.cal ? motion.last : 0;
      if (step(&motion, s)) {
        motion.rep.seq = ++count;
        history[(count - 1) % HISTORY] = motion.rep;
        until = s.us + 150000;
      }
      // The first sample has no interval to check. Limit logs during a stall.
      if (previous_cal_sample && motion.cal == 1 && s.us >= next_cal_log) {
        ESP_LOGI("calibration",
                 "Rejected sample: accel_g=(%.3f, %.3f, %.3f) gyro_dps=(%.2f, %.2f, %.2f) "
                 "interval_us=%" PRId64,
                 s.x, s.y, s.z, s.gx, s.gy, s.gz, s.us - previous_cal_sample);
        next_cal_log = s.us + 1000000;
      }
    }
    int64_t now = esp_timer_get_time();
    bool next = feedback_on(&motion, now, until);
    if (next != led) {
      gpio_set_level(LED_PIN, next);
      led = next;
      if (next && got)
        maximum(&max_led, esp_timer_get_time() - s.us);
    }
  }
}
void timing_log(void) {
  static unsigned prev;
  static int64_t last;
  int64_t now = esp_timer_get_time();
  unsigned n = captured;
  ESP_LOGI("timing",
           "target=100Hz observed=%.2fHz interval_us=%u..%u process_max_us=%u "
           "LED_max_us=%u overrun=%u missed=%u late=%u i2c_errors=%u",
           (n - prev) * 1e6 / (now - last), (unsigned)min_interval,
           (unsigned)max_interval, (unsigned)max_delay, (unsigned)max_led,
           (unsigned)overruns, (unsigned)missed, (unsigned)late,
           (unsigned)errors);
  prev = n;
  last = now;
}
void app_main(void) {
  boot = esp_random();
  samples = xQueueCreate(24, sizeof(Sample));
  commands = xQueueCreate(4, sizeof(Command));
  replies = xQueueCreate(1, sizeof(Reply));
  configASSERT(samples && commands && replies);
  ESP_ERROR_CHECK(gpio_set_direction(LED_PIN, GPIO_MODE_OUTPUT));
  BaseType_t acquisition =
      xTaskCreatePinnedToCore(acquire, "imu", 4096, NULL, 12, NULL, 1);
  configASSERT(acquisition == pdPASS);
  BaseType_t ok =
      xTaskCreatePinnedToCore(process, "reps", 6144, NULL, 8, NULL, 1);
  configASSERT(ok);
  host_start();
}
