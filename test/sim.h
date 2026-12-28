// Stand-ins for the ESPHome objects, and a simulated board around the extracted code.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <random>
#include <string>

static uint32_t fake_ms = 0;
static uint32_t millis() { return fake_ms; }
static bool verbose = false;
#define ESP_LOGI(tag, ...) do { if (verbose) { printf("  [%s] ", tag); printf(__VA_ARGS__); printf("\n"); } } while (0)

struct Number { float state; };
struct Switch {
  bool state = false;
  int writes = 0;
  void turn_on() { state = true; writes++; }
  void turn_off() { state = false; writes++; }
};
struct Binary { bool state = false; };
struct Text {
  std::string state;
  int published = 0;
  void publish_state(const std::string &s) { state = s; published++; }
};
struct ESPTime {
  uint8_t second = 0, minute = 0, hour = 0;
  bool valid = false;
  int day_of_year = 1;
  int64_t timestamp = 0;       // here: local seconds
  bool is_valid() const { return valid; }
};
struct Clock { ESPTime t; ESPTime now() const { return t; } };

struct Sun {
  double degrees = -20;
  double rise_h = 8.0, set_h = 16.5;   // local hours; negative: the sun does not rise or set
  double elevation() const { return degrees; }
  static std::optional<ESPTime> at(ESPTime date, double h) {
    if (h < 0) return std::nullopt;
    // Like the real one: asked from any later moment than midnight, it may answer for tomorrow.
    if (date.timestamp % 86400) date.timestamp += 86400 - date.timestamp % 86400;
    date.timestamp += (int64_t) (h * 3600);
    return date;
  }
  std::optional<ESPTime> sunrise(ESPTime date, double) const { return at(date, rise_h); }
  std::optional<ESPTime> sunset(ESPTime date, double) const { return at(date, set_h); }
};

#include "logic.h"

// Runs in 50 ms steps. The light sensor and evaluate_lights run every 250 ms; PIR and touch
// changes also run it at once, as in the YAML (test/run.py checks that part of the YAML).
struct Board : Logic {
  uint64_t t = 0;              // ms since start
  uint32_t boot;               // millis() at t = 0
  double day_s;                // local time of day at t = 0, seconds
  bool ntp = true, ha = true;
  float room = 0.02f;          // light without our lamp, volts
  float lamp_low = 0.09f, lamp_full = 0.09f;  // what our lamp adds (measured)
  float noise = 0;             // standard deviation of one sample
  float slow_noise = 0;        // ... of a part that changes over seconds
  float slow = 0;
  std::mt19937 rng{1};
  bool finger = false;
  uint64_t finger_since = 0;
  bool touch = false;          // filtered touch input
  int ons = 0;                 // off -> lit

  // Most tests are about other things than the hold times: they use 8 min all day.
  // defaults() puts the values of the YAML back.
  Board(double hour, uint32_t boot_ms) : boot(boot_ms), day_s(hour * 3600) { holds(8); stamp(); }
  void holds(float min) {
    cfg_hold_morning.state = cfg_hold_day.state = cfg_hold_evening.state = cfg_hold_night.state = min;
  }
  void defaults() {
    const Logic d;
    cfg_hold_morning = d.cfg_hold_morning; cfg_hold_day = d.cfg_hold_day;
    cfg_hold_evening = d.cfg_hold_evening; cfg_hold_night = d.cfg_hold_night;
  }

  int out() const { return (out_low.state ? 1 : 0) | (out_high.state ? 2 : 0); }
  void stamp() {
    fake_ms = boot + (uint32_t) t;
    const int s = (int) std::fmod(day_s + t / 1000.0, 86400.0);
    ESPTime v;
    v.hour = s / 3600; v.minute = s / 60 % 60; v.second = s % 60; v.valid = true;
    v.timestamp = (int64_t) (day_s + t / 1000.0);
    v.day_of_year = (int) (v.timestamp / 86400) + 1;
    sntp_time.t = ntp ? v : ESPTime();
    ha_time.t = ha ? v : ESPTime();
  }
  void sun(double degrees) { sun_pos.degrees = degrees; sun_check(); }
  void eval() {
    const int was = out();
    evaluate();
    if (!was && out()) ons++;
  }
  void step() {
    t += 50;
    stamp();
    if (finger != touch && t - finger_since >= (finger ? 250u : 150u)) {
      touch = finger;
      if (touch) touch_press(); else touch_release();
      eval();
    }
    if (t % 10000 == 0) sun_check();
    if (t % 250 == 0) {
      std::normal_distribution<float> n(0, 1);
      slow = 0.92f * slow + 0.39f * slow_noise * n(rng);
      ambient(room + noise * n(rng) + slow + (out() & 2 ? lamp_full : out() ? lamp_low : 0.0f));
      eval();
    }
  }
  void run(double seconds) {
    for (uint64_t end = t + (uint64_t) std::llround(seconds * 1000); t < end;) step();
  }
  void pir(bool on) {
    if (pir_pin.state == on) return;
    pir_pin.state = on;
    stamp();
    eval();
  }
  void pulse(double s = 2) { pir(true); run(s); pir(false); }
  void put_finger(bool on) { finger = on; finger_since = t; }
  void tap(double s = 0.4) { put_finger(true); run(s); put_finger(false); run(0.2); }
};
