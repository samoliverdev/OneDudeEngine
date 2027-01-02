#pragma once
#include "OD/Graphics/Framebuffer.h"
#include "OD/Graphics/Camera.h"

// Comment out this line and rebuild to restore standard OpenGL camera depth.
// Light-space shadow maps always use their own conventional depth.
#if defined(OpenGL46) && !defined(TestNewGPU_API)
#define OD_REVERSED_Z
#endif

namespace OD {

// Convert only the render copy. CPU frusta, picking and light projections stay in [-w,w].
inline Matrix4 CameraProjection(const Camera& camera){
    Matrix4 p = camera.projection;
#ifdef OD_REVERSED_Z
    const float n = camera.nearClip;
    const float f = camera.farClip;
    if(p[2][3] == -1.0f && p[3][3] == 0.0f && n > 0.0f && f > n){
        // Build directly: subtracting nearly equal floats loses the far-plane term.
        p[2][2] = n / (f - n);
        p[3][2] = n * (f / (f - n));
    }else{
        for(int i = 0; i < 4; ++i) p[i][2] = (p[i][3] - p[i][2]) * 0.5f;
    }
#endif
    return p;
}

inline FramebufferAttachment CameraDepthAttachment(FramebufferTextureFormat standardFormat){
#ifdef OD_REVERSED_Z
    return {FramebufferTextureFormat::DEPTH_COMPONENT32F, false, 1, true};
#else
    return {standardFormat};
#endif
}

}
