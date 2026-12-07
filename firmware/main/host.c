#include "cJSON.h"
#include "esp_http_server.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "nvs_flash.h"
#include "shared.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

extern const char page[] asm("_binary_index_html_start");
void timing_log(void);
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
  cJSON *j = cJSON_Parse(body);
  const char *op = cJSON_GetStringValue(cJSON_GetObjectItem(j, "op"));
  double id = cJSON_GetNumberValue(cJSON_GetObjectItem(j, "id"));
  double after = cJSON_GetNumberValue(cJSON_GetObjectItem(j, "after"));
  double kg = cJSON_GetNumberValue(cJSON_GetObjectItem(j, "kg"));
  Command c = {0};
  const char *names[] = {"status", "calibrate", "start", "stop"};
  int i = 0;
  while (op && i < 4 && strcmp(op, names[i]))
    i++;
  bool valid = op && i < 4 && id >= 1 && id <= 2147483647 && floor(id) == id;
  if (i == START)
    valid = valid && kg >= 0 && kg <= 2000;
  if (i == STATUS)
    valid = valid && after >= 0 && after <= 2147483646 && floor(after) == after;
  cJSON_Delete(j);
  if (!valid)
    return bad(req);
  static uint32_t ticket;
  c.id = ++ticket;
  c.op = i;
  if (i == START)
    c.kg = kg;
  if (i == STATUS)
    c.after = after;
  Reply r = {0};
  if (!xQueueSend(commands, &c, 0))
    return unavailable(req, "Busy");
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
  static char out[4096];
  int used = snprintf(
      out, sizeof out,
      "{\"id\":%u,\"boot\":%u,\"set\":%d,\"count\":%d,\"kg\":%.2f,\"active\":%"
      "d,\"ready\":%d,\"cal\":%d,\"gap\":%d,\"error\":\"%s\"",
      (unsigned)id, (unsigned)r.boot, r.set, r.count, r.kg, r.active, r.ready,
      r.cal, r.gap, r.error ? r.error : "");
  Rep *p = &r.rep;
  if (p->seq) {
    used += snprintf(out + used, sizeof out - used,
                     ",\"rep\":{\"seq\":%d,\"ms\":%d,\"peak\":%.2f,\"low\":%."
                     "2f,\"high\":%.2f,\"trace\":[",
                     p->seq, p->ms, p->peak, p->low, p->high);
    for (int k = 0; k < p->n; k++)
      used += snprintf(out + used, sizeof out - used, "%s[%d,%.2f]",
                       k ? "," : "", p->time[k], p->angle[k] / 100.);
    used += snprintf(out + used, sizeof out - used, "]}");
  }
  strcpy(out + used, "}");
  httpd_resp_set_type(req, "application/json");
  return httpd_resp_sendstr(req, out);
}
static esp_err_t timing(httpd_req_t *req) {
  timing_log();
  return httpd_resp_sendstr(req, "Timing snapshot printed to USB");
}
static esp_err_t cpu(httpd_req_t *req) {
  static char stats[4096];
  if (uxTaskGetNumberOfTasks() > 48)
    return unavailable(req, "Task count limit");
  vTaskGetRunTimeStats(stats);
  httpd_resp_set_type(req, "text/plain");
  return httpd_resp_sendstr(req, stats);
}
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
      {.uri = "/cpu", .method = HTTP_GET, .handler = cpu}};
  for (int i = 0; i < 4; i++)
    ESP_ERROR_CHECK(httpd_register_uri_handler(server, &routes[i]));
}