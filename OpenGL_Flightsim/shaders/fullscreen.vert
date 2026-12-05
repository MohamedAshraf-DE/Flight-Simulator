#version 430 core
// Full screen triangle generated from gl_VertexID (no vertex buffer needed).
out vec2 TexCoords;
out vec2 NDC;

void main()
{
  vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);
  TexCoords = p;
  NDC = p * 2.0 - 1.0;
  gl_Position = vec4(NDC, 0.0, 1.0);
}
