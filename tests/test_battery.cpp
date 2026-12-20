// Host tests for the battery gauge: smoothing, monotonic discharge, prediction, charging.
// SOURCES: src/core/battery.cpp
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "core/battery.h"

using namespace battery;

int main() {
  assert(percent_of_mv(3000) == 0 && percent_of_mv(4300) == 100 && percent_of_mv(3825) == 50);

  {  // a steady discharge of 10 %/h from 4000 mV: about 80 % left, so ~8 h once the slope is known
    Gauge g;
    g.begin(0);
    uint32_t t = 1000;
    for (int i = 0; i < 12 * 60 * 3; i++, t += 5) {   // 3 h of readings every 5 s
      float pct = 80.0f - (t - 1000) / 3600.0f * 10.0f;
      // invert the curve between 65 % (3900) and 80 % (4000), 55 % (3850)...: approximate with steps
      uint16_t mv = pct >= 65 ? (uint16_t)(3900 + (pct - 65) * 100 / 15) : pct >= 55 ? (uint16_t)(3850 + (pct - 55) * 5)
                                                                                       : (uint16_t)(3800 + (pct - 45) * 5);
      if (i % 7 == 0) mv += 40;   // load bounce: must not push the percentage back up
      g.feed(mv, t, false);
    }
    assert(g.percent() >= 48 && g.percent() <= 52);
    float d = g.drain_per_hour();
    assert(d > 8 && d < 12);
    int m = g.minutes_left();
    assert(m > 4 * 60 && m < 6 * 60 + 30);   // ~50 % at 10 %/h
    assert(g.learned() > 8 && g.learned() < 12);
    char b[24];
    fmt_minutes(b, sizeof b, m);
    assert(strstr(b, "h"));
  }
  {  // fresh session, learned drain known: a prediction right away
    Gauge g;
    g.begin(5.0f);
    g.feed(3900, 0, false);
    g.feed(3900, 5, false);
    int m = g.minutes_left();
    assert(m > 11 * 60 && m < 14 * 60);   // 65 % at 5 %/h
  }
  {  // charging: never predicts on flat data, counts towards full when rising
    Gauge g;
    g.begin(0);
    uint32_t t = 0;
    for (int i = 0; i < 400; i++, t += 5) g.feed((uint16_t)(3700 + i), t, true);
    assert(g.charging());
    int m = g.minutes_left();
    assert(m > 0);
  }
  {  // a wall charger the board cannot see: the reading jumps up and stays, then drops when unplugged
    Gauge g;
    g.begin(0);
    uint32_t t = 0;
    for (int i = 0; i < 60; i++, t += 5) g.feed(3800, t, false);   // 45 %
    assert(!g.charging() && g.percent() == 45);
    for (int i = 0; i < 60; i++, t += 5) g.feed(3950, t, false);   // charging voltage
    assert(g.charging() && g.percent() > 60);
    for (int i = 0; i < 80; i++, t += 5) g.feed(3810, t, false);   // unplugged
    assert(!g.charging() && g.percent() < 50);
  }
  char b[24];
  fmt_minutes(b, sizeof b, 45);
  assert(!strcmp(b, "≈ 45 min"));
  fmt_minutes(b, sizeof b, 7 * 60 + 23);
  assert(!strcmp(b, "≈ 7 h 20"));
  fmt_minutes(b, sizeof b, -1);
  assert(!b[0]);
  printf("battery ok\n");
  return 0;
}
