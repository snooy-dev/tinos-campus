#version 330 core

in vec2 vUv;
out vec4 fragColor;

uniform sampler2D uSceneColor;
uniform sampler2D uSceneDepth;
uniform sampler2D uFog;
uniform sampler2D uFogDistance;
uniform mat4 uInverseViewProjection;

vec3 unproject(float depth)
{
    vec4 world = uInverseViewProjection * vec4(vUv * 2.0 - 1.0, depth * 2.0 - 1.0, 1.0);
    return world.xyz / world.w;
}

vec3 toLinear(vec3 rgb)
{
    return mix(rgb / 12.92, pow((rgb + 0.055) / 1.055, vec3(2.4)),
        greaterThan(rgb, vec3(0.04045)));
}

vec3 toSrgb(vec3 linear)
{
    linear = clamp(linear, 0.0, 1.0);
    return mix(12.92 * linear, 1.055 * pow(linear, vec3(1.0 / 2.4)) - 0.055,
        greaterThan(linear, vec3(0.0031308)));
}

void main()
{
    float depth = texture(uSceneDepth, vUv).r;
    float distanceToSurface = min(length(unproject(depth) - unproject(0.0)), 44.0);
    ivec2 size = textureSize(uFog, 0);
    vec2 coord = vUv * vec2(size) - 0.5;
    ivec2 cell = ivec2(floor(coord));
    vec2 local = fract(coord);
    vec4 fog = vec4(0.0);
    float sum = 0.0;
    vec4 closest = vec4(0.0, 0.0, 0.0, 1.0);
    float closestDepth = 0.0;
    float bestDifference = 1000.0;
    float depthTolerance = max(0.10, 0.025 * distanceToSurface);
    for (int y = 0; y <= 1; ++y)
    {
        for (int x = 0; x <= 1; ++x)
        {
            ivec2 pixel = clamp(cell + ivec2(x, y), ivec2(0), size - 1);
            float sampleDistance = texelFetch(uFogDistance, pixel, 0).r;
            float difference = abs(distanceToSurface - sampleDistance);
            vec2 bilinear = mix(1.0 - local, local, vec2(x, y));
            float weight = bilinear.x * bilinear.y * exp2(-difference / depthTolerance);
            vec4 sampleFog = texelFetch(uFog, pixel, 0);
            if (difference < bestDifference)
            {
                closest = sampleFog;
                closestDepth = sampleDistance;
                bestDifference = difference;
            }
            fog += weight * sampleFog;
            sum += weight;
        }
    }
    if (sum > 0.05)
        fog /= sum;
    else
    {
        // shortcut: rescale the nearest ray on subpixel silhouettes, add a full-resolution edge march if needed.
        float visibleFraction = clamp(distanceToSurface / max(closestDepth, 0.001), 0.0, 1.0);
        float transmittance = pow(max(closest.a, 0.001), visibleFraction);
        fog = vec4(closest.rgb * (1.0 - transmittance) / max(1.0 - closest.a, 0.001), transmittance);
    }
    vec3 scene = toLinear(texture(uSceneColor, vUv).rgb);
    fragColor = vec4(toSrgb(scene * fog.a + fog.rgb), 1.0);
}
