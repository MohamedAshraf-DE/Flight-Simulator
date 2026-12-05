#version 430 core
// Draws one face of the sky cube map (full screen triangle).
out vec2 FaceUV;

void main()
{
  vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);
  FaceUV = p * 2.0 - 1.0;
  gl_Position = vec4(FaceUV, 0.0, 1.0);
}
