#version 430 core
// MSAA resolve of the HDR scene. Each sample is weighted by 1 / (1 + brightness) ("Karis average"), which resolves
// edges against very bright backgrounds (sky, sun) as smoothly as a tone mapped image would.
in vec2 TexCoords;
out vec4 FragColor;

uniform sampler2DMS u_Color;
uniform int u_Samples;

void main()
{
  ivec2 p = ivec2(gl_FragCoord.xy);
  vec3 sum = vec3(0.0);
  float weights = 0.0;
  for (int i = 0; i < u_Samples; i++) {
    vec3 c = max(texelFetch(u_Color, p, i).rgb, vec3(0.0));
    float w = 1.0 / (1.0 + max(c.r, max(c.g, c.b)));
    sum += c * w;
    weights += w;
  }
  FragColor = vec4(sum / weights, 1.0);
}
