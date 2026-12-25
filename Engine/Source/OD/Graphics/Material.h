#pragma once
#include "OD/Core/Resource.h"
#include "OD/Core/ResourceManager.h"
#include "OD/Graphics/Shader.h"
#include "OD/Graphics/Texture.h"
#include "OD/Platform/OpenGL/GL.h"
#include "OD/Gfx/Gfx.h"

#define MaterialBindTest

namespace sol{ class state; }

namespace OD{

//class Shader;
//class Texture2D;
class Texture2DArray;
class Cubemap;
class UniformBuffer;
class Framebuffer;

struct OD_API MaterialMap{
    enum class OD_API_IMPORT Type{
        None = 0, Int, Float, Vector2, Vector3, Vector4, Matrix4, Texture, TextureArray, Cubemap, Framebuffer, FloatList, Vector4List, Matrix4List, Buffer
    };

    Type type;

    //Dont call destructor if has inside the union
    Ref<Texture2D> texture = nullptr;
    Ref<Texture2DArray> textureArray = nullptr;
    Ref<Cubemap> cubemap = nullptr;
    Ref<UniformBuffer> buffer = nullptr;

    Ref<Framebuffer> framebuffer = nullptr;
    int framebufferAttachment;

    struct Vec{
        Vector4 vector;
        bool vectorIsColor;
    };

    union{
        /*struct{
            Vector4 vector;
            bool vectorIsColor;
        };*/
        Vec vec;

        Matrix4 matrix;

        /*Ref<Texture2D> texture;
        Ref<Texture2DArray> textureArray;
        Ref<Cubemap> cubemap;*/

        int uniformBufferBind;
        
        /*struct{
            Framebuffer* framebuffer;
            int framebufferAttachment;
        };*/
        
        int valueInt;

        struct{
            float valueFloat;
            float valueFloatMin;
            float valueFloatMax;
        };

        struct{
            void* list;
            int listCount ;
        };
    };

    bool hasBufferData = false;
    size_t bufferPos = 0;
    size_t bufferSize = 0;
    size_t bufferArrayStride = 0;
    
    MaterialMap() = default;
    MaterialMap(const MaterialMap&) = default;
    MaterialMap& operator=(const MaterialMap&) = default;
    ~MaterialMap() = default;

    /* This is super bug, is bug allRef<Texture2D> texture..., i dont remenber why i do this but is bug
    MaterialMap(){ memset(this, 0, sizeof(MaterialMap)); }
    MaterialMap(const MaterialMap& other){ memcpy(this, &other, sizeof(MaterialMap)); }
    MaterialMap& operator=(const MaterialMap& other){ memcpy(this, &other, sizeof(MaterialMap)); return *this; }
    */
    //~MaterialMap(){
        /*if(type == MaterialMap::Type::Vector2) vector.~Vector4();
        if(type == MaterialMap::Type::Vector3) vector.~Vector4();
        if(type == MaterialMap::Type::Vector4) vector.~Vector4();
        if(type == MaterialMap::Type::Matrix4) matrix.~Matrix4();
        if(type == MaterialMap::Type::Texture) texture.~Ref<Texture2D>();
        if(type == MaterialMap::Type::TextureArray) textureArray.~Ref<Texture2DArray>();
        if(type == MaterialMap::Type::Framebuffer) framebuffer->~Framebuffer();
        if(type == MaterialMap::Type::Cubemap) cubemap.~Ref<Cubemap>();*/
    //};

    template<class Archive> void save(Archive& ar) const;
    template<class Archive> void load(Archive& ar);

private:
    void OnLoad(std::string& texPath);
};

class OD_API Material: public Resource{
    friend class Graphics;
    friend class OpenGLGraphicsDevice;
    friend class WebGPUGraphicsDevice;
public:
    Material();
    Material(const std::string& label);
    Material(const Material& other);
    Material(Ref<Shader> s, bool enableInstancing = false);
    ~Material();
    
    //Material& operator=(const Material& other) = default;

    Ref<Shader> GetShader();
    const MaterialMap* FindProperty(const std::string& name) const{
        const auto it = maps.find(name);
        return it == maps.end() ? nullptr : &it->second;
    }
    void SetShader(Ref<Shader> s);

    inline uint32_t MaterialId(){ return id; }

    bool IsBlend();
    bool EnableInstancingValid();
    bool EnableInstancing();
    bool SupportInstancing();

    void SetInt(const char* name, int value);
    void SetFloat(const char* name, float value);
    void SetFloat(const char* name, float* value, int count);
    void SetVector2(const char* name, Vector2 value);
    void SetVector3(const char* name, Vector3 value);
    void SetVector4(const char* name, Vector4 value);
    void SetVector4(const char* name, Vector4* value, int count);
    void SetMatrix4(const char* name, Matrix4 value);
    void SetMatrix4(const char* name, Matrix4* value, int count);
    void SetTexture(const char* name, Ref<Texture2D> tex);
    void SetTexture(const char* name, Ref<Texture2DArray> tex);
    void SetTexture(const char* name, Ref<Framebuffer> tex, int attachment);
    void SetCubemap(const char* name, Ref<Cubemap> tex);
    void SetUniformBuffer(const char* name, Ref<UniformBuffer> buffer, int bind);

    void SetColor3(const char* name, Vector3 value);
    void SetColor4(const char* name, Vector4 value);

    static void SetGlobalInt(const char* name, int value);
    static void SetGlobalFloat(const char* name, float value);
    static void SetGlobalFloat(const char* name, float* value, int count);
    static void SetGlobalVector2(const char* name, Vector2 value);
    static void SetGlobalVector3(const char* name, Vector3 value);
    static void SetGlobalVector4(const char* name, Vector4 value);
    static void SetGlobalVector4(const char* name, Vector4* value, int count);
    static void SetGlobalMatrix4(const char* name, Matrix4 value);
    static void SetGlobalMatrix4(const char* name, Matrix4* value, int count);
    static void SetGlobalTexture(const char* name, Ref<Texture2D> tex);
    static void SetGlobalTexture(const char* name, Ref<Framebuffer> tex, int attachment);
    static void ClearGlobalTexture(const char* name);
    static void SetGlobalCubemap(const char* name, Ref<Cubemap> tex);
    static void SetGlobalUniformBuffer(const char* name, Ref<UniformBuffer> buffer, int bind);

    void DisableKeyword(const std::string& keyword);
    void EnableKeyword(const std::string& keyword);
    void SetPass(int i);
    int GetPass();
    int PassCount();

    //INFO: This function dont check if the current material is null or not, and return the tags of the first pass only
    const std::vector<std::string>& TagsString();
    //INFO: This function dont check if the current material is null or not, and return the tags of the first pass only
    const std::vector<uint32_t>& TagsHash();

    inline int MainPass(){ return mainPass; }
    inline int DepthPass(){ return depthPass; }

    void CleanData();
    //void UpdateDatas();

    //static void SubmitGraphicDatas(Material& material);
    static void CleanGlobalUniformsData();

    void Save(const std::string& path);

    void OnGui() override;

    bool LoadFromFile(const std::string& path) override;
    bool LoadFromPackage(const std::string& path, Package& package) override;
    std::vector<std::string> GetFileAssociations() override;
    
    //static Ref<Material> CreateFromFile(std::string const &path);

    static void CreateLuaBind(sol::state& lua);

    //friend class cereal::access;
    template<class Archive> void save(Archive& ar) const;
    template<class Archive> void load(Archive& ar);

    inline void SetEnableInstancing(bool enable){
        enableInstancing = enable;
    }

    Ref<SubShader> FindDrawShader(int pass, const char* keywordOverride, Shader::DrawType type);

    inline const Shader::SubShaderTarget& CurrentShader(int pass = -1) const{
        return currentShader[pass < 0 ? currentPass : pass];
    }

private:
    int mainPass = -1;
    int depthPass = -1;

    bool enableInstancing = false;
    int currentTextureSlot = 0;
    int currentBufferSlot = 0;

    std::set<std::string> enabledKeywords{}; //TODO: Make this per pass

    Ref<Shader> shader = nullptr;
    std::vector<std::string> properties{};
    std::unordered_map<std::string, MaterialMap> maps{};
    static std::unordered_map<std::string, MaterialMap> globalMaps;

    int currentPass = 0;
    std::vector<Shader::SubShaderTarget> currentShader;

    uint32_t id = 0;

    Gfx::Buffer materialBuffer = Gfx::InvalidID;
    Gfx::BindGroup materialBindGroup = Gfx::InvalidID;
    Gfx::ShaderBindingInfo materialBindGroupInfo;
    void* materialBufferData = nullptr;
    size_t materialBufferSize;

#ifdef MaterialBindTest
    struct MaterialBufferPoolEntry{
        Gfx::Buffer buffer = Gfx::InvalidID;
        size_t capacity = 0;
    };

    std::vector<MaterialBufferPoolEntry> materialBufferPool;
    std::vector<MaterialBufferPoolEntry> retiredMaterialBuffers;
    uint32_t materialBufferPoolIndex = 0;
    uint64_t materialBufferPoolFrame = UINT64_MAX;
#endif

    Ref<Texture2D> keepAlive = nullptr;

    bool isDirty = true;
    bool isDirtyUniformData = true; //INFO: This is new, and was not test so much, so this can bug something else
    
    bool isComplete = false;
    MaterialDataGL;

    void SetFloat(const char* name, float value, float min, float max);
    

    void UpdateMaps();
    //static void ApplyUniformTo(Material& material, SubShader& shader, std::unordered_map<std::string, MaterialMap>& maps);

    std::string GetKey(const std::set<std::string>& keyworlds);
    std::set<std::string> GetEnabledKeywords();
    void UpdateCurrentShader();
};

////////////////////////////////////////

template<class Archive>
void MaterialMap::save(Archive& ar) const{
    ArchiveDumpNVP(ar, type);
    if(type == MaterialMap::Type::Int){
        ArchiveDumpNVP(ar, valueInt);
    }
    if(type == MaterialMap::Type::Float){
        ArchiveDumpNVP(ar, valueFloat);
        ArchiveDumpNVP(ar, valueFloatMin);
        ArchiveDumpNVP(ar, valueFloatMax);
    }
    if(type == MaterialMap::Type::Vector2){
        ArchiveDumpNVP(ar, vec.vector);
        ArchiveDumpNVP(ar, vec.vectorIsColor);
    }
    if(type == MaterialMap::Type::Vector3){
        ArchiveDumpNVP(ar, vec.vector);
        ArchiveDumpNVP(ar, vec.vectorIsColor);
    }
    if(type == MaterialMap::Type::Vector4){
        ArchiveDumpNVP(ar, vec.vector);
        ArchiveDumpNVP(ar, vec.vectorIsColor);
    }
    if(type == MaterialMap::Type::Texture){
        std::string texPath = texture == nullptr ? "" : texture->Path();
        ArchiveDumpNVP(ar, texPath);
    }
}

template<class Archive>
void MaterialMap::load(Archive& ar){
    ArchiveDumpNVP(ar, type);
    if(type == MaterialMap::Type::Int){
        ArchiveDumpNVP(ar, valueInt);
    }
    if(type == MaterialMap::Type::Float){
        ArchiveDumpNVP(ar, valueFloat);
        ArchiveDumpNVP(ar, valueFloatMin);
        ArchiveDumpNVP(ar, valueFloatMax);
    }
    if(type == MaterialMap::Type::Vector2){
        ArchiveDumpNVP(ar, vec.vector);
        ArchiveDumpNVP(ar, vec.vectorIsColor);
    }
    if(type == MaterialMap::Type::Vector3){
        ArchiveDumpNVP(ar, vec.vector);
        ArchiveDumpNVP(ar, vec.vectorIsColor);
    }
    if(type == MaterialMap::Type::Vector4){
        ArchiveDumpNVP(ar, vec.vector);
        ArchiveDumpNVP(ar, vec.vectorIsColor);
    }
    if(type == MaterialMap::Type::Texture){
        std::string texPath = texture == nullptr ? "" : texture->Path();
        ArchiveDumpNVP(ar, texPath);
        OnLoad(texPath);
    }
}

template<class Archive>
void Material::save(Archive& ar) const{
    std::string shaderPath = shader == nullptr ? "" : shader->Path();
    /*ar(
        CEREAL_NVP(enableInstancing),
        CEREAL_NVP(shaderPath),
        CEREAL_NVP(maps)
    );*/
    ArchiveDumpNVP(ar, enableInstancing);
    ArchiveDumpNVP(ar, shaderPath);
    ArchiveDumpNVP(ar, maps);

    ArchiveDumpNVP(ar, currentPass);
}

template<class Archive>
void Material::load(Archive& ar){
    std::string shaderPath;
    /*ar(
        CEREAL_NVP(enableInstancing),
        CEREAL_NVP(shaderPath),
        CEREAL_NVP(maps)
    );*/

    ArchiveDumpNVP(ar, enableInstancing);
    ArchiveDumpNVP(ar, shaderPath);
    ArchiveDumpNVP(ar, maps);

    ArchiveDumpNVP(ar, currentPass);

    if(shaderPath.empty() == false){
        SetShader(ResourceManager::Get().LoadByPath<Shader>(shaderPath));
    }
}

}
