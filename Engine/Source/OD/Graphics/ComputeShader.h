#pragma once
#include "OD/Core/Resource.h"
#include "ComputeTexture.h"
#include "OD/Platform/OpenGL/GL.h"
#include <unordered_map>
#include <map>

namespace OD {

class Texture2D;
class Framebuffer;
class UniformBuffer;
class ComputeBuffer;

enum class ComputeBindingKind { StorageBuffer, UniformBuffer, Texture, Image };

enum class ImageAccess { ReadOnly, WriteOnly, ReadWrite };

class OD_API ComputeShader : public Resource {
    friend class Graphics;
    friend class OpenGLGraphicsDevice;
public:
    static Ref<ComputeShader> Create(const std::string& path);

    ComputeShader();
    ~ComputeShader();

    bool LoadFromFile(const std::string& path) override;
    std::vector<std::string> GetFileAssociations() override;

    void Dispatch(uint32_t x, uint32_t y, uint32_t z);

    void SetTexture(const char* name, Ref<Texture2D> tex);


    // Named bindings retain their resources and are applied on Dispatch.
    void SetBuffer(const char* name, Ref<ComputeBuffer> buffer);
    void SetUniformBuffer(const char* name, Ref<UniformBuffer> buffer);
    void SetTexture(const char* name, Ref<ComputeTexture> texture);
    void SetDepthTexture(const char* name, Ref<Framebuffer> framebuffer);
    void SetStorageImage(const char* name, Ref<ComputeTexture> texture, int mip, ImageAccess access);

    void SetStorageImage(const char* name, Ref<Framebuffer> framebuffer, int attachment, ImageAccess access);

    void SetInt(const char* name, int v);
    void SetFloat(const char* name, float v);
    void SetVector4(const char* name, Vector4 v);

    bool IsValid();

private:
    struct SampledBinding{
        Ref<ComputeTexture> texture;
        Ref<Framebuffer> depth;
        Ref<Texture2D> texture2D;
    };
    struct ImageBinding{
        Ref<ComputeTexture> texture;
        int mip;
        ImageAccess access;
        Ref<Framebuffer> framebuffer;
        int attachment = 0;
    };
    int ResolveBinding(ComputeBindingKind kind, const char* name);
    std::map<std::pair<ComputeBindingKind, std::string>, int> bindingSlots;
    std::map<uint32_t, Ref<ComputeBuffer>> storageBindings;
    std::map<uint32_t, Ref<UniformBuffer>> uniformBindings;
    std::map<uint32_t, SampledBinding> sampledBindings;
    std::map<uint32_t, ImageBinding> imageBindings;
    ComputeShaderDataGL;
};

}