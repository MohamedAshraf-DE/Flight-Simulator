// ---------------------------------------------------------------------------------------------------------------------
// ring_challenge_tests.cpp - automated tests for the Ring Challenge (no window / OpenGL needed)
//
// Build and run: tests\run_tests.bat  (uses the Visual Studio x64 compiler and the vcpkg glm / glew headers)
//
// Covers: ring plane crossing detection (inside / outside / wrong direction / high speed / low frame rate),
// duplicate prevention, boost timing at different frame rates, no boost stacking, the boost's effect on the real
// flight model, Free Flight physics being unchanged by the (idle) boost engine, course geometry limits, terrain
// clearance against the real height map, and a complete course flown by the test pilot through the real flight model.
// ---------------------------------------------------------------------------------------------------------------------
#define STB_IMAGE_IMPLEMENTATION
#include "../lib/stb_image.h"

#include <cstdio>
#include <cstring>
#include <string>

#include "../src/ring_challenge.h"
#include "../src/pid.h"  // after ring_challenge.h: pid.h relies on glm / <cmath> being included first (as in main.cpp)

using namespace challenge;

static int g_failed = 0, g_passed = 0;
#define CHECK(cond, ...)                                    \
  do {                                                      \
    if (cond) {                                             \
      g_passed++;                                           \
    } else {                                                \
      g_failed++;                                           \
      std::printf("  FAIL %s:%d  %s  ", __FILE__, __LINE__, #cond); \
      std::printf(__VA_ARGS__);                             \
      std::printf("\n");                                    \
    }                                                       \
  } while (0)

static Ring test_ring()
{
  Ring r;
  r.center = {0.0f, 1000.0f, 0.0f};
  orient(r, {0.0f, 0.0f, 1.0f});
  return r;
}

// ----------------------------------------------------------------------------------------------------- crossing -----
static void test_crossing()
{
  std::printf("[crossing]\n");
  const Ring r = test_ring();
  const float R = r.opening_radius();
  std::printf("  opening radius %.1f m\n", R);

  auto c = crossing_test(r, {0, 1000, -10}, {0, 1000, 10});
  CHECK(c.inside && std::abs(c.t - 0.5f) < 1e-5f && c.radial < 1e-3f, "centre pass");

  c = crossing_test(r, {R - 1.0f, 1000, -5}, {R - 1.0f, 1000, 5});
  CHECK(c.inside, "pass just inside the opening (r = %.1f)", c.radial);

  c = crossing_test(r, {0, 1000 + R + 1.0f, -5}, {0, 1000 + R + 1.0f, 5});
  CHECK(c.crossed_plane && !c.inside, "pass just outside the opening must not count (r = %.1f)", c.radial);

  c = crossing_test(r, {300, 1000, -5}, {300, 1000, 5});
  CHECK(c.crossed_plane && !c.inside, "pass far outside must not count");

  c = crossing_test(r, {0, 1000, 10}, {0, 1000, -10});
  CHECK(!c.crossed_plane && !c.inside, "flying through backwards must not count");

  c = crossing_test(r, {0, 1000, -50}, {0, 1000, -10});
  CHECK(!c.crossed_plane, "approaching but not yet through");

  c = crossing_test(r, {-20, 1000, 5}, {20, 1000, 5});
  CHECK(!c.crossed_plane, "moving parallel to the ring plane");

  // a diagonal segment whose end points are both outside the opening radius but which crosses inside
  c = crossing_test(r, {-150, 1000, -100}, {150, 1000, 100});
  CHECK(c.inside && c.radial < 1.0f, "diagonal segment through the centre (radial %.2f)", c.radial);

  // a segment that ends exactly on the plane counts once; the next segment starting on the plane does not count again
  c = crossing_test(r, {0, 1000, -10}, {0, 1000, 0});
  auto c2 = crossing_test(r, {0, 1000, 0}, {0, 1000, 10});
  CHECK(c.inside && !c2.crossed_plane, "touching the plane counts exactly once");

  // very high speed / very low frame rate: a 5 km step (e.g. 2500 m/s at 2 FPS) still hits
  c = crossing_test(r, {0, 1000, -2500}, {0, 1000, 2500});
  CHECK(c.inside, "5 km step through the ring");

  // tilted ring (oriented along a climbing, turning path)
  Ring t;
  t.center = {500, 2000, 500};
  orient(t, {1.0f, 0.15f, 1.0f});
  const glm::vec3 off = t.right * 40.0f + t.up * 30.0f;  // r = 50 inside
  c = crossing_test(t, t.center + off - t.normal * 3.0f, t.center + off + t.normal * 4.0f);
  CHECK(c.inside && std::abs(c.radial - 50.0f) < 0.01f, "tilted ring, offset 50 m (radial %.3f)", c.radial);
  const glm::vec3 off2 = t.right * 60.0f + t.up * 45.0f;  // r = 75 outside
  c = crossing_test(t, t.center + off2 - t.normal * 3.0f, t.center + off2 + t.normal * 4.0f);
  CHECK(c.crossed_plane && !c.inside, "tilted ring, offset 75 m must not count");

  // orthonormal, right-handed ring basis
  CHECK(std::abs(glm::dot(t.right, t.up)) < 1e-5f && std::abs(glm::dot(t.up, t.normal)) < 1e-5f &&
            glm::length(glm::cross(t.right, t.up) - t.normal) < 1e-5f,
        "ring basis");
}

// straight flight through the course at many frame rates: every ring exactly once, in order
static void test_frame_rates()
{
  std::printf("[frame-rate independence of detection]\n");
  const float dts[] = {1.0f / 1000, 1.0f / 300, 1.0f / 144, 1.0f / 60, 1.0f / 30, 1.0f / 10, 1.0f / 3};
  for (float dt : dts) {
    Challenge ch;
    ch.build({});
    ch.toggle_mode();
    const float speed = 400.0f;  // m/s (1440 km/h, faster than the jet's top speed)
    int collected = 0;
    // fly along straight lines from ring to ring (through each centre)
    std::vector<glm::vec3> path{COURSE_START};
    for (auto& r : ch.rings) path.push_back(r.center);
    path.push_back(ch.rings.back().center + ch.rings.back().normal * 1000.0f);
    glm::vec3 p = path[0];
    for (size_t leg = 1; leg < path.size(); leg++) {
      const glm::vec3 d = glm::normalize(path[leg] - p);
      // step until past the waypoint (overshoot a little, like a real aircraft would)
      while (glm::dot(path[leg] - p, d) > -1.0f) {
        const glm::vec3 next = p + d * speed * dt;
        if (ch.update(p, next, dt).collected) collected++;
        p = next;
      }
    }
    CHECK(collected == RING_COUNT && ch.complete() && ch.score == RING_COUNT * POINTS_PER_RING,
          "dt = %.4f: collected %d, score %d", dt, collected, ch.score);
    std::printf("  dt = %7.4f s (%6.1f FPS): collected %2d / %d, score %4d\n", dt, 1.0f / dt, collected, RING_COUNT,
                ch.score);
  }
}

static void test_duplicates_and_order()
{
  std::printf("[duplicates / order / modes]\n");
  Challenge ch;
  ch.build({});
  const Ring& r0 = ch.rings[0];
  const glm::vec3 a = r0.center - r0.normal * 20.0f, b = r0.center + r0.normal * 20.0f;

  // Free Flight: rings are not collected
  CHECK(!ch.update(a, b, 0.01f).collected && ch.score == 0, "free flight ignores rings");

  ch.toggle_mode();
  CHECK(ch.enabled() && ch.active == 0, "challenge enabled");
  CHECK(ch.update(a, b, 0.01f).collected && ch.active == 1 && ch.score == 100, "ring 1 collected");
  // fly back and forth through ring 1 many times: nothing more is collected
  for (int i = 0; i < 20; i++) {
    ch.update(b, a, 0.01f);
    ch.update(a, b, 0.01f);
  }
  CHECK(ch.active == 1 && ch.score == 100, "ring 1 cannot be collected twice (score %d)", ch.score);

  // ring 3 before ring 2 does not count (only the active ring is tested)
  const Ring& r2 = ch.rings[2];
  ch.update(r2.center - r2.normal * 5.0f, r2.center + r2.normal * 5.0f, 0.01f);
  CHECK(ch.active == 1 && ch.score == 100, "out-of-order ring ignored");

  // paused (dt = 0) frames do not collect
  const Ring& r1 = ch.rings[1];
  CHECK(!ch.update(r1.center - r1.normal * 5.0f, r1.center + r1.normal * 5.0f, 0.0f).collected, "paused");

  // restart
  ch.boost.trigger();
  ch.restart();
  CHECK(ch.active == 0 && ch.score == 0 && !ch.boost.active(), "restart resets checkpoint, score and boost");

  // leaving the challenge cancels the boost
  ch.update(a, b, 0.01f);
  CHECK(ch.boost.active(), "boost after a ring");
  ch.toggle_mode();
  CHECK(!ch.enabled() && !ch.boost.active(), "free flight cancels the boost");
  for (int i = 0; i < 300; i++) ch.update(a, a, 0.01f);
  CHECK(ch.boost.level == 0.0f, "boost level returns to exactly 0 in free flight (%g)", ch.boost.level);
}

// ----------------------------------------------------------------------------------------------------- boost --------
static void test_boost_timing()
{
  std::printf("[boost timing]\n");
  const float dts[] = {1.0f / 1000, 1.0f / 300, 1.0f / 144, 1.0f / 60, 1.0f / 30};
  float reference_impulse = -1.0f;
  for (float dt : dts) {
    Boost b;
    b.trigger();
    float t = 0.0f, impulse = 0.0f, end = -1.0f, peak = 0.0f, level_at_1_5 = 0.0f;
    while (t < 8.0f) {
      b.update(dt);
      t += dt;
      impulse += b.level * dt;  // = equivalent seconds at full boost
      peak = std::max(peak, b.level);
      if (end < 0.0f && !b.active()) end = t;
      if (std::abs(t - 1.5f) <= dt * 0.5f) level_at_1_5 = b.level;
    }
    if (reference_impulse < 0.0f) reference_impulse = impulse;
    std::printf("  dt = %7.4f s (%6.1f FPS): full-strength window ends at %.3f s, level(1.5 s) = %.4f, "
                "impulse = %.4f s x 20 %%, peak %.4f\n",
                dt, 1.0f / dt, end, level_at_1_5, impulse, peak);
    CHECK(std::abs(end - BOOST_DURATION) <= dt + 1e-4f, "duration %.4f at dt %.4f", end, dt);
    CHECK(std::abs(impulse - reference_impulse) < 0.02f * reference_impulse, "impulse %.4f vs %.4f", impulse,
          reference_impulse);
    CHECK(peak <= 1.0f, "never above 100 %%");
    CHECK(b.level == 0.0f, "fully off afterwards");
  }

  // retriggering refreshes the window instead of stacking
  Boost b;
  b.trigger();
  for (int i = 0; i < 100; i++) b.update(0.01f);  // 1 s
  b.trigger();
  float t = 1.0f, end = -1.0f, peak = 0.0f;
  while (t < 9.0f) {
    b.update(0.01f);
    t += 0.01f;
    peak = std::max(peak, b.level);
    if (end < 0.0f && !b.active()) end = t;
  }
  std::printf("  retrigger at 1.0 s: window ends at %.2f s, peak level %.4f\n", end, peak);
  CHECK(std::abs(end - 4.0f) < 0.02f && peak <= 1.0f, "no stacking (end %.2f, peak %.3f)", end, peak);
}

// the FAST_JET configuration from main.cpp
struct Jet {
  Airfoil naca0012{NACA_0012_data}, naca2412{NACA_2412_data};
  SimpleEngine engine{75000.0f};
  BoostEngine boost_engine{75000.0f};
  std::vector<Airplane> bodies;
  PID pitch_pid{1.0f, 0.0f, 0.0f};

  explicit Jet(bool with_boost_engine)
  {
    const float mass = 10000.0f, wing_offset = -1.0f, tail_offset = -6.6f;
    std::vector<phi::inertia::Element> masses = {
        phi::inertia::cube({wing_offset, 0.0f, -2.7f}, {6.96f, 0.10f, 3.50f}, mass * 0.25f),
        phi::inertia::cube({wing_offset, 0.0f, +2.7f}, {6.96f, 0.10f, 3.50f}, mass * 0.25f),
        phi::inertia::cube({tail_offset, -0.1f, 0.0f}, {6.54f, 0.10f, 2.70f}, mass * 0.1f),
        phi::inertia::cube({tail_offset, 0.0f, 0.0f}, {5.31f, 3.10f, 0.10f}, mass * 0.1f),
        phi::inertia::cube({0.0f, 0.0f, 0.0f}, {8.0f, 2.0f, 2.0f}, mass * 0.5f),
    };
    const auto inertia = phi::inertia::tensor(masses, true);
    std::vector<Wing> wings = {
        Wing({wing_offset, 0.0f, -2.7f}, 6.96f, 2.50f, &naca2412, phi::UP, 0.20f),
        Wing({wing_offset, 0.0f, +2.7f}, 6.96f, 2.50f, &naca2412, phi::UP, 0.20f),
        Wing({tail_offset, -0.1f, 0.0f}, 6.54f, 2.70f, &naca0012, phi::UP, 1.0f),
        Wing({tail_offset, 0.0f, 0.0f}, 5.31f, 3.10f, &naca0012, phi::RIGHT, 0.15f),
    };
    bodies.push_back(Airplane(mass, inertia, wings, {&engine}, nullptr));
    if (with_boost_engine) bodies[0].engines.push_back(&boost_engine);
    Airplane& a = bodies[0];
    a.position = COURSE_START;
    a.velocity = glm::vec3(phi::units::meter_per_second(500.0f), 0.0f, 0.0f);
    auto q = glm::angleAxis(glm::radians(90.0f - 180.0f), glm::vec3(0.0f, 1.0f, 0.0f));  // heading 180 (as main.cpp)
    a.rotation = q * a.rotation;
    a.velocity = q * a.velocity;
  }
  Airplane& plane() { return bodies[0]; }

  // the same per-frame control path as main.cpp (stick -> joystick vector, PID pitch-rate control, throttle)
  void step(float aileron, float rudder, float elevator, float throttle, float dt)
  {
    Airplane& a = plane();
    a.joystick = glm::vec4(aileron, rudder, elevator, 0.0f);
    const float target_av = 45.0f * elevator;
    a.joystick.z = pitch_pid.calculate(glm::degrees(a.angular_velocity.z), target_av, dt);
    a.throttle = throttle;
    phi::step_physics(bodies, dt);
  }
};

static void test_boost_physics()
{
  std::printf("[boost through the flight model]\n");
  // 1. an idle boost engine leaves Free Flight physics bit-for-bit unchanged
  {
    Jet plain(false), with(true);
    for (int i = 0; i < 2000; i++) {
      const float s = std::sin(i * 0.01f);
      plain.step(0.3f * s, 0.0f, 0.2f * s, 0.6f, 1.0f / 120.0f);
      with.step(0.3f * s, 0.0f, 0.2f * s, 0.6f, 1.0f / 120.0f);
    }
    const bool same = std::memcmp(&plain.plane().position, &with.plane().position, sizeof(glm::vec3)) == 0 &&
                      std::memcmp(&plain.plane().velocity, &with.plane().velocity, sizeof(glm::vec3)) == 0;
    CHECK(same, "idle boost engine changes the trajectory");
    std::printf("  idle boost engine: trajectories after 16.7 s identical bit for bit: %s\n", same ? "yes" : "NO");
  }

  // 2. boost vs no boost, same inputs, at several frame rates
  const float dts[] = {1.0f / 240, 1.0f / 120, 1.0f / 60, 1.0f / 50};
  for (float throttle : {0.0f, 0.5f, 1.0f}) {
    for (float dt : dts) {
      Jet base(true), boosted(true);
      // both jets hold straight and level flight (test pilot towards a point 50 km ahead), only the boost differs
      Ring far;
      far.center = COURSE_START + glm::vec3(0.0f, 0.0f, 50000.0f);
      orient(far, {0.0f, 0.0f, 1.0f});
      Boost b;
      b.trigger();
      float t = 0.0f, peak_force = 0.0f, dv_sum = 0.0f;
      int dv_n = 0;
      while (t < 6.0f) {
        b.update(dt);
        boosted.boost_engine.level = b.level;
        const StickInput i0 = autopilot(base.plane(), far, 0.0f), i1 = autopilot(boosted.plane(), far, 0.0f);
        base.step(i0.aileron, 0.0f, i0.elevator, throttle, dt);
        boosted.step(i1.aileron, 0.0f, i1.elevator, throttle, dt);
        peak_force = std::max(peak_force, boosted.boost_engine.last_force);
        t += dt;
        if (t >= 3.0f) {  // mean speed gain over the last 3 s (the instantaneous value oscillates slightly)
          dv_sum += phi::units::kilometer_per_hour(boosted.plane().get_speed() - base.plane().get_speed());
          dv_n++;
        }
      }
      const float dv = dv_n ? dv_sum / dv_n : 0.0f;
      const float dx = glm::length(boosted.plane().position - COURSE_START) - glm::length(base.plane().position - COURSE_START);
      std::printf("  level flight, throttle %3.0f %%, dt %.4f: mean speed gain (3..6 s) +%5.1f km/h, distance gained after 6 s +%5.1f m  peak extra thrust %5.0f N "
                  "(main engine %5.0f N)\n",
                  throttle * 100.0f, dt, dv, dx, peak_force, throttle * 75000.0f);
      CHECK(dv > 5.0f && dx > 8.0f, "boost has a measurable effect (dv %.2f km/h, dx %.2f m)", dv, dx);
      CHECK(std::abs(peak_force - 0.2f * 75000.0f) < 1.0f, "peak extra thrust %.1f", peak_force);
    }
  }
}

// ----------------------------------------------------------------------------------------------------- course -------
struct Terrain {
  int w = 0, h = 0;
  std::vector<float> data;
  bool load(const char* path)
  {
    int c = 0;
    unsigned char* px = stbi_load(path, &w, &h, &c, 3);
    if (!px) return false;
    data.resize(static_cast<size_t>(w) * h);
    for (int i = 0; i < w * h; i++) data[i] = (px[i * 3] * 256.0f + px[i * 3 + 1] + px[i * 3 + 2] / 256.0f) - 32768.0f;
    stbi_image_free(px);
    return true;
  }
  int mirror(int i, int n) const
  {
    int p = 2 * n;
    i = ((i % p) + p) % p;
    return i < n ? i : p - 1 - i;
  }
  float at(int x, int y) const { return data[mirror(y, h) * w + mirror(x, w)]; }
  // identical to Clipmap::get_terrain_height
  float height(glm::vec2 xz) const
  {
    const float size = 50708.0f * 4 / 2;
    glm::vec2 t = (xz / size + 0.5f) * glm::vec2(w, h) - 0.5f;
    int x0 = (int)std::floor(t.x), y0 = (int)std::floor(t.y);
    float fx = t.x - x0, fy = t.y - y0;
    return glm::mix(glm::mix(at(x0, y0), at(x0 + 1, y0), fx), glm::mix(at(x0, y0 + 1), at(x0 + 1, y0 + 1), fx), fy);
  }
};

static void test_course(const Terrain* terrain)
{
  std::printf("[course geometry]\n");
  const auto rings = make_course({});
  CHECK(rings.size() == RING_COUNT, "%zu rings", rings.size());
  glm::vec3 prev = COURSE_START, prev_dir(0.0f, 0.0f, 1.0f);
  float max_turn = 0.0f, max_slope = 0.0f, min_leg = 1e9f, max_leg = 0.0f;
  for (size_t i = 0; i < rings.size(); i++) {
    const glm::vec3 leg = rings[i].center - prev;
    const glm::vec2 h(leg.x, leg.z);
    const float slope = glm::degrees(std::atan2(std::abs(leg.y), glm::length(h)));
    const glm::vec2 hd = glm::normalize(h), pd = glm::normalize(glm::vec2(prev_dir.x, prev_dir.z));
    const float turn = glm::degrees(std::acos(glm::clamp(glm::dot(hd, pd), -1.0f, 1.0f)));
    if (i > 0) max_turn = std::max(max_turn, turn);
    max_slope = std::max(max_slope, slope);
    min_leg = std::min(min_leg, glm::length(h));
    max_leg = std::max(max_leg, glm::length(h));
    prev_dir = leg;
    prev = rings[i].center;
  }
  std::printf("  legs %.0f .. %.0f m, max turn between legs %.1f deg, max climb/descent %.1f deg\n", min_leg, max_leg,
              max_turn, max_slope);
  CHECK(max_turn <= 20.0f && max_slope <= 5.0f, "gentle course");

  // the first ring is straight ahead of the default spawn (heading 180, level), about 2 km away
  const glm::vec3 to_first = rings[0].center - COURSE_START;
  const float off_axis = glm::degrees(std::acos(glm::dot(glm::normalize(to_first), glm::vec3(0, 0, 1))));
  std::printf("  first ring: %.0f m ahead of the default spawn, %.1f deg off the nose\n", glm::length(to_first), off_axis);
  CHECK(off_axis < 3.0f && glm::length(to_first) < 2500.0f, "first ring visible from spawn");

  if (!terrain) {
    std::printf("  (terrain height map not found, clearance test skipped)\n");
    return;
  }
  std::printf("[terrain clearance, real height map]\n");
  auto h = [&](glm::vec2 xz) { return terrain->height(xz); };
  const auto lifted = make_course(h);
  float min_ring = 1e9f, min_leg_clear = 1e9f;
  prev = COURSE_START;
  for (size_t i = 0; i < lifted.size(); i++) {
    const Ring& r = lifted[i];
    CHECK(r.center == rings[i].center, "ring %zu had to be lifted, adjust the waypoint", i + 1);
    float highest = -1e9f;
    for (int a = -8; a <= 8; a++)
      for (int b = -8; b <= 8; b++)
        highest = std::max(highest, h({r.center.x + a * 20.0f, r.center.z + b * 20.0f}));
    min_ring = std::min(min_ring, r.center.y - 1.1f * r.scale - highest);
    // straight leg from the previous ring, sampled every 50 m with a +-300 m corridor
    const glm::vec3 a = prev, b = r.center;
    for (int s = 0; s <= 60; s++) {
      const glm::vec3 p = glm::mix(a, b, s / 60.0f);
      for (int dx = -1; dx <= 1; dx++)
        for (int dz = -1; dz <= 1; dz++)
          min_leg_clear = std::min(min_leg_clear, p.y - h({p.x + dx * 300.0f, p.z + dz * 300.0f}));
    }
    prev = r.center;
  }
  std::printf("  lowest ring frame point above terrain: %.0f m; lowest straight-line leg above terrain (+-300 m): %.0f m\n",
              min_ring, min_leg_clear);
  CHECK(min_ring >= MIN_TERRAIN_CLEARANCE && min_leg_clear >= 500.0f, "safe clearance");
}

// the whole course flown through the real flight model with stick inputs only
static void test_fly_course(float dt, float speed_kmh)
{
  Jet jet(true);
  Challenge ch;
  ch.build({});
  ch.toggle_mode();
  float t = 0.0f, max_radial = 0.0f, min_speed = 1e9f, max_speed = 0.0f, max_bank = 0.0f;
  int boosts = 0;
  while (t < 400.0f && !ch.complete()) {
    const glm::vec3 p0 = jet.plane().position;
    const StickInput in = autopilot(jet.plane(), *ch.active_ring(), speed_kmh);
    jet.boost_engine.level = ch.boost.level;
    jet.step(in.aileron, in.rudder, in.elevator, in.throttle, dt);
    const Event e = ch.update(p0, jet.plane().position, dt);
    if (e.collected) {
      max_radial = std::max(max_radial, e.radial);
      boosts++;
    }
    const float v = phi::units::kilometer_per_hour(jet.plane().get_speed());
    min_speed = std::min(min_speed, v);
    max_speed = std::max(max_speed, v);
    max_bank = std::max(max_bank, glm::degrees(std::asin(glm::clamp(std::abs(jet.plane().right().y), 0.0f, 1.0f))));
    t += dt;
  }
  std::printf("  dt %.4f, %4.0f km/h: %2d / %d rings in %5.1f s, worst pass %4.1f m from centre (opening %.1f m), "
              "speed %3.0f..%4.0f km/h, max bank %2.0f deg, missed plane crossings %d\n",
              dt, speed_kmh, ch.active, ch.count(), t, max_radial, ch.rings[0].opening_radius(), min_speed, max_speed,
              max_bank, ch.missed_plane_crossings);
  CHECK(ch.complete() && ch.score == 1000 && boosts == 10, "course completed (%d rings)", ch.active);
}

int main(int argc, char** argv)
{
  std::printf("Ring Challenge tests\n");
  test_crossing();
  test_frame_rates();
  test_duplicates_and_order();
  test_boost_timing();
  test_boost_physics();

  Terrain terrain;
  const std::string hm = argc > 1 ? argv[1] : "assets/textures/terrain/data/10/536/356/heightmap_encoded.png";
  const bool have_terrain = terrain.load(hm.c_str());
  test_course(have_terrain ? &terrain : nullptr);

  std::printf("[course flown by the test pilot through the flight model]\n");
  for (float dt : {1.0f / 240, 1.0f / 120, 1.0f / 60, 1.0f / 50})
    for (float v : {550.0f, 750.0f}) test_fly_course(dt, v);

  std::printf("\n%d checks passed, %d failed\n", g_passed, g_failed);
  return g_failed == 0 ? 0 : 1;
}
