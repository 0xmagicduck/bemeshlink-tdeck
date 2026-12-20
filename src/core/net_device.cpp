// Wi-Fi station + HTTPS worker task. Requests never block the mesh/UI loop.
#include <Arduino.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include "net.h"
#include "settings.h"
#include "sys.h"
#include "root_cas.h"
#include <esp_heap_caps.h>
#include <mbedtls/platform.h>

namespace net {

static char g_ssid[33], g_pass[65];
static bool g_enabled;
static State g_state = State::Off;
static uint32_t g_connect_started;
static bool g_scanning;

struct Job {
  std::string method, url, body, ctype, key;
  Callback cb;
  void* ctx;
  Response resp;
};
static QueueHandle_t q_in, q_out;

// HTTPClient::getString() hands back bodies past 64 KB zero-filled after the first 65 536 bytes
// (score history, map bundles). writeToStream() into this sink keeps every byte, chunked or not.
struct BodySink : Stream {
  std::string& out;
  explicit BodySink(std::string& o) : out(o) {}
  size_t write(uint8_t c) override { out.push_back((char)c); return 1; }
  size_t write(const uint8_t* b, size_t n) override { out.append((const char*)b, n); return n; }
  int available() override { return 0; }
  int read() override { return -1; }
  int peek() override { return -1; }
  void flush() override {}
};

static void worker(void*) {
  for (;;) {
    Job* j;
    if (xQueueReceive(q_in, &j, portMAX_DELAY) != pdTRUE) continue;
    if (WiFi.status() != WL_CONNECTED) {
      j->resp.status = -1;
      j->resp.body = "offline";
    } else {
      WiFiClientSecure tls;
      tls.setCACert(ROOT_CAS);
      WiFiClient plain;
      HTTPClient http;
      http.setTimeout(15000);
      http.setUserAgent(std::string("BeMeshLink-TDeck/" BML_VERSION).c_str());
      bool https = j->url.rfind("https://", 0) == 0;
      if (!(https ? http.begin(tls, j->url.c_str()) : http.begin(plain, j->url.c_str()))) {
        j->resp.status = -2;
      } else {
        if (!j->ctype.empty()) http.addHeader("Content-Type", j->ctype.c_str());
        if (!j->key.empty()) http.addHeader("X-API-Key", j->key.c_str());
        int code = http.sendRequest(j->method.c_str(), (uint8_t*)j->body.data(), j->body.size());
        j->resp.status = code;
        if (code > 0) {
          if (http.getSize() > 0) j->resp.body.reserve(http.getSize());
          BodySink sink(j->resp.body);
          int got = http.writeToStream(&sink);
          if (got < 0) {   // connection lost mid-body: report it, never a partial body
            j->resp.status = got;
            j->resp.body = HTTPClient::errorToString(got).c_str();
          }
        } else {
          j->resp.body = HTTPClient::errorToString(code).c_str();
        }
        http.end();
      }
    }
    if (j->resp.status < 200 || j->resp.status >= 300 || j->resp.body.empty())   // failures only: the console stays quiet
      Serial.printf("net: %s %s -> %d, %u bytes\n", j->method.c_str(), j->url.c_str(), j->resp.status,
                    (unsigned)j->resp.body.size());
    xQueueSend(q_out, &j, portMAX_DELAY);
  }
}

static void start_connect() {
  if (!g_enabled || !g_ssid[0]) { g_state = State::Off; return; }
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.begin(g_ssid, g_pass);
  g_state = State::Connecting;
  g_connect_started = millis();
}

// The Arduino SDK pins mbedTLS to internal RAM (CONFIG_MBEDTLS_INTERNAL_MEM_ALLOC). With Wi-Fi, BLE and the
// display buffers up, ~50 KB is left there and a handshake fails with "Memory allocation failed":
// TLS buffers go to PSRAM, internal RAM only as a fallback.
static void* tls_calloc(size_t n, size_t size) {
  void* p = heap_caps_calloc(n, size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  return p ? p : heap_caps_calloc(n, size, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
}

void begin() {
  mbedtls_platform_set_calloc_free(tls_calloc, heap_caps_free);
  settings::get_str("wifi_ssid", g_ssid, sizeof g_ssid);
  settings::get_str("wifi_pass", g_pass, sizeof g_pass);
  g_enabled = settings::get_int("wifi_on", 1);
  q_in = xQueueCreate(8, sizeof(Job*));
  q_out = xQueueCreate(8, sizeof(Job*));
  xTaskCreatePinnedToCore(worker, "net", 12288, nullptr, 1, nullptr, 0);
  start_connect();
}

void loop() {
  Job* j;
  while (xQueueReceive(q_out, &j, 0) == pdTRUE) {
    if (j->cb) j->cb(j->resp, j->ctx);
    delete j;
  }
  if (g_state == State::Off) return;
  wl_status_t st = WiFi.status();
  if (st == WL_CONNECTED) g_state = State::Online;
  else if (g_state == State::Online) { g_state = State::Connecting; g_connect_started = millis(); }
  else if (g_state == State::Connecting && millis() - g_connect_started > 20000) g_state = State::Failed;
  else if (g_state == State::Failed && millis() - g_connect_started > 60000) start_connect();   // retry each minute
}

State state() { return g_state; }
const char* ssid() { return g_ssid; }
int8_t rssi() { return g_state == State::Online ? WiFi.RSSI() : 0; }
bool enabled() { return g_enabled; }

void set_enabled(bool on) {
  g_enabled = on;
  settings::set_int("wifi_on", on);
  if (on) start_connect();
  else { WiFi.disconnect(true); WiFi.mode(WIFI_OFF); g_state = State::Off; }
}

void connect(const char* ssid, const char* password) {
  snprintf(g_ssid, sizeof g_ssid, "%s", ssid);
  snprintf(g_pass, sizeof g_pass, "%s", password ? password : "");
  settings::set_str("wifi_ssid", g_ssid);
  settings::set_str("wifi_pass", g_pass);
  g_enabled = true;
  settings::set_int("wifi_on", 1);
  WiFi.disconnect();
  start_connect();
}

void scan_start() {
  if (WiFi.getMode() == WIFI_OFF) WiFi.mode(WIFI_STA);
  WiFi.scanNetworks(true);
  g_scanning = true;
}

int scan_results(Ap* out, int max) {
  int n = WiFi.scanComplete();
  if (n == WIFI_SCAN_RUNNING) return -1;
  if (n < 0) return 0;
  int k = 0;
  for (int i = 0; i < n && k < max; i++) {
    snprintf(out[k].ssid, sizeof out[k].ssid, "%s", WiFi.SSID(i).c_str());
    if (!out[k].ssid[0]) continue;
    out[k].rssi = WiFi.RSSI(i);
    out[k].secure = WiFi.encryptionType(i) != WIFI_AUTH_OPEN;
    k++;
  }
  return k;
}

void request(const char* method, const char* url, const std::string& body, const char* ctype,
             Callback cb, void* ctx, const char* api_key) {
  Job* j = new Job{method, url, body, ctype ? ctype : "", api_key ? api_key : "", cb, ctx, {0, ""}};
  if (xQueueSend(q_in, &j, 0) != pdTRUE) {
    j->resp = {-3, "busy"};
    xQueueSend(q_out, &j, portMAX_DELAY);
  }
}

const char* api_base() {
  static char base[64];
  settings::get_str("api_base", base, sizeof base, "https://bemeshlink.app");
  return base;
}
}  // namespace net
