// Cartes hors ligne: pick a zone and a level of detail, see the size before starting, follow and
// pause the download, delete a zone. Zones come from bemeshlink.app's manifest (cached on the card)
// with built-in fallbacks, so the screen works offline too.
#include "ui/ui.h"
#include "core/gps.h"
#include "core/mesh_api.h"
#include "core/net.h"
#include "core/settings.h"
#include "core/storage.h"
#include "core/sys.h"
#include "map_app.h"
#include "map_core.h"
#include "map_tiles.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

using namespace mapcore;

namespace {

constexpr int MAX_REGIONS = 8;
constexpr const char* MANIFEST = "/maps/manifest.json";
constexpr double AROUND_KM = 10;

// Built-in zones (scripts/device_tiles/regions.json on the server), used until the manifest arrives.
const Region BUILTIN[] = {
  {"bruxelles", "Bruxelles", 4.24f, 50.76f, 4.49f, 50.92f, 10, 16, {}},
  {"flandre", "Flandre", 2.54f, 50.68f, 5.92f, 51.51f, 8, 14, {}},
  {"wallonie", "Wallonie", 2.84f, 49.49f, 6.41f, 50.82f, 8, 14, {}},
  {"belgique", "Belgique", 2.54f, 49.49f, 6.41f, 51.51f, 6, 12, {}},
};
// Typical bundle size per zoom (KB) for estimates when the manifest has no figure for a place.
const uint16_t KB_PER_BUNDLE[MAX_Z + 1] = {50, 50, 50, 50, 50, 50, 60, 90, 120, 160, 210, 190, 250, 310, 540, 710, 490, 490};

Region* g_regions;   // [0] = around me; MAX_REGIONS + 1, allocated while the screen is open (2 KB)
int g_nregions;
bool g_manifest_asked;

lv_obj_t* g_panel;
enum class View : uint8_t { List, Detail } g_view;
int g_sel;            // region index in g_regions
int g_level;          // 0 overview, 1 roads, 2 streets
lv_obj_t *g_job_bar, *g_job_pct, *g_job_line, *g_job_btn_label;
bool g_job_was_active;
bool g_removing;
uint32_t g_remove_cursor;
maptiles::Job g_remove_job;

// ------------------------------------------------------------------ zones and estimates
void around_me(Region& r) {
  double lat = 50.8466, lon = 4.3528;
  gps::Fix f = gps::fix();
  mesh_api::SelfInfo s = mesh_api::self();
  if (f.valid) { lat = f.lat; lon = f.lon; }
  else if (s.lat != 0 || s.lon != 0) { lat = s.lat; lon = s.lon; }
  memset(&r, 0, sizeof r);
  snprintf(r.id, sizeof r.id, "autour");
  snprintf(r.name, sizeof r.name, "Autour de moi");
  double dlat = AROUND_KM / 111.0, dlon = AROUND_KM / (111.0 * cos(lat * M_PI / 180));
  r.west = lon - dlon; r.east = lon + dlon; r.south = lat - dlat; r.north = lat + dlat;
  r.minz = 10;
  r.maxz = 16;
}

void load_regions(const char* json, size_t len) {
  Region got[MAX_REGIONS];
  int n = json ? parse_manifest(json, len, got, MAX_REGIONS) : 0;
  around_me(g_regions[0]);
  g_nregions = 1;
  if (n > 0) for (int i = 0; i < n; i++) g_regions[g_nregions++] = got[i];
  else for (const Region& r : BUILTIN) g_regions[g_nregions++] = r;
}

void load_cached_manifest() {
  int64_t size = storage::size(MANIFEST);
  char* buf = size > 0 && size < 65536 ? (char*)malloc(size + 1) : nullptr;
  uint32_t got = 0;
  if (buf && storage::read_at(MANIFEST, 0, buf, size, got)) { buf[got] = 0; load_regions(buf, got); }   // strtod needs a stop
  else load_regions(nullptr, 0);
  free(buf);
}

void build();

void on_manifest(const net::Response& r, void*) {
  if (r.status != 200 || !g_regions) return;
  Region probe[1];
  if (parse_manifest(r.body.data(), r.body.size(), probe, 1) < 1) return;
  if (storage::mounted()) storage::write(MANIFEST, r.body.data(), r.body.size());
  load_regions(r.body.data(), r.body.size());
  if (g_panel && g_view == View::List) build();
}

// Zoom range of a level for a region; false when the region does not go that deep.
bool level_range(const Region& r, int level, int& zmin, int& zmax) {
  static const int top[] = {12, 14, 16};
  zmin = r.minz;
  zmax = top[level];
  if (zmax > r.maxz) return level == 0 ? (zmax = r.maxz, true) : false;
  return zmax >= zmin;
}

maptiles::Job job_for(const Region& r, int zmin, int zmax) {
  maptiles::Job j{};
  snprintf(j.id, sizeof j.id, "%s", r.id);
  snprintf(j.name, sizeof j.name, "%s", r.name);
  j.west = r.west; j.south = r.south; j.east = r.east; j.north = r.north;
  j.zmin = zmin;
  j.zmax = zmax;
  return j;
}

// Estimated bytes for zooms zmin..zmax: the manifest's figure when it has one, else bundles x typical size.
uint64_t estimate(const Region& r, int zmin, int zmax, uint32_t* bundles) {
  uint64_t kb = 0;
  uint32_t nb = 0;
  for (int z = zmin; z <= zmax; z++) {
    uint32_t n = range_count(bundles_in(r.west, r.south, r.east, r.north, z));
    nb += n;
    if (r.zoom[z].bundles) kb += r.zoom[z].kbytes;
    else kb += (uint64_t)n * KB_PER_BUNDLE[z];
  }
  if (bundles) *bundles = nb;
  return kb * 1024;
}

void fmt_bytes(char* out, size_t n, uint64_t b) {
  double mb = b / 1048576.0;
  if (mb < 1) snprintf(out, n, "%d Ko", (int)(b / 1024));
  else if (mb < 10) snprintf(out, n, "%.1f Mo", mb);
  else if (mb < 1000) snprintf(out, n, "%d Mo", (int)lround(mb));
  else snprintf(out, n, "%.1f Go", mb / 1024);
  for (char* p = out; *p; p++) if (*p == '.') *p = ',';
}

// "mapok_<id>": zoom range of the last complete download of that zone
bool downloaded(const Region& r, int& zmin, int& zmax) {
  char key[16];
  snprintf(key, sizeof key, "mapok_%.9s", r.id);
  int v = settings::get_int(key, 0);
  zmin = v >> 8;
  zmax = v & 0xFF;
  return v != 0;
}

// ------------------------------------------------------------------ actions
void region_cb(lv_event_t* e) {
  g_sel = (int)(intptr_t)lv_event_get_user_data(e);
  g_view = View::Detail;
  int zmin, zmax;
  const Region& r = g_regions[g_sel];
  // preselect what was downloaded, else the deepest level the zone offers up to "Routes"
  if (downloaded(r, zmin, zmax)) g_level = zmax >= 16 ? 2 : zmax >= 14 ? 1 : 0;
  else g_level = level_range(r, 1, zmin, zmax) ? 1 : 0;
  build();
}

void level_cb(lv_event_t* e) {
  g_level = (int)(intptr_t)lv_event_get_user_data(e);
  build();
}

void start_cb(lv_event_t*) {
  const Region& r = g_regions[g_sel];
  int zmin, zmax;
  if (!level_range(r, g_level, zmin, zmax)) return;
  uint64_t need = estimate(r, zmin, zmax, nullptr);
  if (need > storage::free_bytes()) {
    ui::toast("Pas assez de place sur la carte SD", ui::Toast::Error);
    return;
  }
  maptiles::dl_start(job_for(r, zmin, zmax));
  if (net::state() != net::State::Online) ui::toast("Le téléchargement démarrera avec le Wi-Fi", ui::Toast::Info);
  g_view = View::List;
  build();
}

void pause_cb(lv_event_t*) {
  maptiles::Progress p = maptiles::dl_progress();
  maptiles::dl_pause(!p.paused);
  build();
}

void cancel_confirmed(bool yes, void*) {
  if (!yes) return;
  maptiles::dl_cancel();
  if (g_panel) build();
}
void cancel_cb(lv_event_t*) {
  ui::confirm("Arrêter le téléchargement ?", "Ce qui est déjà sur la carte SD reste utilisable. Vous pourrez reprendre plus tard.",
              "Arrêter", cancel_confirmed, nullptr);
}

void remove_confirmed(bool yes, void*) {
  if (!yes || !g_panel) return;
  const Region& r = g_regions[g_sel];
  int zmin, zmax;
  if (!downloaded(r, zmin, zmax)) return;
  g_remove_job = job_for(r, zmin, zmax);
  g_remove_cursor = 0;
  g_removing = true;
  char key[16], bb[64];
  snprintf(key, sizeof key, "mapbb_%.9s", r.id);   // the box it was downloaded with (finish() in map_download)
  maptiles::Job& j = g_remove_job;
  if (settings::get_str(key, bb, sizeof bb)) sscanf(bb, "%f|%f|%f|%f", &j.west, &j.south, &j.east, &j.north);
  settings::erase(key);
  snprintf(key, sizeof key, "mapok_%.9s", r.id);
  settings::erase(key);
  g_view = View::List;
  build();
}
void remove_cb(lv_event_t*) {
  char t[48];
  snprintf(t, sizeof t, "Supprimer %s ?", g_regions[g_sel].name);
  ui::confirm(t, "Les cartes de cette zone seront effacées de la carte SD. Les zones voisines peuvent perdre leurs bords.",
              "Supprimer", remove_confirmed, nullptr, true);
}

void retry_sd_cb(lv_event_t*) {
  if (storage::begin()) { load_cached_manifest(); build(); }
  else ui::toast("Toujours aucune carte SD", ui::Toast::Warn);
}

// ------------------------------------------------------------------ screens
lv_obj_t* small(lv_obj_t* parent, const char* s, lv_color_t c) {
  lv_obj_t* l = lv_label_create(parent);
  lv_label_set_text(l, s);
  lv_obj_set_style_text_font(l, ui::font_small, 0);
  lv_obj_set_style_text_color(l, c, 0);
  return l;
}

void job_text(const maptiles::Progress& p, char* pct, size_t pn, char* line, size_t ln) {
  unsigned percent = p.total ? (unsigned)(p.done * 100ull / p.total) : 0;
  snprintf(pct, pn, "%u %%", percent);
  char bytes[16];
  fmt_bytes(bytes, sizeof bytes, p.bytes);
  if (p.paused) snprintf(line, ln, "En pause · %u sur %u paquets", (unsigned)p.done, (unsigned)p.total);
  else if (p.waiting && !storage::mounted()) snprintf(line, ln, "En attente de la carte SD");
  else if (p.waiting && net::state() != net::State::Online) snprintf(line, ln, "En attente du Wi-Fi");
  else if (p.waiting) snprintf(line, ln, "Connexion difficile, nouvel essai bientôt");
  else if (p.bytes) snprintf(line, ln, "%u sur %u paquets · %s reçus", (unsigned)p.done, (unsigned)p.total, bytes);
  else snprintf(line, ln, "%u sur %u paquets", (unsigned)p.done, (unsigned)p.total);
}

void job_card(lv_obj_t* col, const maptiles::Progress& p) {
  lv_obj_t* c = ui::card(col);
  lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(c, 6, 0);
  lv_obj_t* top = lv_obj_create(c);
  lv_obj_remove_style_all(top);
  lv_obj_set_size(top, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(top, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(top, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_t* name = lv_label_create(top);
  lv_label_set_text(name, p.name);
  char pct[12], line[80];
  job_text(p, pct, sizeof pct, line, sizeof line);
  g_job_pct = lv_label_create(top);
  lv_label_set_text(g_job_pct, pct);
  lv_obj_set_style_text_color(g_job_pct, ui::color::accent, 0);
  g_job_bar = lv_bar_create(c);
  lv_obj_set_size(g_job_bar, lv_pct(100), 6);
  lv_obj_set_style_radius(g_job_bar, 3, 0);
  lv_obj_set_style_radius(g_job_bar, 3, LV_PART_INDICATOR);
  lv_obj_set_style_bg_color(g_job_bar, ui::color::surface2, 0);
  lv_obj_set_style_bg_opa(g_job_bar, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(g_job_bar, p.paused ? ui::color::text_faint : ui::color::accent, LV_PART_INDICATOR);
  lv_bar_set_range(g_job_bar, 0, 1000);
  lv_bar_set_value(g_job_bar, p.total ? (int32_t)(p.done * 1000ull / p.total) : 0, LV_ANIM_OFF);
  g_job_line = small(c, line, ui::color::text_dim);
  lv_obj_t* btns = lv_obj_create(c);
  lv_obj_remove_style_all(btns);
  lv_obj_set_size(btns, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(btns, LV_FLEX_FLOW_ROW);
  lv_obj_set_style_pad_column(btns, 8, 0);
  lv_obj_set_style_pad_top(btns, 2, 0);
  lv_obj_add_flag(btns, LV_OBJ_FLAG_OVERFLOW_VISIBLE);   // keep the focus ring whole
  lv_obj_t* b = ui::button(btns, p.paused ? "Reprendre" : "Pause", false, pause_cb, nullptr);
  lv_obj_set_height(b, 30);
  g_job_btn_label = lv_obj_get_child(b, 0);
  lv_obj_t* x = ui::button(btns, "Arrêter", false, cancel_cb, nullptr);
  lv_obj_set_height(x, 30);
  lv_obj_set_style_text_color(lv_obj_get_child(x, 0), ui::color::text_dim, 0);
}

void build_list(lv_obj_t* col) {
  maptiles::Progress p = maptiles::dl_progress();
  g_job_was_active = p.active;
  if (p.active) job_card(col, p);
  if (g_removing) small(col, "Suppression en cours…", ui::color::text_dim);
  ui::section(col, "ZONES");
  for (int i = 0; i < g_nregions; i++) {
    const Region& r = g_regions[i];
    int zmin, zmax;
    char detail[64], value[24];
    bool done = downloaded(r, zmin, zmax);
    static const char* depth[] = {"Vue d’ensemble", "Jusqu’aux routes", "Jusqu’aux rues"};
    int lz, hz, best = level_range(r, 2, lz, hz) ? 2 : level_range(r, 1, lz, hz) ? 1 : 0;
    bool mine = p.active && !strcmp(p.id, r.id);
    if (done) snprintf(detail, sizeof detail, "Sur la carte SD · %s", zmax >= 16 ? "rues" : zmax >= 14 ? "routes" : "vue d’ensemble");
    else if (i == 0) snprintf(detail, sizeof detail, "%d km autour de vous", (int)AROUND_KM);
    else snprintf(detail, sizeof detail, "%s", depth[best]);
    if (mine) snprintf(value, sizeof value, p.paused ? "En pause" : "En cours");
    else if (done) snprintf(value, sizeof value, LV_SYMBOL_OK);
    else {
      if (!level_range(r, 1, lz, hz)) level_range(r, 0, lz, hz);
      char b[16];
      fmt_bytes(b, sizeof b, estimate(r, lz, hz, nullptr));
      snprintf(value, sizeof value, "≈ %s", b);
    }
    lv_obj_t* row = ui::row(col, nullptr, r.name, detail, value, region_cb, (void*)(intptr_t)i);
    if (done && !mine) lv_obj_set_style_text_color(lv_obj_get_child(row, -1), ui::color::ok, 0);
  }
  lv_obj_t* note = small(col, "Cartes © OpenStreetMap · Protomaps, préparées par bemeshlink.app. "
                              "Elles restent utilisables sans réseau.", ui::color::text_faint);
  lv_obj_set_width(note, lv_pct(100));
  lv_label_set_long_mode(note, LV_LABEL_LONG_WRAP);
  lv_obj_set_style_pad_all(note, 4, 0);
}

void build_detail(lv_obj_t* col, lv_obj_t* panel) {
  const Region& r = g_regions[g_sel];
  static const char* names[] = {"Vue d’ensemble", "Routes", "Rues"};
  static const char* what[] = {"Villes et grands axes", "Toutes les routes", "Rues et bâtiments"};
  int dz0, dz1;
  bool done = downloaded(r, dz0, dz1);
  lv_obj_t* focus = nullptr;
  for (int lv = 0; lv < 3; lv++) {
    int zmin, zmax;
    bool ok = level_range(r, lv, zmin, zmax);
    char value[20] = "";
    if (ok) {
      char b[16];
      fmt_bytes(b, sizeof b, estimate(r, zmin, zmax, nullptr));
      snprintf(value, sizeof value, "≈ %s", b);
    }
    lv_obj_t* row = ui::row(col, lv == g_level ? LV_SYMBOL_OK : " ", names[lv], ok ? what[lv] : "Pas disponible ici", value,
                            ok ? level_cb : nullptr, (void*)(intptr_t)lv);
    if (!ok) {
      lv_obj_set_style_opa(row, LV_OPA_40, 0);
      lv_group_remove_obj(row);
    }
    if (lv == g_level) focus = row;
  }
  lv_obj_set_style_pad_bottom(col, 0, 0);

  // footer: what it costs, then the actions; always on screen
  lv_obj_t* foot = lv_obj_create(panel);
  lv_obj_remove_style_all(foot);
  lv_obj_set_size(foot, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_style_pad_hor(foot, 10, 0);
  lv_obj_set_style_pad_top(foot, 6, 0);
  lv_obj_set_style_pad_bottom(foot, 8, 0);
  lv_obj_set_style_pad_row(foot, 6, 0);
  lv_obj_set_style_border_side(foot, LV_BORDER_SIDE_TOP, 0);
  lv_obj_set_style_border_width(foot, 1, 0);
  lv_obj_set_style_border_color(foot, ui::color::line, 0);
  lv_obj_set_flex_flow(foot, LV_FLEX_FLOW_ROW_WRAP);
  lv_obj_set_flex_align(foot, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(foot, 8, 0);
  int zmin, zmax;
  uint32_t bundles = 0;
  char sum[96], need[16], free_s[16];
  bool ok = level_range(r, g_level, zmin, zmax);
  if (ok) {
    fmt_bytes(need, sizeof need, estimate(r, zmin, zmax, &bundles));
    fmt_bytes(free_s, sizeof free_s, storage::free_bytes());
    if (net::state() != net::State::Online) snprintf(sum, sizeof sum, "≈ %s · démarre avec le Wi-Fi", need);
    else snprintf(sum, sizeof sum, "≈ %s · %s libres", need, free_s);
  } else {
    snprintf(sum, sizeof sum, "Choisissez un niveau de détail");
  }
  lv_obj_t* s = small(foot, sum, net::state() != net::State::Online ? ui::color::warn : ui::color::text_dim);
  lv_obj_set_flex_grow(s, 1);
  lv_label_set_long_mode(s, LV_LABEL_LONG_DOT);
  if (done) {
    lv_obj_t* del = ui::button(foot, "Supprimer", false, remove_cb, nullptr);
    lv_obj_set_height(del, 30);
    lv_obj_set_style_text_color(lv_obj_get_child(del, 0), ui::color::danger, 0);
  }
  lv_obj_t* go = ui::button(foot, done ? "Mettre à jour" : "Télécharger", true, start_cb, nullptr);
  lv_obj_set_height(go, 30);
  if (focus) ui::focus(focus);
}

void build() {
  if (!g_panel) return;
  lv_obj_clean(g_panel);
  lv_group_remove_all_objs(ui::group());
  g_job_bar = g_job_pct = g_job_line = g_job_btn_label = nullptr;
  char free_s[24] = "";
  if (storage::mounted()) {
    char b[16];
    fmt_bytes(b, sizeof b, storage::free_bytes());
    snprintf(free_s, sizeof free_s, "%s libres", b);
  }
  bool detail = g_view == View::Detail;
  ui::header(g_panel, detail ? g_regions[g_sel].name : "Cartes hors ligne", free_s[0] ? free_s : nullptr);
  lv_obj_t* col = ui::column(g_panel);
  if (!storage::mounted()) {
    ui::empty_state(col, LV_SYMBOL_SD_CARD, "Aucune carte SD",
                    "Insérez une carte microSD formatée en FAT32 pour garder des cartes sans réseau.");
    lv_obj_t* b = ui::button(col, "Réessayer", false, retry_sd_cb, nullptr);
    lv_obj_set_style_align(b, LV_ALIGN_CENTER, 0);
    lv_obj_set_flex_align(col, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    ui::focus(b);
    return;
  }
  if (detail) build_detail(col, g_panel);
  else build_list(col);
}
}  // namespace

namespace mapapp {
bool offline_is_open() { return g_panel != nullptr; }

void offline_open() {
  if (g_panel) return;
  if (!g_regions) g_regions = (Region*)calloc(MAX_REGIONS + 1, sizeof(Region));
  if (!g_regions) { ui::toast("Mémoire insuffisante", ui::Toast::Error); return; }
  g_panel = panel_open();
  g_view = View::List;
  load_cached_manifest();
  if (!g_manifest_asked && net::state() == net::State::Online) {
    g_manifest_asked = true;   // once per boot: the manifest changes when the server rebuilds packs
    char url[128];
    snprintf(url, sizeof url, "%s/tiles/device/manifest.json", net::api_base());
    net::request("GET", url, std::string(), nullptr, on_manifest, nullptr);
  }
  build();
}

bool offline_back() {
  if (g_view == View::Detail) {
    g_view = View::List;
    build();
    return true;
  }
  return false;
}

void offline_close() {
  lv_obj_t* p = g_panel;
  g_panel = nullptr;
  g_job_bar = g_job_pct = g_job_line = g_job_btn_label = nullptr;
  panel_close(p);
  free(g_regions);   // a deletion in progress resumes when the screen opens again
  g_regions = nullptr;
}

void offline_tick() {
  if (!g_panel) return;
  if (g_removing && maptiles::dl_remove_step(g_remove_job, g_remove_cursor)) {
    g_removing = false;
    char t[48];
    snprintf(t, sizeof t, "%s supprimée", g_remove_job.name);
    ui::toast(t, ui::Toast::Ok);
    if (g_view == View::List) build();
  }
  maptiles::Progress p = maptiles::dl_progress();
  if (p.active != g_job_was_active) {
    if (!p.active && p.finished) {
      char t[64];
      bool none = p.missing >= p.total;   // the server had nothing for this place
      snprintf(t, sizeof t, none ? "Aucune carte disponible pour %s" : "%s : prêt hors ligne", p.name);
      ui::toast(t, none ? ui::Toast::Warn : ui::Toast::Ok);
    }
    if (g_view == View::List) build();
    else g_job_was_active = p.active;
    return;
  }
  if (!g_job_bar) return;
  char pct[12], line[80];
  job_text(p, pct, sizeof pct, line, sizeof line);
  lv_label_set_text(g_job_pct, pct);
  lv_label_set_text(g_job_line, line);
  lv_bar_set_value(g_job_bar, p.total ? (int32_t)(p.done * 1000ull / p.total) : 0, LV_ANIM_OFF);
}
}  // namespace mapapp
