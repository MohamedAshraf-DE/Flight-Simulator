#version 430 core
// ---------------------------------------------------------------------------------------------------------------------
// Physically inspired shading for the aircraft (replaces the original Blinn-Phong model; the gfx::Phong material
// parameters still apply: ks scales the specular reflection and alpha (shininess) is converted to a GGX roughness).
//
//  * Cook-Torrance GGX specular + Lambert diffuse from the sun, with soft PCF shadows (self shadowing)
//  * image based ambient: diffuse sky irradiance and blurred sky reflections from the sky cube map; reflections that
//    point below the horizon reflect the sun lit ground instead, which visually anchors the aircraft in the scene
//  * per-part materials (painted airframe, tinted glass canopy, cockpit, pilot) via the material id attribute
//  * warm glow from the engine exhaust on the rear fuselage
// ---------------------------------------------------------------------------------------------------------------------
out vec4 FragColor;

in vec3 Normal;
in vec3 FragPos;
in vec2 TexCoords;
in vec4 FragPosLightSpace;
flat in int MaterialId;

#include "common.glsl"

uniform vec3 u_CameraPosition;

// original phong parameters (kept for compatibility)
uniform float ka;
uniform float kd;
uniform float ks;
uniform float alpha;

uniform bool u_ReceiveShadow;
uniform sampler2DShadow u_ShadowMap;

uniform bool u_UseTexture;
uniform sampler2D u_Texture1;
uniform vec3 u_SolidObjectColor;
uniform vec3 u_ExhaustPosition;
uniform vec3 u_ExhaustColor;

const vec2 POISSON[12] = vec2[](vec2(-0.326, -0.406), vec2(-0.840, -0.074), vec2(-0.696, 0.457), vec2(-0.203, 0.621),
                                vec2(0.962, -0.195), vec2(0.473, -0.480), vec2(0.519, 0.767), vec2(0.185, -0.893),
                                vec2(0.507, 0.064), vec2(0.896, 0.412), vec2(-0.322, -0.933), vec2(-0.792, -0.598));

float shadowFactor()
{
  if (!u_ReceiveShadow) return 1.0;
  vec3 p = FragPosLightSpace.xyz / FragPosLightSpace.w * 0.5 + 0.5;
  if (p.z > 1.0) return 1.0;
  vec2 texel = 1.0 / vec2(textureSize(u_ShadowMap, 0));
  // rotate the sampling disk per pixel: trades banding for fine noise
  float angle = ign(gl_FragCoord.xy) * 6.2831;
  mat2 rot = mat2(cos(angle), sin(angle), -sin(angle), cos(angle));
  float sum = 0.0;
  for (int i = 0; i < 12; i++) sum += texture(u_ShadowMap, vec3(p.xy + rot * POISSON[i] * texel * 2.0, p.z - 0.0005));
  return sum / 12.0;
}

// environment reflection: blurred sky above the horizon, lit ground below
vec3 environment(vec3 R, float roughness)
{
  vec3 sky = textureLod(u_SkyCubemap, normalize(vec3(R.x, max(R.y, 0.0), R.z)), roughness * u_SkyMips).rgb;
  vec3 ground = mix(hazeColor(R), u_GroundAmbient, 0.6);
  return mix(sky, ground, smoothstep(0.02, -0.2, R.y));
}

void main()
{
  vec3 N = normalize(Normal);
  if (!gl_FrontFacing) N = -N;  // thin parts (fins, pylons) are seen from both sides
  vec3 V = normalize(u_CameraPosition - FragPos);
  vec3 L = u_SunDirection;

  vec3 base = u_UseTexture ? texture(u_Texture1, TexCoords).rgb : pow(u_SolidObjectColor, vec3(2.2));

  // material model per part
  float roughness = clamp(sqrt(2.0 / (alpha + 2.0)) + 0.12, 0.05, 1.0);
  float metallic = 0.1;
  float specularScale = clamp(ks * 2.0, 0.0, 1.5);
  float opacity = 1.0;
  vec3 albedo = base;

  if (MaterialId == 1) {  // canopy: thin gold-tinted glass
    albedo = vec3(0.05, 0.04, 0.015);
    roughness = 0.04;
    metallic = 0.0;
    specularScale = 1.0;
    opacity = 0.45;
  } else if (MaterialId == 2) {  // cockpit tub / instrument panel
    albedo = vec3(0.03);
    roughness = 0.75;
    metallic = 0.0;
  } else if (MaterialId == 3) {  // pilot (olive flight suit, dark helmet visor)
    albedo = mix(vec3(0.06, 0.06, 0.04), base * 0.4, 0.3);
    roughness = 0.65;
    metallic = 0.0;
  } else {
    // painted airframe (the texture is a photo, i.e. already contains some lighting: darken it to a paint albedo);
    // the darker panel lines are slightly rougher
    albedo = base * 0.72;
    roughness = clamp(roughness + (0.5 - luminance(base)) * 0.25, 0.25, 0.8);
  }

  float NdotV = max(dot(N, V), 1e-3);
  vec3 F0 = mix(vec3(0.04), albedo, metallic);

  // sun
  float shadow = shadowFactor();
  vec3 direct = brdfDirect(N, V, L, albedo, roughness, metallic, u_SunColor * shadow);
  direct = mix(direct, direct * specularScale, 0.5);

  // image based ambient
  vec3 F = fresnelSchlickRoughness(NdotV, F0, roughness);
  vec3 diffuseAmbient = (1.0 - F) * (1.0 - metallic) * albedo / PI * skyIrradiance(N);
  vec3 R = reflect(-V, N);
  // the occlusion of the reflection by the aircraft itself is approximated by the sun shadow + facing
  float specOcclusion = mix(0.55, 1.0, shadow) * saturate(0.6 + N.y * 0.4);
  vec3 specularAmbient = environment(R, roughness) * F * specularScale * specOcclusion;

  // engine exhaust glow (point light)
  vec3 toExhaust = u_ExhaustPosition - FragPos;
  float d2 = dot(toExhaust, toExhaust);
  vec3 exhaust = albedo / PI * u_ExhaustColor * max(dot(N, toExhaust * inversesqrt(d2)), 0.0) / (1.0 + d2 * 0.8);

  vec3 color;
  if (MaterialId == 1) {
    // premultiplied alpha: the tinted transmission is weighted by opacity, reflections are added on top
    vec3 fresnel = fresnelSchlick(NdotV, vec3(0.05));
    vec3 reflection = environment(R, roughness) * fresnel + direct;
    color = (diffuseAmbient + exhaust) * opacity + reflection;
    opacity = clamp(opacity + luminance(fresnel) * 0.5, 0.0, 1.0);
  } else {
    color = direct + diffuseAmbient + specularAmbient + exhaust;
  }

  color = applyAerialPerspective(color, u_CameraPosition, FragPos);
  FragColor = vec4(color, opacity);
}
