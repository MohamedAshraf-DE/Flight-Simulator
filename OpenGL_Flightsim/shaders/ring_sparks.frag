#version 430 core
// soft round additive spark (point sprite), attenuated by the atmosphere
out vec4 FragColor;

in vec3 Color;
in float Alpha;
in vec3 WorldPos;

#include "common.glsl"

uniform vec3 u_CameraPos;

void main()
{
  vec2 p = gl_PointCoord * 2.0 - 1.0;
  float d2 = dot(p, p);
  if (d2 > 1.0) discard;
  float falloff = exp(-d2 * 3.5);
  float od = fogOpticalDepth(u_CameraPos, WorldPos);
  FragColor = vec4(Color * Alpha * falloff * exp(-od * vec3(0.80, 0.95, 1.20)), 0.0);
}
