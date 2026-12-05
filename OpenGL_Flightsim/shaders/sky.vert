#version 430 core
// Full screen triangle at the far plane; the fragment shader reconstructs the view ray.
out vec3 ViewRay;

uniform mat4 u_InvViewProjection;  // inverse of (projection * rotation-only view)

void main()
{
  vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2) * 2.0 - 1.0;
  vec4 world = u_InvViewProjection * vec4(p, 1.0, 1.0);
  ViewRay = world.xyz / world.w;
  gl_Position = vec4(p, 1.0, 1.0);
}
