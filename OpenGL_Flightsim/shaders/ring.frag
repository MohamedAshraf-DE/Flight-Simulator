#version 430 core
// ---------------------------------------------------------------------------------------------------------------------
// Checkpoint ring, solid layers.
//  * FRAME      : dark gun-metal, Cook-Torrance GGX sun light + sky reflections (same model as the aircraft), warm
//                 light bounced from the energy core onto the inner faces
//  * SEAM_LIGHT : amber emissive strips between the frame blocks
//  * MARKER     : mint triangle plates;  MINT_LIGHT: small mint indicator lights (active ring only)
//  * CORE*      : emissive energy torus with travelling pulses; thin white-hot inner line; thin outer line
// Emissive values are HDR (sun ~ 20); the tone mapper keeps the core orange while the hot line reads white-gold,
// and the bloom pass spreads the brightest parts. Everything gets the same aerial perspective as the terrain.
// Collected rings flash and dissolve with an ordered screen-door fade, so the solid pass stays opaque (MSAA friendly).
// ---------------------------------------------------------------------------------------------------------------------
out vec4 FragColor;

in vec3 FragPos;
in vec3 Normal;
in vec3 LocalPos;
in vec3 LocalNormal;
flat in int Part;
in float Param;

#include "common.glsl"

uniform vec3 u_CameraPos;
uniform float u_RingTime;
uniform float u_Energy;   // 1 = active ring, lower = upcoming rings
uniform float u_Collect;  // 0..1 collected animation (0 = not collected)
uniform float u_Phase;    // per ring animation offset

const vec3 AMBER = vec3(1.0, 0.26, 0.03);
const vec3 GOLD = vec3(1.0, 0.48, 0.12);
const vec3 MINT = vec3(0.12, 1.0, 0.62);

void main()
{
  // dissolve when collected (dither pattern + per-pixel noise)
  if (u_Collect > 0.0) {
    float fade = 1.0 - smoothstep(0.35, 1.0, u_Collect);
    if (ign(gl_FragCoord.xy) > fade) discard;
  }

  vec3 N = normalize(Normal);
  vec3 V = normalize(u_CameraPos - FragPos);
  if (dot(N, V) < 0.0 && Part != 0) N = -N;
  float t = u_RingTime + u_Phase;
  float energy = u_Energy;
  float pulse = 0.9 + 0.1 * sin(t * 3.1);
  float flash = 1.0 + 5.0 * pow(1.0 - u_Collect, 3.0) * step(0.001, u_Collect);

  vec3 color;
  if (Part == 0) {
    // ---- gun-metal frame ----
    float variation = 0.85 + 0.3 * fract(sin(Param * 43.17) * 9137.0);
    vec3 albedo = vec3(0.055, 0.058, 0.065) * variation;
    float roughness = 0.38, metallic = 0.85;
    vec3 L = u_SunDirection;
    color = brdfDirect(N, V, L, albedo, roughness, metallic, u_SunColor);
    // ambient: diffuse sky light + rough sky reflection
    vec3 F0 = mix(vec3(0.04), albedo, metallic);
    vec3 F = fresnelSchlickRoughness(max(dot(N, V), 0.0), F0, roughness);
    vec3 R = reflect(-V, N);
    vec3 reflection = textureLod(u_SkyCubemap, normalize(vec3(R.x, max(R.y, -0.1), R.z)), roughness * u_SkyMips).rgb;
    color += skyIrradiance(N) * albedo * (1.0 - metallic) / PI + reflection * F * 0.8;
    // warm light from the energy core on the inner faces / lip
    float r = length(LocalPos.xy);
    vec3 toCore = -vec3(LocalPos.xy / max(r, 1e-3), 0.0);
    float nearCore = exp(-max(r - 0.86, 0.0) * 14.0);
    float facing = max(dot(normalize(LocalNormal), toCore), 0.0);
    color += AMBER * 2.2 * energy * pulse * nearCore * (0.3 + 0.7 * facing) * smoothstep(1.0, 0.9, r);
    // faint panel edge glints (fresnel rim)
    color += GOLD * 0.15 * energy * pow(1.0 - max(dot(N, V), 0.0), 5.0);
  } else if (Part == 1) {
    color = AMBER * (1.2 + 4.0 * energy) * pulse;
  } else if (Part == 2) {
    float blink = 0.8 + 0.2 * sin(t * 2.0 + Param * 3.0);
    color = MINT * 2.2 * blink;
  } else if (Part == 5) {
    float blink = step(0.5, fract(t * 0.8 + Param * 0.21));
    color = mix(MINT * 0.8, MINT * 3.5, blink);
  } else {
    // ---- energy core: pulses travelling around the ring ----
    float a = Param;
    float wave = pow(0.5 + 0.5 * sin(a * 6.0 - t * 4.2), 4.0);
    float wave2 = pow(0.5 + 0.5 * sin(a * 11.0 + t * 2.7), 6.0);
    float travel = 0.75 + 0.35 * wave + 0.2 * wave2;
    if (Part == 3) {
      // brighter towards the inside of the tube facing the camera
      float facing = 0.6 + 0.4 * max(dot(N, V), 0.0);
      color = mix(AMBER, GOLD, 0.3 * wave) * 4.6 * facing;
    } else if (Part == 4) {
      color = vec3(1.0, 0.6, 0.28) * 9.0;
    } else {
      float dashes = smoothstep(0.35, 0.6, 0.5 + 0.5 * sin(a * 48.0 - t * 6.0));
      color = GOLD * 4.5 * (0.25 + 0.75 * dashes);
    }
    // upcoming rings glow dimly; the active ring is at full strength
    color *= travel * pulse * mix(0.12, 1.0, energy);
  }
  if (Part != 0) color *= flash;

  color = applyAerialPerspective(color, u_CameraPos, FragPos);
  FragColor = vec4(color, 1.0);
}
