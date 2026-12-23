// Order and visibility of the launcher keys, saved as "map,-radio,messages" ('-' = hidden).
// Pure (tests/test_home_layout.cpp).
#pragma once
#include <stddef.h>

namespace ui {
constexpr int HOME_MAX = 16;
struct HomeApp { int index; bool hidden; };   // index into the ids given to home_parse

// Saved order first, then apps it does not name (new ones), visible. Unknown or repeated ids are
// dropped. `locked` can never be hidden. Returns the number of entries written (= min(n, HOME_MAX)).
int home_parse(const char* saved, const char* const* ids, int n, const char* locked, HomeApp* out);
void home_format(const HomeApp* apps, int count, const char* const* ids, char* out, size_t len);
}  // namespace ui
