#version 430 core
// Additive, HDR engine exhaust. Brightness and length follow the throttle; at high throttle the flame shows
// afterburner shock diamonds. The bloom pass turns the over-bright core into a glow.
out vec4 FragColor;

in vec3 FragPos;
in vec3 Normal;
in float Along;
in float Part;
in vec2 Disk;

uniform vec3 u_CameraPos;
uniform float u_Throttle;     // 0..1
uniform float u_Afterburner;  // 0..1
uniform float u_Time;

void main()
{
  vec3 V = normalize(u_CameraPos - FragPos);
  vec3 N = normalize(Normal);

  if (Part > 0.5) {
    // glowing nozzle interior: hot centre, darker ring
    float r = length(Disk);
    float heat = mix(0.4, 2.0, u_Throttle) + u_Afterburner * 3.5;
    vec3 color = mix(vec3(1.0, 0.40, 0.12), vec3(1.0, 0.62, 0.30), u_Afterburner) * heat * (1.0 - smoothstep(0.2, 1.0, r));
    FragColor = vec4(color, 0.0);
    return;
  }

  // soft edges: the plume is a glowing volume, so silhouettes (grazing view) fade out
  float edge = pow(abs(dot(N, V)), 1.5);
  float s = Along;
  float flicker = 0.85 + 0.15 * sin(u_Time * 61.0 + s * 9.0) * sin(u_Time * 37.0 - s * 5.0);

  // shock diamonds
  float diamonds = 0.5 + 0.5 * cos(s * 34.0 - 0.6);
  diamonds = pow(diamonds, 6.0) * (1.0 - smoothstep(0.1, 0.55, s));

  vec3 core = vec3(1.0, 0.82, 0.62);
  vec3 tail = vec3(1.0, 0.32, 0.08);
  vec3 blue = vec3(0.45, 0.55, 1.0);
  vec3 color = mix(core, tail, smoothstep(0.0, 0.7, s));
  color = mix(color, blue, (1.0 - u_Afterburner) * 0.6);

  float intensity = (1.0 - smoothstep(0.0, 1.0, s)) * edge * flicker;
  intensity *= mix(0.15, 1.0, u_Afterburner) * u_Throttle;
  intensity *= 2.5 + diamonds * 10.0 * u_Afterburner;

  FragColor = vec4(color * intensity, 0.0);
}
