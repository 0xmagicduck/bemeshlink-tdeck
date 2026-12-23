// See msg_store.h.
#include "msg_store.h"
#include "core/sys.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

namespace msgstore {

// Flat names: SPIFFS has no directories (and the simulator mirrors files 1:1).
static const char IDX[] = "/msg_idx";
static const uint32_t MAGIC = 0x314D4C42;   // "BLM1"

enum RecKind : uint8_t { R_MSG = 1, R_REACT = 2, R_STATE = 3 };
struct RecHead {
  uint8_t kind, flags, hops;
  int8_t snr4;
  uint32_t ts, id;
  uint8_t name_len, text_len, nreact, pad;
};

static Conv* g_conv;   // MAX_CONVS, malloc'd (PSRAM on the device)
static int g_n;
static bool g_loaded, g_dirty;

static void ensure() {
  if (!g_conv) g_conv = (Conv*)calloc(MAX_CONVS, sizeof(Conv));
}

bool begin() {
  ensure();
  if (g_loaded || !g_conv) return g_conv != nullptr;
  g_loaded = true;
  g_n = 0;
  uint32_t size = sys::file_size(IDX);
  if (size < 8) return true;
  uint8_t* buf = (uint8_t*)malloc(size);
  uint32_t len = 0;
  if (buf && sys::file_read(IDX, buf, size, len) && len >= 8) {
    uint32_t magic; uint16_t n, sz;
    memcpy(&magic, buf, 4); memcpy(&n, buf + 4, 2); memcpy(&sz, buf + 6, 2);
    if (magic == MAGIC && sz == sizeof(Conv) && n <= MAX_CONVS && 8 + (uint32_t)n * sz <= len) {
      memcpy(g_conv, buf + 8, (size_t)n * sz);
      g_n = n;
      for (int i = 0; i < g_n; i++) {   // never trust strings from flash
        Conv& c = g_conv[i];
        c.name[sizeof c.name - 1] = c.scope[sizeof c.scope - 1] = c.preview[sizeof c.preview - 1] = 0;
      }
    }
  }
  free(buf);
  return true;
}

int count() { return g_n; }   // slots, some may be free: at() returns nullptr for those
Conv* at(int i) { return i >= 0 && i < g_n && g_conv[i].kind ? &g_conv[i] : nullptr; }
void dirty() { g_dirty = true; }

void flush(bool) {
  if (!g_dirty || !g_conv) return;
  uint32_t len = 8 + (uint32_t)g_n * sizeof(Conv);
  uint8_t* buf = (uint8_t*)malloc(len);
  if (!buf) return;
  uint16_t n = (uint16_t)g_n, sz = sizeof(Conv);
  memcpy(buf, &MAGIC, 4); memcpy(buf + 4, &n, 2); memcpy(buf + 6, &sz, 2);
  memcpy(buf + 8, g_conv, (size_t)g_n * sizeof(Conv));
  if (sys::file_write(IDX, buf, len)) g_dirty = false;
  free(buf);
}

void path_of(const Conv* c, char* out, size_t cap) {
  if (c->kind == DM) {
    snprintf(out, cap, "/msg_d%02x%02x%02x%02x%02x%02x", c->key[0], c->key[1], c->key[2], c->key[3], c->key[4], c->key[5]);
  } else {
    uint32_t h = 2166136261u;
    for (const char* p = c->name; *p; p++) { h ^= (uint8_t)*p; h *= 16777619u; }
    snprintf(out, cap, "/msg_c%08x", (unsigned)h);
  }
}

Conv* find_channel(const char* name) {
  for (int i = 0; i < g_n; i++) if (g_conv[i].kind == CH && !strcmp(g_conv[i].name, name)) return &g_conv[i];
  return nullptr;
}
Conv* find_dm(const uint8_t key[32]) {
  for (int i = 0; i < g_n; i++) if (g_conv[i].kind == DM && !memcmp(g_conv[i].key, key, 32)) return &g_conv[i];
  return nullptr;
}

// Frees a slot when full: the least recently active direct conversation goes first.
static Conv* new_slot() {
  ensure();
  if (!g_conv) return nullptr;
  for (int i = 0; i < g_n; i++) if (!g_conv[i].kind) return &g_conv[i];   // slots are stable: reuse holes
  if (g_n < MAX_CONVS) { memset(&g_conv[g_n], 0, sizeof(Conv)); return &g_conv[g_n++]; }
  int victim = -1;
  for (int i = 0; i < g_n; i++)
    if (g_conv[i].kind == DM && !(g_conv[i].flags & CF_PINNED) && (victim < 0 || g_conv[i].last < g_conv[victim].last)) victim = i;
  if (victim < 0) return nullptr;
  forget_history(&g_conv[victim]);
  memset(&g_conv[victim], 0, sizeof(Conv));   // not remove(): it would shrink g_n past a last-slot victim
  dirty();
  return &g_conv[victim];
}

Conv* add_channel(const char* name) {
  if (Conv* c = find_channel(name)) return c;
  Conv* c = new_slot();
  if (!c) return nullptr;
  c->kind = CH;
  c->next_id = 1;
  snprintf(c->name, sizeof c->name, "%s", name);
  dirty();
  return c;
}

Conv* add_dm(const uint8_t key[32], const char* name) {
  Conv* c = find_dm(key);
  if (!c) {
    c = new_slot();
    if (!c) return nullptr;
    c->kind = DM;
    c->next_id = 1;
    memcpy(c->key, key, 32);
    dirty();
  }
  if (name && *name && strcmp(c->name, name)) { snprintf(c->name, sizeof c->name, "%s", name); dirty(); }
  return c;
}

void forget_history(Conv* c) {
  char p[24];
  path_of(c, p, sizeof p);
  sys::file_remove(p);
  c->records = 0;
  c->bytes = 0;
  dirty();
}

void remove(Conv* c) {
  if (!c) return;
  forget_history(c);
  memset(c, 0, sizeof *c);   // a hole: other Conv pointers stay valid
  while (g_n && !g_conv[g_n - 1].kind) g_n--;
  dirty();
}

int sorted(int* out, int max) {
  int n = 0;
  for (int i = 0; i < g_n && n < max; i++) if (g_conv[i].kind) out[n++] = i;
  for (int i = 1; i < n; i++) {   // insertion sort: n <= 64
    int v = out[i], j = i - 1;
    auto before = [](const Conv& a, const Conv& b) {   // a sorts before b
      bool pa = a.flags & CF_PINNED, pb = b.flags & CF_PINNED;
      return pa != pb ? pa : a.last > b.last;
    };
    while (j >= 0 && before(g_conv[v], g_conv[out[j]])) { out[j + 1] = out[j]; j--; }
    out[j + 1] = v;
  }
  return n;
}

uint32_t total_bytes() {
  uint32_t t = 0;
  for (int i = 0; i < g_n; i++) t += g_conv[i].bytes;
  return t;
}

// ---------------------------------------------------------------- records
static int encode(uint8_t* buf, size_t cap, uint8_t kind, uint8_t flags, uint8_t hops, int8_t snr4,
                  uint32_t ts, uint32_t id, const char* name, const char* text, const React* rx, int nrx) {
  size_t nl = name ? strlen(name) : 0, tl = text ? strlen(text) : 0;
  if (nl > 31) nl = msg::utf8_fit(name, 31);
  if (tl > 255) tl = msg::utf8_fit(text, 255);
  RecHead h{kind, flags, hops, snr4, ts, id, (uint8_t)nl, (uint8_t)tl, (uint8_t)nrx, 0};
  size_t need = sizeof h + nl + tl;
  for (int i = 0; i < nrx; i++) need += 3 + strlen(rx[i].emoji);
  if (need > cap) return -1;
  size_t o = 0;
  memcpy(buf, &h, sizeof h); o += sizeof h;
  if (nl) memcpy(buf + o, name, nl);
  o += nl;
  if (tl) memcpy(buf + o, text, tl);
  o += tl;
  for (int i = 0; i < nrx; i++) {
    uint8_t el = (uint8_t)strlen(rx[i].emoji);
    buf[o++] = rx[i].count; buf[o++] = rx[i].mine; buf[o++] = el;
    memcpy(buf + o, rx[i].emoji, el); o += el;
  }
  return (int)o;
}

static void enforce_budget(Conv* keep) {
  while (total_bytes() > BUDGET) {
    Conv* victim = nullptr;
    for (int i = 0; i < g_n; i++) {
      Conv* c = &g_conv[i];
      if (c != keep && c->bytes && (!victim || c->last < victim->last)) victim = c;
    }
    if (!victim) break;
    forget_history(victim);
  }
}

static bool append_rec(Conv* c, const uint8_t* rec, int len) {
  char p[24];
  path_of(c, p, sizeof p);
  if (!sys::file_append(p, rec, (uint32_t)len)) return false;
  c->records++;
  c->bytes += (uint32_t)len;
  dirty();
  if (c->records >= KEEP + SLACK) {
    Msg* tmp = (Msg*)malloc(sizeof(Msg) * KEEP);
    if (tmp) { load(c, tmp, KEEP); free(tmp); }
  }
  enforce_budget(c);
  return true;
}

void make_preview(char* out, size_t cap, bool channel, bool out_msg, const char* sender, const char* text) {
  msg::Reply rp;
  const char* body = msg::parse_reply(text, rp) ? rp.body : text;
  char flat[96];
  size_t n = msg::utf8_fit(body, sizeof flat - 1);
  memcpy(flat, body, n);
  flat[n] = 0;
  for (char* p = flat; *p; p++) if (*p == '\n' || *p == '\r') *p = ' ';
  // "@[Name]" reads as "@Name" in a one-line preview
  for (char* p = flat; (p = strstr(p, "@[")) != nullptr;) {
    char* close = strchr(p + 2, ']');
    if (!close) break;
    memmove(p + 1, p + 2, (size_t)(close - p - 2));
    memmove(close - 1, close + 1, strlen(close + 1) + 1);
    p = close - 1;
  }
  if (out_msg) snprintf(out, cap, "Vous : %s", flat);
  else if (channel && sender && *sender) snprintf(out, cap, "%s : %s", sender, flat);
  else snprintf(out, cap, "%s", flat);
  out[msg::utf8_fit(out, cap - 1)] = 0;
}

uint32_t add_message(Conv* c, uint8_t flags, uint32_t ts, uint8_t hops, int8_t snr4, const char* sender, const char* text, uint32_t received) {
  if (!c) return 0;
  uint8_t rec[sizeof(RecHead) + 32 + 256];
  uint32_t id = c->next_id++;
  int len = encode(rec, sizeof rec, R_MSG, flags, hops, snr4, ts, id, sender, text, nullptr, 0);
  if (len < 0) return 0;
  // a room post is signed: its author is not the conversation's name, so the preview says who
  bool named = c->kind == CH || (sender && *sender && strcmp(sender, c->name));
  make_preview(c->preview, sizeof c->preview, named, flags & F_OUT, sender, text);
  c->last = received ? received : ts;
  dirty();
  return append_rec(c, rec, len) ? id : 0;
}

void add_reaction(Conv* c, bool mine, const char* sender, const char* raw) {
  if (!c) return;
  uint8_t rec[sizeof(RecHead) + 32 + 256];
  int len = encode(rec, sizeof rec, R_REACT, mine ? F_OUT : 0, 0xFF, 0, 0, 0, sender, raw, nullptr, 0);
  if (len > 0) append_rec(c, rec, len);
}

void set_state(Conv* c, uint32_t id, uint8_t st) {
  if (!c) return;
  uint8_t rec[sizeof(RecHead)];
  int len = encode(rec, sizeof rec, R_STATE, st, 0xFF, 0, 0, id, nullptr, nullptr, nullptr, 0);
  if (len > 0) append_rec(c, rec, len);
}

int apply_reaction(Msg* m, int n, bool channel, bool mine, const char* raw) {
  msg::Reaction r;
  if (!msg::parse_reaction(raw, channel, r)) return -1;
  for (int i = n - 1; i >= 0; i--) {
    if (!msg::reaction_matches(r, channel ? m[i].sender : nullptr, m[i].text, m[i].ts)) continue;
    Msg& t = m[i];
    for (int k = 0; k < t.nreact; k++) {
      if (!strcmp(t.react[k].emoji, r.emoji)) {
        if (mine && t.react[k].mine) return i;   // our own reaction is counted once
        if (t.react[k].count < 255) t.react[k].count++;
        if (mine) t.react[k].mine = 1;
        return i;
      }
    }
    if (t.nreact < 4) {
      React& x = t.react[t.nreact++];
      snprintf(x.emoji, sizeof x.emoji, "%s", r.emoji);
      x.count = 1;
      x.mine = mine;
    }
    return i;
  }
  return -1;
}

static void push(Msg* out, int cap, int& n, const Msg& m) {
  if (n == cap) { memmove(out, out + 1, sizeof(Msg) * (cap - 1)); n--; }
  out[n++] = m;
}

int load(Conv* c, Msg* out, int cap) {
  if (!c || cap <= 0) return 0;
  char p[24];
  path_of(c, p, sizeof p);
  uint32_t size = sys::file_size(p);
  if (!size) { if (c->records || c->bytes) { c->records = 0; c->bytes = 0; dirty(); } return 0; }
  uint8_t* buf = (uint8_t*)malloc(size);
  if (!buf) return 0;
  uint32_t len = 0;
  if (!sys::file_read(p, buf, size, len)) { free(buf); return 0; }
  int n = 0, records = 0;
  uint32_t o = 0;
  while (o + sizeof(RecHead) <= len) {
    RecHead h;
    memcpy(&h, buf + o, sizeof h);
    uint32_t body = o + sizeof h;
    if (h.name_len > 31 || body + h.name_len + h.text_len > len) break;   // corrupt or torn tail: keep what is whole
    char name[32], text[256];
    memcpy(name, buf + body, h.name_len); name[h.name_len] = 0;
    memcpy(text, buf + body + h.name_len, h.text_len); text[h.text_len] = 0;
    uint32_t q = body + h.name_len + h.text_len;
    Msg m;
    memset(&m, 0, sizeof m);
    bool ok = true;
    for (int i = 0; i < h.nreact; i++) {
      if (q + 3 > len || q + 3 + buf[q + 2] > len) { ok = false; break; }
      if (m.nreact < 4 && buf[q + 2] < sizeof(m.react[0].emoji)) {
        React& x = m.react[m.nreact++];
        x.count = buf[q]; x.mine = buf[q + 1];
        memcpy(x.emoji, buf + q + 3, buf[q + 2]); x.emoji[buf[q + 2]] = 0;
      }
      q += 3 + buf[q + 2];
    }
    if (!ok) break;
    o = q;
    records++;
    if (h.kind == R_MSG) {
      m.id = h.id; m.ts = h.ts; m.flags = h.flags; m.hops = h.hops; m.snr4 = h.snr4;
      snprintf(m.sender, sizeof m.sender, "%s", name);
      snprintf(m.text, sizeof m.text, "%s", text);
      push(out, cap, n, m);
    } else if (h.kind == R_REACT) {
      apply_reaction(out, n, c->kind == CH, h.flags & F_OUT, text);
    } else if (h.kind == R_STATE) {
      for (int i = n - 1; i >= 0; i--) if (out[i].id == h.id) { out[i].flags = with_state(out[i].flags, h.flags); break; }
    }
  }
  free(buf);
  if (records > cap || o < len) {   // compact: whole messages only, reactions and states folded in
    uint32_t total = 0;
    for (int i = 0; i < n; i++) total += sizeof(RecHead) + 32 + strlen(out[i].text) + 4 * 31;
    uint8_t* w = (uint8_t*)malloc(total);
    if (w) {
      uint32_t wl = 0;
      for (int i = 0; i < n; i++) {
        int l = encode(w + wl, total - wl, R_MSG, out[i].flags, out[i].hops, out[i].snr4, out[i].ts, out[i].id,
                       out[i].sender, out[i].text, out[i].react, out[i].nreact);
        if (l > 0) wl += (uint32_t)l;
      }
      if (sys::file_write(p, w, wl)) { c->records = (uint16_t)n; c->bytes = wl; dirty(); }
      free(w);
    }
  } else if (c->records != records || c->bytes != len) {
    c->records = (uint16_t)records; c->bytes = len; dirty();
  }
  return n;
}
}  // namespace msgstore
