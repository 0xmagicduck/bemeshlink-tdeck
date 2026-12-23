// Conversation index and message history on SPIFFS (sys::file_*). Plain C++, host-tested.
//
// Layout: /msg_idx holds every conversation (Conv records); /msg_c<hash> (channel) and /msg_d<key>
// (direct) hold an append-only log of records. Reactions and delivery updates are appended as
// their own records and folded into the messages when a history is loaded; the log is rewritten
// (compacted) once it holds KEEP + SLACK records. Budget: at most KEEP messages per conversation and
// BUDGET bytes for all histories; past that the least recently active history is dropped.
#pragma once
#include <stdint.h>
#include <stddef.h>
#include "msg_codec.h"

namespace msgstore {

constexpr int MAX_CONVS = 64;
constexpr int KEEP = 100;               // messages kept per conversation
constexpr int SLACK = 40;               // extra records before a compaction
constexpr uint32_t BUDGET = 512 * 1024; // all history files together

enum Kind : uint8_t { CH = 1, DM = 2 };
enum Notify : uint8_t { NOTIFY_ALL = 0, NOTIFY_MENTIONS = 1, NOTIFY_MUTE = 2 };
enum ScopeMode : uint8_t { SCOPE_DEFAULT = 0, SCOPE_NONE = 1, SCOPE_REGION = 2 };
constexpr uint8_t CF_PINNED = 0x01;   // kept at the top of the list

struct Conv {
  uint8_t kind, notify, scope_mode, flags;   // flags: CF_*
  uint8_t key[32];      // DM: contact public key
  char name[32];        // channel: its name (identity); DM: contact name at last message
  char scope[24];       // SCOPE_REGION: region name without '#'
  char preview[64];     // last message, one line
  uint32_t last;        // epoch seconds of the last message (0 = none)
  uint32_t next_id;     // local message ids
  uint16_t unread, unread_mentions;
  uint16_t records;     // records in the history file
  uint16_t pad2;
  uint32_t bytes;       // history file size
};

// Message flags
constexpr uint8_t F_OUT = 0x01, F_MENTION = 0x08;
enum State : uint8_t { ST_NONE = 0, ST_SENDING = 1, ST_DELIVERED = 2, ST_FAILED = 3 };
inline uint8_t state_of(uint8_t flags) { return (flags >> 1) & 3; }
inline uint8_t with_state(uint8_t flags, uint8_t st) { return (uint8_t)((flags & ~0x06) | ((st & 3) << 1)); }

struct React { char emoji[28]; uint8_t count; uint8_t mine; };
struct Msg {
  uint32_t id, ts;      // ts: sender's clock (what reaction ids hash)
  uint8_t flags, hops;  // hops 0xFF = unknown
  int8_t snr4;          // SNR * 4
  uint8_t nreact;
  char sender[32];      // channel author (our own name for outgoing)
  char text[msg::MAX_TEXT + 4];
  React react[4];
};

// ---- index ----
bool begin();                         // loads /m/idx; safe to call again
// Conversation pointers stay valid until that conversation is removed (slots never move).
int count();                          // slot count; at() is nullptr for a free slot
Conv* at(int i);
Conv* find_channel(const char* name);
Conv* find_dm(const uint8_t key[32]);
Conv* add_channel(const char* name);  // existing or new
Conv* add_dm(const uint8_t key[32], const char* name);
void remove(Conv* c);                 // deletes the conversation and its history
void forget_history(Conv* c);
void dirty();                         // index changed; saved by flush()
void flush(bool now = false);         // writes the index if dirty (debounced by the caller's clock)
void path_of(const Conv* c, char* out, size_t cap);
// Indices of conversations, pinned first, then by last activity (newest first); returns n.
int sorted(int* out, int max);
uint32_t total_bytes();

// ---- history ----
// Appends a message; returns its id (0 on failure). Updates preview, last and counters.
// ts is the sender's clock; received = ours, what orders and dates the list (0 = same as ts).
uint32_t add_message(Conv* c, uint8_t flags, uint32_t ts, uint8_t hops, int8_t snr4,
                     const char* sender, const char* text, uint32_t received = 0);
void add_reaction(Conv* c, bool mine, const char* sender, const char* raw);   // raw wire text
void set_state(Conv* c, uint32_t id, uint8_t state);
// Loads the last `cap` messages (oldest first) with reactions and states folded; returns n.
// Compacts the file when it has grown past KEEP + SLACK records.
int load(Conv* c, Msg* out, int cap);
// Folds one reaction into an already loaded list; returns the message index, -1 when none matches.
int apply_reaction(Msg* msgs, int n, bool channel, bool mine, const char* raw);
// One-line preview for a message body ("Vous : ...", replies and reactions read naturally).
void make_preview(char* out, size_t cap, bool channel, bool out_msg, const char* sender, const char* text);
}  // namespace msgstore
