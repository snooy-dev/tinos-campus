#version 330 core
#include "world_curve.glsl"

layout(location = 0) in vec3 aPosition;
layout(location = 2) in vec2 aTexCoord;

layout(location = 3) in vec4 aJoints;
layout(location = 4) in vec4 aWeights;
uniform bool uHasSkin = false;
uniform mat4 uBones[32];
uniform mat4 uModel;
uniform samplerBuffer uMorphDeltas;
uniform int uMorphCount;
uniform int uMorphVertexCount;
uniform float uMorphWeights[32];

mat4 SkinMatrix()
{
    if (!uHasSkin) return mat4(1.0);
    ivec4 j=ivec4(aJoints);
    return aWeights.x*uBones[j.x]+aWeights.y*uBones[j.y]+aWeights.z*uBones[j.z]+aWeights.w*uBones[j.w];
}
uniform mat4 uLightViewProjection;

out vec2 vTexCoord;

void main()
{
    vec3 position = aPosition;
    for (int target = 0; target < uMorphCount; ++target)
    {
        float weight = uMorphWeights[target];
        if (weight == 0.0) continue;
        int texel = (target * uMorphVertexCount + gl_VertexID) * 2;
        position += weight * texelFetch(uMorphDeltas, texel).xyz;
    }
    vTexCoord = aTexCoord;
    vec4 world = uModel * SkinMatrix() * vec4(position, 1.0);
    world.y -= curveDrop(world.xyz);
    gl_Position = uLightViewProjection * world;
}
