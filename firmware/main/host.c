#include "cJSON.h"
#include "esp_http_server.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "nvs_flash.h"
#include "shared.h"
#include "timing.h"
#include "esp_log.h"
#include <stdarg.h>
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

extern const char page[] asm("_binary_index_html_start");
static const char *const exercise_names[] = {
    [BENCH_PRESS] = "bench", [BACK_SQUAT] = "squat", [BICEP_CURL] = "curl"};
// Single HTTP task owns the response buffer. Never advance past a truncation.
static char out[4096];
static size_t used;
static bool append(const char *format, ...) __attribute__((format(printf, 1, 2)));
static bool append(const char *format, ...) {
  va_list args;
  va_start(args, format);
  int n = vsnprintf(out + used, sizeof out - used, format, args);
  va_end(args);
  if (n < 0 || (size_t)n >= sizeof out - used)
    return false;
  used += n;
  return true;
}
#define APPEND(...) do { if (!append(__VA_ARGS__)) return unavailable(req, "Response too large"); } while (0)

static esp_err_t index_page(httpd_req_t *req) {
  return httpd_resp_sendstr(req, page);
}
static esp_err_t unavailable(httpd_req_t *req, const char *reason) {
  httpd_resp_set_status(req, "503 Service Unavailable");
  return httpd_resp_sendstr(req, reason);
}
static esp_err_t bad(httpd_req_t *req) {
  return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid command");
}
// Validate the JSON request before passing it to the reps task.
static esp_err_t api(httpd_req_t *req) {
  char body[192];
  size_t len = req->content_len;
  if (!len || len >= sizeof body)
    return bad(req);
  for (size_t got = 0; got < len;) {
    int n = httpd_req_recv(req, body + got, len - got);
    if (n <= 0)
      return ESP_FAIL;
    got += n;
  }
  body[len] = 0;
  if (memchr(body, 0, len))
    return bad(req);
  cJSON *j = cJSON_ParseWithOpts(body, NULL, true);
  if (!cJSON_IsObject(j)) {
    cJSON_Delete(j);
    return bad(req);
  }
  const char *op = cJSON_GetStringValue(cJSON_GetObjectItem(j, "op"));
  double id = cJSON_GetNumberValue(cJSON_GetObjectItem(j, "id"));
  double after = cJSON_GetNumberValue(cJSON_GetObjectItem(j, "after"));
  const cJSON *accel_after = cJSON_GetObjectItem(j, "accelAfter");
  double accel_cursor = cJSON_GetNumberValue(accel_after);
  double kg = cJSON_GetNumberValue(cJSON_GetObjectItem(j, "kg"));
  Command c = {0};
  const char *names[] = {"status", "calibrate", "start", "stop", "testInterrupt"};
  int i = 0;
  while (op && i <= TEST_INT && strcmp(op, names[i]))
    i++;
  bool valid = op && i <= TEST_INT && id >= 1 && id <= 2147483647 && floor(id) == id;
  if (i == START) {
    valid = valid && kg >= 0 && kg <= 2000;
    const cJSON *item = cJSON_GetObjectItem(j, "exercise");
    if (item) {
      const char *name = cJSON_GetStringValue(item);
      bool matched = false;
      for (size_t e = 0; name && e < sizeof exercise_names / sizeof *exercise_names; e++) {
        if (strcmp(name, exercise_names[e]) == 0) {
          c.exercise = (Exercise)e;
          matched = true;
          break;
        }
      }
      valid = valid && matched;
    }
  }
  if (i == STATUS)
    valid = valid && after >= 0 && after <= 2147483646 && floor(after) == after;
  if (accel_after)
    valid = valid && cJSON_IsNumber(accel_after) && accel_cursor >= 0 &&
            accel_cursor <= UINT32_MAX && floor(accel_cursor) == accel_cursor;
  c.wants_accel = accel_after != NULL;
  cJSON_Delete(j);
  if (!valid)
    return bad(req);
  // Match replies by internal ticket so a late reply cannot satisfy a new request.
  static uint32_t ticket;
  c.id = ++ticket;
  c.op = i;
  if (c.wants_accel)
    c.after_accel = (uint32_t)accel_cursor;
  if (i == START)
    c.kg = kg;
  if (i == STATUS)
    c.after = after;
  Reply r = {0};
  if (!xQueueSend(commands, &c, 0))
    return unavailable(req, "Busy");
  // Only the HTTP task waits for the reply, for up to 200 ms.
  int64_t deadline = esp_timer_get_time() + 200000;
  do {
    int64_t left = deadline - esp_timer_get_time();
    if (left <= 0 ||
        !xQueueReceive(replies, &r, pdMS_TO_TICKS((left + 999) / 1000)))
      break;
    if (r.id == c.id)
      break;
  } while (true);
  if (r.id != c.id)
    return unavailable(req, "Busy: poll state before retry");
  used = 0;
  APPEND(
      "{\"id\":%u,\"boot\":%u,\"outages\":%u,\"set\":%d,\"count\":%d,\"kg\":%.2f,\"active\":%"
      "d,\"ready\":%d,\"cal\":%d,\"gap\":%d,\"online\":%d,\"phase\":%d,"
      "\"tilt\":%.1f,\"exercise\":\"%s\",\"error\":\"%s\"",
      (unsigned)id, (unsigned)r.boot, (unsigned)r.outages, r.set, r.count, r.kg, r.active, r.ready,
      r.cal, r.gap, r.online, r.phase, r.tilt, exercise_names[r.exercise], r.error ? r.error : "");
  if (r.has_accel) {
    APPEND(
        ",\"accel\":{\"seq\":%" PRIu32 ",\"x\":%.3f,\"y\":%.3f,\"z\":%.3f,"
        "\"net\":%.3f,\"depth\":%.1f,\"toTop\":%.1f,\"hold\":%d,\"outcome\":%d,"
        "\"startThreshold\":%.2f,\"minDepth\":%.0f,\"holdTarget\":%d",
        r.accel_seq, r.latest.x, r.latest.y, r.latest.z, r.accel, r.depth_cm,
        r.return_cm, r.quiet, (int)r.outcome, start_accel(r.exercise), 100.f * min_travel(r.exercise),
        START_QUIET_SAMPLES);
    if (r.exercise == BICEP_CURL) {
      APPEND(
          ",\"curl\":{\"angle\":%.1f,\"peak\":%.1f,\"tracking\":%d,"
          "\"start\":%.0f,\"minPeak\":%.0f,\"turn\":%.0f,\"bottom\":%.0f}",
          r.curl_angle, r.curl_peak, r.curl_uses_angle, CURL_START_ANGLE,
          CURL_PEAK_ANGLE, CURL_TURN_ANGLE, CURL_BOTTOM_ANGLE);
    }
    APPEND(",\"points\":[");
    for (uint32_t i = 0; i < r.accel_count; i++) {
      const AccelPoint *point = &r.accel_points[i];
      APPEND(
          "%s[%" PRIu32 ",%d,%d,%d]", i ? "," : "", point->ms, point->x, point->y, point->z);
    }
    APPEND("]}");
  }
  Rep *p = &r.rep;
  if (p->seq) {
    APPEND(
                     ",\"rep\":{\"seq\":%d,\"ms\":%d,\"peak\":%.2f,\"low\":%."
                     "2f,\"high\":%.2f,\"trace\":[",
                     p->seq, p->ms, p->peak, p->low, p->high);
    for (int k = 0; k < p->n; k++)
      APPEND("%s[%d,%.2f]",
                       k ? "," : "", p->time[k], p->angle[k] / 100.);
    APPEND("]}");
  }
  APPEND("}");
  httpd_resp_set_type(req, "application/json");
  return httpd_resp_sendstr(req, out);
}
// GET reads the current timing window. POST also starts a fresh window.
static esp_err_t timing(httpd_req_t *req) {
  Timing t = snapshot(req->method == HTTP_POST);
  used = 0;
  APPEND("{\"elapsed_us\":%" PRId64 ",\"samples\":%u,\"processed\":%u,\"hz\":%.3f,"
         "\"min_us\":%u,\"max_us\":%u,\"wake_us\":%u,\"process_us\":%u,\"complete_us\":%u,"
         "\"rises\":%u,\"led_us\":%u,\"falls\":%u,\"off_us\":%u,"
         "\"overrun\":%u,\"missed\":%u,\"late\":%u,\"i2c_errors\":%u,"
         "\"outages\":%u,\"cal_rejected\":%u}",
         t.elapsed, t.captured, t.processed, t.elapsed ? t.captured * 1e6 / t.elapsed : 0,
         t.shortest, t.longest, t.wake, t.processing, t.completion,
         t.rises, t.led, t.falls, t.off, t.overruns, t.missed, t.late,
         t.errors, t.outages, t.rejected);
  ESP_LOGI("timing", "%s", out);
  httpd_resp_set_hdr(req, "Cache-Control", "no-store");
  httpd_resp_set_type(req, "application/json");
  return httpd_resp_sendstr(req, out);
}
static esp_err_t cpu(httpd_req_t *req) {
  static char stats[4096];
  if (uxTaskGetNumberOfTasks() > 48)
    return unavailable(req, "Task count limit");
  stats[0] = 0;
  // Report cumulative CPU usage per FreeRTOS task since boot.
  vTaskGetRunTimeStats(stats);
  if (!stats[0])
    return unavailable(req, "No runtime snapshot");
  httpd_resp_set_hdr(req, "Cache-Control", "no-store");
  httpd_resp_set_type(req, "text/plain");
  return httpd_resp_sendstr(req, stats);
}
// The ESP32 creates its own Wi-Fi network and serves the dashboard locally.
void host_start(void) {
  ESP_ERROR_CHECK(nvs_flash_init());
  ESP_ERROR_CHECK(esp_netif_init());
  ESP_ERROR_CHECK(esp_event_loop_create_default());
  esp_netif_create_default_wifi_ap();
  wifi_init_config_t wifi = WIFI_INIT_CONFIG_DEFAULT();
  ESP_ERROR_CHECK(esp_wifi_init(&wifi));
  wifi_config_t cfg = {.ap = {.ssid = "RepSense",
                              .password = "repsense-demo",
                              .channel = 1,
                              .max_connection = 3,
                              .authmode = WIFI_AUTH_WPA2_PSK}};
  ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_AP));
  ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &cfg));
  ESP_ERROR_CHECK(esp_wifi_start());
  httpd_config_t config = HTTPD_DEFAULT_CONFIG();
  // httpd_start creates the server task on core 0, separate from sensor processing.
  config.task_priority = 3;
  config.stack_size = 8192;
  config.core_id = 0;
  config.recv_wait_timeout = 1;
  config.send_wait_timeout = 1;
  config.lru_purge_enable = true;
  httpd_handle_t server;
  ESP_ERROR_CHECK(httpd_start(&server, &config));
  httpd_uri_t routes[] = {
      {.uri = "/", .method = HTTP_GET, .handler = index_page},
      {.uri = "/api", .method = HTTP_POST, .handler = api},
      {.uri = "/timing", .method = HTTP_GET, .handler = timing},
      {.uri = "/timing", .method = HTTP_POST, .handler = timing},
      {.uri = "/cpu", .method = HTTP_GET, .handler = cpu}};
  for (size_t i = 0; i < sizeof routes / sizeof *routes; i++)
    ESP_ERROR_CHECK(httpd_register_uri_handler(server, &routes[i]));
}
