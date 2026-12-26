#include "OpenglGPU.h"
#include "OD/Platform/OpenGL/ReadColorTexture.h"
#include "OD/Gfx/FramebufferUtils.h"
#include "OD/Gfx/GfxReflection.h"
#include "OD/Platform/BaseGpu/ImGuiImageResolver.h"
#include "OD/Graphics/Graphics.h"
#include "OD/Core/Application.h"
#include "OD/Platform/BaseGpu/MultithreadRendererContext.h"
#include <imgui/backends/imgui_impl_opengl3.h>
#include <string>
#include <regex>
#include <optional>
#include <algorithm>

#define OPENGL_CHECK_ERRORS 1
#define ENABLE_OPENL_ERROR 1

namespace OD{
namespace Gfx{

#ifdef TEST_NEW_CMD
#define OD_GFX_COMMAND_FIELD(Buffer, command, field) Buffer::FastCommands::Read<decltype(Buffer::Command::field)>(payload)
#else
#define OD_GFX_COMMAND_FIELD(Buffer, command, field) ((command).field)
#endif

#define DONT_DEFERRED_RESOURCE_CREATION

#if OPENGL_CHECK_ERRORS
    #define glCheckError() glCheckError_(__FILE__, __LINE__)
    //#define glCheckError2(...) glCheckError_(__FILE__, __LINE__, __VA_ARGS__)
#else
    #define glCheckError()
    #define glCheckError2(...)
#endif

int glCheckError_(const char *file, int line, std::function<void()> callback = nullptr){
    //CheckVRAM_AMD();

    GLenum errorCode;
    while((errorCode = glGetError()) != GL_NO_ERROR){
        std::string error = "OTHER";
        switch (errorCode){
            case GL_INVALID_ENUM:                  error = "INVALID_ENUM"; break;
            case GL_INVALID_VALUE:                 error = "INVALID_VALUE"; break;
            case GL_INVALID_OPERATION:             error = "INVALID_OPERATION"; break;
            //case GL_STACK_OVERFLOW:                error = "STACK_OVERFLOW"; break;
            //case GL_STACK_UNDERFLOW:               error = "STACK_UNDERFLOW"; break;
            case GL_OUT_OF_MEMORY:                 error = "OUT_OF_MEMORY"; break;
            case GL_INVALID_FRAMEBUFFER_OPERATION: error = "INVALID_FRAMEBUFFER_OPERATION"; break;
        }

        //std::cout << error << " | " << file << " (" << line << ")" << std::endl;
        LogFatal("OpenGL:ERROR: %s(%u) | %s (%d)\n", error.c_str(), errorCode, file, line);
        //Assert(false);
        if(callback != nullptr) callback();

        Assert(false);
    }

    return errorCode;
}

#if defined(OpenGL46) && !defined(__EMSCRIPTEN__) && ENABLE_OPENL_ERROR
static const char* OpenGLDebugSource(GLenum source){
    switch(source){
        case GL_DEBUG_SOURCE_API: return "API";
        case GL_DEBUG_SOURCE_WINDOW_SYSTEM: return "WINDOW_SYSTEM";
        case GL_DEBUG_SOURCE_SHADER_COMPILER: return "SHADER_COMPILER";
        case GL_DEBUG_SOURCE_THIRD_PARTY: return "THIRD_PARTY";
        case GL_DEBUG_SOURCE_APPLICATION: return "APPLICATION";
        case GL_DEBUG_SOURCE_OTHER: return "OTHER";
        default: return "UNKNOWN";
    }
}

static const char* OpenGLDebugType(GLenum type){
    switch(type){
        case GL_DEBUG_TYPE_ERROR: return "ERROR";
        case GL_DEBUG_TYPE_DEPRECATED_BEHAVIOR: return "DEPRECATED_BEHAVIOR";
        case GL_DEBUG_TYPE_UNDEFINED_BEHAVIOR: return "UNDEFINED_BEHAVIOR";
        case GL_DEBUG_TYPE_PORTABILITY: return "PORTABILITY";
        case GL_DEBUG_TYPE_PERFORMANCE: return "PERFORMANCE";
        case GL_DEBUG_TYPE_MARKER: return "MARKER";
        case GL_DEBUG_TYPE_PUSH_GROUP: return "PUSH_GROUP";
        case GL_DEBUG_TYPE_POP_GROUP: return "POP_GROUP";
        case GL_DEBUG_TYPE_OTHER: return "OTHER";
        default: return "UNKNOWN";
    }
}

static const char* OpenGLDebugSeverity(GLenum severity){
    switch(severity){
        case GL_DEBUG_SEVERITY_HIGH: return "HIGH";
        case GL_DEBUG_SEVERITY_MEDIUM: return "MEDIUM";
        case GL_DEBUG_SEVERITY_LOW: return "LOW";
        case GL_DEBUG_SEVERITY_NOTIFICATION: return "NOTIFICATION";
        default: return "UNKNOWN";
    }
}

static void APIENTRY OpenGLDebugCallback(GLenum source, GLenum type, GLuint id,
                                         GLenum severity, GLsizei, const GLchar* message,
                                         const void*){
    LogError("OpenGL debug: source=%s type=%s id=%u severity=%s message=%s",
        OpenGLDebugSource(source), OpenGLDebugType(type), id,
        OpenGLDebugSeverity(severity), message != nullptr ? message : "<null>");
}
#endif

////////////////////////////////////

#pragma region Pipeline
enum class ShaderBindingType
{
    UniformBuffer,
    Sampler2D,
    SamplerCube
};

struct ShaderBinding{
    uint32_t set = 0;
    uint32_t binding = 0;

    std::string name;
    ShaderBindingType type;
};

std::optional<ShaderBinding> ParseLayoutBinding(std::string& line){
    static const std::regex regex(
        R"(layout\s*\(\s*set\s*=\s*(\d+)\s*,\s*binding\s*=\s*(\d+)\s*\)\s*)"
        R"(uniform\s+([A-Za-z_][A-Za-z0-9_]*)(?:\s+([A-Za-z_][A-Za-z0-9_]*))?)"
    );

    std::smatch match;

    if(!std::regex_search(line, match, regex))
        return std::nullopt;

    ShaderBinding result;

    result.set = static_cast<uint32_t>(std::stoul(match[1]));
    result.binding = static_cast<uint32_t>(std::stoul(match[2]));

    const std::string type = match[3].str();

    // Determine binding type.
    if(type == "sampler2D"){
        result.type = ShaderBindingType::Sampler2D;
    } else if(type == "samplerCube"){
        result.type = ShaderBindingType::SamplerCube;
    } else {
        // Anything else is treated as a uniform buffer.
        result.type = ShaderBindingType::UniformBuffer;
    }

    // For:
    //
    // uniform CameraBuffer
    //
    // match[4] is empty.
    //
    // For:
    //
    // uniform sampler2D Albedo
    //
    // match[4] = Albedo.
    //
    if(result.type == ShaderBindingType::UniformBuffer)
        result.name = type;
    else
        result.name = match[4].str();

    // Find the beginning of "uniform".
    const size_t uniformPos = line.find("uniform", match.position(0));

    if(uniformPos != std::string::npos){
        // Remove only:
        //
        // layout(set = X, binding = X)
        //
        // and preserve the uniform declaration.
        line.erase(
            match.position(0),
            uniformPos - match.position(0)
        );

        // Uniform buffers need std140 on OpenGL.
        if(result.type == ShaderBindingType::UniformBuffer){
            line.insert(0, "layout(std140) ");
        }
    }

    return result;
}

std::string ProcessShaderSource(std::string shaderSource, std::vector<ShaderBinding>& bindings){
    std::stringstream input(shaderSource);
    std::string line;

    std::string output;

    while(std::getline(input, line)){
        auto binding = ParseLayoutBinding(line);

        if(binding){
            /*LogInfo("set:     %u", binding->set);
            LogInfo("binding: %u", binding->binding);
            LogInfo("name:    %s", binding->name.c_str());*/

            bindings.push_back(binding.value());
        }

        output += line;
        output += '\n';
    }

    return output;
}

bool OpenglGPUDevice::_CreatePipeline(PipelineData& data, const char* _source, const PipelineInfo& info){
    int  success;
    char infoLog[512];

    data.info = info;

    //std::string source = std::string(cmd.createPipeline().source);

    //std::vector<ShaderBinding> bindings;
    std::string source = _source; //ProcessShaderSource(cmd.createPipeline().source, bindings);
    //auto out = ProcessShaderSource(source, bindings);
    //LogInfo("-----------------\n%s-------------------\n", out.c_str());

    Gfx::ShaderReflection reflection;
    Gfx::Reflect(_source, reflection);

    std::string vertexSource =
        "#version 460 core\n"
        "#define GFX_API\n"
        "#define OpenGL_API\n"
        "#define UseUniformBuffer\n"
        "#define VERTEX\n" +
        source;

    std::string fragmentSource =
        "#version 460 core\n"
        "#define GFX_API\n"
        "#define OpenGL_API\n"
        "#define UseUniformBuffer\n"
        "#define FRAGMENT\n" +
        source;


    unsigned int vertexShader;
    vertexShader = glCreateShader(GL_VERTEX_SHADER);  
    const GLchar* vCStr = vertexSource.c_str();
    glShaderSource(vertexShader, 1, &vCStr, 0);
    glCompileShader(vertexShader);  
    glGetShaderiv(vertexShader, GL_COMPILE_STATUS, &success);
    if(success == GL_FALSE){
        GLint maxLength = 0;
        glGetShaderiv(vertexShader, GL_INFO_LOG_LENGTH, &maxLength);
        glCheckError();

        std::vector<GLchar> infoLog(maxLength);
        glGetShaderInfoLog(vertexShader, maxLength, &maxLength, &infoLog[0]);
        glCheckError();

        glDeleteShader(vertexShader);
        glCheckError();

        //printf("%s", infoLog.data());
        //Assert(false && "Shader compilation failure!");
        LogError("Shader compilation failure!");
        LogError("%s", infoLog.data());
    }
    Assert(success);

    unsigned int fragShader;
    fragShader = glCreateShader(GL_FRAGMENT_SHADER);  
    const GLchar* fCStr = fragmentSource.c_str();
    glShaderSource(fragShader, 1, &fCStr, 0);
    glCompileShader(fragShader);  
    glGetShaderiv(fragShader, GL_COMPILE_STATUS, &success);
    if(success == GL_FALSE){
        GLint maxLength = 0;
        glGetShaderiv(vertexShader, GL_INFO_LOG_LENGTH, &maxLength);
        glCheckError();

        std::vector<GLchar> infoLog(maxLength);
        glGetShaderInfoLog(vertexShader, maxLength, &maxLength, &infoLog[0]);
        glCheckError();

        glDeleteShader(vertexShader);
        glCheckError();

        //printf("%s", infoLog.data());
        //Assert(false && "Shader compilation failure!");
        LogError("Shader compilation failure!");
        LogError("%s", infoLog.data());
    }
    Assert(success);

    //unsigned int shaderProgram;
    data.program = glCreateProgram();

    glAttachShader(data.program, vertexShader);
    glAttachShader(data.program, fragShader);
    glLinkProgram(data.program);

    glGetProgramiv(data.program, GL_LINK_STATUS, &success);
    Assert(success);

    glDeleteShader(vertexShader);
    glDeleteShader(fragShader); 

    glCheckError();

    for(int i = 0; i < reflection.bindings.size(); i++){
        const auto& _bind = reflection.bindings[i];
        Assert(_bind.binding < MaxBindingsLookUp);
        //Assert(_bind.size != 2912);

        if(_bind.type == BindingType::UniformBuffer){
            GLuint blockIndex = glGetUniformBlockIndex(data.program, _bind.blockName.c_str());
            glCheckError();

            //Assert(blockIndex != GL_INVALID_INDEX);
            data.groupsLookUp[_bind.set].bindingsLookUp[_bind.binding].blockIndex = blockIndex;
            data.groupsLookUp[_bind.set].bindingsLookUp[_bind.binding].bufferSize = _bind.size;

            if(_bind.set == 2) Assert(_bind.size == 256);
        }

        if(_bind.type == BindingType::Texture2D ||
           _bind.type == BindingType::Texture2DArray ||
           _bind.type == BindingType::TextureCube){
            GLint uniformLoc = glGetUniformLocation(data.program, _bind.name.c_str());
            glCheckError();

            //Assert(uniformLoc >= 0);
            data.groupsLookUp[_bind.set].bindingsLookUp[_bind.binding].uniformLoc = uniformLoc;
        }
    }

    /*for(int i = 0; i < bindings.size(); i++){
        if(bindings[i].type == ShaderBindingType::UniformBuffer){
            GLuint blockIndex = glGetUniformBlockIndex(pipelinePool.Get(cmd.createPipeline().id).program, bindings[i].name.c_str());
            glCheckError();

            Assert(blockIndex != GL_INVALID_INDEX);
            pipelinePool.Get(cmd.createPipeline().id).groupsLookUp[bindings[i].set].bindingsLookUp[bindings[i].binding] = blockIndex;
        }

        if(bindings[i].type == ShaderBindingType::Sampler2D){
            GLint uniformLoc = glGetUniformLocation(pipelinePool.Get(cmd.createPipeline().id).program, bindings[i].name.c_str());
            glCheckError();

            Assert(uniformLoc >= 0);
            pipelinePool.Get(cmd.createPipeline().id).groupsLookUp[bindings[i].set].bindingsLookUp[bindings[i].binding] = uniformLoc;
        }
    }*/
    
    return true;
}

void OpenglGPUDevice::_DestroyPipeline(PipelineData& data){
    
}
#pragma endregion

#pragma region Buffer
GLenum GetBufferTarget(BufferUsage usage){
    switch(usage){
        case BufferUsage::Vertex: return GL_ARRAY_BUFFER;
        case BufferUsage::Index: return GL_ELEMENT_ARRAY_BUFFER;
        case BufferUsage::Uniform: return GL_UNIFORM_BUFFER;
        case BufferUsage::Storage: return GL_SHADER_STORAGE_BUFFER;
    }
    Assert(false);
    return GL_ARRAY_BUFFER;
}

GLenum GetOpenGLBufferUsage(BufferMemory memory){
    switch(memory){
        case BufferMemory::GPUOnly: return GL_STATIC_DRAW;
        case BufferMemory::CPUToGPU: return GL_DYNAMIC_DRAW; //TODO: maybe change to GL_STATIC_DRAW, becose on vulkan this CPUToGPU is more fast for dynamic uniform, and dynamic instacing vbo
        case BufferMemory::GPUToCPU: return GL_DYNAMIC_READ;
        case BufferMemory::CPUOnly: return GL_STREAM_DRAW;
    }

    Assert(false);
    return GL_STATIC_DRAW;
}

bool OpenglGPUDevice::_CreateBuffer(BufferData& data, size_t size, BufferUsage usage, BufferMemory memory){
    glGenBuffers(1, &data.buffer);
    glCheckError();
    data.type = GetBufferTarget(usage);
    data.usage = usage;
    data.memory = memory;
    data.size = size;
    return true;
}   

void OpenglGPUDevice::_UpdatedBuffer(BufferData& data, const void* _data, size_t size){
    Assert(size <= data.size);
    glBindBuffer(GL_COPY_WRITE_BUFFER, data.buffer);
    glBufferData(GL_COPY_WRITE_BUFFER, size, _data, GetOpenGLBufferUsage(data.memory));
    glCheckError();
}

void OpenglGPUDevice::_DestroyBuffer(BufferData& data){
    glDeleteBuffers(1, &data.buffer);
    glCheckError();
    data.buffer = 0;
}
#pragma endregion

namespace {
class RestoreTextureBinding{
public:
    RestoreTextureBinding(bool enabled, GLenum textureTarget, GLenum binding)
        : target(textureTarget), restore(enabled){
        if(restore) glGetIntegerv(binding, &texture);
    }

    ~RestoreTextureBinding(){
        if(restore) glBindTexture(target, static_cast<GLuint>(texture));
    }

private:
    GLenum target;
    bool restore;
    GLint texture = 0;
};

class RestoreFramebufferBindings{
public:
    explicit RestoreFramebufferBindings(bool enabled) : restore(enabled){
        if(restore){
            glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &readFramebuffer);
            glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &drawFramebuffer);
        }
    }

    ~RestoreFramebufferBindings(){
        if(restore){
            glBindFramebuffer(GL_READ_FRAMEBUFFER, static_cast<GLuint>(readFramebuffer));
            glBindFramebuffer(GL_DRAW_FRAMEBUFFER, static_cast<GLuint>(drawFramebuffer));
        }
    }

private:
    bool restore;
    GLint readFramebuffer = 0;
    GLint drawFramebuffer = 0;
};
}

#pragma region Texture2D

GLenum GetTextureDataType(ImageFormat f){
    switch(f){
        case ImageFormat::R8_UNORM: return GL_UNSIGNED_BYTE;
        case ImageFormat::R32F: return GL_FLOAT;

        case ImageFormat::R8G8B8_UNORM: return GL_UNSIGNED_BYTE;
        case ImageFormat::R8G8B8_SRGB: return GL_UNSIGNED_BYTE;

        case ImageFormat::R8G8B8A8_UNORM: return GL_UNSIGNED_BYTE;
        case ImageFormat::R8G8B8A8_SRGB: return GL_UNSIGNED_BYTE;
        case ImageFormat::RGB11B10F:
        case ImageFormat::RGB16F:
        case ImageFormat::RGBA16F:
        case ImageFormat::RGB32F:
        case ImageFormat::RGBA32F: return GL_FLOAT;
        case ImageFormat::RED_INTEGER: return GL_INT;
        case ImageFormat::DEPTH24_STENCIL8: return GL_UNSIGNED_INT_24_8;
        case ImageFormat::DEPTH32F_STENCIL8: return GL_FLOAT_32_UNSIGNED_INT_24_8_REV;
        case ImageFormat::DEPTH_COMPONENT16: return GL_UNSIGNED_SHORT;
        case ImageFormat::DEPTH_COMPONENT24: return GL_UNSIGNED_INT;
        case ImageFormat::DEPTH_COMPONENT32:
        case ImageFormat::DEPTH_COMPONENT32F: return GL_FLOAT;
    }

    Assert(false);
    return GL_INVALID_ENUM;
}

GLenum GetTextureInternalFormat(ImageFormat f){
    switch(f){
        case ImageFormat::R8_UNORM: return GL_R8;
        case ImageFormat::R32F: return GL_R32F;

        case ImageFormat::R8G8B8_UNORM: return GL_RGB8;
        case ImageFormat::R8G8B8_SRGB: return GL_SRGB8;

        case ImageFormat::R8G8B8A8_UNORM: return GL_RGBA8;
        case ImageFormat::R8G8B8A8_SRGB: return GL_SRGB8_ALPHA8;
        case ImageFormat::RGB11B10F: return GL_R11F_G11F_B10F;
        case ImageFormat::RGB16F: return GL_RGB16F;
        case ImageFormat::RGBA16F: return GL_RGBA16F;
        case ImageFormat::RGB32F: return GL_RGB32F;
        case ImageFormat::RGBA32F: return GL_RGBA32F;
        case ImageFormat::RED_INTEGER: return GL_R32I;
        case ImageFormat::DEPTH24_STENCIL8: return GL_DEPTH24_STENCIL8;
        case ImageFormat::DEPTH32F_STENCIL8: return GL_DEPTH32F_STENCIL8;
        case ImageFormat::DEPTH_COMPONENT16: return GL_DEPTH_COMPONENT16;
        case ImageFormat::DEPTH_COMPONENT24: return GL_DEPTH_COMPONENT24;
        case ImageFormat::DEPTH_COMPONENT32: return GL_DEPTH_COMPONENT32;
        case ImageFormat::DEPTH_COMPONENT32F: return GL_DEPTH_COMPONENT32F;
    }

    Assert(false);
    return GL_INVALID_ENUM;
}

GLint GetTextureFormat(ImageFormat f){
    switch(f){
        case ImageFormat::R8_UNORM: return GL_RED;
        case ImageFormat::R32F: return GL_RED;

        case ImageFormat::R8G8B8_UNORM: return GL_RGB;
        case ImageFormat::R8G8B8_SRGB: return GL_RGB;

        case ImageFormat::R8G8B8A8_UNORM: return GL_RGBA;
        case ImageFormat::R8G8B8A8_SRGB: return GL_RGBA;
        case ImageFormat::RGB11B10F:
        case ImageFormat::RGB16F:
        case ImageFormat::RGB32F: return GL_RGB;
        case ImageFormat::RGBA16F:
        case ImageFormat::RGBA32F: return GL_RGBA;
        case ImageFormat::RED_INTEGER: return GL_RED_INTEGER;
        case ImageFormat::DEPTH24_STENCIL8:
        case ImageFormat::DEPTH32F_STENCIL8: return GL_DEPTH_STENCIL;
        case ImageFormat::DEPTH_COMPONENT16:
        case ImageFormat::DEPTH_COMPONENT24:
        case ImageFormat::DEPTH_COMPONENT32:
        case ImageFormat::DEPTH_COMPONENT32F: return GL_DEPTH_COMPONENT;
    }

    Assert(false);
    return GL_INVALID_VALUE;
}

GLenum ToGLTextureFilter(TextureFilter filter, bool mipmapped = false){
    if(mipmapped)
        return filter == TextureFilter::Nearest ? GL_NEAREST_MIPMAP_NEAREST : GL_LINEAR_MIPMAP_LINEAR;
    return filter == TextureFilter::Nearest ? GL_NEAREST : GL_LINEAR;
}

GLenum ToGLTextureWrapping(TextureWrapping wrapping){
    switch(wrapping){
        case TextureWrapping::Repeat:         return GL_REPEAT;
        case TextureWrapping::MirroredRepeat: return GL_MIRRORED_REPEAT;
        case TextureWrapping::ClampToEdge:    return GL_CLAMP_TO_EDGE;
        case TextureWrapping::ClampToBorder:  return GL_CLAMP_TO_BORDER;
    }
    return GL_REPEAT;
}

static uint32_t GetTextureMipLevels(uint32_t width, uint32_t height, bool mipmap, uint32_t requested = 0){
    if(requested > 0) return requested;
    if(!mipmap) return 1;
    uint32_t levels = 1;
    for(uint32_t size = std::max(width, height); size > 1; size >>= 1) ++levels;
    return levels;
}


bool OpenglGPUDevice::_CreateTexture2D(Texture2DData& texData, const Texture2DInfo& info){
    RestoreTextureBinding restore(!IsThreaded(), GL_TEXTURE_2D, GL_TEXTURE_BINDING_2D);
    /*texData.info = info;

    glGenTextures(1, &texData.tex);  
    glBindTexture(GL_TEXTURE_2D, texData.tex);  
    glCheckError();

    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, ToGLTextureWrapping(info.wrapping));
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, ToGLTextureWrapping(info.wrapping));
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, ToGLTextureFilter(info.filter, info.mipmap));
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, ToGLTextureFilter(info.filter));
    glCheckError();

    glTexImage2D(
        GL_TEXTURE_2D, 0, 
        GetTextureInternalFormat(texData.info.format), 
        texData.info.width, texData.info.height, 0, 
        GetTextureFormat(texData.info.format), 
        GetTextureDataType(texData.info.format), 
        nullptr
    );
    glCheckError();
    if(texData.info.mipmap) glGenerateMipmap(GL_TEXTURE_2D);
    glCheckError();*/
    
    if(info.width == 0 || info.height == 0 || info.mipLevels > GetTextureMipLevels(info.width, info.height, true)) return false;
    texData.info = info;

    glGenTextures(1, &texData.tex);  
    glBindTexture(GL_TEXTURE_2D, texData.tex);  
    glCheckError();

    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, ToGLTextureWrapping(info.wrapping));
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, ToGLTextureWrapping(info.wrapping));
    const uint32_t mipLevels = GetTextureMipLevels(info.width, info.height, info.mipmap, info.mipLevels);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 0);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, static_cast<GLint>(mipLevels - 1));
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, ToGLTextureFilter(info.filter, mipLevels > 1));
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, ToGLTextureFilter(info.filter));
    glCheckError();

    for(uint32_t mip = 0; mip < mipLevels; ++mip)
        glTexImage2D(GL_TEXTURE_2D, mip, GetTextureInternalFormat(texData.info.format),
            std::max(1u, texData.info.width >> mip), std::max(1u, texData.info.height >> mip), 0,
            GetTextureFormat(texData.info.format), GetTextureDataType(texData.info.format), nullptr);
    glCheckError();
    return true;
} 

void OpenglGPUDevice::_UploadTexture2D(Texture2DData& texData, const void* data, size_t size, int mipLevel){
    RestoreTextureBinding restore(!IsThreaded(), GL_TEXTURE_2D, GL_TEXTURE_BINDING_2D);
    const uint32_t mipLevels = GetTextureMipLevels(texData.info.width, texData.info.height, texData.info.mipmap, texData.info.mipLevels);
    if(mipLevel < 0 || static_cast<uint32_t>(mipLevel) >= mipLevels || size == 0) return;
    const uint32_t width = std::max(1u, texData.info.width >> mipLevel);
    const uint32_t height = std::max(1u, texData.info.height >> mipLevel);
    glBindTexture(GL_TEXTURE_2D, texData.tex);
    glCheckError();
    glTexSubImage2D(GL_TEXTURE_2D, mipLevel, 0, 0, width, height, GetTextureFormat(texData.info.format), GetTextureDataType(texData.info.format), data);
    glCheckError();
    if(texData.info.mipmap && texData.info.mipLevels == 0 && mipLevel == 0) glGenerateMipmap(GL_TEXTURE_2D);
    glCheckError();
}

void OpenglGPUDevice::_DestroyTexture2D(Texture2DData& data){

} 

bool OpenglGPUDevice::_CreateTexture2DArray(Texture2DArrayData& data, const Texture2DArrayInfo& info){
    RestoreTextureBinding restore(!IsThreaded(), GL_TEXTURE_2D_ARRAY, GL_TEXTURE_BINDING_2D_ARRAY);
    if(info.width == 0 || info.height == 0 || info.arrayElements == 0) return false;
    if(info.mipLevels > GetTextureMipLevels(info.width, info.height, true)) return false;
    data.info = info;
    const uint32_t mipLevels = GetTextureMipLevels(info.width, info.height, info.mipmap, info.mipLevels);
    glGenTextures(1, &data.tex);
    glBindTexture(GL_TEXTURE_2D_ARRAY, data.tex);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, ToGLTextureWrapping(info.wrapping));
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, ToGLTextureWrapping(info.wrapping));
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_BASE_LEVEL, 0);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAX_LEVEL, static_cast<GLint>(mipLevels - 1));
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, ToGLTextureFilter(info.filter, mipLevels > 1));
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, ToGLTextureFilter(info.filter));
    for(uint32_t mip = 0; mip < mipLevels; ++mip)
        glTexImage3D(GL_TEXTURE_2D_ARRAY, mip, GetTextureInternalFormat(info.format),
            std::max(1u, info.width >> mip), std::max(1u, info.height >> mip), info.arrayElements,
            0, GetTextureFormat(info.format), GetTextureDataType(info.format), nullptr);
    glCheckError();
    return true;
}

void OpenglGPUDevice::_UploadTexture2DArray(Texture2DArrayData& data, const void* bytes, size_t, int arrayElement, int mipLevel){
    RestoreTextureBinding restore(!IsThreaded(), GL_TEXTURE_2D_ARRAY, GL_TEXTURE_BINDING_2D_ARRAY);
    if(arrayElement < 0 || mipLevel < 0 || static_cast<uint32_t>(arrayElement) >= data.info.arrayElements || static_cast<uint32_t>(mipLevel) >= GetTextureMipLevels(data.info.width, data.info.height, data.info.mipmap, data.info.mipLevels)) return;
    glBindTexture(GL_TEXTURE_2D_ARRAY, data.tex);
    glTexSubImage3D(GL_TEXTURE_2D_ARRAY, mipLevel, 0, 0, arrayElement,
        std::max(1u, data.info.width >> mipLevel), std::max(1u, data.info.height >> mipLevel), 1,
        GetTextureFormat(data.info.format), GetTextureDataType(data.info.format), bytes);
    if(data.info.mipmap && data.info.mipLevels == 0 && mipLevel == 0) glGenerateMipmap(GL_TEXTURE_2D_ARRAY);
    glCheckError();
}

void OpenglGPUDevice::_DestroyTexture2DArray(Texture2DArrayData& data){
    if(data.tex) glDeleteTextures(1, &data.tex);
    data = {};
}

bool OpenglGPUDevice::_CreateCubemap(CubemapData& data, const CubemapInfo& info){
    RestoreTextureBinding restore(!IsThreaded(), GL_TEXTURE_CUBE_MAP, GL_TEXTURE_BINDING_CUBE_MAP);
    /*data.info = info;
    glGenTextures(1, &data.tex);
    glBindTexture(GL_TEXTURE_CUBE_MAP, data.tex);
    for(int face = 0; face < 6; ++face){
        glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + face, 0,
            GetTextureInternalFormat(info.format), info.width, info.height, 0,
            GetTextureFormat(info.format), GetTextureDataType(info.format), nullptr);
    }
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, ToGLTextureFilter(info.filter, info.mipmap));
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, ToGLTextureFilter(info.filter));
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, ToGLTextureWrapping(info.wrapping));
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, ToGLTextureWrapping(info.wrapping));
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_R, ToGLTextureWrapping(info.wrapping));
    if(info.mipmap) glGenerateMipmap(GL_TEXTURE_CUBE_MAP);*/

    if(info.width == 0 || info.height == 0 || info.mipLevels > GetTextureMipLevels(info.width, info.height, true)) return false;
    data.info = info;
    glGenTextures(1, &data.tex);
    glBindTexture(GL_TEXTURE_CUBE_MAP, data.tex);
    const uint32_t mipLevels = GetTextureMipLevels(info.width, info.height, info.mipmap, info.mipLevels);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, ToGLTextureFilter(info.filter, mipLevels > 1));
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, ToGLTextureFilter(info.filter));
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, ToGLTextureWrapping(info.wrapping));
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, ToGLTextureWrapping(info.wrapping));
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_R, ToGLTextureWrapping(info.wrapping));
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_BASE_LEVEL, 0);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAX_LEVEL, static_cast<GLint>(mipLevels - 1));
    for(uint32_t mip = 0; mip < mipLevels; ++mip)
        for(int face = 0; face < 6; ++face)
            glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + face, mip, GetTextureInternalFormat(info.format),
                std::max(1u, info.width >> mip), std::max(1u, info.height >> mip), 0,
                GetTextureFormat(info.format), GetTextureDataType(info.format), nullptr);
    return true;
}

void OpenglGPUDevice::_UploadCubemap(CubemapData& data, const void* rawData, size_t size, int mipLevel){
    RestoreTextureBinding restore(!IsThreaded(), GL_TEXTURE_CUBE_MAP, GL_TEXTURE_BINDING_CUBE_MAP);
    const uint32_t mipLevels = GetTextureMipLevels(data.info.width, data.info.height, data.info.mipmap, data.info.mipLevels);
    if(mipLevel < 0 || static_cast<uint32_t>(mipLevel) >= mipLevels || size == 0) return;
    const uint32_t width = std::max(1u, data.info.width >> mipLevel);
    const uint32_t height = std::max(1u, data.info.height >> mipLevel);
    const size_t bytesPerPixel = data.info.format == ImageFormat::R8G8B8_UNORM || data.info.format == ImageFormat::R8G8B8_SRGB ? 3 : 4;
    const size_t expectedFaceSize = static_cast<size_t>(width) * height * bytesPerPixel;
    const size_t expected = expectedFaceSize * 6;
    if(size < expected || size % 6 != 0) return;
    const size_t faceSize = size / 6;
    glBindTexture(GL_TEXTURE_CUBE_MAP, data.tex);
    for(int face = 0; face < 6; ++face){
        glTexSubImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + face, mipLevel, 0, 0,
            width, height, GetTextureFormat(data.info.format),
            GetTextureDataType(data.info.format), static_cast<const uint8_t*>(rawData) + face * faceSize);
        glCheckError();
    }
    if(data.info.mipmap && data.info.mipLevels == 0 && mipLevel == 0) glGenerateMipmap(GL_TEXTURE_CUBE_MAP);
    glCheckError();
}

void OpenglGPUDevice::_UploadCubemapFace(CubemapData& data, const void* rawData, size_t size, CubemapFace face, int mipLevel){
    RestoreTextureBinding restore(!IsThreaded(), GL_TEXTURE_CUBE_MAP, GL_TEXTURE_BINDING_CUBE_MAP);
    const uint32_t faceIndex = static_cast<uint32_t>(face);
    const uint32_t mipLevels = GetTextureMipLevels(data.info.width, data.info.height, data.info.mipmap, data.info.mipLevels);
    if(faceIndex >= 6 || mipLevel < 0 || static_cast<uint32_t>(mipLevel) >= mipLevels || size == 0) return;
    const uint32_t width = std::max(1u, data.info.width >> mipLevel);
    const uint32_t height = std::max(1u, data.info.height >> mipLevel);
    glBindTexture(GL_TEXTURE_CUBE_MAP, data.tex);
    glTexSubImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + faceIndex, mipLevel, 0, 0, width, height,
        GetTextureFormat(data.info.format), GetTextureDataType(data.info.format), rawData);
    if(data.info.mipmap && data.info.mipLevels == 0 && mipLevel == 0) glGenerateMipmap(GL_TEXTURE_CUBE_MAP);
    glCheckError();
}

void OpenglGPUDevice::_DestroyCubemap(CubemapData& data){
    if(data.tex != 0) glDeleteTextures(1, &data.tex);
    data.tex = 0;
}
#pragma endregion

#pragma region BindGroupLayout
bool OpenglGPUDevice::_CreateBindGroupLayout(BindGroupLayoutData& data, const BindGroupLayoutInfo& info){
    data.info = info;
    return true;
}

void OpenglGPUDevice::_DestroyBindGroupLayout(BindGroupLayoutData& data){

}
#pragma endregion

#pragma region BindGroup
bool OpenglGPUDevice::_CreateBindGroup(BindGroupData& data, const BindGroupInfo& info){
    //data.info = info;

    data.layout = info.layout;

    data.entries.clear();
    for(int i = 0; i < info.entriesCount; i++){
        data.entries.push_back(info.entries[i]);
    }

    return true;
}
#pragma endregion

#pragma region Framebuffer
GLenum ToGLInternalFormat(FramebufferTextureFormat format){
    switch(format){
        case FramebufferTextureFormat::RGB: return GL_RGB8;
        case FramebufferTextureFormat::RGBA8: return GL_RGBA8;
        case FramebufferTextureFormat::RGB11B10F: return GL_R11F_G11F_B10F;
        case FramebufferTextureFormat::RGB16F: return GL_RGB16F;
        case FramebufferTextureFormat::RGBA16F: return GL_RGBA16F;
        case FramebufferTextureFormat::RGB32F: return GL_RGB32F;
        case FramebufferTextureFormat::RGBA32F: return GL_RGBA32F;
        case FramebufferTextureFormat::RED_INTEGER: return GL_R32I;
        default: return GL_NONE;
    }
}

GLenum ToGLFormat(FramebufferTextureFormat format){
    switch(format){
        case FramebufferTextureFormat::RGB:
        case FramebufferTextureFormat::RGB11B10F:
        case FramebufferTextureFormat::RGB16F:
        case FramebufferTextureFormat::RGB32F: return GL_RGB;
        case FramebufferTextureFormat::RGBA8:
        case FramebufferTextureFormat::RGBA16F:
        case FramebufferTextureFormat::RGBA32F: return GL_RGBA;
        case FramebufferTextureFormat::RED_INTEGER: return GL_RED_INTEGER;
        default:
            return GL_NONE;
    }
}

GLenum ToGLType(FramebufferTextureFormat format){
    switch(format){
        case FramebufferTextureFormat::RED_INTEGER: return GL_INT;
        case FramebufferTextureFormat::RGB11B10F: return GL_UNSIGNED_INT_10F_11F_11F_REV;
        case FramebufferTextureFormat::RGB16F:
        case FramebufferTextureFormat::RGBA16F:
        case FramebufferTextureFormat::RGB32F:
        case FramebufferTextureFormat::RGBA32F: return GL_FLOAT;
        default: return GL_UNSIGNED_BYTE;
    }
}

GLenum ToGLDepthInternalFormat(FramebufferDepthTextureFormat format){
    switch(format){
        case FramebufferDepthTextureFormat::DEPTH24_STENCIL8: return GL_DEPTH24_STENCIL8;
        case FramebufferDepthTextureFormat::DEPTH32F_STENCIL8: return GL_DEPTH32F_STENCIL8;
        case FramebufferDepthTextureFormat::DEPTH_COMPONENT16: return GL_DEPTH_COMPONENT16;
        case FramebufferDepthTextureFormat::DEPTH_COMPONENT24: return GL_DEPTH_COMPONENT24;
        case FramebufferDepthTextureFormat::DEPTH_COMPONENT32: return GL_DEPTH_COMPONENT32;
        case FramebufferDepthTextureFormat::DEPTH_COMPONENT32F: return GL_DEPTH_COMPONENT32F;
        default: return GL_NONE;
    }
}

bool OpenglGPUDevice::_CreateFramebuffer(FramebufferData& data, const FrameBufferCreateInfo& info){
    #undef max
    if(!IsValidFramebufferCreateInfo(info)) return false;
    data.info = info;
    data.layout = info.layout;
    data.width = info.width;
    data.height = info.height;

    // ------------------------------------------------------------
    // Create framebuffer
    // ------------------------------------------------------------
    glGenFramebuffers(1, &data.framebuffer);
    RestoreFramebufferBindings restoreFramebuffers(!IsThreaded());
    RestoreTextureBinding restore2D(!IsThreaded(), GL_TEXTURE_2D, GL_TEXTURE_BINDING_2D);
    RestoreTextureBinding restoreArray(!IsThreaded(), GL_TEXTURE_2D_ARRAY, GL_TEXTURE_BINDING_2D_ARRAY);
    RestoreTextureBinding restoreCube(!IsThreaded(), GL_TEXTURE_CUBE_MAP, GL_TEXTURE_BINDING_CUBE_MAP);
    glBindFramebuffer(GL_FRAMEBUFFER, data.framebuffer);

    const bool isArray = info.layout.type == FramebufferAttachmentType::TEXTURE_2D_ARRAY;
    const bool isCube = info.layout.type == FramebufferAttachmentType::CUBEMAP;
    const uint32_t layerCount = isCube ? 6u : isArray ? math::max<uint8_t>(1u, info.layout.layers) : 1u;
    if(isCube) Assert(info.width == info.height);

    // ------------------------------------------------------------
    // Color attachments
    // ------------------------------------------------------------
    data.colorAttachments.resize(info.layout.colorAttachmentsCount);

    std::vector<GLenum> drawBuffers;
    drawBuffers.reserve(info.layout.colorAttachmentsCount);

    for(uint32_t i = 0; i < info.layout.colorAttachmentsCount; ++i){
        const FramebufferAttachment& attachment = info.layout.colorAttachments[i];

        //OpenGLFramebufferAttachment& texture = data.colorAttachments[i];
        //texture.format = attachment.format;

        GLenum internalFormat = ToGLInternalFormat(attachment.format);
        GLenum format = ToGLFormat(attachment.format);
        GLenum type = ToGLType(attachment.format);

        Assert(internalFormat != GL_NONE);

        // --------------------------------------------------------
        // Create texture
        // --------------------------------------------------------
        glGenTextures(1, &data.colorAttachments[i]);
        const GLenum target = isArray ? GL_TEXTURE_2D_ARRAY : isCube ? GL_TEXTURE_CUBE_MAP : GL_TEXTURE_2D;
        glBindTexture(target, data.colorAttachments[i]);
        glTexParameteri(target, GL_TEXTURE_MIN_FILTER, ToGLTextureFilter(info.filter, info.mipLevels > 1));
        glTexParameteri(target, GL_TEXTURE_MAG_FILTER, ToGLTextureFilter(info.filter));
        glTexParameteri(target, GL_TEXTURE_WRAP_S, ToGLTextureWrapping(info.wrapping));
        glTexParameteri(target, GL_TEXTURE_WRAP_T, ToGLTextureWrapping(info.wrapping));
        if(isCube) glTexParameteri(target, GL_TEXTURE_WRAP_R, ToGLTextureWrapping(info.wrapping));

        // --------------------------------------------------------
        // Allocate texture
        // --------------------------------------------------------
        glTexParameteri(target, GL_TEXTURE_BASE_LEVEL, 0);
        glTexParameteri(target, GL_TEXTURE_MAX_LEVEL, static_cast<GLint>(info.mipLevels - 1));
        for(uint32_t mip = 0; mip < info.mipLevels; ++mip){
            const GLsizei mipWidth = static_cast<GLsizei>(std::max(1u, info.width >> mip));
            const GLsizei mipHeight = static_cast<GLsizei>(std::max(1u, info.height >> mip));
            if(isArray){
                glTexImage3D(target, mip, internalFormat, mipWidth, mipHeight, layerCount, 0, format, type, nullptr);
            } else if(isCube){
                for(uint32_t face = 0; face < 6; ++face)
                    glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + face, mip, internalFormat, mipWidth, mipHeight, 0, format, type, nullptr);
            } else {
                glTexImage2D(target, mip, internalFormat, mipWidth, mipHeight, 0, format, type, nullptr);
            }
        }

        // --------------------------------------------------------
        // Attach texture to framebuffer
        // --------------------------------------------------------
        if(isArray)
            glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0 + i, data.colorAttachments[i], 0, 0);
        else
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0 + i, isCube ? GL_TEXTURE_CUBE_MAP_POSITIVE_X : GL_TEXTURE_2D, data.colorAttachments[i], 0);
        drawBuffers.push_back(GL_COLOR_ATTACHMENT0 + i);
    }

    // ------------------------------------------------------------
    // Depth attachment
    // ------------------------------------------------------------
    if(info.layout.depthAttachment.format != FramebufferDepthTextureFormat::None){
        const FramebufferDepthAttachment& attachment = info.layout.depthAttachment;
        //OpenGLFramebufferDepthAttachment& texture = data.depthAttachment;
        //texture.format = attachment.format;

        GLenum internalFormat = ToGLDepthInternalFormat(attachment.format);
        Assert(internalFormat != GL_NONE);

        // --------------------------------------------------------
        // Create depth texture
        // --------------------------------------------------------
        glGenTextures(1, &data.depthAttachment);
        const GLenum target = isArray ? GL_TEXTURE_2D_ARRAY : isCube ? GL_TEXTURE_CUBE_MAP : GL_TEXTURE_2D;
        glBindTexture(target, data.depthAttachment);
        glTexParameteri(target, GL_TEXTURE_MIN_FILTER, ToGLTextureFilter(info.filter, info.mipLevels > 1));
        glTexParameteri(target, GL_TEXTURE_MAG_FILTER, ToGLTextureFilter(info.filter));
        glTexParameteri(target, GL_TEXTURE_WRAP_S, ToGLTextureWrapping(info.wrapping));
        glTexParameteri(target, GL_TEXTURE_WRAP_T, ToGLTextureWrapping(info.wrapping));
        if(isCube) glTexParameteri(target, GL_TEXTURE_WRAP_R, ToGLTextureWrapping(info.wrapping));

        // --------------------------------------------------------
        // Allocate depth texture
        // --------------------------------------------------------
        const bool hasStencil = attachment.format == FramebufferDepthTextureFormat::DEPTH24_STENCIL8 ||
            attachment.format == FramebufferDepthTextureFormat::DEPTH32F_STENCIL8;
        const GLenum format = hasStencil ? GL_DEPTH_STENCIL : GL_DEPTH_COMPONENT;
        const GLenum type = attachment.format == FramebufferDepthTextureFormat::DEPTH24_STENCIL8
            ? GL_UNSIGNED_INT_24_8
            : attachment.format == FramebufferDepthTextureFormat::DEPTH32F_STENCIL8
                ? GL_FLOAT_32_UNSIGNED_INT_24_8_REV
                : attachment.format == FramebufferDepthTextureFormat::DEPTH_COMPONENT16
                    ? GL_UNSIGNED_SHORT
                    : attachment.format == FramebufferDepthTextureFormat::DEPTH_COMPONENT24
                        ? GL_UNSIGNED_INT
                        : GL_FLOAT;

        glTexParameteri(target, GL_TEXTURE_BASE_LEVEL, 0);
        glTexParameteri(target, GL_TEXTURE_MAX_LEVEL, static_cast<GLint>(info.mipLevels - 1));
        for(uint32_t mip = 0; mip < info.mipLevels; ++mip){
            const GLsizei mipWidth = static_cast<GLsizei>(std::max(1u, info.width >> mip));
            const GLsizei mipHeight = static_cast<GLsizei>(std::max(1u, info.height >> mip));
            if(isArray){
                glTexImage3D(target, mip, internalFormat, mipWidth, mipHeight, layerCount, 0, format, type, nullptr);
            } else if(isCube){
                for(uint32_t face = 0; face < 6; ++face)
                    glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + face, mip, internalFormat, mipWidth, mipHeight, 0, format, type, nullptr);
            } else {
                glTexImage2D(target, mip, internalFormat, mipWidth, mipHeight, 0, format, type, nullptr);
            }
        }

        // --------------------------------------------------------
        // Attach depth
        // --------------------------------------------------------
        const GLenum depthTarget = hasStencil ? GL_DEPTH_STENCIL_ATTACHMENT : GL_DEPTH_ATTACHMENT;
        if(isArray)
            glFramebufferTextureLayer(GL_FRAMEBUFFER, depthTarget, data.depthAttachment, 0, 0);
        else
            glFramebufferTexture2D(GL_FRAMEBUFFER, depthTarget, isCube ? GL_TEXTURE_CUBE_MAP_POSITIVE_X : GL_TEXTURE_2D, data.depthAttachment, 0);
        
    }

    // ------------------------------------------------------------
    // Configure draw buffers
    // ------------------------------------------------------------
    if(drawBuffers.empty()){
        glDrawBuffer(GL_NONE);
        glReadBuffer(GL_NONE);
    } else {
        glDrawBuffers(static_cast<GLsizei>(drawBuffers.size()), drawBuffers.data());
    }

    // ------------------------------------------------------------
    // Check framebuffer
    // ------------------------------------------------------------
    GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    Assert(status == GL_FRAMEBUFFER_COMPLETE && "OpenGL framebuffer is incomplete");

    glBindTexture(isArray ? GL_TEXTURE_2D_ARRAY : isCube ? GL_TEXTURE_CUBE_MAP : GL_TEXTURE_2D, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);

    return true;
}

void OpenglGPUDevice::_DestroyFramebuffer(FramebufferData& data){
    if(data.framebuffer != 0){
        glDeleteFramebuffers(1, &data.framebuffer);
        data.framebuffer = 0;
    }
    if(!data.colorAttachments.empty()){
        glDeleteTextures(static_cast<GLsizei>(data.colorAttachments.size()), data.colorAttachments.data());
        data.colorAttachments.clear();
    }
    if(data.depthAttachment != 0){
        glDeleteTextures(1, &data.depthAttachment);
        data.depthAttachment = 0;
    }
}
#pragma endregion

#pragma region Device
GraphicsStats& OpenglGPUDevice::GetStats(){ return _GraphicsStats; }
GPUMemoryStats& OpenglGPUDevice::GetMemoryStats(){ return _GPUMemoryStats; }
GraphicsDebug& OpenglGPUDevice::GetGraphicsDebug(){ return _GraphicsDebug; }

GraphicsDeviceInfo OpenglGPUDevice::GetInfo(){
    return info;
}

OpenglGPUDevice::OpenglGPUDevice(){
    info.apiName = GetName();
    info.version = 4;
    info.supportUniformBuffer = true;

    #ifdef DONT_DEFERRED_RESOURCE_CREATION
    info.useSharedContext = true;
    #else
    info.useSharedContext = false;
    #endif

    windowFrameBufferLayout.colorAttachments[0].format = FramebufferTextureFormat::RGBA8;
    windowFrameBufferLayout.colorAttachmentsCount = 1;
    windowFrameBufferLayout.depthAttachment.format = FramebufferDepthTextureFormat::DEPTH24_STENCIL8;
    windowFrameBufferLayout.swapChainTarget = true;
}

FrameBufferLayout OpenglGPUDevice::GetWindowFrameBufferLayout(){
    return windowFrameBufferLayout;
}

void OpenglGPUDevice::LoadContext(void* data){
    LogInfo("OpenGLGraphicsDevice::LoadContext");
    #ifdef __EMSCRIPTEN__
    #else
    gladLoadGLLoader((GLADloadproc)data);
    #endif
}

void OpenglGPUDevice::_Init(){
    LogInfo("OpenglGPUDevice::Initialize");
    ImGuiInitialize();
    glViewport(0, 0, Application::ScreenWidth(), Application::ScreenHeight());
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    
    LogInfo("Opengl Version: %s", (char*)glGetString(GL_VERSION));
    LogInfo("GL_VENDOR: %s", (char*)glGetString(GL_VENDOR));
    LogInfo("GL_RENDERER: %s", (char*)glGetString(GL_RENDERER));
    LogInfo("GL_SHADING_LANGUAGE_VERSION: %s", (char*)glGetString(GL_SHADING_LANGUAGE_VERSION));

#if defined(OpenGL46) && !defined(__EMSCRIPTEN__) && ENABLE_OPENL_ERROR
    glEnable(GL_DEBUG_OUTPUT);
    glEnable(GL_DEBUG_OUTPUT_SYNCHRONOUS);
    glDebugMessageCallback(OpenGLDebugCallback, nullptr);
    glDebugMessageControl(GL_DONT_CARE, GL_DONT_CARE, GL_DONT_CARE, 0, nullptr, GL_TRUE);
#endif
    
    glGenVertexArrays(1, &globalVAO);
	glBindVertexArray(globalVAO);
    glCheckError();

    /*std::string shaderSource = R"GLSL(
    layout(location = 0) in vec3 aPos;
    layout(location = 7) in vec3 aColor;

    layout(set = 0, binding = 0) uniform CameraBuffer{
        mat4 view;
        mat4 proj;
        mat4 viewproj;
    } cameraData;
    layout(set = 0, binding = 2) uniform sampler2D test; 
    layout(set = 1, binding = 0) uniform samplerCube test2; 
    )GLSL";

    std::vector<ShaderBinding> bindings;
    auto out = ProcessShaderSource(shaderSource, bindings);
    LogInfo("-----------------\n%s-------------------\n", out.c_str());*/

    /*std::string line = "layout       (     set        =    0,       binding =       0      )   uniform         CameraBuffer";

    auto binding = ParseLayoutBinding(line);
    if(binding){
        LogInfo("set:     %u", binding->set);
        LogInfo("binding: %u", binding->binding);
        LogInfo("name:    %s", binding->name.c_str());
        LogInfo("line:    %s", line.c_str());
    }*/
}

void OpenglGPUDevice::_Shut(){
    LogInfo("OpenglGPUDevice::Shut");
    texture2DArrayPool.ForEach([&](uint32_t, Texture2DArrayData& data){ if(data.tex != 0) _DestroyTexture2DArray(data); });
    cubemapPool.ForEach([&](uint32_t, CubemapData& data){
        if(data.tex != 0) _DestroyCubemap(data);
    });
    ImGuiShutdown();
}

bool OpenglGPUDevice::ImGuiSupported() const {
    return info.useSharedContext == true; 
    return true; 
}

void OpenglGPUDevice::ImGuiInitialize(){
    if(ImGuiSupported() == false) return;

    ImGui_ImplOpenGL3_Init("#version 460");
    // Build the font atlas before the main thread calls ImGui::NewFrame().
    // Subsequent backend NewFrame calls remain on the render thread.
    ImGui_ImplOpenGL3_NewFrame();
}

void OpenglGPUDevice::ImGuiNewFrame(){
    ImGui_ImplOpenGL3_NewFrame();
}

void OpenglGPUDevice::SubmitImGuiDrawData(void* data, ImGuiDrawDataDestroyFunction destroy){
    auto& frame = *multithreadRendererContext.simulationFrame;
    frame.RecordImGuiDrawData(data, destroy);
}

void* OpenglGPUDevice::ImGuiTexture2D(Texture2D texture){
    return multithreadRendererContext.simulationFrame->imguiImages.Texture(texture);
}

void OpenglGPUDevice::ReadFramebufferColor(Framebuffer framebuffer, uint32_t attachment, ColorReadbackCallback complete){
    multithreadRendererContext.simulationFrame->colorReadbacks.push_back({framebuffer, attachment, std::move(complete)});
}

void* OpenglGPUDevice::ImGuiFramebufferColorAttachment(Framebuffer framebuffer, uint32_t attachment){
    return multithreadRendererContext.simulationFrame->imguiImages.ColorAttachment(framebuffer, attachment);
}

void OpenglGPUDevice::ImGuiShutdown(){
    if(ImGuiSupported() == false) return;

    ImGui_ImplOpenGL3_Shutdown();
}

void OpenglGPUDevice::InitializeRendering(){
    multithreadRendererContext.StartupFrames();

    if(IsThreaded()){
        multithreadRendererContext.init = [&](){ _Init(); }; //_Init;
        multithreadRendererContext.shut = [&](){ _Shut(); }; //_Shut;
        multithreadRendererContext.runRender = [&](RenderFrame& f){ 
            SimpleTimer s([&](float t){ 
                //LogInfo("RunRender: %g", t);
                profilesGpu.push_back({"RunRender", t}); 
            });
            RunRender(f); 
            f.Clear(); 
            Platform::SwapBuffers(); 
        };
        multithreadRendererContext.Init();
    } else {
        _Init();
        auto& frame = *multithreadRendererContext.simulationFrame;
#ifdef TEST_NEW_CMD
        frame.renderCommands.SetImmediateExecutor(this, [](void* context, CommandBuffer::Type type, const void* payload){
            auto& device = *static_cast<OpenglGPUDevice*>(context);
            device.ExecuteRenderCommand(*device.multithreadRendererContext.simulationFrame, type, payload);
        });
#else
        frame.renderCommands.SetImmediateExecutor(this, [](void* context, const CommandBuffer::Command& cmd){
            auto& device = *static_cast<OpenglGPUDevice*>(context);
            device.ExecuteRenderCommand(*device.multithreadRendererContext.simulationFrame, cmd);
        });
#endif
#ifdef TEST_NEW_CMD
        frame.resourceCommands.SetImmediateExecutor(this, [](void* context, ResourceCommands::Type type, const void* payload){
            static_cast<OpenglGPUDevice*>(context)->ExecuteResourceCommand(type, payload);
        });
#else
        frame.resourceCommands.SetImmediateExecutor(this, [](void* context, const ResourceCommands::Command& cmd){
            static_cast<OpenglGPUDevice*>(context)->ExecuteResourceCommand(cmd);
        });
#endif
        BeginRenderFrame();
    }
}

void OpenglGPUDevice::Shut(){
    if(IsThreaded()){
        multithreadRendererContext.Shut();
    } else {
        auto& frame = *multithreadRendererContext.simulationFrame;
        FinishRenderFrame(frame);
        frame.Clear();
        _Shut();
    }
}

void OpenglGPUDevice::StartRender(){
    if(IsThreaded()){
        multithreadRendererContext.StartRender();
    } else {
        SyncSingleThreadData();
    }
}

void OpenglGPUDevice::UpdateRender(){
    if(IsThreaded()){
        {
        OD_PROFILE_SCOPE("OpenglGPUDevice::UpdateRender::WaitForRender");
        multithreadRendererContext.WaitForRender();
        }

        {
        OD_PROFILE_SCOPE("OpenglGPUDevice::UpdateRender::SwapRenderFrames");
        multithreadRendererContext.SwapRenderFrames();
        }
        
        {
        OD_PROFILE_SCOPE("OpenglGPUDevice::UpdateRender::SyncSingleThreadData");
        SyncSingleThreadData();
        }
    } else {
        SimpleTimer s([&](float t){ 
            //LogInfo("RunRender: %g", t);
            profilesGpu.push_back({"RunRender", t}); 
        });
        {
        OD_PROFILE_SCOPE("OpenglGPUDevice::UpdateRender::FinishRenderFrame");
        auto& frame = *multithreadRendererContext.simulationFrame;
        ApplyFramebufferResizes(frame);
        frame.DrawImGuiOverlay();
        FinishRenderFrame(frame);
        BeginRenderFrame();
        }
        {
        OD_PROFILE_SCOPE("OpenglGPUDevice::UpdateRender::SimulationFrameClear");
        multithreadRendererContext.simulationFrame->Clear();
        }
        {
        OD_PROFILE_SCOPE("OpenglGPUDevice::UpdateRender::SwapBuffers");
        Platform::SwapBuffers();
        }
    }
}

CommandBuffer* OpenglGPUDevice::GetCommandBuffer(){ 
    return &multithreadRendererContext.simulationFrame->renderCommands; 
}

////////////////////////////////////////////////

/*
GLuint GetVertexLocation(VertexSemantic semantic){
    switch(semantic){
        case VertexSemantic::Position:   return 0;
        case VertexSemantic::Normal:     return 1;
        case VertexSemantic::Tangent:    return 2;

        case VertexSemantic::UV0:        return 3;
        case VertexSemantic::UV1:        return 4;
        case VertexSemantic::UV2:        return 5;
        case VertexSemantic::UV3:        return 6;

        case VertexSemantic::Color0:     return 7;
        case VertexSemantic::Color1:     return 8;

        case VertexSemantic::Weights:    return 9;
        case VertexSemantic::Influences: return 10;

        case VertexSemantic::Custom0:    return 11;
        case VertexSemantic::Custom1:    return 12;
        case VertexSemantic::Custom2:    return 13;
        case VertexSemantic::Custom3:    return 14;
    }

    Assert(false);
    return 0;
}
*/

void ApplyVertexAttribute(GLuint location, VertexFormat format, size_t offset, size_t stride){
    switch(format){
        case VertexFormat::Float:
            glVertexAttribPointer(location, 1, GL_FLOAT, GL_FALSE, stride, (void*)offset);
            break;

        case VertexFormat::Float2:
            glVertexAttribPointer(location, 2, GL_FLOAT, GL_FALSE, stride, (void*)offset);
            break;

        case VertexFormat::Float3:
            glVertexAttribPointer(location, 3, GL_FLOAT, GL_FALSE, stride, (void*)offset);
            break;

        case VertexFormat::Float4:
            glVertexAttribPointer(location, 4, GL_FLOAT, GL_FALSE, stride, (void*)offset);
            break;

        case VertexFormat::Int:
            glVertexAttribPointer(location, 1, GL_INT, GL_FALSE, stride, (void*)offset);
            break;

        case VertexFormat::Int2:
            glVertexAttribPointer(location, 2, GL_INT, GL_FALSE, stride, (void*)offset);
            break;

        case VertexFormat::Int3:
            glVertexAttribPointer(location, 3, GL_INT, GL_FALSE, stride, (void*)offset);
            break;

        case VertexFormat::Int4:
            glVertexAttribIPointer(location, 4, GL_INT, stride, (void*)offset);
            break;

        default:
            Assert(false);
            break;
    }
}


inline void SetColorMask(Vector4 mask){
    glColorMask(mask.r, mask.g, mask.b, mask.a);
    glCheckError();
}   

inline void SetRenderMode(RenderMode mode){
    if(mode == RenderMode::SHADED) glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    if(mode == RenderMode::WIREFRAME) glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
    glCheckError();
}

inline void SetDepthMask(bool value){
    if(value){
        glDepthMask(GL_TRUE);
    } else {
        glDepthMask(GL_FALSE);
    }
    glCheckError();
}

inline void SetDepthTest(DepthTest depthTest){
    switch(depthTest){
      case DepthTest::DISABLE:
        glDisable(GL_DEPTH_TEST);
        break;
      case DepthTest::LESS:
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_LESS);  
        break;
      case DepthTest::LESS_EQUAL:
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_LEQUAL);  
        break;
      case DepthTest::EQUAL:
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_EQUAL);  
        break;
      case DepthTest::GREATER:
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_GREATER);  
        break;
      case DepthTest::GREATER_EQUAL:
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_GEQUAL);  
        break;
      case DepthTest::DIFFERENT:
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_NOTEQUAL);  
        break;
      case DepthTest::ALWAYS:
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_ALWAYS);  
        break;
      case DepthTest::NEVER:
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_NEVER);  
        break;
    }
    glCheckError();
}

inline void SetCullFace(CullFace cullFace){
    switch(cullFace){
      case CullFace::BACK:
        glEnable(GL_CULL_FACE); 
        glCullFace(GL_BACK);
        break;

      case CullFace::FRONT:
        glEnable(GL_CULL_FACE); 
        glCullFace(GL_FRONT);
        break;

      case CullFace::FRONT_AND_BACK:
        glEnable(GL_CULL_FACE); 
        glCullFace(GL_FRONT_AND_BACK);
        break;

      case CullFace::NONE:
        glDisable(GL_CULL_FACE);
        break;
    }
    glCheckError();
}

inline void SetBlend(bool b){
    if(b){
        glEnable(GL_BLEND);
    } else {
        glDisable(GL_BLEND);
    }
    glCheckError();
}

//TODO: Change to table value
inline int BlendModeToGL(BlendMode blendMode){
    if(blendMode == BlendMode::ZERO) return GL_ZERO;
    if(blendMode == BlendMode::ONE) return GL_ONE;
    if(blendMode == BlendMode::SRC_COLOR) return GL_SRC_COLOR;
    if(blendMode == BlendMode::ONE_MINUS_SRC_COLOR) return GL_ONE_MINUS_SRC_COLOR;
    if(blendMode == BlendMode::DST_COLOR) return GL_DST_COLOR;
    if(blendMode == BlendMode::ONE_MINUS_DST_COLOR) return GL_ONE_MINUS_DST_COLOR;
    if(blendMode == BlendMode::SRC_ALPHA) return GL_SRC_ALPHA;
    if(blendMode == BlendMode::ONE_MINUS_SRC_ALPHA) return GL_ONE_MINUS_SRC_ALPHA;
    if(blendMode == BlendMode::DST_ALPHA) return GL_DST_ALPHA;
    if(blendMode == BlendMode::ONE_MINUS_DST_ALPHA) return GL_ONE_MINUS_DST_ALPHA;
    if(blendMode == BlendMode::CONSTANT_COLOR) return GL_CONSTANT_COLOR;
    if(blendMode == BlendMode::ONE_MINUS_CONSTANT_COLOR) return GL_ONE_MINUS_CONSTANT_COLOR;
    if(blendMode == BlendMode::CONSTANT_ALPHA) return GL_CONSTANT_ALPHA;
    if(blendMode == BlendMode::ONE_MINUS_CONSTANT_ALPHA) return GL_ONE_MINUS_CONSTANT_ALPHA;

    glCheckError();
    Assert(false);
    return 0;
}

//TODO: Change to table value
inline int BlendOpToGL(BlendOp op){
    if(op == BlendOp::FUNC_ADD) return GL_FUNC_ADD;
    if(op == BlendOp::FUNC_SUBTRACT) return GL_FUNC_SUBTRACT;
    if(op == BlendOp::FUNC_REVERSE_SUBTRACT) return GL_FUNC_REVERSE_SUBTRACT;
    if(op == BlendOp::MIN) return GL_MIN;
    if(op == BlendOp::MAX) return GL_MAX;

    Assert(false);
    return 0;
}

inline void SetBlendFunc(BlendMode sfactor, BlendMode dfactor){
    glBlendFunc(BlendModeToGL(sfactor), BlendModeToGL(dfactor));
    glCheckError();
}

void OpenglGPUDevice::BeginRenderFrame(){
    renderState = {};
    for(auto& group : renderState.uniformBindingPoints){
        for(auto& binding : group) binding = GL_INVALID_INDEX;
    }
}

void OpenglGPUDevice::RunRender(RenderFrame& frame){
    BeginRenderFrame();
    ApplyFramebufferResizes(frame);
#ifdef TEST_NEW_CMD
    frame.resourceCommands.commands.ForEach([&](ResourceCommands::Type type, const void* payload){
        ExecuteResourceCommand(type, payload);
    });
#else
    for(const auto& cmd : frame.resourceCommands.commands) ExecuteResourceCommand(cmd);
#endif
    ReplayRenderCommands(frame, frame.renderCommands);
    FinishRenderFrame(frame);
}

void OpenglGPUDevice::ReplayRenderCommands(RenderFrame& frame, const CommandBuffer& commands){
#ifdef TEST_NEW_CMD
    commands.commands.ForEach([&](CommandBuffer::Type type, const void* payload){
        ExecuteRenderCommand(frame, type, payload);
    });
#else
    for(const auto& cmd : commands.commands) ExecuteRenderCommand(frame, cmd);
#endif
}

#ifdef TEST_NEW_CMD
void OpenglGPUDevice::ExecuteResourceCommand(ResourceCommands::Type type, const void* payload){
#else
void OpenglGPUDevice::ExecuteResourceCommand(const ResourceCommands::Command& cmd){
    const auto type = cmd.type;
#endif
    switch(type){
    case ResourceCommands::Type::CreateBuffer:{
        const auto& command = OD_GFX_COMMAND_FIELD(ResourceCommands, cmd, createBuffer);
        Assert(bufferPool.IsValid(command.id));
        auto& data = bufferPool.Get(command.id);
        if(!_CreateBuffer(data, command.size, command.usage, command.memory)){
            bufferPool.AddDestroyedId(command.id);
        }
        //bufferPool.gpuToCpuResourceStatesIds.push_back(command.id);
        //bufferPool.gpuToCpuResourceStatesData.push_back({ResourceStatsType::Created});
        break;
    }

    case ResourceCommands::Type::UpdateBuffer:{
        const auto& command = OD_GFX_COMMAND_FIELD(ResourceCommands, cmd, updateBuffer);
        Assert(bufferPool.IsValid(command.id));
        auto& data = bufferPool.Get(command.id);
        _UpdatedBuffer(data, command.data, command.size);
        break;
    }

    case ResourceCommands::Type::CreateTexture2D:{
        const auto& command = OD_GFX_COMMAND_FIELD(ResourceCommands, cmd, createTexture2D);
        Assert(texture2DPool.IsValid(command.id));
        auto& data = texture2DPool.Get(command.id);
        if(!_CreateTexture2D(data, command.info)){
            texture2DPool.AddDestroyedId(command.id);
        }
        break;
    }

    case ResourceCommands::Type::UploadTexture2D:{
        const auto& command = OD_GFX_COMMAND_FIELD(ResourceCommands, cmd, uploadTexture2D);
        Assert(texture2DPool.IsValid(command.id));
        auto& data = texture2DPool.Get(command.id);
        _UploadTexture2D(data, command.data, command.size, command.mipLevel);
        break;
    }

    case ResourceCommands::Type::CreateTexture2DArray:{
        const auto& command = OD_GFX_COMMAND_FIELD(ResourceCommands, cmd, createTexture2DArray);
        Assert(texture2DArrayPool.IsValid(command.id));
        auto& data = texture2DArrayPool.Get(command.id);
        if(!_CreateTexture2DArray(data, command.info)) texture2DArrayPool.AddDestroyedId(command.id);
        break;
    }
    case ResourceCommands::Type::UploadTexture2DArray:{
        const auto& command = OD_GFX_COMMAND_FIELD(ResourceCommands, cmd, uploadTexture2DArray);
        Assert(texture2DArrayPool.IsValid(command.id));
        auto& data = texture2DArrayPool.Get(command.id);
        _UploadTexture2DArray(data, command.data, command.size,
            command.arrayElement, command.mipLevel);
        break;
    }

    case ResourceCommands::Type::CreateCubemap:{
        const auto& command = OD_GFX_COMMAND_FIELD(ResourceCommands, cmd, createCubemap);
        Assert(cubemapPool.IsValid(command.id));
        auto& data = cubemapPool.Get(command.id);
        if(!_CreateCubemap(data, command.info)) cubemapPool.AddDestroyedId(command.id);
        break;
    }
    case ResourceCommands::Type::UploadCubemap:{
        const auto& command = OD_GFX_COMMAND_FIELD(ResourceCommands, cmd, uploadCubemap);
        Assert(cubemapPool.IsValid(command.id));
        _UploadCubemap(cubemapPool.Get(command.id), command.data, command.size, command.mipLevel);
        break;
    }
    case ResourceCommands::Type::UploadCubemapFace:{
        const auto& command = OD_GFX_COMMAND_FIELD(ResourceCommands, cmd, uploadCubemapFace);
        Assert(cubemapPool.IsValid(command.id));
        _UploadCubemapFace(cubemapPool.Get(command.id), command.data,
            command.size, command.face, command.mipLevel);
        break;
    }

    case ResourceCommands::Type::CreatePipeline:{
        const auto& command = OD_GFX_COMMAND_FIELD(ResourceCommands, cmd, createPipeline);
        Assert(pipelinePool.IsValid(command.id));
        auto& data = pipelinePool.Get(command.id);
        if(!_CreatePipeline(data, command.source, command.info)){
            pipelinePool.AddDestroyedId(command.id);
        }
        break;
    }

    case ResourceCommands::Type::CreateBindGroupLayout:{
        const auto& command = OD_GFX_COMMAND_FIELD(ResourceCommands, cmd, createBindGroupLayout);
        Assert(bindGroupLayoutPool.IsValid(command.id));
        BindGroupLayoutData& data = bindGroupLayoutPool.Get(command.id);
        if(!_CreateBindGroupLayout(data, *command.info)){
            bindGroupLayoutPool.AddDestroyedId(command.id);
        }
        break;
    }

    case ResourceCommands::Type::CreateBindGroup:{
        const auto& command = OD_GFX_COMMAND_FIELD(ResourceCommands, cmd, createBindGroup);
        Assert(bindGroupPool.IsValid(command.id));
        auto& data = bindGroupPool.Get(command.id);
        _CreateBindGroup(data, command.info);
        break;
    }

    case ResourceCommands::Type::CreateFrameBindGroup:{
        const auto& command = OD_GFX_COMMAND_FIELD(ResourceCommands, cmd, createFrameBindGroup);
        Assert(bindGroupPool.IsValid(command.id));
        auto& data = bindGroupPool.Get(command.id);
        _CreateBindGroup(data, command.info);
        frameBindGroups.push_back(command.id);
        break;
    }

    case ResourceCommands::Type::CreateFramebuffer:{
        const auto& command = OD_GFX_COMMAND_FIELD(ResourceCommands, cmd, createFramebuffer);
        Assert(framebufferPool.IsValid(command.framebuffer));
        auto& data = framebufferPool.Get(command.framebuffer);
        if(!_CreateFramebuffer(data, command.info)){
            framebufferPool.AddDestroyedId(command.framebuffer);
        }
        break;
    }

    default: Assert(false);
    }
}

#ifdef TEST_NEW_CMD
void OpenglGPUDevice::ExecuteRenderCommand(RenderFrame& frame, CommandBuffer::Type type, const void* payload){
#else
void OpenglGPUDevice::ExecuteRenderCommand(RenderFrame& frame, const CommandBuffer::Command& cmd){
    const auto type = cmd.type;
#endif
    ApplyFramebufferResizes(frame);
    auto& [currentPipeline, currentPipelineInfo, textureUnits, uniformBindingPoints, skipFramebufferPass] = renderState;
    if(skipFramebufferPass){
        if(type == CommandBuffer::Type::EndFramebuffer) skipFramebufferPass = false;
        return;
    }
    switch(type){

    // Bind groups are created by ResourceCommands.
    case CommandBuffer::Type::CreateBindGroup: break;
    case CommandBuffer::Type::Clear:{
        const auto& command = OD_GFX_COMMAND_FIELD(CommandBuffer, cmd, clear);
        GLbitfield mask = 0;

        if(HasFlag(command.flags, ClearFlags::Color)){
            glClearColor(command.clearValue.color.r, command.clearValue.color.g, command.clearValue.color.b, command.clearValue.color.a);
            mask |= GL_COLOR_BUFFER_BIT;
        }

        if(HasFlag(command.flags, ClearFlags::Depth)){
            glClearDepth(command.clearValue.depth);
            mask |= GL_DEPTH_BUFFER_BIT;
        }

        if(HasFlag(command.flags, ClearFlags::Stencil)){
            glClearStencil(static_cast<GLint>(command.clearValue.stencil));
            mask |= GL_STENCIL_BUFFER_BIT;
        }

        if(mask != 0) glClear(mask);

        glCheckError();
        break;
    }

    case CommandBuffer::Type::Viewport:{
        const auto& command = OD_GFX_COMMAND_FIELD(CommandBuffer, cmd, viewport);
        glViewport(command.x, command.y, command.w, command.h);
        glCheckError();
        break;
    }

    case CommandBuffer::Type::Scissor:{
        const auto& command = OD_GFX_COMMAND_FIELD(CommandBuffer, cmd, scissor);
        glScissor(command.x, command.y, command.w, command.h);
        glCheckError();
        break;
    }

    case CommandBuffer::Type::SetPipeline:{
        const auto& command = OD_GFX_COMMAND_FIELD(CommandBuffer, cmd, setPipeline);
        PipelineData& pipeline = pipelinePool.Get(command.id);

        // Restore the complete OpenGL state needed by this logical pipeline.
        // Vulkan binds the pipeline and descriptor sets independently; OpenGL
        // needs the program and VAO made current explicitly.
        glBindVertexArray(globalVAO);

        SetColorMask(pipeline.info.colorMask);
        SetCullFace(pipeline.info.cullFace);
        SetDepthTest(pipeline.info.depthTest);
        SetDepthMask(pipeline.info.depthMask);
        if(pipeline.info.blend){
            SetBlend(true);

            if(pipeline.info.srcBlend != pipeline.info.srcAlphaBlend || pipeline.info.dstBlend != pipeline.info.dstAlphaBlend){
                glBlendFuncSeparate(
                    BlendModeToGL(pipeline.info.srcBlend),
                    BlendModeToGL(pipeline.info.dstBlend),
                    BlendModeToGL(pipeline.info.srcAlphaBlend),
                    BlendModeToGL(pipeline.info.dstAlphaBlend)
                );
                glCheckError();
            } else {
                SetBlendFunc(pipeline.info.srcBlend, pipeline.info.dstBlend);
            }

            glBlendEquation(BlendOpToGL(pipeline.info.opBlend));
        } else {
            SetBlend(false);
        }

        glUseProgram(pipeline.program);
        currentPipeline = command.id;
        currentPipelineInfo = pipeline.info;
        glCheckError();

        GLuint nextUniformBindingPoint = 0;
        GLint nextTextureUnit = 0;
        for(uint32_t groupIndex = 0; groupIndex < pipeline.info.bindGroupLayoutCount; ++groupIndex){
            const BindGroupLayoutInfo& layout = bindGroupLayoutPool.Get(pipeline.info.bindGroupLayouts[groupIndex]).info;
            for(uint32_t entryIndex = 0; entryIndex < layout.entriesCount; ++entryIndex){
                const BindLayoutEntry& entry = layout.entries[entryIndex];
                Assert(entry.binding < MaxBindingsLookUp);
                if(entry.type == BindingType::UniformBuffer){
                    uniformBindingPoints[groupIndex][entry.binding] = nextUniformBindingPoint++;
                } else if(entry.type == BindingType::Texture2D ||
                          entry.type == BindingType::Texture2DArray ||
                          entry.type == BindingType::TextureCube){
                    textureUnits[groupIndex][entry.binding] = nextTextureUnit++;
                }
            }
        }
        GLint maxUniformBindingPoints = 0;
        glGetIntegerv(GL_MAX_UNIFORM_BUFFER_BINDINGS, &maxUniformBindingPoints);
        Assert(nextUniformBindingPoint <= static_cast<GLuint>(maxUniformBindingPoints));

        break;
    }

    case CommandBuffer::Type::SetVertexBuffer:{
        const auto& command = OD_GFX_COMMAND_FIELD(CommandBuffer, cmd, setVertexBuffer);
        Assert(bufferPool.Get(command.buffer).usage == BufferUsage::Vertex);

        glBindVertexArray(globalVAO);

        const uint32_t slot = command.slot;
        GLuint vbo = bufferPool.Get(command.buffer).buffer;
        const MeshLayout& layout = currentPipelineInfo.vertexLayout;
        const VertexBufferLayout& bufferLayout = layout.buffers[slot];

        glBindBuffer(GL_ARRAY_BUFFER, vbo);

        for(uint32_t i = 0; i < layout.attributeCount; ++i){
            const VertexAttribute& attribute = layout.attributes[i];
            if(attribute.bufferSlot != slot) continue;

            GLuint location = VertexSemanticToSlot(attribute.semantic); // GetVertexLocation(attribute.semantic);
            ApplyVertexAttribute(location, attribute.format, attribute.offset, bufferLayout.stride);
            glEnableVertexAttribArray(location);
            glVertexAttribDivisor(location, bufferLayout.inputRate == VertexInputRate::Instance ? 1 : 0);
        }

        glCheckError();
        break;
    }

    case CommandBuffer::Type::SetIndexBuffer:{
        const auto& command = OD_GFX_COMMAND_FIELD(CommandBuffer, cmd, setIndexBuffer);
        Assert(bufferPool.Get(command.buffer).usage == BufferUsage::Index);

        glBindVertexArray(globalVAO);

        GLuint ebo = bufferPool.Get(command.buffer).buffer;
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo);
        break;
    };

    case CommandBuffer::Type::SetBindGroup:{
        const auto& command = OD_GFX_COMMAND_FIELD(CommandBuffer, cmd, setBindGroup);
        //Assert(group < bindGroups.size());

        const BindGroupData& bindGroup = bindGroupPool.Get(command.group);
        const BindGroupLayoutData& bindGroupLayout = bindGroupLayoutPool.Get(bindGroup.layout);
        const PipelineData& pipeline = pipelinePool.Get(currentPipeline);
        Assert(command.slot < 4);

        glUseProgram(pipeline.program);
        glBindVertexArray(globalVAO);

        for(int i = 0; i < bindGroup.entries.size(); i++){
            if(bindGroupLayout.info.entries[i].type == BindingType::UniformBuffer){
                const BindingEntry& binding = bindGroup.entries[i];
                Assert(binding.buffer != InvalidID);

                const BufferData& buffer = bufferPool.Get(binding.buffer);
                Assert(buffer.usage == BufferUsage::Uniform);

                Assert(buffer.buffer != InvalidID);
                Assert(binding.dynamicOffset == false);

                Assert(pipeline.info.bindGroupLayouts[command.slot] == bindGroup.layout);

                GLuint blockIndex = pipeline.groupsLookUp[command.slot].bindingsLookUp[binding.binding].blockIndex;
                if(blockIndex == GL_INVALID_INDEX) continue;
                Assert(blockIndex != GL_INVALID_INDEX);
                //Assert(pipeline.groupsLookUp[command.slot].bindingsLookUp[binding.binding].bufferSize <= buffer.size);

                const GLuint bindingPoint = uniformBindingPoints[command.slot][binding.binding];
                Assert(bindingPoint != GL_INVALID_INDEX);

                glBindBufferRange(
                    GL_UNIFORM_BUFFER,
                    bindingPoint,
                    buffer.buffer,
                    static_cast<GLintptr>(binding.offset),
                    static_cast<GLsizeiptr>(binding.size)
                );
                glCheckError();
                glUniformBlockBinding(pipeline.program, blockIndex, bindingPoint);
                glCheckError();
            }

            if(bindGroupLayout.info.entries[i].type == BindingType::Texture2D){
                const BindingEntry& binding = bindGroup.entries[i];
                const GLint textureUnit = textureUnits[command.slot][binding.binding];

                if(binding.texture != InvalidID){
                    const Texture2DData& tex = texture2DPool.Get(binding.texture);

                    GLuint uniformLoc = pipeline.groupsLookUp[command.slot].bindingsLookUp[binding.binding].uniformLoc;
                    Assert(uniformLoc >= 0);

                    glActiveTexture(GL_TEXTURE0 + textureUnit);
                    glBindTexture(GL_TEXTURE_2D, tex.tex);
                    glUniform1i(uniformLoc, textureUnit); // set it manually
                    glCheckError();

                } else if(binding.framebuffer != InvalidID){
                    const FramebufferData& tex = framebufferPool.Get(binding.framebuffer);

                    GLuint uniformLoc = pipeline.groupsLookUp[command.slot].bindingsLookUp[binding.binding].uniformLoc;
                    Assert(uniformLoc >= 0);

                    glActiveTexture(GL_TEXTURE0 + textureUnit);
                    glBindTexture(GL_TEXTURE_2D, binding.framebufferAttacement < 0 ? tex.depthAttachment : tex.colorAttachments[binding.framebufferAttacement]);
                    glUniform1i(uniformLoc, textureUnit); // set it manually
                    glCheckError();

                } else {
                    Assert(false);
                }
            }

            if(bindGroupLayout.info.entries[i].type == BindingType::Texture2DArray){
                const BindingEntry& binding = bindGroup.entries[i];
                const GLint textureUnit = textureUnits[command.slot][binding.binding];
                if(binding.textureArray != InvalidID){
                    const Texture2DArrayData& tex = texture2DArrayPool.Get(binding.textureArray);
                    GLuint uniformLoc = pipeline.groupsLookUp[command.slot].bindingsLookUp[binding.binding].uniformLoc;
                    Assert(uniformLoc >= 0);
                    glActiveTexture(GL_TEXTURE0 + textureUnit);
                    glBindTexture(GL_TEXTURE_2D_ARRAY, tex.tex);
                    glUniform1i(uniformLoc, textureUnit);
                    glCheckError();
                } else if(binding.framebuffer != InvalidID){
                    const FramebufferData& tex = framebufferPool.Get(binding.framebuffer);

                    GLuint uniformLoc = pipeline.groupsLookUp[command.slot].bindingsLookUp[binding.binding].uniformLoc;
                    Assert(uniformLoc >= 0);

                    glActiveTexture(GL_TEXTURE0 + textureUnit);
                    glBindTexture(GL_TEXTURE_2D_ARRAY, binding.framebufferAttacement < 0 ? tex.depthAttachment : tex.colorAttachments[binding.framebufferAttacement]);
                    glUniform1i(uniformLoc, textureUnit);
                    glCheckError();

                } else {
                    Assert(false);
                }
            }

            if(bindGroupLayout.info.entries[i].type == BindingType::TextureCube){
                const BindingEntry& binding = bindGroup.entries[i];
                const GLint textureUnit = textureUnits[command.slot][binding.binding];
                if(binding.cubemap != InvalidID){
                    const CubemapData& cube = cubemapPool.Get(binding.cubemap);
                    GLuint uniformLoc = pipeline.groupsLookUp[command.slot].bindingsLookUp[binding.binding].uniformLoc;
                    Assert(uniformLoc >= 0);

                    glActiveTexture(GL_TEXTURE0 + textureUnit);
                    glBindTexture(GL_TEXTURE_CUBE_MAP, cube.tex);
                    glUniform1i(uniformLoc, textureUnit);
                } else if(binding.framebuffer != InvalidID){
                    const FramebufferData& tex = framebufferPool.Get(binding.framebuffer);

                    GLuint uniformLoc = pipeline.groupsLookUp[command.slot].bindingsLookUp[binding.binding].uniformLoc;
                    Assert(uniformLoc >= 0);

                    glActiveTexture(GL_TEXTURE0 + textureUnit);
                    glBindTexture(GL_TEXTURE_CUBE_MAP, binding.framebufferAttacement < 0 ? tex.depthAttachment : tex.colorAttachments[binding.framebufferAttacement]);
                    glUniform1i(uniformLoc, textureUnit);
                } else {
                    Assert(false);
                }
            }
        }
        break;
    }

    case CommandBuffer::Type::Draw:{
        const auto& command = OD_GFX_COMMAND_FIELD(CommandBuffer, cmd, draw);
        glDrawArrays(GL_TRIANGLES, 0, command.vertexCount);
        glCheckError();
        break;
    }

    case CommandBuffer::Type::DrawIndexed:{
        const auto& command = OD_GFX_COMMAND_FIELD(CommandBuffer, cmd, drawIndexed);
        glDrawElements(GL_TRIANGLES, command.indexCount, GL_UNSIGNED_INT, nullptr);
        glCheckError();
        break;
    }

    case CommandBuffer::Type::DrawInstanced:{
        const auto& command = OD_GFX_COMMAND_FIELD(CommandBuffer, cmd, drawInstanced);
        glDrawArraysInstanced(GL_TRIANGLES, 0, command.vertexCount, command.count);
        break;
    }

    case CommandBuffer::Type::DrawIndexedInstanced:{
        const auto& command = OD_GFX_COMMAND_FIELD(CommandBuffer, cmd, drawIndexedInstanced);
        glDrawElementsInstanced(GL_TRIANGLES, command.indexCount,  GL_UNSIGNED_INT, 0, command.count);
        break;
    }

    case CommandBuffer::Type::BeginWindowFramebuffer:{
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glCheckError();
        break;
    }

    case CommandBuffer::Type::BeginFramebuffer:{
        const auto& command = OD_GFX_COMMAND_FIELD(CommandBuffer, cmd, beginFramebuffer);
        if(!framebufferPool.IsValid(command.framebuffer)){
            LogWarning("Ignoring BeginFramebuffer for a destroyed framebuffer (id=%u)", command.framebuffer);
            skipFramebufferPass = true;
            break;
        }
        FramebufferData& data = framebufferPool.Get(command.framebuffer);

        Assert(data.framebuffer > 0);
        const bool isArray = data.layout.type == FramebufferAttachmentType::TEXTURE_2D_ARRAY;
        const bool isCube = data.layout.type == FramebufferAttachmentType::CUBEMAP;
        const uint32_t layerCount = isCube ? 6u : isArray ? math::max<uint8_t>(1u, data.layout.layers) : 1u;
        const uint32_t layer = command.layer;
        const uint32_t mip = command.mip;
        if(layer >= layerCount || mip >= data.info.mipLevels){
            LogError("OpenGL framebuffer subresource index out of range: mip=%u, layer=%u", mip, layer);
            skipFramebufferPass = true;
            break;
        }

        glBindFramebuffer(GL_FRAMEBUFFER, data.framebuffer);
        for(uint32_t i = 0; i < data.layout.colorAttachmentsCount; ++i){
            if(isArray)
                glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0 + i, data.colorAttachments[i], mip, layer);
            else
                glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0 + i, isCube ? GL_TEXTURE_CUBE_MAP_POSITIVE_X + layer : GL_TEXTURE_2D, data.colorAttachments[i], mip);
        }
        if(data.depthAttachment != 0){
            const bool hasStencil = data.layout.depthAttachment.format == FramebufferDepthTextureFormat::DEPTH24_STENCIL8 ||
                data.layout.depthAttachment.format == FramebufferDepthTextureFormat::DEPTH32F_STENCIL8;
            const GLenum attachment = hasStencil ? GL_DEPTH_STENCIL_ATTACHMENT : GL_DEPTH_ATTACHMENT;
            if(isArray)
                glFramebufferTextureLayer(GL_FRAMEBUFFER, attachment, data.depthAttachment, mip, layer);
            else
                glFramebufferTexture2D(GL_FRAMEBUFFER, attachment, isCube ? GL_TEXTURE_CUBE_MAP_POSITIVE_X + layer : GL_TEXTURE_2D, data.depthAttachment, mip);
        }

        if(command.clean){
            const ClearValue& clear = command.clearValue;
            GLbitfield mask = 0;

            if(HasFlag(command.clearFlags, ClearFlags::Color)){
                glClearColor(clear.color.x, clear.color.y, clear.color.z, clear.color.w);
                mask |= GL_COLOR_BUFFER_BIT;
            }
            if(HasFlag(command.clearFlags, ClearFlags::Depth)){
                glClearDepth(clear.depth);
                mask |= GL_DEPTH_BUFFER_BIT;
            }
            if(HasFlag(command.clearFlags, ClearFlags::Stencil)){
                glClearStencil(static_cast<GLint>(clear.stencil));
                mask |= GL_STENCIL_BUFFER_BIT;
            }
            if(mask != 0)
                glClear(mask);
        }

        glCheckError();
        break;
    }

    case CommandBuffer::Type::EndFramebuffer:{
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glCheckError();
        break;
    }

    case CommandBuffer::Type::BlitFramebuffer:{
        const auto& command = OD_GFX_COMMAND_FIELD(CommandBuffer, cmd, blitFramebuffer);
        Assert(framebufferPool.IsValid(command.src));
        const auto& src = framebufferPool.Get(command.src);
        const GLuint dst = command.dst == InvalidID ? 0 : [&](){
            Assert(framebufferPool.IsValid(command.dst));
            return framebufferPool.Get(command.dst).framebuffer;
        }();

        glBindFramebuffer(GL_READ_FRAMEBUFFER, src.framebuffer);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, dst);
        if(command.srcPass < 0){
            glBlitFramebuffer(0, 0, src.width, src.height, 0, 0,
                command.dst == InvalidID ? src.width : framebufferPool.Get(command.dst).width,
                command.dst == InvalidID ? src.height : framebufferPool.Get(command.dst).height,
                GL_DEPTH_BUFFER_BIT, GL_NEAREST);
        } else {
            glReadBuffer(GL_COLOR_ATTACHMENT0 + command.srcPass);
            // The default framebuffer does not have GL_COLOR_ATTACHMENT*;
            // its color buffer is selected with GL_BACK.
            glDrawBuffer(command.dst == InvalidID ? GL_BACK : GL_COLOR_ATTACHMENT0 + command.srcPass);
            const uint32_t dstWidth = command.dst == InvalidID ? src.width : framebufferPool.Get(command.dst).width;
            const uint32_t dstHeight = command.dst == InvalidID ? src.height : framebufferPool.Get(command.dst).height;
            glBlitFramebuffer(0, 0, src.width, src.height, 0, 0, dstWidth, dstHeight,
                GL_COLOR_BUFFER_BIT, GL_NEAREST);
        }
        glCheckError();
        break;
    }

    case CommandBuffer::Type::CopyTexture2D:
    case CommandBuffer::Type::CopyCubemap:{
        const bool cube = type == CommandBuffer::Type::CopyCubemap;
        const auto [sourceId, attachment, destinationId] = [&]()
            -> decltype(CommandBuffer::Command::copyTexture2D) {
            if(cube){
                const auto& command = OD_GFX_COMMAND_FIELD(CommandBuffer, cmd, copyCubemap);
                return {command.src, command.attachment, command.dst};
            }
            const auto& command = OD_GFX_COMMAND_FIELD(CommandBuffer, cmd, copyTexture2D);
            return command;
        }();
        Assert(framebufferPool.IsValid(sourceId));
        const auto& source = framebufferPool.Get(sourceId);
        Assert(source.layout.type == (cube ? FramebufferAttachmentType::CUBEMAP : FramebufferAttachmentType::TEXTURE_2D));
        uint32_t destinationWidth = 0, destinationHeight = 0, destinationMipLevels = 0;
        ImageFormat destinationFormat = ImageFormat::R8_UNORM;
        GLuint destinationTexture = 0;
        if(cube){
            const auto& destination = cubemapPool.Get(destinationId);
            destinationWidth = destination.info.width; destinationHeight = destination.info.height;
            destinationMipLevels = GetTextureMipLevels(destinationWidth, destinationHeight, destination.info.mipmap, destination.info.mipLevels);
            destinationFormat = destination.info.format; destinationTexture = destination.tex;
        } else {
            const auto& destination = texture2DPool.Get(destinationId);
            destinationWidth = destination.info.width; destinationHeight = destination.info.height;
            destinationMipLevels = GetTextureMipLevels(destinationWidth, destinationHeight, destination.info.mipmap, destination.info.mipLevels);
            destinationFormat = destination.info.format; destinationTexture = destination.tex;
        }
        Assert(attachment < 0 || static_cast<uint32_t>(attachment) < source.layout.colorAttachmentsCount);
        const uint32_t sourceMipLevels = source.info.mipLevels;
        Assert(source.width == destinationWidth && source.height == destinationHeight);
        Assert(sourceMipLevels == destinationMipLevels);
        ImageFormat sourceFormat = ImageFormat::R8_UNORM;
        if(attachment < 0){
            Assert(source.layout.depthAttachment.format == FramebufferDepthTextureFormat::DEPTH_COMPONENT16);
            sourceFormat = ImageFormat::DEPTH_COMPONENT16;
        } else {
            switch(source.layout.colorAttachments[attachment].format){
                case FramebufferTextureFormat::RGBA8: sourceFormat = ImageFormat::R8G8B8A8_UNORM; break;
                case FramebufferTextureFormat::RGB: sourceFormat = ImageFormat::R8G8B8_UNORM; break;
                case FramebufferTextureFormat::RGB11B10F: sourceFormat = ImageFormat::RGB11B10F; break;
                case FramebufferTextureFormat::RGB16F: sourceFormat = ImageFormat::RGB16F; break;
                case FramebufferTextureFormat::RGBA16F: sourceFormat = ImageFormat::RGBA16F; break;
                case FramebufferTextureFormat::RGB32F: sourceFormat = ImageFormat::RGB32F; break;
                case FramebufferTextureFormat::RGBA32F: sourceFormat = ImageFormat::RGBA32F; break;
                case FramebufferTextureFormat::RED_INTEGER: sourceFormat = ImageFormat::RED_INTEGER; break;
                default: Assert(false); break;
            }
        }
        Assert(sourceFormat == destinationFormat);
        const GLuint sourceTexture = attachment < 0 ? source.depthAttachment : source.colorAttachments[attachment];
        const GLenum target = cube ? GL_TEXTURE_CUBE_MAP : GL_TEXTURE_2D;
        for(uint32_t mip = 0; mip < sourceMipLevels; ++mip){
            const uint32_t width = std::max(1u, source.width >> mip);
            const uint32_t height = std::max(1u, source.height >> mip);
            if(cube){
                for(uint32_t face = 0; face < 6; ++face){
                    glCopyImageSubData(sourceTexture, target, mip, 0, 0, face,
                        destinationTexture, target, mip, 0, 0, face, width, height, 1);
                }
            } else {
                glCopyImageSubData(sourceTexture, target, mip, 0, 0, 0,
                    destinationTexture, target, mip, 0, 0, 0, width, height, 1);
            }
        }
        glCheckError();
        break;
    }

    case CommandBuffer::Type::RenderImGui:{
        const auto& command = OD_GFX_COMMAND_FIELD(CommandBuffer, cmd, renderImGui);
        const uint32_t index = command.snapshotIndex;
        Assert(index < frame.imguiSnapshots.size());

        const auto& snapshot = frame.imguiSnapshots[index];
        if(snapshot.data == nullptr)
            break;

        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glViewport(0, 0, Application::ScreenWidth(), Application::ScreenHeight());
        ImGuiNewFrame();
        ResolveImGuiImages(*static_cast<ImDrawData*>(snapshot.data), frame.imguiImages,
            [&](uint32_t framebuffer, uint32_t attachment) -> void* {
                if(!framebufferPool.IsValid(framebuffer)) return nullptr;
                const auto& data = framebufferPool.Get(framebuffer);
                if(data.layout.type != FramebufferAttachmentType::TEXTURE_2D || data.layout.samples != 1 ||
                   attachment >= data.colorAttachments.size() ||
                   data.layout.colorAttachments[attachment].format == FramebufferTextureFormat::RED_INTEGER) return nullptr;
                return reinterpret_cast<void*>(static_cast<uintptr_t>(data.colorAttachments[attachment]));
            }, [&](uint32_t texture) -> void* {
                if(!texture2DPool.IsValid(texture)) return nullptr;
                const auto& data = texture2DPool.Get(texture);
                if(data.info.format == ImageFormat::RED_INTEGER) return nullptr;
                return reinterpret_cast<void*>(static_cast<uintptr_t>(data.tex));
            });
        ImGui_ImplOpenGL3_RenderDrawData(static_cast<ImDrawData*>(snapshot.data));
        break;
    }

    }
}

void OpenglGPUDevice::FinishRenderFrame(RenderFrame& frame){
    for(auto& request : frame.colorReadbacks){
        if(!framebufferPool.IsValid(request.framebuffer)){
            request.complete({});
            continue;
        }
        const auto& data = framebufferPool.Get(request.framebuffer);
        if(request.attachment >= data.colorAttachments.size()){
            request.complete({ColorReadbackResult::InvalidAttachment});
        } else if(data.layout.type != FramebufferAttachmentType::TEXTURE_2D ||
                  data.layout.colorAttachments[request.attachment].format == FramebufferTextureFormat::RED_INTEGER){
            request.complete({ColorReadbackResult::Unsupported});
        } else {
            request.complete(ReadOpenGLColorTexture(data.colorAttachments[request.attachment], data.width, data.height));
        }
    }

    for(auto id : frameBindGroups){
        bindGroupPool.AddDestroyedId(id);
    }
    frameBindGroups.clear();

#ifdef TEST_NEW_CMD
    frame.resourcePostCommands.commands.ForEach([&](ResourceCommands::Type type, const void* payload){
        ExecuteDestroyCommand(type, payload);
    });
#else
    for(const auto& cmd : frame.resourcePostCommands.commands) ExecuteDestroyCommand(cmd);
#endif
}

#ifdef TEST_NEW_CMD
void OpenglGPUDevice::ExecuteDestroyCommand(ResourceCommands::Type type, const void* payload){
#else
void OpenglGPUDevice::ExecuteDestroyCommand(const ResourceCommands::Command& cmd){
    const auto type = cmd.type;
#endif
    switch(type){
    case ResourceCommands::Type::DestroyBuffer:{
        const auto& command = OD_GFX_COMMAND_FIELD(ResourceCommands, cmd, destroyBuffer);
        if(!bufferPool.IsValid(command.id)){
            LogError("DestroyBuffer: Invalid id!");
            break;
        }

        Assert(bufferPool.IsValid(command.id));
        auto& data = bufferPool.Get(command.id);
        _DestroyBuffer(data);
        bufferPool.AddDestroyedId(command.id);
        break;
    }

    case ResourceCommands::Type::DestroyTexture2D:{
        const auto& command = OD_GFX_COMMAND_FIELD(ResourceCommands, cmd, destroyTexture2D);
        Assert(texture2DPool.IsValid(command.id));
        auto& data = texture2DPool.Get(command.id);
        _DestroyTexture2D(data);
        texture2DPool.AddDestroyedId(command.id);
        break;
    }

    case ResourceCommands::Type::DestroyTexture2DArray:{
        const auto& command = OD_GFX_COMMAND_FIELD(ResourceCommands, cmd, destroyTexture2DArray);
        Assert(texture2DArrayPool.IsValid(command.id));
        _DestroyTexture2DArray(texture2DArrayPool.Get(command.id));
        texture2DArrayPool.AddDestroyedId(command.id);
        break;
    }

    case ResourceCommands::Type::DestroyCubemap:{
        const auto& command = OD_GFX_COMMAND_FIELD(ResourceCommands, cmd, destroyCubemap);
        Assert(cubemapPool.IsValid(command.id));
        _DestroyCubemap(cubemapPool.Get(command.id));
        cubemapPool.AddDestroyedId(command.id);
        break;
    }

    case ResourceCommands::Type::DestroyPipeline:{
        const auto& command = OD_GFX_COMMAND_FIELD(ResourceCommands, cmd, destroyPipeline);
        Assert(pipelinePool.IsValid(command.id));
        auto& data = pipelinePool.Get(command.id);
        _DestroyPipeline(data);
        pipelinePool.AddDestroyedId(command.id);
        break;
    }

    case ResourceCommands::Type::DestroyBindGroupLayout:{
        const auto& command = OD_GFX_COMMAND_FIELD(ResourceCommands, cmd, destroyBindGroupLayout);
        Assert(bindGroupLayoutPool.IsValid(command.id));
        BindGroupLayoutData& data = bindGroupLayoutPool.Get(command.id);
        _DestroyBindGroupLayout(data);
        bindGroupLayoutPool.AddDestroyedId(command.id);
        break;
    }

    case ResourceCommands::Type::DestroyFramebuffer:{
        const auto& command = OD_GFX_COMMAND_FIELD(ResourceCommands, cmd, destroyFramebuffer);
        Assert(framebufferPool.IsValid(command.id));
        auto& data = framebufferPool.Get(command.id);
        _DestroyFramebuffer(data);
        framebufferPool.AddDestroyedId(command.id);
        break;
    }

    default: Assert(false);
    }
}

void OpenglGPUDevice::SyncSingleThreadData(){
    bufferPool.SyncSingleThreadData();
    pipelinePool.SyncSingleThreadData();
    bindGroupPool.SyncSingleThreadData();
    cubemapPool.SyncSingleThreadData();
    texture2DArrayPool.SyncSingleThreadData();

    profilesCpu.clear();
    for(auto& i :profilesGpu) profilesCpu.push_back(i);
    profilesCpu.push_back({"Multithread Running", multithreadRendererContext.runningProfileTime});
    profilesGpu.clear();
}

///////////////////////////////////

Pipeline OpenglGPUDevice::CreatePipeline(const char* source, PipelineInfo info){
    #ifdef DONT_DEFERRED_RESOURCE_CREATION

    PipelineData data;
    if(!_CreatePipeline(data, source, info)) return InvalidID;
    auto id = pipelinePool.AllocId();
    pipelinePool.CpuPushResource(id, data);
    return id;

    #else

    auto id = pipelinePool.AllocId();
    multithreadRendererContext.simulationFrame->resourceCommands.CreatePipeline(id, source, info);
    return id;

    #endif
}

void OpenglGPUDevice::DestroyPipeline(Pipeline id){
    multithreadRendererContext.simulationFrame->resourcePostCommands.DestroyPipeline(id);
}

Buffer OpenglGPUDevice::CreateBuffer(size_t size, BufferUsage usage, BufferMemory memory){
    #ifdef DONT_DEFERRED_RESOURCE_CREATION

    BufferData data;
    if(!_CreateBuffer(data, size, usage, memory)) return InvalidID;
    auto id = bufferPool.AllocId();
    bufferPool.CpuPushResource(id, data);
    return id;

    #else

    auto id = bufferPool.AllocId();
    multithreadRendererContext.simulationFrame->resourceCommands.CreateBuffer(id, size, usage, memory);
    return id;

    #endif
}

void OpenglGPUDevice::UpdateBufferImpl(Buffer buffer, const void* data, size_t size){
    multithreadRendererContext.simulationFrame->resourceCommands.UpdatedBuffer(buffer, data, size);
}

void OpenglGPUDevice::DestroyBuffer(Buffer id){
    multithreadRendererContext.simulationFrame->resourcePostCommands.DestroyBuffer(id);
}

Texture2D OpenglGPUDevice::CreateTexture2D(Texture2DInfo& info){
    #ifdef DONT_DEFERRED_RESOURCE_CREATION

    Texture2DData data;
    if(!_CreateTexture2D(data, info)) return InvalidID;
    auto id = texture2DPool.AllocId();
    texture2DPool.CpuPushResource(id, data);
    return id;

    #else

    auto id = texture2DPool.AllocId();
    multithreadRendererContext.simulationFrame->resourceCommands.CreateTexture2D(id, info);
    return id;

    #endif
}

void OpenglGPUDevice::UploadTexture2DImpl(Texture2D texture, const void* data, size_t size, int mipLevel){
    multithreadRendererContext.simulationFrame->resourceCommands.UploadTexture2D(texture, data, size, mipLevel);
}

void OpenglGPUDevice::DestroyTexture2D(Texture2D tex){
    multithreadRendererContext.simulationFrame->resourcePostCommands.DestroyTexture2D(tex);
}

Texture2DArray OpenglGPUDevice::CreateTexture2DArray(Texture2DArrayInfo& info){
#ifdef DONT_DEFERRED_RESOURCE_CREATION
    Texture2DArrayData data{};
    if(!_CreateTexture2DArray(data, info)) return InvalidID;
    auto id = texture2DArrayPool.AllocId();
    texture2DArrayPool.CpuPushResource(id, data);
    return id;
#else
    auto id = texture2DArrayPool.AllocId();
    multithreadRendererContext.simulationFrame->resourceCommands.CreateTexture2DArray(id, info);
    return id;
#endif
}

void OpenglGPUDevice::UploadTexture2DArrayImpl(Texture2DArray texture, const void* data, size_t size, int arrayElement, int mipLevel){
    multithreadRendererContext.simulationFrame->resourceCommands.UploadTexture2DArray(texture, data, size, arrayElement, mipLevel);
}

void OpenglGPUDevice::DestroyTexture2DArray(Texture2DArray tex){
    multithreadRendererContext.simulationFrame->resourcePostCommands.DestroyTexture2DArray(tex);
}

Cubemap OpenglGPUDevice::CreateCubemap(CubemapInfo& info){
    #ifdef DONT_DEFERRED_RESOURCE_CREATION

    CubemapData data{};
    if(!_CreateCubemap(data, info)) return InvalidID;
    auto id = cubemapPool.AllocId();
    cubemapPool.CpuPushResource(id, data);
    return id;

    #else

    auto id = cubemapPool.AllocId();
    multithreadRendererContext.simulationFrame->resourceCommands.CreateCubemap(id, info);
    return id;

    #endif
}

void OpenglGPUDevice::UploadCubemapImpl(Cubemap cubemap, const void* data, size_t size, int mipLevel){
    multithreadRendererContext.simulationFrame->resourceCommands.UploadCubemap(cubemap, data, size, mipLevel);
}

void OpenglGPUDevice::UploadCubemapImpl(Cubemap cubemap, const void* data, size_t size, CubemapFace face, int mipLevel){
    multithreadRendererContext.simulationFrame->resourceCommands.UploadCubemap(cubemap, data, size, face, mipLevel);
}

void OpenglGPUDevice::DestroyCubemap(Cubemap cubemap){
    multithreadRendererContext.simulationFrame->resourcePostCommands.DestroyCubemap(cubemap);
}

BindGroupLayout OpenglGPUDevice::CreateBindGroupLayout(BindGroupLayoutInfo& info){
    #ifdef DONT_DEFERRED_RESOURCE_CREATION

    BindGroupLayoutData data;
    if(!_CreateBindGroupLayout(data, info)) return InvalidID;
    auto id = bindGroupLayoutPool.AllocId();
    bindGroupLayoutPool.CpuPushResource(id, data);
    return id;

    #else

    auto id = bindGroupLayoutPool.AllocId();
    multithreadRendererContext.simulationFrame->resourceCommands.CreateBindGroupLayout(id, info);
    return id;

    #endif
}

void OpenglGPUDevice::DestroyBindGroupLayout(BindGroupLayout layout){
    multithreadRendererContext.simulationFrame->resourcePostCommands.DestroyBindGroupLayout(layout);
}

BindGroup OpenglGPUDevice::CreateBindGroup(BindGroupInfo& info){
    auto& frame = *multithreadRendererContext.simulationFrame;
    bool usesFramebuffer = false;
    for(uint32_t i = 0; i < info.entriesCount; ++i){
        const auto framebuffer = info.entries[i].framebuffer;
        if(framebuffer != InvalidID){
            frame.renderCommands.TrackFramebufferUse(framebuffer);
            persistentFramebufferBindings.insert(framebuffer);
            usesFramebuffer = true;
        }
    }
    if(usesFramebuffer){
        if(!IsThreaded()) ApplyFramebufferResizes(frame);
    }
    auto id = bindGroupPool.AllocId();
    multithreadRendererContext.simulationFrame->resourceCommands.CreateBindGroup(id, info);
    return id;
}

BindGroup OpenglGPUDevice::CreateFrameBindGroup(BindGroupInfo& info){
    auto& frame = *multithreadRendererContext.simulationFrame;
    frame.TrackFramebufferBindings(info);
    auto id = bindGroupPool.AllocId();
    multithreadRendererContext.simulationFrame->resourceCommands.CreateFrameBindGroup(id, info);
    return id;
}

Framebuffer OpenglGPUDevice::CreateFramebuffer(FrameBufferCreateInfo& info){
    if(!IsValidFramebufferCreateInfo(info)) return InvalidID;
    auto id = framebufferPool.AllocId();
    if(IsThreaded()){
        // A queued creation executes after the resize batch.
        multithreadRendererContext.simulationFrame->renderCommands.TrackFramebufferUse(id);
    }
    multithreadRendererContext.simulationFrame->resourceCommands.CreateFramebuffer(id, info);
    return id;
}

bool OpenglGPUDevice::ResizeFramebuffer(Framebuffer framebuffer, const FrameBufferCreateInfo& info){
    auto& frame = *multithreadRendererContext.simulationFrame;
    if(framebuffer == InvalidID || !IsValidFramebufferCreateInfo(info) ||
        frame.renderCommands.HasOpenFramebufferPass() || frame.renderCommands.HasFramebufferUse(framebuffer) ||
        persistentFramebufferBindings.find(framebuffer) != persistentFramebufferBindings.end()) return false;

    frame.framebufferResizes.insert_or_assign(framebuffer, info);
    return true;
}

void OpenglGPUDevice::DestroyFramebuffer(Framebuffer framebuffer){
    auto& frame = *multithreadRendererContext.simulationFrame;
    if(!frame.renderCommands.HasFramebufferUse(framebuffer)) frame.framebufferResizes.erase(framebuffer);
    persistentFramebufferBindings.erase(framebuffer);
    frame.resourcePostCommands.DestroyFramebuffer(framebuffer);
}

void OpenglGPUDevice::ApplyFramebufferResizes(RenderFrame& frame){
    if(frame.framebufferResizes.empty()) return;

    // OpenGL can retain deleted storage while a previous draw is still executing.
    glFinish();
    CommandBuffer initialization;

    for(const auto& [id, info] : frame.framebufferResizes){
        if(!framebufferPool.IsValid(id)) continue;
        _DestroyFramebuffer(framebufferPool.Get(id));
    }
    for(const auto& [id, info] : frame.framebufferResizes){
        if(!framebufferPool.IsValid(id)) continue;
        auto& data = framebufferPool.Get(id);
        data = {};
        if(!_CreateFramebuffer(data, info)){
            framebufferPool.AddDestroyedId(id);
            continue;
        }
        frame.renderCommands.TrackFramebufferUse(id);
        RecordFramebufferInitialization(initialization, id, info.layout, info.mipLevels);
    }
    frame.framebufferResizes.clear();
    ReplayRenderCommands(frame, initialization);
}

ResourceStats OpenglGPUDevice::GetBufferStats(Buffer id){
    return bufferPool.GetStatus(id);// .resourceStatus[id];
}

std::vector<Device::Profile> OpenglGPUDevice::GetProfiles(){
    return profilesCpu;
}

#pragma endregion
}
}

#undef OD_GFX_COMMAND_FIELD
