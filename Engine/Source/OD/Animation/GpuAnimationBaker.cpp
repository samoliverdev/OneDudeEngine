#include "OD/pch.h"
#include "GpuAnimationBaker.h"
#include <climits>
#include "Clip.h"
#include "Pose.h"
#include "Skeleton.h"
#include "OD/Graphics/Texture.h"

namespace OD{

float GpuAnimationBaker::GetBakedFrameTime(Clip& clip, unsigned int frame, unsigned int textureWidth){
    if(textureWidth < 2 || (clip.GetLooping() && frame == textureWidth - 1)){
        return clip.GetStartTime();
    }
    return clip.GetStartTime() + clip.GetDuration() * (float(frame) / float(textureWidth - 1));
}

static Ref<Texture2D> BakeTexture(Skeleton& skeleton, const std::vector<Clip*>& clips, unsigned int framesPerClip, bool skinMatrices){
    if(framesPerClip < 2 || clips.empty() || clips.size() > UINT_MAX / framesPerClip) return nullptr;
    const unsigned int textureWidth = framesPerClip * static_cast<unsigned int>(clips.size());

    Pose& bindPose = skeleton.GetBindPose();
    const unsigned int textureHeight = bindPose.Size() * 3;
    if(textureHeight == 0) return nullptr;
    const auto& invBindPose = skeleton.GetInvBindPose();
    if(skinMatrices && invBindPose.size() != bindPose.Size()) return nullptr;

    // The animation texture stores one RGBA texel for each frame and pose row.
    std::vector<float> pixels(size_t(textureWidth) * textureHeight * 4, 0.0f);
    for(unsigned int slot = 0; slot < clips.size(); ++slot){
        if(!clips[slot]) return nullptr;
        Clip& clip = *clips[slot];
        // Bake with clamped tracks so the first sample is evaluated at the first key.
        // A looping texture repeats that first pose in its final column.
        Clip bakeClip = clip;
        bakeClip.SetLooping(false);
        Pose samplePose = bindPose;
        AlignedVector<Matrix4> palette;
        for(unsigned int frame = 0; frame < framesPerClip; ++frame){
            const unsigned int x = slot * framesPerClip + frame;
            const float time = GpuAnimationBaker::GetBakedFrameTime(clip, frame, framesPerClip);
            bakeClip.Sample(samplePose, time);

            if(skinMatrices){
                samplePose.GetMatrixPalette(palette, invBindPose);
                for(unsigned int joint = 0; joint < palette.size(); ++joint){
                    const Matrix4& matrix = palette[joint];
                    for(unsigned int row = 0; row < 3; ++row){
                        const size_t offset = ((size_t(joint) * 3 + row) * textureWidth + x) * 4;
                        for(unsigned int column = 0; column < 4; ++column){
                            pixels[offset + column] = matrix[column][row];
                        }
                    }
                }
                continue;
            }

            for(unsigned int joint = 0; joint < bindPose.Size(); ++joint){
                const Transform transform = samplePose.GetGlobalTransform(joint);
                const Vector3 position = transform.Position();
                const Quaternion rotation = transform.Rotation();
                const Vector3 scale = transform.Scale();
                const size_t row = size_t(joint) * 3;
                const size_t positionOffset = (row * textureWidth + x) * 4;
                const size_t rotationOffset = ((row + 1) * textureWidth + x) * 4;
                const size_t scaleOffset = ((row + 2) * textureWidth + x) * 4;

                pixels[positionOffset + 0] = position.x;
                pixels[positionOffset + 1] = position.y;
                pixels[positionOffset + 2] = position.z;
                pixels[rotationOffset + 0] = rotation.x;
                pixels[rotationOffset + 1] = rotation.y;
                pixels[rotationOffset + 2] = rotation.z;
                pixels[rotationOffset + 3] = rotation.w;
                pixels[scaleOffset + 0] = scale.x;
                pixels[scaleOffset + 1] = scale.y;
                pixels[scaleOffset + 2] = scale.z;
            }
        }
    }

    Texture2DSetting settings;
    settings.filter = TextureFilter::Nearest;
    settings.wrap = TextureWrapping::ClampToEdge;
    settings.mipmap = false;
    settings.textureFormat = TextureFormat::RGBA32F;
    return Texture2D::CreateFromRaw(pixels.data(), textureWidth, textureHeight,
        TextureDataType::Float, settings, skinMatrices ? "GpuSkinMatrixBaker" : "GpuAnimationBaker");
}

Ref<Texture2D> GpuAnimationBaker::Bake(Skeleton& skeleton, Clip& clip, unsigned int textureWidth){
    return BakeTexture(skeleton, {&clip}, textureWidth, false);
}

Ref<Texture2D> GpuAnimationBaker::BakeSkinMatrices(Skeleton& skeleton, Clip& clip, unsigned int textureWidth){
    return BakeTexture(skeleton, {&clip}, textureWidth, true);
}

Ref<Texture2D> GpuAnimationBaker::BakeSkinMatrixAtlas(Skeleton& skeleton, const std::vector<Clip*>& clips,
    unsigned int framesPerClip){
    return BakeTexture(skeleton, clips, framesPerClip, true);
}

}
