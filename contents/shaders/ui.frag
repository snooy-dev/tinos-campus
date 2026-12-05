#version 330 core

in vec2 uv;
uniform sampler2D uTexture;
uniform bool uHasTexture;
uniform vec4 uColor;
uniform vec4 uRect;
uniform float uRadius;
uniform float uCutoutRadius;
out vec4 color;

void main()
{
    vec4 sampleColor = uHasTexture ? texture(uTexture, uv) : vec4(1.0);
    color = sampleColor * vec4(uColor.rgb * uColor.a, uColor.a);
    if (uCutoutRadius > 0.0)
    {
        float distance = length((uv - 0.5) * uRect.zw) - uCutoutRadius;
        float edge = max(fwidth(distance) * 0.5, 0.001);
        color *= smoothstep(-edge, edge, distance);
    }
    if (uRadius > 0.0)
    {
        vec2 halfSize = uRect.zw * 0.5;
        float radius = min(uRadius, min(halfSize.x, halfSize.y));
        vec2 corner = abs((uv - 0.5) * uRect.zw) - halfSize + radius;
        float distance = length(max(corner, 0.0)) + min(max(corner.x, corner.y), 0.0) - radius;
        float edge = max(fwidth(distance) * 0.5, 0.001);
        color *= 1.0 - smoothstep(-edge, edge, distance);
    }
}
