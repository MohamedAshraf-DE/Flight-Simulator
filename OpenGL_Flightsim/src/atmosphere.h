#pragma once
// ---------------------------------------------------------------------------------------------------------------------
// atmosphere.h - procedural sky, sun and clouds
//
//  * Sky: physically based single scattering (Rayleigh + Mie) evaluated in shaders/sky_lut.frag and stored in a small
//    HDR cube map. It is re-rendered only when the sun moves or the camera altitude changes noticeably.
//  * The same cube map is the source of the horizon haze colour (aerial perspective), the ambient sky light and the
//    reflections on the aircraft and the lakes, which ties all objects to the same atmosphere.
//  * Sun colour = sun intensity * transmittance through the atmosphere (computed on the CPU with the same constants),
//    so a low sun automatically becomes warmer.
//  * A tileable 4-channel noise texture drives the cloud layer, cloud shadows and the procedural terrain detail.
// ---------------------------------------------------------------------------------------------------------------------

#include <algorithm>
#include <cmath>
#include <random>

#include "gfx.h"

namespace atmosphere
{

constexpr float R_PLANET = 6371e3f;
constexpr float R_ATMOS = 6471e3f;
constexpr float H_R = 8000.0f;
constexpr float H_M = 1200.0f;
constexpr float BETA_M = 21e-6f;
const glm::vec3 BETA_R = {5.8e-6f, 13.5e-6f, 33.1e-6f};
constexpr float SUN_INTENSITY = 20.0f;

// sun direction from elevation / azimuth (degrees). azimuth 0 = north (-z), 90 = east (+x)
inline glm::vec3 sun_direction(float elevation_deg, float azimuth_deg)
{
  float e = glm::radians(elevation_deg), a = glm::radians(azimuth_deg);
  return glm::normalize(glm::vec3(std::cos(e) * std::sin(a), std::sin(e), -std::cos(e) * std::cos(a)));
}

// transmittance of sunlight from the top of the atmosphere down to `altitude` (same model as sky_lut.frag)
inline glm::vec3 sun_transmittance(float altitude, const glm::vec3& sun_dir)
{
  glm::vec3 p(0.0f, R_PLANET + std::max(altitude, 0.0f), 0.0f);
  float b = glm::dot(p, sun_dir);
  float c = glm::dot(p, p) - R_ATMOS * R_ATMOS;
  float t = -b + std::sqrt(std::max(b * b - c, 0.0f));
  const int steps = 64;
  float ds = t / steps, od_r = 0.0f, od_m = 0.0f;
  for (int i = 0; i < steps; i++) {
    float h = glm::length(p + sun_dir * (ds * (i + 0.5f))) - R_PLANET;
    od_r += std::exp(-h / H_R) * ds;
    od_m += std::exp(-h / H_M) * ds;
  }
  glm::vec3 tau = BETA_R * od_r + glm::vec3(BETA_M * 1.1f * od_m);
  return glm::exp(-tau);
}

// --------------------------------------------------------------------------------------- tileable noise texture ------

class TileableNoise
{
 public:
  explicit TileableNoise(int period, uint32_t seed) : m_period(period)
  {
    std::mt19937 rng(seed);
    std::uniform_real_distribution<float> angle(0.0f, 2.0f * gfx::PI);
    m_gradients.resize(period * period);
    for (auto& g : m_gradients) {
      float a = angle(rng);
      g = {std::cos(a), std::sin(a)};
    }
  }

  // gradient (Perlin) noise in [-1, 1]ish, periodic with `period` in both axes
  float sample(float x, float y) const
  {
    int x0 = static_cast<int>(std::floor(x)), y0 = static_cast<int>(std::floor(y));
    float fx = x - x0, fy = y - y0;
    auto grad = [&](int ix, int iy, float dx, float dy) {
      const auto& g = m_gradients[wrap(iy) * m_period + wrap(ix)];
      return g.x * dx + g.y * dy;
    };
    auto fade = [](float t) { return t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f); };
    float n00 = grad(x0, y0, fx, fy), n10 = grad(x0 + 1, y0, fx - 1, fy);
    float n01 = grad(x0, y0 + 1, fx, fy - 1), n11 = grad(x0 + 1, y0 + 1, fx - 1, fy - 1);
    float u = fade(fx), v = fade(fy);
    return glm::mix(glm::mix(n00, n10, u), glm::mix(n01, n11, u), v);
  }

 private:
  int m_period;
  std::vector<glm::vec2> m_gradients;
  int wrap(int i) const { return ((i % m_period) + m_period) % m_period; }
};

// RGBA8 texture, each channel an independent seamlessly tiling fBm with a different base frequency
inline GLuint make_noise_texture(int size = 256)
{
  const int base_periods[4] = {4, 5, 7, 9};
  const int octaves = 5;
  std::vector<float> values(size * size * 4);

  for (int c = 0; c < 4; c++) {
    std::vector<TileableNoise> layers;
    for (int o = 0; o < octaves; o++) layers.emplace_back(base_periods[c] << o, 1337u + c * 101u + o * 7u);

    double sum = 0.0, sum2 = 0.0;
    for (int y = 0; y < size; y++) {
      for (int x = 0; x < size; x++) {
        float value = 0.0f, amplitude = 0.5f;
        for (int o = 0; o < octaves; o++) {
          float period = static_cast<float>(base_periods[c] << o);
          value += amplitude * layers[o].sample(x * period / size, y * period / size);
          amplitude *= 0.5f;
        }
        values[(y * size + x) * 4 + c] = value;
        sum += value;
        sum2 += value * value;
      }
    }
    // normalize: mean 0.5, +-3 sigma covers [0, 1]
    float mean = static_cast<float>(sum / (size * size));
    float sigma = static_cast<float>(std::sqrt(std::max(sum2 / (size * size) - mean * mean, 1e-8)));
    for (int i = 0; i < size * size; i++) {
      float& v = values[i * 4 + c];
      v = glm::clamp(0.5f + (v - mean) / (6.0f * sigma), 0.0f, 1.0f);
    }
  }

  std::vector<uint8_t> bytes(values.size());
  for (size_t i = 0; i < values.size(); i++) bytes[i] = static_cast<uint8_t>(values[i] * 255.0f + 0.5f);

  GLuint id;
  glGenTextures(1, &id);
  glBindTexture(GL_TEXTURE_2D, id);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, size, size, 0, GL_RGBA, GL_UNSIGNED_BYTE, bytes.data());
  glGenerateMipmap(GL_TEXTURE_2D);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  if (gfx::gl::max_anisotropy() > 1.0f)
    glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, gfx::gl::max_anisotropy());
  return id;
}

// ------------------------------------------------------------------------------------------------- sky -------------

class Sky : public gfx::Object3D
{
 public:
  static constexpr int CUBEMAP_SIZE = 128;

  Sky() : m_lut_shader("shaders/sky_lut"), m_sky_shader("shaders/sky")
  {
    glGenVertexArrays(1, &m_vao);

    m_mips = static_cast<int>(std::log2(CUBEMAP_SIZE)) + 1;
    glGenTextures(1, &m_cubemap);
    glBindTexture(GL_TEXTURE_CUBE_MAP, m_cubemap);
    glTexStorage2D(GL_TEXTURE_CUBE_MAP, m_mips, GL_RGBA16F, CUBEMAP_SIZE, CUBEMAP_SIZE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
    glEnable(GL_TEXTURE_CUBE_MAP_SEAMLESS);  // filter across cube faces (smooth blurred mips)

    glGenFramebuffers(1, &m_fbo);
    m_noise = make_noise_texture(256);
  }

  ~Sky()
  {
    glDeleteTextures(1, &m_cubemap);
    glDeleteTextures(1, &m_noise);
    glDeleteFramebuffers(1, &m_fbo);
    glDeleteVertexArrays(1, &m_vao);
  }

  // Updates the shared environment for the current sun direction and camera position.
  // The (comparatively expensive) atmosphere cube map is only re-rendered when something changed noticeably.
  void update(const glm::vec3& camera_position, gfx::Environment& env)
  {
    const float altitude = std::max(camera_position.y, 0.0f);
    const bool sun_moved = glm::dot(env.sun_direction, m_lut_sun) < 0.99999f;
    if (sun_moved || std::abs(altitude - m_lut_altitude) > 250.0f || !m_valid) {
      render_lut(altitude, env.sun_direction);
      m_lut_altitude = altitude;
      m_lut_sun = env.sun_direction;
      m_valid = true;

      env.sky_ambient = read_average_sky();
      // sun light as seen at the camera (a bit lower, so that the terrain gets the same colour as the aircraft)
      env.sun_color = SUN_INTENSITY * sun_transmittance(std::min(altitude, 3000.0f) * 0.5f, env.sun_direction);
      // radiance of the lit ground (average albedo of the terrain texture, roughly)
      const glm::vec3 ground_albedo(0.09f, 0.10f, 0.07f);
      env.ground_ambient = ground_albedo / gfx::PI *
                           (env.sun_color * std::max(env.sun_direction.y, 0.0f) + env.sky_ambient * gfx::PI);
    }

    env.sky_cubemap = m_cubemap;
    env.sky_cubemap_mips = static_cast<float>(m_mips - 1);
    env.noise_texture = m_noise;
  }

  void draw_self(gfx::RenderContext& context) override
  {
    if (context.is_shadow_pass) return;

    auto camera = context.camera;
    glm::mat4 view = glm::mat4(glm::mat3(camera->get_view_matrix()));  // rotation only
    glm::mat4 inv = glm::inverse(camera->get_projection_matrix() * view);

    m_sky_shader.bind();
    if (context.environment) context.environment->apply(m_sky_shader);
    m_sky_shader.uniform("u_InvViewProjection", inv);
    m_sky_shader.uniform("u_CameraPos", camera->get_world_position());

    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glBindVertexArray(m_vao);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindVertexArray(0);
    glDepthMask(GL_TRUE);
    glEnable(GL_DEPTH_TEST);
  }

  GLuint cubemap() const { return m_cubemap; }

 private:
  gfx::gl::Shader m_lut_shader, m_sky_shader;
  GLuint m_cubemap = 0, m_fbo = 0, m_vao = 0, m_noise = 0;
  int m_mips = 1;
  bool m_valid = false;
  float m_lut_altitude = -1e9f;
  glm::vec3 m_lut_sun{0.0f};

  void render_lut(float altitude, const glm::vec3& sun_dir)
  {
    GLint previous_fbo, viewport[4];
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &previous_fbo);
    glGetIntegerv(GL_VIEWPORT, viewport);
    GLboolean blend = glIsEnabled(GL_BLEND), depth = glIsEnabled(GL_DEPTH_TEST);

    glBindFramebuffer(GL_FRAMEBUFFER, m_fbo);
    glViewport(0, 0, CUBEMAP_SIZE, CUBEMAP_SIZE);
    glDisable(GL_BLEND);
    glDisable(GL_DEPTH_TEST);

    m_lut_shader.bind();
    m_lut_shader.uniform("u_CameraAltitude", altitude);
    m_lut_shader.uniform("u_SunDir", sun_dir);
    m_lut_shader.uniform("u_SunIntensity", SUN_INTENSITY);
    glBindVertexArray(m_vao);
    for (int face = 0; face < 6; face++) {
      glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_CUBE_MAP_POSITIVE_X + face, m_cubemap, 0);
      m_lut_shader.uniform("u_Face", face);
      glDrawArrays(GL_TRIANGLES, 0, 3);
    }
    glBindVertexArray(0);

    glBindTexture(GL_TEXTURE_CUBE_MAP, m_cubemap);
    glGenerateMipmap(GL_TEXTURE_CUBE_MAP);

    glBindFramebuffer(GL_FRAMEBUFFER, previous_fbo);
    glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
    if (blend) glEnable(GL_BLEND);
    if (depth) glEnable(GL_DEPTH_TEST);
  }

  // average radiance of the upper hemisphere (1x1 mip level of the side and top faces)
  glm::vec3 read_average_sky()
  {
    glBindTexture(GL_TEXTURE_CUBE_MAP, m_cubemap);
    glm::vec3 sum(0.0f);
    const int faces[] = {0, 1, 2, 4, 5};  // skip -Y (ground)
    for (int face : faces) {
      float pixel[4];
      glGetTexImage(GL_TEXTURE_CUBE_MAP_POSITIVE_X + face, m_mips - 1, GL_RGBA, GL_FLOAT, pixel);
      sum += glm::vec3(pixel[0], pixel[1], pixel[2]) * (face == 2 ? 2.0f : 0.5f);
    }
    return sum / 4.0f;  // weights: top 2, four sides 0.5 each
  }
};

}  // namespace atmosphere
