#version 430 core
// ---------------------------------------------------------------------------------------------------------------------
// Checkpoint ring energy interior (premultiplied alpha HDR: emitted light + slight darkening of the background
// behind the energy bands, so the orange stays saturated against a bright sky; both faces, no depth write).
//
// In polar coordinates (r, theta) of the ring plane:
//   * spiral arms     s = 3 theta / 2pi + 1.6 ln r - 0.22 t   ->  logarithmic spiral bands, rotating over time
//   * energy bands    cos(40 r - 2.5 t)^12                     ->  thin concentric rings drifting inwards
//   * radial profile  smoothstep(0.12, 0.8, r)                 ->  strongest near the rim, nearly empty centre,
//                                                                  so the fly-through opening stays clear
//   * halo            Gaussians around the core radius 0.86     ->  soft glow that complements the (subtle) bloom
// Fine detail is faded out with fwidth() when it becomes smaller than a pixel (no shimmering at a distance), the
// interior fades when the camera gets close (no full-screen flash while flying through), and everything is
// attenuated by the same atmospheric transmittance as the rest of the scene.
// ---------------------------------------------------------------------------------------------------------------------
out vec4 FragColor;

in vec3 FragPos;
in vec2 Local;

#include "common.glsl"

uniform vec3 u_CameraPos;
uniform float u_RingTime;
uniform float u_Energy;          // 1 = active ring
uniform float u_Collect;         // 0..1 collected animation
uniform float u_Phase;
uniform float u_CameraDistance;  // camera to ring centre, in ring units

const vec3 DEEP = vec3(1.0, 0.15, 0.015);
const vec3 AMBER = vec3(1.0, 0.30, 0.035);
const vec3 GOLD = vec3(1.0, 0.52, 0.14);

void main()
{
  float r = length(Local);
  float theta = atan(Local.y, Local.x);
  float t = u_RingTime + u_Phase;
  float c = u_Collect;
  float activeMix = smoothstep(0.5, 1.0, u_Energy);

  // ---- halo around the core (all rings, dim for upcoming ones) ----
  float d = r - 0.86;
  float halo = 1.1 * exp(-d * d / (0.04 * 0.04)) + 0.22 * exp(-d * d / (0.09 * 0.09));
  halo += 0.22 * exp(-max(r - 1.06, 0.0) / 0.07) * step(1.06, r);  // outer glow beyond the frame
  halo *= mix(0.06, 1.0, u_Energy);

  // ---- interior energy (active ring only) ----
  float interior = 0.0, armMix = 0.0;
  if (activeMix > 0.0 && r < 0.86) {
    float s = 3.0 * theta / (2.0 * PI) + 1.6 * log(max(r, 0.02)) - 0.22 * t;
    float sw = fwidth(s);
    float arm = pow(0.5 + 0.5 * cos(2.0 * PI * s), 5.0);
    arm = mix(arm, 0.25, smoothstep(0.2, 0.6, sw));  // average value when the arms are sub-pixel
    float bandPhase = 40.0 * r - 2.5 * t;
    float band = pow(0.5 + 0.5 * cos(bandPhase), 12.0);
    band = mix(band, 0.16, smoothstep(0.5, 1.5, fwidth(bandPhase)));
    float profile = pow(smoothstep(0.12, 0.8, r), 1.3);
    float centreSwirl = 0.07 * arm * smoothstep(0.02, 0.25, r) * (1.0 - profile);
    float edge = smoothstep(0.86, 0.80, r);
    interior = (profile * (0.9 * arm + 0.3 * band * (0.4 + 0.6 * arm) + 0.03) + centreSwirl) * edge;
    armMix = arm * profile;
    // flying through: fade the interior when the camera is close to the ring (distance in ring units)
    interior *= smoothstep(1.2, 4.5, u_CameraDistance) * activeMix;
  }

  float pulse = 0.9 + 0.1 * sin(t * 3.1);
  vec3 color = mix(DEEP, AMBER, armMix) * interior * 2.8 + mix(AMBER, GOLD, 0.3) * halo * 1.5;
  color *= pulse;
  // coverage: the energy bands partly hide the background (max 0.6), the centre stays transparent
  float alpha = clamp(interior * 0.6 + 0.3 * exp(-d * d / (0.05 * 0.05)) * u_Energy, 0.0, 0.6);

  // collected: bright flash of the halo, interior collapses quickly, then everything fades
  if (c > 0.0) {
    float flash = pow(1.0 - c, 2.0);
    color = mix(AMBER, GOLD, 0.4) * halo * 3.0 * flash + color * pow(1.0 - c, 4.0);
    alpha *= pow(1.0 - c, 3.0);
  }

  // atmospheric extinction: distant energy fades into the haze (light and coverage alike)
  float od = fogOpticalDepth(u_CameraPos, FragPos);
  vec3 transmittance = exp(-od * vec3(0.80, 0.95, 1.20));
  color *= transmittance;
  alpha *= dot(transmittance, vec3(0.333));
  FragColor = vec4(color, alpha);
}
