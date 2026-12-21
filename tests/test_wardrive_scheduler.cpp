// Wardrive: when an automatic ping goes out, the odometer and the upload backoff.
// SOURCES: src/apps/wardrive/wd_core.cpp
#include "apps/wardrive/wd_core.h"
#include <assert.h>
#include <math.h>

using namespace wd;

static const double LAT = 50.8466, LON = 4.3528;
static double north(double m) { return LAT + m / 111195.0; }   // metres north of the origin

static void test_distance() {
  assert(fabs(metres(LAT, LON, north(100), LON) - 100) < 0.5);
  assert(fabs(metres(LAT, LON, LAT, LON + 0.01) - 703.6) < 2);   // 0.01 deg of longitude at 50.85 N
}

static void test_decide() {
  SchedConfig c{150, 0, 30, 0, false, 0, 0};
  SchedState s{false, 0, 0, 0};
  assert(decide(c, s, false, LAT, LON, 0).d == Decision::NoFix);
  assert(decide(c, s, true, LAT, LON, 0).d == Decision::Ping);            // first ping of the session

  s = {true, LAT, LON, 100};
  Verdict v = decide(c, s, true, north(400), LON, 110);                    // far, but too soon
  assert(v.d == Decision::Cooldown && v.wait_s == 20);
  v = decide(c, s, true, north(100), LON, 200);
  assert(v.d == Decision::Move && v.left_m == 50 && v.wait_s == 0);
  assert(decide(c, s, true, north(151), LON, 200).d == Decision::Ping);

  // timed pings: at the latest every 120 s, but only when moving
  c.every_s = 120;
  v = decide(c, s, true, north(50), LON, 160);
  assert(v.d == Decision::Move && v.wait_s == 60);
  assert(decide(c, s, true, north(50), LON, 220).d == Decision::Ping);
  assert(decide(c, s, true, north(10), LON, 400).d == Decision::Move);   // parked: no ping
}

static void test_privacy() {
  SchedConfig c{150, 0, 30, 500, true, LAT, LON};
  SchedState s{false, 0, 0, 0};
  assert(decide(c, s, true, north(300), LON, 0).d == Decision::Privacy);
  assert(decide(c, s, true, north(600), LON, 0).d == Decision::Ping);
  c.privacy_m = 0;
  assert(decide(c, s, true, north(10), LON, 0).d == Decision::Ping);
  c.privacy_m = 500; c.has_home = false;                                   // no home saved: zone off
  assert(!in_privacy_zone(c, LAT, LON));
}

static double east(double m) { return LON + m / (111195.0 * cos(LAT * M_PI / 180)); }

static void test_covered() {
  Covered cov;
  assert(cov.init(4));
  assert(!cov.near(LAT, LON, 75));
  cov.add(LAT, LON);
  assert(cov.near(north(70), LON, 75) && !cov.near(north(80), LON, 75));
  assert(cov.near(LAT, east(70), 75) && !cov.near(LAT, east(80), 75));   // longitude scaled by latitude
  for (int i = 1; i <= 4; i++) cov.add(north(1000 * i), LON);            // ring of 4: the first is forgotten
  assert(cov.n == 4 && !cov.near(LAT, LON, 75) && cov.near(north(4000), LON, 75));
  cov.clear();
  assert(!cov.near(north(4000), LON, 75));

  // driving back down a road pinged every 150 m: every due ping lands within 75 m of an old one
  SchedConfig c{150, 120, 30, 0, false, 0, 0};
  assert(cov.init(64));
  for (int i = 0; i <= 10; i++) cov.add(north(150.0 * i), LON);
  SchedState s{true, north(1500), LON, 0};
  for (int m = 1460; m > 0; m -= 37) {
    Verdict v = decide(c, s, true, north(m), LON, 1000, &cov);
    if (v.d == Decision::Ping) assert(!"pinged on a measured road");
    if (v.d == Decision::Covered) s.lat = north(m);   // the session moves its anchor, as after a ping
  }
  // a new road 500 m east: pings go; manual-style decisions without cov are untouched
  s = {true, LAT, east(500), 0};
  assert(decide(c, s, true, north(200), east(500), 1000, &cov).d == Decision::Ping);
  assert(decide(c, s, true, north(200), LON, 1000, &cov).d == Decision::Covered);
  assert(decide(c, s, true, north(200), LON, 1000).d == Decision::Ping);
  // first ping of a session resumed after a reboot, on a measured spot
  s = {false, 0, 0, 0};
  assert(decide(c, s, true, north(10), LON, 0, &cov).d == Decision::Covered);
  // a timed ping is due too, and skipped the same way; the skip restarts the timed wait, not the cooldown
  s = {true, north(300), LON, 0};
  assert(decide(c, s, true, north(340), LON, 200, &cov).d == Decision::Covered);
  s = {true, north(340), LON, 0, 200};
  Verdict w = decide(c, s, true, north(380), LON, 210, &cov);
  assert(w.d == Decision::Move && w.wait_s == 110 && w.left_m == 110);
  assert(decide(c, s, true, north(380), LON, 320, &cov).d == Decision::Covered);
}

static void test_odometer() {
  Odometer o;
  o.feed(LAT, LON, 0);
  for (int i = 1; i <= 20; i++) o.feed(north(i % 2 ? 4 : -4), LON, i * 2000);   // jitter while parked
  assert(o.total_m == 0 && !o.moving(40000));   // ~4 m per 2 s fix would read 7 km/h of GPS speed
  for (int i = 1; i <= 10; i++) o.feed(north(i * 20.0), LON, 40000 + i * 2000);   // a 200 m drive
  assert(fabs(o.total_m - 200) < 2);
  assert(o.moving(61000) && !o.moving(60000 + Odometer::MOVING_MS));   // parked again after the drive
  o.feed(north(50000), LON, 90000);                                    // a wild fix
  assert(fabs(o.total_m - 200) < 2 && !o.moving(91000));
}

static void test_backoff() {
  assert(backoff_s(0) == 0 && backoff_s(1) == 15 && backoff_s(2) == 30 && backoff_s(3) == 60);
  assert(backoff_s(6) == 480 && backoff_s(7) == 600 && backoff_s(50) == 600);
}

int main() {
  test_distance();
  test_decide();
  test_privacy();
  test_covered();
  test_odometer();
  test_backoff();
  return 0;
}
