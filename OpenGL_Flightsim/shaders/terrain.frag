#version 430 core
// ---------------------------------------------------------------------------------------------------------------------
// Terrain shading
//
//  albedo   : satellite image (linear space) + procedural detail at several scales: macro tint variation,
//             agricultural field patchwork, forest canopy, rock on steep slopes and snow on high peaks.
//             Procedural detail is faded out by its screen-space frequency (fwidth) to avoid aliasing.
//  lighting : sun (Lambert) x [pre-computed terrain self shadows] x [cloud shadows] x [aircraft shadow map]
//             + sky ambient (sky cube map) x ambient occlusion
//  water    : lakes get Fresnel reflections of the sky and clouds, animated ripples and a sun glint
//  finally  : aerial perspective (height fog) and the cloud layer between camera and ground
// ---------------------------------------------------------------------------------------------------------------------
out vec4 FragColor;

in vec3 FragPos;
in vec2 TexCoord;

#include "common.glsl"

uniform sampler2D u_Texture;        // satellite colour (sRGB -> linear)
uniform sampler2D u_DetailTexture;  // higher zoom level satellite tile covering part of the map (optional)
uniform bool u_HasDetailTexture;
uniform vec4 u_DetailRect;          // uv rectangle (min.xy, max.xy) of the detail tile inside the base texture
uniform sampler2D u_SurfaceData;    // normal.x, normal.z, ambient occlusion, water mask
uniform sampler2D u_TerrainShadow;  // sun visibility
uniform sampler2DShadow u_ShadowMap;
uniform mat4 u_LightSpaceMatrix;
uniform bool u_UseShadowMap;
uniform vec3 u_CameraPos;
uniform float u_TexelSize;

float hash12(vec2 p)
{
  vec3 p3 = fract(vec3(p.xyx) * 0.1031);
  p3 += dot(p3, p3.yzx + 33.33);
  return fract((p3.x + p3.y) * p3.z);
}

// Anti-tiling noise: two lookups of the tileable noise texture at non-commensurate scales and rotated against each
// other. A single lookup repeats every `scale` metres, which shows up as a regular grid at grazing angles.
float noise(vec2 worldPos, float scale, int channel)
{
  float a = texture(u_NoiseTexture, worldPos / scale)[channel];
  float b = texture(u_NoiseTexture, mat2(0.788, -0.616, 0.616, 0.788) * worldPos / (scale * 1.37) + 0.37)[channel];
  return clamp(0.5 + (a + b - 1.0) * 0.75, 0.0, 1.0);
}

// shadow of the aircraft (only matters when flying low)
float aircraftShadow(vec3 pos)
{
  if (!u_UseShadowMap) return 1.0;
  vec4 ls = u_LightSpaceMatrix * vec4(pos, 1.0);
  vec3 p = ls.xyz / ls.w * 0.5 + 0.5;
  if (any(lessThan(p, vec3(0.0))) || any(greaterThan(p, vec3(1.0)))) return 1.0;
  float s = 0.0;
  vec2 texel = 1.0 / vec2(textureSize(u_ShadowMap, 0));
  for (int x = -1; x <= 1; x++)
    for (int y = -1; y <= 1; y++) s += texture(u_ShadowMap, vec3(p.xy + vec2(x, y) * texel * 1.5, p.z - 0.002));
  return mix(0.25, 1.0, s / 9.0);
}

void main()
{
  vec3 toCamera = u_CameraPos - FragPos;
  float dist = length(toCamera);
  vec3 V = toCamera / dist;
  vec2 wp = FragPos.xz;

  // when the 100 m/texel terrain data is strongly magnified (near the camera), bilinear filtering produces blocky,
  // star shaped artefacts: use smooth bicubic filtering there instead
  vec2 texelFootprint = fwidth(TexCoord * vec2(textureSize(u_Texture, 0)));
  bool magnified = max(texelFootprint.x, texelFootprint.y) < 0.5;
  vec4 surface = magnified ? textureBicubic(u_SurfaceData, TexCoord, 0.0) : texture(u_SurfaceData, TexCoord);
  vec3 N = normalize(vec3(surface.x, sqrt(max(1.0 - dot(surface.xy, surface.xy), 0.0)), surface.y));
  float ao = surface.z;
  float water = smoothstep(0.35, 0.75, surface.w);
  float slope = 1.0 - N.y;

  vec3 sat = magnified ? textureBicubic(u_Texture, TexCoord, 0.0).rgb : texture(u_Texture, TexCoord).rgb;
  // Higher resolution imagery where available, applied as high-pass detail: base * (hires / hires low-passed).
  // Keeps the colours of the base map (no seams), adds the sharper structure; fades out at the tile border.
  if (u_HasDetailTexture) {
    vec2 duv = (TexCoord - u_DetailRect.xy) / (u_DetailRect.zw - u_DetailRect.xy);
    vec3 hi = texture(u_DetailTexture, duv).rgb;
    float baseLod = max(textureQueryLod(u_DetailTexture, duv).x, 0.0) + 1.0;
    vec3 lo = textureLod(u_DetailTexture, duv, baseLod).rgb;
    vec2 edge = min(duv, 1.0 - duv);
    float inside = smoothstep(0.0, 0.03, min(edge.x, edge.y));
    vec3 ratio = clamp(hi / max(lo, vec3(0.002)), 0.55, 1.8);
    sat *= mix(vec3(1.0), mix(vec3(luminance(ratio)), ratio, 0.5), inside * 0.85);
  }

  float lum = luminance(sat);
  float greenness = sat.g / (sat.r + sat.g + sat.b + 1e-4);

  // --- procedural detail ---------------------------------------------------------------------------------------------
  float nMacro = noise(wp, 5300.0, 0);
  float nMid = noise(wp, 620.0, 1);
  float nFine = noise(wp, 57.0, 2);
  float nMicro = noise(wp, 9.1, 3);

  // classify the satellite colour: dark green = forest, brighter = meadows / fields
  float forest = (1.0 - smoothstep(0.022, 0.06, lum)) * smoothstep(0.38, 0.46, greenness);
  float open = (1.0 - forest) * (1.0 - water) * (1.0 - smoothstep(0.08, 0.2, slope));

  // brighten the (quite dark) satellite imagery a little, reduce its saturation and its yellow cast
  // (satellite imagery is much darker than real surface albedo, e.g. grass ~0.2)
  vec3 albedo = mix(vec3(lum), sat, 0.72) * vec3(1.62, 1.66, 1.80);

  // large scale tint variation breaks up the uniformity of the imagery
  albedo *= mix(vec3(0.84, 0.90, 0.96), vec3(1.10, 1.05, 0.94), nMacro);
  albedo *= mix(0.80, 1.18, nMid);

  // agricultural patchwork: a rotated, jittered grid of fields with individual tints, plus darker field borders
  {
    mat2 rot = mat2(0.94, 0.34, -0.34, 0.94);
    vec2 fp = rot * wp / vec2(210.0, 140.0) + vec2(nMid, nMacro) * 1.7;
    vec2 cell = floor(fp);
    float h = hash12(cell);
    float h2 = hash12(cell + 17.0);
    vec3 tint = mix(vec3(0.82, 0.92, 0.76), vec3(1.18, 1.10, 0.86), h);
    tint = mix(tint, vec3(1.06, 1.12, 0.90), step(0.65, h2) * 0.6);
    tint = mix(tint, vec3(0.74, 0.78, 0.68), step(0.88, h2));  // freshly ploughed / dark fields
    vec2 f = fract(fp);
    vec2 fw = fwidth(fp);
    float border = 1.0 - min(smoothstep(0.0, 0.03 + fw.x, f.x) * smoothstep(1.0, 0.97 - fw.x, f.x),
                             smoothstep(0.0, 0.03 + fw.y, f.y) * smoothstep(1.0, 0.97 - fw.y, f.y));
    float visible = 1.0 - smoothstep(0.06, 0.22, max(fw.x, fw.y));  // fade out before the pattern aliases
    float strength = open * visible * (1.0 - smoothstep(900.0, 1500.0, FragPos.y));
    albedo = mix(albedo, albedo * tint * (1.0 - border * 0.25), strength * 0.6);
  }

  // forest canopy: high frequency light/dark variation
  albedo *= mix(1.0, mix(0.6, 1.3, nFine) * mix(0.85, 1.15, nMicro), forest);
  albedo *= mix(0.94, 1.06, nMicro);

  // rock on steep slopes
  float rock = smoothstep(0.22, 0.42, slope + (nMid - 0.5) * 0.18) * (1.0 - water);
  vec3 rockColor = vec3(0.21, 0.19, 0.17) * mix(0.75, 1.25, nFine) * mix(0.9, 1.1, nMicro);
  albedo = mix(albedo, rockColor, rock * 0.7);

  // snow on high, not too steep terrain
  float snow = smoothstep(2150.0, 2450.0, FragPos.y + (nMid - 0.5) * 350.0 + (nFine - 0.5) * 120.0);
  snow *= 1.0 - smoothstep(0.35, 0.6, slope + (nFine - 0.5) * 0.2);
  albedo = mix(albedo, vec3(0.80, 0.83, 0.88), snow);

  // detail normals: small relief (57 m) and rolling micro hills (620 m) from the noise texture. They fade out by their
  // screen space frequency (fwidth), i.e. exactly when they could no longer be resolved, instead of by distance.
  {
    float hx = noise(wp + vec2(6.0, 0.0), 57.0, 2) - nFine;
    float hz = noise(wp + vec2(0.0, 6.0), 57.0, 2) - nFine;
    float fadeFine = 1.0 - smoothstep(0.08, 0.35, length(fwidth(wp / 57.0)));
    float bump = mix(0.8, 1.8, forest) * (1.0 - water) * fadeFine;
    float mx = noise(wp + vec2(60.0, 0.0), 620.0, 1) - nMid;
    float mz = noise(wp + vec2(0.0, 60.0), 620.0, 1) - nMid;
    float fadeMid = 1.0 - smoothstep(0.08, 0.35, length(fwidth(wp / 620.0)));
    N = normalize(N - vec3(hx, 0.0, hz) * bump - vec3(mx, 0.0, mz) * 0.9 * (1.0 - water) * fadeMid);
  }

  // --- lighting ------------------------------------------------------------------------------------------------------
  vec3 L = u_SunDirection;
  float sunVisibility = texture(u_TerrainShadow, TexCoord).r * cloudShadow(FragPos) * aircraftShadow(FragPos);

  // animated ripples: two scrolling noise layers (fetched outside of the branch: implicit derivatives)
  vec2 r1 = texture(u_NoiseTexture, wp / 137.0 + u_Time * vec2(0.007, 0.004)).rg - 0.5;
  vec2 r2 = texture(u_NoiseTexture, mat2(0.6, -0.8, 0.8, 0.6) * wp / 43.0 - u_Time * vec2(0.006, 0.010)).ba - 0.5;
  // ripples are faded out by their on-screen size (before the texture repetition becomes visible as a lattice)
  float rippleFade1 = 1.0 - smoothstep(0.004, 0.02, length(fwidth(wp / 137.0)));
  float rippleFade2 = 1.0 - smoothstep(0.004, 0.02, length(fwidth(wp / 43.0)));

  vec3 color;
  if (water > 0.0) {
    // ripples stay visible as roughness when they are too small to be resolved
    vec2 ripple = r1 * rippleFade1 + r2 * 0.6 * rippleFade2;
    vec3 Nw = normalize(vec3(ripple.x * 0.5, 1.0, ripple.y * 0.5));
    // unresolved ripples become roughness
    float roughness = mix(0.22, 0.10, rippleFade1);

    vec3 R = reflect(-V, Nw);
    R.y = abs(R.y);
    float NdotV = max(dot(Nw, V), 0.0);
    float fresnel = 0.02 + 0.98 * pow(1.0 - NdotV, 5.0);
    fresnel *= 0.85;  // real lakes are never perfect mirrors

    // blurred sky + clouds reflection
    vec3 reflection = textureLod(u_SkyCubemap, R, 2.0).rgb;
    vec4 reflectedClouds = cloudLayer(FragPos, R, 1e9);
    reflection = reflection * (1.0 - reflectedClouds.a) + reflectedClouds.rgb * 0.75;

    // deep water colour, tinted by the satellite colour of the lake
    vec3 waterAlbedo = mix(vec3(0.006, 0.020, 0.026), sat * 0.5, 0.35);
    vec3 body = waterAlbedo * (u_SunColor * max(L.y, 0.0) * sunVisibility + u_SkyAmbient * PI) / PI;
    vec3 waterColor = mix(body, reflection, fresnel);

    // sun glint
    vec3 H = normalize(L + V);
    float spec = distributionGGX(max(dot(Nw, H), 0.0), roughness) * fresnelSchlick(max(dot(H, V), 0.0), vec3(0.02)).r;
    waterColor += u_SunColor * spec * max(dot(Nw, L), 0.0) * sunVisibility * 0.25;

    // land below
    vec3 land = albedo / PI * (u_SunColor * max(dot(N, L), 0.0) * sunVisibility + skyIrradiance(N) * ao * 1.3);
    color = mix(land, waterColor, water);
  } else {
    vec3 direct = u_SunColor * max(dot(N, L), 0.0) * sunVisibility;
    vec3 ambient = skyIrradiance(N) * ao * 1.3;  // slightly boosted: keeps shadowed valleys readable
    color = albedo / PI * (direct + ambient);
    // faint sheen on snow
    vec3 H = normalize(L + V);
    color += snow * u_SunColor * 0.02 * pow(max(dot(N, H), 0.0), 32.0) * sunVisibility;
  }

  // --- atmosphere ----------------------------------------------------------------------------------------------------
  color = applyAerialPerspective(color, u_CameraPos, FragPos);

  // clouds between the camera and the ground (when flying above the cloud layer)
  vec4 clouds = cloudLayer(u_CameraPos, -V, dist);
  color = color * (1.0 - clouds.a) + clouds.rgb;

  FragColor = vec4(color, 1.0);
}
