#version 430 core
// Bloom up-sampling with a 3x3 tent filter; results are additively blended into the next larger mip.
in vec2 TexCoords;
out vec4 FragColor;

uniform sampler2D u_Source;
uniform vec2 u_SourceTexel;
uniform float u_Radius;

void main()
{
  vec2 t = u_SourceTexel * u_Radius;
  vec2 uv = TexCoords;
  vec3 r = texture(u_Source, uv).rgb * 4.0;
  r += (texture(u_Source, uv + vec2(-t.x, 0)).rgb + texture(u_Source, uv + vec2(t.x, 0)).rgb +
        texture(u_Source, uv + vec2(0, -t.y)).rgb + texture(u_Source, uv + vec2(0, t.y)).rgb) * 2.0;
  r += texture(u_Source, uv + vec2(-t.x, -t.y)).rgb + texture(u_Source, uv + vec2(t.x, -t.y)).rgb +
       texture(u_Source, uv + vec2(-t.x, t.y)).rgb + texture(u_Source, uv + vec2(t.x, t.y)).rgb;
  FragColor = vec4(r / 16.0, 1.0);
}
