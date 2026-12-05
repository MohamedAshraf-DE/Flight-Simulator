#pragma once
// ---------------------------------------------------------------------------------------------------------------------
// ring_renderer.h - procedural "energy portal" checkpoint rings for the Ring Challenge
//
// One hero ring design, built once in "ring units" (opening radius ~0.82, frame outer edge ~1.13) and placed per
// checkpoint with M = T(center) * R(ring basis) * S(80 m) (see challenge::Ring::model). Layers, back to front:
//
//   1. solid pass (shaders/ring.*, opaque, depth written, lit by the same sun / sky / haze as the rest of the scene)
//      * segmented mechanical frame: 24 dark gun-metal blocks with outer teeth and glowing amber seams between them
//      * mint triangle markers and small mint indicator lights on the frame (active ring only)
//      * the energy core: a real torus (major radius 0.86) plus a thin white-hot inner torus line, emissive HDR
//   2. portal pass (shaders/ring_portal.*, premultiplied alpha, back to front): a flat disc with an animated spiral +
//   concentric energy bands
//      that fades towards the centre (clear fly-through opening) and a soft halo that complements the bloom
//   3. sparks (shaders/ring_sparks.*, additive points): stateless particles orbiting the active ring, and a burst
//      when a ring is collected
//
// Upcoming rings are drawn with a low energy level (dim core, no portal interior, no markers or sparks).
// The frame slowly rotates about the ring normal; collected rings expand, flash and dissolve (screen-door fade).
// Cost: ~34k vertices per ring, 3-4 draw calls per visible ring.
// ---------------------------------------------------------------------------------------------------------------------

#include <algorithm>
#include <cmath>
#include <vector>

#include "gfx.h"
#include "ring_challenge.h"

class RingRenderer : public gfx::Object3D
{
 public:
  // vertex parts (attribute a_Part), see shaders/ring.frag
  enum Part { FRAME = 0, SEAM_LIGHT = 1, MARKER = 2, CORE = 3, CORE_HOT = 4, MINT_LIGHT = 5, CORE_THIN = 6 };

  static constexpr int SPARKS = 180;

  const challenge::Challenge* challenge = nullptr;

  RingRenderer() : m_solid("shaders/ring"), m_portal("shaders/ring_portal"), m_sparks("shaders/ring_sparks")
  {
    build_solid();
    build_portal();
    build_sparks();
  }

  void draw_self(gfx::RenderContext& context) override
  {
    if (context.is_shadow_pass || !challenge || !challenge->enabled() || challenge->rings.empty()) return;
    const auto& ch = *challenge;
    const float time = ch.time;

    struct Item {
      int index;
      float energy, collect;
    };
    std::vector<Item> items;
    for (int i = 0; i < ch.count(); i++) {
      const float c = ch.collect_progress(i);
      if (ch.collected_at[i] >= 0.0f) {
        if (c >= 0.0f) items.push_back({i, 1.0f, c});
        continue;
      }
      const int ahead = i - ch.active;
      items.push_back({i, ahead == 0 ? 1.0f : (ahead == 1 ? 0.4f : 0.2f), 0.0f});
    }
    if (items.empty()) return;

    const glm::mat4 view = context.camera->get_view_matrix(), projection = context.camera->get_projection_matrix();
    const glm::vec3 camera_pos = context.camera->get_world_position();
    auto model_for = [&](const Item& it, bool spin) {
      const auto& ring = ch.rings[it.index];
      const float c = it.collect;
      const float grow = 1.0f + 0.32f * (1.0f - (1.0f - c) * (1.0f - c));  // ease-out expansion when collected
      const float breathe = it.energy >= 1.0f && c == 0.0f ? 1.0f + 0.006f * std::sin(time * 2.4f) : 1.0f;
      return ring.model(grow * breathe, spin ? time * 0.12f + it.index * 0.7f : 0.0f);
    };

    // ---- 1. solid frame + core (opaque) ----
    m_solid.bind();
    if (context.environment) context.environment->apply(m_solid);
    m_solid.uniform("u_View", view);
    m_solid.uniform("u_Projection", projection);
    m_solid.uniform("u_CameraPos", camera_pos);
    m_solid.uniform("u_RingTime", time);
    m_solid_vao.bind();
    for (const auto& it : items) {
      m_solid.uniform("u_Energy", it.energy);
      m_solid.uniform("u_Collect", it.collect);
      m_solid.uniform("u_Phase", it.index * 1.37f);
      m_solid.uniform("u_Model", model_for(it, true));
      glDrawArrays(GL_TRIANGLES, 0, m_frame_count);
      if (it.energy >= 1.0f) glDrawArrays(GL_TRIANGLES, m_frame_count, m_marker_count);
      m_solid.uniform("u_Model", model_for(it, false));
      glDrawArrays(GL_TRIANGLES, m_frame_count + m_marker_count, m_core_count);
    }
    m_solid_vao.unbind();

    // ---- 2. energy portals: premultiplied alpha, back to front (depth tested, not written, both sides) ----
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    std::vector<Item> sorted = items;
    std::sort(sorted.begin(), sorted.end(), [&](const Item& a, const Item& b) {
      return glm::length(ch.rings[a.index].center - camera_pos) > glm::length(ch.rings[b.index].center - camera_pos);
    });

    m_portal.bind();
    if (context.environment) context.environment->apply(m_portal);
    m_portal.uniform("u_View", view);
    m_portal.uniform("u_Projection", projection);
    m_portal.uniform("u_CameraPos", camera_pos);
    m_portal.uniform("u_RingTime", time);
    m_portal_vao.bind();
    for (const auto& it : sorted) {
      const auto& ring = ch.rings[it.index];
      m_portal.uniform("u_Energy", it.energy);
      m_portal.uniform("u_Collect", it.collect);
      m_portal.uniform("u_Phase", it.index * 1.37f);
      m_portal.uniform("u_CameraDistance", glm::length(camera_pos - ring.center) / ring.scale);
      m_portal.uniform("u_Model", model_for(it, false));
      glDrawArrays(GL_TRIANGLES, 0, m_portal_count);
    }
    m_portal_vao.unbind();

    // ---- 3. sparks: additive points ----
    glBlendFunc(GL_ONE, GL_ONE);
    GLint viewport[4];
    glGetIntegerv(GL_VIEWPORT, viewport);
    glEnable(GL_PROGRAM_POINT_SIZE);
    m_sparks.bind();
    if (context.environment) context.environment->apply(m_sparks);
    m_sparks.uniform("u_View", view);
    m_sparks.uniform("u_Projection", projection);
    m_sparks.uniform("u_CameraPos", camera_pos);
    m_sparks.uniform("u_RingTime", time);
    m_spark_vao.bind();
    for (const auto& it : items) {
      if (it.energy < 1.0f) continue;  // active ring and collect bursts only
      const auto& ring = ch.rings[it.index];
      // point size in pixels = world size * (viewport height / 2) * P[1][1] / w_clip
      m_sparks.uniform("u_PointScale", 0.9f * ring.scale / 80.0f * viewport[3] * 0.5f * projection[1][1]);
      m_sparks.uniform("u_Collect", it.collect);
      m_sparks.uniform("u_Phase", it.index * 1.37f);
      m_sparks.uniform("u_Model", model_for(it, false));
      glDrawArrays(GL_POINTS, 0, SPARKS);
    }
    m_spark_vao.unbind();
    glDisable(GL_PROGRAM_POINT_SIZE);

    glDepthMask(GL_TRUE);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
  }

 private:
  gfx::gl::Shader m_solid, m_portal, m_sparks;
  gfx::gl::VertexArrayObject m_solid_vao, m_portal_vao, m_spark_vao;
  gfx::gl::VertexBuffer m_solid_vbo, m_portal_vbo, m_spark_vbo;
  int m_frame_count = 0, m_marker_count = 0, m_core_count = 0, m_portal_count = 0;

  // ------------------------------------------------------------------------------------------ geometry ------------
  // vertex: position (3), normal (3), part (1), parameter (1: angle around the ring for the animated parts)
  struct Builder {
    std::vector<float> v;
    void vertex(glm::vec3 p, glm::vec3 n, float part, float param)
    {
      v.insert(v.end(), {p.x, p.y, p.z, n.x, n.y, n.z, part, param});
    }
    void tri(glm::vec3 a, glm::vec3 b, glm::vec3 c, glm::vec3 n, float part, float param)
    {
      vertex(a, n, part, param), vertex(b, n, part, param), vertex(c, n, part, param);
    }
    void quad(glm::vec3 a, glm::vec3 b, glm::vec3 c, glm::vec3 d, glm::vec3 n, float part, float param)
    {
      tri(a, b, c, n, part, param), tri(a, c, d, n, part, param);
    }
    int count() const { return static_cast<int>(v.size() / 8); }
  };

  static glm::vec3 polar(float r, float a, float z) { return {r * std::cos(a), r * std::sin(a), z}; }
  static glm::vec3 radial(float a) { return {std::cos(a), std::sin(a), 0.0f}; }

  // curved block between angles a0..a1, radii r0..r1, depth -h..h (flat shaded faces)
  static void arc_block(Builder& b, float a0, float a1, float r0, float r1, float h, float part, int steps = 4)
  {
    const float param = 0.5f * (a0 + a1);
    for (int s = 0; s < steps; s++) {
      const float t0 = a0 + (a1 - a0) * s / steps, t1 = a0 + (a1 - a0) * (s + 1) / steps;
      // front / back
      b.quad(polar(r0, t0, h), polar(r1, t0, h), polar(r1, t1, h), polar(r0, t1, h), {0, 0, 1}, part, param);
      b.quad(polar(r0, t1, -h), polar(r1, t1, -h), polar(r1, t0, -h), polar(r0, t0, -h), {0, 0, -1}, part, param);
      // outer / inner (smooth along the arc)
      const glm::vec3 n0 = radial(t0), n1 = radial(t1);
      b.vertex(polar(r1, t0, -h), n0, part, param), b.vertex(polar(r1, t1, -h), n1, part, param),
          b.vertex(polar(r1, t1, h), n1, part, param);
      b.vertex(polar(r1, t0, -h), n0, part, param), b.vertex(polar(r1, t1, h), n1, part, param),
          b.vertex(polar(r1, t0, h), n0, part, param);
      b.vertex(polar(r0, t0, h), -n0, part, param), b.vertex(polar(r0, t1, h), -n1, part, param),
          b.vertex(polar(r0, t1, -h), -n1, part, param);
      b.vertex(polar(r0, t0, h), -n0, part, param), b.vertex(polar(r0, t1, -h), -n1, part, param),
          b.vertex(polar(r0, t0, -h), -n0, part, param);
    }
    // end caps
    const glm::vec3 c0(-std::sin(a0), std::cos(a0), 0.0f), c1(-std::sin(a1), std::cos(a1), 0.0f);
    b.quad(polar(r0, a0, -h), polar(r1, a0, -h), polar(r1, a0, h), polar(r0, a0, h), -c0, part, param);
    b.quad(polar(r0, a1, h), polar(r1, a1, h), polar(r1, a1, -h), polar(r0, a1, -h), c1, part, param);
  }

  // triangular prism lying on the frame face: tip at radius r_tip, base at r_base, between z0 and z1
  static void marker(Builder& b, float a, float r_tip, float r_base, float half_width, float z0, float z1)
  {
    const glm::vec3 dir = radial(a), side(-std::sin(a), std::cos(a), 0.0f);
    const glm::vec3 tip = dir * r_tip, l = dir * r_base - side * half_width, r = dir * r_base + side * half_width;
    const glm::vec3 dz0(0, 0, z0), dz1(0, 0, z1);
    const float s = z1 > z0 ? 1.0f : -1.0f;
    const float part = MARKER;
    if (s > 0)
      b.tri(tip + dz1, l + dz1, r + dz1, {0, 0, 1}, part, a);
    else
      b.tri(tip + dz1, r + dz1, l + dz1, {0, 0, -1}, part, a);
    auto wall = [&](glm::vec3 p, glm::vec3 q) {
      glm::vec3 n = glm::normalize(glm::cross(q - p, glm::vec3(0, 0, 1))) * s;
      b.quad(p + dz0, q + dz0, q + dz1, p + dz1, n, part, a);
    };
    wall(tip, l), wall(l, r), wall(r, tip);
  }

  static void torus(Builder& b, float R, float r, int major, int minor, float part)
  {
    auto p = [&](int i, int j, glm::vec3& pos, glm::vec3& n) {
      const float t = 2.0f * gfx::PI * i / major, f = 2.0f * gfx::PI * j / minor;
      n = glm::vec3(std::cos(t) * std::cos(f), std::sin(t) * std::cos(f), std::sin(f));
      pos = glm::vec3(std::cos(t) * (R + r * std::cos(f)), std::sin(t) * (R + r * std::cos(f)), r * std::sin(f));
    };
    for (int i = 0; i < major; i++)
      for (int j = 0; j < minor; j++) {
        glm::vec3 p00, p10, p11, p01, n00, n10, n11, n01;
        p(i, j, p00, n00), p(i + 1, j, p10, n10), p(i + 1, j + 1, p11, n11), p(i, j + 1, p01, n01);
        const float a0 = 2.0f * gfx::PI * i / major, a1 = 2.0f * gfx::PI * (i + 1) / major;
        b.vertex(p00, n00, part, a0), b.vertex(p10, n10, part, a1), b.vertex(p11, n11, part, a1);
        b.vertex(p00, n00, part, a0), b.vertex(p11, n11, part, a1), b.vertex(p01, n01, part, a0);
      }
  }

  void build_solid()
  {
    Builder b;
    const int segments = 24;
    const float step = 2.0f * gfx::PI / segments, gap = glm::radians(1.6f);
    for (int i = 0; i < segments; i++) {
      const float a0 = i * step + gap, a1 = (i + 1) * step - gap, mid = (i + 0.5f) * step;
      arc_block(b, a0, a1, 0.93f, 1.06f, 0.07f, FRAME);                                                // main block
      arc_block(b, a0 + glm::radians(1.2f), a1 - glm::radians(1.2f), 0.905f, 0.93f, 0.05f, FRAME, 3);  // inner lip
      if (i % 2 == 0) arc_block(b, mid - glm::radians(3.0f), mid + glm::radians(3.0f), 1.06f, 1.13f, 0.045f, FRAME, 2);
      arc_block(b, i * step - glm::radians(0.9f), i * step + glm::radians(0.9f), 0.95f, 1.04f, 0.035f, SEAM_LIGHT, 1);
    }
    m_frame_count = b.count();

    // mint accents (drawn for the active ring only)
    for (int k = 0; k < 8; k++) {
      const float a = (1.5f + 3.0f * k) * step;  // centres of segments 1, 4, 7, ...
      marker(b, a, 0.975f, 1.12f, 0.055f, 0.068f, 0.092f);
      marker(b, a, 0.975f, 1.12f, 0.055f, -0.068f, -0.092f);
    }
    for (int k = 0; k < 8; k++) {
      const float mid = (3.0f * k) * step + 0.5f * step;
      arc_block(b, mid - glm::radians(1.0f), mid + glm::radians(1.0f), 0.94f, 0.955f, 0.085f, MINT_LIGHT, 1);
    }
    m_marker_count = b.count() - m_frame_count;

    // energy core: a real torus + a thin white-hot line on its inner side + a thin outer energy line
    torus(b, 0.86f, 0.028f, 160, 12, CORE);
    torus(b, 0.833f, 0.008f, 160, 6, CORE_HOT);
    torus(b, 0.895f, 0.006f, 160, 6, CORE_THIN);
    m_core_count = b.count() - m_frame_count - m_marker_count;

    m_solid_vao.bind();
    m_solid_vbo.buffer(b.v);
    const GLsizei stride = 8 * sizeof(float);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, stride, (void*)0);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, stride, (void*)(3 * sizeof(float)));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(2, 1, GL_FLOAT, GL_FALSE, stride, (void*)(6 * sizeof(float)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(3, 1, GL_FLOAT, GL_FALSE, stride, (void*)(7 * sizeof(float)));
    glEnableVertexAttribArray(3);
    m_solid_vao.unbind();
  }

  // flat polar grid r = 0 .. 1.32 in the ring plane (local xy)
  void build_portal()
  {
    std::vector<float> v;
    const int sectors = 128, rings = 40;
    const float r_max = 1.32f;
    for (int i = 0; i < sectors; i++)
      for (int j = 0; j < rings; j++) {
        const float a0 = 2.0f * gfx::PI * i / sectors, a1 = 2.0f * gfx::PI * (i + 1) / sectors;
        const float r0 = r_max * j / rings, r1 = r_max * (j + 1) / rings;
        auto push = [&](float r, float a) { v.insert(v.end(), {r * std::cos(a), r * std::sin(a)}); };
        push(r0, a0), push(r1, a0), push(r1, a1);
        push(r0, a0), push(r1, a1), push(r0, a1);
      }
    m_portal_count = static_cast<int>(v.size() / 2);
    m_portal_vao.bind();
    m_portal_vbo.buffer(v);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(0);
    m_portal_vao.unbind();
  }

  void build_sparks()
  {
    std::vector<float> v(SPARKS);
    for (int i = 0; i < SPARKS; i++) v[i] = static_cast<float>(i);
    m_spark_vao.bind();
    m_spark_vbo.buffer(v);
    glVertexAttribPointer(0, 1, GL_FLOAT, GL_FALSE, sizeof(float), (void*)0);
    glEnableVertexAttribArray(0);
    m_spark_vao.unbind();
  }
};
