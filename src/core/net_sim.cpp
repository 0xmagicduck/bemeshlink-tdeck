// Simulator network: online on "Maison", answers requests from sim/fixtures/<host>/<path> files.
#include "net.h"
#include <stdio.h>
#include <string.h>
#include <string>
#include <vector>

namespace net {
struct Pending { Callback cb; void* ctx; Response r; };
static std::vector<Pending> g_pending;
static bool g_on = true;

void begin() {}
void loop() {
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
void request(const char* method, const char* url, const std::string& body, const char*, Callback cb, void* ctx, const char*) {
  // https://host/path?query -> sim/fixtures/host/path (query dropped, "/" -> index)
  std::string u = url, path;
  size_t s = u.find("://");
  path = s == std::string::npos ? u : u.substr(s + 3);
  size_t q = path.find('?');
  if (q != std::string::npos) path = path.substr(0, q);
  if (!path.empty() && path.back() == '/') path += "index";
  std::string file = std::string(SIM_DIR "/fixtures/") + path;
  if (strcmp(method, "POST") == 0) file += ".post";
  Response r{404, "not found: " + file};
  if (FILE* f = fopen(file.c_str(), "rb")) {
    std::string data;
    char buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) data.append(buf, n);
    fclose(f);
    r = {200, data};
  }
  (void)body;
  g_pending.push_back({cb, ctx, r});
}
const char* api_base() { return "https://bemeshlink.app"; }
}  // namespace net
