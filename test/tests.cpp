#include "sim.h"
#include <functional>
#include <vector>

static int failures = 0, checks = 0;
static const char *test_name = "";
static uint32_t test_boot = 0;
#define CHECK(c) do { checks++; if (!(c)) { failures++; \
  printf("FAIL %s (boot %u) line %d: %s\n", test_name, test_boot, __LINE__, #c); } } while (0)

struct Test { const char *name; std::function<void(uint32_t)> run; };
static std::vector<Test> &all() { static std::vector<Test> v; return v; }
struct Add { Add(const char *n, std::function<void(uint32_t)> f) { all().push_back({n, f}); } };
#define TEST(n) static void n(uint32_t); static Add add_##n(#n, n); static void n(uint32_t boot)

enum { OFF = 0, LOW = 1, FULL = 3 };
enum { AUTO = 0, MAN_ON = 1, MAN_OFF = 2 };

// A board that has been up for 5 s with nobody there.
static Board ready(double hour, uint32_t boot, float volts = 0.02f) {
  Board b(hour, boot);
  b.room = volts;
  b.run(5);
  return b;
}
static Board by_day(double hour, uint32_t boot, float volts) {
  Board b(hour, boot);
  b.sun(20);
  b.room = volts;
  b.run(5);
  return b;
}
static Board lit(double hour, uint32_t boot) {
  Board b = ready(hour, boot);
  b.pir(true);
  return b;
}

// ---- Behaviour table ----

TEST(dark_and_motion_day_is_full_at_once) {
  Board b = lit(12, boot);
  CHECK(b.out() == FULL);
  CHECK(b.light_reason.state == "auto: dark, low + high");
}
TEST(dark_and_motion_night_is_low) {
  for (double h : {0.0, 3.0, 7.5, 8.9, 21.01, 23.5}) CHECK(lit(h, boot).out() == LOW);
  for (double h : {9.01, 12.0, 18.0, 20.9}) CHECK(lit(h, boot).out() == FULL);
}
TEST(level_edges) {
  CHECK(lit(9.0 - 6.0 / 3600, boot).out() == LOW);     // 08:59:59
  CHECK(lit(9.0 - 5.0 / 3600, boot).out() == FULL);    // 09:00:00
  CHECK(lit(21.0 - 6.0 / 3600, boot).out() == FULL);   // 20:59:59
  CHECK(lit(21.0 - 5.0 / 3600, boot).out() == LOW);    // 21:00:00
}
TEST(level_stays_across_9_and_21) {
  Board a = lit(8.95, boot);
  a.run(1200);
  CHECK(a.out() == LOW && a.out_low.writes == 1 && a.out_high.writes == 0);
  Board c = lit(20.95, boot);
  c.run(1200);
  CHECK(c.out() == FULL && c.out_high.writes == 1);
}
TEST(hold_and_warning_full) {
  Board b = lit(12, boot);
  b.run(2);
  b.pir(false);
  b.run(434.5);
  CHECK(b.out() == FULL);
  b.run(1);
  CHECK(b.out() == LOW && b.light_reason.state == "auto: no motion, switching off soon");
  b.run(44);
  CHECK(b.out() == LOW);
  b.run(1);
  CHECK(b.out() == OFF && b.light_reason.state == "auto: no motion");
  CHECK(!b.pir_held);
}
TEST(hold_low_has_no_warning) {
  Board b = lit(23, boot);
  b.run(2);
  b.pir(false);
  b.run(479.5);
  CHECK(b.out() == LOW && b.light_reason.state == "auto: dark, low only");
  CHECK(b.out_low.writes == 1);
  b.run(1);
  CHECK(b.out() == OFF);
}
TEST(motion_restarts_hold) {
  Board b = lit(12, boot);
  b.pir(false);
  for (int i = 0; i < 10; i++) { b.run(400); CHECK(b.out() == FULL); b.pulse(); }
  CHECK(b.ons == 1 && b.out_high.writes == 1);
}
TEST(motion_in_warning_restores_full) {
  Board b = lit(12, boot);
  b.pir(false);
  b.run(450);
  CHECK(b.out() == LOW);
  b.pulse();
  CHECK(b.out() == FULL);
  b.run(430);
  CHECK(b.out() == FULL);
  b.run(10);
  CHECK(b.out() == LOW);
}
TEST(steady_high_never_warns) {
  Board b = lit(12, boot);
  b.run(3 * 3600);
  CHECK(b.out() == FULL && b.ons == 1 && b.out_high.writes == 1 && b.out_low.writes == 1);
}
TEST(short_touch_in_warning) {
  Board b = lit(12, boot);
  b.pir(false);
  b.run(450);
  CHECK(b.out() == LOW);
  b.tap();
  CHECK(b.out() == FULL && b.light_mode == AUTO);
  b.run(430);
  CHECK(b.out() == FULL);
  b.run(51);
  CHECK(b.out() == OFF);
}
TEST(touch_in_warning_while_pir_sees_the_hand) {
  // The hand itself trips the PIR: before, during and just after the touch began.
  for (double lead : {-1.0, -0.3, 0.3, 0.45}) {
    Board b = lit(12, boot);
    b.pir(false);
    b.run(450);
    CHECK(b.out() == LOW);
    if (lead < 0) { b.pir(true); b.run(-lead); b.put_finger(true); b.run(0.5); }
    else { b.put_finger(true); b.run(lead); b.pir(true); b.run(0.5 - lead); }
    b.put_finger(false);
    b.run(1);
    CHECK(b.out() == FULL && b.light_mode == AUTO);
  }
}
TEST(long_touch_in_warning_gives_full) {
  Board b = lit(12, boot);
  b.pir(false);
  b.run(450);
  b.tap(1.2);
  CHECK(b.out() == FULL && b.light_mode == AUTO);
}
TEST(touch_as_the_lamp_dies) {
  Board b = lit(12, boot);
  b.pir(false);
  b.run(479.5);
  CHECK(b.out() == LOW);
  b.put_finger(true); b.run(0.6); b.put_finger(false); b.run(1);
  CHECK(b.out() == FULL);
}
TEST(ceiling_off_then_stay) {
  Board b = ready(20, boot, 0.033f);
  b.pir(true);
  b.run(60);
  CHECK(b.out() == OFF && b.light_reason.state == "auto: bright");
  b.room = 0.02f;
  b.run(1);
  CHECK(b.light_reason.state == "auto: light just went off, waiting");
  b.run(18.9);
  CHECK(b.out() == OFF);
  b.run(1.5);               // the drop itself is seen up to 0.5 s late
  CHECK(b.out() == FULL);
}
TEST(ceiling_off_then_leave) {
  Board b = ready(20, boot, 0.033f);
  b.pir(true);
  b.run(60);
  b.room = 0.02f;
  b.run(8);
  b.pir(false);
  b.run(700);
  CHECK(b.ons == 0);
  b.pir(true);              // comes back
  CHECK(b.out() == FULL);
}
TEST(ceiling_off_quiet_then_new_motion) {
  Board b = ready(22, boot, 0.033f);
  b.pir(true);
  b.run(10);
  b.room = 0.02f;
  b.run(5);
  b.pir(false);
  b.run(25);
  CHECK(b.out() == OFF && b.light_reason.state == "auto: dark, waiting for motion");
  b.pir(true);
  CHECK(b.out() == LOW);
}
TEST(ceiling_off_with_a_fade) {
  for (int fade_ms : {500, 1000, 2000}) {
    Board b = ready(20, boot, 0.033f);
    b.pir(true);
    b.run(30);
    for (int i = 0; i < fade_ms; i += 50) { b.room = 0.033f - 0.013f * i / fade_ms; b.step(); }
    b.room = 0.02f;
    b.run(18);
    CHECK(b.ons == 0);
    b.run(5);
    CHECK(b.out() == FULL);
  }
}
TEST(slow_dusk_is_no_drop) {
  Board b = ready(17, boot, 0.3f);
  b.pir(true);
  for (int i = 0; i < 600; i++) { b.room = 0.3f - 0.28f * i / 600; b.run(1); CHECK(!b.drop_block); }
  CHECK(b.out() == FULL);
}
TEST(shadow_on_the_sensor_in_the_dark_is_no_drop) {
  Board b = by_day(17, boot, 0.030f);
  b.room = 0.044f;           // still counted dark, between the limits
  b.run(60);
  b.room = 0.030f;           // somebody comes close
  b.run(1);
  b.pir(true);
  CHECK(b.out() == FULL);
}
TEST(very_bright_ceiling_off) {
  Board b = ready(20, boot, 0.7f);
  b.pir(true);
  b.run(60);
  b.room = 0.02f;
  b.run(21);
  CHECK(b.out() == FULL);    // the 10 s average must not carry the old light along
}
TEST(bright_own_lamp_going_off_is_no_drop) {
  Board b = lit(23, boot);
  b.lamp_low = 0.6f;
  b.pir(false);
  b.run(485);
  CHECK(b.out() == OFF && !b.drop_block);
}
TEST(own_lamp_going_off_is_no_drop) {
  Board b = lit(12, boot);
  b.pir(false);
  b.run(490);
  CHECK(b.out() == OFF && !b.drop_block);
  b.pir(true);
  CHECK(b.out() == FULL);
}
TEST(wave_right_after_lamp_went_off) {
  // A single PIR pulse while the light sensor is still settling must not be lost.
  Board b = lit(23, boot);
  b.pir(false);
  b.run(480);
  CHECK(b.out() == OFF);
  b.pulse(1);
  CHECK(b.out() == OFF);
  b.run(2);
  CHECK(b.out() == LOW);
}
TEST(ceiling_on_seen_before_the_average) {
  // The ceiling light is switched on a second before the PIR sees anybody.
  Board b = ready(20, boot);
  b.room = 0.033f;
  b.run(1);
  b.pir(true);
  b.run(30);
  CHECK(b.ons == 0);
}
TEST(bright_never_lights) {
  Board b = ready(12, boot, 0.2f);
  b.pir(true);
  b.run(600);
  CHECK(b.ons == 0 && b.light_reason.state == "auto: bright");
}
TEST(bright_setting_uses_the_day_limits_at_night) {
  Board b = ready(20, boot, 0.033f);
  b.pir(true);
  b.run(30);
  CHECK(b.ons == 0);
  b.cfg_when_bright.state = true;
  b.run(0.5);
  CHECK(b.out() == FULL && b.light_reason.state == "auto: dark, low + high");
  b.cfg_when_bright.state = false;     // a lit lamp stays
  b.run(600);
  CHECK(b.out() == FULL && b.ons == 1);
  Board c = ready(20, boot, 0.06f);    // really bright: not even with the switch
  c.cfg_when_bright.state = true;
  c.pir(true);
  c.run(600);
  CHECK(c.ons == 0);
}
TEST(daylight_does_not_switch_a_lit_lamp_off) {
  Board b = lit(12, boot);
  b.run(10);
  b.room = 0.7f;
  b.run(3600);
  CHECK(b.out() == FULL && b.ons == 1);
}
TEST(short_touch_on_and_off) {
  Board b = ready(12, boot, 0.3f);
  b.tap();
  CHECK(b.out() == FULL && b.light_mode == MAN_ON);
  b.run(5);
  b.tap();
  CHECK(b.out() == OFF && b.light_mode == MAN_OFF);
  CHECK(b.light_mode_text.state == "Manual Off");
  Board n = ready(2, boot);
  n.tap();
  CHECK(n.out() == LOW && n.light_mode == MAN_ON);
}
TEST(touch_length) {
  for (double s : {0.3, 0.5, 0.7, 0.75}) { Board b = ready(12, boot); b.tap(s); b.run(1); CHECK(b.out() == FULL); }
  for (double s : {0.8, 0.85, 1.0, 5.0}) { Board b = ready(12, boot); b.tap(s); b.run(1); CHECK(b.out() == LOW); }
  Board b = ready(12, boot);
  b.tap(0.2);                // shorter than the input filter
  b.run(1);
  CHECK(b.out() == OFF);
}
TEST(long_touch_swaps) {
  Board b = lit(12, boot);
  b.run(5);
  b.put_finger(true); b.run(1.3);
  CHECK(b.out() == LOW);     // acts before the finger leaves
  b.run(5); b.put_finger(false); b.run(2);
  CHECK(b.out() == LOW && b.light_mode == AUTO);
  b.tap(1);
  CHECK(b.out() == FULL && b.light_mode == AUTO);
  b.pir(false);
  b.run(490);
  CHECK(b.out() == OFF);     // still an automatic lamp
}
TEST(manual_off_until_15_min_without_motion) {
  Board b = lit(12, boot);
  b.run(5);
  b.tap();
  CHECK(b.out() == OFF);
  b.run(1200);
  b.pir(false);
  b.run(600);
  b.pulse();
  CHECK(b.out() == OFF);
  b.run(899);
  CHECK(b.light_mode == MAN_OFF);
  b.run(2);
  CHECK(b.light_mode == AUTO && b.out() == OFF);
  b.pir(true);
  CHECK(b.out() == FULL);
}
TEST(manual_off_4_h_limit) {
  Board b = lit(12, boot);
  b.run(5);
  b.tap();
  b.run(4 * 3600 - 2);
  CHECK(b.light_mode == MAN_OFF && b.ons == 1);
  b.run(4);
  CHECK(b.light_mode == AUTO && b.out() == FULL);
}
TEST(manual_on_30_min_without_motion) {
  Board b = ready(12, boot, 0.3f);
  b.tap();
  b.run(1798);
  CHECK(b.out() == FULL);
  b.run(3);
  CHECK(b.out() == OFF && b.light_mode == AUTO);
}
TEST(manual_on_4_h_limit) {
  Board b = lit(12, boot);
  b.run(5); b.tap(); b.run(5); b.tap();
  CHECK(b.light_mode == MAN_ON && b.out() == FULL);
  b.run(4 * 3600 + 5);
  CHECK(b.light_mode == AUTO && b.out() == FULL);   // somebody is there: no blink
  CHECK(b.ons == 2);
  b.pir(false);
  b.run(481);
  CHECK(b.out() == OFF);
}

// ---- Touch at awkward moments ----

TEST(touch_just_after_automatic_on) {
  for (double at : {-0.2, 0.1, 1.0, 1.6, 1.9}) {
    Board b = ready(12, boot);
    if (at < 0) { b.put_finger(true); b.run(-at); b.pir(true); b.run(0.3); b.put_finger(false); b.run(0.3); }
    else { b.pir(true); b.run(at); b.tap(); }
    CHECK(b.out() == FULL && b.light_mode == AUTO);
    b.run(3);
    b.tap();
    CHECK(b.out() == OFF && b.light_mode == MAN_OFF);
  }
}
TEST(long_touch_just_after_automatic_on_works) {
  Board b = lit(12, boot);
  b.run(0.5);
  b.tap(1);
  CHECK(b.out() == LOW);
}
TEST(touch_in_drop_block) {
  Board b = ready(20, boot, 0.033f);
  b.pir(true);
  b.run(30);
  b.room = 0.02f;
  b.run(5);
  CHECK(b.drop_block && b.out() == OFF);
  b.tap();
  CHECK(b.out() == FULL && b.light_mode == MAN_ON);
  b.run(3);
  b.tap();
  b.run(60);
  CHECK(b.out() == OFF && b.light_mode == MAN_OFF);
}
TEST(bouncing_touch_counts_once) {
  Board b = ready(12, boot);
  b.tap();
  b.run(0.3);
  b.tap(0.3);
  CHECK(b.out() == FULL);
}

// ---- Light threshold ----

TEST(day_and_night_limits) {
  struct { float v; int day, night; } rows[] = {{0.020f, 1, 1}, {0.0245f, 1, 1}, {0.0295f, 1, 0}, {0.033f, 1, 0},
                                                {0.0395f, 1, 0}, {0.0485f, 0, 0}, {0.3f, 0, 0}};
  for (auto &r : rows) {
    Board d = by_day(12, boot, r.v), n = ready(20, boot, r.v);
    d.pir(true); n.pir(true);
    d.run(120); n.run(120);
    CHECK(d.ons == r.day && n.ons == r.night);
  }
}
TEST(sunset_judges_anew) {
  // Ceiling light on, nobody there while the sun goes down: dark before, bright after.
  Board b = by_day(16, boot, 0.033f);
  CHECK(b.amb_dark == 1);
  b.sun(-0.1);
  b.run(0.3);
  CHECK(b.amb_dark == 0);
  b.pir(true);
  b.run(600);
  CHECK(b.ons == 0 && !b.drop_block);
  Board c = by_day(16, boot, 0.027f);  // between the night limits: bright
  c.sun(-0.1);
  c.run(1);
  CHECK(c.amb_dark == 0);
  Board d = by_day(16, boot, 0.020f);  // dark either way, without a gap
  d.sun(-0.1);
  d.pir(true);
  CHECK(d.out() == FULL);
}
TEST(sunrise_judges_anew) {
  Board b = ready(8.4, boot, 0.033f);
  CHECK(b.amb_dark == 0);
  b.sun(0.1);
  b.run(0.3);
  CHECK(b.amb_dark == 1);
  Board c = ready(8.4, boot, 0.044f);  // between the day limits: bright
  c.sun(0.1);
  c.run(30);
  CHECK(c.amb_dark == 0);
}
TEST(change_of_limits_leaves_the_lamp_alone) {
  Board b = by_day(16, boot, 0.036f);
  b.pir(true);
  b.run(10);
  CHECK(b.out() == FULL);
  b.sun(-1);
  b.run(1200);
  CHECK(b.out() == FULL && b.ons == 1 && b.out_high.writes == 1);
  b.pir(false);
  b.run(490);
  CHECK(b.out() == OFF && b.amb_dark == 0);
  b.pir(true);                         // now the ceiling light keeps it off
  b.run(60);
  CHECK(b.out() == OFF);
  Board c = by_day(16, boot, 0.036f);  // changed while lit, between the new limits afterwards
  c.pir(true);
  c.sun(-1);
  c.room = 0.027f;
  c.run(5);
  c.pir(false);
  c.run(490);
  CHECK(c.out() == OFF && c.amb_dark == 0);
}
TEST(sun_needs_a_valid_clock) {
  Board b(12, boot);
  b.ntp = false;
  b.stamp();
  b.sun(20);
  CHECK(!b.sun_up);
  b.ntp = true;
  b.stamp();
  b.sun(NAN);
  CHECK(!b.sun_up);
  b.sun(0.1);
  CHECK(b.sun_up);
}
TEST(nothing_is_judged_while_lit_or_just_off) {
  for (float with_lamp : {0.0f, 0.6f}) {
    Board b = lit(23, boot);
    b.lamp_low = with_lamp;
    b.pir(false);
    while (b.out()) { CHECK(b.amb_dark == 1); b.step(); }
    b.room = 0.033f;                   // the ceiling light came on meanwhile
    while (b.amb_settling) { CHECK(b.amb_dark == 1 && b.out() == OFF); b.step(); }
    b.run(2);
    CHECK(b.amb_dark == 0);
    b.pir(true);
    b.run(60);
    CHECK(b.ons == 1);
  }
}
TEST(history_matters_only_between_the_limits) {
  // From any light to any other one, slowly or at once: the judgement follows the new light.
  const float v[] = {0.015f, 0.020f, 0.0245f, 0.0295f, 0.033f, 0.0395f, 0.0485f, 0.06f, 0.2f, 0.75f};
  for (bool day : {false, true}) for (float from : v) for (float to : v) for (int fade : {0, 3, 60}) {
    Board b = day ? by_day(12, boot, from) : ready(23, boot, from);
    b.run(15);
    for (int i = 0; i < fade; i++) { b.room = from + (to - from) * i / fade; b.run(1); }
    b.room = to;
    b.run(60);
    CHECK(b.amb_dark == (to <= (day ? 0.040f : 0.025f)));
    b.pir(true);
    CHECK((b.out() != OFF) == (b.amb_dark == 1));
  }
}
TEST(limits_too_close_or_reversed) {
  Board b = ready(23, boot, 0.0275f);
  b.cfg_night_bright.state = 0.010f;   // below the dark limit: acts as dark limit + 0.002
  b.run(1);
  CHECK(b.amb_dark == 0);
  b.room = 0.0245f;
  b.run(60);
  CHECK(b.amb_dark == 1);
}

// ---- Noise. Measured: about 0.0022 V for one sample, partly slower than a second ----

static void noisy(Board &b, uint32_t seed, float sd) { b.rng.seed(seed); b.noise = sd; b.slow_noise = sd * 0.6f; }

TEST(noise_with_the_ceiling_light_on) {
  for (float sd : {0.0022f, 0.003f}) {
    Board b = ready(18, boot, 0.033f);
    noisy(b, boot, sd);
    b.pir(true);
    int blocks = 0;
    for (int i = 0; i < 3600; i++) { b.run(1); if (b.drop_block) blocks++; }
    CHECK(b.ons == 0);
    if (sd < 0.0025f) CHECK(blocks <= 21);   // at most one false alarm in an hour
  }
}
TEST(noisy_ceiling_on_is_noticed) {
  int wrong = 0;
  for (uint32_t i = 0; i < 100; i++) {
    Board b = ready(20, boot, 0.0205f);
    noisy(b, boot + i, 0.0022f);
    b.run(30);
    b.room = 0.033f;
    b.run(1.5);
    b.pir(true);
    b.run(30);
    if (b.ons) wrong++;
  }
  CHECK(wrong <= 5);
}
TEST(noise_in_the_dark) {
  int late = 0;
  for (uint32_t i = 0; i < 40; i++) {
    Board b(23, boot);
    b.room = 0.0205f;
    noisy(b, boot + i, 0.003f);
    b.run(60 + i);
    CHECK(!b.drop_block);
    b.pir(true);
    if (b.out() == OFF) late++;
    b.run(3);
    CHECK(b.out() == LOW);
  }
  CHECK(late <= 2);
}
TEST(noisy_ceiling_off_is_noticed) {
  int early = 0;
  for (uint32_t i = 0; i < 100; i++) {
    Board b = ready(20, boot, 0.032f);
    noisy(b, boot + i, 0.0022f);
    b.pir(true);
    b.run(30);
    b.room = 0.0205f;
    b.run(15);
    if (b.ons) early++;
    b.run(20);
    CHECK(b.out() == FULL);            // noticed or missed: soon on for somebody who stays
  }
  CHECK(early <= 3);
}
TEST(missed_drop_is_harmless) {
  Board b = ready(20, boot, 0.030f);
  b.pir(true);
  b.run(30);
  b.room = 0.0235f;                    // only 0.0065 V
  b.run(3);
  CHECK(!b.drop_block && b.out() == OFF);
  b.run(20);
  CHECK(b.out() == FULL);
}
TEST(flickering_light_does_not_make_the_wait_longer) {
  Board b = by_day(15, boot, 0.055f);
  b.pir(true);
  for (int i = 0; i < 2; i++) { b.room = 0.030f; b.run(6); b.room = 0.055f; b.run(3); }
  b.room = 0.030f;
  b.run(4);                            // 22 s after the first fall, 4 s after the last one
  CHECK(b.ons == 1);
}
TEST(ceiling_on_during_the_wait) {
  Board b = ready(20, boot, 0.033f);
  b.pir(true);
  b.run(30);
  b.room = 0.020f;
  b.run(8);
  b.room = 0.033f;                     // on again
  b.run(60);
  CHECK(b.ons == 0 && b.light_reason.state == "auto: bright");
}

TEST(reboot_inside_the_dead_band) {
  Board b(23, boot);         // boots with 0.027 V: between 0.025 and 0.029
  b.room = 0.027f;
  b.pir(true);
  CHECK(b.out() == OFF);
  b.run(2);
  CHECK(b.out() == LOW);
}
TEST(dead_band_keeps_the_last_judgement) {
  Board b = ready(22, boot, 0.040f);
  for (int i = 0; i < 100; i++) { b.room = 0.040f - 0.013f * i / 100; b.run(1); }
  b.room = 0.027f;
  b.pir(true);
  b.run(600);
  CHECK(b.ons == 0 && b.amb_dark == 0);
  // A changed setting judges afresh (the YAML sets amb_dark to -1).
  b.amb_dark = -1;
  b.run(1);
  CHECK(b.out() == LOW);
}
TEST(reboot_while_lit) {
  Board a = lit(12, boot);
  a.run(100);
  Board b(12.1, boot);       // everything but the settings starts anew
  b.pir(true);
  b.run(2);
  CHECK(b.out() == FULL && b.ons == 1);
}
TEST(threshold_is_a_setting) {
  Board b = ready(12, boot, 0.2f);
  b.cfg_night_dark.state = 0.25f; b.cfg_night_bright.state = 0.3f; b.amb_dark = -1;
  b.run(1);
  b.pir(true);
  CHECK(b.out() == FULL);
}
TEST(broken_settings_fall_back) {
  Board b(12, boot);
  b.cfg_day_dark.state = b.cfg_day_bright.state = b.cfg_night_dark.state = b.cfg_night_bright.state = NAN;
  b.cfg_hold.state = NAN;
  b.cfg_full_from.state = b.cfg_full_until.state = NAN;
  b.run(5);
  b.pulse();
  CHECK(b.out() == FULL);
  b.run(478);
  CHECK(b.out() == LOW);
  b.run(3);
  CHECK(b.out() == OFF);
}
TEST(broken_light_sensor) {
  Board b(12, boot);
  b.room = NAN;
  b.pir(true);
  b.run(100);
  CHECK(b.out() == OFF && b.light_reason.state == "auto: waiting for a light reading");
  b.tap();
  CHECK(b.out() == FULL);
  CHECK(!b.ambient_level().has_value() && !b.ambient_dark().has_value());
}
TEST(published_light) {
  Board b = ready(12, boot, 0.123f);
  b.run(10);
  CHECK(std::fabs(*b.ambient_level() - 0.123f) < 0.001f);
  CHECK(b.ambient_dark().has_value() && !*b.ambient_dark());
}

// ---- Settings ----

TEST(hours_and_hold_settings) {
  Board b = ready(7.3, boot);
  b.cfg_full_from.state = 7.25f;
  b.cfg_hold.state = 3;
  b.pulse();
  CHECK(b.out() == FULL);
  b.run(134);
  CHECK(b.out() == FULL);
  b.run(2);
  CHECK(b.out() == LOW);
  b.run(45);
  CHECK(b.out() == OFF);
  Board n = ready(1, boot);  // window over midnight
  n.cfg_full_from.state = 20; n.cfg_full_until.state = 2;
  n.pir(true);
  CHECK(n.out() == FULL);
  Board e = ready(12, boot); // equal: never full
  e.cfg_full_from.state = e.cfg_full_until.state = 12;
  e.pir(true);
  CHECK(e.out() == LOW);
}

// ---- Clock, Home Assistant ----

TEST(invalid_clock_is_low) {
  Board b(12, boot);
  b.ntp = b.ha = false;
  b.run(5);
  b.pir(true);
  CHECK(b.out() == LOW && b.light_reason.state == "auto: on, low only, clock not set");
  b.ntp = true;              // the clock arrives while lit
  b.run(60);
  CHECK(b.out() == LOW && b.out_high.writes == 0);
}
TEST(clock_fallback) {
  Board b(12, boot);
  b.ntp = false;
  b.run(5);
  b.pir(true);
  CHECK(b.out() == FULL);
}
TEST(home_assistant_offline) {
  Board b(12, boot);
  b.ha = false;
  b.run(5);
  b.pulse();
  CHECK(b.out() == FULL);
  b.run(500);
  CHECK(b.out() == OFF);
  b.tap();
  CHECK(b.out() == FULL);
}
TEST(ha_switches) {
  Board b = ready(12, boot);
  b.ha_low_on(); b.eval();
  CHECK(b.out() == LOW && b.light_mode == MAN_ON);
  b.ha_high_on(); b.eval();
  CHECK(b.out() == FULL);
  b.ha_low_off(); b.eval();
  CHECK(b.out() == 2 && b.light_mode == MAN_ON);
  b.ha_high_off(); b.eval();
  CHECK(b.out() == OFF && b.light_mode == MAN_OFF);
  b.pir(true);
  b.run(100);
  CHECK(b.out() == OFF);
}
TEST(ha_on_in_an_empty_kitchen_ends) {
  Board b = ready(12, boot);
  b.ha_low_on(); b.eval();
  b.run(1801);
  CHECK(b.out() == OFF && b.light_mode == AUTO && !b.pir_held);
}
TEST(ha_off_in_the_warning) {
  Board b = lit(12, boot);
  b.pir(false);
  b.run(450);
  b.ha_low_off(); b.eval();
  CHECK(b.out() == OFF && b.light_mode == MAN_OFF);
}
TEST(reasons_are_few_and_have_no_hour) {
  Board b = ready(8.5, boot);
  b.pulse();
  b.run(3600);
  // no motion, dark, no motion, plus the first "no motion"
  CHECK(b.light_reason.published <= 4);
  for (char c : b.light_reason.state) CHECK(c < '0' || c > '9');
}

int main(int argc, char **) {
  verbose = argc > 1;
  // Every test also runs with millis() wrapping at many different moments in it.
  std::vector<uint32_t> boots = {0, 12345};
  for (uint32_t before : {1u, 250u, 4900u, 5000u, 5300u, 6000u, 7000u, 8000u, 15000u, 25000u, 30000u, 40000u, 60000u,
                          70000u, 100000u, 300000u, 440000u, 455000u, 460000u, 484000u, 486000u,
                          600000u, 1000000u, 1500000u, 1804000u, 2400000u, 7200000u, 14400000u})
    boots.push_back(0u - before);
  for (auto &t : all())
    for (uint32_t b : boots) { test_name = t.name; test_boot = b; t.run(b); }

  // Two months with one visit a day at most, across the wrap, sampled every 250 ms.
  test_name = "empty_for_60_days"; test_boot = 0;
  Board b = ready(12, 0);
  b.pulse();
  b.run(500);
  int wrong = 0;
  for (uint64_t end = b.t + 60ull * 86400 * 1000; b.t < end;) {
    b.t += 250; b.stamp(); b.ambient(0.02f); b.eval();
    if (b.out() || b.pir_held || b.drop_block || b.light_mode) wrong++;
  }
  CHECK(wrong == 0 && b.ons == 1);
  b.pir(true);
  CHECK(b.out() == FULL);
  CHECK(b.light_reason.published < 10);

  printf("%zu tests x %zu start times, %d checks, %d failures\n", all().size() + 1, boots.size(), checks, failures);
  return failures != 0;
}
