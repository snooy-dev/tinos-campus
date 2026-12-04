#version 330 core
#include "world_curve.glsl"

in vec2 vUv;
layout(location = 0) out vec4 fogResult;
layout(location = 1) out float rayDistance;

uniform sampler2D uSceneDepth;
uniform mat4 uInverseViewProjection;
uniform float uDensity;
uniform float uTime;
uniform vec3 uFogColor;
uniform vec3 uSunDirection;
uniform mat4 uSunViewProjection;
uniform bool uSunShadows;
uniform sampler2DShadow uSunShadow;
uniform vec3 uSpotPosition;
uniform vec3 uSpotDirection;
uniform vec3 uSpotRadiance;
uniform float uSpotRange;
uniform vec2 uSpotCone;
uniform mat4 uSpotViewProjection;
uniform sampler2DShadow uSpotShadow;

const float maxDistance = 44.0;
const float fogCeiling = 4.6;
const int samples = 24;

vec3 unproject(float depth)
{
    vec4 world = uInverseViewProjection * vec4(vUv * 2.0 - 1.0, depth * 2.0 - 1.0, 1.0);
    return world.xyz / world.w;
}

float hash(vec3 p)
{
    p = fract(p * 0.1031);
    p += dot(p, p.yzx + 33.33);
    return fract((p.x + p.y) * p.z);
}

float noise(vec3 p)
{
    vec3 i = floor(p);
    vec3 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    vec2 lower = mix(vec2(hash(i), hash(i + vec3(0, 1, 0))),
        vec2(hash(i + vec3(1, 0, 0)), hash(i + vec3(1, 1, 0))), f.x);
    vec2 upper = mix(vec2(hash(i + vec3(0, 0, 1)), hash(i + vec3(0, 1, 1))),
        vec2(hash(i + vec3(1, 0, 1)), hash(i + vec3(1, 1, 1))), f.x);
    vec2 layers = mix(lower, upper, f.z);
    return mix(layers.x, layers.y, f.y);
}

float densityAt(vec3 world)
{
    world.y += curveDrop(world);
    vec3 drift = world * vec3(0.49, 0.78, 0.43) - vec3(0.033, 0.0, 0.018) * uTime;
    float pattern = 0.72 * noise(drift) + 0.28 * noise(drift * 2.1 + vec3(11.3));
    float height = exp(-max(world.y, 0.0) * 1.10) * (1.0 - smoothstep(3.1, fogCeiling, world.y));
    return uDensity * height * mix(0.32, 1.65, smoothstep(0.23, 0.78, pattern));
}

float shadowAt(sampler2DShadow map, mat4 transform, vec3 world, float bias)
{
    vec4 clip = transform * vec4(world, 1.0);
    if (clip.w <= 0.0) return 1.0;
    vec3 uvDepth = clip.xyz / clip.w * 0.5 + 0.5;
    if (any(lessThan(uvDepth, vec3(0.0))) || any(greaterThan(uvDepth, vec3(1.0)))) return 1.0;
    return textureLod(map, vec3(uvDepth.xy, uvDepth.z - bias), 0.0);
}

float phase(float cosine)
{
    const float g = 0.32;
    float angular = 1.0 + g * g - 2.0 * g * cosine;
    return (1.0 - g * g) / (angular * sqrt(angular));
}

vec3 spotAt(vec3 world, vec3 ray)
{
    vec3 toLight = uSpotPosition - world;
    float d2 = dot(toLight, toLight);
    float range2 = uSpotRange * uSpotRange;
    if (d2 >= range2) return vec3(0.0);
    vec3 light = toLight * inversesqrt(max(d2, 1e-6));
    float cone = smoothstep(uSpotCone.x, uSpotCone.y, dot(-light, uSpotDirection));
    if (cone <= 0.0) return vec3(0.0);
    float falloff = 1.0 - smoothstep(0.0, range2, d2);
    float visibility = shadowAt(uSpotShadow, uSpotViewProjection, world, 0.00028);
    return uSpotRadiance * (0.40 * visibility * cone * falloff * falloff * phase(dot(light, ray)) / max(d2, 0.35));
}

void main()
{
    vec3 origin = unproject(0.0);
    vec3 segment = unproject(texture(uSceneDepth, vUv).r) - origin;
    float lengthToSurface = length(segment);
    rayDistance = min(lengthToSurface, maxDistance);
    fogResult = vec4(0.0, 0.0, 0.0, 1.0);
    if (rayDistance < 0.001) return;
    vec3 ray = segment / lengthToSurface;

    float start = 0.0;
    float end = rayDistance;
    if (origin.y > fogCeiling)
    {
        if (ray.y >= 0.0) return;
        start = (fogCeiling - origin.y) / ray.y;
    }
    else if (ray.y > 0.0)
        end = min(end, (fogCeiling - origin.y) / ray.y);
    if (start >= end) return;

    float sun = smoothstep(0.0, 0.32, uSunDirection.y) * phase(dot(ray, uSunDirection));
    vec3 sunFog = mix(vec3(0.32, 0.17, 0.08), vec3(0.24, 0.28, 0.34),
        smoothstep(0.0, 0.6, uSunDirection.y)) * sun;
    float jitter = mix(0.25, 0.75, hash(vec3(floor(gl_FragCoord.xy), 17.0)));
    float transmittance = 1.0;
    vec3 scatter = vec3(0.0);
    float previous = start;
    for (int i = 0; i < samples; ++i)
    {
        float fraction = float(i + 1) / float(samples);
        float next = mix(start, end, fraction * (0.32 + 0.68 * fraction));
        vec3 world = origin + ray * mix(previous, next, jitter);
        float opacity = 1.0 - exp(-densityAt(world) * (next - previous));
        vec3 illumination = uFogColor;
        if (sun > 0.0)
            illumination += sunFog * (uSunShadows ? shadowAt(uSunShadow, uSunViewProjection, world, 0.0007) : 1.0);
        if (uSpotRange > 0.0)
            illumination += spotAt(world, ray);
        scatter += transmittance * opacity * illumination;
        transmittance *= 1.0 - opacity;
        if (transmittance < 0.015) break;
        previous = next;
    }
    fogResult = vec4(scatter, transmittance);
}
