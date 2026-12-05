#version 430 core
// Geometry clipmap vertex shader: displaces the flat ring grids with the height texture.
layout (location = 0) in vec3 a_Pos;

uniform mat4 u_View;
uniform mat4 u_Model;
uniform mat4 u_Projection;

uniform sampler2D u_Heightmap;  // R32F, metres, mirrored repeat

uniform vec3    u_CameraPos;
uniform float   u_Scale;
uniform float   u_SegmentSize;  // vertex spacing of the current clipmap level (m)
uniform float   u_Level;
uniform float   u_TerrainSize;  // width and length of the area covered by the height map (m)
uniform float   u_TexelSize;    // size of one height texel (m)

out vec3 FragPos;
out vec2 TexCoord;

// bicubic B-spline height lookup (4 bilinear fetches)
float heightBicubic(vec2 uv)
{
  vec2 size = vec2(textureSize(u_Heightmap, 0));
  vec2 p = uv * size - 0.5;
  vec2 f = fract(p);
  p -= f;
  vec2 f2 = f * f, f3 = f2 * f;
  vec2 w0 = (-f3 + 3.0 * f2 - 3.0 * f + 1.0) / 6.0;
  vec2 w1 = (3.0 * f3 - 6.0 * f2 + 4.0) / 6.0;
  vec2 w2 = (-3.0 * f3 + 3.0 * f2 + 3.0 * f + 1.0) / 6.0;
  vec2 w3 = f3 / 6.0;
  vec2 g0 = w0 + w1, g1 = w2 + w3;
  vec2 h0 = (w1 / g0 - 1.0 + p + 0.5) / size;
  vec2 h1 = (w3 / g1 + 1.0 + p + 0.5) / size;
  float r0 = mix(textureLod(u_Heightmap, h0, 0.0).r, textureLod(u_Heightmap, vec2(h1.x, h0.y), 0.0).r, g1.x);
  float r1 = mix(textureLod(u_Heightmap, vec2(h0.x, h1.y), 0.0).r, textureLod(u_Heightmap, h1, 0.0).r, g1.x);
  return mix(r0, r1, g1.y);
}

void main()
{
  FragPos = vec3(u_Model * vec4(a_Pos, 1.0));
  TexCoord = FragPos.xz / u_TerrainSize + 0.5;

  // Pre-filtered heights for distant terrain (the clipmap vertex spacing grows roughly with distance / 60), so distant
  // mountains do not shimmer while the camera moves. The level of detail depends only on the vertex position (not
  // on the ring it belongs to), so vertices shared by two rings get identical heights: no cracks.
  // Near the camera the heights are filtered bicubically: no visible creases along the height texel grid.
  float dist = length(FragPos.xz - u_CameraPos.xz);
  float lod = max(0.0, log2(dist / (60.0 * u_TexelSize)));
  float bilinear = textureLod(u_Heightmap, TexCoord, lod).r;
  FragPos.y = lod < 1.0 ? mix(heightBicubic(TexCoord), bilinear, lod) : bilinear;

  gl_Position = u_Projection * u_View * vec4(FragPos, 1.0);
}
