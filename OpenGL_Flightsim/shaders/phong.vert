#version 430 core
// Lit mesh vertex shader (aircraft and other meshes using gfx::Phong).
layout (location = 0) in vec3 a_Pos;
layout (location = 1) in vec3 a_Normal;
layout (location = 2) in vec2 a_TexCoord;
layout (location = 3) in float a_MaterialId;  // optional (gfx::MaterialId), 0 = airframe when not provided

out vec3 FragPos;
out vec3 Normal;
out vec2 TexCoords;
out vec4 FragPosLightSpace;
flat out int MaterialId;

uniform mat4 u_Model;
uniform mat4 u_View;
uniform mat4 u_Projection;
uniform mat4 u_LightSpaceMatrix;

void main()
{
  FragPos = vec3(u_Model * vec4(a_Pos, 1.0));
  gl_Position = u_Projection * u_View * vec4(FragPos, 1.0);

  TexCoords = a_TexCoord;
  Normal = mat3(transpose(inverse(u_Model))) * a_Normal;
  MaterialId = int(a_MaterialId + 0.5);
  // normal offset reduces shadow acne on surfaces that are almost parallel to the sun
  FragPosLightSpace = u_LightSpaceMatrix * vec4(FragPos + normalize(Normal) * 0.04, 1.0);
}
