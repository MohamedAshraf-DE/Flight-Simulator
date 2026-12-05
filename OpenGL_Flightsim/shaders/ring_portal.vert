#version 430 core
// Checkpoint ring energy interior: a flat polar disc in the ring plane (local xy, radius 0 .. 1.32 ring units)
layout (location = 0) in vec2 a_Local;

uniform mat4 u_Model;
uniform mat4 u_View;
uniform mat4 u_Projection;

out vec3 FragPos;
out vec2 Local;

void main()
{
  vec4 world = u_Model * vec4(a_Local, 0.0, 1.0);
  FragPos = world.xyz;
  Local = a_Local;
  gl_Position = u_Projection * u_View * world;
}
