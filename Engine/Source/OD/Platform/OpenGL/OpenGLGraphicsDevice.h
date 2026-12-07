#pragma once
#ifdef OPENGL_SUPPORT
#include "OD/Graphics/Graphics.h"
#include "OD/Graphics/GraphicsDevice.h"
#include "OD/Graphics/Material.h"

namespace OD{

class OpenGLGraphicsDevice: public GraphicsDevice{
public:
    static constexpr const char* Name = "OpenGL";
    const char* GetName() const override { return Name; }

    OpenGLGraphicsDevice();

    virtual void LoadContext(void* data) override;

    virtual GraphicsStats& GetStats() override;
    virtual GPUMemoryStats& GetMemoryStats() override;
    virtual GraphicsDebug& GetGraphicsDebug() override;
    virtual GraphicsDeviceInfo GetInfo() override;

    virtual void Begin() override;
    virtual void End() override;
    virtual bool HasBegin() override;

    virtual void SetCamera(Camera& camera) override;
    virtual Camera GetCamera() override;

    virtual void BeginRenderToScreen(Vector4 clearColor) override;
    virtual void EndRenderToScreen() override;

    virtual void Clean(float r, float g, float b, float a) override;
    virtual void CleanColorOnly(float r, float g, float b, float a) override;
    virtual void CleanDepthOnly() override;
    virtual void SetViewport(unsigned int x, unsigned int y, unsigned int w, unsigned int h) override;
    virtual void GetViewport(unsigned int*x, unsigned int* y, unsigned int* w, unsigned int* h) override;

    virtual void EnableScissor() override;
    virtual void DisableScissor() override;
    virtual void Scissor(unsigned int x, unsigned int y, int w, int h) override;

    virtual void DrawMesh(Mesh& mesh, Material& shader, Matrix4 modelMatrix, PerDrawData* perDrawData) override;
    bool SupportsGpuDrivenRendering() const override;
    bool CanDrawGpuDrivenMesh(Mesh& mesh) override;
    Ref<SubShader> ResolveIndirectShader(Material& material, int pass, const char* lightingMode, Shader::DrawType type) override;
    Ref<ComputeShader> CreateGpuDrivenCullShader() override;
    void ClearOccluderDepth(Framebuffer& depthSource) override;
    Ref<GpuDepthPyramid> BuildGpuDepthPyramid(Framebuffer& depthSource, const Ref<GpuDepthPyramid>& previous) override;
    void DispatchGpuDrivenCull(
        ComputeShader& shader, ComputeBuffer& instances, ComputeBuffer& candidates,
        ComputeBuffer& commands, ComputeBuffer& visibleIndices, const Frustum& frustum, uint32_t candidateCount,
        const GpuDepthPyramid* occlusion = nullptr
    ) override;
    void DrawGpuDriven(ComputeBuffer& instances, ComputeBuffer& visibleIndices, ComputeBuffer& commands, const std::vector<IndirectMeshDraw>& draws, ComputeBuffer* bonePalettes) override;
    void CopyUniformToStorage(UniformBuffer& source, ComputeBuffer& dest, size_t destOffset, size_t bytes) override;
    virtual void DrawMeshSkinned(Mesh& mesh, Material& shader, Matrix4 model, Matrix4* animMatrix, int count, PerDrawData* perDrawData) override;
    virtual void DrawMeshSkinned(Mesh& mesh, Material& shader, Matrix4 model, UniformBuffer* data, int count, PerDrawData* perDrawData) override;
    virtual void DrawMeshInstancing(Mesh& mesh, Material& shader, Matrix4* animMatrixs, int count) override;
    virtual void DrawMeshInstancing(Mesh& mesh, Material& shader, Matrix4x3* animMatrixs, int count) override;
    virtual void DrawMeshInstancing(Mesh& mesh, Material& shader, InstancingBuffer& buffer, int count) override;
    virtual void DrawModel(Model& model, Matrix4 modelMatrix) override;

    virtual void AddDrawLineCommand(Vector3 start, Vector3 end) override;
    virtual void DrawLinesComamnd(Vector3 color, int lineWidth) override;

    virtual void DrawLine(Vector3 start, Vector3 end, Vector3 color, int lineWidth) override;
    virtual void DrawLine(Matrix4 model, Vector3 start, Vector3 end, Vector3 color, int lineWidth) override;
    virtual void DrawWireCube(Matrix4 modelMatrix, Vector3 color, int lineWidth, bool overlay) override;

    virtual void DrawFullScreenQuad(Material& mat, Matrix4 modelMatrix) override;

    virtual void DrawText(Font& f, Material& s, std::string text, Matrix4 model, bool alignWithTop, const TextParams& params) override;

    virtual void DrawQuadPostProcessing(Framebuffer* src, Framebuffer* dst, Material& shader, int pass = 0) override;
    virtual void DrawQuadPostProcessing(Framebuffer* dst, Material& shader, int pass = 0) override;
    virtual void BlitFramebuffer(Framebuffer* src, Framebuffer* dst, int srcPass = 0) override;

    void MeshBind(Mesh& mesh);
    virtual bool MeshCreateOrSubmit(
        Mesh& mesh,
        std::vector<unsigned int>* indices,
        std::vector<Vector3>* vertices,
        std::vector<Vector3>* uv = nullptr,
        std::vector<Vector3>* normals = nullptr,
        std::vector<Vector4>* colors = nullptr,
        std::vector<Vector3>* tangents = nullptr,
        std::vector<Vector4>* weights = nullptr,
        std::vector<IVector4>* influences = nullptr
    ) override;
    virtual void MeshSubmitInstancingModelMatrixs(Mesh& mesh) override;
    virtual void MeshSubmitInstancingCustomModelMatrixs(Mesh& mesh, Matrix4* modelMatrixs, int count) override;
    virtual void MeshSubmitInstancingCustomModelMatrixs(Mesh& mesh, Matrix4x3* modelMatrixs, int count) override;
    virtual void MeshDestroy(Mesh& mesh) override;
    virtual bool MeshIsValid(Mesh& mesh) override;

    virtual void BeginFramebuffer(Framebuffer& frambuffer, bool clean, Vector4 clearColor, int layer, int mip) override;
    virtual void EndFramebuffer() override;
    virtual bool FramebufferCreate(Framebuffer& frambuffer) override;
    virtual void FramebufferDestroy(Framebuffer& frambuffer) override;
    virtual bool FramebufferIsValid(Framebuffer& frambuffer) override;
    virtual void FramebufferGenMipmap(Framebuffer& Framebuffer) override;
    virtual void* FramebufferColorAttachmentId(Framebuffer& framebuffer, int index) override;
    virtual void* FramebufferDepthAttachmentId(Framebuffer& framebuffer) override;
    void ReadFramebufferColor(Framebuffer& framebuffer, int attachment, ColorReadbackCallback complete) override;
    virtual int FramebufferReadPixel(Framebuffer& frambuffer, int attachmentIndex, int x, int y) override;

    virtual bool Texture2DCreate(Texture2D& tex, void* data, int width, int height, TextureDataType dataType) override;
    virtual void Texture2DDestroy(Texture2D& tex) override;
    virtual bool Texture2DIsValid(Texture2D& tex) override;
    virtual void* Texture2DRenderId(Texture2D& tex) override;
    virtual bool Texture2DGetPixelData(Texture2D& tex, std::vector<uint8_t>& outData) override;
    bool Texture2DUpdateRegion(Texture2D& tex,int x,int y,int w,int h,const void* data,TextureDataType type);

    virtual bool Texture2DArrayCreate(Texture2DArray& tex, const std::vector<std::string>& filePaths) override; 
    virtual void Texture2DArrayDestroy(Texture2DArray& tex) override;
    virtual bool Texture2DArrayIsValid(Texture2DArray& tex) override;
    virtual Ref<Texture2D> Texture2DCreateBrdfLUTTexture2D() override;

    virtual bool CubemapCreateFromFile(
        Cubemap& cubemap,
        const char* right, const char* left, const char* top,
        const char* bottom, const char* front, const char* back
    ) override; 
    virtual bool CubemapCreateFromFileHDR(Cubemap& cubemap, const char* hdri) override;
    virtual void CubemapDestroy(Cubemap& cubemap) override;
    virtual bool CubemapIsValid(Cubemap& tex) override;

    virtual Ref<Cubemap> CubemapCreateFromFileHDR(const char* hdri) override;
    virtual Ref<Cubemap> CubemapCreateIrradianceMapFromCubeMap(const Ref<Cubemap>& cubemap) override;
    virtual Ref<Cubemap> CubemapCreatePrefilterMapFromCubeMap(const Ref<Cubemap>& cubemap) override;

    virtual bool SubShaderCreateFromBaseSource(
        SubShader& shader,
        std::string& source, 
        std::vector<std::string>& keyworlds,
        ShaderPipeline pipeline, 
        std::vector<std::string>& errors
    ) override;
    virtual void SubShaderDestroy(SubShader& shader) override;
    virtual bool SubShaderIsValid(SubShader& shader) override;
    virtual void SubShaderBind(SubShader& shader) override;

    virtual bool ShaderCreate(Shader& shader, std::string path) override;
    virtual void ShaderDestroy(Shader& shader) override;

    virtual bool MaterialCreate(Material& shader) override;
    virtual void MaterialDestroy(Material& shader) override;
    virtual void MaterialOnSetShader(Material& shader) override;
    virtual void MaterialOnUnsetShader(Material& shader) override;

    virtual bool UniformBufferCreate(UniformBuffer& buffer, size_t size) override;
    virtual void UniformBufferDestroy(UniformBuffer& buffer) override;
    virtual bool UniformBufferIsValid(UniformBuffer& buffer) override;
    virtual void UniformBufferSetData(UniformBuffer& buffer, const void* data, size_t size, size_t offset) override;

    virtual bool ComputeBufferCreate(ComputeBuffer& buffer, size_t size) override;
    virtual void ComputeBufferDestroy(ComputeBuffer& buffer) override;
    virtual bool ComputeBufferIsValid(ComputeBuffer& buffer) override;
    virtual void ComputeBufferSetData(ComputeBuffer& buffer, const void* data, unsigned int size, unsigned int offset) override;
    virtual void ComputeBufferGetData(ComputeBuffer& buffer, void* data, unsigned int size, unsigned int offset) override;

    virtual bool InstancingBufferCreate(InstancingBuffer& buffer) override;
    virtual void InstancingBufferDestroy(InstancingBuffer& buffer) override;
    virtual bool InstancingBufferIsValid(InstancingBuffer& buffer) override;
    virtual void InstancingBufferSetData(InstancingBuffer& buffer, const Matrix4* data, unsigned int count) override;
    virtual void InstancingBufferSetData(InstancingBuffer& buffer, const Matrix4x3* data, unsigned int count) override;

    virtual bool ComputeShaderCreate(ComputeShader& shader, const std::string& source) override;
    virtual void ComputeShaderDestroy(ComputeShader& shader) override;
    virtual void ComputeShaderDispatch(ComputeShader& shader, uint32_t x, uint32_t y, uint32_t z) override;
    virtual void ComputeShaderSetTexture(ComputeShader& shader, const char* name, Ref<Texture2D> tex) override;
    virtual void ComputeShaderSetTexture(ComputeShader& shader, const char* name, Framebuffer* tex, int attachment) override;
    virtual void ComputeShaderSetUniformBuffer(ComputeShader& shader, const char* name, Ref<UniformBuffer> buffer, int bind) override;
    virtual void ComputeShaderSetComputeBuffer(ComputeShader& shader, const char* name, Ref<ComputeBuffer> buffer, int bind) override;
    virtual void ComputeShaderSetInt(ComputeShader& shader, const char* name, int v) override;
    virtual void ComputeShaderSetFloat(ComputeShader& shader, const char* name, float v) override;
    virtual void ComputeShaderSetVector4(ComputeShader& shader, const char* name, Vector4 v) override;
    virtual bool ComputeShaderIsValid(ComputeShader& shader) override;
    GLint GetUniformLocation(ComputeShader& shader, const char* name);

    virtual bool SupportCompute() override;

    virtual void BeginGPUTime() override;
    virtual double EndGPUTime() override;

    virtual void Initialize() override;
    virtual void Shutdown() override;
    virtual void _Begin() override;
    virtual void _End() override;

    virtual bool ImGuiSupport() override;
    virtual void ImGuiNewFrame() override;
    virtual void ImGuiRenderDrawData(unsigned int x, unsigned int y, unsigned int w, unsigned int h) override;

    void BindMaterial(Material& mat, int drawType = 0);
    void BindMaterial(Material& mat, SubShader& shader);

    void SetColorMask(Vector4 mask);
    void SetRenderMode(RenderMode mode);
    void SetDepthMask(bool value);
    void SetDepthTest(DepthTest depthTest);
    void SetCullFace(CullFace cullFace);
    void SetBlend(bool b);
    int BlendModeToGL(BlendMode blendMode);
    void SetBlendFunc(BlendMode sfactor, BlendMode dfactor);

    void SendPerDrawData(PerDrawData& perDrawData);

    int SubShaderGetLocation(SubShader& shader, const char* name);
    void SubShaderSetFloat(SubShader& shader, const char* name, float value);
    void SubShaderSetFloat(SubShader& shader, const char* name, float* value, int count);
    void SubShaderSetInt(SubShader& shader, const char* name, int value);
    void SubShaderSetVector2(SubShader& shader, const char* name, Vector2 value);
    void SubShaderSetVector3(SubShader& shader, const char* name, Vector3 value);
    void SubShaderSetVector4(SubShader& shader, const char* name, Vector4 value);
    void SubShaderSetVector4(SubShader& shader, const char* name, Vector4* value, int count);
    void SubShaderSetMatrix4(SubShader& shader, const char* name, Matrix4 value);
    void SubShaderSetMatrix4(SubShader& shader, const char* name, std::vector<Matrix4>& value);
    void SubShaderSetMatrix4(SubShader& shader, const char* name, Matrix4* value, int count);
    void Texture2DBind(Texture2D& tex, int index);
    void Texture2DArrayBind(Texture2DArray& tex, int index);
    void CubemapBind(Cubemap& cubemap, int index);
    void UniformBufferBind(UniformBuffer& buffer, int index);
    void SubShaderSetTexture2D(SubShader& shader, const char* name, Texture2D& value, int index);
    void SubShaderSetTexture2DArray(SubShader& shader, const char* name, Texture2DArray& value, int index);
    void SubShaderSetCubemap(SubShader& shader, const char* name, Cubemap& value, int index);
    void SubShaderSetFramebuffer(SubShader& shader, const char* name, Framebuffer& framebuffer, int index, int colorAttachmentIndex);
    bool SubShaderSetUniformBuffer(SubShader& shader, const char* name, UniformBuffer& buffer, int index);

    void Texture2DGenerate(Texture2D& tex, unsigned int inWidth, unsigned int inHeight, TextureDataType dataType, void* data);

    //void ApplyUniformTo(Material& material, SubShader& shader, std::unordered_map<std::string, MaterialMap>& maps);

    GraphicsDeviceInfo info;
    
    unsigned int globalVAO;

    unsigned int lineVAO;
    unsigned int lineVBO;
    unsigned int lineCommandsVAO;
    unsigned int lineCommandsVBO;
    std::vector<float> lineCommandsData;
    #define MAX_LINES_VERTEX_DRAWCALL 1000000

    unsigned int textQuadVAO;
    unsigned int textQuadVBO;

    unsigned int wiredCubeVAO;
    unsigned int wiredCubeVBO;
    unsigned int wiredCubeEBO;

    unsigned int cameraDataBuffer;
    unsigned int globalDataBuffer;
    unsigned int renderPipelineDataBuffer;

    //Ref<SubShader> gismoShader;
    Ref<Cubemap> defaultSkybox;
    Ref<Material> gismoMaterial;
    Ref<Mesh> fullScreenQuad;
    Ref<Material> brdfMat = nullptr;
    Ref<Material> irradianceMat = nullptr;
    Ref<Material> prefilterMat = nullptr;
    Ref<Material> equirectangularToCubemapMat = nullptr;
    Camera camera;
    GraphicsStats stats;
    GraphicsDebug debugData;
    GPUMemoryStats memoryStats;
    Material* lastMat = nullptr;
    SubShader* lastShader = nullptr;
    bool begin = false;

    struct PerDrawInstanceData {
        GLuint vbo = 0;
        void* mappedPtr = nullptr;
        size_t capacity = 0;
    };
    std::vector<PerDrawInstanceData> perInstancingDrawData;
    int curPerInstancingDrawData;
};

}
#endif
