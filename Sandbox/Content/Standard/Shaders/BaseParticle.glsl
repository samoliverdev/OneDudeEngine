#ifndef VERTEX_INCLUDED
#define VERTEX_INCLUDED

#include Engine/ShaderLibrary/Base.glsl

BeginUniform(2, 0, CamDraw)
    Uniform mat4 projection;
    Uniform mat4 view;
    Uniform mat4 invProjection;
    Uniform mat4 invView;
EndUniform()

BeginUniform(1, 0, PerDraw)
    Uniform mat4 model;
EndUniform()

#if defined(VERTEX)

layout(location = 0) in vec3 pos;
#ifdef UV3
layout(location = 1) in vec3 texCoord;
#else
layout(location = 1) in vec2 texCoord;
#endif
layout(location = 2) in vec3 normal;
layout(location = 4) in vec3 tangents;


// Three affine rows, RGBA16F and two R32F values, 64 bytes per particle.
layout(location = 10) in mat3x4 modelInstancing;
#if defined(GFX_API) && __VERSION__ >= 420
// The experimental GLSL 450/460 pipeline binds four float4 attributes.
layout(location = 13) in vec4 packedParticle;
vec4 GetColor(){
    return vec4(unpackHalf2x16(floatBitsToUint(packedParticle.x)),
                unpackHalf2x16(floatBitsToUint(packedParticle.y)));
}
float GetParticleFrame(){ return packedParticle.z; }
float GetParticleCustomData(){ return packedParticle.w; }
#else
layout(location = 13) in vec4 particleColor;
layout(location = 14) in vec2 particleData;

vec4 GetColor(){ return particleColor; }
float GetParticleFrame(){ return particleData.x; }
float GetParticleCustomData(){ return particleData.y; }
#endif

// Row-major sheet, starting at the top left. Frame numbers can span multiple cycles.
vec2 ParticleFrameUV(vec2 uv, vec2 grid, float frame){
    float tile = mod(floor(frame), grid.x * grid.y);
    vec2 cell = vec2(mod(tile, grid.x), grid.y - 1.0 - floor(tile / grid.x));
    return (uv + cell) / grid;
}

mat4 GetModelMatrix(){
    return transpose(mat4(
        modelInstancing[0], 
        modelInstancing[1], 
        modelInstancing[2], 
        vec4(0,0,0,1)
    ));
}

vec4 GetLocalPos(){
    return vec4(pos, 1.0);
}

vec3 GetLocalNormal(){
    return normalize(normal);
}

vec3 GetLocalTangent(){
    return normalize(tangents);
}

#endif

#endif