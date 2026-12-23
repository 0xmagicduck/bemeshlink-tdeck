// Text conventions shared with the MeshCore phone apps (see FORMAT.md): reactions, replies,
// mentions, channel "sender: body" lines, PSK and share-link encodings, plus small helpers the
// messages screens need. Plain C++ (no LVGL, no Arduino) so tests/test_messages_codec.cpp covers it.
#pragma once
#include <stdint.h>
#include <stddef.h>

namespace msg {

// ---- MeshCore limits (BaseChatMesh.h: MAX_TEXT_LEN = 10 * CIPHER_BLOCK_SIZE) ----
constexpr int MAX_TEXT = 160;
// Direct text may use all 160 bytes; channel text shares them with "<node name>: ".
inline int max_direct_bytes() { return MAX_TEXT; }
int max_channel_bytes(const char* node_name);

// ---- UTF-8 ----
// Longest prefix of s that fits max_bytes and ends on a code point boundary.
size_t utf8_fit(const char* s, size_t max_bytes);
// Byte length of the first n code points.
size_t utf8_cps(const char* s, size_t n);
// Next code point, advancing p; malformed bytes read as U+FFFD.
uint32_t utf8_next(const char*& p);

// ---- hashing ----
void sha256(const uint8_t* data, size_t len, uint8_t out[32]);
// MeshCore One message id: Crockford base32 of the first 5 bytes of sha256(text || ts LE32).
void mc1_hash(const char* text, uint32_t ts, char out[9]);
// MeshCore Open v3 id: low 16 bits of the Dart String.hashCode of ts + [sender] + first 5 UTF-16 units.
uint16_t mco_hash(uint32_t ts, const char* sender /* nullptr in a DM */, const char* text);

// ---- reactions ----
enum class ReactKind : uint8_t { None, MC1, MCO };
struct Reaction {
  ReactKind kind;
  char emoji[32];      // UTF-8 grapheme
  char target[32];     // MC1 channel form: whose message it answers ("" in DMs)
  char hash[9];        // MC1: 8 canonical Crockford chars; MCO: 4 hex chars
};
// Parses a received body (channel body without "sender: ", or DM text). False = ordinary text.
bool parse_reaction(const char* text, bool channel, Reaction& out);
// Builds what MeshCore One sends: "@[sender]emoji\nhash" (channel) or "emoji\nhash" (DM).
// target_sender/target_text/target_ts describe the message reacted to. Returns bytes written.
int build_reaction(char* out, size_t cap, bool channel, const char* emoji,
                   const char* target_sender, const char* target_text, uint32_t target_ts);
// Does message (sender, text, ts) match r? sender = channel author (nullptr in a DM).
bool reaction_matches(const Reaction& r, const char* sender, const char* text, uint32_t ts);
// MeshCore Open's fixed emoji table (wire indexes); exposed for tests.
int mco_emoji_count();
const char* mco_emoji(int index);

// ---- replies ----
// MeshCore One quote reply: "@[Name]\n>snippet\nbody". snippet = first 10 characters of the quoted
// text (leading mention stripped) plus ".." when longer.
struct Reply {
  char name[32];
  char snippet[64];
  const char* body;    // points into the parsed text
};
bool parse_reply(const char* text, Reply& out);
// Writes the prefix "@[name]\n>snippet\n" for quoting quoted_text; returns bytes written.
int build_reply_prefix(char* out, size_t cap, const char* name, const char* quoted_text);

// ---- mentions ----
struct Span { uint16_t start, len; bool me; };   // byte range of "@[name]" in text
// Finds up to max mentions; me = names my_name (case-insensitive). Returns the count.
int find_mentions(const char* text, const char* my_name, Span* out, int max);
bool mentions_me(const char* text, const char* my_name);

// ---- channel lines ----
// Splits "sender: body". Without a separator the sender is empty and body is the whole text.
void split_channel_text(const char* text, char* sender, size_t sender_cap, const char** body);

// ---- search ----
// Does text contain needle, ignoring case and French accents ("eglise" finds "Église")?
bool fold_contains(const char* text, const char* needle);

// ---- presentation helpers ----
uint8_t color_index(const char* name, uint8_t palette_size);   // stable per name
// French relative time for lists: "à l’instant", "5 min", "14:02", "hier", "lun.", "12 déc.".
// now/ts in epoch seconds, tm_* already in local time (caller converts).
struct Clock { int year, yday, wday, hour, min, mday, mon; };
void relative_time(char* out, size_t cap, uint32_t now, uint32_t ts, const Clock& now_tm, const Clock& ts_tm);

// ---- keys and links ----
int base64_encode(const uint8_t* in, size_t len, char* out, size_t cap);
int base64_decode(const char* in, uint8_t* out, size_t cap);   // -1 on bad input
// Accepts a PSK as base64 (16 or 32 bytes) or 32/64 hex chars; writes canonical base64.
bool normalize_psk(const char* in, char* b64_out, size_t cap);
// meshcore://channel/add?name=<urlenc>&secret=<hex>  (docs.meshcore.io/qr_codes)
int channel_link(char* out, size_t cap, const char* name, const uint8_t* secret, int secret_len);
// "#Mon Canal" -> "#mon-canal": lower case, spaces to dashes, leading '#' added.
void hashtag_name(const char* in, char* out, size_t cap);

// ---- links in messages: the T-Deck has no browser, so they are shown as a QR code ----
// Longest QR target offered: QR version 9 at ECC M (lv_qrcode's level) holds 180 bytes and still
// gets 3 px modules on the screen. A message holds 160 bytes, so only a test can go beyond.
constexpr int MAX_URL = 180;
struct Link { uint16_t start, len; bool www; };   // byte range in text; www = no scheme written
// http://, https://, meshcore:// and bare www. links, trailing punctuation trimmed. Returns the count.
int find_links(const char* text, Link* out, int max);
// QR target: scheme lower-cased, "https://" in front of a www. link. Returns its length.
int link_url(const char* text, const Link& l, char* out, size_t cap);
// Row form: no http(s)://, www. nor query (meshcore:// stays); the middle of the path elided beyond max_chars.
void link_short(const char* text, const Link& l, char* out, size_t cap, int max_chars);
// Side in modules of the QR code lv_qrcode draws for len bytes (ECC M, byte mode); 0 above MAX_URL.
int qr_modules(int len);

// ---- meshcore:// links received or pasted (docs.meshcore.io/qr_codes) ----
struct MeshLink {
  bool channel;          // channel/add, else contact/add
  char name[32];
  uint8_t key[32];       // contact public key, or channel secret
  int key_len;           // 32 (contact), 16 or 32 (channel)
  uint8_t type;          // contact: 1 chat, 2 repeater, 3 room, 4 sensor
};
// url = one link (as link_url returns it), surrounding spaces allowed. False = not a usable link.
bool parse_mesh_link(const char* url, MeshLink& out);
// First "lat,lon" pair of decimal degrees in text (at least 3 decimals each, so prices and versions
// don't count). False when none.
bool find_coords(const char* text, double& lat, double& lon);

// ---- DM delivery ----
// What to do when attempt `attempt` (0-based) timed out. MeshCore apps retry on the known
// direct path, then reset the path and flood; we stop after 3 attempts.
enum class Retry : uint8_t { Direct, Flood, GiveUp };
constexpr int MAX_ATTEMPTS = 3;
Retry next_retry(int attempt_done, bool has_path);

// ---- echoes: repeaters that relayed one of our messages ----
// Every relay we hear of our own packet is an echo; its first path entry is the repeater that
// heard us directly. snr4 is that repeater's SNR as we heard it, known only when it was the sender.
struct Relay { uint8_t id[3], id_len, hops; bool direct; int8_t snr4; };
struct Heard { uint8_t repeats, n; Relay r[6]; };
void heard_add(Heard& h, const uint8_t* id, uint8_t id_len, uint8_t hops, bool direct, float snr);
}  // namespace msg
