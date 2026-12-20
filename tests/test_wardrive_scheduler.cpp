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

static void test_odometer() {
  Odometer o;
  o.feed(LAT, LON);
  for (int i = 1; i <= 20; i++) o.feed(north(i % 2 ? 4 : -4), LON);      // jitter while parked
  assert(o.total_m == 0);
  for (int i = 1; i <= 10; i++) o.feed(north(i * 20.0), LON);            // a 200 m drive
  assert(fabs(o.total_m - 200) < 2);
  o.feed(north(50000), LON);                                             // a wild fix
  assert(fabs(o.total_m - 200) < 2);
}

static void test_backoff() {
  assert(backoff_s(0) == 0 && backoff_s(1) == 15 && backoff_s(2) == 30 && backoff_s(3) == 60);
  assert(backoff_s(6) == 480 && backoff_s(7) == 600 && backoff_s(50) == 600);
}

int main() {
  test_distance();
  test_decide();
  test_privacy();
  test_odometer();
  test_backoff();
  return 0;
}
