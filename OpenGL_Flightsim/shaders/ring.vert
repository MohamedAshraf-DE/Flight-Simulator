#version 430 core
// Checkpoint ring, solid layers (frame, markers, energy core). Geometry is built in "ring units" in the ring's
// local frame (ring plane = local xy, flight direction = local +z); u_Model = T * R * S places it in the world.
layout (location = 0) in vec3 a_Pos;
layout (location = 1) in vec3 a_Normal;
layout (location = 2) in float a_Part;
layout (location = 3) in float a_Param;  // angle around the ring (radians)

uniform mat4 u_Model;
uniform mat4 u_View;
uniform mat4 u_Projection;

out vec3 FragPos;
out vec3 Normal;
out vec3 LocalPos;
out vec3 LocalNormal;
flat out int Part;
out float Param;

void main()
{
  vec4 world = u_Model * vec4(a_Pos, 1.0);
  FragPos = world.xyz;
  // the model matrix is a rotation times a uniform scale, so mat3(M) transforms normals correctly (after normalize)
  Normal = mat3(u_Model) * a_Normal;
  LocalPos = a_Pos;
  LocalNormal = a_Normal;
  Part = int(a_Part + 0.5);
  Param = a_Param;
  gl_Position = u_Projection * u_View * world;
}
