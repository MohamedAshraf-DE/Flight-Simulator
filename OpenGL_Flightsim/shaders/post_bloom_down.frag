#version 430 core
// Bloom down-sampling (13 tap filter from "Next Generation Post Processing in Call of Duty: Advanced Warfare").
// The first pass uses a Karis average to suppress single-pixel fireflies (e.g. specular highlights).
in vec2 TexCoords;
out vec4 FragColor;

uniform sampler2D u_Source;
uniform vec2 u_SourceTexel;
uniform bool u_FirstPass;

float karis(vec3 c) { return 1.0 / (1.0 + dot(c, vec3(0.2126, 0.7152, 0.0722)) * 0.25); }

void main()
{
  vec2 t = u_SourceTexel;
  vec2 uv = TexCoords;
  vec3 a = texture(u_Source, uv + t * vec2(-2, 2)).rgb;
  vec3 b = texture(u_Source, uv + t * vec2(0, 2)).rgb;
  vec3 c = texture(u_Source, uv + t * vec2(2, 2)).rgb;
  vec3 d = texture(u_Source, uv + t * vec2(-2, 0)).rgb;
  vec3 e = texture(u_Source, uv).rgb;
  vec3 f = texture(u_Source, uv + t * vec2(2, 0)).rgb;
  vec3 g = texture(u_Source, uv + t * vec2(-2, -2)).rgb;
  vec3 h = texture(u_Source, uv + t * vec2(0, -2)).rgb;
  vec3 i = texture(u_Source, uv + t * vec2(2, -2)).rgb;
  vec3 j = texture(u_Source, uv + t * vec2(-1, 1)).rgb;
  vec3 k = texture(u_Source, uv + t * vec2(1, 1)).rgb;
  vec3 l = texture(u_Source, uv + t * vec2(-1, -1)).rgb;
  vec3 m = texture(u_Source, uv + t * vec2(1, -1)).rgb;

  vec3 result;
  if (u_FirstPass) {
    vec3 g0 = (a + b + d + e) * 0.25, g1 = (b + c + e + f) * 0.25, g2 = (d + e + g + h) * 0.25;
    vec3 g3 = (e + f + h + i) * 0.25, g4 = (j + k + l + m) * 0.25;
    float w0 = karis(g0), w1 = karis(g1), w2 = karis(g2), w3 = karis(g3), w4 = karis(g4);
    result = (g0 * w0 * 0.125 + g1 * w1 * 0.125 + g2 * w2 * 0.125 + g3 * w3 * 0.125 + g4 * w4 * 0.5) /
             (w0 * 0.125 + w1 * 0.125 + w2 * 0.125 + w3 * 0.125 + w4 * 0.5);
  } else {
    result = e * 0.125 + (a + c + g + i) * 0.03125 + (b + d + f + h) * 0.0625 + (j + k + l + m) * 0.125;
  }
  FragColor = vec4(max(result, vec3(0.0)), 1.0);
}
