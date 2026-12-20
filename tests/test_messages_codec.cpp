// Host tests for the messages codec (reactions, replies, mentions, keys, retry policy).
// SOURCES: src/apps/messages/msg_codec.cpp
#include <assert.h>
#include <string.h>
#include <stdio.h>
#include "apps/messages/msg_codec.h"

using namespace msg;

static void hex(const uint8_t* d, int n, char* out) { for (int i = 0; i < n; i++) sprintf(out + 2 * i, "%02x", d[i]); }

int main() {
  // SHA-256 known answers (FIPS 180-2 "abc", and a two-block message)
  uint8_t d[32]; char h[65];
  sha256((const uint8_t*)"abc", 3, d); hex(d, 32, h);
  assert(!strcmp(h, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
  char a200[201]; memset(a200, 'a', 200); a200[200] = 0;
  sha256((const uint8_t*)a200, 200, d); hex(d, 32, h);
  assert(!strcmp(h, "c2a908d98f5df987ade41b5fce213067efbcc21ef2240212a41e54b5e7c28ae5"));

  // MeshCore One message id: the docs' example "b45pc4ek" is "Hello" at 1704067200.
  char id[9];
  mc1_hash("Hello", 1704067200, id); assert(!strcmp(id, "b45pc4ek"));
  mc1_hash("Salut à tous 👋", 1797600000, id); assert(!strcmp(id, "c8cep4kk"));

  // MeshCore Open v3 ids (reference: Python port of reaction_helper.dart)
  assert(mco_hash(1704067200, nullptr, "Hello world") == 0x92c7);
  assert(mco_hash(1797600000, "Marie", "Salut à tous") == 0xd5cb);
  assert(mco_hash(1797600000, "Tom", "👋🎉 yo") == 0xfb5d);   // surrogate pairs count as two units
  assert(mco_emoji_count() == 184);
  assert(!strcmp(mco_emoji(0), "👍") && !strcmp(mco_emoji(1), "❤️"));

  // Reactions: build, parse back, match
  char wire[96];
  int n = build_reaction(wire, sizeof wire, true, "👍", "Marie", "Hello", 1704067200);
  assert(n > 0 && !strcmp(wire, "@[Marie]👍\nb45pc4ek"));
  Reaction r;
  assert(parse_reaction(wire, true, r) && r.kind == ReactKind::MC1);
  assert(!strcmp(r.emoji, "👍") && !strcmp(r.target, "Marie") && !strcmp(r.hash, "b45pc4ek"));
  assert(reaction_matches(r, "Marie", "Hello", 1704067200));
  assert(!reaction_matches(r, "Tom", "Hello", 1704067200));
  assert(!reaction_matches(r, "Marie", "Hello", 1704067201));
  // legacy emoji-first order and case/ambiguity folding
  assert(parse_reaction("❤️@[Tom Leuven]\nB45PC4EK", true, r) && !strcmp(r.target, "Tom Leuven") && !strcmp(r.hash, "b45pc4ek"));
  assert(parse_reaction("😂\nb45pc4ek", false, r) && !strcmp(r.emoji, "😂") && r.target[0] == 0);
  assert(build_reaction(wire, sizeof wire, false, "🎉", nullptr, "Hello", 1704067200) > 0 && !strcmp(wire, "🎉\nb45pc4ek"));
  // skin tone + ZWJ sequences are one emoji
  assert(parse_reaction("👍🏽\nb45pc4ek", false, r));
  assert(parse_reaction("👨‍👩‍👧\nb45pc4ek", false, r));
  // prose is never a reaction
  assert(!parse_reaction("ok\nb45pc4ek", false, r));
  assert(!parse_reaction("👍 super\nb45pc4ek", false, r));
  assert(!parse_reaction("👍👍\nb45pc4ek", false, r));
  assert(!parse_reaction("@[Marie]👍\nb45pc4e", true, r));   // 7 chars
  assert(!parse_reaction("@[Marie]👍\nb45pc4eu", true, r));  // 'u' not Crockford
  assert(!parse_reaction("@[Marie]👍\nb45pc4ek", false, r)); // channel form inside a DM
  assert(!parse_reaction("👍\nb45pc4ek", true, r));          // DM form on a channel
  assert(!parse_reaction("Salut tout le monde", true, r));
  // MeshCore Open v3
  assert(parse_reaction("r:92c7:00", false, r) && r.kind == ReactKind::MCO && !strcmp(r.emoji, "👍"));
  assert(reaction_matches(r, nullptr, "Hello world", 1704067200));
  assert(parse_reaction("r:d5cb:01", true, r) && reaction_matches(r, "Marie", "Salut à tous", 1797600000));
  assert(!parse_reaction("r:92c7:ff", false, r));   // index out of table
  assert(!parse_reaction("r:92C7:00", false, r));   // upper case is not the format

  // Replies (MeshCore One quote format)
  char pre[96];
  n = build_reply_prefix(pre, sizeof pre, "Marie", "Quelqu'un capte Flagey ce soir ?");
  assert(n > 0 && !strcmp(pre, "@[Marie]\n>Quelqu'un ..\n"));
  n = build_reply_prefix(pre, sizeof pre, "Tom", "@[Marie] oui");
  assert(!strcmp(pre, "@[Tom]\n>oui\n"));
  n = build_reply_prefix(pre, sizeof pre, "Tom", "Ça marche très bien");   // counts characters, not bytes
  assert(!strcmp(pre, "@[Tom]\n>Ça marche ..\n"));
  Reply rp;
  assert(parse_reply("@[Marie]\n>Quelqu'un ..\nOui, 2 sauts", rp));
  assert(!strcmp(rp.name, "Marie") && !strcmp(rp.snippet, "Quelqu'un ..") && !strcmp(rp.body, "Oui, 2 sauts"));
  assert(!parse_reply("@[Marie] salut", rp));        // plain mention
  assert(!parse_reply("@[Marie]\n>citation\n", rp)); // no body
  assert(!parse_reply("bonjour", rp));

  // Mentions
  Span sp[4];
  n = find_mentions("@[Arborisis T-Deck] et @[Marie] vous venez ?", "arborisis t-deck", sp, 4);
  assert(n == 2 && sp[0].start == 0 && sp[0].len == 19 && sp[0].me && !sp[1].me && sp[1].start == 23);
  assert(mentions_me("hey @[Arborisis T-Deck]", "Arborisis T-Deck"));
  assert(!mentions_me("hey @[Arborisis]", "Arborisis T-Deck"));
  assert(find_mentions("@[] rien @[ouvert", "x", sp, 4) == 0);

  // Channel lines
  char who[32]; const char* body;
  split_channel_text("Marie (Ixelles): Salut: ça va ?", who, sizeof who, &body);
  assert(!strcmp(who, "Marie (Ixelles)") && !strcmp(body, "Salut: ça va ?"));
  split_channel_text("pas de séparateur", who, sizeof who, &body);
  assert(who[0] == 0 && !strcmp(body, "pas de séparateur"));

  // Limits and UTF-8
  assert(max_channel_bytes("Arborisis T-Deck") == 160 - 16 - 2);
  assert(utf8_fit("aé", 2) == 1 && utf8_fit("aé", 3) == 3);
  assert(utf8_cps("été", 2) == 3);

  // Keys and links
  char b64[64];
  uint8_t k16[16]; for (int i = 0; i < 16; i++) k16[i] = (uint8_t)(i * 17);
  assert(base64_encode(k16, 16, b64, sizeof b64) == 24);
  uint8_t back[32];
  assert(base64_decode(b64, back, sizeof back) == 16 && !memcmp(back, k16, 16));
  assert(normalize_psk("8b3387e9c5cdea6ac9e5edbaa115cd72", b64, sizeof b64) && !strcmp(b64, "izOH6cXN6mrJ5e26oRXNcg=="));
  assert(normalize_psk(" izOH6cXN6mrJ5e26oRXNcg== ", b64, sizeof b64));
  assert(!normalize_psk("trop court", b64, sizeof b64));
  char link[160];
  base64_decode("izOH6cXN6mrJ5e26oRXNcg==", back, sizeof back);
  channel_link(link, sizeof link, "Club Vélo", back, 16);
  assert(!strcmp(link, "meshcore://channel/add?name=Club%20V%C3%A9lo&secret=8b3387e9c5cdea6ac9e5edbaa115cd72"));
  char tag[32];
  hashtag_name("  Brussels Mesh ", tag, sizeof tag); assert(!strcmp(tag, "#brussels-mesh"));
  hashtag_name("#BEmesh", tag, sizeof tag); assert(!strcmp(tag, "#bemesh"));

  // Retry policy: direct, direct, then reset path and flood; floods only without a path.
  assert(next_retry(0, true) == Retry::Direct);
  assert(next_retry(1, true) == Retry::Flood);
  assert(next_retry(2, true) == Retry::GiveUp);
  assert(next_retry(0, false) == Retry::Flood);
  assert(next_retry(2, false) == Retry::GiveUp);

  // search: case and accents ignored
  assert(fold_contains("Rendez-vous à l'Église Sainte-Catherine", "eglise"));
  assert(fold_contains("ÉTÉ", "ete") && fold_contains("garçon", "GARCON") && fold_contains("abc", ""));
  assert(!fold_contains("Bonjour", "bonsoir") && !fold_contains("ab", "abc"));
  assert(fold_contains("aab", "ab"));

  {  // echoes: one entry per repeater, best direct SNR kept, every echo counted
    Heard h{};
    const uint8_t a[] = {0x4e}, b[] = {0x1a};
    heard_add(h, a, 1, 2, false, 0);
    heard_add(h, a, 1, 1, true, 4.5f);
    heard_add(h, a, 1, 1, true, 2.0f);
    heard_add(h, b, 1, 3, false, 0);
    heard_add(h, nullptr, 0, 1, false, 0);   // relay unknown: counted only
    assert(h.repeats == 5 && h.n == 2);
    assert(h.r[0].direct && h.r[0].snr4 == 18 && h.r[0].hops == 1);
    assert(!h.r[1].direct && h.r[1].hops == 3);
  }

  // Relative time
  char t[24];
  Clock now{2026, 353, 0, 12, 0, 20, 11}, same{2026, 353, 0, 9, 5, 20, 11}, yest{2026, 352, 6, 22, 0, 19, 11},
        week{2026, 349, 3, 8, 0, 16, 11}, old{2026, 300, 2, 8, 0, 28, 9};
  relative_time(t, sizeof t, 1000000, 1000000 - 30, now, now); assert(!strcmp(t, "à l’instant"));
  relative_time(t, sizeof t, 1000000, 1000000 - 600, now, now); assert(!strcmp(t, "10 min"));
  relative_time(t, sizeof t, 1000000, 1000000 - 3 * 3600, now, same); assert(!strcmp(t, "09:05"));
  relative_time(t, sizeof t, 1000000, 1000000 - 14 * 3600, now, yest); assert(!strcmp(t, "hier"));
  relative_time(t, sizeof t, 1000000, 1000000 - 4 * 86400, now, week); assert(!strcmp(t, "mer."));
  relative_time(t, sizeof t, 1000000, 1000000 - 53 * 86400, now, old); assert(!strcmp(t, "28 oct."));

  assert(color_index("Marie", 8) == color_index("Marie", 8));
  puts("messages codec ok");
  return 0;
}
