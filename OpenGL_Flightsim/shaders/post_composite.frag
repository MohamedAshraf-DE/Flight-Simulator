#version 430 core
// ---------------------------------------------------------------------------------------------------------------------
// Final image: bloom + exposure + ACES filmic tone mapping + colour grading + vignette + sRGB gamma + dithering.
// ---------------------------------------------------------------------------------------------------------------------
in vec2 TexCoords;
out vec4 FragColor;

uniform sampler2D u_Scene;
uniform sampler2D u_Bloom;
uniform bool u_UseBloom;
uniform float u_BloomStrength;
uniform float u_Exposure;
uniform float u_Saturation;
uniform float u_Contrast;
uniform float u_Vignette;
uniform float u_GEffect;  // 0..1 darkening of the peripheral vision under high load factors
uniform bool u_Grading;

// ACES filmic tone mapping curve, fitted by Stephen Hill (input/output in linear sRGB primaries)
const mat3 ACES_IN = mat3(0.59719, 0.07600, 0.02840, 0.35458, 0.90834, 0.13383, 0.04823, 0.01566, 0.83777);
const mat3 ACES_OUT = mat3(1.60475, -0.10208, -0.00327, -0.53108, 1.10813, -0.07276, -0.07367, -0.00605, 1.07602);

vec3 rrtOdtFit(vec3 v)
{
  vec3 a = v * (v + 0.0245786) - 0.000090537;
  vec3 b = v * (0.983729 * v + 0.4329510) + 0.238081;
  return a / b;
}

vec3 acesFitted(vec3 color) { return clamp(ACES_OUT * rrtOdtFit(ACES_IN * color), 0.0, 1.0); }

vec3 linearToSrgb(vec3 c)
{
  return mix(c * 12.92, 1.055 * pow(c, vec3(1.0 / 2.4)) - 0.055, step(vec3(0.0031308), c));
}

float ign(vec2 pixel) { return fract(52.9829189 * fract(dot(pixel, vec2(0.06711056, 0.00583715)))); }

void main()
{
  vec3 color = texture(u_Scene, TexCoords).rgb;
  if (u_UseBloom) color = mix(color, texture(u_Bloom, TexCoords).rgb, u_BloomStrength);

  color *= u_Exposure;
  color = acesFitted(color);

  if (u_Grading) {
    // saturation and contrast (around mid grey, in display space)
    float luma = dot(color, vec3(0.2126, 0.7152, 0.0722));
    color = mix(vec3(luma), color, u_Saturation);
    color = max(color, 0.0);
    // subtle split toning: cool shadows, warm highlights
    color *= mix(vec3(0.97, 0.99, 1.04), vec3(1.03, 1.0, 0.96), smoothstep(0.1, 0.7, luma));
  }

  // vignette (+ "G effect")
  vec2 d = TexCoords - 0.5;
  float r2 = dot(d, d);
  color *= 1.0 - u_Vignette * smoothstep(0.1, 0.55, r2);
  color *= 1.0 - u_GEffect * smoothstep(0.03, 0.35, r2);

  color = linearToSrgb(clamp(color, 0.0, 1.0));
  if (u_Grading) {
    // gentle S-curve contrast in gamma space
    color = clamp((color - 0.5) * u_Contrast + 0.5, 0.0, 1.0);
  }
  // dithering hides 8 bit banding in the smooth sky gradients
  color += (ign(gl_FragCoord.xy) - 0.5) / 255.0;
  FragColor = vec4(color, 1.0);
}
