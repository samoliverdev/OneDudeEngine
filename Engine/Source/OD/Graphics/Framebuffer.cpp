#include "OD/pch.h"
#include "Framebuffer.h"
#include "Graphics.h"
#include "GraphicsDevice.h"
#include "OD/Core/Lua.h"
#include "OD/Defines.h"
#include "SubShader.h"
#include "RendererTypes.h"
#include "OD/Gfx/FramebufferUtils.h"
#include <algorithm>

namespace OD{

extern GraphicsDevice* graphicsDevice;
extern Gfx::Device* gfxDevice;

#ifdef TestNewGPU_API
static size_t EstimateFramebufferBytes(const Gfx::FrameBufferLayout& layout, int width, int height, uint32_t mipLevels){
    auto colorBytes = [](Gfx::FramebufferTextureFormat format) -> size_t {
        switch(format){
            case Gfx::FramebufferTextureFormat::RED_INTEGER: return 4;
            case Gfx::FramebufferTextureFormat::RGB: return 3;
            case Gfx::FramebufferTextureFormat::RGB16F: return 6;
            case Gfx::FramebufferTextureFormat::RGB11B10F: return 4;
            case Gfx::FramebufferTextureFormat::RGBA8: return 4;
            case Gfx::FramebufferTextureFormat::RGBA16F: return 8;
            case Gfx::FramebufferTextureFormat::RGB32F: return 12;
            case Gfx::FramebufferTextureFormat::RGBA32F: return 16;
            default: return 0;
        }
    };
    auto depthBytes = [](Gfx::FramebufferDepthTextureFormat format) -> size_t {
        switch(format){
            case Gfx::FramebufferDepthTextureFormat::DEPTH24_STENCIL8: return 4;
            case Gfx::FramebufferDepthTextureFormat::DEPTH32F_STENCIL8: return 8;
            case Gfx::FramebufferDepthTextureFormat::DEPTH_COMPONENT16: return 2;
            case Gfx::FramebufferDepthTextureFormat::DEPTH_COMPONENT24: return 4;
            case Gfx::FramebufferDepthTextureFormat::DEPTH_COMPONENT32: return 4;
            case Gfx::FramebufferDepthTextureFormat::DEPTH_COMPONENT32F: return 4;
            default: return 0;
        }
    };
    size_t bytesPerPixel = depthBytes(layout.depthAttachment.format);
    for(uint32_t i = 0; i < layout.colorAttachmentsCount; ++i)
        bytesPerPixel += colorBytes(layout.colorAttachments[i].format);
    const size_t layers = layout.type == Gfx::FramebufferAttachmentType::CUBEMAP ? 6 :
        layout.type == Gfx::FramebufferAttachmentType::TEXTURE_2D_ARRAY ? std::max(1, static_cast<int>(layout.layers)) : 1;
    size_t pixels = 0;
    for(uint32_t mip = 0; mip < mipLevels; ++mip)
        pixels += static_cast<size_t>(std::max(1, width >> mip)) * std::max(1, height >> mip);
    return pixels * bytesPerPixel * layers * std::max(1, static_cast<int>(layout.samples));
}

static void InitializeGfxFramebuffer(Gfx::Framebuffer framebuffer, const Gfx::FrameBufferLayout& layout, uint32_t mipCount){
    Gfx::RecordFramebufferInitialization(*gfxDevice->GetCommandBuffer(), framebuffer, layout, mipCount);
}
#endif

struct FramebufferRenderPassData{
    std::string name;
    RenderPassInfo info;
    Gfx::FrameBufferLayout layout;
};
FramebufferRenderPassData renderPassDatas[MAX_FRAMEBUFFER_RENDER_PASSES];
int curRenderPass = 0;

Gfx::FramebufferAttachmentType GetType(OD::FramebufferAttachmentType type){
    switch(type){
        case OD::FramebufferAttachmentType::TEXTURE_2D: return Gfx::FramebufferAttachmentType::TEXTURE_2D;
        case OD::FramebufferAttachmentType::TEXTURE_2D_ARRAY: return Gfx::FramebufferAttachmentType::TEXTURE_2D_ARRAY;
        case OD::FramebufferAttachmentType::TEXTURE_2D_MULTISAMPLE: return Gfx::FramebufferAttachmentType::TEXTURE_2D_MULTISAMPLE;
        case OD::FramebufferAttachmentType::CUBEMAP: return Gfx::FramebufferAttachmentType::CUBEMAP;
    }

    Assert(false);
    return Gfx::FramebufferAttachmentType::TEXTURE_2D;
}

Gfx::FramebufferTextureFormat GetColorFormat(OD::FramebufferTextureFormat format){
    switch(format){
        case OD::FramebufferTextureFormat::RED_INTEGER: return Gfx::FramebufferTextureFormat::RED_INTEGER;

        case OD::FramebufferTextureFormat::RGB: return Gfx::FramebufferTextureFormat::RGB;
        case OD::FramebufferTextureFormat::RGB16F: return Gfx::FramebufferTextureFormat::RGB16F;

        case OD::FramebufferTextureFormat::RGB11B10F: return Gfx::FramebufferTextureFormat::RGB11B10F;

        case OD::FramebufferTextureFormat::RGBA8: return Gfx::FramebufferTextureFormat::RGBA8;
        case OD::FramebufferTextureFormat::RGBA16F: return Gfx::FramebufferTextureFormat::RGBA16F;

        case OD::FramebufferTextureFormat::None:
        case OD::FramebufferTextureFormat::RGB32F:
        case OD::FramebufferTextureFormat::RGBA32F:
        case OD::FramebufferTextureFormat::DEPTH24_STENCIL8:
        case OD::FramebufferTextureFormat::DEPTH32F_STENCIL8:
        case OD::FramebufferTextureFormat::DEPTH_COMPONENT16:
        case OD::FramebufferTextureFormat::DEPTH_COMPONENT24:
        case OD::FramebufferTextureFormat::DEPTH_COMPONENT32:
        case OD::FramebufferTextureFormat::DEPTH_COMPONENT32F:
            break;
    }

    Assert(false);
    return Gfx::FramebufferTextureFormat::None;
}

Gfx::FramebufferDepthTextureFormat GetDepthFormat(OD::FramebufferTextureFormat format){
    switch(format){
        case OD::FramebufferTextureFormat::DEPTH24_STENCIL8: return Gfx::FramebufferDepthTextureFormat::DEPTH24_STENCIL8;
        case OD::FramebufferTextureFormat::DEPTH32F_STENCIL8: return Gfx::FramebufferDepthTextureFormat::DEPTH32F_STENCIL8;
        case OD::FramebufferTextureFormat::DEPTH_COMPONENT16: return Gfx::FramebufferDepthTextureFormat::DEPTH_COMPONENT16;
        case OD::FramebufferTextureFormat::DEPTH_COMPONENT24: return Gfx::FramebufferDepthTextureFormat::DEPTH_COMPONENT24;
        case OD::FramebufferTextureFormat::DEPTH_COMPONENT32: return Gfx::FramebufferDepthTextureFormat::DEPTH_COMPONENT32;
        case OD::FramebufferTextureFormat::DEPTH_COMPONENT32F: return Gfx::FramebufferDepthTextureFormat::DEPTH_COMPONENT32F;

        case OD::FramebufferTextureFormat::None:
        case OD::FramebufferTextureFormat::RGB:
        case OD::FramebufferTextureFormat::RGBA8:
        case OD::FramebufferTextureFormat::RGB11B10F:
        case OD::FramebufferTextureFormat::RGB16F:
        case OD::FramebufferTextureFormat::RGBA16F:
        case OD::FramebufferTextureFormat::RGB32F:
        case OD::FramebufferTextureFormat::RGBA32F:
        case OD::FramebufferTextureFormat::RED_INTEGER:
            break;
    }

    Assert(false);
    return Gfx::FramebufferDepthTextureFormat::None;
}

bool FramebufferRenderPass::RegisterRenderPass(const std::string& name, RenderPassInfo& info){
    #ifdef TestNewGPU_API
    
    if(name == "DefaultWindows"){
        renderPassDatas[curRenderPass].layout = gfxDevice->GetWindowFrameBufferLayout();
    } else {
        Gfx::FrameBufferLayout layout = {};
        layout.type = GetType(info.type);
        layout.layers = info.sample;

        layout.colorAttachmentsCount = info.colorAttachments.size();
        for(int i = 0; i  < info.colorAttachments.size(); i++){
            layout.colorAttachments[i].format = GetColorFormat(info.colorAttachments[i].colorFormat);
        }
        layout.depthAttachment.format = info.createDepth == false ? Gfx::FramebufferDepthTextureFormat::None : GetDepthFormat(info.depthAttachment.colorFormat);

        renderPassDatas[curRenderPass].layout = layout;
    }

    #endif

    renderPassDatas[curRenderPass].name = name;
    renderPassDatas[curRenderPass].info = info;
    curRenderPass += 1;

    return true;
}

int FramebufferRenderPass::GetRenderPassIndex(const std::string& name){
    for(int i = 0; i < (curRenderPass + 1); i++){
        if(renderPassDatas[i].name == name) return i;
    }
    return -1;
}

Gfx::FrameBufferLayout FramebufferRenderPass::GetRenderPassLayout(const int index){
    return renderPassDatas[index].layout;
}

Framebuffer::Framebuffer(FramebufferType inType, int width, int height, int layers){
    #ifdef TestNewGPU_API
    Assert(false);
    #else
    type = inType;
    specification.width = width;
    specification.height = height;
    if(type == FramebufferType::Shadowmap) specification.sample = layers;
    graphicsDevice->FramebufferCreate(*this);
    #endif
}

Framebuffer::Framebuffer(FrameBufferSpecification inSpecification){
    #ifdef TestNewGPU_API
    Assert(false);
    #else
    //Assert(false && "Not work for now!!!");
    type = FramebufferType::Dynamic;
    specification = inSpecification;
    Invalidate();
    #endif
}

Framebuffer::Framebuffer(const std::string& name, int width, int height, int layers, int mipLevels){
    FramebufferRenderPassData* data = nullptr;

    for(int i = 0; i < (curRenderPass + 1); i++){
        if(renderPassDatas[i].name == name){
            data = &renderPassDatas[i];
            passIndex = i;
            break;
        }
    }

    Assert(data != nullptr);
    type = FramebufferType::Dynamic;
    specification.width = width;
    specification.height = height;
    specification.sample = data->info.sample;// layers;
    specification.type = data->info.type;
    specification.colorAttachments = data->info.colorAttachments;
    specification.depthAttachment = data->info.depthAttachment;
    specification.createDepth = data->info.createDepth;
    specification.swapChainTarget = data->info.swapChainTarget;

    passName = name;

    #ifdef TestNewGPU_API
    Gfx::FrameBufferCreateInfo info = {};
    info.layout = data->layout;
    info.width = width;
    info.height = height;
    info.mipLevels = mipLevels;
    for(const auto& attachment : data->info.colorAttachments)
        info.mipLevels = std::max(info.mipLevels, static_cast<uint32_t>(std::max(1, attachment.mipLevels)));
    if(data->info.createDepth)
        info.mipLevels = std::max(info.mipLevels, static_cast<uint32_t>(std::max(1, data->info.depthAttachment.mipLevels)));
    info.filter = Gfx::TextureFilter::Nearest;
    info.wrapping = Gfx::TextureWrapping::ClampToBorder;
    framebuffer = gfxDevice->CreateFramebuffer(info);
    Assert(framebuffer != Gfx::InvalidID);

    vramUsage = EstimateFramebufferBytes(data->layout, width, height, info.mipLevels);
    Graphics::TrackMemoryUsage(GraphicsMemoryCategory::Framebuffer, 0, vramUsage);
    InitializeGfxFramebuffer(framebuffer, data->layout, info.mipLevels);
    #else
    graphicsDevice->FramebufferCreate(*this);
    #endif 
}

Framebuffer::~Framebuffer(){
    #ifdef TestNewGPU_API
    Graphics::TrackMemoryUsage(GraphicsMemoryCategory::Framebuffer, vramUsage, 0);
    if(framebuffer != Gfx::InvalidID) gfxDevice->DestroyFramebuffer(framebuffer);
    #else
    graphicsDevice->FramebufferDestroy(*this);
    #endif
}

void Framebuffer::Reload(FrameBufferSpecification inSpecification){
    #ifdef TestNewGPU_API
    Assert(false);
    #else
    specification = inSpecification;
    Invalidate();
    #endif
}

void Framebuffer::Resize(int width, int height){
    #ifdef TestNewGPU_API
    //Assert(false);
    if(width <= 0 || height <= 0) return;
    if(framebuffer != Gfx::InvalidID && specification.width == width && specification.height == height) return;

    Assert(passIndex != -1);
    FramebufferRenderPassData* data = &renderPassDatas[passIndex];

    Assert(data != nullptr);
    Gfx::FrameBufferCreateInfo info = {};
    info.layout = data->layout;
    info.width = width;
    info.height = height;
    info.mipLevels = 1;
    for(const auto& attachment : data->info.colorAttachments)
        info.mipLevels = std::max(info.mipLevels, static_cast<uint32_t>(std::max(1, attachment.mipLevels)));
    if(data->info.createDepth)
        info.mipLevels = std::max(info.mipLevels, static_cast<uint32_t>(std::max(1, data->info.depthAttachment.mipLevels)));
    info.filter = Gfx::TextureFilter::Nearest;
    info.wrapping = Gfx::TextureWrapping::ClampToBorder;
    if(!Gfx::IsValidFramebufferCreateInfo(info)) return;

    if(framebuffer == Gfx::InvalidID || !gfxDevice->ResizeFramebuffer(framebuffer, info)){
        const auto replacement = gfxDevice->CreateFramebuffer(info);
        if(replacement == Gfx::InvalidID) return;
        if(framebuffer != Gfx::InvalidID) gfxDevice->DestroyFramebuffer(framebuffer);
        framebuffer = replacement;
        InitializeGfxFramebuffer(framebuffer, data->layout, info.mipLevels);
    }

    specification.width = width;
    specification.height = height;
    const size_t oldVramUsage = vramUsage;
    vramUsage = EstimateFramebufferBytes(data->layout, width, height, info.mipLevels);
    Graphics::TrackMemoryUsage(GraphicsMemoryCategory::Framebuffer, oldVramUsage, vramUsage);
    #else
    if(width == 0 || height == 0) return; // avoid crash

    Assert(width != 0);
    Assert(height != 0);
    if(specification.width == width && specification.height == height) return;
    specification.width = width;
    specification.height = height;
    Invalidate();
    #endif
}

bool Framebuffer::IsValid(){
    #ifdef TestNewGPU_API
    //Assert(false);
    return true;
    #else
    return graphicsDevice->FramebufferIsValid(*this);
    #endif
}

void Framebuffer::GenMipmap(){
    #ifdef TestNewGPU_API
    Assert(false);
    #else
    graphicsDevice->FramebufferGenMipmap(*this);
    #endif
}

void Framebuffer::Invalidate(){
    #ifdef TestNewGPU_API
    Assert(false);
    #else
    graphicsDevice->FramebufferCreate(*this);
    #endif
}

void Framebuffer::ReadColorAttachment(int attachmentIndex, ColorReadbackCallback complete){
    if(attachmentIndex < 0 || attachmentIndex >= static_cast<int>(specification.colorAttachments.size())){
        complete({ColorReadbackResult::InvalidAttachment});
        return;
    }
#ifdef TestNewGPU_API
    if(gfxDevice != nullptr && framebuffer != Gfx::InvalidID){
        gfxDevice->ReadFramebufferColor(framebuffer, attachmentIndex, std::move(complete));
        return;
    }
#else
    if(graphicsDevice != nullptr){
        graphicsDevice->ReadFramebufferColor(*this, attachmentIndex, std::move(complete));
        return;
    }
#endif
    complete({});
}

int Framebuffer::ReadPixel(int attachmentIndex, int x, int y){
    #ifdef TestNewGPU_API
    Assert(false);
    return 0;
    #else
    return graphicsDevice->FramebufferReadPixel(*this, attachmentIndex, x, y);
    #endif
}

void* Framebuffer::ColorAttachmentId(int index){
    #ifdef TestNewGPU_API
    if(gfxDevice == nullptr || framebuffer == Gfx::InvalidID || index < 0 ||
       index >= static_cast<int>(specification.colorAttachments.size())) return nullptr;
    return gfxDevice->ImGuiFramebufferColorAttachment(framebuffer, static_cast<uint32_t>(index));
    #else
    return graphicsDevice->FramebufferColorAttachmentId(*this, index);
    #endif
}

void* Framebuffer::DepthAttachmentId(){
    #ifdef TestNewGPU_API
    Assert(false);
    return nullptr;
    #else
    return graphicsDevice->FramebufferDepthAttachmentId(*this);
    #endif
}

void Framebuffer::CreateLuaBind(sol::state& lua){
    lua.new_usertype<Framebuffer>(
        "Framebuffer",
        "Resize", &Framebuffer::Resize,
        "IsValid", &Framebuffer::IsValid,
        //"Destroy", &Framebuffer::Destroy,
        "Invalidate", &Framebuffer::Invalidate
        //"ColorAttachmentId", &Framebuffer::ColorAttachmentId,
        //"DepthAttachmentId", &Framebuffer::DepthAttachmentId
    );
}

}
