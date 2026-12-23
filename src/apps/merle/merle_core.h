// Merle, the assistant of bemeshlink.app: what goes into POST /api/v1/ask and what comes back.
// The answer is a stream of Server-Sent Events (status, text, discard, sources, actions, handoff, done,
// error). Plain C++ (no LVGL, no Arduino) so tests/test_merle.cpp covers it.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string>
#include <vector>

namespace merle {

constexpr size_t MAX_QUESTION = 500;   // bytes (the server takes 500 characters)

struct Source { std::string href, label; };
struct Action { std::string what, ref; };   // what: relay, incident, watch, map, node, privacy, hour

struct Turn {
  enum State : uint8_t { Waiting, Writing, Done, Stopped, Error };
  std::string question, answer, tool, code;   // tool: what Merle is reading; code: why it failed
  std::vector<Source> sources;                // 6 at most
  std::vector<Action> actions;                // 3 at most
  State state = Waiting;
  bool cut = false, handoff = false;
  bool running() const { return state == Waiting || state == Writing; }
};

// Splits the stream into events: "event: NAME\ndata: JSON\n\n".
struct Sse {
  std::string buf;
  void feed(const char* data, size_t n, Turn& turn);
};
void apply(Turn& turn, const std::string& event, const std::string& data);

// The request body. history: the finished turns before this one, the last 3 are sent. relay (8 to 64
// lowercase hex) and area (be-xxx) say what the user is looking at; either may be empty.
std::string request_body(const std::string& question, const std::vector<Turn>& history, const std::string& relay,
                         const std::string& area);

// Name behind an 8 hex [[ref]], nullptr when unknown.
typedef const char* (*NameFn)(uint32_t id);
// The answer's light markdown as plain text: ** and ` removed, "- " lists as bullets, [[ref]] as names.
// Safe on a text cut anywhere (it arrives piece by piece).
std::string readable(const std::string& md, NameFn name);

// Full address of a source the server cites, "" for anything that does not lead to the site or its repository.
std::string source_url(const std::string& base, const std::string& href);
std::string source_label(const Source& s);

// French words for a refusal or failure (status: HTTP, <= 0 = transport) and for a tool step.
const char* error_fr(const std::string& code, int status);
bool can_retry(const std::string& code);
const char* tool_fr(const std::string& tool);
}  // namespace merle
