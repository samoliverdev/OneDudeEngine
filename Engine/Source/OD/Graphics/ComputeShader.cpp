#include "OD/pch.h"
#include <sstream>
#include <fstream>
#include <iostream>
#include "ComputeShader.h"
#include "GraphicsDevice.h"

namespace OD{

extern GraphicsDevice* graphicsDevice;

ComputeShader::ComputeShader(){

}

ComputeShader::~ComputeShader(){
    if(graphicsDevice) graphicsDevice->ComputeShaderDestroy(*this);
}

bool ComputeShader::LoadFromFile(const std::string& path){
    std::ifstream file(path);
    if(!file.is_open()){
        LogError("ComputeShader: Failed to open %s", path.c_str());
        return false;
    }

    std::stringstream ss;
    ss << file.rdbuf();

    return graphicsDevice->ComputeShaderCreate(*this, ss.str());
}

std::vector<std::string> ComputeShader::GetFileAssociations(){
    return {".compute"};
}

void ComputeShader::Dispatch(uint32_t x, uint32_t y, uint32_t z){
    graphicsDevice->ComputeShaderDispatch(*this, x, y, z);
}

void ComputeShader::SetTexture(const char* name, Ref<Texture2D> texture){
    const int slot = ResolveBinding(ComputeBindingKind::Texture, name);
    if(slot < 0) return;
    if(texture) sampledBindings[slot] = {nullptr, nullptr, std::move(texture)};
    else sampledBindings.erase(slot);
}

int ComputeShader::ResolveBinding(ComputeBindingKind kind, const char* name){
    auto [entry, inserted] = bindingSlots.try_emplace(std::make_pair(kind, std::string(name)), -1);
    if(inserted) entry->second = graphicsDevice->ComputeShaderGetBinding(*this, kind, name);
    return entry->second;
}

void ComputeShader::SetBuffer(const char* name, Ref<ComputeBuffer> buffer){
    const int slot = ResolveBinding(ComputeBindingKind::StorageBuffer, name);
    if(slot < 0) return;
    if(buffer) storageBindings[slot] = std::move(buffer);
    else storageBindings.erase(slot);
}

void ComputeShader::SetUniformBuffer(const char* name, Ref<UniformBuffer> buffer){
    const int slot = ResolveBinding(ComputeBindingKind::UniformBuffer, name);
    if(slot < 0) return;
    if(buffer) uniformBindings[slot] = std::move(buffer);
    else uniformBindings.erase(slot);
}

void ComputeShader::SetTexture(const char* name, Ref<ComputeTexture> texture){
    const int slot = ResolveBinding(ComputeBindingKind::Texture, name);
    if(slot < 0) return;
    if(texture) sampledBindings[slot] = {std::move(texture), nullptr};
    else sampledBindings.erase(slot);
}

void ComputeShader::SetDepthTexture(const char* name, Ref<Framebuffer> framebuffer){
    const int slot = ResolveBinding(ComputeBindingKind::Texture, name);
    if(slot < 0) return;
    if(framebuffer) sampledBindings[slot] = {nullptr, std::move(framebuffer)};
    else sampledBindings.erase(slot);
}

void ComputeShader::SetStorageImage(const char* name, Ref<ComputeTexture> texture, int mip, ImageAccess access){
    const int slot = ResolveBinding(ComputeBindingKind::Image, name);
    if(slot < 0) return;
    if(texture) imageBindings[slot] = {std::move(texture), mip, access};
    else imageBindings.erase(slot);
}

void ComputeShader::SetStorageImage(const char* name, Ref<Framebuffer> framebuffer, int attachment, ImageAccess access){
    const int slot = ResolveBinding(ComputeBindingKind::Image, name);
    if(slot < 0) return;
    if(framebuffer) imageBindings[slot] = {nullptr, 0, access, std::move(framebuffer), attachment};
    else imageBindings.erase(slot);
}

void ComputeShader::SetInt(const char* name, int v){
    graphicsDevice->ComputeShaderSetInt(*this, name, v);
}

void ComputeShader::SetFloat(const char* name, float v){
    graphicsDevice->ComputeShaderSetFloat(*this, name, v);
}

void ComputeShader::SetVector4(const char* name, Vector4 v){
    graphicsDevice->ComputeShaderSetVector4(*this, name, v);
}

bool ComputeShader::IsValid(){
    return graphicsDevice->ComputeShaderIsValid(*this);
}

}
