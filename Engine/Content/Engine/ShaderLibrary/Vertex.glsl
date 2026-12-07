#ifndef VERTEX_INCLUDED
#define VERTEX_INCLUDED

#include Engine/ShaderLibrary/Base.glsl
#include Engine/ShaderLibrary/CameraData.glsl

const int MAX_BONES = 120;
const int MAX_BONE_INFLUENCE = 4;

#if defined(OpenGL_API) && defined(UseUniformBuffer) && !defined(GFX_API)
    uniform mat4 model;
#else

BeginUniform(1, 0, PerDraw)
    Uniform mat4 model;
EndUniform()

#if defined(GFX_API) && (defined(SKINNED) || defined(SKINNED2))
BeginUniform(1, 1, PerDrawSkin)
    mat4 animated[MAX_BONES];
EndUniform()
#endif

#endif

#if defined(VERTEX)

layout(location = 0) in vec3 pos;
#ifdef UV3
layout(location = 1) in vec3 texCoord;
#else
layout(location = 1) in vec2 texCoord;
#endif
layout(location = 2) in vec3 normal;
layout(location = 3) in vec4 aColor;
layout(location = 4) in vec3 tangents;

//#if defined(SKINNED) || defined(SKINNED2)
layout(location = 5) in ivec4 boneIds;
layout(location = 6) in vec4 weights;
//#endif

//#ifdef INSTANCING
    #if defined(OpenGL_API) || defined(Vulkan_API)
    layout(location = 10) in mat4 modelInstancing;
    #else   
    layout(location = 10) in vec4 a_ModelMatrix_0;
    layout(location = 11) in vec4 a_ModelMatrix_1;
    layout(location = 12) in vec4 a_ModelMatrix_2;
    layout(location = 13) in vec4 a_ModelMatrix_3;
    #endif
//#endif

#if defined(INDIRECT) && defined(OpenGL_API) && !defined(GFX_API) && __VERSION__ >= 460
#define OD_GPU_DRIVEN_VERTEX
struct GpuDrivenInstance {
    mat4 modelMatrix;
    vec4 boundsCenter;
    vec4 boundsExtents;
};
layout(std430, binding = 0) readonly buffer GpuDrivenInstances {
    GpuDrivenInstance gpuDrivenInstances[];
};
layout(std430, binding = 3) readonly buffer GpuDrivenVisibleIndices {
    uint gpuDrivenVisibleIndices[];
};

mat4 GetGpuDrivenModelMatrix(){
    uint instance = gpuDrivenVisibleIndices[gl_BaseInstance + gl_InstanceID];
    return gpuDrivenInstances[instance].modelMatrix;
}
#endif

#if defined(OpenGL_API) && !defined(GFX_API)

#if defined(SKINNED)
    uniform mat4 animated[MAX_BONES];
#endif

#if defined(SKINNED2)
#ifdef OD_GPU_DRIVEN_VERTEX
layout(std430, binding = 4) readonly buffer GpuDrivenBones {
    mat4 boneMatrices[];
};
mat4 LoadBoneMatrix(int bone){
    uint slot = gpuDrivenVisibleIndices[gl_BaseInstance + gl_InstanceID];
    int firstBone = int(gpuDrivenInstances[slot].boundsExtents.w);
    return boneMatrices[firstBone + bone];
}
#else
layout(std140) uniform PerDrawData {
    mat4 animated[MAX_BONES];
};
#endif
#endif

#endif


/*
#ifdef SKINNED
#undef INSTANCING
#endif
*/

vec4 GetPerInstanceData(){
    #if defined(OD_GPU_DRIVEN_VERTEX)
        mat4 instance = GetGpuDrivenModelMatrix();
        return vec4(instance[0][3], instance[1][3], instance[2][3], instance[3][3]);
    #elif !defined(OpenGL_API)
        return vec4(model[0][3], model[1][3], model[2][3], model[3][3]);
    #else

    #ifdef INSTANCING
        return vec4(modelInstancing[0][3], modelInstancing[1][3], modelInstancing[2][3], modelInstancing[3][3]);
    #else 
        return vec4(model[0][3], model[1][3], model[2][3], model[3][3]);
    #endif

    #endif
}

mat4 GetModelMatrix(){
#ifdef INSTANCING
    #if defined(OpenGL_API) || defined(Vulkan_API)
        mat4 result = modelInstancing;
        result[0][3] = 0;
        result[1][3] = 0;
        result[2][3] = 0;
        result[3][3] = 1;
        return result;
        //return modelInstancing;
    #else
    mat4 result = mat4(a_ModelMatrix_0, a_ModelMatrix_1, a_ModelMatrix_2, a_ModelMatrix_3);;
        result[0][3] = 0;
        result[1][3] = 0;
        result[2][3] = 0;
        result[3][3] = 1;
        return result;
    //return mat4(a_ModelMatrix_0, a_ModelMatrix_1, a_ModelMatrix_2, a_ModelMatrix_3);
    #endif
#else
    /*#ifdef SKINNED2
        mat4 scaleMat = mat4(1.0);
        scaleMat[0][0] = 5;
        scaleMat[1][1] = 5;
        scaleMat[2][2] = 5;
        return model * scaleMat; // or scaleMat * model (see below)
    #else*/
        #ifdef OD_GPU_DRIVEN_VERTEX
        mat4 result = GetGpuDrivenModelMatrix();
        #else
        mat4 result = model;
        #endif
        result[0][3] = 0;
        result[1][3] = 0;
        result[2][3] = 0;
        result[3][3] = 1;
        return result;
        //return model;
    //#endif
#endif
}

#if (defined(SKINNED) || defined(SKINNED2)) && !(defined(OD_GPU_DRIVEN_VERTEX) && defined(SKINNED2))
#define LoadBoneMatrix(index) animated[index]
#endif

vec4 GetLocalPos(){
#if defined(SKINNED) || defined(SKINNED2)
    mat4 skin = LoadBoneMatrix(boneIds.x) * weights.x +
    LoadBoneMatrix(boneIds.y) * weights.y +
    LoadBoneMatrix(boneIds.z) * weights.z +
    LoadBoneMatrix(boneIds.w) * weights.w;
    return skin * vec4(pos, 1.0);
#else
    return vec4(pos, 1.0);
#endif
}

vec3 GetLocalNormal(){
#if defined(SKINNED) || defined(SKINNED2)
    mat3 skinNormalMatrix = mat3(LoadBoneMatrix(boneIds.x)) * weights.x +
                        mat3(LoadBoneMatrix(boneIds.y)) * weights.y +
                        mat3(LoadBoneMatrix(boneIds.z)) * weights.z +
                        mat3(LoadBoneMatrix(boneIds.w)) * weights.w;
    return normalize(skinNormalMatrix * normal);
#else
    return normalize(normal);
#endif
}

vec3 GetLocalTangent(){
#if defined(SKINNED) || defined(SKINNED2)
    mat3 skinTangentMatrix = mat3(LoadBoneMatrix(boneIds.x)) * weights.x +
                             mat3(LoadBoneMatrix(boneIds.y)) * weights.y +
                             mat3(LoadBoneMatrix(boneIds.z)) * weights.z +
                             mat3(LoadBoneMatrix(boneIds.w)) * weights.w;

    return normalize(skinTangentMatrix * tangents);
#else
    return normalize(tangents);
#endif
}

#endif

#endif
