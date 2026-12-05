#pragma once
// ---------------------------------------------------------------------------------------------------------------------
// aircraft.h - visual-only helpers for the player aircraft
//
//  AircraftMesh : draws the airframe opaque and the canopy glass in a second, alpha blended draw call (the canopy
//                 triangles are stored last in the vertex buffer by gfx::load_obj_with_material_ids).
//  ExhaustPlume : additive HDR engine flame / nozzle glow, sized by the throttle. `boost` (Ring Challenge speed
//                 boost, 0 in Free Flight) lengthens the flame and lights the afterburner.
//
// Neither class touches the flight model: they only read the aircraft transform and throttle.
// ---------------------------------------------------------------------------------------------------------------------

#include <algorithm>
#include <cmath>
#include <vector>

#include "gfx.h"

class AircraftMesh : public gfx::Mesh
{
 public:
  AircraftMesh(const std::vector<float>& vertices, std::shared_ptr<gfx::Material> material)
      : gfx::Mesh(std::make_shared<gfx::Geometry>(vertices, gfx::Geometry::POS_NORM_UV_MAT), material)
  {
    const int stride = 9;
    m_vertex_count = static_cast<int>(vertices.size()) / stride;
    m_opaque_count = m_vertex_count;
    for (int i = 0; i < m_vertex_count; i++) {
      if (static_cast<int>(vertices[i * stride + 8] + 0.5f) == gfx::MAT_CANOPY) {
        m_opaque_count = i;
        break;
      }
    }
  }

  void draw_self(gfx::RenderContext& context) override
  {
    prepare(context);
    m_geometry->bind();

    // the canopy does not cast a shadow: sunlight reaches the cockpit
    glDrawArrays(GL_TRIANGLES, 0, m_opaque_count);

    if (!context.is_shadow_pass && m_opaque_count < m_vertex_count) {
      glEnable(GL_BLEND);
      glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);  // premultiplied alpha
      glDepthMask(GL_FALSE);
      glEnable(GL_CULL_FACE);
      glCullFace(GL_BACK);
      glDrawArrays(GL_TRIANGLES, m_opaque_count, m_vertex_count - m_opaque_count);
      glDisable(GL_CULL_FACE);
      glDepthMask(GL_TRUE);
    }
    m_geometry->unbind();
  }

 private:
  int m_vertex_count = 0, m_opaque_count = 0;
};

class ExhaustPlume : public gfx::Object3D
{
 public:
  float throttle = 0.0f;
  float boost = 0.0f;  // 0..1, Ring Challenge boost level (0 = unchanged exhaust)
  float nozzle_radius = 0.46f;

  ExhaustPlume() : m_shader("shaders/exhaust")
  {
    // unit cylinder: x = [0, 1] along the plume, yz = unit circle, plus a disk (a_Part = 1) for the nozzle
    const int segments = 32, rings = 24;
    std::vector<float> v;
    auto push = [&](float x, float a, float r, float part) {
      v.insert(v.end(), {x, std::cos(a) * r, std::sin(a) * r, part});
    };
    for (int i = 0; i < rings; i++) {
      float x0 = static_cast<float>(i) / rings, x1 = static_cast<float>(i + 1) / rings;
      for (int j = 0; j < segments; j++) {
        float a0 = 2.0f * gfx::PI * j / segments, a1 = 2.0f * gfx::PI * (j + 1) / segments;
        push(x0, a0, 1, 0), push(x1, a0, 1, 0), push(x1, a1, 1, 0);
        push(x0, a0, 1, 0), push(x1, a1, 1, 0), push(x0, a1, 1, 0);
      }
    }
    for (int j = 0; j < segments; j++) {
      float a0 = 2.0f * gfx::PI * j / segments, a1 = 2.0f * gfx::PI * (j + 1) / segments;
      push(0, 0, 0, 1), push(0, a0, 1, 1), push(0, a1, 1, 1);
    }
    m_vertex_count = static_cast<int>(v.size() / 4);

    m_vao.bind();
    m_vbo.buffer(v);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(1, 1, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void*)(3 * sizeof(float)));
    glEnableVertexAttribArray(1);
    m_vao.unbind();
  }

  // 0 below ~80 % throttle, rising to 1 at full throttle ("afterburner"); the boost lights it as well
  float afterburner() const { return std::max(glm::smoothstep(0.8f, 1.0f, throttle), boost); }
  // flame intensity input: the throttle, raised while boosting
  float intensity() const { return std::max(throttle, boost); }
  // plume length (m)
  float length() const { return 1.5f + intensity() * 3.0f + afterburner() * 6.0f + boost * 4.0f; }

  void draw_self(gfx::RenderContext& context) override
  {
    if (context.is_shadow_pass || intensity() <= 0.001f) return;

    m_shader.bind();
    m_shader.uniform("u_Model", transform);
    m_shader.uniform("u_View", context.camera->get_view_matrix());
    m_shader.uniform("u_Projection", context.camera->get_projection_matrix());
    m_shader.uniform("u_CameraPos", context.camera->get_world_position());
    m_shader.uniform("u_Length", length());
    m_shader.uniform("u_Radius", nozzle_radius);
    m_shader.uniform("u_Throttle", intensity());
    m_shader.uniform("u_Afterburner", afterburner());
    m_shader.uniform("u_Time", context.environment ? context.environment->time : 0.0f);

    // additive, depth tested but not depth writing
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);
    glDepthMask(GL_FALSE);
    m_vao.bind();
    glDrawArrays(GL_TRIANGLES, 0, m_vertex_count);
    m_vao.unbind();
    glDepthMask(GL_TRUE);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
  }

 private:
  gfx::gl::Shader m_shader;
  gfx::gl::VertexArrayObject m_vao;
  gfx::gl::VertexBuffer m_vbo;
  int m_vertex_count = 0;
};
