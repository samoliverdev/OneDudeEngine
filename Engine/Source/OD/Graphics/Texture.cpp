#include "OD/pch.h"
#include "Texture.h"
#include "OD/Core/Lua.h"
#include "OD/Core/ImGui.h"
#include "OD/Core/Package.h"
#include "Graphics.h"
#include "GraphicsDevice.h"
#ifdef OPENGL_SUPPORT
#include "OD/Platform/OpenGL/OpenGLGraphicsDevice.h"
#endif
#include "OD/Serialization/SerializationExtra.h"
#include <stb/stb_image.h>
#include <stb/stb_image_write.h>

namespace OD{

extern GraphicsDevice* graphicsDevice;
extern Gfx::Device* gfxDevice;

Gfx::ImageFormat GetImageFormat(TextureFormat f){
    switch(f){
        case TextureFormat::RED8: return Gfx::ImageFormat::R8_UNORM;
        case TextureFormat::RED32F: return Gfx::ImageFormat::R32F;
        case TextureFormat::RGB: return Gfx::ImageFormat::R8G8B8_UNORM;
        case TextureFormat::RGB8: return Gfx::ImageFormat::R8G8B8_UNORM;
        case TextureFormat::RGBA: return Gfx::ImageFormat::R8G8B8A8_UNORM;
        case TextureFormat::RGBA8: return Gfx::ImageFormat::R8G8B8A8_UNORM;
        case TextureFormat::RGBA32F: return Gfx::ImageFormat::RGBA32F;

        case TextureFormat::None:
        case TextureFormat::RED16:
        case TextureFormat::RGB16:
        case TextureFormat::RGBA16:
        case TextureFormat::RED16F:
        case TextureFormat::RGB16F:
        case TextureFormat::RGBA16F:
        case TextureFormat::RGB32F:
            break;
    }

    Assert(false);
    return Gfx::ImageFormat::R8G8B8A8_SRGB;
}

size_t GetFormatSize(TextureFormat f){
    switch(f){
        case TextureFormat::RED8: return sizeof(uint8_t);
        case TextureFormat::RED32F: return sizeof(float);
        case TextureFormat::RGB: return sizeof(uint8_t)*3;
        case TextureFormat::RGB8: return sizeof(uint8_t)*3;
        case TextureFormat::RGBA: return sizeof(uint8_t)*4;
        case TextureFormat::RGBA8: return sizeof(uint8_t)*4;
        case TextureFormat::RGBA32F: return sizeof(float)*4;

        case TextureFormat::None:
        case TextureFormat::RED16:
        case TextureFormat::RGB16:
        case TextureFormat::RGBA16:
        case TextureFormat::RED16F:
        case TextureFormat::RGB16F:
        case TextureFormat::RGBA16F:
        case TextureFormat::RGB32F:
            break;
    }

    Assert(false);
    return 0;
}

Ref<Texture2D> Texture2D::CreateFromFile(const std::string& filePath, Texture2DSetting settings){
    Ref<Texture2D> tex = CreateRef<Texture2D>();
    tex->SetLoadSettings(settings);
    if(tex->LoadFromFile(filePath) == false){
        return nullptr;
    }

    return tex;
}

Ref<Texture2D> Texture2D::CreateFromFileMemory(void* data, size_t size, Texture2DSetting settings, const std::string& label){
    Ref<Texture2D> tex = CreateRef<Texture2D>();
    tex->SetLoadSettings(settings);
    if(tex->LoadFromFileMemory(data, size, label) == false){
        return nullptr;
    }
    return tex;
}

Ref<Texture2D> Texture2D::CreateFromRaw(void* data, int width, int height, TextureDataType dataType, Texture2DSetting settings, const std::string& label){
    Ref<Texture2D> tex = CreateRef<Texture2D>();
    tex->SetLoadSettings(settings);
    tex->settings = settings;
    tex->width = width;
    tex->height = height;

    #ifdef TestNewGPU_API
    //Assert(false);
    
    Gfx::Texture2DInfo info = {};
    info.width = width;
    info.height = height;
    info.format = GetImageFormat(settings.textureFormat);
    if(info.format == Gfx::ImageFormat::R32F) info.mipmap = settings.mipmap;
    tex->tex = gfxDevice->CreateTexture2D(info);
    if(tex->tex == Gfx::InvalidID) return nullptr;
    gfxDevice->UploadTexture2D(tex->tex, data, height * width * GetFormatSize(settings.textureFormat));
    tex->vramUsage = static_cast<size_t>(width) * height * GetFormatSize(settings.textureFormat);
    Graphics::TrackMemoryUsage(GraphicsMemoryCategory::Texture, 0, tex->vramUsage);

    #else
    if(graphicsDevice->Texture2DCreate(*tex, data, width, height, dataType) == false){
        graphicsDevice->Texture2DDestroy(*tex);
        return nullptr;
    }
    #endif
    

    tex->path = "#" + label;
    return tex;
}

Ref<Texture2D> Texture2D::CreateFromPackage(const char* path, Package& package, Texture2DSetting settings){
    Ref<Texture2D> out = CreateRef<Texture2D>();
    out->SetLoadSettings(settings);
    if(out->LoadFromPackage(path, package)){
        return out;
    }
    return out;

    void* data = nullptr;
    size_t size;
    if(package.ReadFileData(path, data, size) == false){
        package.FreeFileData(data);
        return nullptr;
    }
    
    Ref<Texture2D> tex = CreateRef<Texture2D>();
    
    std::string inpath(path);
    if(inpath.empty() == false && inpath[0] != '#') LoadArchive(package, inpath + ".meta", settings, "settings");

    tex->SetLoadSettings(settings);
    #ifdef TestNewGPU_API
    Assert(false);
    #else
    if(tex->LoadFromFileMemory(data, size) == false){ //if(graphicsDevice->Texture2DCreate(*tex, data, size) == false){
        package.FreeFileData(data);
        return nullptr;
    }
    #endif

    package.FreeFileData(data);
    return tex;
}

void Texture2D::SetLoadSettings(Texture2DSetting inloadSettings){ 
    loadSettings = inloadSettings; 
}

bool Texture2D::LoadFromFileMemory(void* indata, size_t insize, const std::string& label){
    settings = loadSettings;
    //rif(inpath.empty() == false && inpath[0] != '#') LoadOrCreateArchive(path + ".meta", settings, "settings");

    stbi_set_flip_vertically_on_load(1);

    int width;
    int height;
    int nrChannels;
    unsigned char* data = stbi_load_from_memory((const stbi_uc*)indata, insize, &width, &height, &nrChannels, 0);

    if(!data){
        LogError("Cannot load file image %s\nSTB Reason: %s\n", path.c_str(), stbi_failure_reason());
        stbi_image_free(data);
        return false;
    }

    bool alpha = false;
    if(nrChannels > 3) alpha = true;

    if(alpha){
        settings.textureFormat = TextureFormat::RGBA;
        //Assert(size % (sizeof(unsigned char)*4) == 0);
    } else {
        settings.textureFormat = TextureFormat::RGB;
        //Assert(size % (sizeof(unsigned char)*3) == 0);
    }

    #ifdef TestNewGPU_API
    Assert(false);
    #else
    if(graphicsDevice->Texture2DCreate(*this, data, width, height, TextureDataType::UnsignedByte) == false){
        graphicsDevice->Texture2DDestroy(*this);
        stbi_image_free(data);
        return false;
    }
    #endif

    path = "#"+label;
    stbi_image_free(data);
    return true;
}

bool Texture2D::LoadFromFile(const std::string& inpath){
    /*settings = loadSettings;

    if(inpath.empty() == false && inpath[0] != '#') LoadOrCreateArchive(inpath + ".meta", settings, "settings");

    stbi_set_flip_vertically_on_load(1);

    int width;
    int height;
    int nrChannels;
    unsigned char* data = stbi_load(inpath.c_str(), &width, &height, &nrChannels, 0);

    if(!data){
        LogError("Cannot load file image %s\nSTB Reason: %s\n", inpath.c_str(), stbi_failure_reason());
        stbi_image_free(data);
        return false;
    }

    bool alpha = false;
    if(nrChannels > 3) alpha = true;

    if(alpha){
        settings.textureFormat = TextureFormat::RGBA;
    } else {
        settings.textureFormat = TextureFormat::RGB;
    }

    if(graphicsDevice->Texture2DCreate(*this, data, width, height, TextureDataType::UnsignedByte) == false){
        graphicsDevice->Texture2DDestroy(*this);
        stbi_image_free(data);
        return false;
    }

    path = inpath;
    stbi_image_free(data);
    return true;*/

    
    namespace fs = std::filesystem;
    
    if(fs::exists(inpath) == false) return false;
    if(inpath.empty()) return false;

    fs::path p(inpath);
    std::string ext = p.extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);

    //Lambda for user-friendly image formats
    auto LoadFromImageFile = [&](const std::string& path){
        settings = loadSettings;

        // Only image formats use .meta
        if(path[0] != '#') LoadOrCreateArchive(path + ".meta", settings, "settings");

        stbi_set_flip_vertically_on_load(1);

        int width = 0;
        int height = 0;
        int nrChannels = 0;

        unsigned char* data = stbi_load(path.c_str(), &width, &height, &nrChannels, 0);

        if(!data){
            LogError("Cannot load file image %s\nSTB Reason: %s\n", path.c_str(), stbi_failure_reason());
            return false;
        }

        //settings.textureFormat = (nrChannels > 3) ? TextureFormat::RGBA : TextureFormat::RGB;
        if(nrChannels == 4){
            settings.textureFormat = TextureFormat::RGBA;
        } else if(nrChannels == 3){
            settings.textureFormat = TextureFormat::RGB;
        } else if(nrChannels == 1){
            settings.textureFormat = TextureFormat::RED8;
        } else {
            Assert(false && "Not supported yet!!!");
        }

        #ifdef TestNewGPU_API
        //Assert(false);

        if(tex != Gfx::InvalidID) gfxDevice->DestroyTexture2D(tex);

        Gfx::Texture2DInfo info = {};
        info.width = width;
        info.height = height;
        info.format = GetImageFormat(settings.textureFormat);
        tex = gfxDevice->CreateTexture2D(info);

        if(tex == Gfx::InvalidID){
            stbi_image_free(data);
            return false;
        }

        gfxDevice->UploadTexture2D(tex, data, height * width * GetFormatSize(settings.textureFormat));
        this->width = width;
        this->height = height;
        const size_t oldVramUsage = vramUsage;
        vramUsage = static_cast<size_t>(width) * height * GetFormatSize(settings.textureFormat);
        Graphics::TrackMemoryUsage(GraphicsMemoryCategory::Texture, oldVramUsage, vramUsage);
        stbi_image_free(data);

        #else
        bool success = graphicsDevice->Texture2DCreate(
            *this,
            data,
            width,
            height,
            TextureDataType::UnsignedByte
        );
        
        stbi_image_free(data);

        if(!success){
            graphicsDevice->Texture2DDestroy(*this);
            return false;
        }
        #endif

        this->path = path;
        return true;
    };

    auto LoadFromBinaryFile = [&](const std::string& path){
        std::ifstream is(path, std::ios::binary);
        if(!is.is_open()) return false;

        cereal::PortableBinaryInputArchive archive{is};

        int width = 0;
        int height = 0;
        int nrChannels = 0;
        size_t size = 0;

        archive(settings);
        archive(width);
        archive(height);
        archive(nrChannels);
        archive(size);

        std::vector<uint8_t> data(size);
        archive(cereal::binary_data(data.data(), size));

        //settings.textureFormat = (nrChannels > 3) ? TextureFormat::RGBA : TextureFormat::RGB;
        if(nrChannels == 4){
            settings.textureFormat = TextureFormat::RGBA;
        } else if(nrChannels == 3){
            settings.textureFormat = TextureFormat::RGB;
        } else if(nrChannels == 1){
            settings.textureFormat = TextureFormat::RED8;
        } else {
            Assert(false && "Not supported yet!!!");
        }

        #ifdef TestNewGPU_API
        Assert(false);
        #else
        bool success = graphicsDevice->Texture2DCreate(
            *this,
            data.data(),
            width,
            height,
            TextureDataType::UnsignedByte
        );

        if(!success){
            graphicsDevice->Texture2DDestroy(*this);
            return false;
        }
        #endif

        this->path = path;
        return true;
    };

    if(ext == ".texturebin"){
        return LoadFromBinaryFile(inpath);
    }

    return LoadFromImageFile(inpath);
}

bool Texture2D::LoadFromPackage(const std::string& path, Package& package){
    void* data = nullptr;
    size_t size;
    if(package.ReadFileData(path.c_str(), data, size) == false){
        package.FreeFileData(data);
        return false;
    }

    namespace fs = std::filesystem;
    fs::path p(path);
    std::string ext = p.extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);

    auto LoadFromBinaryFile = [&](){
        MemoryInputStream mem((char*)data, size);
        cereal::PortableBinaryInputArchive archive{mem};

        int width = 0;
        int height = 0;
        int nrChannels = 0;
        size_t size = 0;

        archive(settings);
        archive(width);
        archive(height);
        archive(nrChannels);
        archive(size);

        std::vector<uint8_t> data(size);
        archive(cereal::binary_data(data.data(), size));

        //settings.textureFormat = (nrChannels > 3) ? TextureFormat::RGBA : TextureFormat::RGB;
        if(nrChannels == 4){
            settings.textureFormat = TextureFormat::RGBA;
        } else if(nrChannels == 3){
            settings.textureFormat = TextureFormat::RGB;
        } else if(nrChannels == 1){
            settings.textureFormat = TextureFormat::RED8;
        } else {
            Assert(false && "Not supported yet!!!");
        }

        #ifdef TestNewGPU_API
        Assert(false);
        #else
        bool success = graphicsDevice->Texture2DCreate(
            *this,
            data.data(),
            width,
            height,
            TextureDataType::UnsignedByte
        );

        if(!success){
            graphicsDevice->Texture2DDestroy(*this);
            return false;
        }
        #endif

        this->path = path;
        return true;
    };

    if(ext == ".texturebin"){
        return LoadFromBinaryFile();
    }

    std::string inpath(path);
    if(inpath.empty() == false && inpath[0] != '#'){
        LoadArchive(package, inpath + ".meta", loadSettings, "settings");
    }

    //SetLoadSettings(settings);
    if(LoadFromFileMemory(data, size) == false){
        package.FreeFileData(data);
        return false;
    }

    package.FreeFileData(data);
    return true;
}

std::vector<std::string> Texture2D::GetFileAssociations(){ 
    return std::vector<std::string>{
        ".jpg",
        ".png",
        ".texturebin"
    }; 
}

Ref<Texture2D> Texture2D::LoadDefautlTexture2D(){
    return ResourceManager::Get().LoadByPath<Texture2D>("Engine/Textures/White.jpg");
}

Ref<Texture2D> Texture2D::CreateBrdfLUTTexture2D(){
    #ifdef TestNewGPU_API
    Ref<Texture2D> cached;
    Assert(gfxDevice != nullptr);

    constexpr uint32_t brdfSize = 512;
    struct BrdfUniform{
        float noBug = 0.0f;
        float padding[3] = {};
    };

    cached = CreateRef<Texture2D>();
    cached->width = brdfSize;
    cached->height = brdfSize;
    cached->settings.filter = TextureFilter::Linear;
    cached->settings.wrap = TextureWrapping::ClampToEdge;
    cached->settings.mipmap = false;
    cached->settings.textureFormat = TextureFormat::RGBA16F;

    Gfx::Texture2DInfo textureInfo{};
    textureInfo.width = brdfSize;
    textureInfo.height = brdfSize;
    textureInfo.format = Gfx::ImageFormat::RGBA16F;
    textureInfo.filter = Gfx::TextureFilter::Linear;
    textureInfo.wrapping = Gfx::TextureWrapping::ClampToEdge;
    textureInfo.mipmap = false;
    textureInfo.mipLevels = 1;
    cached->tex = gfxDevice->CreateTexture2D(textureInfo);
    if(cached->tex == Gfx::InvalidID){
        cached.reset();
        return nullptr;
    }

    Gfx::FrameBufferCreateInfo framebufferInfo{};
    framebufferInfo.width = brdfSize;
    framebufferInfo.height = brdfSize;
    framebufferInfo.layout.colorAttachments[0].format = Gfx::FramebufferTextureFormat::RGBA16F;
    framebufferInfo.layout.colorAttachmentsCount = 1;
    framebufferInfo.layout.depthAttachment.format = Gfx::FramebufferDepthTextureFormat::DEPTH_COMPONENT16;
    auto framebuffer = gfxDevice->CreateFramebuffer(framebufferInfo);

    const float quadVertices[] = {
        -1, -1, 0, 0, 0,  1, -1, 0, 1, 0,  1, 1, 0, 1, 1,
         1,  1, 0, 1, 1, -1,  1, 0, 0, 1, -1, -1, 0, 0, 0
    };
    auto quad = gfxDevice->CreateBuffer(sizeof(quadVertices), Gfx::BufferUsage::Vertex, Gfx::BufferMemory::GPUOnly);
    gfxDevice->UpdatedBuffer(quad, quadVertices, sizeof(quadVertices));

    auto uniforms = gfxDevice->CreateBuffer(sizeof(BrdfUniform), Gfx::BufferUsage::Uniform, Gfx::BufferMemory::GPUOnly);
    BrdfUniform uniformData{};
    gfxDevice->UpdatedBuffer(uniforms, &uniformData, sizeof(uniformData));

    Gfx::BindGroupLayoutInfo bindGroupLayoutInfo{};
    bindGroupLayoutInfo.entries[0] = {0, Gfx::BindingType::UniformBuffer, sizeof(BrdfUniform), false};
    bindGroupLayoutInfo.entriesCount = 1;
    auto bindGroupLayout = gfxDevice->CreateBindGroupLayout(bindGroupLayoutInfo);

    Gfx::BindGroupInfo bindGroupInfo{};
    bindGroupInfo.layout = bindGroupLayout;
    Gfx::BindingEntry bindGroupEntries[1];
    bindGroupEntries[0].binding = 0;
    bindGroupEntries[0].buffer = uniforms;
    bindGroupEntries[0].size = sizeof(BrdfUniform);
    bindGroupEntries[0].dynamicOffset = false;
    //bindGroupInfo.entries[0] = {0, uniforms, 0, sizeof(BrdfUniform), false};
    bindGroupInfo.entriesCount = 1;
    bindGroupInfo.entries = bindGroupEntries;
    auto bindGroup = gfxDevice->CreateBindGroup(bindGroupInfo);

    ShaderSourceData shaderSource;
    if(!ShaderLoadFile("Engine/Shaders/brdf.glsl", shaderSource)){
        cached.reset();
        return nullptr;
    }
    const std::string source = "#define Pass_0\n" + shaderSource.baseSource;

    Gfx::FrameBufferLayout pipelineFramebufferLayout = framebufferInfo.layout;
    Gfx::PipelineInfo pipelineInfo{};
    pipelineInfo.vertexLayout.attributes[0] = {Gfx::VertexSemantic::Position, Gfx::VertexFormat::Float3, 0, 0};
    pipelineInfo.vertexLayout.attributes[1] = {Gfx::VertexSemantic::UV0, Gfx::VertexFormat::Float2, 0, sizeof(float) * 3};
    pipelineInfo.vertexLayout.attributeCount = 2;
    pipelineInfo.vertexLayout.buffers[0] = {sizeof(float) * 5, Gfx::VertexInputRate::Vertex};
    pipelineInfo.vertexLayout.bufferCount = 1;
    pipelineInfo.bindGroupLayouts[0] = bindGroupLayout;
    pipelineInfo.bindGroupLayoutCount = 1;
    pipelineInfo.framebufferLayout = pipelineFramebufferLayout;
    auto pipeline = gfxDevice->CreatePipeline(source.c_str(), pipelineInfo);

    auto* commands = gfxDevice->GetCommandBuffer();
    commands->BeginFramebuffer(
        framebuffer, 0, 0, true,
        Gfx::ClearFlags::Color | Gfx::ClearFlags::Depth,
        {{0, 0, 0, 1}});
    commands->Viewport(0, 0, brdfSize, brdfSize);
    commands->SetPipeline(pipeline);
    commands->SetBindGroup(0, bindGroup);
    commands->SetVertexBuffer(0, quad);
    commands->Draw(6);
    commands->EndFramebuffer();
    commands->CopyTexture(framebuffer, 0, cached->tex);

    cached->path = "#BrdfLUT";
    return cached;
    #else
    return graphicsDevice->Texture2DCreateBrdfLUTTexture2D();
    #endif
    
    Assert(false && "Not Work for now");
    return nullptr;
    
    /*Assert(Graphics::HasBegin() == false);

    // pbr: setup framebuffer
    // ----------------------
    unsigned int captureFBO;
    unsigned int captureRBO;
    glGenFramebuffers(1, &captureFBO);
    glGenRenderbuffers(1, &captureRBO);
    glCheckError();

    glBindFramebuffer(GL_FRAMEBUFFER, captureFBO);
    glBindRenderbuffer(GL_RENDERBUFFER, captureRBO);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, 512, 512);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, captureRBO);
    glCheckError();
    
    // pbr: generate a 2D LUT from the BRDF equations used.
    // ----------------------------------------------------
    unsigned int brdfLUTTexture;
    glGenTextures(1, &brdfLUTTexture);
    glCheckError();

    // pre-allocate enough memory for the LUT texture.
    glBindTexture(GL_TEXTURE_2D, brdfLUTTexture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RG16F, 512, 512, 0, GL_RG, GL_FLOAT, 0);
    // be sure to set wrapping mode to GL_CLAMP_TO_EDGE
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glCheckError();

    // then re-configure capture framebuffer object and render screen-space quad with BRDF shader.
    glBindFramebuffer(GL_FRAMEBUFFER, captureFBO);
    glBindRenderbuffer(GL_RENDERBUFFER, captureRBO);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, 512, 512);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, brdfLUTTexture, 0);
    glCheckError();

    
    Ref<SubShader> brdfShader = AssetManager::Get().LoadAsset<SubShader>("Engine/Shaders/brdf.glsl");// Shader::CreateFromFile("Engine/Shaders/brdf.glsl");
    SubShader::Bind(*brdfShader);

    glViewport(0, 0, 512, 512);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glCheckError();

    unsigned int quadVAO = 0;
    unsigned int quadVBO = 0;
    renderQuad(quadVAO, quadVBO);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glCheckError();

    Ref<Texture2D> out = CreateRef<Texture2D>();
    out->id = brdfLUTTexture;
    out->width = 512;
    out->height = 512;
    return out;
    */
}

Texture2D::Texture2D(){
    //LogInfo("OnCreation");
}

Texture2D::~Texture2D(){
    //LogInfo("OnDestroy: %s", path.c_str());
    #ifdef TestNewGPU_API
    //Assert(false);
    Assert(gfxDevice != nullptr);
    Graphics::TrackMemoryUsage(GraphicsMemoryCategory::Texture, vramUsage, 0);
    if(tex != Gfx::InvalidID) gfxDevice->DestroyTexture2D(tex);
    #else
    Assert(graphicsDevice != nullptr);
    graphicsDevice->Texture2DDestroy(*this);
    #endif
}

bool Texture2D::IsValid(){
    #ifdef TestNewGPU_API
    //Assert(false);
    return tex != Gfx::InvalidID;
    #else
    Assert(graphicsDevice != nullptr);
    return graphicsDevice->Texture2DIsValid(*this);
    #endif
}

unsigned int Texture2D::Width(){ 
    return width; 
}

unsigned int Texture2D::Height(){ 
    return height; 
}

void* Texture2D::RenderId(){
    #ifdef TestNewGPU_API
    Assert(false);
    return nullptr;
    #else
    return graphicsDevice->Texture2DRenderId(*this);
    #endif
}

void Texture2D::OnGui(){
    bool save = false;

    //ImGui::Text("--------Texture2D--------");
    //ImGui::Text("Path: %s", path().c_str());

    ImVec2 viewportPanelSize = ImGui::GetContentRegionAvail();

    if(width > 0 && height > 0 && viewportPanelSize.x > 0){
#ifdef TestNewGPU_API
        auto* preview = gfxDevice != nullptr && tex != Gfx::InvalidID ? gfxDevice->ImGuiTexture2D(tex) : nullptr;
#else
        auto* preview = RenderId();
#endif
        if(preview != nullptr){
            const float aspect = static_cast<float>(height) / width;
            ImGui::Image(preview, ImVec2(viewportPanelSize.x, viewportPanelSize.x * aspect), ImVec2(0, 1), ImVec2(1, 0));
        }
    }

    ImGui::Spacing();

    const char* optionsString[] = {"Nearest", "Linear"};
    const char* curOptionString = optionsString[(int)settings.filter];

    auto formatName = std::string(magic_enum::enum_name(settings.textureFormat));
    ImGui::Text("Format: %s", formatName.c_str());

    if(ImGui::DrawEnumCombo<TextureFilter>("filter", &settings.filter)){
        save = true;
    }

    if(ImGui::DrawEnumCombo<TextureWrapping>("wrap", &settings.wrap)){
        save = true;
    }

    /*if(ImGui::BeginCombo("filter", curOptionString)){
        for(int i = 0; i < 2; i++){
            bool isSelected = curOptionString == optionsString[i];
            if(ImGui::Selectable(optionsString[i], isSelected)){
                curOptionString = optionsString[i];
                settings.filter = (TextureFilter)i;
                save = true;
            }
            if(isSelected) ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }*/

    if(ImGui::Checkbox("mipmap", &settings.mipmap)){
        save = true;
    }

    //if(ImGui::DrawEnumCombo<TextureFormat>("textureFormat", &settings.textureFormat)){
    //    save = true;
    //}

    ImGui::Spacing();

    ImGui::Text("Path: %s", Path().c_str());
    ImGui::Text("Width: %d Height: %d", width, height);

    if(save){
        Reload();
        //Save();
    }
}

void Texture2D::Reload(){
    if(path == "Memory"){
        LogError("Can Not Reload Texture2d From Memory");
        return;
    }

    SaveArchive(path + ".meta", settings, "settings");
    LoadFromFile(path);
}

bool Texture2D::Save(const std::string& outPath, SaveType type){
    if(type == Resource::SaveType::SettingOnly){
        std::ofstream os(path + ".meta");
        if(os.is_open() == false) return false;
        
        cereal::JSONOutputArchive archive{os};
        archive(CEREAL_NVP(settings));
    }

    if(type == Resource::SaveType::FinalBinary){
        std::ofstream os(outPath, std::ios::binary);
        if(os.is_open() == false) return false;

        stbi_set_flip_vertically_on_load(1);
        int width = 0;
        int height = 0;
        int nrChannels = 0;
        unsigned char* data = stbi_load(path.c_str(), &width, &height, &nrChannels, 0);
        if(!data){
            LogError("Cannot load file image %s\nSTB Reason: %s\n", path.c_str(), stbi_failure_reason());
            return false;
        }

        size_t size =
        static_cast<size_t>(width) *
        static_cast<size_t>(height) *
        static_cast<size_t>(nrChannels);

        cereal::PortableBinaryOutputArchive archive{os};
        archive(settings);
        archive(width);
        archive(height);
        archive(nrChannels);
        archive(size);
        archive(cereal::binary_data(data, size));

        stbi_image_free(data);
        os.close();
        return static_cast<bool>(os);
    }

    return false;

    /*if(path.empty() == false && path != "Memory"){
        std::ofstream os(path + ".meta");
        cereal::JSONOutputArchive archive{os};
        archive(CEREAL_NVP(settings));
    }*/

    //Destroy(*this);
    //Reload();
}

bool Texture2D::UpdateRegion(int x,int y,int w,int h,const void* data,TextureDataType type){
    if(!data||x<0||y<0||w<=0||h<=0||uint64_t(x)+w>width||uint64_t(y)+h>height) return false;
#ifdef TestNewGPU_API
    return false;
#else
#ifdef OPENGL_SUPPORT
    if(auto* device=dynamic_cast<OpenGLGraphicsDevice*>(graphicsDevice))
        return device->Texture2DUpdateRegion(*this,x,y,w,h,data,type);
#endif
    return false;
#endif
}

bool Texture2D::GetPixelData(std::vector<uint8_t>& outData){
    #ifdef TestNewGPU_API
    Assert(false);
    return false;
    #else
    Assert(graphicsDevice != nullptr);
    return graphicsDevice->Texture2DGetPixelData(*this, outData);
    #endif
}

void Texture2D::SaveTo(cereal::BinaryOutputArchive& ar){
    Assert(settings.textureFormat == TextureFormat::RGBA || settings.textureFormat == TextureFormat::RGB);
    ar(settings);

    int w = Width();
    int h = Height();
    ar(w);
    ar(h);

    /*std::vector<uint8_t> pixelData;
    GetPixelData(pixelData);
    ar(pixelData);*/
    
    std::vector<uint8_t> pixelData;
    GetPixelData(pixelData);

    std::vector<uint8_t> pngData;

    if(settings.textureFormat == TextureFormat::RGBA){
        int a = stbi_write_png_to_func(
            [](void* ctx, void* data, int size) {
                auto* out = static_cast<std::vector<uint8_t>*>(ctx);
                uint8_t* bytes = (uint8_t*)data;
                out->insert(out->end(), bytes, bytes + size);
            },
            &pngData,
            w, h, 4,
            pixelData.data(),
            0
        );
        Assert(a > 0);
    }

    if(settings.textureFormat == TextureFormat::RGB){
        int a = stbi_write_jpg_to_func(
            [](void* ctx, void* data, int size) {
                auto* out = static_cast<std::vector<uint8_t>*>(ctx);
                uint8_t* bytes = (uint8_t*)data;
                out->insert(out->end(), bytes, bytes + size);
            },
            &pngData,
            w, h, 3,
            pixelData.data(),
            0
        );
        Assert(a > 0);
    }

    int pngSize = pngData.size();
    ar(pngSize);
    ar(cereal::binary_data(pngData.data(), pngSize));
}

void Texture2D::LoadFrom(cereal::BinaryInputArchive& ar){
    ar(settings);
    Assert(settings.textureFormat == TextureFormat::RGBA || settings.textureFormat == TextureFormat::RGB);

    int w, h;
    ar(w);
    ar(h);

    /*std::vector<uint8_t> pixelData;
    ar(pixelData);
    if(graphicsDevice->Texture2DCreate(*this, pixelData.data(), 0, w, h, TextureDataType::UnsignedByte) == false){
        Assert(false);
        graphicsDevice->Texture2DDestroy(*this);
    }*/

    int pngSize;
    ar(pngSize);

    std::vector<uint8_t> pngData(pngSize);
    ar(cereal::binary_data(pngData.data(), pngSize));

    int ow, oh, nch;
    unsigned char* decoded = stbi_load_from_memory(
        pngData.data(), pngSize,
        &ow, &oh, &nch, settings.textureFormat == TextureFormat::RGBA ? 4 : 3
    );
    if(settings.textureFormat == TextureFormat::RGBA){
        Assert(nch == 4);
    } else {
        Assert(nch == 3);
    }

    if(!decoded){
        Assert(false);
        //throw std::runtime_error("Failed to decode PNG in Model::LoadTo");
    }

    #ifdef TestNewGPU_API
    Assert(false);
    #else
    if(graphicsDevice->Texture2DCreate(*this, decoded, w, h, TextureDataType::UnsignedByte) == false){
        Assert(false);
        graphicsDevice->Texture2DDestroy(*this);
    }
    #endif

    stbi_image_free(decoded);
}

void Texture2D::CreateLuaBind(sol::state& lua){
    lua.new_usertype<Texture2DSetting>(
        sol::base_classes, sol::bases<Resource>(),
        "Texture2DSetting",
        sol::call_constructor,
        sol::constructors<void()>(),
        "filter", &Texture2DSetting::filter,
        "wrap", &Texture2DSetting::filter,
        "mipmap", &Texture2DSetting::filter,
        "textureFormat", &Texture2DSetting::filter
    );

    lua.new_usertype<Texture2D>(
        "Texture2D",
        sol::call_constructor, Texture2D::CreateFromFile,
        "New", Texture2D::CreateFromFile,
        "CreateFromFile", Texture2D::CreateFromFile,
        "CreateFromFileMemory", Texture2D::CreateFromFileMemory,
        "CreateFromPackage", Texture2D::CreateFromPackage,
        "LoadDefautlTexture2D", Texture2D::LoadDefautlTexture2D,
        "CreateBrdfLUTTexture2D", Texture2D::CreateBrdfLUTTexture2D,
        //"Destroy", Texture2D::Destroy,
        //"Bind", Texture2D::Bind,
        "IsValid", &Texture2D::IsValid,
        "Width", &Texture2D::Width,
        "Height", &Texture2D::Height,
        "RenderId", &Texture2D::RenderId
    );
}

Texture2DArray::Texture2DArray(const std::vector<std::string>& filePaths){
    #ifdef TestNewGPU_API
    Assert(false);
    #else
    graphicsDevice->Texture2DArrayCreate(*this, filePaths);
    #endif
}

Texture2DArray::~Texture2DArray(){
    #ifdef TestNewGPU_API
    Assert(false);
    #else
    graphicsDevice->Texture2DArrayDestroy(*this);
    #endif
}

void Texture2DArray::OnGui(){

}

}
