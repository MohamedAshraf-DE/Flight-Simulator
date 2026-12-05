// ---------------------------------------------------------------------------------------------------------------------
// common.glsl - shared lighting & atmosphere model
//
// Included (via the #include pre-processor in gfx::gl::load_shader_source) by the sky, terrain, aircraft and effect
// shaders. Everything that is lit by the sun or seen through the atmosphere goes through these functions, which keeps
// the sky, the haze over distant mountains, the clouds and the aircraft visually consistent.
//
// Units: radiance in arbitrary HDR units (sun illuminance ~20). The image is exposed and tone mapped at the very end
// (composite.frag), so all of these values are linear and may exceed 1.0.
// ---------------------------------------------------------------------------------------------------------------------

uniform vec3 u_SunDirection;   // normalized, towards the sun
uniform vec3 u_SunColor;       // sun illuminance after transmittance through the atmosphere
uniform vec3 u_SkyAmbient;     // average sky radiance
uniform vec3 u_GroundAmbient;  // radiance of the (sun lit) ground, used for bounce light and reflections
uniform float u_Time;
uniform float u_FogDensity;    // haze extinction coefficient at sea level (1/m)
uniform float u_FogHeight;     // haze scale height (m)
uniform float u_CloudAltitude;
uniform float u_CloudCoverage;
uniform vec2 u_CloudWind;
uniform float u_SkyMips;
uniform sampler2D u_NoiseTexture;   // RGBA tileable fBm noise (4 decorrelated channels)
uniform samplerCube u_SkyCubemap;   // sky radiance, rendered by sky_lut.frag

const float PI = 3.14159265359;
const float FOG_FAR_START = 105000.0;  // beyond this, geometry fades completely into the horizon haze
const float FOG_FAR_END = 145000.0;    // (camera far plane is 150 km)

float saturate(float x) { return clamp(x, 0.0, 1.0); }
vec3 saturate(vec3 x) { return clamp(x, 0.0, 1.0); }
float luminance(vec3 c) { return dot(c, vec3(0.2126, 0.7152, 0.0722)); }

// ------------------------------------------------------------------ sky ---------------------------------------------

vec3 skyRadiance(vec3 dir) { return textureLod(u_SkyCubemap, dir, 0.0).rgb; }

// sky light arriving at a surface with normal n (cheap irradiance approximation from the blurred sky cube map)
vec3 skyIrradiance(vec3 n)
{
  vec3 sky = textureLod(u_SkyCubemap, normalize(vec3(n.x, max(n.y, 0.0) + 0.35, n.z)), u_SkyMips - 1.0).rgb;
  return mix(u_GroundAmbient, sky, saturate(n.y * 0.5 + 0.5)) * PI;
}

// colour of the haze / horizon in direction dir: the sky radiance just above the horizon
vec3 hazeColor(vec3 dir)
{
  vec3 d = normalize(vec3(dir.x, max(dir.y, 0.0) * 0.5 + 0.015, dir.z));
  return textureLod(u_SkyCubemap, d, 1.0).rgb;
}

// Henyey-Greenstein phase function, normalized so that the isotropic phase function equals 1.0
float phaseHG(float cosTheta, float g)
{
  float g2 = g * g;
  return (1.0 - g2) / pow(1.0 + g2 - 2.0 * g * cosTheta, 1.5);
}

// ------------------------------------------------------------------ aerial perspective ------------------------------

// optical depth of the exponential height fog between a (camera) and b
float fogOpticalDepth(vec3 a, vec3 b)
{
  float dist = length(b - a);
  float dh = b.y - a.y;
  float ea = exp(-max(a.y, -500.0) / u_FogHeight);
  // integral of exp(-h/H) along the segment, divided by its length
  float avg = abs(dh) > 1.0 ? (ea - exp(-max(b.y, -500.0) / u_FogHeight)) * u_FogHeight / dh : ea;
  return u_FogDensity * dist * avg;
}

// Atmospheric perspective: distant objects lose contrast and take on the colour of the sky behind them.
// Extinction is slightly wavelength dependent (blue scatters more) which gives distant mountains a blue tint.
vec3 applyAerialPerspective(vec3 color, vec3 camPos, vec3 pos)
{
  vec3 v = pos - camPos;
  float dist = length(v);
  vec3 dir = v / max(dist, 1e-3);
  float od = fogOpticalDepth(camPos, pos);
  vec3 transmittance = exp(-od * vec3(0.80, 0.95, 1.20));
  vec3 inscatter = hazeColor(dir) * (1.0 - transmittance);
  vec3 result = color * transmittance + inscatter;
  // hide the far clipping plane: fade into the horizon colour
  float farFade = smoothstep(FOG_FAR_START, FOG_FAR_END, dist);
  return mix(result, hazeColor(dir), farFade);
}

// ------------------------------------------------------------------ clouds ------------------------------------------

// cloud density in [0, 1] of the cloud layer at world position xz.
// lod = mip level of the base octave (explicit, so it can be used in divergent control flow)
float cloudDensity(vec2 xz, float lod)
{
  vec2 p = xz + u_CloudWind * u_Time;
  vec2 uv = p / 22000.0;
  // 4 octaves from 4 decorrelated noise channels, each octave rotated to hide the texture tiling
  float n = textureLod(u_NoiseTexture, uv, lod).r * 0.52;
  n += textureLod(u_NoiseTexture, mat2(0.8, -0.6, 0.6, 0.8) * uv * 2.63 + 0.31, lod + 1.4).g * 0.27;
  n += textureLod(u_NoiseTexture, mat2(0.6, 0.8, -0.8, 0.6) * uv * 6.91 + 0.73, lod + 2.8).b * 0.14;
  n += textureLod(u_NoiseTexture, uv * 17.3 + 0.17, lod + 4.1).a * 0.07;
  float threshold = mix(0.68, 0.34, u_CloudCoverage);
  return smoothstep(threshold, threshold + 0.22, n);
}

// mip level for the cloud texture seen at distance t along a ray with vertical component rdy
float cloudLod(float t, float rdy)
{
  float footprint = t * 0.0009 / max(abs(rdy), 0.06);  // ~1 pixel at 1080p, stretched at grazing angles
  return max(log2(footprint / (22000.0 / 256.0)), 0.0);
}

// Lit cloud layer along a ray, limited to maxDist. Returns premultiplied colour (rgb) and opacity (a).
// The layer is a thin slab: lighting approximates self-shadowing by sampling the density towards the sun.
vec4 cloudLayer(vec3 ro, vec3 rd, float maxDist)
{
  if (u_CloudCoverage <= 0.0 || abs(rd.y) < 1e-4) return vec4(0.0);
  float t = (u_CloudAltitude - ro.y) / rd.y;
  if (t <= 0.0 || t > maxDist) return vec4(0.0);

  vec3 p = ro + rd * t;
  float lod = cloudLod(t, rd.y);
  float d = cloudDensity(p.xz, lod);
  if (d <= 0.001) return vec4(0.0);

  float alpha = 1.0 - exp(-d * 5.0);

  // density between this point and the sun -> self shadowing
  vec2 toSun = u_SunDirection.xz / max(u_SunDirection.y, 0.2) * 450.0;
  float ds = cloudDensity(p.xz + toSun, lod + 1.0) * 0.6 + cloudDensity(p.xz + toSun * 2.2, lod + 1.5) * 0.4;
  float sunTransmittance = exp(-(ds * 1.8 + d * 0.9));

  bool below = ro.y < u_CloudAltitude;
  float cosTheta = dot(rd, u_SunDirection);
  // forward scattering (silver lining) + some back scattering
  float phase = mix(phaseHG(cosTheta, -0.15), phaseHG(cosTheta, 0.75), 0.35);
  // the sun lit top is bright, the base we see from below is darker (light has to go through the cloud)
  float facing = below ? mix(1.0, 0.30, d) : 1.0;
  // "powder" term: thin edges are less bright than the dense core when lit from behind the viewer
  float powder = 1.0 - exp(-d * 3.0) * 0.6;

  vec3 direct = u_SunColor * sunTransmittance * phase * facing * powder * (0.75 / PI);
  vec3 ambient = u_SkyAmbient * (below ? 1.0 : 1.35) * (1.0 - 0.35 * d) + u_GroundAmbient * 0.4;
  vec3 color = direct + ambient;

  // the clouds themselves are seen through the atmosphere
  color = applyAerialPerspective(color, ro, p);
  // thin out with distance so the layer does not turn into a flat wall at the horizon
  alpha *= 1.0 - smoothstep(60000.0, 140000.0, t);
  // fade when the camera is (almost) inside the layer
  alpha *= smoothstep(30.0, 350.0, abs(ro.y - u_CloudAltitude));
  return vec4(color * alpha, alpha);
}

// fraction of sunlight that reaches pos through the cloud layer (cloud shadows on the ground)
float cloudShadow(vec3 pos)
{
  if (u_CloudCoverage <= 0.0 || pos.y > u_CloudAltitude) return 1.0;
  vec3 p = pos + u_SunDirection * ((u_CloudAltitude - pos.y) / max(u_SunDirection.y, 0.05));
  float d = cloudDensity(p.xz, 1.5);  // slightly blurred: soft shadow edges
  return mix(1.0, 0.30, smoothstep(0.0, 0.8, d));
}

// ------------------------------------------------------------------ BRDF --------------------------------------------

// GGX / Trowbridge-Reitz normal distribution
float distributionGGX(float NdotH, float roughness)
{
  float a = roughness * roughness;
  float a2 = a * a;
  float d = NdotH * NdotH * (a2 - 1.0) + 1.0;
  return a2 / (PI * d * d);
}

// Smith-Schlick geometry term (direct lighting)
float geometrySmith(float NdotV, float NdotL, float roughness)
{
  float k = (roughness + 1.0) * (roughness + 1.0) / 8.0;
  return (NdotV / (NdotV * (1.0 - k) + k)) * (NdotL / (NdotL * (1.0 - k) + k));
}

vec3 fresnelSchlick(float cosTheta, vec3 F0) { return F0 + (1.0 - F0) * pow(1.0 - cosTheta, 5.0); }

vec3 fresnelSchlickRoughness(float cosTheta, vec3 F0, float roughness)
{
  return F0 + (max(vec3(1.0 - roughness), F0) - F0) * pow(1.0 - cosTheta, 5.0);
}

// Cook-Torrance specular + Lambert diffuse for one directional light
vec3 brdfDirect(vec3 N, vec3 V, vec3 L, vec3 albedo, float roughness, float metallic, vec3 lightColor)
{
  vec3 H = normalize(V + L);
  float NdotL = max(dot(N, L), 0.0);
  float NdotV = max(dot(N, V), 1e-3);
  float NdotH = max(dot(N, H), 0.0);
  vec3 F0 = mix(vec3(0.04), albedo, metallic);
  vec3 F = fresnelSchlick(max(dot(H, V), 0.0), F0);
  float D = distributionGGX(NdotH, roughness);
  float G = geometrySmith(NdotV, NdotL, roughness);
  vec3 specular = D * G * F / (4.0 * NdotV * max(NdotL, 1e-3));
  vec3 kd = (1.0 - F) * (1.0 - metallic);
  return (kd * albedo / PI + specular) * lightColor * NdotL;
}

// ------------------------------------------------------------------ misc --------------------------------------------

// Bicubic B-spline texture filtering from 4 bilinear fetches (GPU Gems 2, ch. 20). Smooths out the blocky / star
// shaped artefacts of bilinear filtering when a low resolution texture (terrain data) is magnified a lot.
vec4 textureBicubic(sampler2D tex, vec2 uv, float lod)
{
  vec2 size = vec2(textureSize(tex, int(lod)));
  vec2 texel = 1.0 / size;
  vec2 p = uv * size - 0.5;
  vec2 f = fract(p);
  p -= f;
  vec2 f2 = f * f, f3 = f2 * f;
  vec2 w0 = (1.0 / 6.0) * (-f3 + 3.0 * f2 - 3.0 * f + 1.0);
  vec2 w1 = (1.0 / 6.0) * (3.0 * f3 - 6.0 * f2 + 4.0);
  vec2 w2 = (1.0 / 6.0) * (-3.0 * f3 + 3.0 * f2 + 3.0 * f + 1.0);
  vec2 w3 = (1.0 / 6.0) * f3;
  vec2 g0 = w0 + w1, g1 = w2 + w3;
  vec2 h0 = (w1 / g0 - 1.0 + p + 0.5) * texel;
  vec2 h1 = (w3 / g1 + 1.0 + p + 0.5) * texel;
  vec4 t00 = textureLod(tex, vec2(h0.x, h0.y), lod), t10 = textureLod(tex, vec2(h1.x, h0.y), lod);
  vec4 t01 = textureLod(tex, vec2(h0.x, h1.y), lod), t11 = textureLod(tex, vec2(h1.x, h1.y), lod);
  float sx = g1.x / (g0.x + g1.x), sy = g1.y / (g0.y + g1.y);
  return mix(mix(t00, t10, sx), mix(t01, t11, sx), sy);
}

// interleaved gradient noise, used to dither gradients and soften sampling patterns
float ign(vec2 pixel) { return fract(52.9829189 * fract(dot(pixel, vec2(0.06711056, 0.00583715)))); }
