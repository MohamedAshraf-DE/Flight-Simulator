#version 330 core
out vec4 FragColor;

in vec3 TexCoords;

uniform samplerCube u_Skybox;

void main()
{
    // the photo is stored in sRGB; convert it to linear HDR units so the tone mapper reproduces it faithfully
    vec3 color = pow(texture(u_Skybox, TexCoords).rgb, vec3(2.2));
    FragColor = vec4(color * 1.6, 1.0);
}
