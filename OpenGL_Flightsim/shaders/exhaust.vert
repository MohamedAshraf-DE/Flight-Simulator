#version 430 core
// Engine exhaust plume: a unit cylinder (x in [0, 1] along the plume, radius 1) that is shaped here.
layout (location = 0) in vec3 a_Pos;  // x = position along the plume [0, 1], yz = unit circle
layout (location = 1) in float a_Part;  // 0 = plume, 1 = nozzle disk

uniform mat4 u_Model;
uniform mat4 u_View;
uniform mat4 u_Projection;
uniform float u_Length;
uniform float u_Radius;

out vec3 FragPos;
out vec3 Normal;
out float Along;
out float Part;
out vec2 Disk;

void main()
{
  float s = a_Pos.x;
  // plume profile: slight expansion right after the nozzle, then tapering to a point
  float profile = (1.0 + 0.25 * sin(min(s * 6.0, 3.14159))) * pow(1.0 - s, 0.8);
  float radius = a_Part > 0.5 ? u_Radius * 0.95 : u_Radius * profile;
  vec3 local = vec3(-s * u_Length, a_Pos.y * radius, a_Pos.z * radius);

  FragPos = vec3(u_Model * vec4(local, 1.0));
  Normal = mat3(u_Model) * (a_Part > 0.5 ? vec3(-1.0, 0.0, 0.0) : normalize(vec3(0.0, a_Pos.y, a_Pos.z)));
  Along = s;
  Part = a_Part;
  Disk = a_Pos.yz;
  gl_Position = u_Projection * u_View * vec4(FragPos, 1.0);
}
