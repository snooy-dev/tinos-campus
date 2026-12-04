#version 330 core

in vec3 vSkyDirection;

uniform vec3 uHorizonColor;
uniform vec3 uZenithColor;
uniform sampler2D uCloudTexture;
uniform vec3 uMiddleColor;
uniform vec3 uSunDirection;
uniform vec3 uCloudShade;
uniform vec3 uCloudLight;
uniform float uCloudOffset;

out vec4 fragColor;

vec3 toSrgb(vec3 linear)
{
    return mix(12.92 * linear, 1.055 * pow(linear, vec3(1.0 / 2.4)) - 0.055,
        greaterThan(linear, vec3(0.0031308)));
}

void main()
{
    vec3 direction = normalize(vSkyDirection);
    float height = direction.y;
    float elevation = asin(clamp(height, -1.0, 1.0));
    vec3 color = mix(uHorizonColor, uMiddleColor, smoothstep(0.0, 0.085, elevation));
    color = mix(color, uZenithColor, smoothstep(0.065, 0.23, elevation));
    float towardSun = max(dot(direction, uSunDirection), 0.0);
    float sunVisible = smoothstep(-0.10, 0.035, uSunDirection.y);
    float warmth = 1.0 - smoothstep(0.08, 0.65, uSunDirection.y);
    float halo = pow(towardSun, 13.0) * sunVisible * mix(0.16, 0.9, warmth);
    float innerGlow = pow(towardSun, 62.0) * sunVisible;
    vec3 sunColor = mix(vec3(1.0, 0.97, 0.89), vec3(0.982, 0.956, 0.509), warmth);
    color = mix(color, mix(sunColor, vec3(0.991, 0.521, 0.301), warmth), halo);
    color = mix(color, sunColor, innerGlow * 0.8);
    float diskEdge = max(fwidth(towardSun), 0.00002);
    float disk = smoothstep(0.99978 - diskEdge, 0.99978 + diskEdge, towardSun);
    color = mix(color, sunColor, disk * sunVisible * smoothstep(-0.004, 0.004, height));
    vec2 uv = vec2((atan(direction.z, direction.x) / 6.28318530718 + 0.5) * 6.0 + uCloudOffset,
        0.51 - elevation * 2.15);
    vec2 dx = dFdx(uv);
    vec2 dy = dFdy(uv);
    dx.x -= round(dx.x);
    dy.x -= round(dy.x);
    vec4 cloud = textureGrad(uCloudTexture, uv, dx, dy);
    if (height > 0.0 && uv.y >= 0.0 && uv.y <= 1.0)
    {
        float coverage = smoothstep(0.03, 0.98, cloud.a) * smoothstep(0.0, 0.025, height);
        float cloudLight = smoothstep(0.47, 0.93, dot(cloud.rgb, vec3(0.2126, 0.7152, 0.0722)));
        vec3 cloudColor = mix(uCloudShade, uCloudLight, cloudLight);
        cloudColor = mix(cloudColor, vec3(0.982, 0.956, 0.509), halo * 0.42);
        color = mix(color, cloudColor, coverage * 0.94);
    }
    fragColor = vec4(toSrgb(clamp(color, 0.0, 1.0)), 1.0);
}
