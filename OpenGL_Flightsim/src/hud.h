#pragma once
// ---------------------------------------------------------------------------------------------------------------------
// hud.h - aviation style head-up display drawn with ImGui's vector draw list
//
// Layout (all sizes are relative to the window height, so the HUD scales with the resolution):
//
//                          [ heading tape ]
//
//      SPD km/h                                               ALT m
//      | speed  |         pitch ladder (conformal)          | altitude |
//      |  tape  |            -W-  boresight                 |   tape   |
//      | [ 492 ]>            -o-  flight path marker       <[  2984 ]  |
//      IAS / Mach                                            vertical speed
//
//      THR bar  G  AoA  TRIM                                              FPS (top right)
//
// Ring Challenge mode adds (and Free Flight hides): a checkpoint / score / distance panel (top left), a target
// bracket on the active ring or an edge arrow when it is off screen, a BOOST ACTIVE bar, a short "+100" pop-up per
// ring and the FLIGHT CHALLENGE COMPLETE summary.
//
// Every symbol is drawn twice: a dark, wider "shadow" stroke and the HUD colour on top, which keeps it readable
// against both bright clouds and dark terrain.
// ---------------------------------------------------------------------------------------------------------------------

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <string>

#include "../lib/imgui/imgui.h"
#include "gfx.h"

namespace hud
{

struct Fonts {
  ImFont* large = nullptr;
  ImFont* medium = nullptr;
  ImFont* small = nullptr;
};

// (Re)builds the font atlas for the given window height. Uses a system font when available (Bahnschrift is a DIN
// style face that suits avionics), otherwise ImGui's built-in font. Fonts are not redistributed with the project.
inline Fonts build_fonts(float window_height)
{
  ImGuiIO& io = ImGui::GetIO();
  io.Fonts->Clear();
  const float s = std::max(window_height / 1080.0f, 0.5f);
  const char* candidates[] = {"C:/Windows/Fonts/bahnschrift.ttf", "C:/Windows/Fonts/segoeui.ttf",
                              "C:/Windows/Fonts/consola.ttf"};
  const char* path = nullptr;
  for (auto c : candidates) {
    if (std::ifstream(c, std::ios::binary).good()) {
      path = c;
      break;
    }
  }
  Fonts fonts;
  auto load = [&](float size) {
    ImFontConfig config;
    config.OversampleH = 2;
    config.OversampleV = 2;
    if (path) return io.Fonts->AddFontFromFileTTF(path, std::round(size), &config);
    config.SizePixels = std::round(size);
    return io.Fonts->AddFontDefault(&config);
  };
  fonts.medium = load(21.0f * s);  // first font = ImGui default font
  fonts.large = load(30.0f * s);
  fonts.small = load(16.0f * s);
  io.Fonts->Build();
  return fonts;
}

// Ring Challenge state shown by the HUD (filled in main.cpp; enabled = false in Free Flight)
struct ChallengeInfo {
  bool enabled = false, complete = false;
  int collected = 0, count = 0, score = 0;
  float distance = 0.0f;       // m to the active ring
  glm::vec3 target{0.0f};      // active ring centre
  float target_radius = 0.0f;  // m
  bool boost_active = false;
  float boost_level = 0.0f;       // 0..1 smoothed thrust level
  float boost_remaining = 0.0f;   // 0..1 of the boost window
  float collect_flash = 0.0f;     // 1 -> 0 after a ring is collected
  float complete_seconds = 0.0f;  // time since completion
  float course_seconds = 0.0f;    // time from start to completion
};

struct Data {
  // original telemetry
  float altitude = 0, speed = 0, ias = 0, throttle = 0, g = 0, aoa = 0, trim = 0, fps = 0;
  // additional, derived for display only
  float frame_ms = 0, mach = 0, vertical_speed = 0, heading = 0;
  bool paused = false, orbit = false, show_help = false;
  const char* status = nullptr;  // transient message (e.g. "BLOOM OFF")
  float status_alpha = 0.0f;

  // geometry for the conformal symbols
  glm::mat4 view_projection{1.0f};
  glm::vec3 camera_position{0.0f};
  glm::vec3 aircraft_position{0.0f};
  glm::vec3 aircraft_forward{1.0f, 0.0f, 0.0f};
  glm::vec3 velocity_direction{1.0f, 0.0f, 0.0f};

  ChallengeInfo challenge;
};

class Renderer
{
 public:
  ImU32 color = IM_COL32(120, 255, 170, 235);
  ImU32 warning = IM_COL32(255, 190, 70, 245);
  ImU32 shadow = IM_COL32(0, 18, 8, 120);

  void draw(const Data& d, const Fonts& fonts, ImVec2 size)
  {
    m_dl = ImGui::GetBackgroundDrawList();
    m_size = size;
    m_s = size.y / 1080.0f;
    m_fonts = fonts;
    m_center = ImVec2(size.x * 0.5f, size.y * 0.5f);
    m_data = &d;

    if (!d.orbit) {
      pitch_ladder(d);
      boresight_and_fpm(d);
    }
    heading_tape(d.heading);
    speed_tape(d);
    altitude_tape(d);
    engine_cluster(d);
    corner_info(d);
    if (d.challenge.enabled) challenge(d);
    if (d.show_help) help();
  }

 private:
  ImDrawList* m_dl = nullptr;
  ImVec2 m_size, m_center;
  float m_s = 1.0f;
  Fonts m_fonts;
  const Data* m_data = nullptr;

  float px(float v) const { return v * m_s; }

  // ------------------------------------------------------------------------------------------ primitives ----------
  void line(ImVec2 a, ImVec2 b, ImU32 c, float w = 2.0f)
  {
    m_dl->AddLine(a, b, shadow, px(w + 2.5f));
    m_dl->AddLine(a, b, c, px(w));
  }

  void rect(ImVec2 a, ImVec2 b, ImU32 c, float w = 2.0f)
  {
    m_dl->AddRect(a, b, shadow, 0.0f, 0, px(w + 2.5f));
    m_dl->AddRect(a, b, c, 0.0f, 0, px(w));
  }

  void circle(ImVec2 p, float r, ImU32 c, float w = 2.0f)
  {
    m_dl->AddCircle(p, r, shadow, 32, px(w + 2.5f));
    m_dl->AddCircle(p, r, c, 32, px(w));
  }

  // align: 0 = left, 0.5 = centre, 1 = right (horizontal); vertically centred
  void text(ImFont* font, ImVec2 p, const char* t, ImU32 c, float align = 0.0f)
  {
    ImVec2 ts = font->CalcTextSizeA(font->FontSize, FLT_MAX, 0.0f, t);
    ImVec2 pos(std::round(p.x - ts.x * align), std::round(p.y - ts.y * 0.5f));
    const float o = std::max(1.0f, px(1.3f));
    for (int i = 0; i < 4; i++) {
      ImVec2 off((i & 1 ? o : -o), (i & 2 ? o : -o));
      m_dl->AddText(font, font->FontSize, ImVec2(pos.x + off.x, pos.y + off.y), shadow, t);
    }
    m_dl->AddText(font, font->FontSize, pos, c, t);
  }

  bool project(const glm::vec3& world, ImVec2& out) const
  {
    glm::vec4 clip = m_data->view_projection * glm::vec4(world, 1.0f);
    if (clip.w <= 0.01f) return false;
    glm::vec3 ndc = glm::vec3(clip) / clip.w;
    out = ImVec2((ndc.x * 0.5f + 0.5f) * m_size.x, (0.5f - ndc.y * 0.5f) * m_size.y);
    return std::abs(ndc.x) < 1.5f && std::abs(ndc.y) < 1.5f;
  }

  static ImVec2 lerp(ImVec2 a, ImVec2 b, float t) { return ImVec2(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t); }

  static ImU32 with_alpha(ImU32 c, float a)
  {
    int alpha = static_cast<int>(((c >> IM_COL32_A_SHIFT) & 0xFF) * std::clamp(a, 0.0f, 1.0f));
    return (c & ~IM_COL32_A_MASK) | (static_cast<ImU32>(alpha) << IM_COL32_A_SHIFT);
  }

  // ------------------------------------------------------------------------------------------ symbols -------------
  void boresight_and_fpm(const Data& d)
  {
    // boresight ("waterline") at the aircraft's nose direction, 150 m ahead (as the original cross sprite)
    ImVec2 b;
    if (project(d.aircraft_position + d.aircraft_forward * 150.0f, b)) {
      float w = px(14.0f);
      line(ImVec2(b.x - w * 2.0f, b.y), ImVec2(b.x - w, b.y), color);
      line(ImVec2(b.x - w, b.y), ImVec2(b.x - w * 0.5f, b.y + w * 0.6f), color);
      line(ImVec2(b.x - w * 0.5f, b.y + w * 0.6f), ImVec2(b.x, b.y), color);
      line(ImVec2(b.x, b.y), ImVec2(b.x + w * 0.5f, b.y + w * 0.6f), color);
      line(ImVec2(b.x + w * 0.5f, b.y + w * 0.6f), ImVec2(b.x + w, b.y), color);
      line(ImVec2(b.x + w, b.y), ImVec2(b.x + w * 2.0f, b.y), color);
    }

    // flight path marker (where the aircraft is actually going), as the original fpm sprite
    ImVec2 f;
    if (project(d.aircraft_position + d.velocity_direction * 150.0f, f)) {
      float r = px(9.0f);
      circle(f, r, color);
      line(ImVec2(f.x - r, f.y), ImVec2(f.x - r * 2.6f, f.y), color);
      line(ImVec2(f.x + r, f.y), ImVec2(f.x + r * 2.6f, f.y), color);
      line(ImVec2(f.x, f.y - r), ImVec2(f.x, f.y - r * 2.0f), color);
    }
  }

  // pitch ladder projected through the camera, so it lines up with the real horizon
  void pitch_ladder(const Data& d)
  {
    glm::vec3 h(d.aircraft_forward.x, 0.0f, d.aircraft_forward.z);
    if (glm::length(h) < 1e-3f) return;
    h = glm::normalize(h);
    const glm::vec3 up(0.0f, 1.0f, 0.0f);
    const glm::vec3 right = glm::normalize(glm::cross(h, up));
    const float radius = m_size.y * 0.27f;

    for (int p = -90; p <= 90; p += 5) {
      const float pitch = glm::radians(static_cast<float>(p));
      const glm::vec3 c = std::cos(pitch) * h + std::sin(pitch) * up;
      auto dir_at = [&](float angle_deg) {
        return d.camera_position + glm::normalize(c + right * std::tan(glm::radians(angle_deg))) * 5000.0f;
      };
      ImVec2 center;
      if (!project(d.camera_position + c * 5000.0f, center)) continue;
      float dist = std::hypot(center.x - m_center.x, center.y - m_center.y);
      float alpha = 1.0f - glm::smoothstep(radius * 0.75f, radius, dist);
      if (alpha <= 0.0f) continue;

      const bool horizon = p == 0;
      const float gap = horizon ? 3.0f : 2.2f, len = horizon ? 16.0f : (p % 10 == 0 ? 5.0f : 2.5f);
      ImVec2 l0, l1, r0, r1;
      if (!project(dir_at(-gap - len), l0) || !project(dir_at(-gap), l1) || !project(dir_at(gap), r0) ||
          !project(dir_at(gap + len), r1))
        continue;

      ImU32 c_line = with_alpha(color, alpha);
      if (p >= 0) {
        line(l0, l1, c_line, horizon ? 2.5f : 2.0f);
        line(r0, r1, c_line, horizon ? 2.5f : 2.0f);
      } else {
        // negative pitch lines are dashed
        for (int i = 0; i < 3; i++) {
          float a = i / 3.0f, b = a + 0.2f;
          line(lerp(l0, l1, a), lerp(l0, l1, b), c_line);
          line(lerp(r1, r0, a), lerp(r1, r0, b), c_line);
        }
      }
      if (!horizon && p % 10 == 0) {
        // ticks towards the horizon at the outer ends + labels
        ImVec2 n(l1.y - l0.y, l0.x - l1.x);
        float nl = std::max(std::hypot(n.x, n.y), 1e-3f);
        float t = px(7.0f) * (p > 0 ? 1.0f : -1.0f);
        n = ImVec2(n.x / nl * t, n.y / nl * t);
        line(l0, ImVec2(l0.x - n.x, l0.y - n.y), c_line);
        line(r1, ImVec2(r1.x - n.x, r1.y - n.y), c_line);
        char buf[8];
        std::snprintf(buf, sizeof(buf), "%d", std::abs(p));
        text(m_fonts.small, ImVec2(l0.x - px(22.0f), l0.y), buf, c_line, 0.5f);
        text(m_fonts.small, ImVec2(r1.x + px(22.0f), r1.y), buf, c_line, 0.5f);
      }
    }
  }

  void heading_tape(float heading)
  {
    const float y = px(58.0f), half = px(260.0f), pixels_per_degree = px(7.0f);
    const float cx = m_center.x;
    for (int deg = static_cast<int>(heading) - 40; deg <= static_cast<int>(heading) + 40; deg++) {
      if (deg % 5 != 0) continue;
      float x = cx + (deg - heading) * pixels_per_degree;
      if (std::abs(x - cx) > half) continue;
      float a = 1.0f - glm::smoothstep(half * 0.7f, half, std::abs(x - cx));
      ImU32 c = with_alpha(color, a);
      bool major = deg % 10 == 0;
      line(ImVec2(x, y), ImVec2(x, y - px(major ? 12.0f : 6.0f)), c);
      if (major) {
        int h = ((deg % 360) + 360) % 360;
        char buf[8];
        const char* label = buf;
        if (h == 0)
          label = "N";
        else if (h == 90)
          label = "E";
        else if (h == 180)
          label = "S";
        else if (h == 270)
          label = "W";
        else
          std::snprintf(buf, sizeof(buf), "%02d", h / 10);
        text(m_fonts.small, ImVec2(x, y - px(26.0f)), label, c, 0.5f);
      }
    }
    // current heading box + caret
    char buf[8];
    std::snprintf(buf, sizeof(buf), "%03d", (static_cast<int>(std::round(heading)) % 360 + 360) % 360);
    ImVec2 a(cx - px(34.0f), y + px(8.0f)), b(cx + px(34.0f), y + px(40.0f));
    m_dl->AddRectFilled(a, b, IM_COL32(0, 20, 10, 90));
    rect(a, b, color);
    line(ImVec2(cx - px(6.0f), y + px(8.0f)), ImVec2(cx, y + px(2.0f)), color);
    line(ImVec2(cx + px(6.0f), y + px(8.0f)), ImVec2(cx, y + px(2.0f)), color);
    text(m_fonts.medium, ImVec2(cx, (a.y + b.y) * 0.5f), buf, color, 0.5f);
  }

  // generic vertical tape. side = -1: scale on the left of the box (speed), +1: altitude
  void tape(float x, float value, float units_per_tick, int label_every, float range, const char* title,
            const char* fmt, int side, ImU32 box_color)
  {
    const float half = px(200.0f);
    const float pixels_per_unit = half / range;
    const float cy = m_center.y;
    const float dir = static_cast<float>(side);

    // spine
    line(ImVec2(x, cy - half), ImVec2(x, cy + half), with_alpha(color, 0.5f), 1.5f);

    long first = static_cast<long>(std::floor((value - range) / units_per_tick));
    long last = static_cast<long>(std::ceil((value + range) / units_per_tick));
    for (long i = first; i <= last; i++) {
      float v = i * units_per_tick;
      float y = cy - (v - value) * pixels_per_unit;
      if (std::abs(y - cy) > half) continue;
      float a = 1.0f - glm::smoothstep(half * 0.75f, half, std::abs(y - cy));
      ImU32 c = with_alpha(color, a);
      bool major = (i % label_every) == 0;
      line(ImVec2(x, y), ImVec2(x - dir * px(major ? 14.0f : 7.0f), y), c, major ? 2.0f : 1.5f);
      if (major && std::abs(y - cy) > px(26.0f)) {
        char buf[16];
        std::snprintf(buf, sizeof(buf), "%.0f", v);
        text(m_fonts.small, ImVec2(x - dir * px(22.0f), y), buf, c, side < 0 ? 1.0f : 0.0f);
      }
    }

    // current value box with a pointer towards the scale
    char buf[16];
    std::snprintf(buf, sizeof(buf), fmt, value);
    const float bw = px(96.0f), bh = px(38.0f);
    float inner = x - dir * px(10.0f);
    float outer = inner - dir * bw;
    ImVec2 a(std::min(inner, outer), cy - bh * 0.5f), b(std::max(inner, outer), cy + bh * 0.5f);
    m_dl->AddRectFilled(a, b, IM_COL32(0, 20, 10, 110));
    rect(a, b, box_color);
    line(ImVec2(inner, cy - px(7.0f)), ImVec2(x - dir * px(2.0f), cy), box_color);
    line(ImVec2(inner, cy + px(7.0f)), ImVec2(x - dir * px(2.0f), cy), box_color);
    text(m_fonts.large, ImVec2((a.x + b.x) * 0.5f, cy), buf, box_color, 0.5f);

    text(m_fonts.small, ImVec2((a.x + b.x) * 0.5f, cy - half - px(18.0f)), title, color, 0.5f);
  }

  void speed_tape(const Data& d)
  {
    const float x = m_center.x - std::min(m_size.x * 0.27f, px(470.0f));
    tape(x, d.speed, 10.0f, 5, 100.0f, "SPD  km/h", "%.0f", 1, color);
    char buf[32];
    const float y = m_center.y + px(200.0f) + px(22.0f);
    std::snprintf(buf, sizeof(buf), "IAS %.0f", d.ias);
    text(m_fonts.medium, ImVec2(x - px(58.0f), y), buf, color, 0.5f);
    std::snprintf(buf, sizeof(buf), "M %.2f", d.mach);
    text(m_fonts.small, ImVec2(x - px(58.0f), y + px(24.0f)), buf, color, 0.5f);
  }

  void altitude_tape(const Data& d)
  {
    const float x = m_center.x + std::min(m_size.x * 0.27f, px(470.0f));
    tape(x, d.altitude, 20.0f, 5, 250.0f, "ALT  m", "%.0f", -1, d.altitude < 300.0f ? warning : color);
    char buf[32];
    const float y = m_center.y + px(200.0f) + px(22.0f);
    std::snprintf(buf, sizeof(buf), "VS %+.0f m/s", d.vertical_speed);
    text(m_fonts.medium, ImVec2(x + px(58.0f), y), buf, color, 0.5f);
  }

  void engine_cluster(const Data& d)
  {
    const float x0 = m_center.x - std::min(m_size.x * 0.27f, px(470.0f)) - px(60.0f);
    const float y0 = m_center.y + px(300.0f);
    char buf[32];

    // throttle: vertical bar, afterburner zone (> 80 %) highlighted
    const float bh = px(110.0f), bw = px(14.0f);
    ImVec2 top(x0, y0), bottom(x0 + bw, y0 + bh);
    m_dl->AddRectFilled(top, bottom, IM_COL32(0, 20, 10, 100));
    float fill = std::clamp(d.throttle, 0.0f, 1.0f);
    ImU32 fill_color = d.throttle > 0.8f ? warning : color;
    m_dl->AddRectFilled(ImVec2(x0, y0 + bh * (1.0f - fill)), bottom, with_alpha(fill_color, 0.85f));
    rect(top, bottom, color, 1.5f);
    line(ImVec2(x0 - px(5.0f), y0 + bh * 0.2f), ImVec2(x0 + bw + px(5.0f), y0 + bh * 0.2f), warning, 1.5f);
    std::snprintf(buf, sizeof(buf), "%.0f%%", d.throttle * 100.0f);
    text(m_fonts.medium, ImVec2(x0 + bw * 0.5f, y0 + bh + px(16.0f)), buf, fill_color, 0.5f);
    text(m_fonts.small, ImVec2(x0 + bw * 0.5f, y0 - px(14.0f)), "THR", color, 0.5f);

    // G, AoA, trim
    const float tx = x0 + px(44.0f);
    std::snprintf(buf, sizeof(buf), "G   %.1f", d.g);
    text(m_fonts.large, ImVec2(tx, y0 + px(12.0f)), buf, (d.g > 7.0f || d.g < -2.0f) ? warning : color);
    std::snprintf(buf, sizeof(buf), "AoA %.1f\xC2\xB0", d.aoa);
    text(m_fonts.medium, ImVec2(tx, y0 + px(46.0f)), buf, std::abs(d.aoa) > 20.0f ? warning : color);

    // trim: horizontal scale -1 .. +1 with a marker
    const float sy = y0 + px(84.0f), sw = px(90.0f);
    text(m_fonts.small, ImVec2(tx, sy), "TRIM", color);
    const float sx = tx + px(48.0f);
    line(ImVec2(sx, sy), ImVec2(sx + sw, sy), with_alpha(color, 0.6f), 1.5f);
    line(ImVec2(sx + sw * 0.5f, sy - px(5.0f)), ImVec2(sx + sw * 0.5f, sy + px(5.0f)), with_alpha(color, 0.6f), 1.5f);
    float mx = sx + sw * (0.5f + 0.5f * std::clamp(d.trim, -1.0f, 1.0f));
    m_dl->AddTriangleFilled(ImVec2(mx, sy - px(1.0f)), ImVec2(mx - px(5.0f), sy - px(10.0f)),
                            ImVec2(mx + px(5.0f), sy - px(10.0f)), color);
    std::snprintf(buf, sizeof(buf), "%+.2f", d.trim);
    text(m_fonts.small, ImVec2(sx + sw + px(10.0f), sy), buf, color);
  }

  void corner_info(const Data& d)
  {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "FPS %.0f   %.1f ms", d.fps, d.frame_ms);
    text(m_fonts.small, ImVec2(m_size.x - px(20.0f), px(22.0f)), buf, IM_COL32(200, 230, 210, 190), 1.0f);

    text(m_fonts.small, ImVec2(px(20.0f), px(22.0f)), d.orbit ? "CAM  ORBIT" : "CAM  CHASE",
         IM_COL32(200, 230, 210, 190));
    text(m_fonts.small, ImVec2(px(20.0f), m_size.y - px(20.0f)),
         d.challenge.enabled ? "F1  HELP     F5  FREE FLIGHT     F6  RESTART" : "F1  HELP     F5  RING CHALLENGE",
         IM_COL32(200, 230, 210, 140));

    if (d.paused) text(m_fonts.large, ImVec2(m_center.x, m_center.y - px(120.0f)), "PAUSED", warning, 0.5f);
    if (d.status && d.status_alpha > 0.0f)
      text(m_fonts.medium, ImVec2(m_center.x, m_size.y - px(60.0f)), d.status, with_alpha(color, d.status_alpha), 0.5f);
  }

  // ------------------------------------------------------------------------------------------ ring challenge ------
  void challenge(const Data& d)
  {
    const ChallengeInfo& c = d.challenge;
    char buf[64];

    // panel (top left, under the camera mode)
    const float x = px(20.0f), y = px(64.0f);
    m_dl->AddRectFilled(ImVec2(x - px(8.0f), y - px(14.0f)), ImVec2(x + px(230.0f), y + px(108.0f)),
                        IM_COL32(0, 20, 10, 80), px(4.0f));
    m_dl->AddLine(ImVec2(x - px(8.0f), y - px(14.0f)), ImVec2(x - px(8.0f), y + px(108.0f)), color, px(2.0f));
    text(m_fonts.small, ImVec2(x, y), "RING CHALLENGE", with_alpha(warning, 0.95f));
    std::snprintf(buf, sizeof(buf), "CHECKPOINT  %d / %d", c.collected, c.count);  // rings collected so far
    text(m_fonts.medium, ImVec2(x, y + px(28.0f)), buf, color);
    std::snprintf(buf, sizeof(buf), "SCORE  %d", c.score);
    text(m_fonts.large, ImVec2(x, y + px(60.0f)), buf, color);
    if (!c.complete) {
      if (c.distance >= 1000.0f)
        std::snprintf(buf, sizeof(buf), "NEXT  %.1f km", c.distance / 1000.0f);
      else
        std::snprintf(buf, sizeof(buf), "NEXT  %.0f m", c.distance);
      text(m_fonts.small, ImVec2(x, y + px(92.0f)), buf, with_alpha(color, 0.9f));
      target_indicator(d);
    }

    // boost: label + remaining-time bar, below the boresight
    if (c.boost_level > 0.02f) {
      const float a = std::clamp(c.boost_level * 1.5f, 0.0f, 1.0f);
      const float by = m_center.y + px(168.0f), bw = px(150.0f), bh = px(7.0f);
      text(m_fonts.medium, ImVec2(m_center.x, by), "BOOST ACTIVE", with_alpha(warning, a), 0.5f);
      ImVec2 b0(m_center.x - bw * 0.5f, by + px(18.0f)), b1(m_center.x + bw * 0.5f, by + px(18.0f) + bh);
      m_dl->AddRectFilled(b0, b1, IM_COL32(0, 20, 10, static_cast<int>(110 * a)));
      m_dl->AddRectFilled(b0, ImVec2(b0.x + bw * std::clamp(c.boost_remaining, 0.0f, 1.0f), b1.y),
                          with_alpha(warning, 0.85f * a));
      m_dl->AddRect(b0, b1, with_alpha(color, a), 0.0f, 0, px(1.2f));
    }

    // "+100" pop-up after each ring
    if (c.collect_flash > 0.0f && !c.complete) {
      const float a = std::min(1.0f, c.collect_flash * 2.0f);
      const float rise = (1.0f - c.collect_flash) * px(24.0f);
      std::snprintf(buf, sizeof(buf), "CHECKPOINT %d / %d   +100", c.collected, c.count);
      text(m_fonts.large, ImVec2(m_center.x, m_center.y - px(150.0f) - rise), buf, with_alpha(color, a), 0.5f);
    }

    if (c.complete) completion(c);
  }

  // bracket around the active ring when it is on screen, otherwise an arrow at the edge of a circle pointing to it
  void target_indicator(const Data& d)
  {
    const ChallengeInfo& c = d.challenge;
    const glm::vec4 clip = d.view_projection * glm::vec4(c.target, 1.0f);
    char buf[32];
    if (c.distance >= 1000.0f)
      std::snprintf(buf, sizeof(buf), "%.1f km", c.distance / 1000.0f);
    else
      std::snprintf(buf, sizeof(buf), "%.0f m", c.distance);

    const bool in_front = clip.w > 1.0f;
    const glm::vec2 ndc = in_front ? glm::vec2(clip) / clip.w : glm::vec2(0.0f);
    if (in_front && std::abs(ndc.x) < 0.88f && std::abs(ndc.y) < 0.85f) {
      ImVec2 p((ndc.x * 0.5f + 0.5f) * m_size.x, (0.5f - ndc.y * 0.5f) * m_size.y);
      // on-screen radius of the ring: project a point on its rim (camera-independent "up")
      ImVec2 top;
      float r = px(18.0f);
      if (project(c.target + glm::vec3(0.0f, c.target_radius, 0.0f), top)) r = std::hypot(top.x - p.x, top.y - p.y);
      const float s = std::clamp(r * 1.25f, px(16.0f), px(150.0f)), k = std::max(px(7.0f), s * 0.3f);
      const ImU32 col = with_alpha(color, 0.9f);
      for (int i = 0; i < 4; i++) {
        const float sx = (i & 1) ? 1.0f : -1.0f, sy = (i & 2) ? 1.0f : -1.0f;
        ImVec2 corner(p.x + sx * s, p.y + sy * s);
        line(corner, ImVec2(corner.x - sx * k, corner.y), col, 1.8f);
        line(corner, ImVec2(corner.x, corner.y - sy * k), col, 1.8f);
      }
      text(m_fonts.small, ImVec2(p.x, p.y + s + px(14.0f)), buf, col, 0.5f);
      return;
    }

    // off screen (or behind): direction from the screen centre; behind the camera the projection is mirrored
    glm::vec2 dir(clip.x, -clip.y);
    if (clip.w < 0.0f) dir = -dir;
    if (glm::length(dir) < 1e-4f) dir = glm::vec2(0.0f, 1.0f);
    dir = glm::normalize(dir);
    const float radius = m_size.y * 0.33f;
    ImVec2 p(m_center.x + dir.x * radius, m_center.y + dir.y * radius);
    const ImVec2 n(dir.x, dir.y), t(-dir.y, dir.x);
    const float l = px(20.0f), w = px(12.0f);
    ImVec2 tip(p.x + n.x * l, p.y + n.y * l), a(p.x + t.x * w, p.y + t.y * w), b(p.x - t.x * w, p.y - t.y * w);
    m_dl->AddTriangleFilled(tip, a, b, with_alpha(warning, 0.85f));
    line(tip, a, color, 1.5f);
    line(tip, b, color, 1.5f);
    line(a, b, color, 1.5f);
    text(m_fonts.small, ImVec2(p.x - n.x * px(22.0f), p.y - n.y * px(22.0f)), buf, color, 0.5f);
  }

  void completion(const ChallengeInfo& c)
  {
    const float a = glm::smoothstep(0.0f, 0.6f, c.complete_seconds);
    const float w = px(560.0f), h = px(190.0f), cy = m_center.y - px(150.0f);
    ImVec2 p0(m_center.x - w * 0.5f, cy - h * 0.5f), p1(m_center.x + w * 0.5f, cy + h * 0.5f);
    m_dl->AddRectFilled(p0, p1, IM_COL32(5, 15, 12, static_cast<int>(185 * a)), px(6.0f));
    m_dl->AddRect(p0, p1, with_alpha(warning, a), px(6.0f), 0, px(1.8f));
    m_dl->AddLine(ImVec2(p0.x + px(30.0f), cy - px(32.0f)), ImVec2(p1.x - px(30.0f), cy - px(32.0f)),
                  with_alpha(color, 0.5f * a), px(1.2f));
    text(m_fonts.large, ImVec2(m_center.x, cy - px(58.0f)), "FLIGHT CHALLENGE COMPLETE", with_alpha(warning, a), 0.5f);
    char buf[96];
    const int seconds = static_cast<int>(c.course_seconds + 0.5f);
    std::snprintf(buf, sizeof(buf), "SCORE  %d          RINGS  %d / %d          TIME  %d:%02d", c.score, c.collected,
                  c.count, seconds / 60, seconds % 60);
    text(m_fonts.medium, ImVec2(m_center.x, cy), buf, with_alpha(color, a), 0.5f);
    text(m_fonts.small, ImVec2(m_center.x, cy + px(52.0f)), "F6  FLY AGAIN          F5  FREE FLIGHT",
         with_alpha(IM_COL32(235, 245, 240, 255), a), 0.5f);
  }

  void help()
  {
    static const char* lines[][2] = {
        {"W / S  (Up / Down)", "Pitch"},
        {"A / D  (Left / Right)", "Roll"},
        {"Q / E", "Yaw"},
        {"J / K", "Throttle - / +"},
        {"N / M", "Trim - / +"},
        {"P", "Pause"},
        {"O", "Toggle orbit camera"},
        {"Mouse / wheel", "Orbit / zoom"},
        {"I", "Wireframe terrain"},
        {"F11  /  Alt+Enter", "Fullscreen"},
        {"H", "Toggle HUD"},
        {"C", "Cycle cloud cover"},
        {"[  /  ]", "Sun lower / higher"},
        {"F12", "Screenshot"},
        {"F2", "Music mute / unmute"},
        {"F3  /  F4", "Music volume - / +"},
        {"F5", "Free Flight / Ring Challenge"},
        {"F6", "Restart Ring Challenge"},
        {"Esc", "Quit"},
    };
    const int n = sizeof(lines) / sizeof(lines[0]);
    const float lh = px(26.0f), w = px(470.0f), h = lh * n + px(70.0f);
    ImVec2 a(m_center.x - w * 0.5f, m_center.y - h * 0.5f), b(m_center.x + w * 0.5f, m_center.y + h * 0.5f);
    m_dl->AddRectFilled(a, b, IM_COL32(5, 15, 12, 200), px(6.0f));
    m_dl->AddRect(a, b, color, px(6.0f), 0, px(1.5f));
    text(m_fonts.medium, ImVec2(m_center.x, a.y + px(26.0f)), "CONTROLS", color, 0.5f);
    for (int i = 0; i < n; i++) {
      float y = a.y + px(60.0f) + i * lh;
      text(m_fonts.small, ImVec2(a.x + px(28.0f), y), lines[i][0], IM_COL32(235, 245, 240, 255));
      text(m_fonts.small, ImVec2(b.x - px(28.0f), y), lines[i][1], color, 1.0f);
    }
  }
};

}  // namespace hud
