#include "VulkanGPU.h"
#include "OD/Gfx/FramebufferUtils.h"
#include "OD/Graphics/Graphics.h"
#include "OD/Core/Application.h"
#include "OD/Platform/Platform.h"
#include "OD/Platform/BaseGpu/ResourcePool.h"
#include "OD/Core/Instrumentor.h"
#include "VulkanSwapchainUtils.h"
#include "OD/Platform/BaseGpu/ImGuiImageResolver.h"

#include <vulkan/vulkan.h>
#include <vk-bootstrap/VkBootstrap.h>
#include "vk_initializers.h"
#include <imgui/backends/imgui_impl_vulkan.h>

#include <glslang/Public/ShaderLang.h>
#include <glslang/Public/ResourceLimits.h>
#include <SPIRV/GlslangToSpv.h>

#include <cstdint>
#include <string>
#include <vector>
#include <stdexcept>
#include <unordered_map>
#include <algorithm>
#include <utility>
#include <numeric>

//#define VMA_IMPLEMENTATION
#include "VulkanMemoryAllocator.h"

#define VK_CHECK(x)                                                 \
	do                                                              \
	{                                                               \
		VkResult err = x;                                           \
		if (err)                                                    \
		{                                                           \
			std::cout <<"Detected Vulkan error: " << err << std::endl; \
			abort();                                                \
		}                                                           \
	} while (0)

namespace OD{
namespace Gfx{

#ifdef TEST_NEW_CMD
#define OD_GFX_COMMAND_FIELD(Buffer, command, field) Buffer::FastCommands::Read<decltype(Buffer::Command::field)>(payload)
#else
#define OD_GFX_COMMAND_FIELD(Buffer, command, field) ((command).field)
#endif

//#define TestDrawInverted 
#define DONT_DEFERRED_RESOURCE_CREATION

GraphicsDeviceInfo vkInfo;
GraphicsStats vkGraphicsStats;
GPUMemoryStats vkGPUMemoryStats;
GraphicsDebug vkGraphicsDebug;

GraphicsStats& VulkanGPUDevice::GetStats() { return vkGraphicsStats; }
GPUMemoryStats& VulkanGPUDevice::GetMemoryStats() { return vkGPUMemoryStats; }
GraphicsDebug& VulkanGPUDevice::GetGraphicsDebug() { return vkGraphicsDebug; }
GraphicsDeviceInfo VulkanGPUDevice::GetInfo() { return vkInfo; }

/*struct BufferData {
    VkBuffer buffer = VK_NULL_HANDLE;
    VmaAllocation allocation = VK_NULL_HANDLE;
    GPUBufferUsage usage;
    GPUBufferMemory memory;
    VkDeviceSize size = 0;
};
ResourcePool<BufferData> bufferPool;

struct PipelineData {
    VkPipeline pipeline = VK_NULL_HANDLE;
    VkPipelineLayout layout = VK_NULL_HANDLE;
    GPUPipelineInfo info;
};
ResourcePool<PipelineData> pipelinePool;*/

bool _isInitialized{ false };
int _frameNumber {0};

const int MAX_DescriptorPoolSize = 10000;

VkExtent2D _windowExtent{ 800, 600 };
VkInstance _instance;
VkDebugUtilsMessengerEXT _debug_messenger;
VkPhysicalDevice _chosenGPU;
VkDevice _device;
VkSurfaceKHR _surface;

VmaAllocator _allocator;

VkSwapchainKHR _swapchain;
VkFormat _swapchainImageFormat;
std::vector<VkImage> _swapchainImages;
std::vector<VkImageView> _swapchainImageViews;
VkImage _windowDepthImage = VK_NULL_HANDLE;
VmaAllocation _windowDepthAllocation = VK_NULL_HANDLE;
VkImageView _windowDepthImageView = VK_NULL_HANDLE;

VkQueue _graphicsQueue;
uint32_t _graphicsQueueFamily;

VkCommandPool _commandPool;
VkCommandBuffer _mainCommandBuffer;

FrameBufferLayout _windowFrameBufferLayout;
VkRenderPass _renderPass;
std::vector<VkFramebuffer> _framebuffers;

std::vector<VkSemaphore> _renderSemaphores;

VkDescriptorPool _descriptorPool;

VKAPI_ATTR VkBool32 VKAPI_CALL VulkanValidationCallback(VkDebugUtilsMessageSeverityFlagBitsEXT messageSeverity, VkDebugUtilsMessageTypeFlagsEXT, const VkDebugUtilsMessengerCallbackDataEXT* callbackData, void*){
    const char* messageId = callbackData != nullptr && callbackData->pMessageIdName != nullptr ? callbackData->pMessageIdName : "unknown";
    const char* message = callbackData != nullptr && callbackData->pMessage != nullptr ? callbackData->pMessage : "No validation message supplied";

    if((messageSeverity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT) != 0){
        LogError("Vulkan validation error [%s]: %s", messageId, message);
        Assert(false && "Vulkan validation error");
    } else if((messageSeverity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT) != 0){
        LogWarning("Vulkan validation warning [%s]: %s", messageId, message);
    } else if((messageSeverity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_INFO_BIT_EXT) != 0){
        LogInfo("Vulkan validation info [%s]: %s", messageId, message);
    } else {
        LogInfo("Vulkan validation message [%s]: %s", messageId, message);
    }

    return VK_FALSE;
}

struct FrameData {
	VkSemaphore _presentSemaphore;
	VkFence _renderFence;	
	VkCommandPool _commandPool;
	VkCommandBuffer _mainCommandBuffer;
	VkDescriptorPool _descriptorPool;
};
// Keep more than one frame in flight so CPU command recording can overlap
// GPU execution. Each frame owns its synchronization and descriptor state.
constexpr unsigned int FRAME_OVERLAP = 1;
FrameData _frames[FRAME_OVERLAP];

struct UploadContext {
	VkFence _uploadFence;
	VkCommandPool _commandPool;
	VkCommandBuffer _commandBuffer;
	bool _recording = false;
};
UploadContext _uploadContext;
bool _uploadSubmitted = false;

void flush_pending_buffer_uploads(){
    if(!_uploadContext._recording){
        return;
    }

    VK_CHECK(vkEndCommandBuffer(_uploadContext._commandBuffer));

    VkSubmitInfo submit = vkinit::submit_info(&_uploadContext._commandBuffer);
    VK_CHECK(vkQueueSubmit(_graphicsQueue, 1, &submit, _uploadContext._uploadFence));

    VK_CHECK(vkWaitForFences(_device, 1, &_uploadContext._uploadFence, true, 9999999999));
    VK_CHECK(vkResetFences(_device, 1, &_uploadContext._uploadFence));

    VK_CHECK(vkResetCommandPool(_device, _uploadContext._commandPool, 0));
    _uploadContext._recording = false;
}

namespace {
constexpr VkDeviceSize UploadBlockSize = 4 * 1024 * 1024;
constexpr size_t RetainedUploadBlocks = 4;
}

VulkanGPUDevice::StagingPool& VulkanGPUDevice::GetStagingPool(const RenderFrame& frame){
    return stagingPools[&frame - multithreadRendererContext.frames];
}

VulkanGPUDevice::StagingSlice VulkanGPUDevice::StagingPool::Copy(const void* data, size_t size){
    auto write = [&](Block& block, VkDeviceSize offset){
        auto* destination = block.mapped + offset;
        std::memcpy(destination, data, size);
        VK_CHECK(vmaFlushAllocation(_allocator, block.allocation, offset, size));
        block.used = offset + size;
        return StagingSlice{block.buffer, offset, destination};
    };

    if(size <= UploadBlockSize){
        for(auto& block : blocks){
            if(block.capacity != UploadBlockSize) continue;
            const auto remaining = block.capacity - block.used;
            const auto padding = (alignment - block.used % alignment) % alignment;
            if(padding <= remaining && size <= remaining - padding){
                return write(block, block.used + padding);
            }
        }
    }

    Block block;
    block.capacity = std::max<VkDeviceSize>(UploadBlockSize, size);
    VkBufferCreateInfo bufferInfo{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bufferInfo.size = block.capacity;
    bufferInfo.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;

    VmaAllocationCreateInfo allocationInfo{};
    allocationInfo.usage = VMA_MEMORY_USAGE_CPU_ONLY;
    allocationInfo.flags = VMA_ALLOCATION_CREATE_MAPPED_BIT;
    VmaAllocationInfo mappedInfo{};
    VK_CHECK(vmaCreateBuffer(_allocator, &bufferInfo, &allocationInfo,
        &block.buffer, &block.allocation, &mappedInfo));
    block.mapped = static_cast<std::byte*>(mappedInfo.pMappedData);
    blocks.push_back(block);
    return write(blocks.back(), 0);
}

const VulkanGPUDevice::StagingSlice* VulkanGPUDevice::StagingPool::Stage(const void* data, size_t size){
    queuedSlices.push_back(Copy(data, size));
    return &queuedSlices.back();
}

void VulkanGPUDevice::StagingPool::Reset(){
    queuedSlices.clear();
    size_t retained = 0;
    for(auto& block : blocks){
        if(block.capacity == UploadBlockSize && retained < RetainedUploadBlocks){
            block.used = 0;
            blocks[retained++] = block;
        } else {
            vmaDestroyBuffer(_allocator, block.buffer, block.allocation);
        }
    }
    blocks.resize(retained);
}

void VulkanGPUDevice::StagingPool::Clear(){
    queuedSlices.clear();
    for(const auto& block : blocks) vmaDestroyBuffer(_allocator, block.buffer, block.allocation);
    blocks.clear();
}

void immediate_submit(std::function<void(VkCommandBuffer cmd)>&& function){
	flush_pending_buffer_uploads();
	Assert(!_uploadContext._recording);
	VkCommandBuffer cmd = _uploadContext._commandBuffer;

	//begin the command buffer recording. We will use this command buffer exactly once before resetting, so we tell vulkan that
	VkCommandBufferBeginInfo cmdBeginInfo = vkinit::command_buffer_begin_info(VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT);

	VK_CHECK(vkBeginCommandBuffer(cmd, &cmdBeginInfo));

	//execute the function
	function(cmd);

	VK_CHECK(vkEndCommandBuffer(cmd));

	VkSubmitInfo submit = vkinit::submit_info(&cmd);

	//submit command buffer to the queue and execute it.
	// _uploadFence will now block until the graphic commands finish execution
	VK_CHECK(vkQueueSubmit(_graphicsQueue, 1, &submit, _uploadContext._uploadFence));

	VK_CHECK(vkWaitForFences(_device, 1, &_uploadContext._uploadFence, true, 9999999999));
	VK_CHECK(vkResetFences(_device, 1, &_uploadContext._uploadFence));

	// reset the command buffers inside the command pool
	VK_CHECK(vkResetCommandPool(_device, _uploadContext._commandPool, 0));
}

struct DeletionQueue{
	std::deque<std::function<void()>> deletors;

	void push_function(std::function<void()>&& function){
		deletors.push_back(function);
	}

	void flush(){
		// reverse iterate the deletion queue to execute all the functions
		for(auto it = deletors.rbegin(); it != deletors.rend(); it++){
			(*it)(); //call the function
		}
		deletors.clear();
	}
};

DeletionQueue mainDeletionQueue;

//getter for the frame we are rendering to right now.
FrameData& get_current_frame(){
    return _frames[_frameNumber % FRAME_OVERLAP];
}

#pragma region Pipeline

EShLanguage ToGlslangStage(VkShaderStageFlagBits stage){
    switch(stage){
        case VK_SHADER_STAGE_VERTEX_BIT: return EShLangVertex;
        case VK_SHADER_STAGE_FRAGMENT_BIT: return EShLangFragment;
        case VK_SHADER_STAGE_COMPUTE_BIT: return EShLangCompute;
        case VK_SHADER_STAGE_GEOMETRY_BIT: return EShLangGeometry;
        case VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT: return EShLangTessControl;
        case VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT: return EShLangTessEvaluation;
        default: break;
    }

    Assert(false);
    return EShLangTessEvaluation;
}

std::vector<uint32_t> CompileGLSL(const std::string& source, VkShaderStageFlagBits stage){
    static bool initialized = false;
    if(!initialized){
        glslang::InitializeProcess();
        initialized = true;
    }

    const EShLanguage shaderStage = ToGlslangStage(stage);
    const char* sourceString = source.c_str();

    glslang::TShader shader(shaderStage);
    shader.setStrings(&sourceString, 1);
    shader.setEnvInput(glslang::EShSourceGlsl, shaderStage, glslang::EShClientVulkan, 100);
    shader.setEnvClient(glslang::EShClientVulkan, glslang::EShTargetVulkan_1_1);
    shader.setEnvTarget(glslang::EShTargetSpv, glslang::EShTargetSpv_1_3);

    const TBuiltInResource* resources = GetDefaultResources();
    EShMessages messages = static_cast<EShMessages>(EShMsgSpvRules | EShMsgVulkanRules);

    if(!shader.parse(resources, 450, false, messages)){
        std::string error = "GLSL compilation failed:\n" + std::string(shader.getInfoLog()) + "\n" + shader.getInfoDebugLog();
        LogError("Error: %s", error.c_str());
        throw std::runtime_error(error);
    }

    glslang::TProgram program;
    program.addShader(&shader);

    if(!program.link(messages)){
        std::string error = "GLSL linking failed:\n" + std::string(program.getInfoLog()) + "\n" + program.getInfoDebugLog();
        LogInfo("Error: %s", error.c_str());
        throw std::runtime_error(error);
    }

    std::vector<uint32_t> spirv;
    spv::SpvBuildLogger logger;
    glslang::SpvOptions options;
    options.generateDebugInfo = false;
    options.disableOptimizer = false;
    options.optimizeSize = false;

    glslang::GlslangToSpv(*program.getIntermediate(shaderStage), spirv, &logger, &options);
    return spirv;
}

bool load_shader_module(const char* source, VkShaderStageFlagBits stage, VkShaderModule* outShaderModule){
    std::vector<uint32_t> spirv = CompileGLSL(source, stage);

    VkShaderModuleCreateInfo createInfo = {};
    createInfo.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    createInfo.codeSize = spirv.size() * sizeof(uint32_t);
    createInfo.pCode = spirv.data();

    return vkCreateShaderModule(_device, &createInfo, nullptr, outShaderModule) == VK_SUCCESS;
}

/*static uint32_t GetVertexLocation(VertexSemantic semantic){
    switch(semantic){
        case VertexSemantic::Position:   return 0;
        case VertexSemantic::UV0:        return 1;
        case VertexSemantic::Normal:     return 2;
        case VertexSemantic::Tangent:    return 4;
        case VertexSemantic::UV1:        return 3;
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
    return 0;
}*/

VkFormat GetVulkanFormat(VertexFormat format){
    switch(format){
        case VertexFormat::Float:   return VK_FORMAT_R32_SFLOAT;
        case VertexFormat::Float2:  return VK_FORMAT_R32G32_SFLOAT;
        case VertexFormat::Float3:  return VK_FORMAT_R32G32B32_SFLOAT;
        case VertexFormat::Float4:  return VK_FORMAT_R32G32B32A32_SFLOAT;
        case VertexFormat::Int:     return VK_FORMAT_R32_SINT;
        case VertexFormat::Int2:    return VK_FORMAT_R32G32_SINT;
        case VertexFormat::Int3:    return VK_FORMAT_R32G32B32_SINT;
        case VertexFormat::Int4:    return VK_FORMAT_R32G32B32A32_SINT;
        case VertexFormat::UInt:    return VK_FORMAT_R32_UINT;
        case VertexFormat::UInt2:   return VK_FORMAT_R32G32_UINT;
        case VertexFormat::UInt3:   return VK_FORMAT_R32G32B32_UINT;
        case VertexFormat::UInt4:   return VK_FORMAT_R32G32B32A32_UINT;
        default: return VK_FORMAT_R32G32B32A32_SFLOAT;
    }
}

VkBufferUsageFlags GetVulkanBufferUsage(BufferUsage usage){
    switch(usage){
        case BufferUsage::Vertex:  return VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
        case BufferUsage::Index:   return VK_BUFFER_USAGE_INDEX_BUFFER_BIT;
        case BufferUsage::Uniform: return VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT;
        case BufferUsage::Storage: return VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    }
    return VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
}

VmaMemoryUsage GetVulkanMemoryUsage(BufferMemory memory){
    switch(memory){
        case BufferMemory::GPUOnly:  return VMA_MEMORY_USAGE_GPU_ONLY;
        case BufferMemory::CPUToGPU: return VMA_MEMORY_USAGE_CPU_TO_GPU;
        case BufferMemory::GPUToCPU: return VMA_MEMORY_USAGE_GPU_TO_CPU;
        case BufferMemory::CPUOnly:  return VMA_MEMORY_USAGE_CPU_ONLY;
    }
    return VMA_MEMORY_USAGE_AUTO;
}

VkCullModeFlags GetVulkanCullMode(CullFace cull){
    //return VK_CULL_MODE_NONE;
    
    switch(cull){
        case CullFace::NONE:           return VK_CULL_MODE_NONE;
        #ifdef TestDrawInverted
        case CullFace::BACK:           return VK_CULL_MODE_FRONT_BIT; //return VK_CULL_MODE_BACK_BIT; //Inverted, becose projection[1][1] *= -1.0f;
        case CullFace::FRONT:          return VK_CULL_MODE_BACK_BIT; //return VK_CULL_MODE_FRONT_BIT; //Inverted, becose projection[1][1] *= -1.0f;
        #else
        case CullFace::BACK:           return VK_CULL_MODE_BACK_BIT; 
        case CullFace::FRONT:          return VK_CULL_MODE_FRONT_BIT; 
        #endif
        case CullFace::FRONT_AND_BACK: return VK_CULL_MODE_FRONT_AND_BACK;
    }

    Assert(false);
    return VK_CULL_MODE_BACK_BIT;
}

VkCompareOp GetVulkanCompareOp(DepthTest depthTest){
    switch(depthTest){
        case DepthTest::DISABLE:       return VK_COMPARE_OP_ALWAYS;
        case DepthTest::LESS:          return VK_COMPARE_OP_LESS;
        case DepthTest::LESS_EQUAL:    return VK_COMPARE_OP_LESS_OR_EQUAL;
        case DepthTest::EQUAL:         return VK_COMPARE_OP_EQUAL;
        case DepthTest::GREATER:       return VK_COMPARE_OP_GREATER;
        case DepthTest::GREATER_EQUAL: return VK_COMPARE_OP_GREATER_OR_EQUAL;
        case DepthTest::DIFFERENT:     return VK_COMPARE_OP_NOT_EQUAL;
        case DepthTest::NEVER:         return VK_COMPARE_OP_NEVER;
        case DepthTest::ALWAYS:        return VK_COMPARE_OP_ALWAYS;
    }
    return VK_COMPARE_OP_LESS;
}

VkBlendFactor GetVulkanBlendFactor(BlendMode mode){
    switch(mode){
        case BlendMode::ZERO:                     return VK_BLEND_FACTOR_ZERO;
        case BlendMode::ONE:                      return VK_BLEND_FACTOR_ONE;
        case BlendMode::SRC_COLOR:                return VK_BLEND_FACTOR_SRC_COLOR;
        case BlendMode::ONE_MINUS_SRC_COLOR:      return VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR;
        case BlendMode::DST_COLOR:                return VK_BLEND_FACTOR_DST_COLOR;
        case BlendMode::ONE_MINUS_DST_COLOR:      return VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR;
        case BlendMode::SRC_ALPHA:                return VK_BLEND_FACTOR_SRC_ALPHA;
        case BlendMode::ONE_MINUS_SRC_ALPHA:      return VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        case BlendMode::DST_ALPHA:                return VK_BLEND_FACTOR_DST_ALPHA;
        case BlendMode::ONE_MINUS_DST_ALPHA:      return VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA;
        case BlendMode::CONSTANT_COLOR:           return VK_BLEND_FACTOR_CONSTANT_COLOR;
        case BlendMode::ONE_MINUS_CONSTANT_COLOR: return VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_COLOR;
        case BlendMode::CONSTANT_ALPHA:           return VK_BLEND_FACTOR_CONSTANT_ALPHA;
        case BlendMode::ONE_MINUS_CONSTANT_ALPHA: return VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_ALPHA;
    }
    return VK_BLEND_FACTOR_ONE;
}

VkBlendOp GetVulkanBlendOp(BlendOp op){
    switch(op){
        case BlendOp::FUNC_ADD:              return VK_BLEND_OP_ADD;
        case BlendOp::FUNC_SUBTRACT:         return VK_BLEND_OP_SUBTRACT;
        case BlendOp::FUNC_REVERSE_SUBTRACT: return VK_BLEND_OP_REVERSE_SUBTRACT;
        case BlendOp::MIN:                   return VK_BLEND_OP_MIN;
        case BlendOp::MAX:                   return VK_BLEND_OP_MAX;
    }
    return VK_BLEND_OP_ADD;
}

VkDescriptorType GetVulkanDescriptorType(BindingType type){
    switch(type){
        case BindingType::UniformBuffer: return VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        case BindingType::Texture2D: return VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        case BindingType::Texture2DArray: return VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        case BindingType::TextureCube: return VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        case BindingType::StorageBuffer:
        case BindingType::TextureCubeArray:
            break;
    }
    Assert(false);
    return VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
}

bool VulkanGPUDevice::_CreatePipeline(PipelineData& data, const char* source, const PipelineInfo& info){
    std::string srcStr = source;
    std::string vertexSource = "#version 450\n#define GFX_API\n#define Vulkan_API\n#define VERTEX\n" + srcStr;
    std::string fragmentSource = "#version 450\n#define GFX_API\n#define Vulkan_API\n#define FRAGMENT\n" + srcStr;

    VkShaderModule vertModule = VK_NULL_HANDLE;
    VkShaderModule fragModule = VK_NULL_HANDLE;
    if(!load_shader_module(vertexSource.c_str(), VK_SHADER_STAGE_VERTEX_BIT, &vertModule) || !load_shader_module(fragmentSource.c_str(), VK_SHADER_STAGE_FRAGMENT_BIT, &fragModule)) {
        LogError("Failed to build pipeline shaders");
        return false;
    }

    std::vector<VkPipelineShaderStageCreateInfo> shaderStages = {
        vkinit::pipeline_shader_stage_create_info(VK_SHADER_STAGE_VERTEX_BIT, vertModule),
        vkinit::pipeline_shader_stage_create_info(VK_SHADER_STAGE_FRAGMENT_BIT, fragModule)
    };

    std::vector<VkVertexInputBindingDescription> bindings;
    for(uint32_t i = 0; i < info.vertexLayout.bufferCount; ++i){
        VkVertexInputBindingDescription binding{};
        binding.binding = i;
        binding.stride = static_cast<uint32_t>(info.vertexLayout.buffers[i].stride);
        binding.inputRate = (info.vertexLayout.buffers[i].inputRate == VertexInputRate::Instance) ? VK_VERTEX_INPUT_RATE_INSTANCE : VK_VERTEX_INPUT_RATE_VERTEX;
        bindings.push_back(binding);
    }

    std::vector<VkVertexInputAttributeDescription> attributes;
    for(uint32_t i = 0; i < info.vertexLayout.attributeCount; ++i){
        const auto& attr = info.vertexLayout.attributes[i];
        VkVertexInputAttributeDescription attrib{};
        attrib.location = VertexSemanticToSlot(attr.semantic);// GetVertexLocation(attr.semantic);
        attrib.binding = attr.bufferSlot;
        attrib.format = GetVulkanFormat(attr.format);
        attrib.offset = static_cast<uint32_t>(attr.offset);
        attributes.push_back(attrib);
    }

    VkPipelineVertexInputStateCreateInfo vertexInputInfo{};
    vertexInputInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    vertexInputInfo.vertexBindingDescriptionCount = static_cast<uint32_t>(bindings.size());
    vertexInputInfo.pVertexBindingDescriptions = bindings.data();
    vertexInputInfo.vertexAttributeDescriptionCount = static_cast<uint32_t>(attributes.size());
    vertexInputInfo.pVertexAttributeDescriptions = attributes.data();

    VkPipelineInputAssemblyStateCreateInfo inputAssembly = vkinit::input_assembly_create_info(VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST);

    VkPipelineRasterizationStateCreateInfo rasterizer = vkinit::rasterization_state_create_info(VK_POLYGON_MODE_FILL);
    rasterizer.cullMode = GetVulkanCullMode(info.cullFace);
    rasterizer.frontFace = VK_FRONT_FACE_CLOCKWISE; //VK_FRONT_FACE_COUNTER_CLOCKWISE; //VK_FRONT_FACE_CLOCKWISE;

    VkPipelineMultisampleStateCreateInfo multisampling = vkinit::multisampling_state_create_info();

    VkPipelineColorBlendAttachmentState colorBlendAttachment = vkinit::color_blend_attachment_state();
    colorBlendAttachment.blendEnable = info.blend ? VK_TRUE : VK_FALSE;
    if(info.blend){
        colorBlendAttachment.srcColorBlendFactor = GetVulkanBlendFactor(info.srcBlend);
        colorBlendAttachment.dstColorBlendFactor = GetVulkanBlendFactor(info.dstBlend);
        colorBlendAttachment.colorBlendOp = GetVulkanBlendOp(info.opBlend);
        colorBlendAttachment.srcAlphaBlendFactor = GetVulkanBlendFactor(info.srcAlphaBlend);
        colorBlendAttachment.dstAlphaBlendFactor = GetVulkanBlendFactor(info.dstAlphaBlend);
        colorBlendAttachment.alphaBlendOp = GetVulkanBlendOp(info.opBlend);
    }
    colorBlendAttachment.colorWriteMask = (info.colorMask.x > 0 ? VK_COLOR_COMPONENT_R_BIT : 0) |
                                           (info.colorMask.y > 0 ? VK_COLOR_COMPONENT_G_BIT : 0) |
                                           (info.colorMask.z > 0 ? VK_COLOR_COMPONENT_B_BIT : 0) |
                                           (info.colorMask.w > 0 ? VK_COLOR_COMPONENT_A_BIT : 0);

    const uint32_t colorAttachmentCount = info.framebufferLayout.colorAttachmentsCount;
    std::vector<VkPipelineColorBlendAttachmentState> colorBlendAttachments(colorAttachmentCount, colorBlendAttachment);

    VkPipelineDepthStencilStateCreateInfo depthStencil{};
    depthStencil.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    depthStencil.depthTestEnable = (info.depthTest != DepthTest::DISABLE) ? VK_TRUE : VK_FALSE;
    depthStencil.depthWriteEnable = info.depthMask ? VK_TRUE : VK_FALSE;
    depthStencil.depthCompareOp = GetVulkanCompareOp(info.depthTest);

    std::vector<VkDynamicState> dynamicStates = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
    VkPipelineDynamicStateCreateInfo dynamicState{};
    dynamicState.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dynamicState.dynamicStateCount = static_cast<uint32_t>(dynamicStates.size());
    dynamicState.pDynamicStates = dynamicStates.data();

    std::vector<VkDescriptorSetLayout> layouts;
    for(int i = 0; i < info.bindGroupLayoutCount; i++){
        auto index = info.bindGroupLayouts[i];
        VkDescriptorSetLayout layout = bindGroupLayoutPool.Get(index).layout;
        layouts.push_back(layout);
    }

    VkPipelineLayoutCreateInfo layoutInfo = vkinit::pipeline_layout_create_info();
    layoutInfo.setLayoutCount = layouts.size();
    layoutInfo.pSetLayouts = layouts.data();

    VkPipelineLayout layout;
    VK_CHECK(vkCreatePipelineLayout(_device, &layoutInfo, nullptr, &layout));

    VkPipelineColorBlendStateCreateInfo colorBlending = {};
    colorBlending.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    colorBlending.pNext = nullptr;
    colorBlending.logicOpEnable = VK_FALSE;
    colorBlending.logicOp = VK_LOGIC_OP_COPY;
    colorBlending.attachmentCount = colorBlendAttachments.size();// 1;
    colorBlending.pAttachments = colorBlendAttachments.data();// //&colorBlendAttachment;

    VkPipelineViewportStateCreateInfo viewportState = {};
    viewportState.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    viewportState.pNext = nullptr;
    viewportState.viewportCount = 1;
    viewportState.pViewports = nullptr;
    viewportState.scissorCount = 1;
    viewportState.pScissors = nullptr;

    VkRenderPass renderPass = GetOrCreate(info.framebufferLayout);
    Assert(renderPass != VK_NULL_HANDLE);

    VkGraphicsPipelineCreateInfo pipelineInfo{};
    pipelineInfo.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    pipelineInfo.stageCount = static_cast<uint32_t>(shaderStages.size());
    pipelineInfo.pStages = shaderStages.data();
    pipelineInfo.pVertexInputState = &vertexInputInfo;
    pipelineInfo.pInputAssemblyState = &inputAssembly;
    pipelineInfo.pViewportState = &viewportState;
    pipelineInfo.pRasterizationState = &rasterizer;
    pipelineInfo.pMultisampleState = &multisampling;
    pipelineInfo.pColorBlendState = &colorBlending; //vkinit::pipeline_color_blend_state_create_info(1, &colorBlendAttachment);
    pipelineInfo.pDepthStencilState = &depthStencil;
    pipelineInfo.pDynamicState = &dynamicState;
    pipelineInfo.layout = layout;
    pipelineInfo.renderPass = renderPass; //_renderPass;

    VkPipeline pipeline;
    VK_CHECK(vkCreateGraphicsPipelines(_device, VK_NULL_HANDLE, 1, &pipelineInfo, nullptr, &pipeline));

    vkDestroyShaderModule(_device, vertModule, nullptr);
    vkDestroyShaderModule(_device, fragModule, nullptr);

    data.pipeline = pipeline;
    data.layout = layout;
    data.info = info;

    return true;
}

void VulkanGPUDevice::_DestroyPipeline(PipelineData& data){
    Assert(data.pipeline != VK_NULL_HANDLE);
    Assert(data.layout != VK_NULL_HANDLE);

    vkDestroyPipeline(_device, data.pipeline, nullptr);
    vkDestroyPipelineLayout(_device, data.layout, nullptr);
    data.pipeline = VK_NULL_HANDLE;
    data.layout = VK_NULL_HANDLE;
}

#pragma endregion

#pragma region Buffer

bool VulkanGPUDevice::_CreateBuffer(BufferData& data, size_t size, BufferUsage usage, BufferMemory memory){
    // --------------------------------------------------
    // Create Vulkan buffer
    // --------------------------------------------------

    VkBufferCreateInfo bufferInfo{};
    bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    bufferInfo.size = size;
    bufferInfo.usage = GetVulkanBufferUsage(usage);
    bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

    // GPU-only buffers are updated through staging copies.
    if(memory == BufferMemory::GPUOnly){
        bufferInfo.usage |= VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    }

    // --------------------------------------------------
    // Allocate memory
    // --------------------------------------------------

    VmaAllocationCreateInfo allocInfo{};
    allocInfo.usage = GetVulkanMemoryUsage(memory);

    // Keep CPU-visible buffers persistently mapped.
    if(memory != BufferMemory::GPUOnly){
        allocInfo.flags |= VMA_ALLOCATION_CREATE_MAPPED_BIT;
    }

    VkBuffer buffer = VK_NULL_HANDLE;
    VmaAllocation allocation = VK_NULL_HANDLE;

    VK_CHECK(vmaCreateBuffer(
        _allocator,
        &bufferInfo,
        &allocInfo,
        &buffer,
        &allocation,
        nullptr
    ));

    // --------------------------------------------------
    // Store resource
    // --------------------------------------------------

    data.buffer = buffer;
    data.allocation = allocation;
    data.usage = usage;
    data.memory = memory;
    data.size = size;

    return true;
}

void VulkanGPUDevice::_UpdatedBuffer(BufferData& bufferData, const void* data, size_t size,
                                     StagingPool& pool, const StagingSlice* staged){
    if(!data || size == 0){
        return;
    }

    if(size > bufferData.size){
        LogError("UpdateBuffer exceeds buffer size");
        return;
    }

    // CPU visible buffer
    if (bufferData.memory != BufferMemory::GPUOnly) {

        void* mappedData = nullptr;
        bool needUnmap = false;

        VmaAllocationInfo allocInfo{};
        vmaGetAllocationInfo(
            _allocator,
            bufferData.allocation,
            &allocInfo
        );

        mappedData = allocInfo.pMappedData;

        if (!mappedData) {
            VK_CHECK(vmaMapMemory(
                _allocator,
                bufferData.allocation,
                &mappedData
            ));

            needUnmap = true;
        }

        std::memcpy(
            static_cast<char*>(mappedData), // + cmd.updateBuffer().offset,
            data,
            size
        );

        vmaFlushAllocation(
            _allocator,
            bufferData.allocation,
            0, //cmd.updateBuffer().offset,
            size
        );

        if (needUnmap) {
            vmaUnmapMemory(
                _allocator,
                bufferData.allocation
            );
        }
    }
    // GPU-only buffer
    else {

        if(!_uploadContext._recording){
            VK_CHECK(vkResetCommandPool(_device, _uploadContext._commandPool, 0));

            VkCommandBufferBeginInfo beginInfo = vkinit::command_buffer_begin_info(
                VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT
            );
            VK_CHECK(vkBeginCommandBuffer(_uploadContext._commandBuffer, &beginInfo));
            _uploadContext._recording = true;
        }

        const auto staging = staged != nullptr ? *staged : pool.Copy(data, size);

        // Record staging -> GPU buffer. All pending copies are submitted together
        // after resource commands for this frame have been processed.
        VkBufferCopy copy{};
        copy.srcOffset = staging.offset;
        copy.dstOffset = 0; //cmd.updateBuffer().offset;
        copy.size = size;

        vkCmdCopyBuffer(
            _uploadContext._commandBuffer,
            staging.buffer,
            bufferData.buffer,
            1,
            &copy
        );
    }

}

void VulkanGPUDevice::_DestroyBuffer(BufferData& data){
    vmaDestroyBuffer(_allocator, data.buffer, data.allocation);
    data.buffer = VK_NULL_HANDLE;
    data.allocation = VK_NULL_HANDLE;
}

#pragma endregion

#pragma region RenderPass

VkFormat ToVkColorFormat(FramebufferTextureFormat format){
    switch(format){
        case FramebufferTextureFormat::None: return VK_FORMAT_UNDEFINED;
        case FramebufferTextureFormat::RGB: return VK_FORMAT_R8G8B8_UNORM;
        case FramebufferTextureFormat::RGBA8: return VK_FORMAT_R8G8B8A8_UNORM;
        case FramebufferTextureFormat::RGB11B10F: return VK_FORMAT_B10G11R11_UFLOAT_PACK32;
        case FramebufferTextureFormat::RGB16F: return VK_FORMAT_R16G16B16A16_SFLOAT; //VK_FORMAT_R16G16B16_SFLOAT;
        case FramebufferTextureFormat::RGBA16F: return VK_FORMAT_R16G16B16A16_SFLOAT;
        case FramebufferTextureFormat::RGB32F: return VK_FORMAT_R32G32B32_SFLOAT;
        case FramebufferTextureFormat::RGBA32F: return VK_FORMAT_R32G32B32A32_SFLOAT;
        case FramebufferTextureFormat::RED_INTEGER: return VK_FORMAT_R32_SINT;
        //default: return VK_FORMAT_UNDEFINED;
    }

    Assert(false);
    return VK_FORMAT_UNDEFINED;
}

VkFormat ToVkDepthFormat(FramebufferDepthTextureFormat format){
    switch(format){
        case FramebufferDepthTextureFormat::None: return VK_FORMAT_UNDEFINED;
        case FramebufferDepthTextureFormat::DEPTH24_STENCIL8: return VK_FORMAT_D24_UNORM_S8_UINT;
        case FramebufferDepthTextureFormat::DEPTH32F_STENCIL8: return VK_FORMAT_D32_SFLOAT_S8_UINT;
        case FramebufferDepthTextureFormat::DEPTH_COMPONENT16: return VK_FORMAT_D16_UNORM;
        case FramebufferDepthTextureFormat::DEPTH_COMPONENT24: return VK_FORMAT_D32_SFLOAT;// VK_FORMAT_X8_D24_UNORM_PACK32;
        case FramebufferDepthTextureFormat::DEPTH_COMPONENT32: return VK_FORMAT_D32_SFLOAT;
        case FramebufferDepthTextureFormat::DEPTH_COMPONENT32F: return VK_FORMAT_D32_SFLOAT;
        //default: return VK_FORMAT_UNDEFINED;
    }

    Assert(false);
    return VK_FORMAT_UNDEFINED;
}

VkSampleCountFlagBits ToVkSampleCount(uint8_t samples){
    switch(samples){
        case 1:  return VK_SAMPLE_COUNT_1_BIT;
        case 2:  return VK_SAMPLE_COUNT_2_BIT;
        case 4:  return VK_SAMPLE_COUNT_4_BIT;
        case 8:  return VK_SAMPLE_COUNT_8_BIT;
        case 16: return VK_SAMPLE_COUNT_16_BIT;
        case 32: return VK_SAMPLE_COUNT_32_BIT;
        case 64: return VK_SAMPLE_COUNT_64_BIT;
        default: return VK_SAMPLE_COUNT_1_BIT;
    }
}

VkRenderPass CreateRenderPass(VkDevice device, const FrameBufferLayout& layout, bool clean, VkFormat swapchainFormat = VK_FORMAT_UNDEFINED){
    std::vector<VkAttachmentDescription> attachments;
    std::vector<VkAttachmentReference> colorReferences;

    VkAttachmentReference depthReference{};
    bool hasDepth = false;

    VkSampleCountFlagBits samples =
        ToVkSampleCount(layout.samples);

    // ------------------------------------------------------------
    // Color attachments
    // ------------------------------------------------------------
    for(uint32_t i = 0; i < layout.colorAttachmentsCount; ++i){
        const auto& color = layout.colorAttachments[i];

        VkFormat format;

        if(layout.swapChainTarget && i == 0){
            Assert(swapchainFormat != VK_FORMAT_UNDEFINED);
            format = swapchainFormat;
        } else {
            format = ToVkColorFormat(color.format);
        }

        VkAttachmentDescription attachment{};
        attachment.format = format;
        attachment.samples = samples;
        attachment.loadOp = clean ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD; //VK_ATTACHMENT_LOAD_OP_CLEAR
        // Keep the rendered result.
        attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        attachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        attachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        // The command path performs the image transition explicitly. Keeping
        // the render-pass initial layout at the attachment layout makes both
        // CLEAR and LOAD variants compatible with that transition.
        attachment.initialLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL; //VK_IMAGE_LAYOUT_UNDEFINED
        if(layout.swapChainTarget && i == 0){
            attachment.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
        } else {
            attachment.finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        }

        attachments.push_back(attachment);

        VkAttachmentReference reference{};
        reference.attachment = i;
        reference.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

        colorReferences.push_back(reference);
    }

    // ------------------------------------------------------------
    // Depth attachment
    // ------------------------------------------------------------
    if(layout.depthAttachment.format != FramebufferDepthTextureFormat::None){
        hasDepth = true;

        VkAttachmentDescription attachment{};
        attachment.format = ToVkDepthFormat(layout.depthAttachment.format);
        attachment.samples = samples;
        attachment.loadOp = clean ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
        attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        const bool hasStencil = layout.depthAttachment.format == FramebufferDepthTextureFormat::DEPTH24_STENCIL8 ||
            layout.depthAttachment.format == FramebufferDepthTextureFormat::DEPTH32F_STENCIL8;
        attachment.stencilLoadOp = hasStencil ? (clean ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD) : VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        attachment.stencilStoreOp = hasStencil ? VK_ATTACHMENT_STORE_OP_STORE : VK_ATTACHMENT_STORE_OP_DONT_CARE;
        attachment.initialLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        attachment.finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        depthReference.attachment = static_cast<uint32_t>(attachments.size());
        depthReference.layout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        attachments.push_back(attachment);
    }

    // ------------------------------------------------------------
    // Subpass
    // ------------------------------------------------------------
    VkSubpassDescription subpass{};

    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount = static_cast<uint32_t>(colorReferences.size());
    subpass.pColorAttachments = colorReferences.empty() ? nullptr : colorReferences.data();

    if(hasDepth){
        subpass.pDepthStencilAttachment = &depthReference;
    }

    // ------------------------------------------------------------
    // Render pass
    // ------------------------------------------------------------
    VkRenderPassCreateInfo createInfo{};
    createInfo.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
    createInfo.attachmentCount = static_cast<uint32_t>(attachments.size());
    createInfo.pAttachments = attachments.data();
    createInfo.subpassCount = 1;
    createInfo.pSubpasses = &subpass;

    VkRenderPass renderPass = VK_NULL_HANDLE;
    VK_CHECK(vkCreateRenderPass(device, &createInfo, nullptr, &renderPass));

    return renderPass;
}

#pragma endregion

#pragma region Texture2D

VkFormat GetImageFormat(ImageFormat f){
    switch(f){
        case ImageFormat::R8_UNORM: return VK_FORMAT_R8_UNORM;
        case ImageFormat::R32F: return VK_FORMAT_R32_SFLOAT;

        case ImageFormat::R8G8B8_UNORM: return VK_FORMAT_R8G8B8A8_UNORM; //VK_FORMAT_R8G8B8_UNORM;
        case ImageFormat::R8G8B8_SRGB: return VK_FORMAT_R8G8B8A8_SRGB; //VK_FORMAT_R8G8B8_SRGB;

        case ImageFormat::R8G8B8A8_UNORM: return VK_FORMAT_R8G8B8A8_UNORM;
        case ImageFormat::R8G8B8A8_SRGB: return VK_FORMAT_R8G8B8A8_SRGB;
        case ImageFormat::RGB11B10F: return VK_FORMAT_B10G11R11_UFLOAT_PACK32;
        case ImageFormat::RGB16F: return VK_FORMAT_R16G16B16A16_SFLOAT;
        case ImageFormat::RGBA16F: return VK_FORMAT_R16G16B16A16_SFLOAT;
        case ImageFormat::RGB32F: return VK_FORMAT_R32G32B32_SFLOAT;
        case ImageFormat::RGBA32F: return VK_FORMAT_R32G32B32A32_SFLOAT;
        case ImageFormat::RED_INTEGER: return VK_FORMAT_R32_SINT;
        case ImageFormat::DEPTH24_STENCIL8: return VK_FORMAT_D24_UNORM_S8_UINT;
        case ImageFormat::DEPTH32F_STENCIL8: return VK_FORMAT_D32_SFLOAT_S8_UINT;
        case ImageFormat::DEPTH_COMPONENT16: return VK_FORMAT_D16_UNORM;
        case ImageFormat::DEPTH_COMPONENT24: return VK_FORMAT_D24_UNORM_S8_UINT;
        case ImageFormat::DEPTH_COMPONENT32:
        case ImageFormat::DEPTH_COMPONENT32F: return VK_FORMAT_D32_SFLOAT;
    }

    Assert(false);
    return VK_FORMAT_R8G8B8A8_UNORM;
}

VkImageAspectFlags GetImageAspect(ImageFormat f){
    switch(f){
        case ImageFormat::DEPTH24_STENCIL8:
        case ImageFormat::DEPTH32F_STENCIL8:
            return VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT;
        case ImageFormat::DEPTH_COMPONENT16:
        case ImageFormat::DEPTH_COMPONENT24:
        case ImageFormat::DEPTH_COMPONENT32:
        case ImageFormat::DEPTH_COMPONENT32F:
            return VK_IMAGE_ASPECT_DEPTH_BIT;
        default:
            return VK_IMAGE_ASPECT_COLOR_BIT;
    }
}

std::vector<uint8_t> ConvertRGBToRGBA(const uint8_t* rgb, uint32_t width, uint32_t height){
    const size_t pixelCount = static_cast<size_t>(width) * height;
    std::vector<uint8_t> rgba(pixelCount * 4);

    for(size_t i = 0; i < pixelCount; i++){
        rgba[i * 4 + 0] = rgb[i * 3 + 0];
        rgba[i * 4 + 1] = rgb[i * 3 + 1];
        rgba[i * 4 + 2] = rgb[i * 3 + 2];
        rgba[i * 4 + 3] = 255;
    }

    return rgba;
}

VkFilter ToVkTextureFilter(TextureFilter filter){
    return filter == TextureFilter::Nearest ? VK_FILTER_NEAREST : VK_FILTER_LINEAR;
}

VkSamplerAddressMode ToVkTextureWrapping(TextureWrapping wrapping){
    switch(wrapping){
        case TextureWrapping::Repeat:         return VK_SAMPLER_ADDRESS_MODE_REPEAT;
        case TextureWrapping::MirroredRepeat: return VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT;
        case TextureWrapping::ClampToEdge:    return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        case TextureWrapping::ClampToBorder:  return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
    }
    Assert(false);
    return VK_SAMPLER_ADDRESS_MODE_REPEAT;
}

VkSamplerCreateInfo CreateTextureSampler(const TextureFilter filter, const TextureWrapping wrapping){
    VkSamplerCreateInfo sampler = vkinit::sampler_create_info(ToVkTextureFilter(filter), ToVkTextureWrapping(wrapping));
    if(wrapping == TextureWrapping::ClampToBorder){
        sampler.borderColor = VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE;
    }
    return sampler;
}

static uint32_t GetTextureMipLevels(uint32_t width, uint32_t height, bool mipmap, uint32_t requested = 0){
    if(requested > 0) return requested;
    if(!mipmap) return 1;
    uint32_t levels = 1;
    for(uint32_t size = std::max(width, height); size > 1; size >>= 1)
        ++levels;
    return levels;
}

static bool SupportsAutomaticMipGeneration(VkFormat format, TextureFilter filter){
    VkFormatProperties properties{};
    vkGetPhysicalDeviceFormatProperties(_chosenGPU, format, &properties);
    VkFormatFeatureFlags required = VK_FORMAT_FEATURE_BLIT_SRC_BIT | VK_FORMAT_FEATURE_BLIT_DST_BIT |
        VK_FORMAT_FEATURE_TRANSFER_SRC_BIT | VK_FORMAT_FEATURE_TRANSFER_DST_BIT;
    if(filter == TextureFilter::Linear) required |= VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
    return (properties.optimalTilingFeatures & required) == required;
}

bool VulkanGPUDevice::_CreateTexture2D(Texture2DData& texData, const Texture2DInfo& info){
    if(info.width == 0 || info.height == 0 || info.mipLevels > GetTextureMipLevels(info.width, info.height, true)) return false;
    const uint32_t mipLevels = GetTextureMipLevels(info.width, info.height, info.mipmap, info.mipLevels);
    if(info.mipmap && info.mipLevels == 0 && mipLevels > 1 && !SupportsAutomaticMipGeneration(GetImageFormat(info.format), info.filter)){
        LogError("Texture2D: automatic mip generation is unsupported for this format; provide mip levels explicitly or disable mipmaps.");
        return false;
    }
    texData.info = info;

    //the format R8G8B8A8 matches exactly with the pixels loaded from stb_image lib
    VkFormat image_format = GetImageFormat(info.format);

    texData.width = info.width;
    texData.height = info.height;

    VkExtent3D imageExtent;
    imageExtent.width = info.width;
    imageExtent.height = info.height;
    imageExtent.depth = 1;

    VkImageCreateInfo dimg_info = vkinit::image_create_info(image_format,
        VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT |
        ((info.mipmap && info.mipLevels == 0 && mipLevels > 1) ? VK_IMAGE_USAGE_TRANSFER_SRC_BIT : 0), imageExtent);
    dimg_info.mipLevels = mipLevels;

    VmaAllocationCreateInfo dimg_allocinfo = {};
    dimg_allocinfo.usage = VMA_MEMORY_USAGE_GPU_ONLY;

    //allocate and create the image
    VK_CHECK(vmaCreateImage(_allocator, &dimg_info, &dimg_allocinfo, &texData.image, &texData.allocation, nullptr));

    VkImageViewCreateInfo imageinfo = vkinit::imageview_create_info(image_format, texData.image, GetImageAspect(info.format));
    imageinfo.subresourceRange.levelCount = mipLevels;
    VK_CHECK(vkCreateImageView(_device, &imageinfo, nullptr, &texData.imageView));

    VkSamplerCreateInfo samplerInfo = CreateTextureSampler(info.filter, info.wrapping);
    samplerInfo.maxLod = static_cast<float>(mipLevels);
    VK_CHECK(vkCreateSampler(_device, &samplerInfo, nullptr, &texData.sampler));

    return true;
}

bool VulkanGPUDevice::_CreateCubemap(CubemapData& data, const CubemapInfo& info){
    if(info.width == 0 || info.height == 0 || info.mipLevels > GetTextureMipLevels(info.width, info.height, true)) return false;
    data.info = info;
    VkExtent3D extent{info.width, info.height, 1};
    const uint32_t mipLevels = GetTextureMipLevels(info.width, info.height, info.mipmap, info.mipLevels);
    if(info.mipmap && info.mipLevels == 0 && mipLevels > 1 && !SupportsAutomaticMipGeneration(GetImageFormat(info.format), info.filter)){
        LogError("Cubemap: automatic mip generation is unsupported for this format; provide mip levels explicitly or disable mipmaps.");
        return false;
    }
    VkImageCreateInfo imageInfo = vkinit::image_create_info(GetImageFormat(info.format),
        VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT |
        ((info.mipmap && info.mipLevels == 0 && mipLevels > 1) ? VK_IMAGE_USAGE_TRANSFER_SRC_BIT : 0), extent);
    imageInfo.flags |= VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT;
    imageInfo.arrayLayers = 6;
    imageInfo.mipLevels = mipLevels;
    VmaAllocationCreateInfo allocInfo{};
    allocInfo.usage = VMA_MEMORY_USAGE_GPU_ONLY;
    VK_CHECK(vmaCreateImage(_allocator, &imageInfo, &allocInfo, &data.image, &data.allocation, nullptr));
    VkImageViewCreateInfo viewInfo = vkinit::imageview_create_info(GetImageFormat(info.format), data.image, GetImageAspect(info.format));
    viewInfo.viewType = VK_IMAGE_VIEW_TYPE_CUBE;
    viewInfo.subresourceRange.layerCount = 6;
    viewInfo.subresourceRange.levelCount = mipLevels;
    VK_CHECK(vkCreateImageView(_device, &viewInfo, nullptr, &data.imageView));
    VkSamplerCreateInfo samplerInfo = CreateTextureSampler(info.filter, info.wrapping);
    samplerInfo.maxLod = static_cast<float>(mipLevels);
    VK_CHECK(vkCreateSampler(_device, &samplerInfo, nullptr, &data.sampler));
    return true;
}

bool VulkanGPUDevice::_CreateTexture2DArray(Texture2DArrayData& data, const Texture2DArrayInfo& info){
    if(info.width == 0 || info.height == 0 || info.arrayElements == 0) return false;
    if(info.mipLevels > GetTextureMipLevels(info.width, info.height, true)) return false;
    data.info = info;
    const uint32_t mipLevels = GetTextureMipLevels(info.width, info.height, info.mipmap, info.mipLevels);
    if(info.mipmap && info.mipLevels == 0 && mipLevels > 1 && !SupportsAutomaticMipGeneration(GetImageFormat(info.format), info.filter)){
        LogError("Texture2DArray: automatic mip generation is unsupported for this format; provide mip levels explicitly or disable mipmaps.");
        return false;
    }
    VkExtent3D extent{info.width, info.height, 1};
    VkImageCreateInfo imageInfo = vkinit::image_create_info(GetImageFormat(info.format),
        VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT |
        ((info.mipmap && info.mipLevels == 0 && mipLevels > 1) ? VK_IMAGE_USAGE_TRANSFER_SRC_BIT : 0), extent);
    imageInfo.arrayLayers = info.arrayElements;
    imageInfo.mipLevels = mipLevels;
    VmaAllocationCreateInfo allocInfo{};
    allocInfo.usage = VMA_MEMORY_USAGE_GPU_ONLY;
    VK_CHECK(vmaCreateImage(_allocator, &imageInfo, &allocInfo, &data.image, &data.allocation, nullptr));

    VkImageViewCreateInfo viewInfo = vkinit::imageview_create_info(GetImageFormat(info.format), data.image, GetImageAspect(info.format));
    viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D_ARRAY;
    viewInfo.subresourceRange.layerCount = info.arrayElements;
    viewInfo.subresourceRange.levelCount = mipLevels;
    VK_CHECK(vkCreateImageView(_device, &viewInfo, nullptr, &data.imageView));
    VkSamplerCreateInfo samplerInfo = CreateTextureSampler(info.filter, info.wrapping);
    samplerInfo.maxLod = static_cast<float>(mipLevels);
    VK_CHECK(vkCreateSampler(_device, &samplerInfo, nullptr, &data.sampler));
    return true;
}

void VulkanGPUDevice::_UploadTexture2DArray(Texture2DArrayData& data, const void* bytes, size_t size, int arrayElement, int mipLevel, StagingPool& pool, const StagingSlice* staged){
    const uint32_t mipLevels = GetTextureMipLevels(data.info.width, data.info.height, data.info.mipmap, data.info.mipLevels);
    if(arrayElement < 0 || mipLevel < 0 || static_cast<uint32_t>(arrayElement) >= data.info.arrayElements || static_cast<uint32_t>(mipLevel) >= mipLevels || size == 0) return;
    const uint32_t uploadArrayElement = static_cast<uint32_t>(arrayElement);
    const uint32_t uploadMipLevel = static_cast<uint32_t>(mipLevel);
    const auto staging = staged != nullptr ? *staged : pool.Copy(bytes, size);
    immediate_submit([&](VkCommandBuffer command){
        const bool generateMips = data.info.mipmap && data.info.mipLevels == 0 && mipLevel == 0 && mipLevels > 1;
        VkImageSubresourceRange range{GetImageAspect(data.info.format), generateMips ? 0u : uploadMipLevel, generateMips ? mipLevels : 1u, uploadArrayElement, 1};
        VkImageMemoryBarrier barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        barrier.image = data.image; barrier.subresourceRange = range;
        barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &barrier);
        VkBufferImageCopy copy{};
        copy.bufferOffset = staging.offset;
        copy.imageSubresource = {GetImageAspect(data.info.format), uploadMipLevel, uploadArrayElement, 1};
        copy.imageExtent = {std::max(1u, data.info.width >> uploadMipLevel), std::max(1u, data.info.height >> uploadMipLevel), 1};
        vkCmdCopyBufferToImage(command, staging.buffer, data.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);

        if(generateMips){
            for(uint32_t mip = 1; mip < mipLevels; ++mip){
                VkImageMemoryBarrier mipBarrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
                mipBarrier.image = data.image;
                mipBarrier.subresourceRange = {GetImageAspect(data.info.format), mip - 1, 1, uploadArrayElement, 1};
                mipBarrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
                mipBarrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
                mipBarrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
                mipBarrier.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
                vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &mipBarrier);
                VkImageBlit blit{};
                blit.srcSubresource = {GetImageAspect(data.info.format), mip - 1, uploadArrayElement, 1};
                blit.srcOffsets[1] = {static_cast<int32_t>(std::max(1u, data.info.width >> (mip - 1))), static_cast<int32_t>(std::max(1u, data.info.height >> (mip - 1))), 1};
                blit.dstSubresource = {GetImageAspect(data.info.format), mip, uploadArrayElement, 1};
                blit.dstOffsets[1] = {static_cast<int32_t>(std::max(1u, data.info.width >> mip)), static_cast<int32_t>(std::max(1u, data.info.height >> mip)), 1};
                vkCmdBlitImage(command, data.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, data.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit,
                    data.info.filter == TextureFilter::Nearest ? VK_FILTER_NEAREST : VK_FILTER_LINEAR);
            }
            std::vector<VkImageMemoryBarrier> barriers(mipLevels);
            for(uint32_t mip = 0; mip < mipLevels; ++mip){
                auto& finalBarrier = barriers[mip];
                finalBarrier = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
                finalBarrier.image = data.image;
                finalBarrier.subresourceRange = {GetImageAspect(data.info.format), mip, 1, uploadArrayElement, 1};
                finalBarrier.oldLayout = mip + 1 == mipLevels ? VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL : VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
                finalBarrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
                finalBarrier.srcAccessMask = mip + 1 == mipLevels ? VK_ACCESS_TRANSFER_WRITE_BIT : VK_ACCESS_TRANSFER_READ_BIT;
                finalBarrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
            }
            vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, static_cast<uint32_t>(barriers.size()), barriers.data());
            return;
        }
        barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1, &barrier);
    });
}

void VulkanGPUDevice::_DestroyTexture2DArray(Texture2DArrayData& data){
    if(data.sampler) vkDestroySampler(_device, data.sampler, nullptr);
    if(data.imageView) vkDestroyImageView(_device, data.imageView, nullptr);
    if(data.image) vmaDestroyImage(_allocator, data.image, data.allocation);
    data = {};
}

void VulkanGPUDevice::_UploadCubemap(CubemapData& data, const void* rawData, size_t size, int mipLevel, StagingPool& pool, const StagingSlice* staged){
    const uint32_t mipLevels = GetTextureMipLevels(data.info.width, data.info.height, data.info.mipmap, data.info.mipLevels);
    if(mipLevel < 0 || static_cast<uint32_t>(mipLevel) >= mipLevels || size == 0) return;
    const uint32_t uploadMipLevel = static_cast<uint32_t>(mipLevel);
    const uint32_t width = std::max(1u, data.info.width >> uploadMipLevel);
    const uint32_t height = std::max(1u, data.info.height >> uploadMipLevel);
    const size_t expectedFaceSize = static_cast<size_t>(width) * height * 4;
    if(size < expectedFaceSize * 6 || size % 6 != 0) return;
    const size_t faceSize = size / 6;
    const auto staging = staged != nullptr ? *staged : pool.Copy(rawData, size);
    immediate_submit([&](VkCommandBuffer command){
        const bool generateMips = data.info.mipmap && data.info.mipLevels == 0 && mipLevel == 0 && mipLevels > 1;
        VkImageSubresourceRange range{VK_IMAGE_ASPECT_COLOR_BIT, generateMips ? 0u : uploadMipLevel, generateMips ? mipLevels : 1u, 0, 6};
        VkImageMemoryBarrier barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        barrier.image = data.image; barrier.subresourceRange = range;
        barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &barrier);
        VkBufferImageCopy copies[6]{};
        for(uint32_t face = 0; face < 6; ++face){
            copies[face].bufferOffset = staging.offset + face * faceSize;
            copies[face].imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, uploadMipLevel, face, 1};
            copies[face].imageExtent = {width, height, 1};
        }
        vkCmdCopyBufferToImage(command, staging.buffer, data.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 6, copies);
        if(!generateMips){
            barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
            barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
            vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1, &barrier);
            return;
        }

        for(uint32_t mip = 1; mip < mipLevels; ++mip){
            VkImageMemoryBarrier mipBarrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
            mipBarrier.image = data.image;
            mipBarrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, mip - 1, 1, 0, 6};
            mipBarrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            mipBarrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
            mipBarrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
            mipBarrier.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
            vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &mipBarrier);

            VkImageBlit blit{};
            blit.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, mip - 1, 0, 6};
            blit.srcOffsets[1] = {static_cast<int32_t>(std::max(1u, data.info.width >> (mip - 1))), static_cast<int32_t>(std::max(1u, data.info.height >> (mip - 1))), 1};
            blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, mip, 0, 6};
            blit.dstOffsets[1] = {static_cast<int32_t>(std::max(1u, data.info.width >> mip)), static_cast<int32_t>(std::max(1u, data.info.height >> mip)), 1};
            vkCmdBlitImage(command, data.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, data.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit,
                data.info.filter == TextureFilter::Nearest ? VK_FILTER_NEAREST : VK_FILTER_LINEAR);
        }

        VkImageMemoryBarrier generatedBarriers[2]{};
        generatedBarriers[0] = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        generatedBarriers[0].image = data.image;
        generatedBarriers[0].subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, mipLevels - 1, 0, 6};
        generatedBarriers[0].oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        generatedBarriers[0].newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        generatedBarriers[0].srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
        generatedBarriers[0].dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        generatedBarriers[1] = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        generatedBarriers[1].image = data.image;
        generatedBarriers[1].subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, mipLevels - 1, 1, 0, 6};
        generatedBarriers[1].oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        generatedBarriers[1].newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        generatedBarriers[1].srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        generatedBarriers[1].dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 2, generatedBarriers);
    });
}

void VulkanGPUDevice::_UploadCubemapFace(CubemapData& data, const void* rawData, size_t size, CubemapFace face, int mipLevel, StagingPool& pool, const StagingSlice* staged){
    const uint32_t faceIndex = static_cast<uint32_t>(face);
    const uint32_t mipLevels = GetTextureMipLevels(data.info.width, data.info.height, data.info.mipmap, data.info.mipLevels);
    if(faceIndex >= 6 || mipLevel < 0 || static_cast<uint32_t>(mipLevel) >= mipLevels || size == 0) return;
    const uint32_t uploadMipLevel = static_cast<uint32_t>(mipLevel);
    const uint32_t width = std::max(1u, data.info.width >> uploadMipLevel);
    const uint32_t height = std::max(1u, data.info.height >> uploadMipLevel);

    const auto staging = staged != nullptr ? *staged : pool.Copy(rawData, size);
    immediate_submit([&](VkCommandBuffer command){
        const bool generateMips = data.info.mipmap && data.info.mipLevels == 0 && mipLevel == 0 && mipLevels > 1;
        VkImageSubresourceRange range{VK_IMAGE_ASPECT_COLOR_BIT, generateMips ? 0u : uploadMipLevel, generateMips ? mipLevels : 1u, faceIndex, 1};
        VkImageMemoryBarrier barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        barrier.image = data.image;
        barrier.subresourceRange = range;
        barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &barrier);

        VkBufferImageCopy copy{};
        copy.bufferOffset = staging.offset;
        copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, uploadMipLevel, faceIndex, 1};
        copy.imageExtent = {width, height, 1};
        vkCmdCopyBufferToImage(command, staging.buffer, data.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);

        if(generateMips){
            for(uint32_t mip = 1; mip < mipLevels; ++mip){
                VkImageMemoryBarrier mipBarrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
                mipBarrier.image = data.image;
                mipBarrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, mip - 1, 1, faceIndex, 1};
                mipBarrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
                mipBarrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
                mipBarrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
                mipBarrier.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
                vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &mipBarrier);

                VkImageBlit blit{};
                blit.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, mip - 1, faceIndex, 1};
                blit.srcOffsets[1] = {static_cast<int32_t>(std::max(1u, data.info.width >> (mip - 1))), static_cast<int32_t>(std::max(1u, data.info.height >> (mip - 1))), 1};
                blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, mip, faceIndex, 1};
                blit.dstOffsets[1] = {static_cast<int32_t>(std::max(1u, data.info.width >> mip)), static_cast<int32_t>(std::max(1u, data.info.height >> mip)), 1};
                vkCmdBlitImage(command, data.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, data.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit,
                    data.info.filter == TextureFilter::Nearest ? VK_FILTER_NEAREST : VK_FILTER_LINEAR);
            }

            std::vector<VkImageMemoryBarrier> barriers(mipLevels);
            for(uint32_t mip = 0; mip < mipLevels; ++mip){
                auto& finalBarrier = barriers[mip];
                finalBarrier = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
                finalBarrier.image = data.image;
                finalBarrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, mip, 1, faceIndex, 1};
                finalBarrier.oldLayout = mip + 1 == mipLevels ? VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL : VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
                finalBarrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
                finalBarrier.srcAccessMask = mip + 1 == mipLevels ? VK_ACCESS_TRANSFER_WRITE_BIT : VK_ACCESS_TRANSFER_READ_BIT;
                finalBarrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
            }
            vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, static_cast<uint32_t>(barriers.size()), barriers.data());
        } else {
            barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
            barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
            vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1, &barrier);
        }
    });
}

void VulkanGPUDevice::_DestroyCubemap(CubemapData& data){
    if(data.sampler) vkDestroySampler(_device, data.sampler, nullptr);
    if(data.imageView) vkDestroyImageView(_device, data.imageView, nullptr);
    if(data.image) vmaDestroyImage(_allocator, data.image, data.allocation);
    data = {};
}

void VulkanGPUDevice::_UploadTexture2D(Texture2DData& texData, const void* data, size_t size, int mipLevel, StagingPool& pool, const StagingSlice* staged){
    const uint32_t mipLevels = GetTextureMipLevels(texData.width, texData.height, texData.info.mipmap, texData.info.mipLevels);
    if(mipLevel < 0 || static_cast<uint32_t>(mipLevel) >= mipLevels || size == 0) return;
    const uint32_t uploadMipLevel = static_cast<uint32_t>(mipLevel);
    const uint32_t width = std::max(1u, texData.width >> uploadMipLevel);
    const uint32_t height = std::max(1u, texData.height >> uploadMipLevel);
    const auto staging = staged != nullptr ? *staged : pool.Copy(data, size);
    VkExtent3D extent{width, height, 1};
    immediate_submit([&](VkCommandBuffer command){
        const bool generateMips = texData.info.mipmap && texData.info.mipLevels == 0 && mipLevel == 0 && mipLevels > 1;
        VkImageSubresourceRange range{VK_IMAGE_ASPECT_COLOR_BIT, generateMips ? 0u : uploadMipLevel, generateMips ? mipLevels : 1u, 0, 1};
        VkImageMemoryBarrier barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        barrier.image = texData.image; barrier.subresourceRange = range;
        barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &barrier);
        VkBufferImageCopy copy{};
        copy.bufferOffset = staging.offset;
        copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, uploadMipLevel, 0, 1}; copy.imageExtent = extent;
        vkCmdCopyBufferToImage(command, staging.buffer, texData.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
        if(!generateMips){
            barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
            barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
            vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1, &barrier);
            return;
        }

        for(uint32_t mip = 1; mip < mipLevels; ++mip){
            VkImageMemoryBarrier mipBarrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
            mipBarrier.image = texData.image;
            mipBarrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, mip - 1, 1, 0, 1};
            mipBarrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            mipBarrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
            mipBarrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
            mipBarrier.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
            vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &mipBarrier);

            VkImageBlit blit{};
            blit.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, mip - 1, 0, 1};
            blit.srcOffsets[1] = {static_cast<int32_t>(std::max(1u, texData.width >> (mip - 1))), static_cast<int32_t>(std::max(1u, texData.height >> (mip - 1))), 1};
            blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, mip, 0, 1};
            blit.dstOffsets[1] = {static_cast<int32_t>(std::max(1u, texData.width >> mip)), static_cast<int32_t>(std::max(1u, texData.height >> mip)), 1};
            vkCmdBlitImage(command, texData.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, texData.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_LINEAR);
        }

        VkImageMemoryBarrier generatedBarriers[2]{};
        generatedBarriers[0] = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        generatedBarriers[0].image = texData.image;
        generatedBarriers[0].subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, mipLevels - 1, 0, 1};
        generatedBarriers[0].oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        generatedBarriers[0].newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        generatedBarriers[0].srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
        generatedBarriers[0].dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        generatedBarriers[1] = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        generatedBarriers[1].image = texData.image;
        generatedBarriers[1].subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, mipLevels - 1, 1, 0, 1};
        generatedBarriers[1].oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        generatedBarriers[1].newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        generatedBarriers[1].srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        generatedBarriers[1].dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 2, generatedBarriers);
    });
    if(uploadMipLevel == 0) texData.baseMipInitialized = true;
}

void VulkanGPUDevice::_DestroyTexture2D(Texture2DData& data){
    Assert(data.sampler != VK_NULL_HANDLE);
    Assert(data.imageView != VK_NULL_HANDLE);
    Assert(data.image != VK_NULL_HANDLE);

    if(data.imguiDescriptor != VK_NULL_HANDLE) ImGui_ImplVulkan_RemoveTexture(data.imguiDescriptor);
    if(data.imguiView != VK_NULL_HANDLE) vkDestroyImageView(_device, data.imguiView, nullptr);
    data.imguiDescriptor = VK_NULL_HANDLE;
    data.imguiView = VK_NULL_HANDLE;
    data.baseMipInitialized = false;

    vkDestroySampler(_device, data.sampler, nullptr);
    vkDestroyImageView(_device, data.imageView, nullptr);
    vmaDestroyImage(_allocator, data.image, data.allocation);
    data.sampler = VK_NULL_HANDLE;
    data.imageView = VK_NULL_HANDLE;
    data.image = VK_NULL_HANDLE;
    data.allocation = VK_NULL_HANDLE;
} 

#pragma endregion

#pragma region BindGroupLayout
bool VulkanGPUDevice::_CreateBindGroupLayout(BindGroupLayoutData& data, const BindGroupLayoutInfo& info){
    data.info = info;

    auto Convert = [](const BindLayoutEntry& e) -> VkDescriptorSetLayoutBinding{
        VkDescriptorSetLayoutBinding entry = {};
        entry.binding = e.binding;
        entry.descriptorCount = 1;
        entry.descriptorType = GetVulkanDescriptorType(e.type);// VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        entry.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
        return entry;
    };

    std::vector<VkDescriptorSetLayoutBinding> entries;
    for(int i = 0; i < info.entriesCount; i++){
        auto& e = info.entries[i];
        
        //LogInfo("binding=%d type=%d", e.binding, static_cast<int>(e.type));
        entries.push_back(Convert(e));
    }

    VkDescriptorSetLayoutCreateInfo setinfo = {};
    setinfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    setinfo.pNext = nullptr;
    setinfo.flags = 0; //no flags
    setinfo.pBindings = entries.data();
    setinfo.bindingCount = entries.size();

    VK_CHECK(vkCreateDescriptorSetLayout(_device, &setinfo, nullptr, &data.layout));

    return true;
}

void VulkanGPUDevice::_DestroyBindGroupLayout(BindGroupLayoutData& data){
    vkDestroyDescriptorSetLayout(_device, data.layout, nullptr);
    data.layout = VK_NULL_HANDLE;
}
#pragma endregion

#pragma region BindGroup

bool VulkanGPUDevice::_CreateBindGroup(BindGroupData& data, const BindGroupInfo& info, VkDescriptorPool pool){
    //data.info = info;
    data.entries.clear();
    for(int i = 0; i < info.entriesCount; i++){
        data.entries.push_back(info.entries[i]);
    }
    BindGroupLayoutData& layoutData = bindGroupLayoutPool.Get(info.layout);

    // BindGroupInfo owns a fixed-size entries array, so allocating temporary
    // vectors here only adds heap traffic to every frame bind-group creation.
    //TODO: Optmaze this with std::vector on VulkanGPUDevice, for avoid lot of stack alloc on here
    constexpr uint32_t MaxBindGroupEntries = 64;// static_cast<uint32_t>(std::size(info.entries));
    Assert(info.entriesCount <= MaxBindGroupEntries);
    VkDescriptorBufferInfo bInfos[MaxBindGroupEntries]{};
    VkDescriptorImageInfo imageInfos[MaxBindGroupEntries]{};
    VkWriteDescriptorSet writes[MaxBindGroupEntries]{};
    
    VkDescriptorSetAllocateInfo allocInfo ={};
    allocInfo.pNext = nullptr;
    allocInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    allocInfo.descriptorPool = pool;
    allocInfo.descriptorSetCount = 1;
    allocInfo.pSetLayouts = &layoutData.layout;
    VK_CHECK(vkAllocateDescriptorSets(_device, &allocInfo, &data.descriptorSet));

    for(int i = 0; i < info.entriesCount; i++){
        Assert(layoutData.info.entries[i].binding == info.entries[i].binding);
        
        if(layoutData.info.entries[i].type == BindingType::UniformBuffer){
            Assert(info.entries[i].buffer != Gfx::InvalidID);
            BufferData& bufferData = bufferPool.Get(info.entries[i].buffer);

            VkDescriptorBufferInfo& binfo = bInfos[i];
            binfo = {};
            binfo.buffer = bufferData.buffer;// _frames[i].cameraBuffer._buffer;
            binfo.offset = info.entries[i].offset;
            binfo.range = info.entries[i].size;// ssizeof(GPUCameraData);

            VkWriteDescriptorSet& setWrite = writes[i];
            setWrite = {};
            setWrite.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            setWrite.pNext = nullptr;
            setWrite.dstBinding = info.entries[i].binding;
            setWrite.dstSet = data.descriptorSet;
            setWrite.descriptorCount = 1;
            setWrite.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
            setWrite.pBufferInfo = &binfo;
        } else if(layoutData.info.entries[i].type == BindingType::Texture2D){
            VkImageView imageView = VK_NULL_HANDLE;
            VkSampler sampler = VK_NULL_HANDLE; 

            if(info.entries[i].texture != InvalidID){
                Texture2DData& texData = texture2DPool.Get(info.entries[i].texture);
                imageView = texData.imageView;
                sampler = texData.sampler;
            } else if(info.entries[i].framebuffer != InvalidID){
                FramebufferData& framebufferData = framebufferPool.Get(info.entries[i].framebuffer);
                int attacment = info.entries[i].framebufferAttacement;
                imageView = attacment < 0 ? framebufferData.depthAttachment.imageView : framebufferData.colorAttachments[attacment].imageView;
                sampler = attacment < 0 ? framebufferData.depthAttachment.sampler : framebufferData.colorAttachments[attacment].sampler;
            } else {
                Assert(false);
            }

            VkDescriptorImageInfo& imageBufferInfo = imageInfos[i];
            imageBufferInfo.sampler = sampler;
            imageBufferInfo.imageView = imageView;
            imageBufferInfo.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

            VkWriteDescriptorSet& setWrite = writes[i];
            setWrite = vkinit::write_descriptor_image(
                VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 
                data.descriptorSet, 
                &imageBufferInfo, 
                info.entries[i].binding
            );
        } else if(layoutData.info.entries[i].type == BindingType::Texture2DArray){
            if(info.entries[i].textureArray != InvalidID){
                Texture2DArrayData& textureData = texture2DArrayPool.Get(info.entries[i].textureArray);
                VkDescriptorImageInfo& imageInfo = imageInfos[i];
                imageInfo.sampler = textureData.sampler;
                imageInfo.imageView = textureData.imageView;
                imageInfo.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
                writes[i] = vkinit::write_descriptor_image(VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, data.descriptorSet, &imageInfo, info.entries[i].binding);
            } else if(info.entries[i].framebuffer != InvalidID){
                FramebufferData& framebufferData = framebufferPool.Get(info.entries[i].framebuffer);
                Assert(framebufferData.layout.type == FramebufferAttachmentType::TEXTURE_2D_ARRAY);

                int attacment = info.entries[i].framebufferAttacement;
                VkDescriptorImageInfo& imageInfo = imageInfos[i];
                imageInfo.sampler = attacment < 0 ? framebufferData.depthAttachment.sampler : framebufferData.colorAttachments[attacment].sampler;
                imageInfo.imageView = attacment < 0 ? framebufferData.depthAttachment.imageView : framebufferData.colorAttachments[attacment].imageView;
                imageInfo.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
                writes[i] = vkinit::write_descriptor_image(
                    VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                    data.descriptorSet,
                    &imageInfo,
                    info.entries[i].binding
                );
            } else {
                Assert(false);
            }
        } else if(layoutData.info.entries[i].type == BindingType::TextureCube){
            if(info.entries[i].cubemap != Gfx::InvalidID){
                Assert(info.entries[i].cubemap != Gfx::InvalidID);
                CubemapData& cube = cubemapPool.Get(info.entries[i].cubemap);
                VkDescriptorImageInfo& imageInfo = imageInfos[i];
                imageInfo.sampler = cube.sampler;
                imageInfo.imageView = cube.imageView;
                imageInfo.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
                writes[i] = vkinit::write_descriptor_image(VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, data.descriptorSet, &imageInfo, info.entries[i].binding);
            } else if(info.entries[i].framebuffer != Gfx::InvalidID){
                FramebufferData& framebufferData = framebufferPool.Get(info.entries[i].framebuffer);
                Assert(framebufferData.layout.type == FramebufferAttachmentType::CUBEMAP);

                const int attachment = info.entries[i].framebufferAttacement;
                VkDescriptorImageInfo& imageInfo = imageInfos[i];
                imageInfo.sampler = attachment < 0 ? framebufferData.depthAttachment.sampler : framebufferData.colorAttachments[attachment].sampler;
                imageInfo.imageView = attachment < 0 ? framebufferData.depthAttachment.imageView : framebufferData.colorAttachments[attachment].imageView;
                imageInfo.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
                writes[i] = vkinit::write_descriptor_image(
                    VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                    data.descriptorSet,
                    &imageInfo,
                    info.entries[i].binding
                );
            } else {
                Assert(false);
            }
        } else {
            Assert(false);
        }
    }

    vkUpdateDescriptorSets(_device, info.entriesCount, writes, 0, nullptr);
    return true;
}

#pragma endregion

#pragma region Framebuffer

uint64_t HashCombineByte(uint64_t hash, uint8_t value){
    hash ^= value;
    hash *= 1099511628211ull; // FNV-1a prime
    return hash;
}

uint64_t GetFramebufferLayoutHash(const FrameBufferLayout& layout){
    uint64_t hash = 14695981039346656037ull; // FNV-1a offset basis

    // Number of color attachments
    hash = HashCombineByte(hash, layout.colorAttachmentsCount);

    // Color attachments
    for(uint32_t i = 0; i < layout.colorAttachmentsCount; ++i){
        const FramebufferAttachment& attachment = layout.colorAttachments[i];
        hash = HashCombineByte(hash, static_cast<uint8_t>(attachment.format));
    }

    // Depth attachment
    hash = HashCombineByte(hash, static_cast<uint8_t>(layout.depthAttachment.format));
    hash = HashCombineByte(hash, layout.samples);

    hash = HashCombineByte(hash, static_cast<uint8_t>(layout.layers));
    /*hash = HashCombineByte(hash, static_cast<uint8_t>(layout.layers >> 8));
    hash = HashCombineByte(hash, static_cast<uint8_t>(layout.layers >> 16));
    hash = HashCombineByte(hash, static_cast<uint8_t>(layout.layers >> 24));*/

    return hash;
}

VkRenderPass VulkanGPUDevice::GetOrCreate(const FrameBufferLayout& layout, bool clean){
    uint64_t hash = GetFramebufferLayoutHash(layout);
    for(int i = 0; i < renderPasses.size(); i++){
        if(renderPasses[i].hash == hash && renderPasses[i].clean == clean) return renderPasses[i].renderPass;
    }

    uint32_t newId = renderPasses.size();
    RenderPasses pass = {};
    pass.hash = hash;
    pass.id = newId;
    pass.clean = clean;
    pass.renderPass = CreateRenderPass(_device, layout, clean);
    renderPasses.push_back(pass);
    return pass.renderPass;
}

bool VulkanGPUDevice::_CreateFramebuffer(FramebufferData& data, const FrameBufferCreateInfo& info){
    #undef max
    if(!IsValidFramebufferCreateInfo(info)) return false;
    //VulkanFramebuffer result{};

    data.width = info.width;
    data.height = info.height;
    data.layout = info.layout;

    const FrameBufferLayout& layout = info.layout;
    const uint32_t layerCount = layout.type == FramebufferAttachmentType::CUBEMAP ? 6u :
        layout.type == FramebufferAttachmentType::TEXTURE_2D_ARRAY ? math::max<uint8_t>(1u, layout.layers) : 1u;
    if(layout.type == FramebufferAttachmentType::CUBEMAP) Assert(info.width == info.height);

    VkRenderPass pass = VK_NULL_HANDLE;

    // ------------------------------------------------------------
    // Render pass
    // ------------------------------------------------------------
    data.renderPass = GetOrCreate(layout);

    // ------------------------------------------------------------
    // Color attachments
    // ------------------------------------------------------------
    data.colorAttachments.resize(layout.colorAttachmentsCount);

    for(uint32_t i = 0; i < layout.colorAttachmentsCount; ++i){
        const FramebufferAttachment& attachment = layout.colorAttachments[i];

        auto& vkAttachment = data.colorAttachments[i];

        VkFormat format = ToVkColorFormat(attachment.format);

        VkImageCreateInfo imageInfo{};
        imageInfo.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
        imageInfo.imageType = VK_IMAGE_TYPE_2D;
        imageInfo.format = format;
        imageInfo.extent.width = info.width;
        imageInfo.extent.height = info.height;
        imageInfo.extent.depth = 1;
        imageInfo.mipLevels = info.mipLevels;
        imageInfo.arrayLayers = layerCount;
        if(layout.type == FramebufferAttachmentType::CUBEMAP)
            imageInfo.flags = VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT;
        imageInfo.samples = ToVkSampleCount(layout.samples);
        imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
        imageInfo.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT |
            VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        //VK_CHECK(vkCreateImage(_device, &imageInfo, nullptr, &vkAttachment.image));

        // Allocate memory here...
        // vkGetImageMemoryRequirements()
        // vkAllocateMemory()
        // vkBindImageMemory()
        VmaAllocationCreateInfo dimg_allocinfo = {};
        dimg_allocinfo.usage = VMA_MEMORY_USAGE_GPU_ONLY;
        VK_CHECK(vmaCreateImage(_allocator, &imageInfo, &dimg_allocinfo, &vkAttachment.image, &vkAttachment.allocation, nullptr));

        VkImageViewCreateInfo viewInfo{};
        viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        viewInfo.image = vkAttachment.image;
        viewInfo.viewType = layout.type == FramebufferAttachmentType::CUBEMAP ? VK_IMAGE_VIEW_TYPE_CUBE :
            layout.type == FramebufferAttachmentType::TEXTURE_2D_ARRAY ? VK_IMAGE_VIEW_TYPE_2D_ARRAY : VK_IMAGE_VIEW_TYPE_2D;
        viewInfo.format = format;
        viewInfo.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        viewInfo.subresourceRange.baseMipLevel = 0;
        viewInfo.subresourceRange.levelCount = info.mipLevels;

        viewInfo.subresourceRange.baseArrayLayer = 0;
        viewInfo.subresourceRange.layerCount = layerCount;
        VK_CHECK(vkCreateImageView(_device, &viewInfo, nullptr, &vkAttachment.imageView));

        VkSamplerCreateInfo samplerInfo = CreateTextureSampler(info.filter, info.wrapping);
        samplerInfo.maxLod = static_cast<float>(info.mipLevels - 1);
        VK_CHECK(vkCreateSampler(_device, &samplerInfo, nullptr, &vkAttachment.sampler));
    }

    // ------------------------------------------------------------
    // Depth attachment
    // ------------------------------------------------------------

    if (layout.depthAttachment.format != FramebufferDepthTextureFormat::None){
        const auto& attachment = layout.depthAttachment;

        VkFormat format = ToVkDepthFormat(attachment.format);

        VkImageCreateInfo imageInfo{};
        imageInfo.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
        imageInfo.imageType = VK_IMAGE_TYPE_2D;
        imageInfo.format = format;
        imageInfo.extent.width = info.width;
        imageInfo.extent.height = info.height;
        imageInfo.extent.depth = 1;
        imageInfo.mipLevels = info.mipLevels;
        imageInfo.arrayLayers = layerCount;
        if(layout.type == FramebufferAttachmentType::CUBEMAP)
            imageInfo.flags = VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT;
        imageInfo.samples = ToVkSampleCount(layout.samples);
        imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
        imageInfo.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT |
            VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        //VK_CHECK(vkCreateImage(_device, &imageInfo, nullptr, &data.depthAttachment.image));

        // Allocate/bind memory here...
        VmaAllocationCreateInfo dimg_allocinfo = {};
        dimg_allocinfo.usage = VMA_MEMORY_USAGE_GPU_ONLY;
        VK_CHECK(vmaCreateImage(_allocator, &imageInfo, &dimg_allocinfo, &data.depthAttachment.image, &data.depthAttachment.allocation, nullptr));

        VkImageViewCreateInfo viewInfo{};
        viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        viewInfo.image = data.depthAttachment.image;
        viewInfo.viewType = layout.type == FramebufferAttachmentType::CUBEMAP ? VK_IMAGE_VIEW_TYPE_CUBE :
            layout.type == FramebufferAttachmentType::TEXTURE_2D_ARRAY ? VK_IMAGE_VIEW_TYPE_2D_ARRAY : VK_IMAGE_VIEW_TYPE_2D;
        viewInfo.format = format;
        viewInfo.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
        viewInfo.subresourceRange.baseMipLevel = 0;
        viewInfo.subresourceRange.levelCount = info.mipLevels;
        viewInfo.subresourceRange.baseArrayLayer = 0;
        viewInfo.subresourceRange.layerCount = layerCount;
        VK_CHECK(vkCreateImageView(_device, &viewInfo, nullptr, &data.depthAttachment.imageView));

        VkSamplerCreateInfo samplerInfo = CreateTextureSampler(info.filter, info.wrapping);
        samplerInfo.maxLod = static_cast<float>(info.mipLevels - 1);
        VK_CHECK(vkCreateSampler(_device, &samplerInfo, nullptr, &data.depthAttachment.sampler));
    }

    // ------------------------------------------------------------
    // VkFramebuffer
    // ------------------------------------------------------------

    const uint32_t mipCount = info.mipLevels;
    data.subresourceMipCount = mipCount;
    data.subresourceLayerCount = layerCount;

    for(uint32_t mip = 0; mip < mipCount; ++mip){
        for(uint32_t layer = 0; layer < layerCount; ++layer){
            std::vector<VkImageView> views;
            for(size_t attachmentIndex = 0; attachmentIndex < data.colorAttachments.size(); ++attachmentIndex){
                auto& attachment = data.colorAttachments[attachmentIndex];
                VkImageViewCreateInfo viewInfo{};
                viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
                viewInfo.image = attachment.image;
                viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
                viewInfo.format = ToVkColorFormat(layout.colorAttachments[attachmentIndex].format);
                viewInfo.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT,
                    mip, 1, layer, 1};
                VkImageView view = VK_NULL_HANDLE;
                VK_CHECK(vkCreateImageView(_device, &viewInfo, nullptr, &view));
                data.subresourceViews.push_back(view);
                views.push_back(view);
            }
            if(data.depthAttachment.image != VK_NULL_HANDLE){
                VkImageViewCreateInfo viewInfo{};
                viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
                viewInfo.image = data.depthAttachment.image;
                viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
                viewInfo.format = ToVkDepthFormat(layout.depthAttachment.format);
                viewInfo.subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT,
                    mip, 1, layer, 1};
                VkImageView view = VK_NULL_HANDLE;
                VK_CHECK(vkCreateImageView(_device, &viewInfo, nullptr, &view));
                data.subresourceViews.push_back(view);
                views.push_back(view);
            }

            VkFramebufferCreateInfo framebufferInfo{};
            framebufferInfo.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
            framebufferInfo.renderPass = data.renderPass;
            framebufferInfo.attachmentCount = static_cast<uint32_t>(views.size());
            framebufferInfo.pAttachments = views.data();
            framebufferInfo.width = std::max(1u, info.width >> mip);
            framebufferInfo.height = std::max(1u, info.height >> mip);
            framebufferInfo.layers = 1;
            VkFramebuffer framebuffer = VK_NULL_HANDLE;
            VK_CHECK(vkCreateFramebuffer(_device, &framebufferInfo, nullptr, &framebuffer));
            data.subresourceFramebuffers.push_back(framebuffer);
        }
    }

    data.framebuffer = data.subresourceFramebuffers.front();

    return true;
}

void VulkanGPUDevice::_DestroyFramebuffer(FramebufferData& data){
    //vkDestroyFramebuffer(_device, data.framebuffer, nullptr);
    //data.framebuffer = VK_NULL_HANDLE;

    // VkFramebuffer references the attachment views,
    // so destroy it first.
    if(data.framebuffer != VK_NULL_HANDLE){
        for(VkFramebuffer framebuffer : data.subresourceFramebuffers)
            if(framebuffer != VK_NULL_HANDLE) vkDestroyFramebuffer(_device, framebuffer, nullptr);
        data.subresourceFramebuffers.clear();
        data.framebuffer = VK_NULL_HANDLE;
    }

    for(VkImageView view : data.subresourceViews)
        if(view != VK_NULL_HANDLE) vkDestroyImageView(_device, view, nullptr);
    data.subresourceViews.clear();

    // -----------------------------------------
    // Color attachments
    // -----------------------------------------

    for(auto& attachment : data.colorAttachments){
        if(attachment.imguiDescriptor != VK_NULL_HANDLE){
            ImGui_ImplVulkan_RemoveTexture(attachment.imguiDescriptor);
            attachment.imguiDescriptor = VK_NULL_HANDLE;
        }
        if(attachment.sampler != VK_NULL_HANDLE){
            vkDestroySampler(_device, attachment.sampler, nullptr);
            attachment.sampler = VK_NULL_HANDLE;
        }

        if(attachment.imageView != VK_NULL_HANDLE){
            vkDestroyImageView(_device, attachment.imageView, nullptr);
            attachment.imageView = VK_NULL_HANDLE;
        }

        if(attachment.image != VK_NULL_HANDLE){
            vmaDestroyImage(_allocator, attachment.image, attachment.allocation);
            attachment.image = VK_NULL_HANDLE;
            attachment.allocation = VK_NULL_HANDLE;
        }
    }

    data.colorAttachments.clear();

    // -----------------------------------------
    // Depth attachment
    // -----------------------------------------

    auto& depth = data.depthAttachment;

    if(depth.sampler != VK_NULL_HANDLE){
        vkDestroySampler(_device, depth.sampler, nullptr);
        depth.sampler = VK_NULL_HANDLE;
    }

    if(depth.imageView != VK_NULL_HANDLE){
        vkDestroyImageView(_device, depth.imageView, nullptr);
        depth.imageView = VK_NULL_HANDLE;
    }

    if(depth.image != VK_NULL_HANDLE){
        vmaDestroyImage(_allocator, depth.image, depth.allocation);
        depth.image = VK_NULL_HANDLE;
        depth.allocation = VK_NULL_HANDLE;
    }
}

#pragma endregion

#pragma region Device
VulkanGPUDevice::VulkanGPUDevice(VulkanPresentMode mode): presentMode(mode){
    vkInfo.apiName = GetName();
    vkInfo.version = 1;
    vkInfo.supportUniformBuffer = true;

    _windowFrameBufferLayout = {};
    _windowFrameBufferLayout.colorAttachments[0].format = FramebufferTextureFormat::RGBA8;
    _windowFrameBufferLayout.colorAttachmentsCount = 1;
    _windowFrameBufferLayout.depthAttachment.format = FramebufferDepthTextureFormat::DEPTH24_STENCIL8;
    _windowFrameBufferLayout.swapChainTarget = true;
}

void CreateAllocator(){
    VmaAllocatorCreateInfo allocatorInfo = {};
    allocatorInfo.physicalDevice = _chosenGPU;
    allocatorInfo.device = _device;
    allocatorInfo.instance = _instance;
    vmaCreateAllocator(&allocatorInfo, &_allocator);
}

void InitVulkan(){
    vkb::InstanceBuilder builder;
    auto inst_ret = builder.set_app_name("OD Engine Vulkan")
        .require_api_version(1, 1, 0)
        //.request_validation_layers(true).set_debug_callback(VulkanValidationCallback)
        .request_validation_layers(false)
        .build();

    vkb::Instance vkb_inst = inst_ret.value();
    _instance = vkb_inst.instance;
    _debug_messenger = vkb_inst.debug_messenger;

    Platform::CreateVulkanSurface(_instance, &_surface);

    vkb::PhysicalDeviceSelector selector{ vkb_inst };
    vkb::PhysicalDevice physicalDevice = selector.set_minimum_version(1, 1).set_surface(_surface).select().value();

    vkb::DeviceBuilder deviceBuilder{ physicalDevice };
    vkb::Device vkbDevice = deviceBuilder.build().value();

    _device = vkbDevice.device;
    _chosenGPU = physicalDevice.physical_device;

    _graphicsQueue = vkbDevice.get_queue(vkb::QueueType::graphics).value();
    _graphicsQueueFamily = vkbDevice.get_queue_index(vkb::QueueType::graphics).value();

    CreateAllocator();
}

void InitSwapchain(VulkanPresentMode presentMode){
    vkb::SwapchainBuilder swapchainBuilder{ _chosenGPU, _device, _surface };
    vkb::Swapchain vkbSwapchain = swapchainBuilder
        //.use_default_format_selection()
        .set_desired_format({ VK_FORMAT_B8G8R8A8_UNORM, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR})
        .set_desired_present_mode(presentMode == VulkanPresentMode::VSync
            ? VK_PRESENT_MODE_FIFO_KHR
            : VK_PRESENT_MODE_IMMEDIATE_KHR)
        .add_image_usage_flags(VK_IMAGE_USAGE_TRANSFER_DST_BIT)
        .set_desired_extent(_windowExtent.width, _windowExtent.height)
        .build()
        .value();

    _swapchain = vkbSwapchain.swapchain;
    _swapchainImages = vkbSwapchain.get_images().value();
    _swapchainImageViews = vkbSwapchain.get_image_views().value();
    _swapchainImageFormat = vkbSwapchain.image_format;
}

void DestroyRenderSemaphores(){
    for(VkSemaphore semaphore : _renderSemaphores){
        if(semaphore != VK_NULL_HANDLE)
            vkDestroySemaphore(_device, semaphore, nullptr);
    }
    _renderSemaphores.clear();
}

void InitRenderSemaphores(){
    VkSemaphoreCreateInfo semaphoreCreateInfo{};
    semaphoreCreateInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;

    _renderSemaphores.resize(_swapchainImages.size());
    for(VkSemaphore& semaphore : _renderSemaphores)
        VK_CHECK(vkCreateSemaphore(_device, &semaphoreCreateInfo, nullptr, &semaphore));
}

FramebufferDepthTextureFormat FindSupportedWindowDepthFormat(){
    const FramebufferDepthTextureFormat candidates[] = {
        FramebufferDepthTextureFormat::DEPTH32F_STENCIL8,
        FramebufferDepthTextureFormat::DEPTH24_STENCIL8,
        FramebufferDepthTextureFormat::DEPTH_COMPONENT32F,
        FramebufferDepthTextureFormat::DEPTH_COMPONENT16
    };

    for(const auto candidate : candidates){
        VkFormatProperties properties{};
        vkGetPhysicalDeviceFormatProperties(_chosenGPU, ToVkDepthFormat(candidate), &properties);
        if((properties.optimalTilingFeatures & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT) != 0)
            return candidate;
    }

    Assert(false && "No supported Vulkan depth format found");
    return FramebufferDepthTextureFormat::None;
}

void InitWindowDepthBuffer(){
    _windowFrameBufferLayout.depthAttachment.format = FindSupportedWindowDepthFormat();

    VkImageCreateInfo imageInfo{};
    imageInfo.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    imageInfo.imageType = VK_IMAGE_TYPE_2D;
    imageInfo.format = ToVkDepthFormat(_windowFrameBufferLayout.depthAttachment.format);
    imageInfo.extent = { _windowExtent.width, _windowExtent.height, 1 };
    imageInfo.mipLevels = 1;
    imageInfo.arrayLayers = 1;
    imageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
    imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
    imageInfo.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;

    VmaAllocationCreateInfo allocationInfo{};
    allocationInfo.usage = VMA_MEMORY_USAGE_GPU_ONLY;
    VK_CHECK(vmaCreateImage(_allocator, &imageInfo, &allocationInfo, &_windowDepthImage, &_windowDepthAllocation, nullptr));

    const bool hasStencil = _windowFrameBufferLayout.depthAttachment.format == FramebufferDepthTextureFormat::DEPTH24_STENCIL8 ||
        _windowFrameBufferLayout.depthAttachment.format == FramebufferDepthTextureFormat::DEPTH32F_STENCIL8;
    VkImageViewCreateInfo viewInfo = vkinit::imageview_create_info(
        imageInfo.format,
        _windowDepthImage,
        VK_IMAGE_ASPECT_DEPTH_BIT | (hasStencil ? VK_IMAGE_ASPECT_STENCIL_BIT : 0)
    );
    VK_CHECK(vkCreateImageView(_device, &viewInfo, nullptr, &_windowDepthImageView));
}

void InitCommands(){
    VkCommandPoolCreateInfo commandPoolInfo = vkinit::command_pool_create_info(_graphicsQueueFamily, VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT);
    VK_CHECK(vkCreateCommandPool(_device, &commandPoolInfo, nullptr, &_commandPool));

    VkCommandBufferAllocateInfo cmdAllocInfo = vkinit::command_buffer_allocate_info(_commandPool, 1);
    VK_CHECK(vkAllocateCommandBuffers(_device, &cmdAllocInfo, &_mainCommandBuffer));

    //create a command pool for commands submitted to the graphics queue.
	//we also want the pool to allow for resetting of individual command buffers
	//VkCommandPoolCreateInfo commandPoolInfo = vkinit::command_pool_create_info(_graphicsQueueFamily, VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT);

	for(int i = 0; i < FRAME_OVERLAP; i++){
		VK_CHECK(vkCreateCommandPool(_device, &commandPoolInfo, nullptr, &_frames[i]._commandPool));
		//allocate the default command buffer that we will use for rendering
		VkCommandBufferAllocateInfo cmdAllocInfo = vkinit::command_buffer_allocate_info(_frames[i]._commandPool, 1);
		VK_CHECK(vkAllocateCommandBuffers(_device, &cmdAllocInfo, &_frames[i]._mainCommandBuffer));
	}

    VkCommandPoolCreateInfo uploadCommandPoolInfo = vkinit::command_pool_create_info(_graphicsQueueFamily);
	//create pool for upload context
	VK_CHECK(vkCreateCommandPool(_device, &uploadCommandPoolInfo, nullptr, &_uploadContext._commandPool));
	mainDeletionQueue.push_function([=](){ vkDestroyCommandPool(_device, _uploadContext._commandPool, nullptr); });

	//allocate the default command buffer that we will use for the instant commands
	VkCommandBufferAllocateInfo cmdAllocInfo2 = vkinit::command_buffer_allocate_info(_uploadContext._commandPool, 1);
	VK_CHECK(vkAllocateCommandBuffers(_device, &cmdAllocInfo2, &_uploadContext._commandBuffer));
}

void VulkanGPUDevice::InitDefaultRenderpass(){
    VkAttachmentDescription color_attachment = {};
    color_attachment.format = _swapchainImageFormat;
    color_attachment.samples = VK_SAMPLE_COUNT_1_BIT;
    color_attachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    color_attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    color_attachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    color_attachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    color_attachment.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    color_attachment.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;

    VkAttachmentDescription depth_attachment = {};
    depth_attachment.format = ToVkDepthFormat(_windowFrameBufferLayout.depthAttachment.format);
    depth_attachment.samples = VK_SAMPLE_COUNT_1_BIT;
    depth_attachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    depth_attachment.storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    const bool hasStencil = _windowFrameBufferLayout.depthAttachment.format == FramebufferDepthTextureFormat::DEPTH24_STENCIL8 ||
        _windowFrameBufferLayout.depthAttachment.format == FramebufferDepthTextureFormat::DEPTH32F_STENCIL8;
    depth_attachment.stencilLoadOp = hasStencil ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    depth_attachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    depth_attachment.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    depth_attachment.finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

    VkAttachmentReference color_attachment_ref = {};
    color_attachment_ref.attachment = 0;
    color_attachment_ref.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

    VkSubpassDescription subpass = {};
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount = 1;
    subpass.pColorAttachments = &color_attachment_ref;
    VkAttachmentReference depth_attachment_ref = {};
    depth_attachment_ref.attachment = 1;
    depth_attachment_ref.layout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    subpass.pDepthStencilAttachment = &depth_attachment_ref;

    VkAttachmentDescription attachments[] = { color_attachment, depth_attachment };

    VkRenderPassCreateInfo render_pass_info = {};
    render_pass_info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
    render_pass_info.attachmentCount = 2;
    render_pass_info.pAttachments = attachments;
    render_pass_info.subpassCount = 1;
    render_pass_info.pSubpasses = &subpass;

    // The overlay uses the same attachments and subpass, but loads the existing window color.
    const VkPipelineStageFlags attachmentStages = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
        VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
    const VkAccessFlags attachmentWrites = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT |
        VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    // Order both layout transitions when the scene pass is followed by the overlay.
    const VkSubpassDependency dependencies[] = {
        {VK_SUBPASS_EXTERNAL, 0, attachmentStages, attachmentStages,
            attachmentWrites, attachmentWrites | VK_ACCESS_COLOR_ATTACHMENT_READ_BIT, 0},
        {0, VK_SUBPASS_EXTERNAL, attachmentStages, attachmentStages, attachmentWrites, 0, 0}
    };
    render_pass_info.dependencyCount = 2;
    render_pass_info.pDependencies = dependencies;

    VK_CHECK(vkCreateRenderPass(_device, &render_pass_info, nullptr, &_renderPass));
    attachments[0].loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
    attachments[0].initialLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    VK_CHECK(vkCreateRenderPass(_device, &render_pass_info, nullptr, &windowOverlayRenderPass));

    RenderPasses pass = {};
    pass.hash = GetFramebufferLayoutHash(_windowFrameBufferLayout);
    pass.id = renderPasses.size();
    pass.clean = true;
    pass.renderPass = _renderPass;
    renderPasses.push_back(pass);
}

void VulkanGPUDevice::InitFramebuffers(){
    VkFramebufferCreateInfo fb_info = {};
    fb_info.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
    fb_info.renderPass = _renderPass;
    fb_info.attachmentCount = 2;
    fb_info.width = _windowExtent.width;
    fb_info.height = _windowExtent.height;
    fb_info.layers = 1;

    const uint32_t swapchain_imagecount = _swapchainImages.size();
    _framebuffers.resize(swapchain_imagecount);

    for(size_t i = 0; i < swapchain_imagecount; i++){
        VkImageView attachments[] = { _swapchainImageViews[i], _windowDepthImageView };
        fb_info.pAttachments = attachments;
        VK_CHECK(vkCreateFramebuffer(_device, &fb_info, nullptr, &_framebuffers[i]));
    }
}

void init_sync_structures(){
    VkFenceCreateInfo fenceCreateInfo = {};
    fenceCreateInfo.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
    fenceCreateInfo.flags = VK_FENCE_CREATE_SIGNALED_BIT;

    VkSemaphoreCreateInfo semaphoreCreateInfo = {};
    semaphoreCreateInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;

    InitRenderSemaphores();

	for(int i = 0; i < FRAME_OVERLAP; i++){     
        VK_CHECK(vkCreateFence(_device, &fenceCreateInfo, nullptr, &_frames[i]._renderFence));
        VK_CHECK(vkCreateSemaphore(_device, &semaphoreCreateInfo, nullptr, &_frames[i]._presentSemaphore));
	}

    VkFenceCreateInfo uploadFenceCreateInfo = vkinit::fence_create_info();
	VK_CHECK(vkCreateFence(_device, &uploadFenceCreateInfo, nullptr, &_uploadContext._uploadFence));
    mainDeletionQueue.push_function([=](){ vkDestroyFence(_device, _uploadContext._uploadFence, nullptr); });
}

void VulkanGPUDevice::InitDescriptors(){

    
    //create a descriptor pool that will hold 10 uniform buffers
	std::vector<VkDescriptorPoolSize> sizes = {
		{ VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, MAX_DescriptorPoolSize },
		{ VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, MAX_DescriptorPoolSize },
		{ VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, MAX_DescriptorPoolSize },
		//add combined-image-sampler descriptor types to the pool
		{ VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, MAX_DescriptorPoolSize }
	};

	VkDescriptorPoolCreateInfo pool_info = {};
	pool_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
	pool_info.flags = 0;
	pool_info.maxSets = MAX_DescriptorPoolSize;
	pool_info.poolSizeCount = (uint32_t)sizes.size();
	pool_info.pPoolSizes = sizes.data();
	VK_CHECK(vkCreateDescriptorPool(_device, &pool_info, nullptr, &_descriptorPool));
    for(auto& frame : _frames){
        VK_CHECK(vkCreateDescriptorPool(_device, &pool_info, nullptr, &frame._descriptorPool));
    }
}

bool VulkanGPUDevice::RecreateSwapchain(bool force){
    int width = 0;
    int height = 0;
    Platform::GetFramebufferSize(&width, &height);

    // GLFW reports zero dimensions while the window is minimized. Retry on
    // the next render iteration instead of creating a zero-sized swapchain.
    if(width <= 0 || height <= 0)
        return false;

    const VkExtent2D requestedExtent{
        static_cast<uint32_t>(width),
        static_cast<uint32_t>(height)
    };
    if(!force && !NeedsSwapchainRecreation(VK_SUCCESS, _windowExtent, requestedExtent))
        return false;

    vkDeviceWaitIdle(_device);

    for(VkFramebuffer framebuffer : _framebuffers)
        vkDestroyFramebuffer(_device, framebuffer, nullptr);
    _framebuffers.clear();

    if(_windowDepthImageView != VK_NULL_HANDLE)
        vkDestroyImageView(_device, _windowDepthImageView, nullptr);
    if(_windowDepthImage != VK_NULL_HANDLE)
        vmaDestroyImage(_allocator, _windowDepthImage, _windowDepthAllocation);
    _windowDepthImageView = VK_NULL_HANDLE;
    _windowDepthImage = VK_NULL_HANDLE;
    _windowDepthAllocation = VK_NULL_HANDLE;

    DestroyRenderSemaphores();
    for(VkImageView imageView : _swapchainImageViews)
        vkDestroyImageView(_device, imageView, nullptr);
    _swapchainImageViews.clear();
    _swapchainImages.clear();
    if(_swapchain != VK_NULL_HANDLE)
        vkDestroySwapchainKHR(_device, _swapchain, nullptr);
    _swapchain = VK_NULL_HANDLE;

    _windowExtent = requestedExtent;
    InitSwapchain(presentMode);
    InitWindowDepthBuffer();
    InitFramebuffers();
    InitRenderSemaphores();
    return true;
}

void VulkanGPUDevice::Cleanup(){
    if(!_isInitialized) return;

    SyncSingleThreadData();
    glslang::FinalizeProcess();
    vkDeviceWaitIdle(_device);

    ImGuiShutdown();

    mainDeletionQueue.flush();

    vkDestroyCommandPool(_device, _commandPool, nullptr);
    vkDestroyDescriptorPool(_device, _descriptorPool, nullptr);
    for(auto& frame : _frames){
        vkDestroyDescriptorPool(_device, frame._descriptorPool, nullptr);
        frame._descriptorPool = VK_NULL_HANDLE;
    }
    if(imguiDescriptorPool != VK_NULL_HANDLE){
        vkDestroyDescriptorPool(_device, imguiDescriptorPool, nullptr);
        imguiDescriptorPool = VK_NULL_HANDLE;
    }

    bufferPool.ForEach([&](uint32_t id, BufferData& data){
        if(data.buffer != VK_NULL_HANDLE){
            vmaDestroyBuffer(_allocator, data.buffer, data.allocation);
            data.buffer = VK_NULL_HANDLE;
        }
    });

    pipelinePool.ForEach([&](uint32_t id, PipelineData& data){
        _DestroyPipeline(data);
    });

    bindGroupLayoutPool.ForEach([&](uint32_t id, BindGroupLayoutData& data){ 
        if(data.layout != VK_NULL_HANDLE){
            vkDestroyDescriptorSetLayout(_device, data.layout, nullptr);
            data.layout = VK_NULL_HANDLE;
        }
    });

    texture2DPool.ForEach([&](uint32_t id, Texture2DData& data){
        if(data.image == VK_NULL_HANDLE) return;
        _DestroyTexture2D(data);
    });
    texture2DArrayPool.ForEach([&](uint32_t, Texture2DArrayData& data){ if(data.image != VK_NULL_HANDLE) _DestroyTexture2DArray(data); });

    cubemapPool.ForEach([&](uint32_t id, CubemapData& data){
        if(data.image == VK_NULL_HANDLE) return;
        _DestroyCubemap(data);
    });

    framebufferPool.ForEach([&](uint32_t id, FramebufferData& data){
        if(data.framebuffer == VK_NULL_HANDLE) return;
        _DestroyFramebuffer(data);
    });

    //vkDestroyCommandPool(_device, _commandPool, nullptr);

    for(size_t i = 0; i < _swapchainImages.size(); i++){
        vkDestroySemaphore(_device, _renderSemaphores[i], nullptr);
    }

    for(auto& i: _frames){
        vkDestroyFence(_device, i._renderFence, nullptr);
        vkDestroySemaphore(_device, i._presentSemaphore, nullptr);
        vkDestroyCommandPool(_device, i._commandPool, nullptr);
    }

    vkDestroySwapchainKHR(_device, _swapchain, nullptr);
    vkDestroyRenderPass(_device, windowOverlayRenderPass, nullptr);
    vkDestroyRenderPass(_device, _renderPass, nullptr);

    for(size_t i = 0; i < _framebuffers.size(); i++){
        vkDestroyFramebuffer(_device, _framebuffers[i], nullptr);
        vkDestroyImageView(_device, _swapchainImageViews[i], nullptr);
    }

    vkDestroyImageView(_device, _windowDepthImageView, nullptr);
    vmaDestroyImage(_allocator, _windowDepthImage, _windowDepthAllocation);
    _windowDepthImageView = VK_NULL_HANDLE;
    _windowDepthImage = VK_NULL_HANDLE;
    _windowDepthAllocation = VK_NULL_HANDLE;

    for(auto& i: renderPasses){
        if(i.renderPass == VK_NULL_HANDLE) continue;
        if(i.renderPass == _renderPass) continue;
        vkDestroyRenderPass(_device, i.renderPass, nullptr);
    }

    for(auto& pool : stagingPools) pool.Clear();

    // All VMA-backed resources must be released before destroying the allocator.
    vmaDestroyAllocator(_allocator);

    vkDestroySurfaceKHR(_instance, _surface, nullptr);
    vkDestroyDevice(_device, nullptr);
    vkb::destroy_debug_utils_messenger(_instance, _debug_messenger);
    vkDestroyInstance(_instance, nullptr);
}

void VulkanGPUDevice::_Init(){
    LogInfo("VulkanGPUDevice::Initialize");

    _windowExtent.width = Application::ScreenWidth();
    _windowExtent.height = Application::ScreenHeight();

    InitVulkan();
    VkPhysicalDeviceProperties properties{};
    vkGetPhysicalDeviceProperties(_chosenGPU, &properties);
    // 48 is a multiple of every supported texel size, including RGB32F.
    for(auto& pool : stagingPools){
        pool.alignment = std::lcm(VkDeviceSize{48},
            std::lcm(properties.limits.nonCoherentAtomSize, properties.limits.optimalBufferCopyOffsetAlignment));
    }

    /*bufferPool.SetDestroyFunction([this](BufferData& data){ _DestroyBuffer(data); });
    texture2DPool.SetDestroyFunction([this](Texture2DData& data){ _DestroyTexture2D(data); });
    texture2DArrayPool.SetDestroyFunction([this](Texture2DArrayData& data){ _DestroyTexture2DArray(data); });
    cubemapPool.SetDestroyFunction([this](CubemapData& data){ _DestroyCubemap(data); });
    pipelinePool.SetDestroyFunction([this](PipelineData& data){ _DestroyPipeline(data); });
    bindGroupLayoutPool.SetDestroyFunction([this](BindGroupLayoutData& data){ _DestroyBindGroupLayout(data); });
    framebufferPool.SetDestroyFunction([this](FramebufferData& data){ _DestroyFramebuffer(data); });*/
    InitSwapchain(presentMode);
    InitWindowDepthBuffer();
    InitCommands();
    InitDefaultRenderpass();
    InitFramebuffers();
    init_sync_structures();
    InitDescriptors();
    ImGuiInitialize();
    _isInitialized = true;
}

void VulkanGPUDevice::_Shut(){
    LogInfo("VulkanGPUDevice::Shut");
    Cleanup();
}

void VulkanGPUDevice::ImGuiInitialize(){
    if(ImGui::GetCurrentContext() == nullptr)
        return;

    VkDescriptorPoolSize poolSize{};
    poolSize.type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    poolSize.descriptorCount = 1000;

    VkDescriptorPoolCreateInfo poolInfo{};
    poolInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    poolInfo.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
    poolInfo.maxSets = 1000;
    poolInfo.poolSizeCount = 1;
    poolInfo.pPoolSizes = &poolSize;
    VK_CHECK(vkCreateDescriptorPool(_device, &poolInfo, nullptr, &imguiDescriptorPool));

    ImGui_ImplVulkan_InitInfo initInfo{};
    initInfo.Instance = _instance;
    initInfo.PhysicalDevice = _chosenGPU;
    initInfo.Device = _device;
    initInfo.QueueFamily = _graphicsQueueFamily;
    initInfo.Queue = _graphicsQueue;
    initInfo.DescriptorPool = imguiDescriptorPool;
    initInfo.RenderPass = _renderPass;
    initInfo.MinImageCount = std::max(2u, static_cast<uint32_t>(_swapchainImages.size()));
    initInfo.ImageCount = static_cast<uint32_t>(_swapchainImages.size());
    initInfo.MSAASamples = VK_SAMPLE_COUNT_1_BIT;

    imguiInitialized = ImGui_ImplVulkan_Init(&initInfo);
    if(imguiInitialized)
        ImGui_ImplVulkan_NewFrame();
}

void VulkanGPUDevice::ImGuiNewFrame(){
    if(imguiInitialized)
        ImGui_ImplVulkan_NewFrame();
}

void VulkanGPUDevice::SubmitImGuiDrawData(void* data, ImGuiDrawDataDestroyFunction destroy){
    auto& frame = *multithreadRendererContext.simulationFrame;
    frame.RecordImGuiDrawData(data, destroy);
}

void* VulkanGPUDevice::ImGuiTexture2D(Texture2D texture){
    return multithreadRendererContext.simulationFrame->imguiImages.Texture(texture);
}

void* VulkanGPUDevice::ImGuiFramebufferColorAttachment(Framebuffer framebuffer, uint32_t attachment){
    return multithreadRendererContext.simulationFrame->imguiImages.ColorAttachment(framebuffer, attachment);
}

bool VulkanGPUDevice::ImGuiFramebufferNeedsVerticalFlip() const {
#ifdef TestDrawInverted
    return false;
#else
    // The engine uploads the same projection as OpenGL. With a positive
    // Vulkan viewport, scene +Y lands at V=1 in the attachment.
    return true;
#endif
}

void VulkanGPUDevice::ImGuiShutdown(){
    if(!imguiInitialized)
        return;

    // Release cached sets while the ImGui descriptor pool/backend still exists.
    framebufferPool.ForEach([&](uint32_t, FramebufferData& data){
        for(auto& attachment : data.colorAttachments){
            if(attachment.imguiDescriptor != VK_NULL_HANDLE)
                ImGui_ImplVulkan_RemoveTexture(attachment.imguiDescriptor);
            attachment.imguiDescriptor = VK_NULL_HANDLE;
        }
    });
    texture2DPool.ForEach([&](uint32_t, Texture2DData& data){
        if(data.imguiDescriptor != VK_NULL_HANDLE) ImGui_ImplVulkan_RemoveTexture(data.imguiDescriptor);
        data.imguiDescriptor = VK_NULL_HANDLE;
    });
    ImGui_ImplVulkan_Shutdown();
    imguiInitialized = false;
}

void VulkanGPUDevice::InitializeRendering(){
    multithreadRendererContext.StartupFrames();

    if(IsThreaded()){
        multithreadRendererContext.init = [&](){ _Init(); };
        multithreadRendererContext.shut = [&](){ _Shut(); };
        multithreadRendererContext.runRender = [&](RenderFrame& f){  
            SimpleTimer s([&](float t){ profilesGpu.push_back({"RunRender", t}); });
            RunRender(f); 
            f.Clear(); 
            //Platform::SwapBuffers(); 
        };
        multithreadRendererContext.Init();
    } else {
        _Init();
        auto& frame = *multithreadRendererContext.simulationFrame;
#ifdef TEST_NEW_CMD
        frame.renderCommands.SetImmediateExecutor(this, [](void* context, CommandBuffer::Type type, const void* payload){
            auto& device = *static_cast<VulkanGPUDevice*>(context);
            device.ExecuteRenderCommand(*device.multithreadRendererContext.simulationFrame, type, payload);
        });
#else
        frame.renderCommands.SetImmediateExecutor(this, [](void* context, const CommandBuffer::Command& cmd){
            auto& device = *static_cast<VulkanGPUDevice*>(context);
            device.ExecuteRenderCommand(*device.multithreadRendererContext.simulationFrame, cmd);
        });
#endif
#ifdef TEST_NEW_CMD
        frame.resourceCommands.SetImmediateExecutor(this, [](void* context, ResourceCommands::Type type, const void* payload){
            auto& device = *static_cast<VulkanGPUDevice*>(context);
            device.ExecuteResourceCommand(*device.multithreadRendererContext.simulationFrame, type, payload);
        });
#else
        frame.resourceCommands.SetImmediateExecutor(this, [](void* context, const ResourceCommands::Command& cmd){
            auto& device = *static_cast<VulkanGPUDevice*>(context);
            device.ExecuteResourceCommand(*device.multithreadRendererContext.simulationFrame, cmd);
        });
#endif
    }
}

void VulkanGPUDevice::Shut(){
    if(IsThreaded()){
        multithreadRendererContext.Shut();
    } else {
        SyncGpu();
        auto& frame = *multithreadRendererContext.simulationFrame;
        FinishRenderFrame(frame);
        SyncGpu();
        frame.Clear();
        _Shut();
    }
}

void VulkanGPUDevice::StartRender(){
    if(IsThreaded()){
        multithreadRendererContext.StartRender();
    } else {
        SyncSingleThreadData();
    }
}

void VulkanGPUDevice::UpdateRender(){
    if(IsThreaded()){
        {
            OD_PROFILE_SCOPE("VulkanGPUDevice::UpdateRender::WaitForRender");
            multithreadRendererContext.WaitForRender();
        }
        multithreadRendererContext.SwapRenderFrames();
        SyncSingleThreadData();
    } else {
        auto& frame = *multithreadRendererContext.simulationFrame;
        ApplyFramebufferResizes(frame);
        frame.DrawImGuiOverlay();
        if(!renderState.attemptedAcquire) BeginRenderCommands();
        if(renderState.commandBuffer != VK_NULL_HANDLE) InitializeResizedFramebuffers(frame);
        FinishRenderFrame(frame);
        frame.Clear();
    }
}

CommandBuffer* VulkanGPUDevice::GetCommandBuffer(){
    return &multithreadRendererContext.simulationFrame->renderCommands; 
}

FrameBufferLayout VulkanGPUDevice::GetWindowFrameBufferLayout(){ 
    return _windowFrameBufferLayout; 
}

void VulkanGPUDevice::RunRender(RenderFrame& frame){
    ApplyFramebufferResizes(frame);
    SimpleTimer commandTimer([&](float t){ profilesGpu.push_back({"RecordAndPrepare", t}); });
    VK_CHECK(vkResetDescriptorPool(_device, get_current_frame()._descriptorPool, 0));
    {
        SimpleTimer timer([&](float t){ profilesGpu.push_back({"ResourceCommands", t}); });
#ifdef TEST_NEW_CMD
        frame.resourceCommands.commands.ForEach([&](ResourceCommands::Type type, const void* payload){
            ExecuteResourceCommand(frame, type, payload);
        });
#else
        for(const auto& cmd : frame.resourceCommands.commands) ExecuteResourceCommand(frame, cmd);
#endif
    }

    {
        SimpleTimer timer([&](float t){ profilesGpu.push_back({"FlushUploads", t}); });
        flush_pending_buffer_uploads();
        GetStagingPool(frame).Reset();
    }
    BeginRenderCommands();
    if(renderState.commandBuffer != VK_NULL_HANDLE){
        InitializeResizedFramebuffers(frame);
        SimpleTimer timer([&](float t){ profilesGpu.push_back({"RecordCommands", t}); });
        ReplayRenderCommands(frame, frame.renderCommands);
    }
    commandTimer.Stop();
    FinishRenderFrame(frame);
}

void VulkanGPUDevice::ReplayRenderCommands(RenderFrame& frame, const CommandBuffer& commands){
#ifdef TEST_NEW_CMD
    commands.commands.ForEach([&](CommandBuffer::Type type, const void* payload){
        ExecuteRenderCommand(frame, type, payload);
    });
#else
    for(const auto& cmd : commands.commands) ExecuteRenderCommand(frame, cmd);
#endif
}

#ifdef TEST_NEW_CMD
void VulkanGPUDevice::ExecuteResourceCommand(RenderFrame& frame, ResourceCommands::Type type, const void* payload){
#else
void VulkanGPUDevice::ExecuteResourceCommand(RenderFrame& frame, const ResourceCommands::Command& cmd){
    const auto type = cmd.type;
#endif
    auto& stagingPool = GetStagingPool(frame);
    switch(type){
        case ResourceCommands::Type::CreateBuffer:{
            const auto& command = OD_GFX_COMMAND_FIELD(ResourceCommands, cmd, createBuffer);
            Assert(bufferPool.IsValid(command.id));
            auto& data = bufferPool.Get(command.id);
            if(!_CreateBuffer(data, command.size, command.usage, command.memory)){
                bufferPool.AddDestroyedId(command.id);
            }
            break;
        }

        case ResourceCommands::Type::UpdateBuffer: {
            const auto& command = OD_GFX_COMMAND_FIELD(ResourceCommands, cmd, updateBuffer);
            if(command.data == nullptr || command.size == 0) break;
            SyncGpu();
            Assert(bufferPool.IsValid(command.id));
            auto& bufferData = bufferPool.Get(command.id);
            _UpdatedBuffer(bufferData, command.data, command.size, stagingPool,
                static_cast<const StagingSlice*>(command.staging));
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
            SyncGpu();
            Assert(texture2DPool.IsValid(command.id));
            auto& data = texture2DPool.Get(command.id);

            if(data.info.format == ImageFormat::R8G8B8_UNORM || data.info.format == ImageFormat::R8G8B8_SRGB){
                if(command.mipLevel < 0 || static_cast<uint32_t>(command.mipLevel) >= GetTextureMipLevels(data.width, data.height, data.info.mipmap, data.info.mipLevels)) break;
                const uint32_t width = std::max(1u, data.width >> command.mipLevel);
                const uint32_t height = std::max(1u, data.height >> command.mipLevel);
                auto rgba = ConvertRGBToRGBA(static_cast<const uint8_t*>(command.data), width, height);
                _UploadTexture2D(data, rgba.data(), rgba.size(), command.mipLevel, stagingPool);
            } else {
                _UploadTexture2D(data, command.data, command.size, command.mipLevel, stagingPool,
                    static_cast<const StagingSlice*>(command.staging));
            }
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
            SyncGpu();
            Assert(texture2DArrayPool.IsValid(command.id));
            auto& data = texture2DArrayPool.Get(command.id);
            if(command.arrayElement < 0 || command.mipLevel < 0 ||
                static_cast<uint32_t>(command.arrayElement) >= data.info.arrayElements ||
                static_cast<uint32_t>(command.mipLevel) >= GetTextureMipLevels(data.info.width, data.info.height, data.info.mipmap, data.info.mipLevels)) break;
            if(data.info.format == ImageFormat::R8G8B8_UNORM || data.info.format == ImageFormat::R8G8B8_SRGB){
                const uint32_t width = std::max(1u, data.info.width >> command.mipLevel);
                const uint32_t height = std::max(1u, data.info.height >> command.mipLevel);
                auto rgba = ConvertRGBToRGBA(static_cast<const uint8_t*>(command.data), width, height);
                _UploadTexture2DArray(data, rgba.data(), rgba.size(), command.arrayElement, command.mipLevel, stagingPool);
            } else {
                _UploadTexture2DArray(data, command.data, command.size,
                    command.arrayElement, command.mipLevel, stagingPool,
                    static_cast<const StagingSlice*>(command.staging));
            }
            break;
        }
        case ResourceCommands::Type::DestroyTexture2DArray:{
            const auto& command = OD_GFX_COMMAND_FIELD(ResourceCommands, cmd, destroyTexture2DArray);
            Assert(texture2DArrayPool.IsValid(command.id));
            texture2DArrayPool.AddDestroyedId(command.id);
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
            SyncGpu();
            Assert(cubemapPool.IsValid(command.id));
            auto& data = cubemapPool.Get(command.id);
            if((data.info.format == ImageFormat::R8G8B8_UNORM || data.info.format == ImageFormat::R8G8B8_SRGB) && command.mipLevel >= 0 &&
                static_cast<uint32_t>(command.mipLevel) < GetTextureMipLevels(data.info.width, data.info.height, data.info.mipmap, data.info.mipLevels)){
                const uint32_t width = std::max(1u, data.info.width >> command.mipLevel);
                const uint32_t height = std::max(1u, data.info.height >> command.mipLevel);
                const size_t faceSize = static_cast<size_t>(width) * height * 3;
                if(command.size < faceSize * 6) break;
                std::vector<uint8_t> rgba;
                rgba.reserve(static_cast<size_t>(width) * height * 4 * 6);
                for(uint32_t face = 0; face < 6; ++face){
                    auto converted = ConvertRGBToRGBA(static_cast<const uint8_t*>(command.data) + face * faceSize, width, height);
                    rgba.insert(rgba.end(), converted.begin(), converted.end());
                }
                _UploadCubemap(data, rgba.data(), rgba.size(), command.mipLevel, stagingPool);
            } else {
                _UploadCubemap(data, command.data, command.size, command.mipLevel, stagingPool,
                    static_cast<const StagingSlice*>(command.staging));
            }
            break;
        }
        case ResourceCommands::Type::UploadCubemapFace:{
            const auto& command = OD_GFX_COMMAND_FIELD(ResourceCommands, cmd, uploadCubemapFace);
            SyncGpu();
            Assert(cubemapPool.IsValid(command.id));
            auto& data = cubemapPool.Get(command.id);
            const uint32_t faceIndex = static_cast<uint32_t>(command.face);
            if(faceIndex >= 6 || command.mipLevel < 0 ||
                static_cast<uint32_t>(command.mipLevel) >= GetTextureMipLevels(data.info.width, data.info.height, data.info.mipmap, data.info.mipLevels)) break;
            if(data.info.format == ImageFormat::R8G8B8_UNORM || data.info.format == ImageFormat::R8G8B8_SRGB){
                const uint32_t width = std::max(1u, data.info.width >> command.mipLevel);
                const uint32_t height = std::max(1u, data.info.height >> command.mipLevel);
                if(command.size < static_cast<size_t>(width) * height * 3) break;
                auto rgba = ConvertRGBToRGBA(static_cast<const uint8_t*>(command.data), width, height);
                _UploadCubemapFace(data, rgba.data(), rgba.size(), command.face, command.mipLevel, stagingPool);
            } else {
                _UploadCubemapFace(data, command.data, command.size,
                    command.face, command.mipLevel, stagingPool,
                    static_cast<const StagingSlice*>(command.staging));
            }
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
            _CreateBindGroup(data, command.info, _descriptorPool);
            break;
        }

        case ResourceCommands::Type::CreateFrameBindGroup:{
            const auto& command = OD_GFX_COMMAND_FIELD(ResourceCommands, cmd, createFrameBindGroup);
            SyncGpu();
            Assert(bindGroupPool.IsValid(command.id));
            auto& data = bindGroupPool.Get(command.id);
            _CreateBindGroup(data, command.info, get_current_frame()._descriptorPool);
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

void VulkanGPUDevice::BeginRenderCommands(){
    SyncGpu();
    renderState.attemptedAcquire = true;

    int width = 0;
    int height = 0;
    Platform::GetFramebufferSize(&width, &height);
    if(width <= 0 || height <= 0) return;

    const VkExtent2D requestedExtent{static_cast<uint32_t>(width), static_cast<uint32_t>(height)};
    if(NeedsSwapchainRecreation(VK_SUCCESS, _windowExtent, requestedExtent)){
        RecreateSwapchain();
        return;
    }

    {
        SimpleTimer timer([&](float t){ profilesGpu.push_back({"AcquireImage", t}); });
        const VkResult result = vkAcquireNextImageKHR(_device, _swapchain, 1000000000,
            get_current_frame()._presentSemaphore, VK_NULL_HANDLE, &renderState.swapchainImageIndex);
        if(result == VK_ERROR_OUT_OF_DATE_KHR){
            RecreateSwapchain(true);
            return;
        }
        renderState.recreateAfterPresent = result == VK_SUBOPTIMAL_KHR;
        if(!renderState.recreateAfterPresent) VK_CHECK(result);
    }

    renderState.commandBuffer = get_current_frame()._mainCommandBuffer;
    VK_CHECK(vkResetCommandBuffer(renderState.commandBuffer, 0));
    VkCommandBufferBeginInfo beginInfo{};
    beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    VK_CHECK(vkBeginCommandBuffer(renderState.commandBuffer, &beginInfo));
}

#ifdef TEST_NEW_CMD
void VulkanGPUDevice::ExecuteRenderCommand(RenderFrame& frame, CommandBuffer::Type type, const void* payload){
#else
void VulkanGPUDevice::ExecuteRenderCommand(RenderFrame& frame, const CommandBuffer::Command& renderCmd){
    const auto type = renderCmd.type;
#endif
    ApplyFramebufferResizes(frame);
    if(!renderState.attemptedAcquire) BeginRenderCommands();
    const VkCommandBuffer cmd = renderState.commandBuffer;
    if(cmd == VK_NULL_HANDLE) return;
    InitializeResizedFramebuffers(frame);
    auto& currentPipeline = renderState.currentPipeline;
    auto& currentFramebuffer = renderState.currentFramebuffer;
    auto& skipNextEndFramebuffer = renderState.skipNextEndFramebuffer;
    auto& hasWindowRenderPass = renderState.hasWindowRenderPass;
    const auto swapchainImageIndex = renderState.swapchainImageIndex;
    if(skipNextEndFramebuffer && type != CommandBuffer::Type::EndFramebuffer) return;
    switch(type){
        // Bind groups are created by ResourceCommands.
        case CommandBuffer::Type::CreateBindGroup: break;
        case CommandBuffer::Type::Clear:{
            const auto& command = OD_GFX_COMMAND_FIELD(CommandBuffer, renderCmd, clear);
            std::vector<VkClearAttachment> clearAttachments;
            const bool hasColor = currentFramebuffer == nullptr ||
                currentFramebuffer->layout.colorAttachmentsCount > 0;
            if(HasFlag(command.flags, ClearFlags::Color) && hasColor){
                VkClearAttachment clear{};
                clear.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
                clear.colorAttachment = 0;
                clear.clearValue.color = {{
                    command.clearValue.color.x,
                    command.clearValue.color.y,
                    command.clearValue.color.z,
                    command.clearValue.color.w
                }};
                clearAttachments.push_back(clear);
            }

            const bool hasDepth = currentFramebuffer != nullptr &&
                currentFramebuffer->layout.depthAttachment.format != FramebufferDepthTextureFormat::None;
            if(HasFlag(command.flags, ClearFlags::Depth) && hasDepth){
                VkClearAttachment clear{};
                clear.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
                clear.clearValue.depthStencil.depth = command.clearValue.depth;
                clearAttachments.push_back(clear);
            }
            if(HasFlag(command.flags, ClearFlags::Stencil) && hasDepth){
                VkClearAttachment clear{};
                clear.aspectMask = VK_IMAGE_ASPECT_STENCIL_BIT;
                clear.clearValue.depthStencil.stencil = command.clearValue.stencil;
                clearAttachments.push_back(clear);
            }

            VkClearRect clearRect{};
            clearRect.rect.offset = { 0, 0 };
            clearRect.rect.extent = currentFramebuffer == nullptr
                ? _windowExtent
                : VkExtent2D{
                    std::max(1u, currentFramebuffer->width >> currentFramebuffer->activeMip),
                    std::max(1u, currentFramebuffer->height >> currentFramebuffer->activeMip)
                };
            clearRect.baseArrayLayer = 0;
            clearRect.layerCount = 1;

            if(!clearAttachments.empty())
                vkCmdClearAttachments(cmd, static_cast<uint32_t>(clearAttachments.size()), clearAttachments.data(), 1, &clearRect);
            break;
        }

        case CommandBuffer::Type::Viewport:{
            const auto& command = OD_GFX_COMMAND_FIELD(CommandBuffer, renderCmd, viewport);
            #ifdef TestDrawInverted
            VkViewport customViewport{};
            customViewport.x = static_cast<float>(command.x);
            customViewport.y = static_cast<float>(command.y) + static_cast<float>(command.h);
            customViewport.width = static_cast<float>(command.w);
            customViewport.height = -static_cast<float>(command.h);
            customViewport.minDepth = 0.0f;
            customViewport.maxDepth = 1.0f;
            vkCmdSetViewport(cmd, 0, 1, &customViewport);

            VkRect2D customScissor{};
            customScissor.offset = { static_cast<int32_t>(command.x), static_cast<int32_t>(command.y) };
            customScissor.extent = { command.w, command.h };
            vkCmdSetScissor(cmd, 0, 1, &customScissor);
            #else

            VkViewport customViewport{};
            customViewport.x = static_cast<float>(command.x);
            customViewport.y = static_cast<float>(command.y);
            customViewport.width = static_cast<float>(command.w);
            customViewport.height = static_cast<float>(command.h);
            customViewport.minDepth = 0.0f;
            customViewport.maxDepth = 1.0f;
            vkCmdSetViewport(cmd, 0, 1, &customViewport);

            VkRect2D customScissor{};
            customScissor.offset = { static_cast<int32_t>(command.x), static_cast<int32_t>(command.y) };
            customScissor.extent = { command.w, command.h };
            vkCmdSetScissor(cmd, 0, 1, &customScissor);
            #endif
            break;
        }

        case CommandBuffer::Type::Scissor:{
            const auto& command = OD_GFX_COMMAND_FIELD(CommandBuffer, renderCmd, scissor);
            VkRect2D customScissor{};
            customScissor.offset = {
                static_cast<int32_t>(command.x),
                static_cast<int32_t>(command.y)
            };
            customScissor.extent = {
                static_cast<uint32_t>(std::max(0, command.w)),
                static_cast<uint32_t>(std::max(0, command.h))
            };
            vkCmdSetScissor(cmd, 0, 1, &customScissor);
            break;
        }

        case CommandBuffer::Type::SetPipeline:{
            const auto& command = OD_GFX_COMMAND_FIELD(CommandBuffer, renderCmd, setPipeline);
            const auto& pipeData = pipelinePool.Get(command.id);
            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeData.pipeline);
            currentPipeline = command.id;
            break;
        }

        case CommandBuffer::Type::SetVertexBuffer:{
            const auto& command = OD_GFX_COMMAND_FIELD(CommandBuffer, renderCmd, setVertexBuffer);
            const auto& bufData = bufferPool.Get(command.buffer);
            Assert(bufData.buffer != VK_NULL_HANDLE);
            Assert(command.buffer != InvalidID);
            //Assert(command.buffer < bufferPool.data.size());
            VkDeviceSize offsets[] = { 0 };
            vkCmdBindVertexBuffers(cmd, command.slot, 1, &bufData.buffer, offsets);
            break;
        }

        case CommandBuffer::Type::SetIndexBuffer:{
            const auto& command = OD_GFX_COMMAND_FIELD(CommandBuffer, renderCmd, setIndexBuffer);
            const auto& bufData = bufferPool.Get(command.buffer);
            vkCmdBindIndexBuffer(cmd, bufData.buffer, 0, VK_INDEX_TYPE_UINT32);
            break;
        }

        case CommandBuffer::Type::SetBindGroup:{
            const auto& command = OD_GFX_COMMAND_FIELD(CommandBuffer, renderCmd, setBindGroup);
            const BindGroupData& bindGroupData = bindGroupPool.Get(command.group);
            const PipelineData& pipelineData = pipelinePool.Get(currentPipeline);

            vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelineData.layout, command.slot, 1, &bindGroupData.descriptorSet, 0, nullptr);
            break;
        };

        case CommandBuffer::Type::Draw:{
            const auto& command = OD_GFX_COMMAND_FIELD(CommandBuffer, renderCmd, draw);
            vkCmdDraw(cmd, command.vertexCount, 1, 0, 0);
            break;
        }

        case CommandBuffer::Type::DrawIndexed:{
            const auto& command = OD_GFX_COMMAND_FIELD(CommandBuffer, renderCmd, drawIndexed);
            vkCmdDrawIndexed(cmd, command.indexCount, 1, 0, 0, 0);
            break;
        }

        case CommandBuffer::Type::DrawInstanced:{
            const auto& command = OD_GFX_COMMAND_FIELD(CommandBuffer, renderCmd, drawInstanced);
            vkCmdDraw(cmd, command.vertexCount, command.count, 0, 0);
            break;
        }

        case CommandBuffer::Type::DrawIndexedInstanced:{
            const auto& command = OD_GFX_COMMAND_FIELD(CommandBuffer, renderCmd, drawIndexedInstanced);
            vkCmdDrawIndexed(cmd, command.indexCount, command.count, 0, 0, 0);
            break;
        }

        case CommandBuffer::Type::BeginFramebuffer:{
            const auto& command = OD_GFX_COMMAND_FIELD(CommandBuffer, renderCmd, beginFramebuffer);
            if(!framebufferPool.IsValid(command.framebuffer)){
                LogWarning("Ignoring BeginFramebuffer for a destroyed framebuffer (id=%u)", command.framebuffer);
                skipNextEndFramebuffer = true;
                break;
            }
            auto& data = framebufferPool.Get(command.framebuffer);
            const auto& layout = data.layout;

            const uint32_t layerCount = data.subresourceLayerCount;
            const uint32_t layer = command.layer;
            const uint32_t mip = command.mip;
            bool clean = command.clean;
            Assert(layerCount != 0);
            Assert(data.subresourceMipCount != 0);
            Assert(layer < layerCount);
            Assert(mip < data.subresourceMipCount);
            const size_t framebufferIndex = static_cast<size_t>(mip) * layerCount + layer;
            if(layer >= layerCount || mip >= data.subresourceMipCount || framebufferIndex >= data.subresourceFramebuffers.size()){
                LogError("Vulkan framebuffer subresource index out of range: mip=%u, layer=%u, mipCount=%u, layerCount=%u, framebufferCount=%zu",
                    mip, layer, data.subresourceMipCount, layerCount, data.subresourceFramebuffers.size());
                Assert(false);
                skipNextEndFramebuffer = true;
                break;
            }
            if(!clean && !data.contentsInitialized){
                LogWarning("Vulkan BeginFramebuffer requested LOAD before framebuffer contents were initialized; using CLEAR."); //TODO: Maybe i can remove this warning later
                clean = true;
            }
            data.activeLayer = layer;
            data.activeMip = mip;

            currentFramebuffer = &data;

            // ------------------------------------------------------------
            // Transition framebuffer attachments to attachment layouts
            // ------------------------------------------------------------

            std::vector<VkImageMemoryBarrier> barriers;

            // Descriptor views expose the complete array/cubemap. On the
            // first pass, transition the complete view to attachment layout;
            // later passes transition only the selected slice/mip.
            if(!data.contentsInitialized){
                auto addInitialBarrier = [&](VulkanFramebufferAttachment& attachment, VkImageAspectFlags aspect, uint32_t mipLevels){
                    if(attachment.image == VK_NULL_HANDLE) return;
                    VkImageMemoryBarrier barrier{};
                    barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
                    barrier.dstAccessMask = aspect == VK_IMAGE_ASPECT_COLOR_BIT
                        ? VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT
                        : VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
                    barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
                    barrier.newLayout = aspect == VK_IMAGE_ASPECT_COLOR_BIT
                        ? VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL
                        : VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
                    barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                    barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                    barrier.image = attachment.image;
                    barrier.subresourceRange = {aspect, 0, mipLevels, 0, layerCount};
                    barriers.push_back(barrier);
                };
                for(uint32_t i = 0; i < layout.colorAttachmentsCount; ++i)
                    addInitialBarrier(data.colorAttachments[i], VK_IMAGE_ASPECT_COLOR_BIT, data.subresourceMipCount);
                if(layout.depthAttachment.format != FramebufferDepthTextureFormat::None)
                    addInitialBarrier(data.depthAttachment, VK_IMAGE_ASPECT_DEPTH_BIT, data.subresourceMipCount);
            }

            // Color attachments (the first pass already transitioned all
            // subresources above).
            for(uint32_t i = 0; i < layout.colorAttachmentsCount && data.contentsInitialized; ++i){
                auto& attachment = data.colorAttachments[i];

                VkImageMemoryBarrier barrier{};
                barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
                if(data.contentsInitialized || !barriers.empty()){
                    // Previous usage was shader read.
                    barrier.srcAccessMask = VK_ACCESS_SHADER_READ_BIT;
                    barrier.oldLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
                } else {
                    // First usage.
                    barrier.srcAccessMask = 0;
                    barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
                }
                barrier.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
                barrier.newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
                barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                barrier.image = attachment.image;
                barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
                barrier.subresourceRange.baseMipLevel = mip;
                barrier.subresourceRange.levelCount = 1;
                barrier.subresourceRange.baseArrayLayer = layer;
                barrier.subresourceRange.layerCount = 1;
                barriers.push_back(barrier);
            }

            // Depth attachment
            if(layout.depthAttachment.format != FramebufferDepthTextureFormat::None && data.contentsInitialized){
                auto& attachment = data.depthAttachment;

                VkImageMemoryBarrier barrier{};
                barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
                if(data.contentsInitialized || !barriers.empty()){
                    barrier.srcAccessMask = VK_ACCESS_SHADER_READ_BIT;
                    barrier.oldLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
                } else {
                    barrier.srcAccessMask = 0;
                    barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
                }
                barrier.dstAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
                barrier.newLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
                barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                barrier.image = attachment.image;
                barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
                barrier.subresourceRange.baseMipLevel = mip;
                barrier.subresourceRange.levelCount = 1;
                barrier.subresourceRange.baseArrayLayer = layer;
                barrier.subresourceRange.layerCount = 1;
                barriers.push_back(barrier);
            }
            if(!barriers.empty()){
                vkCmdPipelineBarrier(
                    cmd,
                    // Source stage
                    VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                    // Destination stage
                    VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
                    VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT |
                    VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
                    0,
                    0,
                    nullptr,
                    0,
                    nullptr,
                    static_cast<uint32_t>(barriers.size()),
                    barriers.data()
                );
            }

            std::vector<VkClearValue> clearValues;

            // Color clears
            for(uint32_t i = 0; i < layout.colorAttachmentsCount; ++i){
                VkClearValue clear{};
                clear.color.float32[0] = command.clearValue.color.x;
                clear.color.float32[1] = command.clearValue.color.y;
                clear.color.float32[2] = command.clearValue.color.z;
                clear.color.float32[3] = command.clearValue.color.w;
                clearValues.push_back(clear);
            }

            // Depth clear
            if(layout.depthAttachment.format != FramebufferDepthTextureFormat::None){
                VkClearValue clear{};
                clear.depthStencil.depth = command.clearValue.depth;
                clear.depthStencil.stencil = command.clearValue.stencil;
                clearValues.push_back(clear);
            }

            VkRenderPassBeginInfo beginInfo{};
            beginInfo.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
            beginInfo.renderPass = GetOrCreate(layout, clean);
            beginInfo.framebuffer = data.subresourceFramebuffers[framebufferIndex];
            beginInfo.renderArea.offset = { 0, 0 };
            beginInfo.renderArea.extent = { std::max(1u, data.width >> mip), std::max(1u, data.height >> mip) };
            beginInfo.clearValueCount = static_cast<uint32_t>(clearValues.size());
            beginInfo.pClearValues = clearValues.data();
            vkCmdBeginRenderPass(cmd, &beginInfo, VK_SUBPASS_CONTENTS_INLINE );
            break;
        };

        case CommandBuffer::Type::BeginWindowFramebuffer:{
            const auto& command = OD_GFX_COMMAND_FIELD(CommandBuffer, renderCmd, beginWindowFramebuffer);
            const bool preserveColor = command.preserveColor && hasWindowRenderPass;
            hasWindowRenderPass = true;

            VkClearValue clearValues[2]{};
            clearValues[0].color = { { 1.0f, 0.0f, 0.0f, 1.0f } };
            clearValues[1].depthStencil = { 1.0f, 0 };

            VkRenderPassBeginInfo rpInfo = {};
            rpInfo.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
            rpInfo.renderPass = preserveColor ? windowOverlayRenderPass : _renderPass;
            rpInfo.renderArea.offset = { 0, 0 };
            rpInfo.renderArea.extent = _windowExtent;
            rpInfo.framebuffer = _framebuffers[swapchainImageIndex];
            rpInfo.clearValueCount = 2;
            rpInfo.pClearValues = clearValues;

            vkCmdBeginRenderPass(cmd, &rpInfo, VK_SUBPASS_CONTENTS_INLINE);

            /*VkViewport viewport{};
            viewport.x = 0.0f;
            viewport.y = static_cast<float>(_windowExtent.height); //0.0f;
            viewport.width = static_cast<float>(_windowExtent.width);
            viewport.height = -static_cast<float>(_windowExtent.height);// static_cast<float>(_windowExtent.height);
            viewport.minDepth = 0.0f;
            viewport.maxDepth = 1.0f;
            vkCmdSetViewport(cmd, 0, 1, &viewport);

            VkRect2D scissor{};
            scissor.offset = { 0, 0 };
            scissor.extent = _windowExtent;
            vkCmdSetScissor(cmd, 0, 1, &scissor);*/
            break;
        }

        case CommandBuffer::Type::BlitFramebuffer:{
            const auto& command = OD_GFX_COMMAND_FIELD(CommandBuffer, renderCmd, blitFramebuffer);
            if(!framebufferPool.IsValid(command.src)){
                LogWarning("Ignoring BlitFramebuffer for a destroyed framebuffer (id=%u)", command.src);
                skipNextEndFramebuffer = true;
                break;
            }
            Assert(framebufferPool.IsValid(command.src));
            auto& sourceFramebuffer = framebufferPool.Get(command.src);
            const bool depth = command.srcPass < 0;
            if(!depth)
                Assert(static_cast<uint32_t>(command.srcPass) < sourceFramebuffer.colorAttachments.size());

            VulkanFramebufferAttachment& source = depth
                ? sourceFramebuffer.depthAttachment
                : sourceFramebuffer.colorAttachments[command.srcPass];
            const VkImageAspectFlags aspect = depth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT;
            const uint32_t sourceWidth = sourceFramebuffer.width;
            const uint32_t sourceHeight = sourceFramebuffer.height;

            VkImage destinationImage = VK_NULL_HANDLE;
            uint32_t destinationWidth = sourceWidth;
            uint32_t destinationHeight = sourceHeight;
            VkImageLayout destinationOldLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            VkImageMemoryBarrier destinationBarrier{};
            VulkanFramebufferAttachment* destinationAttachment = nullptr;

            if(command.dst == InvalidID){
                destinationImage = depth ? _windowDepthImage : _swapchainImages[swapchainImageIndex];
                destinationWidth = _windowExtent.width;
                destinationHeight = _windowExtent.height;
                destinationOldLayout = depth ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL : VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
            } else {
                Assert(framebufferPool.IsValid(command.dst));
                auto& destinationFramebuffer = framebufferPool.Get(command.dst);
                if(depth){
                    destinationAttachment = &destinationFramebuffer.depthAttachment;
                } else {
                    Assert(static_cast<uint32_t>(command.srcPass) < destinationFramebuffer.colorAttachments.size());
                    destinationAttachment = &destinationFramebuffer.colorAttachments[command.srcPass];
                }
                destinationImage = destinationAttachment->image;
                destinationWidth = destinationFramebuffer.width;
                destinationHeight = destinationFramebuffer.height;
                destinationOldLayout = destinationFramebuffer.contentsInitialized
                    ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL
                    : VK_IMAGE_LAYOUT_UNDEFINED;
            }

            std::vector<VkImageMemoryBarrier> barriers;
            VkImageMemoryBarrier sourceBarrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
            sourceBarrier.srcAccessMask = VK_ACCESS_SHADER_READ_BIT;
            sourceBarrier.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
            sourceBarrier.oldLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            sourceBarrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
            sourceBarrier.image = source.image;
            sourceBarrier.subresourceRange = {aspect, 0, 1, 0, 1};
            barriers.push_back(sourceBarrier);

            destinationBarrier = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
            destinationBarrier.srcAccessMask = command.dst == InvalidID || destinationOldLayout == VK_IMAGE_LAYOUT_UNDEFINED
                ? 0
                : VK_ACCESS_SHADER_READ_BIT;
            destinationBarrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
            destinationBarrier.oldLayout = destinationOldLayout;
            destinationBarrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            destinationBarrier.image = destinationImage;
            destinationBarrier.subresourceRange = {aspect, 0, 1, 0, 1};
            barriers.push_back(destinationBarrier);
            vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr,
                static_cast<uint32_t>(barriers.size()), barriers.data());

            VkImageBlit imageBlit{};
            imageBlit.srcSubresource = {aspect, 0, 0, 1};
            imageBlit.srcOffsets[1] = {static_cast<int32_t>(sourceWidth), static_cast<int32_t>(sourceHeight), 1};
            imageBlit.dstSubresource = {aspect, 0, 0, 1};
            imageBlit.dstOffsets[1] = {static_cast<int32_t>(destinationWidth), static_cast<int32_t>(destinationHeight), 1};
            vkCmdBlitImage(cmd, source.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                destinationImage, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &imageBlit, VK_FILTER_NEAREST);

            sourceBarrier.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
            sourceBarrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
            sourceBarrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
            sourceBarrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            destinationBarrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
            destinationBarrier.dstAccessMask = command.dst == InvalidID ? 0 : VK_ACCESS_SHADER_READ_BIT;
            destinationBarrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            destinationBarrier.newLayout = command.dst == InvalidID
                ? (depth ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL : VK_IMAGE_LAYOUT_PRESENT_SRC_KHR)
                : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            VkImageMemoryBarrier finalBarriers[] = {sourceBarrier, destinationBarrier};
            vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT,
                command.dst == InvalidID
                    ? VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT
                    : VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                0, 0, nullptr, 0, nullptr, 2, finalBarriers);
            if(command.dst != InvalidID)
                framebufferPool.Get(command.dst).contentsInitialized = true;
            break;
        }

        case CommandBuffer::Type::CopyTexture2D:
        case CommandBuffer::Type::CopyCubemap:{
            const bool cube = type == CommandBuffer::Type::CopyCubemap;
            const auto [sourceId, attachment, destinationId] = [&]()
                -> decltype(CommandBuffer::Command::copyTexture2D) {
                if(cube){
                    const auto& command = OD_GFX_COMMAND_FIELD(CommandBuffer, renderCmd, copyCubemap);
                    return {command.src, command.attachment, command.dst};
                }
                const auto& command = OD_GFX_COMMAND_FIELD(CommandBuffer, renderCmd, copyTexture2D);
                return command;
            }();
            Assert(framebufferPool.IsValid(sourceId));
            auto& sourceFramebuffer = framebufferPool.Get(sourceId);
            Assert(sourceFramebuffer.layout.type == (cube ? FramebufferAttachmentType::CUBEMAP : FramebufferAttachmentType::TEXTURE_2D));
            VkImage destinationImage = VK_NULL_HANDLE;
            ImageFormat destinationFormat = ImageFormat::R8_UNORM;
            uint32_t destinationWidth = 0, destinationHeight = 0, destinationMipLevels = 0;
            if(cube){
                const auto& destination = cubemapPool.Get(destinationId);
                destinationImage = destination.image; destinationFormat = destination.info.format;
                destinationWidth = destination.info.width; destinationHeight = destination.info.height;
                destinationMipLevels = GetTextureMipLevels(destinationWidth, destinationHeight, destination.info.mipmap, destination.info.mipLevels);
            } else {
                const auto& destination = texture2DPool.Get(destinationId);
                destinationImage = destination.image; destinationFormat = destination.info.format;
                destinationWidth = destination.info.width; destinationHeight = destination.info.height;
                destinationMipLevels = GetTextureMipLevels(destinationWidth, destinationHeight, destination.info.mipmap, destination.info.mipLevels);
            }
            Assert(attachment < 0 || static_cast<uint32_t>(attachment) < sourceFramebuffer.layout.colorAttachmentsCount);
            VulkanFramebufferAttachment* source = attachment < 0 ? &sourceFramebuffer.depthAttachment : &sourceFramebuffer.colorAttachments[attachment];
            const uint32_t sourceMipLevels = sourceFramebuffer.subresourceMipCount;
            Assert(sourceFramebuffer.width == destinationWidth && sourceFramebuffer.height == destinationHeight);
            Assert(sourceMipLevels == destinationMipLevels);
            ImageFormat sourceFormat = ImageFormat::R8_UNORM;
            if(attachment < 0){
                Assert(sourceFramebuffer.layout.depthAttachment.format == FramebufferDepthTextureFormat::DEPTH_COMPONENT16);
                sourceFormat = ImageFormat::DEPTH_COMPONENT16;
            } else {
                switch(sourceFramebuffer.layout.colorAttachments[attachment].format){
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
            const VkImageAspectFlags aspect = attachment < 0 ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT;
            const uint32_t layers = cube ? 6u : 1u;
            VkImageMemoryBarrier barriers[2]{};
            barriers[0] = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
            barriers[0].srcAccessMask = VK_ACCESS_SHADER_READ_BIT; barriers[0].dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
            barriers[0].oldLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL; barriers[0].newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
            barriers[0].image = source->image; barriers[0].subresourceRange = {aspect, 0, sourceMipLevels, 0, layers};
            barriers[1] = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
            barriers[1].dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT; barriers[1].oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
            barriers[1].newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL; barriers[1].image = destinationImage;
            barriers[1].subresourceRange = {aspect, 0, destinationMipLevels, 0, layers};
            vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 2, barriers);
            for(uint32_t mip = 0; mip < sourceMipLevels; ++mip){
                VkImageCopy copy{};
                copy.srcSubresource = {aspect, mip, 0, layers}; copy.dstSubresource = {aspect, mip, 0, layers};
                copy.extent = {std::max(1u, sourceFramebuffer.width >> mip), std::max(1u, sourceFramebuffer.height >> mip), 1};
                vkCmdCopyImage(cmd, source->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, destinationImage, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
            }
            barriers[0].srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT; barriers[0].dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
            barriers[0].oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL; barriers[0].newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            barriers[1].srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT; barriers[1].dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
            barriers[1].oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL; barriers[1].newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 2, barriers);
            if(!cube) texture2DPool.Get(destinationId).baseMipInitialized = true;
            break;
        }

        case CommandBuffer::Type::RenderImGui:{
            const auto& command = OD_GFX_COMMAND_FIELD(CommandBuffer, renderCmd, renderImGui);
            const uint32_t index = command.snapshotIndex;
            Assert(index < frame.imguiSnapshots.size());

            const auto& snapshot = frame.imguiSnapshots[index];
            if(snapshot.data == nullptr || !imguiInitialized)
                break;

            ImGuiNewFrame();
            ResolveImGuiImages(*static_cast<ImDrawData*>(snapshot.data), frame.imguiImages,
                [&](uint32_t framebuffer, uint32_t index) -> void* {
                    if(!framebufferPool.IsValid(framebuffer)) return nullptr;
                    auto& data = framebufferPool.Get(framebuffer);
                    if(data.layout.type != FramebufferAttachmentType::TEXTURE_2D || data.layout.samples != 1 ||
                       !data.contentsInitialized || index >= data.colorAttachments.size() ||
                       data.layout.colorAttachments[index].format == FramebufferTextureFormat::RED_INTEGER) return nullptr;
                    auto& attachment = data.colorAttachments[index];
                    if(attachment.imageView == VK_NULL_HANDLE || attachment.sampler == VK_NULL_HANDLE) return nullptr;
                    if(attachment.imguiDescriptor == VK_NULL_HANDLE)
                        attachment.imguiDescriptor = ImGui_ImplVulkan_AddTexture(
                            attachment.sampler, attachment.imageView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
                    return (ImTextureID)attachment.imguiDescriptor;
                }, [&](uint32_t texture) -> void* {
                    if(!texture2DPool.IsValid(texture)) return nullptr;
                    auto& data = texture2DPool.Get(texture);
                    if(!data.baseMipInitialized || data.info.format == ImageFormat::RED_INTEGER ||
                       GetImageAspect(data.info.format) != VK_IMAGE_ASPECT_COLOR_BIT) return nullptr;
                    if(data.imguiDescriptor == VK_NULL_HANDLE){
                        auto info = vkinit::imageview_create_info(GetImageFormat(data.info.format), data.image, VK_IMAGE_ASPECT_COLOR_BIT);
                        VK_CHECK(vkCreateImageView(_device, &info, nullptr, &data.imguiView));
                        data.imguiDescriptor = ImGui_ImplVulkan_AddTexture(data.sampler, data.imguiView,
                            VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
                    }
                    return (ImTextureID)data.imguiDescriptor;
                });
            ImGui_ImplVulkan_RenderDrawData(
                static_cast<ImDrawData*>(snapshot.data),
                cmd
            );
            break;
        }

        case CommandBuffer::Type::EndFramebuffer:{
            if(skipNextEndFramebuffer){
                skipNextEndFramebuffer = false;
                break;
            }
            vkCmdEndRenderPass(cmd);

            // Window framebuffer is handled differently.
            // It must end in PRESENT_SRC_KHR.
            if(currentFramebuffer == nullptr) break;

            FramebufferData& framebuffer = *currentFramebuffer;

            const auto& layout = framebuffer.layout;

            std::vector<VkImageMemoryBarrier> barriers;
            // ------------------------------------------------------------
            // Color attachments
            //
            // COLOR_ATTACHMENT_OPTIMAL
            //          ↓
            // SHADER_READ_ONLY_OPTIMAL
            // ------------------------------------------------------------

            for(uint32_t i = 0; i < layout.colorAttachmentsCount; ++i) {
                auto& attachment = framebuffer.colorAttachments[i];

                VkImageMemoryBarrier barrier{};
                barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
                barrier.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
                barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
                barrier.oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
                barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
                barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                barrier.image = attachment.image;
                barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
                barrier.subresourceRange.baseMipLevel = framebuffer.contentsInitialized ? framebuffer.activeMip : 0;
                barrier.subresourceRange.levelCount = framebuffer.contentsInitialized ? 1 : framebuffer.subresourceMipCount;
                barrier.subresourceRange.baseArrayLayer = framebuffer.contentsInitialized ? framebuffer.activeLayer : 0;
                barrier.subresourceRange.layerCount = framebuffer.contentsInitialized ? 1 : (layout.type == FramebufferAttachmentType::CUBEMAP ? 6u : layout.type == FramebufferAttachmentType::TEXTURE_2D_ARRAY ? math::max<uint8_t>(1u, layout.layers) : 1u);
                barriers.push_back(barrier);
                attachment.initialized = true;
            }

            // ------------------------------------------------------------
            // Depth attachment
            //
            // DEPTH_STENCIL_ATTACHMENT_OPTIMAL
            //          ↓
            // SHADER_READ_ONLY_OPTIMAL
            // ------------------------------------------------------------
            if(layout.depthAttachment.format != FramebufferDepthTextureFormat::None){
                auto& attachment = framebuffer.depthAttachment;

                VkImageMemoryBarrier barrier{};
                barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
                barrier.srcAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
                barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
                barrier.oldLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
                barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
                barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                barrier.image = attachment.image;
                barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
                barrier.subresourceRange.baseMipLevel = framebuffer.contentsInitialized ? framebuffer.activeMip : 0;
                barrier.subresourceRange.levelCount = framebuffer.contentsInitialized ? 1 : framebuffer.subresourceMipCount;
                barrier.subresourceRange.baseArrayLayer = framebuffer.contentsInitialized ? framebuffer.activeLayer : 0;
                barrier.subresourceRange.layerCount = framebuffer.contentsInitialized ? 1 : (layout.type == FramebufferAttachmentType::CUBEMAP ? 6u : layout.type == FramebufferAttachmentType::TEXTURE_2D_ARRAY ? math::max<uint8_t>(1u, layout.layers) : 1u);
                barriers.push_back(barrier);
                attachment.initialized = true;
            }
            if(!barriers.empty()){
                vkCmdPipelineBarrier(
                    cmd,
                    // Source
                    VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
                    VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT |
                    VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
                    // Destination
                    VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                    0,
                    0,
                    nullptr,
                    0,
                    nullptr,
                    static_cast<uint32_t>(barriers.size()),
                    barriers.data()
                );
            }

            currentFramebuffer = nullptr;
            framebuffer.contentsInitialized = true;
            break;
        };
    }
}

void VulkanGPUDevice::FinishRenderFrame(RenderFrame& frame){
    if(!IsThreaded()){
        SimpleTimer timer([&](float t){ profilesGpu.push_back({"FlushUploads", t}); });
        flush_pending_buffer_uploads();
        GetStagingPool(frame).Reset();
    }
    if(renderState.commandBuffer != VK_NULL_HANDLE){
        SubmitRenderCommands();
    }

    if(IsThreaded()){
        WaitForSubmittedFrame();
        RetireFrameResources(frame.resourcePostCommands);
    } else if(frameInFlight){
        // Keep this submission's destroys separate from the next frame's CPU work.
        std::swap(submittedDestroyCommands.commands, frame.resourcePostCommands.commands);
    } else {
        // A skipped frame can allocate descriptors and queue destroys without submitting.
        RetireFrameResources(frame.resourcePostCommands);
        VK_CHECK(vkResetDescriptorPool(_device, get_current_frame()._descriptorPool, 0));
    }
    renderState = {};
}

void VulkanGPUDevice::RetireFrameResources(const ResourceCommands& destroyCommands){
    for(auto id : frameBindGroups){
        bindGroupPool.AddDestroyedId(id);
    }
    frameBindGroups.clear();

#ifdef TEST_NEW_CMD
    destroyCommands.commands.ForEach([&](ResourceCommands::Type type, const void* payload){
        ExecuteDestroyCommand(type, payload);
    });
#else
    for(const auto& cmd : destroyCommands.commands) ExecuteDestroyCommand(cmd);
#endif
}

void VulkanGPUDevice::SyncGpu(){
    if(IsThreaded() || !frameInFlight) return;

    WaitForSubmittedFrame();
    // Creating a frame bind group also enters SyncGpu before it can add to this list.
    RetireFrameResources(submittedDestroyCommands);
    submittedDestroyCommands.Clear();
    VK_CHECK(vkResetDescriptorPool(_device, get_current_frame()._descriptorPool, 0));
}

void VulkanGPUDevice::SubmitRenderCommands(){
    const VkCommandBuffer cmd = renderState.commandBuffer;
    const uint32_t swapchainImageIndex = renderState.swapchainImageIndex;
    if(!renderState.hasWindowRenderPass){
        VkClearValue clearValues[2]{};
        clearValues[0].color = {{0.0f, 0.0f, 0.0f, 1.0f}};
        clearValues[1].depthStencil = {1.0f, 0};
        VkRenderPassBeginInfo pass{};
        pass.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
        pass.renderPass = _renderPass;
        pass.renderArea.extent = _windowExtent;
        pass.framebuffer = _framebuffers[swapchainImageIndex];
        pass.clearValueCount = 2;
        pass.pClearValues = clearValues;
        vkCmdBeginRenderPass(cmd, &pass, VK_SUBPASS_CONTENTS_INLINE);
        vkCmdEndRenderPass(cmd);
    }
    VK_CHECK(vkEndCommandBuffer(cmd));

    SimpleTimer submitTimer([&](float t){ profilesGpu.push_back({"SubmitAndPresent", t}); });
    auto& frame = get_current_frame();
    const VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    const VkSemaphore renderSemaphore = _renderSemaphores[swapchainImageIndex];
    VkSubmitInfo submit{};
    submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    submit.pWaitDstStageMask = &waitStage;
    submit.waitSemaphoreCount = 1;
    submit.pWaitSemaphores = &frame._presentSemaphore;
    submit.signalSemaphoreCount = 1;
    submit.pSignalSemaphores = &renderSemaphore;
    submit.commandBufferCount = 1;
    submit.pCommandBuffers = &cmd;

    VK_CHECK(vkResetFences(_device, 1, &frame._renderFence));
    VK_CHECK(vkQueueSubmit(_graphicsQueue, 1, &submit, frame._renderFence));
    frameInFlight = true;

    VkPresentInfoKHR presentInfo{};
    presentInfo.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
    presentInfo.swapchainCount = 1;
    presentInfo.pSwapchains = &_swapchain;
    presentInfo.waitSemaphoreCount = 1;
    presentInfo.pWaitSemaphores = &renderSemaphore;
    presentInfo.pImageIndices = &swapchainImageIndex;

    const VkResult result = vkQueuePresentKHR(_graphicsQueue, &presentInfo);
    const bool recreate = result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_SUBOPTIMAL_KHR;
    if(!recreate) VK_CHECK(result);
    recreateAfterSubmission = recreate || renderState.recreateAfterPresent;
}

void VulkanGPUDevice::WaitForSubmittedFrame(){
    if(!frameInFlight) return;

    auto& frame = get_current_frame();
    {
        SimpleTimer timer([&](float t){ profilesGpu.push_back({"FenceWait", t}); });
        VK_CHECK(vkWaitForFences(_device, 1, &frame._renderFence, true, 1000000000));
    }
    frameInFlight = false;
    ++_frameNumber;
    if(std::exchange(recreateAfterSubmission, false)) RecreateSwapchain(true);
}

#ifdef TEST_NEW_CMD
void VulkanGPUDevice::ExecuteDestroyCommand(ResourceCommands::Type type, const void* payload){
#else
void VulkanGPUDevice::ExecuteDestroyCommand(const ResourceCommands::Command& cmd){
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
            framebuffersToInitialize.erase(command.id);
            _DestroyFramebuffer(data);
            framebufferPool.AddDestroyedId(command.id);
            break;
        }

        default: Assert(false);
    }
}

void VulkanGPUDevice::SyncSingleThreadData(){
    /*const bool hasPendingGpuDestruction =
        bufferPool.HasPendingDestroyedIds() ||
        texture2DPool.HasPendingDestroyedIds() ||
        texture2DArrayPool.HasPendingDestroyedIds() ||
        cubemapPool.HasPendingDestroyedIds() ||
        pipelinePool.HasPendingDestroyedIds() ||
        bindGroupLayoutPool.HasPendingDestroyedIds() ||
        framebufferPool.HasPendingDestroyedIds();
    if(hasPendingGpuDestruction && _device != VK_NULL_HANDLE){
        // These resources may still be referenced by the most recently submitted frame.
        VK_CHECK(vkDeviceWaitIdle(_device));
    }*/

    //VK_CHECK(vkDeviceWaitIdle(_device));

    bufferPool.SyncSingleThreadData();
    texture2DPool.SyncSingleThreadData();
    texture2DArrayPool.SyncSingleThreadData();
    cubemapPool.SyncSingleThreadData();
    pipelinePool.SyncSingleThreadData();
    bindGroupLayoutPool.SyncSingleThreadData();
    bindGroupPool.SyncSingleThreadData();
    framebufferPool.SyncSingleThreadData();

    profilesCpu.clear();
    for(auto& i :profilesGpu) profilesCpu.push_back(i);
    profilesCpu.push_back({"Multithread Running", multithreadRendererContext.runningProfileTime});
    profilesGpu.clear();
}

Pipeline VulkanGPUDevice::CreatePipeline(const char* source, PipelineInfo info){   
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

void VulkanGPUDevice::DestroyPipeline(Pipeline id){
    multithreadRendererContext.simulationFrame->resourcePostCommands.DestroyPipeline(id);
}

Buffer VulkanGPUDevice::CreateBuffer(size_t size, BufferUsage usage, BufferMemory memory){
    Assert(size > 0);

    #ifdef DONT_DEFERRED_RESOURCE_CREATION

    BufferData data;
    if(!_CreateBuffer(data, size, usage, memory)) return InvalidID;
    auto id = bufferPool.AllocId();
    bufferPool.CpuPushResource(id, data);
    if(memory == BufferMemory::GPUOnly) gpuOnlyUploadBuffers.insert(id);
    return id;

    #else

    auto id = bufferPool.AllocId();
    multithreadRendererContext.simulationFrame->resourceCommands.CreateBuffer(id, size, usage, memory);
    if(memory == BufferMemory::GPUOnly) gpuOnlyUploadBuffers.insert(id);
    return id;

    #endif
}

void VulkanGPUDevice::UpdateBufferImpl(Buffer buffer, const void* data, size_t size){
    if(data == nullptr || size == 0) return;
    auto& frame = *multithreadRendererContext.simulationFrame;
    const auto* staged = IsThreaded() && gpuOnlyUploadBuffers.find(buffer) != gpuOnlyUploadBuffers.end()
        ? GetStagingPool(frame).Stage(data, size) : nullptr;
    frame.resourceCommands.UpdatedBuffer(buffer, staged != nullptr ? staged->data : data, size, staged);
}

void VulkanGPUDevice::DestroyBuffer(Buffer id){
    gpuOnlyUploadBuffers.erase(id);
    multithreadRendererContext.simulationFrame->resourcePostCommands.DestroyBuffer(id);
}

Texture2D VulkanGPUDevice::CreateTexture2D(Texture2DInfo& info){
    #ifdef DONT_DEFERRED_RESOURCE_CREATION

    Texture2DData data;
    if(!_CreateTexture2D(data, info)) return InvalidID;
    auto id = texture2DPool.AllocId();
    texture2DPool.CpuPushResource(id, data);
    if(info.format == ImageFormat::R8G8B8_UNORM || info.format == ImageFormat::R8G8B8_SRGB) rgbTextures.insert(id);
    return id;

    #else

    auto id = texture2DPool.AllocId();
    multithreadRendererContext.simulationFrame->resourceCommands.CreateTexture2D(id, info);
    if(info.format == ImageFormat::R8G8B8_UNORM || info.format == ImageFormat::R8G8B8_SRGB) rgbTextures.insert(id);
    return id;

    #endif
}

void VulkanGPUDevice::UploadTexture2DImpl(Texture2D texture, const void* data, size_t size, int mipLevel){
    if(data == nullptr || size == 0) return;
    auto& frame = *multithreadRendererContext.simulationFrame;
    const auto* staged = IsThreaded() && rgbTextures.find(texture) == rgbTextures.end()
        ? GetStagingPool(frame).Stage(data, size) : nullptr;
    frame.resourceCommands.UploadTexture2D(texture, staged != nullptr ? staged->data : data, size, mipLevel, staged);
}

void VulkanGPUDevice::DestroyTexture2D(Texture2D tex){
    rgbTextures.erase(tex);
    multithreadRendererContext.simulationFrame->resourcePostCommands.DestroyTexture2D(tex);
}

Texture2DArray VulkanGPUDevice::CreateTexture2DArray(Texture2DArrayInfo& info){
#ifdef DONT_DEFERRED_RESOURCE_CREATION
    Texture2DArrayData data{};
    if(!_CreateTexture2DArray(data, info)) return InvalidID;
    auto id = texture2DArrayPool.AllocId();
    texture2DArrayPool.CpuPushResource(id, data);
    if(info.format == ImageFormat::R8G8B8_UNORM || info.format == ImageFormat::R8G8B8_SRGB) rgbTextureArrays.insert(id);
    return id;
#else
    auto id = texture2DArrayPool.AllocId();
    multithreadRendererContext.simulationFrame->resourceCommands.CreateTexture2DArray(id, info);
    if(info.format == ImageFormat::R8G8B8_UNORM || info.format == ImageFormat::R8G8B8_SRGB) rgbTextureArrays.insert(id);
    return id;
#endif
}

void VulkanGPUDevice::UploadTexture2DArrayImpl(Texture2DArray texture, const void* data, size_t size, int arrayElement, int mipLevel){
    if(data == nullptr || size == 0) return;
    auto& frame = *multithreadRendererContext.simulationFrame;
    const auto* staged = IsThreaded() && rgbTextureArrays.find(texture) == rgbTextureArrays.end()
        ? GetStagingPool(frame).Stage(data, size) : nullptr;
    frame.resourceCommands.UploadTexture2DArray(texture, staged != nullptr ? staged->data : data, size, arrayElement, mipLevel, staged);
}

void VulkanGPUDevice::DestroyTexture2DArray(Texture2DArray tex){
    rgbTextureArrays.erase(tex);
    multithreadRendererContext.simulationFrame->resourcePostCommands.DestroyTexture2DArray(tex);
}

Cubemap VulkanGPUDevice::CreateCubemap(CubemapInfo& info){
    #ifdef DONT_DEFERRED_RESOURCE_CREATION

    CubemapData data{};
    if(!_CreateCubemap(data, info)) return InvalidID;
    auto id = cubemapPool.AllocId();
    cubemapPool.CpuPushResource(id, data);
    if(info.format == ImageFormat::R8G8B8_UNORM || info.format == ImageFormat::R8G8B8_SRGB) rgbCubemaps.insert(id);
    return id;

    #else

    auto id = cubemapPool.AllocId();
    multithreadRendererContext.simulationFrame->resourceCommands.CreateCubemap(id, info);
    if(info.format == ImageFormat::R8G8B8_UNORM || info.format == ImageFormat::R8G8B8_SRGB) rgbCubemaps.insert(id);
    return id;

    #endif
}

void VulkanGPUDevice::UploadCubemapImpl(Cubemap cubemap, const void* data, size_t size, int mipLevel){
    if(data == nullptr || size == 0) return;
    auto& frame = *multithreadRendererContext.simulationFrame;
    const auto* staged = IsThreaded() && rgbCubemaps.find(cubemap) == rgbCubemaps.end()
        ? GetStagingPool(frame).Stage(data, size) : nullptr;
    frame.resourceCommands.UploadCubemap(cubemap, staged != nullptr ? staged->data : data, size, mipLevel, staged);
}

void VulkanGPUDevice::UploadCubemapImpl(Cubemap cubemap, const void* data, size_t size, CubemapFace face, int mipLevel){
    if(data == nullptr || size == 0) return;
    auto& frame = *multithreadRendererContext.simulationFrame;
    const auto* staged = IsThreaded() && rgbCubemaps.find(cubemap) == rgbCubemaps.end()
        ? GetStagingPool(frame).Stage(data, size) : nullptr;
    frame.resourceCommands.UploadCubemap(cubemap, staged != nullptr ? staged->data : data, size, face, mipLevel, staged);
}

void VulkanGPUDevice::DestroyCubemap(Cubemap cubemap){
    rgbCubemaps.erase(cubemap);
    multithreadRendererContext.simulationFrame->resourcePostCommands.DestroyCubemap(cubemap);
}

BindGroupLayout VulkanGPUDevice::CreateBindGroupLayout(BindGroupLayoutInfo& info){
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

void VulkanGPUDevice::DestroyBindGroupLayout(BindGroupLayout layout){
    multithreadRendererContext.simulationFrame->resourcePostCommands.DestroyBindGroupLayout(layout);
}

BindGroup VulkanGPUDevice::CreateBindGroup(BindGroupInfo& info){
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
        if(!IsThreaded()){
            ApplyFramebufferResizes(frame);
        } else {
            const auto id = bindGroupPool.AllocId();
            frame.resourceCommands.CreateBindGroup(id, info);
            return id;
        }
    }
    #ifdef DONT_DEFERRED_RESOURCE_CREATION

    BindGroupData data;
    if(!_CreateBindGroup(data, info, _descriptorPool)) return InvalidID;
    auto id = bindGroupPool.AllocId();
    bindGroupPool.CpuPushResource(id, data);
    return id;

    #else

    auto id = bindGroupPool.AllocId();
    multithreadRendererContext.simulationFrame->resourceCommands.CreateBindGroup(id, info);
    return id;

    #endif
}

BindGroup VulkanGPUDevice::CreateFrameBindGroup(BindGroupInfo& info){
    auto& frame = *multithreadRendererContext.simulationFrame;
    if(frame.TrackFramebufferBindings(info) && !IsThreaded()) ApplyFramebufferResizes(frame);
    auto id = bindGroupPool.AllocId();
    multithreadRendererContext.simulationFrame->resourceCommands.CreateFrameBindGroup(id, info);
    return id;
}

Framebuffer VulkanGPUDevice::CreateFramebuffer(FrameBufferCreateInfo& info){
    if(!IsValidFramebufferCreateInfo(info)) return InvalidID;
    #ifdef DONT_DEFERRED_RESOURCE_CREATION

    FramebufferData data;
    if(!_CreateFramebuffer(data, info)) return InvalidID;
    auto id = framebufferPool.AllocId();
    framebufferPool.CpuPushResource(id, data);
    return id;

    #else

    auto id = framebufferPool.AllocId();
    // A queued creation executes after the resize batch.
    multithreadRendererContext.simulationFrame->renderCommands.TrackFramebufferUse(id);
    multithreadRendererContext.simulationFrame->resourceCommands.CreateFramebuffer(id, info);
    return id;

    #endif
}

bool VulkanGPUDevice::ResizeFramebuffer(Framebuffer framebuffer, const FrameBufferCreateInfo& info){
    auto& frame = *multithreadRendererContext.simulationFrame;
    if(framebuffer == InvalidID || !IsValidFramebufferCreateInfo(info) ||
        frame.renderCommands.HasOpenFramebufferPass() || frame.renderCommands.HasFramebufferUse(framebuffer) ||
        persistentFramebufferBindings.find(framebuffer) != persistentFramebufferBindings.end()) return false;

    frame.framebufferResizes.insert_or_assign(framebuffer, info);
    return true;
}

void VulkanGPUDevice::DestroyFramebuffer(Framebuffer framebuffer){
    auto& frame = *multithreadRendererContext.simulationFrame;
    if(!frame.renderCommands.HasFramebufferUse(framebuffer)) frame.framebufferResizes.erase(framebuffer);
    persistentFramebufferBindings.erase(framebuffer);
    frame.resourcePostCommands.DestroyFramebuffer(framebuffer);
}

void VulkanGPUDevice::ApplyFramebufferResizes(RenderFrame& frame){
    if(frame.framebufferResizes.empty()) return;

    SyncGpu();

    for(const auto& [id, info] : frame.framebufferResizes){
        if(!framebufferPool.IsValid(id)) continue;
        framebuffersToInitialize.erase(id);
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
        framebuffersToInitialize.insert_or_assign(id, info);
    }
    frame.framebufferResizes.clear();
}

void VulkanGPUDevice::InitializeResizedFramebuffers(RenderFrame& frame){
    if(framebuffersToInitialize.empty()) return;

    CommandBuffer initialization;
    for(const auto& [id, info] : framebuffersToInitialize){
        frame.renderCommands.TrackFramebufferUse(id);
        RecordFramebufferInitialization(initialization, id, info.layout, info.mipLevels);
    }
    framebuffersToInitialize.clear();
    ReplayRenderCommands(frame, initialization);
}

std::vector<Device::Profile> VulkanGPUDevice::GetProfiles(){
    return profilesCpu;
}

#pragma endregion

}
} // namespace OD

#undef OD_GFX_COMMAND_FIELD
