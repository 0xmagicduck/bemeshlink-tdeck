// messages_mesh.h in the simulator: a seeded Brussels history and scripted incoming events.
//   BML_SIM_MSG_EMPTY=1      start with no history (empty states)
//   BML_SIM_MSGS="<ms>,ch,<slot>,<sender: text>~<ms>,dm,<contact>,<text>~<ms>,ack~<ms>,noack"
//                            events played <ms> after the app's first poll (ack = deliver the last
//                            direct send; "<ms>,echo,<contact>,<hops>" = that contact relayed our
//                            last text)
#include "messages_mesh.h"
#include "msg_store.h"
#include "core/sys.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace mesh_api { void sim_emit(const Event& ev); }

namespace msgmesh {

static int g_hash_bytes = 1;
static uint32_t g_last_ack;
static Echo g_last_sent, g_echo;   // what an "echo" step relays; the echo waiting for on_event
static bool g_echo_ready;

static void seed() {
  using namespace msgstore;
  for (int i = 0; i < count(); i++) if (Conv* c = at(i)) remove(c);
  if (getenv("BML_SIM_MSG_EMPTY")) { flush(true); return; }
  const uint32_t now = mesh_api::now();
  const char* me = "Arborisis T-Deck";
  char wire[96];

  Conv* bx = add_channel("#brussels");
  add_message(bx, 0, now - 5400, 3, 22, "Tom Leuven", "Quelqu'un capte le relais de Flagey ce matin ?");
  add_message(bx, 0, now - 5100, 2, 30, "Marie (Ixelles)", "@[Tom Leuven]\n>Quelqu'un ..\nOui, 2 sauts depuis Ixelles, SNR 7 dB");
  add_message(bx, F_OUT, now - 4800, 0xFF, 0, me, "Ici aussi, direct depuis le centre");
  msg::build_reaction(wire, sizeof wire, true, "\U0001F44D", me, "Ici aussi, direct depuis le centre", now - 4800);
  add_reaction(bx, false, "Marie (Ixelles)", wire);
  add_reaction(bx, false, "Tom Leuven", wire);
  add_message(bx, 0, now - 1500, 4, 12, "Lucas Schaerbeek", "Nouveau répéteur posé sur le toit à Schaerbeek, 868 MHz, antenne 5 dBi. Retours bienvenus !");
  msg::build_reaction(wire, sizeof wire, true, "\U0001F389", "Lucas Schaerbeek",
                      "Nouveau répéteur posé sur le toit à Schaerbeek, 868 MHz, antenne 5 dBi. Retours bienvenus !", now - 1500);
  add_reaction(bx, false, "Marie (Ixelles)", wire);
  add_message(bx, 0, now - 600, 3, 16, "Tom Leuven",
              "Carte de couverture : https://bemeshlink.app/map (et le guide sur www.meshcore.co.uk) \U0001F4E1");
  add_message(bx, F_MENTION, now - 240, 2, 26, "Marie (Ixelles)", "@[Arborisis T-Deck] tu le reçois depuis chez toi ?");
  bx->unread = 2; bx->unread_mentions = 1;

  uint8_t key[32];
  mesh_api::Contact c;
  if (mesh_api::contact_at(0, c)) {   // Marie
    Conv* d = add_dm(c.pub_key, c.name);
    uint32_t id = add_message(d, F_OUT, now - 7200, 0xFF, 0, me, "Tu viens au meetup mesh jeudi ?");
    set_state(d, id, ST_DELIVERED);
    add_message(d, 0, now - 6900, 1, 34, "", "Oui ! J'amène deux nœuds pour les tests de portée");
    id = add_message(d, F_OUT, now - 6000, 0xFF, 0, me, "Top, je prends le T-Deck");
    set_state(d, id, ST_DELIVERED);
    add_message(d, 0, now - 900, 1, 30, "", "Tu peux m'envoyer la position du point de rendez-vous ?");
    add_message(d, 0, now - 860, 1, 30, "", "Merci !");
    d->unread = 2;
  }
  if (mesh_api::contact_at(2, c)) {   // Tom
    Conv* d = add_dm(c.pub_key, c.name);
    add_message(d, 0, now - 90000, 3, 8, "", "Le relais de Louvain est de nouveau en ligne");
    uint32_t id = add_message(d, F_OUT, now - 88000, 0xFF, 0, me, "Super, merci pour l'info");
    set_state(d, id, ST_FAILED);
  }
  Conv* be = add_channel("#belgium");
  add_message(be, 0, now - 86400 * 2, 5, 4, "Jens Gent", "Goeiemorgen ! Test depuis Gand, qui me reçoit ?");
  add_message(be, 0, now - 86400 * 2 + 600, 3, 10, "Arlon Mesh", "Reçu à Arlon, 6 sauts");
  Conv* pub = add_channel("Public");
  add_message(pub, 0, now - 30000, 2, 18, "Sophie", "Bonjour à tous");
  (void)key;
  flush(true);
}

void begin() {
  msgstore::begin();
  seed();
}

bool on_event(const mesh_api::Event& ev, Echo& out) {
  if (ev.type != mesh_api::EV_RX_RAW || !g_echo_ready) return false;
  g_echo_ready = false;
  out = g_echo;
  return true;
}
uint32_t channel_sender_ts(uint8_t, const char*, uint32_t fallback) { return fallback; }
bool send_channel(uint8_t idx, const char*, uint32_t ts, uint8_t, const char*) {
  g_last_sent = Echo{};
  g_last_sent.idx = idx; g_last_sent.ts = ts;
  return true;
}
bool send_direct(const uint8_t key[32], const char*, uint32_t ts, uint8_t attempt, bool flood, uint32_t& ack, uint32_t& t) {
  g_last_sent = Echo{};
  g_last_sent.dm = true; g_last_sent.ts = ts;
  memcpy(g_last_sent.key, key, 32);
  static uint32_t next = 5000;
  ack = next++;
  g_last_ack = ack;
  t = 4000;
  if (flood) mesh_api::contact_reset_path(key);
  (void)attempt;
  return true;
}
int path_hash_bytes() { return g_hash_bytes; }
void set_path_hash_bytes(int b) { if (b >= 1 && b <= 3) g_hash_bytes = b; }
void default_scope(char* out, size_t cap) { snprintf(out, cap, "be"); }
bool channel_secret(uint8_t idx, uint8_t out[32], int& len) {
  for (int i = 0; i < 32; i++) out[i] = (uint8_t)(idx * 31 + i * 7 + 1);
  len = 16;
  return true;
}
void random_bytes(uint8_t* out, int n) { for (int i = 0; i < n; i++) out[i] = (uint8_t)(i * 37 + 11); }
void node_name(char* out, size_t cap) { snprintf(out, cap, "%s", mesh_api::self().name); }

void poll() {
  static uint32_t start;
  static char* script;
  static char* cursor;
  if (!start) {
    start = sys::millis();
    const char* s = getenv("BML_SIM_MSGS");
    if (s) cursor = script = strdup(s);
  }
  while (cursor && *cursor) {
    char* end = strchr(cursor, '~');
    char step[256];
    size_t n = end ? (size_t)(end - cursor) : strlen(cursor);
    if (n >= sizeof step) n = sizeof step - 1;
    memcpy(step, cursor, n); step[n] = 0;
    unsigned at = (unsigned)atoi(step);
    if (sys::millis() - start < at) return;
    cursor = end ? end + 1 : nullptr;
    char* kind = strchr(step, ',');
    if (!kind) continue;
    kind++;
    mesh_api::Event ev{};
    ev.hops = 2; ev.snr = 6.5f; ev.ts = mesh_api::now();
    if (!strncmp(kind, "ack", 3) && kind[3] != 0 && kind[3] != ',') continue;
    if (!strcmp(kind, "ack")) { ev.type = mesh_api::EV_ACK; ev.ack = g_last_ack; mesh_api::sim_emit(ev); continue; }
    char* a = strchr(kind, ',');
    if (!a) continue;
    *a++ = 0;
    char* text = strchr(a, ',');
    if (!text) continue;
    *text++ = 0;
    if (!strcmp(kind, "echo")) {
      mesh_api::Contact c;
      if (!mesh_api::contact_at(atoi(a), c)) continue;
      g_echo = g_last_sent;
      memcpy(g_echo.relay, c.pub_key, 3);
      g_echo.relay_len = (uint8_t)g_hash_bytes;
      g_echo.hops = (uint8_t)atoi(text);
      g_echo.direct = g_echo.hops == 1;
      g_echo.snr = 6.5f;
      g_echo_ready = true;
      ev.type = mesh_api::EV_RX_RAW;
      mesh_api::sim_emit(ev);
    } else if (!strcmp(kind, "ch")) {
      ev.type = mesh_api::EV_CHANNEL_MSG; ev.channel_idx = (uint8_t)atoi(a); ev.text = text;
      mesh_api::sim_emit(ev);
    } else if (!strcmp(kind, "dm")) {
      mesh_api::Contact c;
      if (!mesh_api::contact_at(atoi(a), c)) continue;
      ev.type = mesh_api::EV_DIRECT_MSG; ev.contact = &c; ev.text = text; ev.hops = (uint8_t)(c.path_len < 0 ? 3 : c.path_len);
      static mesh_api::Contact author;   // a room post: signed by the first contact
      if (c.type == mesh_api::TYPE_ROOM && mesh_api::contact_at(0, author)) ev.author = author.pub_key;
      mesh_api::sim_emit(ev);
    }
  }
}
}  // namespace msgmesh
