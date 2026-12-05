#pragma once
// ---------------------------------------------------------------------------------------------------------------------
// ring_challenge.h - the optional "Ring Challenge" game mode (gameplay logic only, no OpenGL)
//
//  Free Flight     : the unchanged, relaxed simulator (default).
//  Ring Challenge  : fly through a course of 10 floating checkpoint rings. Every ring scores 100 points and gives a
//                    short, smooth thrust boost. F5 switches modes at any time, F6 restarts the course.
//
// Contents
//  * Ring / make_course   : the course, built from hand-placed waypoints over the green ridges south of the default
//                           spawn. Every ring is oriented along the flight path (Catmull-Rom tangent) and is lifted
//                           if it would come too close to the terrain.
//  * crossing_test        : segment / plane intersection between the aircraft's previous and current position and the
//                           plane of the ring, plus a radius check (no collision with the ring geometry needed).
//  * Boost / BoostEngine  : a 3 second, +20 % (of rated thrust) boost applied as an extra force through the existing
//                           rigid body physics, with frame-rate independent ramps.
//  * Challenge            : the mode / checkpoint / score state machine.
//  * autopilot            : a test pilot (command line --autopilot) that flies the course through the normal stick
//                           inputs; used for automated runtime validation and screenshots only.
//
// The renderer (ring_renderer.h) and the HUD (hud.h) only read this state.
// ---------------------------------------------------------------------------------------------------------------------

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <vector>

#include <glm/glm.hpp>

#include "flightmodel.h"

namespace challenge
{

enum class Mode { FREE_FLIGHT, RING_CHALLENGE };

// ------------------------------------------------------------------------------------------------- tuning -----------
constexpr int RING_COUNT = 10;
constexpr int POINTS_PER_RING = 100;
constexpr float RING_SCALE = 80.0f;              // world size (m) of the unit ring model: frame outer edge ~ 86 m
constexpr float OPENING_RADIUS = 0.82f;          // usable opening, in ring units (inside the glowing core) -> 65.6 m
constexpr float MIN_TERRAIN_CLEARANCE = 300.0f;  // lowest point of a ring frame above the highest terrain nearby (m)

constexpr float BOOST_DURATION = 3.0f;          // seconds of simulation time at full strength
constexpr float BOOST_THRUST_FRACTION = 0.20f;  // extra thrust as a fraction of the engine's rated thrust
constexpr float BOOST_RAMP_UP = 6.0f;           // 1/s, exponential approach rates (frame-rate independent)
constexpr float BOOST_RAMP_DOWN = 4.0f;
constexpr float BOOST_FADE_START_KMH = 1100.0f;  // safe operating limit: the boost fades out between these speeds
constexpr float BOOST_FADE_END_KMH = 1250.0f;

constexpr float COLLECT_EFFECT_SECONDS = 0.9f;  // ring "collected" animation

// ------------------------------------------------------------------------------------------------- course -----------
struct Ring {
  glm::vec3 center{0.0f};
  glm::vec3 normal{0.0f, 0.0f, 1.0f};  // expected direction of flight through the ring
  glm::vec3 right{1.0f, 0.0f, 0.0f};   // ring plane basis (right, up, normal) is orthonormal
  glm::vec3 up{0.0f, 1.0f, 0.0f};
  float scale = RING_SCALE;  // model scale (m per ring unit)
  float opening_radius() const { return OPENING_RADIUS * scale; }

  // model matrix of the unit ring: M = T(center) * R(right, up, normal) * S(scale)
  glm::mat4 model(float extra_scale = 1.0f, float spin = 0.0f) const
  {
    const float c = std::cos(spin), s = std::sin(spin);
    const glm::vec3 r = c * right + s * up, u = -s * right + c * up;  // rotation about the normal
    const float k = scale * extra_scale;
    glm::mat4 m(1.0f);
    m[0] = glm::vec4(r * k, 0.0f);
    m[1] = glm::vec4(u * k, 0.0f);
    m[2] = glm::vec4(normal * k, 0.0f);
    m[3] = glm::vec4(center, 1.0f);
    return m;
  }
};

// orthonormal basis for a ring facing `forward` (the ring stays upright: its "up" is as close to world up as possible)
inline void orient(Ring& ring, const glm::vec3& forward)
{
  ring.normal = glm::normalize(forward);
  glm::vec3 r = glm::cross(glm::vec3(0.0f, 1.0f, 0.0f), ring.normal);
  if (glm::length(r) < 1e-4f) r = glm::vec3(1.0f, 0.0f, 0.0f);
  ring.right = glm::normalize(r);
  ring.up = glm::cross(ring.normal, ring.right);  // right-handed: cross(right, up) == normal
}

// Default spawn (0, 3300, 8000) faces south (+z). The route descends gently from 3300 m to 2500 m while curving
// left (east) towards the high ridges, then turns back south along them. Every leg is ~2.5 km long, turns by at most
// ~15 degrees and climbs / descends by at most ~3 degrees, so it can be flown comfortably with the keyboard.
inline const glm::vec3 COURSE_START{0.0f, 3300.0f, 8000.0f};
inline const std::vector<glm::vec3> COURSE_WAYPOINTS = {
    {0.0f, 3290.0f, 10000.0f},    {250.0f, 3200.0f, 12400.0f},  {1100.0f, 3080.0f, 14700.0f},
    {2600.0f, 2950.0f, 16800.0f}, {4500.0f, 2830.0f, 18600.0f}, {6400.0f, 2720.0f, 20500.0f},
    {7900.0f, 2620.0f, 22700.0f}, {8900.0f, 2560.0f, 25100.0f}, {9300.0f, 2520.0f, 27600.0f},
    {9200.0f, 2500.0f, 30100.0f},
};

// terrain_height(x, z) may be empty (no clearance check, used by the unit tests)
inline std::vector<Ring> make_course(const std::function<float(glm::vec2)>& terrain_height, bool log = false)
{
  std::vector<glm::vec3> p;
  p.push_back(COURSE_START);
  p.insert(p.end(), COURSE_WAYPOINTS.begin(), COURSE_WAYPOINTS.end());

  std::vector<Ring> rings;
  for (size_t i = 1; i < p.size(); i++) {
    Ring ring;
    ring.center = p[i];
    // Catmull-Rom tangent (central difference); the last ring faces along its incoming leg
    const glm::vec3 tangent = (i + 1 < p.size()) ? p[i + 1] - p[i - 1] : p[i] - p[i - 1];
    orient(ring, tangent);

    if (terrain_height) {
      // highest terrain under and around the ring (a 2 x frame radius square), then lift the ring if needed
      const float reach = ring.scale * 2.0f;
      float highest = -1e9f;
      for (int a = -4; a <= 4; a++)
        for (int b = -4; b <= 4; b++)
          highest =
              std::max(highest, terrain_height({ring.center.x + reach * a / 4.0f, ring.center.z + reach * b / 4.0f}));
      const float bottom = ring.center.y - 1.1f * ring.scale;  // lowest point of the frame
      const float lift = std::max(0.0f, highest + MIN_TERRAIN_CLEARANCE - bottom);
      ring.center.y += lift;
      if (log)
        std::printf(
            "challenge: ring %2zu at (%6.0f, %5.0f, %6.0f)  heading %5.1f  terrain max %5.0f m  frame clearance %5.0f "
            "m%s\n",
            i, ring.center.x, ring.center.y, ring.center.z,
            std::fmod(glm::degrees(std::atan2(ring.normal.x, -ring.normal.z)) + 360.0f, 360.0f), highest,
            bottom + lift - highest, lift > 0.0f ? "  (lifted)" : "");
    }
    rings.push_back(ring);
  }
  return rings;
}

// ------------------------------------------------------------------------------------------------- detection --------
struct Crossing {
  bool crossed_plane = false;  // the segment crossed the ring plane in the direction of flight
  bool inside = false;         // ... and the crossing point lies inside the usable opening
  float t = 0.0f;              // segment parameter of the crossing point
  float radial = 0.0f;         // distance of the crossing point from the ring centre (m)
  glm::vec3 point{0.0f};
};

// Signed distances of the previous (p0) and current (p1) aircraft position to the ring plane:
//   d = dot(p - c, n).
// The aircraft passed the plane this frame iff d0 < 0 <= d1. The crossing point is found by linear interpolation,
// t = d0 / (d0 - d1), x = p0 + t (p1 - p0), and counts if |x - c| <= opening radius. Because the whole segment
// travelled during the frame is tested, the result does not depend on speed or frame rate (no tunnelling).
inline Crossing crossing_test(const Ring& ring, const glm::vec3& p0, const glm::vec3& p1)
{
  Crossing result;
  const float d0 = glm::dot(p0 - ring.center, ring.normal);
  const float d1 = glm::dot(p1 - ring.center, ring.normal);
  if (!(d0 < 0.0f && d1 >= 0.0f)) return result;
  result.crossed_plane = true;
  result.t = d0 / (d0 - d1);
  result.point = p0 + result.t * (p1 - p0);
  result.radial = glm::length(result.point - ring.center);
  result.inside = result.radial <= ring.opening_radius();
  return result;
}

// ------------------------------------------------------------------------------------------------- boost ------------
// trigger() (re)starts a 3 s window; it refreshes the remaining time instead of stacking, so the boost can never
// exceed +20 %. `level` follows the on/off target with exponential smoothing,
//   level += (target - level) * (1 - exp(-k dt)),
// which is exact for any step size (applying it for dt1 then dt2 equals applying it once for dt1 + dt2), so the
// envelope is the same at 30 or 300 FPS.
struct Boost {
  float remaining = 0.0f;  // seconds left at full strength
  float level = 0.0f;      // 0..1, smoothed

  void trigger() { remaining = BOOST_DURATION; }
  void cancel() { remaining = 0.0f; }
  bool active() const { return remaining > 0.0f; }
  float remaining_fraction() const { return remaining / BOOST_DURATION; }

  void update(float dt)
  {
    remaining = std::max(0.0f, remaining - dt);
    const float target = remaining > 0.0f ? 1.0f : 0.0f;
    const float k = target > level ? BOOST_RAMP_UP : BOOST_RAMP_DOWN;
    level += (target - level) * (1.0f - std::exp(-k * dt));
    if (target == 0.0f && level < 1e-3f) level = 0.0f;
  }
};

// An extra engine attached to the player's airplane. It produces no force while the boost level is 0, so Free Flight
// physics are bit-for-bit unchanged; while boosting it adds level x 20 % of the main engine's rated thrust along the
// aircraft's longitudinal axis, through the same rigid body integration as the main engine (no velocity changes).
struct BoostEngine : public Engine {
  float rated_thrust;       // main engine thrust (N)
  float level = 0.0f;       // set every frame from Boost::level
  float last_force = 0.0f;  // for display / tests

  explicit BoostEngine(float main_engine_thrust) : rated_thrust(main_engine_thrust) {}

  void apply_forces(phi::RigidBody* rigid_body, phi::Seconds dt) override
  {
    const float speed_kmh = phi::units::kilometer_per_hour(rigid_body->get_speed());
    const float limit = 1.0f - glm::smoothstep(BOOST_FADE_START_KMH, BOOST_FADE_END_KMH, speed_kmh);
    last_force = BOOST_THRUST_FRACTION * rated_thrust * level * limit;
    if (last_force > 0.0f) rigid_body->add_force_at_point({last_force, 0.0f, 0.0f}, relative_position);
  }
};

// ------------------------------------------------------------------------------------------------- state ------------
struct Event {
  bool collected = false;  // a checkpoint was collected this frame
  bool completed = false;  // ... and it was the last one
  int index = -1;
  float radial = 0.0f;
};

class Challenge
{
 public:
  Mode mode = Mode::FREE_FLIGHT;
  std::vector<Ring> rings;
  std::vector<float> collected_at;  // simulation time when each ring was collected, < 0 = not yet
  int active = 0;                   // index of the next ring to fly through (== rings.size() when complete)
  int score = 0;
  float time = 0.0f;  // simulation time (s), advances while not paused
  float started_at = 0.0f, completed_at = -1.0f;
  int missed_plane_crossings = 0;  // crossings of the active ring's plane outside the opening (diagnostics)
  Boost boost;

  void build(const std::function<float(glm::vec2)>& terrain_height, bool log = false)
  {
    rings = make_course(terrain_height, log);
    restart();
  }

  bool enabled() const { return mode == Mode::RING_CHALLENGE; }
  bool complete() const { return active >= static_cast<int>(rings.size()); }
  int count() const { return static_cast<int>(rings.size()); }
  const Ring* active_ring() const { return complete() ? nullptr : &rings[active]; }

  void restart()
  {
    active = 0;
    score = 0;
    completed_at = -1.0f;
    started_at = time;
    missed_plane_crossings = 0;
    collected_at.assign(rings.size(), -1.0f);
    boost.cancel();
  }

  // F5. Entering the challenge always starts a fresh course; leaving it cancels the boost.
  void toggle_mode()
  {
    mode = enabled() ? Mode::FREE_FLIGHT : Mode::RING_CHALLENGE;
    restart();
  }

  // p0 / p1: aircraft position before / after this frame's physics step, dt: simulation step (0 while paused)
  Event update(const glm::vec3& p0, const glm::vec3& p1, float dt)
  {
    Event event;
    time += dt;
    boost.update(dt);
    if (!enabled() || complete() || dt <= 0.0f) return event;

    const Crossing c = crossing_test(rings[active], p0, p1);
    if (c.crossed_plane && !c.inside) missed_plane_crossings++;
    if (c.inside) {
      // only the active ring is ever tested and it is advanced immediately, so a ring cannot be collected twice
      event.collected = true;
      event.index = active;
      event.radial = c.radial;
      collected_at[active] = time;
      score += POINTS_PER_RING;
      active++;
      boost.trigger();
      if (complete()) {
        completed_at = time;
        event.completed = true;
      }
    }
    return event;
  }

  // 0..1 progress of the "collected" animation of ring i, or -1 if not collected / animation finished
  float collect_progress(int i) const
  {
    if (i < 0 || i >= static_cast<int>(collected_at.size()) || collected_at[i] < 0.0f) return -1.0f;
    const float t = (time - collected_at[i]) / COLLECT_EFFECT_SECONDS;
    return t <= 1.0f ? std::max(t, 0.0f) : -1.0f;
  }
};

// ------------------------------------------------------------------------------------------------- test pilot -------
// Debug / validation only (--autopilot). Produces the same normalized stick inputs as the keyboard (aileron,
// elevator -> pitch-rate PID, rudder) plus a throttle setting, steering through the active ring with a pure-pursuit
// law: bank towards the target, then pull it into the lift plane.
struct StickInput {
  float aileron = 0.0f, elevator = 0.0f, rudder = 0.0f, throttle = 0.0f;
};

inline StickInput autopilot(const Airplane& rb, const Ring& ring, float target_speed_kmh)
{
  StickInput in;
  // aim at the ring centre, approaching along the ring axis
  const glm::vec3 to_center = ring.center - rb.position;
  const float along = glm::dot(to_center, ring.normal);
  const glm::vec3 aim = ring.center - ring.normal * glm::clamp(along * 0.35f, 0.0f, 600.0f);
  const glm::vec3 dir =
      glm::normalize(rb.inverse_transform_direction(aim - rb.position));  // body: x fwd, y up, z right

  const float off_axis = glm::degrees(std::acos(glm::clamp(dir.x, -1.0f, 1.0f)));  // angle between nose and target
  const float vertical = std::atan2(dir.y, dir.x);                                 // + = target above the nose

  // roll: put the target into the lift plane (straight "above" the canopy) when it is clearly off the nose,
  // otherwise level the wings; bank limited to 45 degrees. Positive aileron / roll rate = rolling right.
  const float bank = std::asin(glm::clamp(-rb.right().y, -1.0f, 1.0f));  // right wing down = positive
  const float roll_to_target = std::atan2(dir.z, std::max(dir.y, 0.05f));
  const float w = glm::smoothstep(0.3f, 2.5f, off_axis);
  float bank_target = glm::clamp(bank + w * roll_to_target, glm::radians(-45.0f), glm::radians(45.0f));
  bank_target = glm::mix(0.0f, bank_target, w);
  const float roll_rate = rb.angular_velocity.x;
  in.aileron = glm::clamp(1.5f * (bank_target - bank) - 0.5f * roll_rate, -1.0f, 1.0f);

  // pitch: pull the target towards the nose (+ a little extra to hold altitude in a bank)
  in.elevator =
      glm::clamp(glm::degrees(vertical) * 0.15f + 0.1f * (1.0f - std::cos(bank)), -0.3f, 1.0f);  // gentle push-overs

  const float speed_kmh = phi::units::kilometer_per_hour(rb.get_speed());
  in.throttle = glm::clamp(0.55f + (target_speed_kmh - speed_kmh) * 0.01f, 0.0f, 1.0f);
  return in;
}

}  // namespace challenge
