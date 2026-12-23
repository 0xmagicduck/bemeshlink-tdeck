// Simulator network: online on "Maison", answers requests from sim/fixtures/<host>/<path> files.
#include "net.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <vector>

namespace net {
struct Pending { Callback cb; void* ctx; Response r; };
static std::vector<Pending> g_pending;
static bool g_on = true;

void begin() {}
// stream(): the fixture is handed over a few bytes per loop pass, so answers appear progressively.
// BML_SIM_ASK="429:daily" refuses the question instead.
static std::string g_stream;
static size_t g_spos;
static Response g_send;
static StreamData g_on_data;
static Callback g_done;
static void* g_sctx;

void loop() {
  if (g_done) {
    if (g_spos < g_stream.size()) {
      size_t n = g_stream.size() - g_spos < 8 ? g_stream.size() - g_spos : 8;
      g_spos += n;
      g_on_data(g_stream.data() + g_spos - n, n, g_sctx);
    } else {
      Callback done = g_done;
      g_done = nullptr;
      done(g_send, g_sctx);
    }
  }
  auto p = g_pending;
  g_pending.clear();
  for (auto& x : p) x.cb(x.r, x.ctx);
}
State state() { return g_on ? State::Online : State::Off; }
const char* ssid() { return "Maison"; }
int8_t rssi() { return -58; }
bool enabled() { return g_on; }
void set_enabled(bool on) { g_on = on; }
void connect(const char*, const char*) { g_on = true; }
void scan_start() {}
int scan_results(Ap* out, int max) {
  const Ap aps[] = {{"Maison", -48, true}, {"Proximus-Home-7F2A", -67, true}, {"Telenet-Wifree", -73, false}, {"VOO-3B19", -81, true}};
  int n = 0;
  for (auto& a : aps) if (n < max) out[n++] = a;
  return n;
}

bool busy() { return false; }

// https://host/path?query -> sim/fixtures/host/path (query dropped, "/" -> index). Missing "dir/<name>"
// falls back to "dir_item", for routes that take a key (nodes/<pk>, history/<pk>).
static Response fixture(const char* method, const char* url) {
  std::string u = url;
  size_t s = u.find("://");
  std::string path = s == std::string::npos ? u : u.substr(s + 3);
  path = path.substr(0, path.find('?'));
  if (!path.empty() && path.back() == '/') path += "index";
  std::string file = std::string(SIM_DIR "/fixtures/") + path;
  if (strcmp(method, "POST") == 0) file += ".post";
  FILE* f = fopen(file.c_str(), "rb");
  if (!f && file.rfind('/') != std::string::npos) f = fopen((file.substr(0, file.rfind('/')) + "_item").c_str(), "rb");
  if (!f) return {404, "not found: " + file};
  std::string data;
  char buf[4096];
  size_t n;
  while ((n = fread(buf, 1, sizeof buf, f)) > 0) data.append(buf, n);
  fclose(f);
  return {200, data};
}
void request(const char* method, const char* url, const std::string& body, const char*, Callback cb, void* ctx, const char*) {
  // https://host/path?query -> sim/fixtures/host/path (query dropped, "/" -> index)
  (void)body;
  g_pending.push_back({cb, ctx, fixture(method, url)});
}

bool stream(const char* url, const std::string&, StreamData on_data, Callback done, void* ctx) {
  if (g_done) return false;
  Response r = fixture("POST", url);
  g_stream = r.status == 200 ? r.body : "";
  g_spos = 0;
  g_send = {r.status, r.status == 200 ? "" : r.body};
  if (const char* e = getenv("BML_SIM_ASK")) {   // "status:code"
    g_stream = "";
    const char* c = strchr(e, ':');
    g_send = {atoi(e), std::string("{\"code\":\"") + (c ? c + 1 : "unavailable") + "\"}"};
  }
  g_on_data = on_data;
  g_done = done;
  g_sctx = ctx;
  return true;
}
void stream_cancel() {
  if (!g_done) return;
  g_stream.clear();
  g_spos = 0;
  g_send = {0, ""};
}
const char* api_base() { return "https://bemeshlink.app"; }
}  // namespace net
