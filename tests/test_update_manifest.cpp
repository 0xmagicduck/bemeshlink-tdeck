// Firmware manifest: parsing, signature (a manifest written by tools/release/release.py, signed with a
// throwaway key, checked with MeshCore's Ed25519), version codes, URL resolution and formatters.
// SOURCES: src/apps/update/ota_manifest.cpp .pio/libdeps/tdeck_plus/MeshCore/lib/ed25519/verify.c .pio/libdeps/tdeck_plus/MeshCore/lib/ed25519/ge.c .pio/libdeps/tdeck_plus/MeshCore/lib/ed25519/fe.c .pio/libdeps/tdeck_plus/MeshCore/lib/ed25519/sc.c .pio/libdeps/tdeck_plus/MeshCore/lib/ed25519/sha512.c
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <string>
#include "apps/update/ota_manifest.h"
#include "../.pio/libdeps/tdeck_plus/MeshCore/lib/ed25519/ed_25519.h"

using namespace otam;

// orlp's Ed25519 left-shifts negative numbers on purpose (well defined on every compiler we use).
extern "C" const char* __ubsan_default_options() { return "suppressions=" __FILE__ ".supp"; }

static const uint8_t TEST_PUB[32] = {0xcf, 0x71, 0x85, 0xaa, 0xb9, 0xe7, 0x3e, 0xd6,
  0x39, 0xa6, 0x4b, 0x0b, 0xeb, 0xd9, 0xb8, 0x63,
  0x26, 0x23, 0x35, 0xbc, 0xbf, 0x53, 0x59, 0xa1,
  0x26, 0x5e, 0xb5, 0x91, 0x66, 0xe1, 0x6d, 0x08};

// release.py output (UTF-8 as written) and the same manifest with every non-ASCII char escaped.
static const char* RAW = R"J({
  "format": 1,
  "device": "tdeck-plus",
  "channel": "stable",
  "version": "0.2.0",
  "build": 200099,
  "git": "9f52472",
  "date": "2026-12-20T13:19:08Z",
  "url": "bemeshlink-tdeck-plus-0.2.0.bin",
  "size": 10246,
  "sha256": "e1d7e1351e3ad0e6e696e36d3eff06615aaaba4ba0453ec1852926bf33014eab",
  "min_battery": 30,
  "notes": "Nouveautés :\n– Carte hors ligne plus rapide\n– Correctif « Suis-je entendu ? » 🇧🇪",
  "signature": "c244a2dfc8328287b8ae3102b6bd3569d1a36a4c60f735a530803ca6edee86f46197b0eefd0d2b391c082d54b308fd2d9d309aa83388e164db9bed0711bb1b02"
})J";
static const char* ASC = R"J({"format": 1, "device": "tdeck-plus", "channel": "stable", "version": "0.2.0", "build": 200099, "git": "9f52472", "date": "2026-12-20T13:19:08Z", "url": "bemeshlink-tdeck-plus-0.2.0.bin", "size": 10246, "sha256": "e1d7e1351e3ad0e6e696e36d3eff06615aaaba4ba0453ec1852926bf33014eab", "min_battery": 30, "notes": "Nouveaut\u00e9s :\n\u2013 Carte hors ligne plus rapide\n\u2013 Correctif \u00ab Suis-je entendu ? \u00bb \ud83c\udde7\ud83c\uddea", "signature": "c244a2dfc8328287b8ae3102b6bd3569d1a36a4c60f735a530803ca6edee86f46197b0eefd0d2b391c082d54b308fd2d9d309aa83388e164db9bed0711bb1b02"})J";

static bool sig_ok(const Manifest& m) {
  std::string msg = signed_message(m);
  return ed25519_verify(m.sig, (const unsigned char*)msg.data(), msg.size(), TEST_PUB) == 1;
}

static Err parse_s(const std::string& j, Manifest& m, const char* ch = "stable") { return parse(j.data(), j.size(), ch, m); }

static std::string replace(std::string s, const std::string& a, const std::string& b) {
  size_t p = s.find(a);
  assert(p != std::string::npos);
  return s.replace(p, a.size(), b);
}

int main() {
  // --- release.py <-> device: same message, valid signature, both encodings ---
  Manifest m, a;
  assert(parse_s(RAW, m) == Err::Ok);
  assert(m.version == "0.2.0" && m.build == 200099 && m.size == 10246 && m.min_battery == 30);
  assert(m.url == "bemeshlink-tdeck-plus-0.2.0.bin");
  assert(m.notes.find("Nouveautés :\n– Carte") == 0);
  assert(m.notes.find("🇧🇪") != std::string::npos);
  assert(sig_ok(m));
  assert(parse_s(ASC, a) == Err::Ok);
  assert(a.notes == m.notes && sig_ok(a));

  // --- tampering breaks the signature ---
  Manifest t;
  assert(parse_s(replace(RAW, "\"size\": 10246", "\"size\": 10247"), t) == Err::Ok && !sig_ok(t));
  assert(parse_s(replace(RAW, "rapide", "rapidE"), t) == Err::Ok && !sig_ok(t));
  assert(parse_s(replace(RAW, "\"min_battery\": 30", "\"min_battery\": 40"), t) == Err::Ok && !sig_ok(t));
  assert(parse_s(replace(RAW, "\"sha256\": \"e1", "\"sha256\": \"e2"), t) == Err::Ok && !sig_ok(t));
  // the url, git and date are not signed: the sha256 binds the image wherever it comes from
  assert(parse_s(replace(RAW, "\"url\": \"bemeshlink", "\"url\": \"https://mirror.example/bemeshlink"), t) == Err::Ok && sig_ok(t));

  // --- field checks ---
  assert(parse_s(RAW, t, "beta") == Err::Channel);   // a stable manifest served on the beta path
  assert(parse_s(replace(RAW, "\"tdeck-plus\"", "\"tdeck\""), t) == Err::Device);
  assert(parse_s(replace(RAW, "\"build\": 200099", "\"build\": 300099"), t) == Err::Build);
  assert(parse_s(replace(RAW, "\"format\": 1", "\"format\": 2"), t) == Err::Format);
  assert(parse_s(replace(RAW, "\"size\": 10246", "\"size\": \"10246\""), t) == Err::Format);
  assert(parse_s(replace(RAW, "\"sha256\": \"e1", "\"sha256\": \"e"), t) == Err::Format);
  assert(parse_s(replace(RAW, "\"signature\"", "\"signaturX\""), t) == Err::Missing);
  assert(parse_s(replace(RAW, "\"min_battery\": 30", "\"min_battery\": 5"), t) == Err::Ok && t.min_battery == 30);
  assert(parse_s(replace(RAW, "\"git\"", "\"extra\": null, \"git\""), t) == Err::Ok);   // unknown keys ignored
  assert(parse_s(replace(RAW, "\"git\"", "\"extra\": [1], \"git\""), t) == Err::Json);
  assert(parse_s(std::string(RAW) + "x", t) == Err::Json);
  assert(parse_s(std::string(RAW).substr(0, 200), t) == Err::Json);
  assert(parse_s("", t) == Err::Json);
  assert(parse_s(replace(RAW, "\\n", "\\q"), t) == Err::Json);
  assert(parse_s(replace(ASC, "\\ud83c\\udde7", "\\ud83c"), t) == Err::Json);   // lone surrogate
  assert(parse_s(replace(ASC, "\\u00e9", "\\u00ez"), t) == Err::Json);         // not a hex digit
  std::string big = replace(RAW, "rapide", std::string(2100, 'x'));
  assert(parse_s(big, t) == Err::Format);

  // --- version codes (mirror of release.py) ---
  assert(version_code("0.1.0") == 100099);
  assert(version_code("1.2.3") == 100200399);
  assert(version_code("1.2.3-beta.4") == 100200304);
  assert(version_code("1.2.3-beta.4") < version_code("1.2.3"));
  assert(version_code("1.2.3") < version_code("1.2.4-beta.1"));
  assert(version_code("0.9.9") < version_code("0.10.0"));
  assert(version_code("1.2") == 0 && version_code("1.2.3.4") == 0 && version_code("1.2.3-beta") == 0);
  assert(version_code("1.2.3-beta.99") == 0 && version_code("1000.0.0") == 0 && version_code("") == 0);
  assert(version_code("v1.2.3") == 0 && version_code("1.2.3 ") == 0 && version_code(nullptr) == 0);

  // --- URLs ---
  const char* base = "https://bemeshlink.app/firmware/tdeck-plus/stable/manifest.json";
  assert(resolve_url(base, "fw.bin") == "https://bemeshlink.app/firmware/tdeck-plus/stable/fw.bin");
  assert(resolve_url(base, "/dl/fw.bin") == "https://bemeshlink.app/dl/fw.bin");
  assert(resolve_url(base, "https://x.example/a.bin") == "https://x.example/a.bin");
  assert(resolve_url(base, "../beta/fw.bin") == "");
  assert(resolve_url(base, "ftp://x/a.bin") == "");
  assert(resolve_url(base, "") == "");
  assert(resolve_url("https://h.example", "/a.bin") == "https://h.example/a.bin");

  // --- formatters ---
  assert(fmt_size(1000) == "1 Ko");
  assert(fmt_size(840 * 1024) == "840 Ko");
  assert(fmt_size(1363148) == "1,3 Mo");
  assert(fmt_size(2 * 1024 * 1024) == "2,0 Mo");
  assert(fmt_ago(5) == "à l’instant");
  assert(fmt_ago(300) == "il y a 5 min");
  assert(fmt_ago(3 * 3600 + 5) == "il y a 3 h");
  assert(fmt_ago(2 * 86400) == "il y a 2 j");
  assert(fmt_date("2026-12-18T09:30:00Z") == "18 déc.");
  assert(fmt_date("2027-02-01") == "1 févr.");
  assert(fmt_date("") == "" && fmt_date("2026-13-01") == "" && fmt_date("hier") == "");
  assert(fmt_eta(1000, 2000000, 5000) == "");                    // too early to tell
  assert(fmt_eta(1000000, 2000000, 10000) == "environ 10 s");
  assert(fmt_eta(1000000, 2000000, 7000) == "environ 10 s");     // rounded up to 5 s steps
  assert(fmt_eta(100000, 2000000, 10000) == "environ 3 min");
  assert(fmt_eta(1999000, 2000000, 10000) == "environ 5 s");
  assert(fmt_eta(2000000, 2000000, 10000) == "");
  puts("update manifest: ok");
  return 0;
}
