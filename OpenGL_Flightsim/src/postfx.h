#pragma once
// ---------------------------------------------------------------------------------------------------------------------
// postfx.h - HDR rendering and post-processing
//
//   scene (RGBA16F, 4x MSAA) --resolve--> HDR image --13 tap down / tent up--> bloom mip chain
//                                             \__________________________________/
//                                                              |
//                     composite: bloom mix, exposure, ACES tone map, grading, vignette, sRGB, dither -> window
//
// Rendering in HDR lets the sun, sun glints, the exhaust flame and bright clouds exceed 1.0; the tone mapper then
// compresses them gracefully instead of clipping, and bloom gives the brightest parts a natural glow.
// ---------------------------------------------------------------------------------------------------------------------

#include <algorithm>
#include <vector>

#include "gfx.h"

class PostFX
{
 public:
  struct Settings {
    bool enabled = true;  // false: plain tone mapping only (no bloom / grading / vignette)
    bool bloom = true;
    float bloom_strength = 0.045f;
    float exposure = 0.82f;
    float saturation = 1.06f;
    float contrast = 1.05f;
    float vignette = 0.22f;
    float g_effect = 0.0f;
  } settings;

  PostFX(int width, int height, int samples) : m_samples(std::max(samples, 0))
  {
    auto program = [](const std::string& frag) {
      return std::make_unique<gfx::gl::Shader>(gfx::gl::load_shader_source("shaders/fullscreen.vert"),
                                               gfx::gl::load_shader_source("shaders/" + frag + ".frag"));
    };
    m_resolve = program("post_resolve");
    m_down = program("post_bloom_down");
    m_up = program("post_bloom_up");
    m_composite = program("post_composite");
    glGenVertexArrays(1, &m_vao);
    resize(width, height);
  }

  ~PostFX()
  {
    release();
    glDeleteVertexArrays(1, &m_vao);
  }

  int samples() const { return m_samples; }

  // framebuffer the scene has to be rendered into
  GLuint scene_framebuffer() const { return m_samples > 1 ? m_msaa_fbo : m_hdr_fbo; }

  void resize(int width, int height)
  {
    width = std::max(width, 1);
    height = std::max(height, 1);
    if (width == m_width && height == m_height) return;
    release();
    m_width = width;
    m_height = height;

    // single sample HDR target (resolve destination, or the scene target when MSAA is off)
    m_hdr_color = make_texture(GL_RGBA16F, width, height);
    glGenFramebuffers(1, &m_hdr_fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, m_hdr_fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_hdr_color, 0);
    if (m_samples <= 1) {
      glGenRenderbuffers(1, &m_depth);
      glBindRenderbuffer(GL_RENDERBUFFER, m_depth);
      glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, width, height);
      glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, m_depth);
    }
    check("hdr");

    if (m_samples > 1) {
      glGenTextures(1, &m_msaa_color);
      glBindTexture(GL_TEXTURE_2D_MULTISAMPLE, m_msaa_color);
      glTexImage2DMultisample(GL_TEXTURE_2D_MULTISAMPLE, m_samples, GL_RGBA16F, width, height, GL_TRUE);
      glGenRenderbuffers(1, &m_depth);
      glBindRenderbuffer(GL_RENDERBUFFER, m_depth);
      glRenderbufferStorageMultisample(GL_RENDERBUFFER, m_samples, GL_DEPTH_COMPONENT24, width, height);
      glGenFramebuffers(1, &m_msaa_fbo);
      glBindFramebuffer(GL_FRAMEBUFFER, m_msaa_fbo);
      glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D_MULTISAMPLE, m_msaa_color, 0);
      glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, m_depth);
      check("msaa");
    }

    // bloom mip chain, starting at half resolution
    int w = width / 2, h = height / 2;
    for (int i = 0; i < 6 && w >= 8 && h >= 8; i++) {
      Mip mip{w, h, make_texture(GL_R11F_G11F_B10F, w, h), 0};
      glGenFramebuffers(1, &mip.fbo);
      glBindFramebuffer(GL_FRAMEBUFFER, mip.fbo);
      glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, mip.texture, 0);
      check("bloom");
      m_mips.push_back(mip);
      w /= 2;
      h /= 2;
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
  }

  // resolve + bloom + composite into the window framebuffer
  void apply()
  {
    GLboolean blend = glIsEnabled(GL_BLEND);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glBindVertexArray(m_vao);

    if (m_samples > 1) {
      glBindFramebuffer(GL_FRAMEBUFFER, m_hdr_fbo);
      glViewport(0, 0, m_width, m_height);
      m_resolve->bind();
      glActiveTexture(GL_TEXTURE0);
      glBindTexture(GL_TEXTURE_2D_MULTISAMPLE, m_msaa_color);
      m_resolve->uniform("u_Color", 0);
      m_resolve->uniform("u_Samples", m_samples);
      draw();
    }

    const bool use_bloom = settings.enabled && settings.bloom && !m_mips.empty();
    if (use_bloom) {
      // down-sample chain
      m_down->bind();
      m_down->uniform("u_Source", 0);
      GLuint source = m_hdr_color;
      glm::vec2 texel(1.0f / m_width, 1.0f / m_height);
      for (size_t i = 0; i < m_mips.size(); i++) {
        glBindFramebuffer(GL_FRAMEBUFFER, m_mips[i].fbo);
        glViewport(0, 0, m_mips[i].width, m_mips[i].height);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, source);
        m_down->uniform("u_SourceTexel", texel);
        m_down->uniform("u_FirstPass", i == 0 ? 1 : 0);
        draw();
        source = m_mips[i].texture;
        texel = glm::vec2(1.0f / m_mips[i].width, 1.0f / m_mips[i].height);
      }

      // up-sample chain, additively accumulated into the larger mips
      m_up->bind();
      m_up->uniform("u_Source", 0);
      m_up->uniform("u_Radius", 1.0f);
      glEnable(GL_BLEND);
      glBlendFunc(GL_ONE, GL_ONE);
      for (size_t i = m_mips.size() - 1; i > 0; i--) {
        glBindFramebuffer(GL_FRAMEBUFFER, m_mips[i - 1].fbo);
        glViewport(0, 0, m_mips[i - 1].width, m_mips[i - 1].height);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, m_mips[i].texture);
        m_up->uniform("u_SourceTexel", glm::vec2(1.0f / m_mips[i].width, 1.0f / m_mips[i].height));
        draw();
      }
      glDisable(GL_BLEND);
    }

    // composite to the window
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, m_width, m_height);
    m_composite->bind();
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, m_hdr_color);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, use_bloom ? m_mips[0].texture : m_hdr_color);
    m_composite->uniform("u_Scene", 0);
    m_composite->uniform("u_Bloom", 1);
    m_composite->uniform("u_UseBloom", use_bloom ? 1 : 0);
    m_composite->uniform("u_BloomStrength", settings.bloom_strength);
    m_composite->uniform("u_Exposure", settings.exposure);
    m_composite->uniform("u_Saturation", settings.saturation);
    m_composite->uniform("u_Contrast", settings.contrast);
    m_composite->uniform("u_Vignette", settings.enabled ? settings.vignette : 0.0f);
    m_composite->uniform("u_GEffect", settings.enabled ? settings.g_effect : 0.0f);
    m_composite->uniform("u_Grading", settings.enabled ? 1 : 0);
    draw();

    glActiveTexture(GL_TEXTURE0);
    glBindVertexArray(0);
    glEnable(GL_DEPTH_TEST);
    if (blend) glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
  }

 private:
  struct Mip {
    int width, height;
    GLuint texture, fbo;
  };

  int m_samples = 4;
  int m_width = 0, m_height = 0;
  GLuint m_vao = 0;
  GLuint m_msaa_fbo = 0, m_msaa_color = 0, m_depth = 0;
  GLuint m_hdr_fbo = 0, m_hdr_color = 0;
  std::vector<Mip> m_mips;
  std::unique_ptr<gfx::gl::Shader> m_resolve, m_down, m_up, m_composite;

  void draw() { glDrawArrays(GL_TRIANGLES, 0, 3); }

  static GLuint make_texture(GLint format, int w, int h)
  {
    GLuint id;
    glGenTextures(1, &id);
    glBindTexture(GL_TEXTURE_2D, id);
    glTexStorage2D(GL_TEXTURE_2D, 1, format, w, h);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return id;
  }

  static void check(const char* name)
  {
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
      std::cout << "PostFX: incomplete framebuffer (" << name << ")" << std::endl;
  }

  void release()
  {
    for (auto& m : m_mips) {
      glDeleteTextures(1, &m.texture);
      glDeleteFramebuffers(1, &m.fbo);
    }
    m_mips.clear();
    if (m_msaa_fbo) glDeleteFramebuffers(1, &m_msaa_fbo);
    if (m_msaa_color) glDeleteTextures(1, &m_msaa_color);
    if (m_depth) glDeleteRenderbuffers(1, &m_depth);
    if (m_hdr_fbo) glDeleteFramebuffers(1, &m_hdr_fbo);
    if (m_hdr_color) glDeleteTextures(1, &m_hdr_color);
    m_msaa_fbo = m_msaa_color = m_depth = m_hdr_fbo = m_hdr_color = 0;
  }
};
