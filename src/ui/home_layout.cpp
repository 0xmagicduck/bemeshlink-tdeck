#include "home_layout.h"
#include <stdio.h>
#include <string.h>

namespace ui {

int home_parse(const char* saved, const char* const* ids, int n, const char* locked, HomeApp* out) {
  if (n > HOME_MAX) n = HOME_MAX;
  bool used[HOME_MAX] = {};
  int count = 0;
  for (const char* p = saved ? saved : ""; *p;) {
    size_t len = strcspn(p, ",");
    bool hidden = len && *p == '-';
    const char* id = p + hidden;
    size_t id_len = len - hidden;
    for (int i = 0; i < n; i++) {
      if (used[i] || strlen(ids[i]) != id_len || strncmp(ids[i], id, id_len)) continue;
      used[i] = true;
      out[count++] = {i, hidden && !(locked && !strcmp(ids[i], locked))};
      break;
    }
    p += len + (p[len] == ',');
  }
  for (int i = 0; i < n; i++)
    if (!used[i]) out[count++] = {i, false};
  return count;
}

void home_format(const HomeApp* apps, int count, const char* const* ids, char* out, size_t len) {
  size_t used = 0;
  if (len) out[0] = 0;
  for (int i = 0; i < count && used < len; i++)
    used += snprintf(out + used, len - used, "%s%s%s", i ? "," : "", apps[i].hidden ? "-" : "", ids[apps[i].index]);
}
}  // namespace ui
