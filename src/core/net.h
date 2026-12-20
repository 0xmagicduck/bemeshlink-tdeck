// Wi-Fi and HTTP(S) for apps. All requests run on a worker task; callbacks come back on the UI task.
#pragma once
#include <stdint.h>
#include <string>

namespace net {

enum class State : uint8_t { Off, Connecting, Online, Failed };

struct Ap { char ssid[33]; int8_t rssi; bool secure; };

void begin();                 // reads saved credentials, connects if enabled
void loop();                  // delivers callbacks; called by the main loop
State state();
const char* ssid();           // current or saved network, "" if none
int8_t rssi();
bool enabled();
void set_enabled(bool on);
void connect(const char* ssid, const char* password);   // saves and connects

void scan_start();
int scan_results(Ap* out, int max);   // -1 while scanning

struct Response { int status; std::string body; };   // status <= 0: transport error
typedef void (*Callback)(const Response& r, void* ctx);
// method "GET"/"POST"; body may be empty. Adds User-Agent "BeMeshLink-TDeck/<version>".
void request(const char* method, const char* url, const std::string& body, const char* content_type,
             Callback cb, void* ctx, const char* api_key = nullptr);

// Default origin for every bemeshlink.app call; can be changed in settings ("api_base").
const char* api_base();
}  // namespace net
