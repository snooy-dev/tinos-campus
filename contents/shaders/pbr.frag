#version 330 core

in vec3 vWorldPosition;
in vec3 vWorldNormal;
in vec2 vTexCoord;
in vec4 vLightPosition;
in vec4 vSpotPosition;

uniform vec4 uCamera;
uniform vec4 uBaseColor;
uniform float uMetallic;
uniform float uRoughness;
uniform float uAlphaCutoff;
uniform bool uHasNormals;
uniform bool uHasBaseTexture;
uniform bool uHasMetallicRoughnessTexture;
uniform sampler2D uBaseTexture;
uniform sampler2D uMetallicRoughnessTexture;
uniform vec3 uDirectionToLight = vec3(0.4, 1.0, 0.6);
uniform bool uShadowsEnabled = false;
uniform sampler2DShadow uShadowMap;
uniform vec3 uSkyAmbient = vec3(0.16);
uniform vec3 uGroundAmbient = vec3(0.16);
uniform vec4 uPlacementTint;
uniform vec3 uSpotPosition;
uniform vec3 uSpotDirection;
uniform vec3 uSpotRadiance;
uniform float uSpotRange;
uniform vec2 uSpotCone;
uniform sampler2DShadow uSpotShadowMap;
uniform vec3 uEmissive;
uniform bool uHasEmissiveTexture;
uniform sampler2D uEmissiveTexture;
uniform vec3 uRimColor = vec3(0.55, 0.7, 1.0);
uniform float uRimStrength = 0.25;
uniform float uRimPower = 3.0;

out vec4 fragColor;
const float pi = 3.14159265;

vec3 unitVector(vec3 value)
{
    return value * inversesqrt(max(dot(value, value), 1e-12));
}

vec3 toSrgb(vec3 linear)
{
    return mix(12.92 * linear, 1.055 * pow(linear, vec3(1.0 / 2.4)) - 0.055,
        greaterThan(linear, vec3(0.0031308)));
}

float shadowVisibility(sampler2DShadow shadowMap, vec4 lightPosition, float bias, float radius)
{
    if (lightPosition.w <= 0.0)
        return 1.0;
    vec3 projected = lightPosition.xyz / lightPosition.w * 0.5 + 0.5;
    if (any(lessThan(projected, vec3(0.0))) || any(greaterThan(projected, vec3(1.0))))
        return 1.0;

    vec2 texel = radius / vec2(textureSize(shadowMap, 0));
    float visibility = 0.0;
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x)
        {
            visibility += texture(shadowMap,
                vec3(projected.xy + vec2(x, y) * texel, projected.z - bias));
        }
    return visibility / 9.0;
}

vec3 directLight(vec3 normal, vec3 view, vec3 light, vec3 f0, vec3 albedo,
    float metallic, float roughness, float diffuseWeight)
{
    vec3 halfway = unitVector(light + view);
    float noL = max(dot(normal, light), 0.0);
    float noV = max(dot(normal, view), 0.0);
    float noH = clamp(dot(normal, halfway), 0.0, 1.0);
    float voH = clamp(dot(view, halfway), 0.0, 1.0);
    vec3 fresnel = f0 + (1.0 - f0) * pow(1.0 - voH, 5.0);
    float alpha = roughness * roughness;
    float alpha2 = alpha * alpha;
    float denominator = (1.0 - noH * noH) + noH * noH * alpha2;
    float distribution = alpha2 / (pi * denominator * denominator);
    float visibility = 0.5 / max(
        noL * sqrt(noV * noV * (1.0 - alpha2) + alpha2) +
        noV * sqrt(noL * noL * (1.0 - alpha2) + alpha2), 1e-6);
    vec3 diffuse = (1.0 - fresnel) * (1.0 - metallic) * albedo / pi;
    vec3 specular = distribution * visibility * fresnel;
    return diffuse * diffuseWeight + specular * noL;
}

void main()
{
    if (uPlacementTint.a > 0.0)
    {
        fragColor = uPlacementTint;
        return;
    }
    vec3 faceNormal = cross(dFdx(vWorldPosition), dFdy(vWorldPosition));
    vec3 normal = uHasNormals ? vWorldNormal : faceNormal;
    if (uHasNormals && !gl_FrontFacing)
        normal = -normal;
    normal = unitVector(normal);

    vec4 base = uBaseColor;
    if (uHasBaseTexture)
        base *= texture(uBaseTexture, vTexCoord);
    if (base.a < uAlphaCutoff)
        discard;
    vec2 metalRough = vec2(uMetallic, uRoughness);
    if (uHasMetallicRoughnessTexture)
        metalRough *= texture(uMetallicRoughnessTexture, vTexCoord).bg;

    float metallic = clamp(metalRough.x, 0.0, 1.0);
    float roughness = clamp(metalRough.y, 0.06, 1.0);
    vec3 light = unitVector(uDirectionToLight);
    vec3 view = unitVector(uCamera.xyz - uCamera.w * vWorldPosition);
    float noL = max(dot(normal, light), 0.0);
    float halfLambert = clamp(dot(normal, light) * 0.5 + 0.5, 0.0, 1.0);
    halfLambert *= halfLambert;
    float noV = max(dot(normal, view), 0.0);
    vec3 f0 = mix(vec3(0.04), base.rgb, metallic);

    float hemisphereWeight = clamp(normal.y * 0.5 + 0.5, 0.0, 1.0);
    vec3 ambient = mix(uGroundAmbient, uSkyAmbient, hemisphereWeight);
    float sunlight = smoothstep(0.0, 0.24, light.y);
    vec3 lightColor = mix(vec3(1.0, 0.58, 0.32), vec3(1.0), smoothstep(0.0, 0.65, light.y));
    float sunVisibility = uShadowsEnabled
        ? shadowVisibility(uShadowMap, vLightPosition, max(0.006 * (1.0 - noL), 0.0007), 2.2) : 1.0;
    vec3 color = directLight(normal, view, light, f0, base.rgb, metallic, roughness, halfLambert) * lightColor
        * (2.6 * sunlight * sunVisibility)
        + ambient * mix(base.rgb, f0, metallic);

    if (uSpotRange > 0.0)
    {
        vec3 toSpot = uSpotPosition - vWorldPosition;
        float distanceSquared = dot(toSpot, toSpot);
        vec3 towardSpot = unitVector(toSpot);
        float cone = smoothstep(uSpotCone.x, uSpotCone.y, dot(-towardSpot, uSpotDirection));
        float falloff = 1.0 - smoothstep(0.0, uSpotRange * uSpotRange, distanceSquared);
        float attenuation = cone * falloff * falloff / max(distanceSquared, 0.25);
        float spotNoL = max(dot(normal, towardSpot), 0.0);
        if (attenuation > 0.0 && spotNoL > 0.0)
        {
            float bias = max(0.0014 * (1.0 - spotNoL), 0.00024);
            float spotVisibility = shadowVisibility(uSpotShadowMap, vSpotPosition, bias, 1.3);
            color += directLight(normal, view, towardSpot, f0, base.rgb, metallic, roughness, spotNoL)
                * uSpotRadiance * (attenuation * spotVisibility);
        }
    }

    vec3 emission = uEmissive;
    if (uHasEmissiveTexture)
        emission *= texture(uEmissiveTexture, vTexCoord).rgb;
    color += emission;
    float rim = pow(1.0 - clamp(noV, 0.0, 1.0), max(uRimPower, 1.0));
    color += max(uRimColor, vec3(0.0)) * max(uRimStrength, 0.0) * rim * mix(0.18, 1.0, sunlight);
    fragColor = vec4(toSrgb(clamp(color, 0.0, 1.0)), 1.0);
}
