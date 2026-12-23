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
  hashtag_name("abcdefghijklmnopqrstuvwxyzabcé", tag, sizeof tag);   // too long: cut before the é
  assert(!strcmp(tag, "#abcdefghijklmnopqrstuvwxyzabc"));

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

  {  // links: what a phone should open, trailing punctuation left to the sentence
    Link lk[4];
    char u[MAX_URL + 16];
    auto one = [&](const char* text, const char* want) {
      int k = find_links(text, lk, 4);
      if (!want) { assert(k == 0); return; }
      assert(k == 1);
      link_url(text, lk[0], u, sizeof u);
      if (strcmp(u, want)) { printf("link %s -> %s, want %s\n", text, u, want); assert(0); }
    };
    one("", nullptr);
    one("Voir https://bemeshlink.app/map.", "https://bemeshlink.app/map");
    one("La carte (https://bemeshlink.app/map) !", "https://bemeshlink.app/map");
    one("https://fr.wikipedia.org/wiki/Bruxelles_(ville)", "https://fr.wikipedia.org/wiki/Bruxelles_(ville)");
    one("(voir https://fr.wikipedia.org/wiki/Bruxelles_(ville)).", "https://fr.wikipedia.org/wiki/Bruxelles_(ville)");
    one("[http://a.be/x]", "http://a.be/x");
    one("« https://a.be/q?x=1&y=2 », dit-il ; ok?", "https://a.be/q?x=1&y=2");
    one("HTTP://EXAMPLE.ORG/Path", "http://EXAMPLE.ORG/Path");
    one("Sur WWW.Meshcore.co.uk!", "https://WWW.Meshcore.co.uk");
    one("https://x.be📡 super", "https://x.be");
    one("https://x.be/café", "https://x.be/caf%C3%A9");   // accented letters stay, percent-encoded
    one("Info : https://fr.wikipedia.org/wiki/Liège📡", "https://fr.wikipedia.org/wiki/Li%C3%A8ge");
    one("«https://a.be/Ćwierć»", "https://a.be/%C4%86wier%C4%87");
    one("https://a.be/x×2", "https://a.be/x");
    one("meshcore://channel/add?name=Club&secret=00ff", "meshcore://channel/add?name=Club&secret=00ff");
    one("http:// rien", nullptr);
    one("Écrire à www. ou www..", nullptr);
    one("xhttp://a.be et foo.www.bar", nullptr);
    int k = find_links("http://a.be, www.b.be et meshcore://c ; https://d.be", lk, 3);   // max respected
    assert(k == 3 && !lk[0].www && lk[1].www && lk[1].start == 13 && lk[1].len == 8);
    // capacity: 180 bytes is the largest QR target; www. links count the "https://" they get
    char big[MAX_URL + 8];
    strcpy(big, "https://");
    memset(big + 8, 'a', MAX_URL - 8); big[MAX_URL] = 0;
    assert(find_links(big, lk, 4) == 1 && lk[0].len == MAX_URL);
    strcat(big, "a");
    assert(find_links(big, lk, 4) == 0);
    strcpy(big, "www.");   // 8 + 4 + 168 = 180 bytes once prefixed
    memset(big + 4, 'b', 168); big[172] = 0;
    assert(find_links(big, lk, 4) == 1 && link_url(big, lk[0], u, sizeof u) == MAX_URL && !strncmp(u, "https://www.b", 13));
    strcat(big, "b");
    assert(find_links(big, lk, 4) == 0);
    strcpy(big, "https://");   // an accented letter counts its six "%XX%XX" bytes
    memset(big + 8, 'a', 166); strcpy(big + 174, "é");
    assert(find_links(big, lk, 4) == 1 && link_url(big, lk[0], u, sizeof u) == MAX_URL && !strcmp(u + 174, "%C3%A9"));
    strcpy(big + 8, "a"); memset(big + 9, 'a', 166); strcpy(big + 175, "é");
    assert(find_links(big, lk, 4) == 0);
    // a quote reply offers the links of its body only
    Reply rp;
    assert(parse_reply("@[Tom]\n>https://a..\nvoir www.b.be", rp));
    assert(find_links(rp.body, lk, 4) == 1 && lk[0].www);
    // short forms for rows
    char s[64];
    const char* t1 = "https://www.bemeshlink.app/";
    find_links(t1, lk, 4); link_short(t1, lk[0], s, sizeof s, 34); assert(!strcmp(s, "bemeshlink.app"));
    const char* t2 = "http://bemeshlink.app/firmware/tdeck/0.4.1/notes.html";
    find_links(t2, lk, 4); link_short(t2, lk[0], s, sizeof s, 34);
    assert(!strcmp(s, "bemeshlink.app/…/0.4.1/notes.html"));
    const char* t5 = "https://bemeshlink.app/firmware/notes-de-version-complètes";   // one long segment: cut in it
    find_links(t5, lk, 4); link_short(t5, lk[0], s, sizeof s, 30);
    assert(!strcmp(s, "bemeshlink.app/…ion-complètes"));
    const char* t7 = "https://a.be/ééééééééééééé";   // the cut lands inside a letter: it moves past it
    find_links(t7, lk, 4); link_short(t7, lk[0], s, sizeof s, 21); assert(!strcmp(s, "a.be/…ééééééé"));
    const char* t8 = "https://cafécafécafécafé.be/x";
    find_links(t8, lk, 4); link_short(t8, lk[0], s, sizeof s, 10); assert(!strcmp(s, "cafécaf…"));
    const char* t3 = "https://a-very-long-host-name.example-domain.org/x";
    find_links(t3, lk, 4); link_short(t3, lk[0], s, sizeof s, 20); assert(!strcmp(s, "a-very-long-host-na…"));
    const char* t6 = "https://www.example.org/a?utm=1#x";
    find_links(t6, lk, 4); link_short(t6, lk[0], s, sizeof s, 34); assert(!strcmp(s, "example.org/a"));
    const char* t4 = "meshcore://channel/add?name=Club";
    find_links(t4, lk, 4); link_short(t4, lk[0], s, sizeof s, 34); assert(!strcmp(s, "meshcore://channel/add"));
    // QR side in modules (ECC M, byte mode)
    assert(qr_modules(14) == 21 && qr_modules(26) == 25 && qr_modules(27) == 29);
    assert(qr_modules(MAX_URL) == 53 && qr_modules(MAX_URL + 1) == 0);
  }

  {   // meshcore:// links
    MeshLink l;
    assert(parse_mesh_link("meshcore://channel/add?name=Club+v%C3%A9lo&secret=000102030405060708090a0b0c0d0e0F", l));
    assert(l.channel && !strcmp(l.name, "Club vélo") && l.key_len == 16 && l.key[15] == 15);
    assert(parse_mesh_link("meshcore://contact/add?name=Tom&public_key="
                           "00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff&type=2", l));
    assert(!l.channel && l.type == 2 && l.key_len == 32 && l.key[1] == 0x11 && l.key[31] == 0xff);
    assert(!parse_mesh_link("meshcore://contact/add?name=Tom&public_key=0011&type=1", l));
    assert(!parse_mesh_link("meshcore://contact/add?public_key="
                            "00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff", l));   // no name
    assert(!parse_mesh_link("meshcore://channel/add?name=x&secret=zz112233445566778899aabbccddeeff", l));
    assert(!parse_mesh_link("meshcore://channel/add?name=x&secret=0011&type=9", l));
    assert(!parse_mesh_link("https://bemeshlink.app", l));
  }
  {   // coordinates in a message
    double la, lo;
    assert(find_coords("Je suis ici : 50.84660, 4.35280 (parc)", la, lo) && la == 50.8466 && lo == 4.3528);
    assert(find_coords("-33.865,151.209.", la, lo) && la == -33.865);
    assert(!find_coords("batterie 4.12 V, 3.30 V", la, lo));
    assert(!find_coords("868.525 250.000", la, lo));         // latitude out of range
    assert(!find_coords("version 1.2.345 6.789", la, lo));
    assert(!find_coords("50.846605", la, lo));
  }

  assert(color_index("Marie", 8) == color_index("Marie", 8));
  puts("messages codec ok");
  return 0;
}
