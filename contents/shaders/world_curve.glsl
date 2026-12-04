uniform vec4 uCurveAxis;
uniform vec3 uCurveProfile;

float curveDistance(vec3 world)
{
    return max(dot(world.xz - uCurveAxis.xy, uCurveAxis.zw) - uCurveProfile.x, 0.0);
}

float curveDrop(vec3 world)
{
    float distance = curveDistance(world);
    float bend = min(distance, uCurveProfile.z);
    return uCurveProfile.y * bend * (2.0 * distance - bend);
}

vec3 curveNormal(vec3 normal, vec3 world)
{
    float slope = 2.0 * uCurveProfile.y * min(curveDistance(world), uCurveProfile.z);
    normal.xz += slope * uCurveAxis.zw * normal.y;
    return normal;
}
