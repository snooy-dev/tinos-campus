#version 330 core

in vec2 uv;
uniform sampler2D uTexture;
uniform bool uHasTexture;
uniform vec4 uColor;
uniform vec4 uRect;
uniform float uRadius;
out vec4 color;

void main()
{
    vec4 sampleColor = uHasTexture ? texture(uTexture, uv) : vec4(1.0);
    color = sampleColor * vec4(uColor.rgb * uColor.a, uColor.a);
    if (uRadius > 0.0)
    {
        vec2 halfSize = 0.5 * uRect.zw;
        float radius = min(uRadius, min(halfSize.x, halfSize.y));
        vec2 offset = abs((2.0 * uv - 1.0) * halfSize) - halfSize + radius;
        float distance = length(max(offset, vec2(0.0))) + min(max(offset.x, offset.y), 0.0) - radius;
        float feather = max(0.5 * fwidth(distance), 0.0001);
        color *= 1.0 - smoothstep(-feather, feather, distance);
    }
}
