// Réglages > Sons: volume, one ringtone per kind of message, the boot jingle and the night mode.
// Every change plays what it changes, so the choice is made by ear.
#include "settings_ui.h"
#include "core/sound.h"
#include <stdio.h>

namespace setui {

static lv_obj_t *s_vol, *s_dm, *s_ch, *s_from, *s_to;

static void fmt_hm(char* b, size_t n, int min) { snprintf(b, n, "%02d:%02d", min / 60, min % 60); }

void sound_summary(char* out, size_t n) {
  char f[8], t[8];
  fmt_hm(f, sizeof f, sound::night_from());
  fmt_hm(t, sizeof t, sound::night_to());
  int v = sound::volume();
  if (!v) snprintf(out, n, "Muet");
  else if (sound::night_on()) snprintf(out, n, "Volume %d/%d · nuit %s-%s", v, sound::VOLUME_MAX, f, t);
  else snprintf(out, n, "Volume %d/%d", v, sound::VOLUME_MAX);
}

static void vol_step(int d) {
  int v = sound::volume() + d;
  if (v < 0 || v > sound::VOLUME_MAX) return;
  sound::set_volume(v);
  char b[8];
  snprintf(b, sizeof b, v ? "%d" : "Muet", v);
  lv_label_set_text(s_vol, b);
  stepper_limits(s_vol, v == 0, v == sound::VOLUME_MAX);
  int t = sound::tone_for(sound::Kind::Direct);
  if (v) sound::preview(t ? t : 1);
}

static void tone_step(sound::Kind k, lv_obj_t* value, int d) {
  int t = (sound::tone_for(k) + d + sound::TONES) % sound::TONES;
  sound::set_tone_for(k, t);
  lv_label_set_text(value, sound::tone(t).name);
  sound::preview(t);
}

static void night_step(bool from, int d) {   // quarter hours, around the clock
  int f = sound::night_from() + (from ? d * 15 : 0), t = sound::night_to() + (from ? 0 : d * 15);
  sound::set_night(f, t);
  char b[8];
  fmt_hm(b, sizeof b, from ? sound::night_from() : sound::night_to());
  lv_label_set_text(from ? s_from : s_to, b);
}

void build_sound() {
  lv_obj_t* col = page("Sons");
  char b[8];
  int v = sound::volume();
  snprintf(b, sizeof b, v ? "%d" : "Muet", v);
  s_vol = stepper(col, "Volume", b, [](lv_event_t*) { vol_step(-1); }, [](lv_event_t*) { vol_step(1); });
  stepper_limits(s_vol, v == 0, v == sound::VOLUME_MAX);

  ui::section(col, "Sonneries");
  s_dm = stepper(col, "Messages privés", sound::tone(sound::tone_for(sound::Kind::Direct)).name,
                 [](lv_event_t*) { tone_step(sound::Kind::Direct, s_dm, -1); },
                 [](lv_event_t*) { tone_step(sound::Kind::Direct, s_dm, 1); });
  s_ch = stepper(col, "Canaux", sound::tone(sound::tone_for(sound::Kind::Channel)).name,
                 [](lv_event_t*) { tone_step(sound::Kind::Channel, s_ch, -1); },
                 [](lv_event_t*) { tone_step(sound::Kind::Channel, s_ch, 1); });
  switch_row(col, "Musique au démarrage", nullptr, sound::boot_sound(),
             [](lv_event_t* e) { sound::set_boot_sound(switch_on(e)); if (switch_on(e)) sound::play_jingle(); });
  hint(col, "Une mention dans un canal sonne comme un message privé. Les conversations en sourdine restent muettes.");

  ui::section(col, "Mode nuit");
  switch_row(col, "Mode nuit", "Pas de sonnerie du soir au matin", sound::night_on(),
             [](lv_event_t* e) { sound::set_night_on(switch_on(e)); });
  fmt_hm(b, sizeof b, sound::night_from());
  s_from = stepper(col, "Début (soir)", b, [](lv_event_t*) { night_step(true, -1); }, [](lv_event_t*) { night_step(true, 1); });
  fmt_hm(b, sizeof b, sound::night_to());
  s_to = stepper(col, "Fin (matin)", b, [](lv_event_t*) { night_step(false, -1); }, [](lv_event_t*) { night_step(false, 1); });
  switch_row(col, "Sonner doucement la nuit", "Volume réduit au lieu du silence", sound::night_quiet(),
             [](lv_event_t* e) { sound::set_night_quiet(switch_on(e)); });
  hint(col, "Les messages arrivent toujours : seule la sonnerie se tait. L’heure vient du GPS, du réseau ou du téléphone.");
}
}  // namespace setui
