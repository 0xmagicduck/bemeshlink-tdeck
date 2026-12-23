// Merle: the request body, the event stream (cut anywhere), the answer as plain text and the links.
// SOURCES: src/apps/merle/merle_core.cpp src/apps/network/netdata.cpp src/apps/network/jsonr.cpp
#include "apps/merle/merle_core.h"
#include "apps/network/jsonr.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <string>

using namespace merle;

static const char* name(uint32_t id) { return id == 0x0eac7b61 ? "Dansaert" : nullptr; }

int main() {
  std::string root = __FILE__;
  root = root.substr(0, root.rfind("/tests/"));
  FILE* f = fopen((root + "/sim/fixtures/bemeshlink.app/api/v1/ask.post").c_str(), "rb");
  assert(f);
  std::string s;
  char buf[256];
  size_t n;
  while ((n = fread(buf, 1, sizeof buf, f)) > 0) s.append(buf, n);
  fclose(f);

  // whatever the size of the network chunks, the same answer
  std::string first;
  for (size_t step : {(size_t)1, (size_t)7, s.size()}) {
    Turn t;
    Sse sse;
    for (size_t i = 0; i < s.size(); i += step) sse.feed(s.data() + i, s.size() - i < step ? s.size() - i : step, t);
    assert(t.state == Turn::Done && !t.cut);
    assert(t.answer.rfind("Oui,", 0) == 0);   // the discarded preamble is gone
    assert(t.sources.size() == 3 && t.actions.size() == 2 && t.actions[0].what == "relay");
    if (first.empty()) first = t.answer;
    assert(t.answer == first);
  }
  // a text shown while it arrives never leaks markup
  for (size_t i = 0; i <= first.size(); i++) {
    std::string r = readable(first.substr(0, i), name);
    assert(r.find('*') == std::string::npos && r.find("[[") == std::string::npos && r.find('`') == std::string::npos);
  }
  std::string r = readable(first, name);
  assert(r.find("Dansaert relaie") != std::string::npos && r.find("\n• le répéteur ") != std::string::npos);
  assert(readable("[[pas une ref]] [a]", name) == "[[pas une ref]] [a]");

  Turn e;
  Sse sse;
  const char* err = "event: error\r\ndata: {\"code\":\"budget\"}\r\n\r\nevent: text\ndata: {\"t\":\"x\"}\n\n";
  sse.feed(err, strlen(err), e);
  assert(e.state == Turn::Error && e.code == "budget" && e.answer.empty() && !can_retry(e.code));

  // body: valid JSON, only finished turns, the last three
  std::vector<Turn> history(5);
  for (int i = 0; i < 5; i++) { history[i].question = "q" + std::to_string(i); history[i].answer = "a\"\n"; history[i].state = Turn::Done; }
  history[4].state = Turn::Error;
  std::string body = request_body("Ça \"va\" ?\n", history, "0eac7b61", "be-bru");
  jr::V v = jr::parse(body.data(), body.size());
  assert(v && v.e == body.data() + body.size());
  int turns = 0;
  jr::V it;
  for (jr::V h = jr::get(v, "history"); jr::next(h, it);) turns++;
  assert(turns == 6 && body.find("\"q0\"") == std::string::npos && body.find("\"q4\"") == std::string::npos);
  assert(jr::str_eq(jr::path(v, "context.view"), "ask") && jr::str_eq(jr::path(v, "context.relay"), "0eac7b61"));
  body = request_body(std::string(600, 'a'), {}, "", "");
  assert(body.find("history") == std::string::npos && body.find("context") == std::string::npos && body.size() < 540);

  const std::string base = "https://bemeshlink.app";
  assert(source_url(base, "#node=ab") == base + "/#node=ab");
  assert(source_url(base, "privacy.html#assistant") == base + "/privacy.html#assistant");
  assert(source_url(base, "https://evil.example/x") == "" && source_url(base, "javascript:alert(1)") == "");
  puts("merle ok");
}
