#pragma once
// ---------------------------------------------------------------------------------------------------------------------
// terrain.h - geometry clipmap terrain
//
// Visual overhaul:
//  * Heights are decoded from the precise "terrarium" encoded heightmap (cm precision) instead of the 8 bit heightmap
//    (12 m steps) and uploaded as a mip-mapped float texture. Coarse clipmap rings sample coarser mips, which removes
//    the shimmering of distant mountains.
//  * Normals, ambient occlusion and a lake (water) mask are pre-computed on the CPU from the height data.
//  * Soft terrain self-shadows are ray-marched on the CPU (multi-threaded) for the current sun direction.
//  * All terrain textures use mirrored repeat, so the landscape continues seamlessly beyond the edge of the data set
//    instead of dropping to a flat plane at height 0.
//  * The colour texture is sampled in linear space (sRGB) with anisotropic filtering, and enriched in the fragment
//    shader with procedural detail (see shaders/terrain.frag).
// ---------------------------------------------------------------------------------------------------------------------

#include <fstream>
#include <thread>

#include "gfx.h"

constexpr unsigned int primitive_restart = 0xFFFFU;
const float MAX_TILE_SIZE = 50708.0f * 4;

#define DATA_SRC 0

#if (DATA_SRC == 1)
const std::string PATH = "assets/textures/terrain/data/9/268/178/";
const int ZOOM_FACTOR = 1;
#elif (DATA_SRC == 2)
// vienna
const std::string PATH = "assets/textures/terrain/data/10/557/354/";
const int ZOOM_FACTOR = 2;
#else
// vorarlberg
const std::string PATH = "assets/textures/terrain/data/10/536/356/";
const int ZOOM_FACTOR = 2;
#endif

const gfx::gl::TextureParams params = {.texture_wrap = GL_REPEAT, .texture_mag_filter = GL_LINEAR};
#if (DATA_SRC == 0)
// The zoom 11 tile 1072/712 covers the north-west quarter of the zoom 10 data set at twice the resolution
const std::string DETAIL_PATH = "assets/textures/terrain/data/11/1072/712/";
const glm::vec4 DETAIL_RECT = {0.0f, 0.0f, 0.5f, 0.5f};
#else
const std::string DETAIL_PATH = "";
const glm::vec4 DETAIL_RECT = {0.0f, 0.0f, 1.0f, 1.0f};
#endif
const gfx::gl::TextureParams detail_params = {
    .texture_wrap = GL_CLAMP_TO_EDGE, .texture_mag_filter = GL_LINEAR, .srgb = true, .anisotropic = true};

// satellite colour texture: linear-space sampling, anisotropic filtering, seamless continuation beyond the edges
const gfx::gl::TextureParams color_params = {
    .texture_wrap = GL_MIRRORED_REPEAT, .texture_mag_filter = GL_LINEAR, .srgb = true, .anisotropic = true};

// CPU copy of the terrain height field (metres), used to derive the terrain textures and for camera ground clearance
struct HeightField {
  int width = 0, height = 0;
  std::vector<float> data;
  float min_height = 0.0f, max_height = 0.0f;

  // mirrored repeat, same as the GPU sampler
  int mirror(int i, int n) const
  {
    int period = 2 * n;
    i = ((i % period) + period) % period;
    return i < n ? i : period - 1 - i;
  }
  float at(int x, int y) const { return data[mirror(y, height) * width + mirror(x, width)]; }
  float bilinear(float x, float y) const
  {
    int x0 = static_cast<int>(std::floor(x)), y0 = static_cast<int>(std::floor(y));
    float fx = x - x0, fy = y - y0;
    return glm::mix(glm::mix(at(x0, y0), at(x0 + 1, y0), fx), glm::mix(at(x0, y0 + 1), at(x0 + 1, y0 + 1), fx), fy);
  }

  bool load(const std::string& path)
  {
    int w, h, channels;
    // precise heights: Mapzen "terrarium" encoding, height = (r * 256 + g + b / 256) - 32768
    if (std::ifstream(path + "heightmap_encoded.png").good()) {
      uint8_t* pixels = gfx::gl::Texture::load_image(path + "heightmap_encoded.png", &w, &h, &channels, false);
      if (pixels && channels >= 3) {
        resize(w, h);
        for (int i = 0; i < w * h; i++) {
          const uint8_t* p = pixels + i * channels;
          data[i] = (p[0] * 256.0f + p[1] + p[2] / 256.0f) - 32768.0f;
        }
        gfx::gl::Texture::free_image(pixels);
        finish();
        return true;
      }
      if (pixels) gfx::gl::Texture::free_image(pixels);
    }
    // fallback: 8 bit heightmap, scaled like the original shader did (3000 m)
    uint8_t* pixels = gfx::gl::Texture::load_image(path + "heightmap.png", &w, &h, &channels, false);
    if (!pixels) return false;
    resize(w, h);
    for (int i = 0; i < w * h; i++) data[i] = pixels[i * channels] / 255.0f * 3000.0f;
    gfx::gl::Texture::free_image(pixels);
    finish();
    return true;
  }

 private:
  void resize(int w, int h)
  {
    width = w;
    height = h;
    data.assign(static_cast<size_t>(w) * h, 0.0f);
  }
  void finish()
  {
    auto [lo, hi] = std::minmax_element(data.begin(), data.end());
    min_height = *lo;
    max_height = *hi;
  }
};

inline GLuint make_texture_2d(GLint internal_format, int w, int h, GLenum format, GLenum type, const void* pixels,
                              GLint wrap = GL_MIRRORED_REPEAT)
{
  GLuint id;
  glGenTextures(1, &id);
  glBindTexture(GL_TEXTURE_2D, id);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
  glTexImage2D(GL_TEXTURE_2D, 0, internal_format, w, h, 0, format, type, pixels);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
  glGenerateMipmap(GL_TEXTURE_2D);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrap);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrap);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  if (gfx::gl::max_anisotropy() > 1.0f)
    glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, gfx::gl::max_anisotropy());
  return id;
}

struct Seam {
  gfx::gl::VertexBuffer vbo;
  gfx::gl::VertexArrayObject vao;
  unsigned int index_count;

  Seam(int columns, float size)
  {
    int rows = 1;
    index_count = columns;

    std::vector<glm::vec3> vertices;

    int x;
    for (x = 0; x < columns; x++) {
      vertices.push_back({x * size, 0.0f, 0 * size});
      vertices.push_back({x * size + size / 2.0f, size, 0 * size});
      vertices.push_back({x * size + size, 0.0f, 0 * size});
    }

    vao.bind();
    vbo.buffer(&vertices[0], vertices.size() * sizeof(vertices[0]));

    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(0);

    vao.unbind();
  }

  void bind() { vao.bind(); }

  void unbind() { vao.unbind(); }

  void draw()
  {
    bind();
    // glDrawElements(GL_TRIANGLE_STRIP, index_count, GL_UNSIGNED_INT, 0);
    glDrawArrays(GL_TRIANGLES, 0, 3 * index_count);
    unbind();
  }
};

struct Block {
  gfx::gl::VertexBuffer vbo;
  gfx::gl::ElementBufferObject ebo;
  gfx::gl::VertexArrayObject vao;
  unsigned int index_count;

  Block(int width, int height, float segment_size)
  {
#if 1
    std::vector<glm::vec3> vertices;
    std::vector<unsigned int> indices;

    for (int y = 0; y <= width; y++) {
      for (int x = 0; x <= height; x++) {
        vertices.push_back({x * segment_size, 0.0f, y * segment_size});
      }
    }

    for (int r = 0; r < width; r++) {
      for (int c = 0; c < height + 1; c++) {
        auto i0 = (r + 0) * (height + 1) + c;
        indices.push_back(i0);

        auto i1 = (r + 1) * (height + 1) + c;
        indices.push_back(i1);
      }
      indices.push_back(primitive_restart);  // restart primitive
    }

    index_count = indices.size();

    assert(indices.size() > 0 && vertices.size() > 0);

    vao.bind();

    vbo.buffer(&vertices[0], vertices.size() * sizeof(vertices[0]));
    ebo.buffer(&indices[0], indices.size() * sizeof(indices[0]));

    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(0);

    vao.unbind();
#endif
  }

  void bind() { vao.bind(); }

  void unbind() { vao.unbind(); }

  void draw()
  {
    bind();
    glDrawElements(GL_TRIANGLE_STRIP, index_count, GL_UNSIGNED_INT, 0);
    unbind();
  }
};

class Clipmap : public gfx::Object3D
{
 public:
  bool wireframe = false;

  Clipmap(int levels = 16, int segments = 32, float segment_size = 2.0f)
      : shader("shaders/terrain"),
        terrain(PATH + "texture.png", color_params),
        detail(std::ifstream(DETAIL_PATH + "texture.png").good()
                   ? new gfx::gl::Texture(DETAIL_PATH + "texture.png", detail_params)
                   : nullptr),
        levels(levels),
        segments(segments),
        segment_size(segment_size),
        tile(segments, segments, segment_size),
        col_fixup(2, segments, segment_size),
        row_fixup(segments, 2, segment_size),
        horizontal(2 * segments + 2, 1, segment_size),
        vertical(1, 2 * segments + 2, segment_size),
        center(2 * segments + 2, 2 * segments + 2, segment_size),
        seam(2 * segments + 2, segment_size * 2),
        terrain_size(MAX_TILE_SIZE / ZOOM_FACTOR)
  {
    if (!heights.load(PATH)) {
      std::cout << "failed to load terrain heights from " << PATH << std::endl;
      heights.width = heights.height = 2;
      heights.data.assign(4, 0.0f);
    }
    texel_size = terrain_size / static_cast<float>(heights.width);
    height_texture = make_texture_2d(GL_R32F, heights.width, heights.height, GL_RED, GL_FLOAT, heights.data.data());
    build_surface_texture();
  }

  ~Clipmap()
  {
    glDeleteTextures(1, &height_texture);
    glDeleteTextures(1, &surface_texture);
    if (shadow_texture) glDeleteTextures(1, &shadow_texture);
  }

  // terrain height (m) at world position (x, z); matches what the GPU renders
  float get_terrain_height(glm::vec2 coords) const
  {
    glm::vec2 texel = (coords / terrain_size + 0.5f) * glm::vec2(heights.width, heights.height) - 0.5f;
    return heights.bilinear(texel.x, texel.y);
  }

  // Ray-marches the height field towards the sun for every texel (soft shadows, penumbra ~3 degrees).
  // Only needs to run when the sun direction changes.
  void update_sun(const glm::vec3& sun_direction)
  {
    if (shadow_texture && glm::dot(sun_direction, shadow_sun) > 0.99999f) return;
    shadow_sun = sun_direction;

    const int w = heights.width, h = heights.height;
    std::vector<uint8_t> shadow(static_cast<size_t>(w) * h, 255);
    glm::vec2 dir(sun_direction.x, sun_direction.z);
    float horizontal = glm::length(dir);

    if (horizontal > 1e-4f && sun_direction.y > 0.0f) {
      dir /= horizontal;
      const float rise = sun_direction.y / horizontal * texel_size;  // metres per texel step
      const float penumbra = 0.05f;                                  // radians

      auto worker = [&](int y_begin, int y_end) {
        for (int y = y_begin; y < y_end; y++) {
          for (int x = 0; x < w; x++) {
            const float h0 = heights.at(x, y) + 3.0f;
            const int max_steps = std::min(800, static_cast<int>((heights.max_height - h0) / rise) + 2);
            float visibility = 1.0f;
            for (int s = 1; s <= max_steps; s++) {
              const float ray = h0 + rise * s;
              const float ground = heights.bilinear(x + dir.x * s, y + dir.y * s);
              const float angle = (ray - ground) / (s * texel_size);
              visibility = std::min(visibility, glm::clamp(0.5f + angle / penumbra, 0.0f, 1.0f));
              if (visibility <= 0.0f) break;
            }
            shadow[static_cast<size_t>(y) * w + x] = static_cast<uint8_t>(visibility * 255.0f + 0.5f);
          }
        }
      };

      const int threads = std::max(1u, std::min(16u, std::thread::hardware_concurrency()));
      std::vector<std::thread> pool;
      for (int t = 0; t < threads; t++) pool.emplace_back(worker, h * t / threads, h * (t + 1) / threads);
      for (auto& t : pool) t.join();
    }

    if (shadow_texture) glDeleteTextures(1, &shadow_texture);
    shadow_texture = make_texture_2d(GL_R8, w, h, GL_RED, GL_UNSIGNED_BYTE, shadow.data());
  }

  void draw_self(gfx::RenderContext& context) override
  {
#if 1
    if (!context.is_shadow_pass) {
      auto camera_pos = context.camera->get_world_position();
      float height = camera_pos.y;
      auto camera_pos_xy = glm::vec2(camera_pos.x, camera_pos.z);

      glActiveTexture(GL_TEXTURE2);
      glBindTexture(GL_TEXTURE_2D, height_texture);
      glActiveTexture(GL_TEXTURE3);
      glBindTexture(GL_TEXTURE_2D, surface_texture);
      glActiveTexture(GL_TEXTURE5);
      glBindTexture(GL_TEXTURE_2D, shadow_texture);
      terrain.bind(4);
      if (detail) detail->bind(6);

      shader.bind();
      shader.uniform("u_DetailTexture", 6);
      shader.uniform("u_HasDetailTexture", detail ? 1 : 0);
      shader.uniform("u_DetailRect", DETAIL_RECT);
      if (context.environment) context.environment->apply(shader);
      shader.uniform("u_Heightmap", 2);
      shader.uniform("u_SurfaceData", 3);
      shader.uniform("u_Texture", 4);
      shader.uniform("u_TerrainShadow", 5);
      shader.uniform("u_ShadowMap", gfx::Environment::SHADOW_UNIT);
      shader.uniform("u_UseShadowMap", context.shadow_caster != nullptr);
      if (context.shadow_caster) shader.uniform("u_LightSpaceMatrix", context.shadow_caster->light_space_matrix());
      shader.uniform("u_Background", context.background_color);
      shader.uniform("u_View", context.camera->get_view_matrix());
      shader.uniform("u_CameraPos", context.camera->get_world_position());
      shader.uniform("u_Projection", context.camera->get_projection_matrix());
      shader.uniform("u_TerrainSize", terrain_size);
      shader.uniform("u_TexelSize", texel_size);

      glEnable(GL_CULL_FACE);
      glEnable(GL_PRIMITIVE_RESTART);
      glPrimitiveRestartIndex(primitive_restart);
      if (wireframe) glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);

      int min_level = 1;  // should depend on camera height

      for (int l = min_level; l <= levels; l++) {
        const int rows = 5, cols = 5;
        // float border = 0.0f;
        float scale = std::pow(2.0f, l);
        float next_scale = std::pow(2.0f, l + 2);
        float scaled_segment_size = segment_size * scale;
        float tile_size = segments * scaled_segment_size;
        glm::vec2 snapped = glm::floor(camera_pos_xy / next_scale) * next_scale;
        auto base = calc_base(l, camera_pos_xy);

        shader.uniform("u_Scale", scale);
        shader.uniform("u_SegmentSize", scaled_segment_size);
        shader.uniform("u_Level", static_cast<float>(l) / levels);

#if 1
        // don't render lots of detail if we are very high up
        if (tile_size * 5 < height * 2.5) {
          min_level = l + 1;
          continue;
        }
#endif
#if 1
        if (l == min_level) {
          shader.uniform("u_Model", transform_matrix(base + glm::vec2(tile_size, tile_size), scale));
          center.draw();
        } else {
          auto prev_base = calc_base(l - 1, camera_pos_xy);
          auto diff = glm::abs(base - prev_base);

          auto l_offset = glm::vec2(tile_size, tile_size);
          if (diff.x == tile_size) {
            l_offset.x += (2 * segments + 1) * scaled_segment_size;
          }
          shader.uniform("u_Model", transform_matrix(base + l_offset, scale));
          horizontal.draw();

          auto v_offset = glm::vec2(tile_size, tile_size);
          if (diff.y == tile_size) {
            v_offset.y += (2 * segments + 1) * scaled_segment_size;
          }

          shader.uniform("u_Model", transform_matrix(base + v_offset, scale));
          vertical.draw();
        }
#endif

        glm::vec2 offset(0.0f);
        for (int r = 0; r < rows; r++) {
          offset.y = 0;
          for (int c = 0; c < cols; c++) {
            if (r == 0 || r == rows - 1 || c == 0 || c == cols - 1) {
              auto tile_pos = base + offset;
              shader.uniform("u_Model", transform_matrix(tile_pos, scale));

              if ((c != 2) && (r != 2)) {
                if (c == 0 && r == 0)  // east
                {
                  shader.uniform("u_Model", transform_matrix(tile_pos, scale));
                  seam.draw();
                } else if (c == cols - 1 && r == rows - 1)  // west
                {
                  shader.uniform("u_Model", transform_matrix(tile_pos + glm::vec2(tile_size), scale, 180.0f));
                  seam.draw();
                } else if (c == cols - 1 && r == 0)  // south
                {
                  shader.uniform("u_Model", transform_matrix(tile_pos + glm::vec2(0, tile_size), scale, 90.0f));
                  seam.draw();
                } else if (c == 0 && r == rows - 1)  // north
                {
                  shader.uniform("u_Model", transform_matrix(tile_pos + glm::vec2(tile_size, 0), scale, -90.0f));
                  seam.draw();
                }

                shader.uniform("u_Model", transform_matrix(tile_pos, scale));
                tile.draw();
              } else if (c == 2) {
                col_fixup.draw();
              } else if (r == 2) {
                row_fixup.draw();
              }
            }

            if (c == 2) {
              offset.y += 2 * scaled_segment_size;
            } else {
              offset.y += tile_size;
            }
          }

          if (r == 2) {
            offset.x += 2 * scaled_segment_size;
          } else {
            offset.x += tile_size;
          }
        }
      }

      if (wireframe) glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);

      glDisable(GL_CULL_FACE);

      shader.unbind();
    }
#endif
  }

 private:
  gfx::gl::Shader shader;
  gfx::gl::Texture terrain;                  // satellite colour
  std::unique_ptr<gfx::gl::Texture> detail;  // higher zoom satellite tile (part of the map only)

  HeightField heights;
  GLuint height_texture = 0;   // R32F heights in metres
  GLuint surface_texture = 0;  // RGBA16F: normal.x, normal.z, ambient occlusion, water mask
  GLuint shadow_texture = 0;   // R8: sun visibility
  glm::vec3 shadow_sun{0.0f};
  float texel_size = 1.0f;  // metres per height texel

  Block tile;
  Block center;
  Block col_fixup;
  Block row_fixup;
  Block horizontal;
  Block vertical;
  Seam seam;

  unsigned index_count = 0;
  const int levels;
  const int segments;
  const float terrain_size;  // width and length of the terrain represented by the heightmap
  const float segment_size;

  // normals, ambient occlusion and water mask from the height field (+ colour texture for the water detection)
  void build_surface_texture()
  {
    const int w = heights.width, h = heights.height;
    std::vector<float> surface(static_cast<size_t>(w) * h * 4);

    // blurred heights (separable box blur, radius 6 texels ~ 600 m) for a cavity style ambient occlusion
    const int r = 6;
    std::vector<float> tmp(static_cast<size_t>(w) * h), blurred(static_cast<size_t>(w) * h);
    for (int y = 0; y < h; y++)
      for (int x = 0; x < w; x++) {
        float sum = 0.0f;
        for (int i = -r; i <= r; i++) sum += heights.at(x + i, y);
        tmp[y * w + x] = sum / (2 * r + 1);
      }
    for (int y = 0; y < h; y++)
      for (int x = 0; x < w; x++) {
        float sum = 0.0f;
        for (int i = -r; i <= r; i++) sum += tmp[heights.mirror(y + i, h) * w + x];
        blurred[y * w + x] = sum / (2 * r + 1);
      }

    // water detection: lakes are perfectly flat and blue-ish in the satellite image
    int cw = 0, ch = 0, cc = 0;
    uint8_t* color = gfx::gl::Texture::load_image(PATH + "texture.png", &cw, &ch, &cc, false);
    std::vector<float> slope(static_cast<size_t>(w) * h), water(static_cast<size_t>(w) * h, 0.0f);
    for (int y = 0; y < h; y++)
      for (int x = 0; x < w; x++) {
        float dx = (heights.at(x + 1, y) - heights.at(x - 1, y)) * 0.5f;
        float dy = (heights.at(x, y + 1) - heights.at(x, y - 1)) * 0.5f;
        slope[y * w + x] = std::sqrt(dx * dx + dy * dy);
      }
    if (color && cc >= 3) {
      for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
          float max_slope = 0.0f;
          for (int j = -2; j <= 2; j++)
            for (int i = -2; i <= 2; i++)
              max_slope = std::max(max_slope, slope[heights.mirror(y + j, h) * w + heights.mirror(x + i, w)]);
          const uint8_t* p = color + ((y * ch / h) * cw + (x * cw / w)) * cc;
          bool is_water = max_slope < 1.0f && p[2] > p[0] * 0.95f && p[1] < 110;
          water[y * w + x] = is_water ? 1.0f : 0.0f;
        }
    }
    if (color) gfx::gl::Texture::free_image(color);

    for (int y = 0; y < h; y++)
      for (int x = 0; x < w; x++) {
        // central differences in world units (x = east, z = south = increasing rows)
        float dx = (heights.at(x + 1, y) - heights.at(x - 1, y)) / (2.0f * texel_size);
        float dz = (heights.at(x, y + 1) - heights.at(x, y - 1)) / (2.0f * texel_size);
        glm::vec3 n = glm::normalize(glm::vec3(-dx, 1.0f, -dz));

        float cavity = (heights.at(x, y) - blurred[y * w + x]) / 120.0f;
        float ao = glm::clamp(0.82f + 0.18f * std::tanh(cavity), 0.6f, 1.0f);

        // soften the water mask (3x3)
        float wsum = 0.0f;
        for (int j = -1; j <= 1; j++)
          for (int i = -1; i <= 1; i++) wsum += water[heights.mirror(y + j, h) * w + heights.mirror(x + i, w)];

        float* out = &surface[(static_cast<size_t>(y) * w + x) * 4];
        out[0] = n.x;
        out[1] = n.z;
        out[2] = ao;
        out[3] = wsum / 9.0f;
      }

    surface_texture = make_texture_2d(GL_RGBA16F, w, h, GL_RGBA, GL_FLOAT, surface.data());
  }

  glm::vec2 calc_base(int level, glm::vec2 camera_pos)
  {
    float scale = std::pow(2.0f, level);
    float next_scale = std::pow(2.0f, level + 2);
    float tile_size = segments * segment_size * scale;
    glm::vec2 snapped = glm::floor(camera_pos / next_scale) * next_scale;
    glm::vec2 base = snapped - tile_size * 2.0f;
    return base;
  }

  glm::mat4 transform_matrix(const glm::vec2& position, float scale, float angle = 0)
  {
    auto S = glm::scale(glm::mat4(1.0f), glm::vec3(scale));
    auto T = glm::translate(glm::mat4(1.0f), glm::vec3(position.x, 0.0f, position.y));
    auto R = glm::rotate(glm::mat4(1.0f), glm::radians(angle), glm::vec3(0.0f, 1.0f, 0.0f));
    return T * R * S;
  }
};