#version 430 core
// ---------------------------------------------------------------------------------------------------------------------
// Physically based sky (single scattering, Rayleigh + Mie) rendered into a cube map.
//
// For each direction we march through a spherical, exponentially thinning atmosphere and accumulate the sunlight that
// is scattered towards the camera, attenuated by the optical depth towards the sun and towards the camera.
// The sun does not move quickly, so this is only re-computed when the sun or the camera altitude changes; every other
// shader just samples the resulting cube map (sky colour, haze colour, reflections, ambient light).
// ---------------------------------------------------------------------------------------------------------------------
in vec2 FaceUV;
out vec4 FragColor;

uniform int u_Face;
uniform float u_CameraAltitude;
uniform vec3 u_SunDir;
uniform float u_SunIntensity;

const float PI = 3.14159265359;
const float R_PLANET = 6371e3;
const float R_ATMOS = 6471e3;
const vec3 BETA_R = vec3(5.8e-6, 13.5e-6, 33.1e-6);  // Rayleigh scattering coefficients at sea level
const float BETA_M = 21e-6;                           // Mie scattering coefficient at sea level
const float H_R = 8000.0;                             // Rayleigh scale height
const float H_M = 1200.0;                             // Mie (aerosol) scale height
const float G_M = 0.76;                               // Mie anisotropy
const int PRIMARY_STEPS = 32;
const int LIGHT_STEPS = 8;

vec3 faceDirection(int face, vec2 uv)
{
  // OpenGL cube map face orientation
  if (face == 0) return vec3(1.0, -uv.y, -uv.x);
  if (face == 1) return vec3(-1.0, -uv.y, uv.x);
  if (face == 2) return vec3(uv.x, 1.0, uv.y);
  if (face == 3) return vec3(uv.x, -1.0, -uv.y);
  if (face == 4) return vec3(uv.x, -uv.y, 1.0);
  return vec3(-uv.x, -uv.y, -1.0);
}

// ray / sphere (centered at origin) intersection distances, x > y if no hit
vec2 raySphere(vec3 ro, vec3 rd, float radius)
{
  float b = dot(ro, rd);
  float c = dot(ro, ro) - radius * radius;
  float d = b * b - c;
  if (d < 0.0) return vec2(1e9, -1e9);
  d = sqrt(d);
  return vec2(-b - d, -b + d);
}

void main()
{
  vec3 dir = normalize(faceDirection(u_Face, FaceUV));
  vec3 ro = vec3(0.0, R_PLANET + clamp(u_CameraAltitude, 10.0, 60000.0), 0.0);

  float tMax = raySphere(ro, dir, R_ATMOS).y;
  vec2 ground = raySphere(ro, dir, R_PLANET);
  bool hitsGround = ground.x > 0.0 && ground.x < ground.y;
  if (hitsGround) tMax = ground.x;

  float ds = tMax / float(PRIMARY_STEPS);
  vec3 sumR = vec3(0.0), sumM = vec3(0.0);
  float odR = 0.0, odM = 0.0;

  for (int i = 0; i < PRIMARY_STEPS; i++) {
    vec3 p = ro + dir * (ds * (float(i) + 0.5));
    float h = length(p) - R_PLANET;
    float dR = exp(-h / H_R) * ds;
    float dM = exp(-h / H_M) * ds;
    odR += dR;
    odM += dM;

    // optical depth towards the sun
    float tl = raySphere(p, u_SunDir, R_ATMOS).y;
    float dsl = tl / float(LIGHT_STEPS);
    float odlR = 0.0, odlM = 0.0;
    bool shadowed = false;
    for (int j = 0; j < LIGHT_STEPS; j++) {
      vec3 pl = p + u_SunDir * (dsl * (float(j) + 0.5));
      float hl = length(pl) - R_PLANET;
      if (hl < 0.0) {
        shadowed = true;
        break;
      }
      odlR += exp(-hl / H_R) * dsl;
      odlM += exp(-hl / H_M) * dsl;
    }
    if (shadowed) continue;

    vec3 tau = BETA_R * (odR + odlR) + BETA_M * 1.1 * (odM + odlM);
    vec3 attenuation = exp(-tau);
    sumR += dR * attenuation;
    sumM += dM * attenuation;
  }

  float mu = dot(dir, u_SunDir);
  float phaseR = 3.0 / (16.0 * PI) * (1.0 + mu * mu);
  float g2 = G_M * G_M;
  float phaseM = 3.0 / (8.0 * PI) * ((1.0 - g2) * (1.0 + mu * mu)) / ((2.0 + g2) * pow(1.0 + g2 - 2.0 * G_M * mu, 1.5));

  vec3 color = u_SunIntensity * (sumR * BETA_R * phaseR + sumM * BETA_M * phaseM);
  FragColor = vec4(color, 1.0);
}
