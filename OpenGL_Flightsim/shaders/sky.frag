#version 430 core
// Sky background: pre-computed atmosphere + sun disk + procedural cloud layer.
in vec3 ViewRay;
out vec4 FragColor;

#include "common.glsl"

uniform vec3 u_CameraPos;

void main()
{
  vec3 dir = normalize(ViewRay);

  // above the horizon: scattered sky light. below: the same horizon haze the terrain fades into
  vec3 color = mix(hazeColor(dir), skyRadiance(normalize(vec3(dir.x, max(dir.y, 0.0), dir.z))),
                   smoothstep(-0.02, 0.03, dir.y));

  // sun disk with a soft edge and limb darkening; very bright so that it blooms
  float cosAngle = dot(dir, u_SunDirection);
  float disk = smoothstep(0.999955, 0.99997, cosAngle);
  if (disk > 0.0) {
    float limb = 0.6 + 0.4 * sqrt(saturate((cosAngle - 0.999955) / (1.0 - 0.999955)));
    color += u_SunColor * 60.0 * disk * limb * smoothstep(-0.01, 0.01, dir.y);
  }

  vec4 clouds = cloudLayer(u_CameraPos, dir, 1e9);
  color = color * (1.0 - clouds.a) + clouds.rgb;

  FragColor = vec4(color, 1.0);
}
