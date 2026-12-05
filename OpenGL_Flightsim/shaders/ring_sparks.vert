#version 430 core
// ---------------------------------------------------------------------------------------------------------------------
// Sparks around the active checkpoint ring: stateless particles. Each particle's position is a closed-form function
// of its index (hashed into random numbers) and the time, so no particle state lives on the CPU or GPU:
//   phase = fract(time / lifetime + seed)  ->  the particle is born on the rim, drifts outwards along a slight
//   spiral and fades out, then respawns. When the ring is collected the same particles burst outwards instead.
// ---------------------------------------------------------------------------------------------------------------------
layout (location = 0) in float a_Index;

uniform mat4 u_Model;
uniform mat4 u_View;
uniform mat4 u_Projection;
uniform float u_RingTime;
uniform float u_Collect;
uniform float u_Phase;
uniform float u_PointScale;  // pixels per metre at distance 1 (viewport height / 2 * P[1][1] * size)

out vec3 Color;
out float Alpha;
out vec3 WorldPos;

float hash(float n) { return fract(sin(n) * 43758.5453123); }

void main()
{
  float i = a_Index;
  float h1 = hash(i * 1.17 + 0.3), h2 = hash(i * 2.31 + 1.7), h3 = hash(i * 3.73 + 2.9), h4 = hash(i * 5.19 + 4.1);
  float t = u_RingTime + u_Phase;
  vec3 local;
  float alpha;
  if (u_Collect > 0.0) {
    float c = u_Collect;
    float ease = 1.0 - pow(1.0 - c, 2.5);
    float a = h3 * 6.2831853;
    float r = 0.86 + ease * (0.25 + 0.9 * h4);
    local = vec3(cos(a) * r, sin(a) * r, (h1 - 0.5) * 0.7 * ease);
    alpha = pow(1.0 - c, 1.5);
  } else {
    float life = mix(1.4, 2.8, h1);
    float ph = fract(t / life + h2);
    float a = h3 * 6.2831853 + ph * (0.35 + 0.5 * h4) * (h2 > 0.5 ? 1.0 : -1.0);
    float r = 0.9 + ph * (0.12 + 0.3 * h4);
    local = vec3(cos(a) * r, sin(a) * r, (h4 - 0.5) * 0.22 + ph * 0.12 * (h1 - 0.5));
    alpha = sin(3.14159 * ph) * (0.6 + 0.4 * h2);
  }
  // mostly warm sparks, a few mint ones
  Color = h1 > 0.82 ? vec3(0.4, 1.0, 0.78) * 7.0 : mix(vec3(1.0, 0.42, 0.08), vec3(1.0, 0.75, 0.4), h2) * 9.0;
  Alpha = alpha;

  vec4 world = u_Model * vec4(local, 1.0);
  WorldPos = world.xyz;
  gl_Position = u_Projection * u_View * world;
  gl_PointSize = clamp(u_PointScale * mix(0.6, 1.3, h3) / max(gl_Position.w, 1.0), 1.5, 12.0);
}
