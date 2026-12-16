#include "board.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "shared.h"
#include "timing.h"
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
static atomic_bool online, interrupt_test;
static atomic_uint outages;
static i2c_master_bus_handle_t bus;

// The MPU holds only its latest register image. Keep the corresponding edge
// timestamp, even if several edges arrive while the reader is busy.
// Data-ready ISR wakes the reader without doing I2C work.
static void edge(void *unused) {
  BaseType_t wake = pdFALSE;
  xTaskNotifyFromISR(reader, (uint32_t)esp_timer_get_time(), eSetValueWithOverwrite, &wake);
  if (wake)
    portYIELD_FROM_ISR();
}
static esp_err_t reg_write(uint8_t reg, uint8_t val) {
  uint8_t bytes[] = {reg, val};
  return i2c_master_transmit(imu, bytes, 2, 8);
}
static void setup_bus(void) {
  i2c_master_bus_config_t cfg = {.i2c_port = 0,
                                 .sda_io_num = SDA_PIN,
                                 .scl_io_num = SCL_PIN,
                                 .clk_source = I2C_CLK_SRC_DEFAULT,
                                 .glitch_ignore_cnt = 7,
                                 .flags.enable_internal_pullup = true};
  ESP_ERROR_CHECK(i2c_new_master_bus(&cfg, &bus));
  i2c_device_config_t dev = {.device_address = MPU_ADDR,
                             .scl_speed_hz = 400000};
  ESP_ERROR_CHECK(i2c_master_bus_add_device(bus, &dev, &imu));
}

// Reuse the bus and device handles across retries, including a missing IMU at boot.
static esp_err_t setup_sensor(void) {
  if (i2c_master_probe(bus, MPU_ADDR, 8) != ESP_OK)
    return ESP_FAIL;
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
  // Filter setting 3 gives 1 kHz. Divider 9 brings sampling to 100 Hz.
  const uint8_t settings[][2] = {{0x6b, 1}, {0x1a, 3}, {0x19, 9},
                                 {0x1b, 0}, {0x1c, 0}, {0x37, 0x10}};
  for (unsigned i = 0; i < sizeof settings / 2; i++)
    if (reg_write(settings[i][0], settings[i][1]) != ESP_OK)
      return ESP_FAIL;
  return reg_write(0x38, 1);
}
static int16_t word(uint8_t *p) { return (int16_t)((p[0] << 8) | p[1]); }
// Highest-priority task reads the MPU before the next sample replaces its data.
static void readSensor(void *unused) {
  setup_bus();
  reader = xTaskGetCurrentTaskHandle();
  gpio_config_t pin = {.pin_bit_mask = 1ULL << INT_PIN,
                       .mode = GPIO_MODE_INPUT,
                       .pull_down_en = GPIO_PULLDOWN_ENABLE,
                       .intr_type = GPIO_INTR_POSEDGE};
  ESP_ERROR_CHECK(gpio_config(&pin));
  ESP_ERROR_CHECK(gpio_install_isr_service(0));
  ESP_ERROR_CHECK(gpio_isr_handler_add(INT_PIN, edge, NULL));
  bool configured = false;
  unsigned backoff = 250;
  for (;;) {
    if (!configured) {
      if (setup_sensor() != ESP_OK) {
        record_fault(true, false);
        i2c_master_bus_reset(bus);
        vTaskDelay(pdMS_TO_TICKS(backoff));
        if (backoff < 2000)
          backoff *= 2;
        continue;
      }
      configured = true;
      // Discard any notification left by the previous configuration.
      xTaskNotifyStateClear(NULL);
    }
    // Stop the actual data-ready source once. Only the normal timeout and
    // reinitialisation path below can restore it.
    if (atomic_exchange(&interrupt_test, false) && reg_write(0x38, 0) != ESP_OK)
      record_fault(true, false);

    uint32_t timestamp;

    // The acquisition task blocks while waiting for a notification
    // While blocked, it doesn't consume CPU execution time, allowing lower-priority tasks to run.
    bool signalled = xTaskNotifyWait(0, UINT32_MAX, &timestamp, pdMS_TO_TICKS(50));
    int64_t now = esp_timer_get_time();
    // Unsigned subtraction tolerates the low timer word wrapping during a wake.
    unsigned wake = signalled ? (uint32_t)now - timestamp : 0;
    // Read acceleration, temperature and gyro together in one 14-byte burst.
    uint8_t reg = 0x3b, b[14];
    if (!signalled ||
        i2c_master_transmit_receive(imu, &reg, 1, b, sizeof b, 8) != ESP_OK) {
      bool lost = atomic_exchange(&online, false);
      if (lost)
        outages++;
      record_fault(signalled, lost);
      configured = false;
      if (signalled)
        i2c_master_bus_reset(bus);
      vTaskDelay(pdMS_TO_TICKS(backoff));
      if (backoff < 2000)
        backoff *= 2;
      continue;
    }
    backoff = 250;
    now -= wake;
    // Skip temperature and convert raw readings to g and degrees per second.
    Sample s = {now, word(b) / 16384.f, word(b + 2) / 16384.f,
                word(b + 4) / 16384.f, word(b + 10) / 131.f,
                word(b + 8) / 131.f, word(b + 12) / 131.f};
    online = true;
    // Never block acquisition. Count an overrun if the sample queue is full.
    record_read(now, wake, xQueueSend(samples, &s, 0) == pdPASS);
  }
}
// The reps task applies commands so only it changes the set and detector state.
static void command(Command c) {
  Reply r = {.id = c.id, .boot = boot, .outages = outages};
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
  else if (c.op == TEST_INT && online && !motion.active && !motion.cal)
    interrupt_test = true;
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
  // Return the next stored rep and flag any history lost while disconnected.
  r.first = count > HISTORY ? count - HISTORY + 1 : 1;
  if (c.op == STATUS && c.after < count) {
    int seq = c.after + 1;
    if (seq < r.first) {
      seq = r.first;
      r.gap = true;
    }
    r.rep = history[(seq - 1) % HISTORY];
  }
  // Replace any stale reply without waiting for HTTP.
  xQueueOverwrite(replies, &r);
}
// Process sensor samples and drive the LED even when the phone disconnects.
static void process(void *unused) {
  int64_t until = 0;
  bool was_online = false;
  bool led = false;
  for (;;) {
    // A disconnected or reset sensor may have moved. Preserve completed
    // traces but require fresh calibration before accepting a new set.
    if (was_online && !online) {
      motion = (Motion){.exercise = motion.exercise, .outcome = REP_GAP};
      until = 0;
      was_online = false;
      xQueueReset(samples);
    }
    Command c;
    if (xQueueReceive(commands, &c, 0))
      command(c);
    Sample s;
    bool got = xQueueReceive(samples, &s, pdMS_TO_TICKS(15));
    unsigned delay = 0;
    bool rejected = false;
    if (got) {
      was_online = true;
      latest = s;
      // Save chart data at 25 Hz while the detector runs at 100 Hz.
      if (s.us >= next_accel_sample) {
        accel_points[accel_seq++ % ACCEL_POINTS] = (AccelPoint){
            s.us / 1000, lroundf(s.x * 1000), lroundf(s.y * 1000), lroundf(s.z * 1000)};
        next_accel_sample = s.us - s.us % 40000 + 40000;
      }
      delay = esp_timer_get_time() - s.us;
      int64_t previous_cal_sample = motion.cal ? motion.last : 0;
      // On completion, store the rep in a circular buffer and pulse the LED for 150 ms.
      if (step(&motion, s)) {
        motion.rep.seq = ++count;
        history[(count - 1) % HISTORY] = motion.rep;
        until = s.us + 150000;
      }
      rejected = previous_cal_sample && motion.cal == 1;
    }
    if (!motion.active)
      until = 0;
    bool next = feedback_on(&motion, esp_timer_get_time(), until);
    bool changed = next != led;
    if (changed) {
      gpio_set_level(LED_PIN, next);
      led = next;
    }
    if (got)
      record_result(s.us, delay, esp_timer_get_time() - s.us, rejected, changed, led);
  }
}
// ESP-IDF entry point creates the queues and starts the application tasks.
void app_main(void) {
  boot = esp_random();
  samples = xQueueCreate(24, sizeof(Sample));
  // HTTP sends commands to the reps task and receives replies on a separate queue.
  commands = xQueueCreate(4, sizeof(Command));
  replies = xQueueCreate(1, sizeof(Reply));
  configASSERT(samples && commands && replies);
  ESP_ERROR_CHECK(gpio_set_direction(LED_PIN, GPIO_MODE_OUTPUT));
  // Both tasks run on core 1. Acquisition (12) can interrupt processing (8).
  BaseType_t acquisition =
      xTaskCreatePinnedToCore(readSensor, "imu", 4096, NULL, 12, NULL, 1);
  configASSERT(acquisition == pdPASS);
  BaseType_t ok =
      xTaskCreatePinnedToCore(process, "reps", 6144, NULL, 8, NULL, 1);
  configASSERT(ok);
  host_start();
}
