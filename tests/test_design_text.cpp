// SOURCES: src/ui/text.cpp
#include <assert.h>
#include <string.h>
#include <stdint.h>

namespace ui {
void upper_utf8(const char* in, char* out, int len);
void initials(const char* name, char* out);
uint32_t name_hash(const char* name);
}

static void up(const char* in, const char* want, int len = 64) {
  char out[64];
  ui::upper_utf8(in, out, len);
  assert(strcmp(out, want) == 0);
}
static void ini(const char* in, const char* want) {
  char out[9];
  ui::initials(in, out);
  assert(strcmp(out, want) == 0);
}

int main() {
  up("Réseau", "RÉSEAU");
  up("nœuds à portée", "NŒUDS À PORTÉE");
  up("Łódź ÿ ç", "ŁÓDŹ Ÿ Ç");
  up("ĳ ľ ž", "Ĳ Ľ Ž");
  up("a😀b", "A😀B");
  up("été", "É", 3);          // never splits a character
  up("", "");
  ini("Jean Dupont", "JD");
  ini("relais-nord", "RN");
  ini("☀ bob", "B");
  ini("élise", "É");
  ini("BE-BRU-ARB-T01", "BB");        // only codes: keep them
  ini("BE-BRU-Atomium RPT", "A");
  ini("Marie (Ixelles)", "M");
  ini("Room Bxl Mesh", "RB");
  ini("Ève Léa", "ÈL");
  ini("😀", "?");
  ini("", "?");
  assert(ui::name_hash("Alice") == ui::name_hash("Alice"));
  assert(ui::name_hash("Alice") != ui::name_hash("Alicf"));
  return 0;
}
