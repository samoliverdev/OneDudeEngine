#include "OD/pch.h"
#include "GpuDrivenRenderer.h"
#include "RenderContext.h"
#include "OD/Core/Hash.h"
#include "OD/Core/Instrumentor.h"
#include "OD/Graphics/Graphics.h"
#include "OD/Graphics/Material.h"
#include "OD/Graphics/UniformBuffer.h"
#include "OD/Graphics/Mesh.h"
#include "OD/Graphics/ComputeBuffer.h"
#include "OD/Graphics/ComputeShader.h"
#include "OD/Graphics/GraphicsDevice.h"
#include "OD/Scene/Layers.h"
#include <ankerl/unordered_dense.h>
#include <cmath>
#include <cstring>
#include <limits>
#include <utility>
#include <map>
#include <array>

namespace OD{

namespace {
constexpr uint32_t MaxInstances = 16384;
constexpr uint32_t SkipHiZBit = 1u << 31;

struct alignas(16) Instance{
    Matrix4 model;
    Vector4 center;
    Vector4 extents;
};
static_assert(sizeof(Instance) == 96 && offsetof(Instance, center) == 64 && offsetof(Instance, extents) == 80);

struct Candidate{
    uint32_t slot;
    uint32_t command;
};
static_assert(sizeof(Candidate) == 8);

// Offsets are in matrices, shared by every camera, shadow pass and submesh.
struct BonePaletteAtlas{
    struct Entry{
        uint32_t offset = 0;
        uint64_t copiedRevision = 0;
        UniformBuffer* source = nullptr;
    };
    IResourceView<UniformBuffer>* view = ResourceManager::Get().GetAllocatorView<UniformBuffer>();
    ankerl::unordered_dense::map<uint32_t, Entry> entries;
    std::unique_ptr<ComputeBuffer> buffer;
    std::vector<uint8_t> staging;
    size_t usedBytes = 0;

    bool Register(uint32_t id){
        auto* source = view->Get(id);
        if(!source || !source->WrittenBytes() || source->WrittenBytes() > MAX_BONES * sizeof(Matrix4)) return false;
        auto it = entries.find(id);
        if(it == entries.end()){
            if(entries.size() >= MaxInstances) return false;
            it = entries.try_emplace(id).first;
        }
        if(!it->second.source) usedBytes += source->WrittenBytes();
        it->second.source = source;
        return true;
    }

    bool Sync(GraphicsDevice& device){
        if(entries.empty()) return false;
        OD_PROFILE_SCOPE("GpuDrivenRenderer::SyncBonePalettes");
        for(auto it = entries.begin(); it != entries.end();){
            if(it->second.source) ++it;
            else it = entries.erase(it);
        }
        const size_t bytes = std::exchange(usedBytes, 0);
        if(!bytes) return false;
        const bool grow = !buffer || bytes > buffer->VRamUsage();
        if(grow){
            const size_t limit = MaxInstances * MAX_BONES * sizeof(Matrix4);
            const size_t capacity = std::min(limit, std::max(bytes, buffer ? 2 * buffer->VRamUsage() : size_t(4096)));
            auto replacement = std::make_unique<ComputeBuffer>(capacity);
            if(!replacement->IsValid()){
                for(auto& [id, entry]: entries) entry.source = nullptr;
                return false;
            }
            buffer = std::move(replacement);
        }
        staging.resize(bytes);
        size_t cursor = 0;
        size_t pendingBytes = 0;
        auto flush = [&](){
            if(!pendingBytes) return;
            const size_t start = cursor - pendingBytes;
            buffer->SetData(staging.data() + start, static_cast<unsigned>(pendingBytes), static_cast<unsigned>(start));
            pendingBytes = 0;
        };
        for(auto& [id, entry]: entries){
            auto* source = std::exchange(entry.source, nullptr);
            const size_t size = source->WrittenBytes();
            const auto offset = static_cast<uint32_t>(cursor / sizeof(Matrix4));
            const bool dirty = grow || entry.offset != offset || entry.copiedRevision != source->ContentRevision();
            if(dirty && source->StagedData()){
                std::memcpy(staging.data() + cursor, source->StagedData(), size);
                pendingBytes += size;
            }else{
                flush();
                // A held pose can enter the indirect path with an existing GPU-only UBO.
                if(dirty) device.CopyUniformToStorage(*source, *buffer, cursor, size);
            }
            entry.copiedRevision = source->ContentRevision();
            entry.offset = offset;
            cursor += size;
        }
        flush();
        return true;
    }
};


}

struct GpuBatchStorage{
    struct Slot{
        uint32_t index = 0;
        bool seen = false;
    };

    struct Batch{
        Mesh* mesh = nullptr;
        Material* material = nullptr;
        Ref<SubShader> shader;
        std::vector<uint32_t> slots;
        bool checked = false;
        bool eligible = false;
        bool forwardOnly = false;
        Vector3 minBounds = Vector3Zero;
        Vector3 maxBounds = Vector3Zero;
        bool boundsValid = false;
        bool mayBeVisible = true;
        bool hiZEligible = false;
        int indexCount = 0;
        int depthPass = -1;
    };

    using SlotKey = std::pair<uint32_t, int>;
    struct BatchKey {
        uint32_t material, mesh;
        Shader::DrawType type;
        bool operator<(const BatchKey& other) const{
            return std::tie(material, type, mesh) < std::tie(other.material, other.type, other.mesh);
        }
        uint64_t variant() const { return (uint64_t(material) << 32) | uint32_t(type); }
    };
    using DrawKey = SlotKey;
    struct Source{
        const RenderData* data;
        uint32_t paletteOffset;
    };
    using Membership = std::array<uint32_t, 8>;
    using PassKey = std::array<uint64_t, 10>;

    ankerl::unordered_dense::map<SlotKey, Slot> slots;
    std::map<BatchKey, Batch> batches;
    std::map<BatchKey, Batch> shadowBatches;
    ankerl::unordered_dense::map<uint64_t, Ref<SubShader>> materialVariants;
    ankerl::unordered_dense::set<uint32_t> forwardOnlyMaterials;
    ankerl::unordered_dense::map<uint64_t, Ref<SubShader>> shadowVariants;
    ankerl::unordered_dense::set<DrawKey> shadowAccepted;
    Ref<Material> defaultShadowMaterial;
    ankerl::unordered_dense::map<uint32_t, bool> meshEligibility;
    ankerl::unordered_dense::set<DrawKey> accepted;
    std::vector<uint32_t> freeSlots;
    uint32_t nextSlot = 0;
    bool ready = false;
    bool deferred = false;
    bool layoutDirty = true;
    bool shadowLayoutDirty = true;
    bool boundsDirty = true;
    bool shadowBoundsDirty = true;
    bool visibleBatches = false;
    bool visibleShadowBatches = false;
    bool membershipValid = false;
    PassKey cachedPass{};
    std::vector<Membership> membership;
    std::vector<Source> sources;
    std::vector<size_t> lodSources;
    std::vector<bool> lodVisibility;
    std::vector<uint32_t> sourceSlots;
    std::vector<Instance> uploaded;
    std::vector<uint8_t> occluderSlots;
    std::vector<uint32_t> dirtySlots;
    std::array<Vector4, 6> lastCameraPlanes{}, lastShadowPlanes{};
    ComputeBuffer* bonePalettes = nullptr;
    IResourceView<Mesh>* meshView = nullptr;
    IResourceView<Material>* materialView = nullptr;
    std::vector<Candidate> candidates;
    std::vector<IndexedIndirectCommand> commands;
    std::vector<Candidate> shadowCandidates;
    std::vector<IndexedIndirectCommand> shadowCommands;
    Ref<ComputeShader> cullShader;
    std::array<std::unique_ptr<ComputeBuffer>, 7> buffers;
    std::vector<IndirectMeshDraw> submissions;
    GraphicsDevice* device = nullptr;

    bool Initialize(){
        meshView = ResourceManager::Get().GetAllocatorView<Mesh>();
        materialView = ResourceManager::Get().GetAllocatorView<Material>();
        cullShader = device->CreateGpuDrivenCullShader();
        if(!cullShader) return false;

        const size_t strides[] = {sizeof(Instance), sizeof(Candidate), sizeof(IndexedIndirectCommand), sizeof(uint32_t),
            sizeof(Candidate), sizeof(IndexedIndirectCommand), sizeof(uint32_t)};
        for(size_t i = 0; i < buffers.size(); ++i){
            buffers[i] = std::make_unique<ComputeBuffer>(MaxInstances * strides[i]);
            if(!buffers[i]->IsValid()) return false;
        }
        return true;
    }

    bool ResolveResources(const BatchKey& key, Batch& batch){
        batch.material = materialView->Get(key.material);
        batch.mesh = meshView->Get(key.mesh);
        if(batch.material && batch.mesh) return true;
        batch.shader.reset();
        return false;
    }

    bool CheckEligibility(const BatchKey& key, Batch& batch){
        if(!ResolveResources(key, batch)) return false;
        auto [meshCheck, newMesh] = meshEligibility.try_emplace(key.mesh, false);
        if(newMesh) meshCheck->second = device->CanDrawGpuDrivenMesh(*batch.mesh);
        if(!meshCheck->second){
            batch.shader.reset();
            batch.hiZEligible = false;
            return false;
        }
        auto [variant, newMaterial] = materialVariants.try_emplace(key.variant());
        if(newMaterial && batch.material->GetShader()){
            static const auto forwardOnly = Hash::StringToHash("ForwardOnly");
            const auto& tags = batch.material->TagsHash();
            const bool needsForward = std::find(tags.begin(), tags.end(), forwardOnly) != tags.end();
            if(needsForward) forwardOnlyMaterials.emplace(key.material);
            auto shader = device->ResolveIndirectShader(*batch.material, batch.material->MainPass(),
                deferred && !needsForward ? "Deferred" : "Forward", key.type);
            if(shader && !shader->IsBlend()) variant->second = std::move(shader);
        }
        batch.shader = variant->second;
        batch.forwardOnly = deferred && forwardOnlyMaterials.find(key.material) != forwardOnlyMaterials.end();
        batch.hiZEligible = batch.shader && batch.shader->supportsHiZOcclusion && !batch.forwardOnly &&
            (batch.shader->GetDepthTest() == DepthTest::LESS || batch.shader->GetDepthTest() == DepthTest::LESS_EQUAL);
        return batch.shader != nullptr;
    }

    bool CheckShadowEligibility(const BatchKey& key, Batch& batch){
        if(!ResolveResources(key, batch)) return false;
        auto [meshCheck, newMesh] = meshEligibility.try_emplace(key.mesh, false);
        if(newMesh) meshCheck->second = device->CanDrawGpuDrivenMesh(*batch.mesh);
        if(!meshCheck->second){
            batch.shader.reset();
            return false;
        }
        auto [variant, newMaterial] = shadowVariants.try_emplace(key.variant());
        if(newMaterial){
            variant->second = device->ResolveIndirectShader(*batch.material, batch.material->DepthPass(), nullptr, key.type);
        }
        batch.shader = variant->second;
        return batch.shader != nullptr;
    }

    void UpdateInstance(uint32_t slot, const RenderData& data, uint32_t paletteOffset, bool newSlot){
        const Instance instance{data.targetMatrix, Vector4(data.aabb.center, data.HasFlag(RenderData::AlwaysDraw) ? 1.f : 0.f), Vector4(data.aabb.extents, static_cast<float>(paletteOffset))};
        if(newSlot && slot == uploaded.size()) uploaded.emplace_back();
        if(newSlot || std::memcmp(&uploaded[slot], &instance, sizeof(Instance)) != 0){
            if(newSlot || uploaded[slot].center != instance.center || uploaded[slot].extents != instance.extents){
                boundsDirty = shadowBoundsDirty = true;
            }
            dirtySlots.push_back(slot);
            uploaded[slot] = instance;
        }
    }

    void FlushInstanceUpdates(){
        if(dirtySlots.empty()) return;
        OD_PROFILE_SCOPE("GpuDrivenRenderer::UploadDirtyInstances");
        if(!std::is_sorted(dirtySlots.begin(), dirtySlots.end())){
            std::sort(dirtySlots.begin(), dirtySlots.end());
        }
        uint32_t first = dirtySlots.front();
        uint32_t last = first;
        auto uploadRange = [&](){
            buffers[0]->SetData(uploaded.data() + first, (last - first + 1) * sizeof(Instance), first * sizeof(Instance));
        };
        for(uint32_t slot: dirtySlots){
            if(slot > last + 1){
                uploadRange();
                first = slot;
            }
            last = slot;
        }
        uploadRange();
        dirtySlots.clear();
    }

    void AddSource(const RenderData& data, uint32_t paletteOffset){
        const size_t sourceIndex = sources.size();
        sources.push_back({&data, paletteOffset});
        const bool hasLod = data.lodRange.x >= 0;
        if(hasLod) lodSources.push_back(sourceIndex);
        const Membership key{data.entityId, uint32_t(data.gpuTargetIndex), data.targetMesh, data.targetMaterial,
            data.customShadowPass, uint32_t(data.layer), data.flags, hasLod};
        if(sourceIndex == membership.size()){
            membership.push_back(key);
            membershipValid = false;
        }else if(membership[sourceIndex] != key){
            membership[sourceIndex] = key;
            membershipValid = false;
        }else if(membershipValid && sourceSlots[sourceIndex] != UINT32_MAX){
            UpdateInstance(sourceSlots[sourceIndex], data, paletteOffset, false);
        }
    }

    void FinishSources(){
        if(sources.size() != membership.size()){
            membership.resize(sources.size());
            membershipValid = false;
        }
    }

    void CollectCached(const CameraRenderPass& pass){
        lodVisibility.resize(lodSources.size());
        for(size_t i = 0; i < lodSources.size(); ++i){
            const bool visible = sources[lodSources[i]].data->MatchesLod(pass.camera);
            if(visible != lodVisibility[i]) membershipValid = false;
            lodVisibility[i] = visible;
        }
        const PassKey config{pass.cullingMask, uint64_t(pass.renderingPath), pass.collectSettings.rejectIfAny,
            pass.collectSettings.collectMesh, pass.collectSettings.collectModel, pass.collectSettings.collectSkinnedMesh,
            pass.collectSettings.collectSkinnedModel, pass.settings.drawShadow,
            defaultShadowMaterial ? defaultShadowMaterial->GetId() : UINT64_MAX, bonePalettes != nullptr};
        if(membershipValid && config == cachedPass){
            OD_PROFILE_SCOPE("GpuDrivenRenderer::CheckCachedBatches");
            meshEligibility.clear();
            materialVariants.clear();
            forwardOnlyMaterials.clear();
            shadowVariants.clear();
            bool rebuild = false;
            for(auto& [key, batch]: batches){
                const bool hadHiZ = batch.hiZEligible;
                if(CheckEligibility(key, batch) != batch.eligible ||
                   hadHiZ != batch.hiZEligible ||
                   (batch.material && batch.material->DepthPass() != batch.depthPass) ||
                   (batch.eligible && batch.mesh->IndiceCount() != batch.indexCount)){
                    rebuild = true;
                    break;
                }
            }
            if(!rebuild){
                for(auto& [key, batch]: shadowBatches){
                    if(CheckShadowEligibility(key, batch) != batch.eligible ||
                       (batch.eligible && batch.mesh->IndiceCount() != batch.indexCount)){
                        rebuild = true;
                        break;
                    }
                }
            }
            if(!rebuild) return;
        }
        membershipValid = Collect(pass);
        cachedPass = config;
    }

    bool Collect(const CameraRenderPass& pass){
        OD_PROFILE_SCOPE("GpuDrivenRenderer::CollectBatches");
        sourceSlots.assign(sources.size(), UINT32_MAX);
        bool overflow = false;
        bool resourcesResolved = true;
        accepted.clear();
        layoutDirty = true;
        boundsDirty = shadowBoundsDirty = true;
        materialVariants.clear();
        forwardOnlyMaterials.clear();
        shadowVariants.clear();
        shadowAccepted.clear();
        shadowLayoutDirty = true;
        meshEligibility.clear();
        deferred = pass.renderingPath == RenderingPath::Deferred;
        for(auto& [key, slot]: slots) slot.seen = false;
        for(auto& [key, batch]: batches){
            batch.slots.clear();
            batch.checked = false;
        }

        for(auto& [key, batch]: shadowBatches){
            batch.slots.clear();
            batch.checked = false;
        }
        for(size_t index = 0; index < sources.size(); ++index){
            const RenderData& data = *sources[index].data;
            const SlotKey slotKey{data.entityId, data.gpuTargetIndex};
            if(!data.MatchesLod(pass.camera) || (pass.cullingMask & LayerToMask(data.layer)) == 0 ||
               (data.flags & pass.collectSettings.rejectIfAny) != 0 ||
               (data.HasFlag(RenderData::FromSkinnedModel) && !pass.collectSettings.collectSkinnedModel) ||
               (data.HasFlag(RenderData::FromSkinnedMesh) && !pass.collectSettings.collectSkinnedMesh) ||
               (data.HasFlag(RenderData::FromModel) && !pass.collectSettings.collectModel) ||
               (data.HasFlag(RenderData::FromMesh) && !pass.collectSettings.collectMesh)) continue;

            if(data.skinnedBuffer != INVALID_RESOURCE_ID && !bonePalettes) continue;
            const auto drawType = data.skinnedBuffer == INVALID_RESOURCE_ID ? Shader::DrawType::IndirectDraw :
                Shader::DrawType::IndirectSkinned;
            const BatchKey batchKey{data.targetMaterial, data.targetMesh, drawType};
            auto& batch = batches.try_emplace(batchKey).first->second;
            if(!batch.checked){
                batch.checked = true;
                batch.eligible = CheckEligibility(batchKey, batch);
                if(!batch.mesh || !batch.material) resourcesResolved = false;
                batch.indexCount = batch.mesh ? batch.mesh->IndiceCount() : 0;
                batch.depthPass = batch.material ? batch.material->DepthPass() : -1;
            }

            Batch* shadowBatch = nullptr;
            if(pass.settings.drawShadow && data.HasFlag(RenderData::Flag::RenderShadow) && batch.mesh && batch.material){
                Material* shadowMaterial = data.customShadowPass == INVALID_RESOURCE_ID
                    ? defaultShadowMaterial.get() : materialView->Get(data.customShadowPass);
                if(!shadowMaterial){
                    if(data.customShadowPass != INVALID_RESOURCE_ID) resourcesResolved = false;
                    shadowMaterial = batch.material;
                }
                const BatchKey shadowKey{shadowMaterial->GetId(), data.targetMesh, drawType};
                auto& entry = shadowBatches.try_emplace(shadowKey).first->second;
                if(!entry.checked){
                    entry.checked = true;
                    entry.eligible = CheckShadowEligibility(shadowKey, entry);
                    entry.indexCount = batch.indexCount;
                }
                if(entry.eligible) shadowBatch = &entry;
            }
            if(!batch.eligible && shadowBatch == nullptr) continue;

            auto slotIt = slots.find(slotKey);
            const bool inserted = slotIt == slots.end();
            if(inserted){
                if(freeSlots.empty() && nextSlot == MaxInstances){
                    overflow = true;
                    continue;
                }
                slotIt = slots.try_emplace(slotKey).first;
                if(!freeSlots.empty()){
                    slotIt->second.index = freeSlots.back();
                    freeSlots.pop_back();
                }else{
                    slotIt->second.index = nextSlot++;
                }
            }

            Slot& slot = slotIt->second;
            UpdateInstance(slot.index, data, sources[index].paletteOffset, inserted);
            if(slot.index >= occluderSlots.size()) occluderSlots.resize(slot.index + 1);
            occluderSlots[slot.index] = data.HasFlag(RenderData::Flag::Occluder) || data.HasFlag(RenderData::Flag::BoxOccluder);
            sourceSlots[index] = slot.index;
            slot.seen = true;
            if(batch.eligible){
                batch.slots.push_back(slot.index);
                accepted.emplace(slotKey);
            }
            if(shadowBatch){
                shadowBatch->slots.push_back(slot.index);
                shadowAccepted.emplace(slotKey);
            }
        }

        for(auto it = slots.begin(); it != slots.end();){
            if(it->second.seen){
                ++it;
            } else {
                freeSlots.push_back(it->second.index);
                it = slots.erase(it);
            }
        }
        for(auto it = batches.begin(); it != batches.end();){
            if(it->second.checked) ++it;
            else it = batches.erase(it);
        }
        for(auto it = shadowBatches.begin(); it != shadowBatches.end();){
            if(it->second.checked) ++it;
            else it = shadowBatches.erase(it);
        }
        if(overflow){
            accepted.clear();
            shadowAccepted.clear();
        }
        return resourcesResolved && !overflow;
    }

    bool UpdateBatchVisibility(std::map<BatchKey, Batch>& layout, bool& dirty, const std::array<Vector4, 6>& planes){
        OD_PROFILE_SCOPE("GpuDrivenRenderer::CullBatchBounds");
        bool anyVisible = false;
        for(auto& [key, batch]: layout){
            if(batch.slots.empty()) continue;
            if(dirty){
                batch.minBounds = Vector3(std::numeric_limits<float>::infinity());
                batch.maxBounds = -batch.minBounds;
                batch.boundsValid = true;
                for(uint32_t slot: batch.slots){
                    const auto& instance = uploaded[slot];
                    if(instance.center.w != 0.f){ batch.boundsValid = false; break; }
                    const Vector3 minBounds = Vector3(instance.center - instance.extents);
                    const Vector3 maxBounds = Vector3(instance.center + instance.extents);
                    for(int axis = 0; axis < 3; ++axis){
                        if(!std::isfinite(minBounds[axis]) || !std::isfinite(maxBounds[axis]) ||
                           minBounds[axis] > maxBounds[axis]){
                            batch.boundsValid = false;
                        }
                    }
                    if(!batch.boundsValid) break;
                    batch.minBounds = glm::min(batch.minBounds, minBounds);
                    batch.maxBounds = glm::max(batch.maxBounds, maxBounds);
                }
            }

            batch.mayBeVisible = true;
            if(batch.boundsValid){
                const Vector3 magnitude = glm::max(glm::abs(batch.minBounds), glm::abs(batch.maxBounds));
                for(const Vector4& plane: planes){
                    const Vector3 normal(plane);
                    const Vector3 farthest = glm::mix(batch.minBounds, batch.maxBounds, glm::greaterThanEqual(normal, Vector3Zero));
                    const float distance = glm::dot(normal, farthest) + plane.w;
                    // Allow for rounding differences with the compute shader's center/radius test.
                    const float margin = 8.0f * std::numeric_limits<float>::epsilon() *
                        (glm::dot(glm::abs(normal), magnitude) + std::abs(plane.w));
                    if(distance < -margin){
                        batch.mayBeVisible = false;
                        break;
                    }
                }
            }
            anyVisible |= batch.mayBeVisible;
        }
        dirty = false;
        return anyVisible;
    }

    bool Cull(const Frustum& frustum, bool shadow = false, const GpuDepthPyramid* occlusion = nullptr){
        if((shadow ? shadowAccepted : accepted).empty()) return false;
        auto& layout = shadow ? shadowBatches : batches;
        auto& inputs = shadow ? shadowCandidates : candidates;
        auto& drawCommands = shadow ? shadowCommands : commands;
        bool& dirty = shadow ? shadowLayoutDirty : layoutDirty;
        const int firstBuffer = shadow ? 4 : 1;
        const std::array<Vector4, 6> planes = {frustum.topFace.n, frustum.bottomFace.n, frustum.leftFace.n,
            frustum.rightFace.n, frustum.nearFace.n, frustum.farFace.n};
        bool& anyVisible = shadow ? visibleShadowBatches : visibleBatches;
        auto& lastPlanes = shadow ? lastShadowPlanes : lastCameraPlanes;
        bool& boundsChanged = shadow ? shadowBoundsDirty : boundsDirty;
        if(boundsChanged || planes != lastPlanes){
            anyVisible = UpdateBatchVisibility(layout, boundsChanged, planes);
            lastPlanes = planes;
        }
        if(!anyVisible) return true; // The batches still own their draws even when every batch is outside the frustum.

        if(dirty){
            inputs.clear();
            drawCommands.clear();
            OD_PROFILE_SCOPE("GpuDrivenRenderer::BuildCullInputs");
            for(const auto& [key, batch]: layout){
                if(batch.slots.empty()) continue;
                const auto commandIndex = static_cast<uint32_t>(drawCommands.size());
                drawCommands.push_back({static_cast<uint32_t>(batch.mesh->IndiceCount()), 0, 0, 0,
                    static_cast<uint32_t>(inputs.size())});
                const uint32_t packedCommand = commandIndex | ((shadow || !batch.hiZEligible) ? SkipHiZBit : 0);
                for(uint32_t slot: batch.slots){
                    inputs.push_back({slot, packedCommand | (occluderSlots[slot] ? SkipHiZBit : 0u)});
                }
            }
        }

        {
            OD_PROFILE_SCOPE("GpuDrivenRenderer::UploadCullInputs");
            if(dirty){
                buffers[firstBuffer]->SetData(inputs.data(), static_cast<unsigned int>(inputs.size() * sizeof(Candidate)));
                dirty = false;
            }
            buffers[firstBuffer + 1]->SetData(drawCommands.data(), static_cast<unsigned int>(drawCommands.size() * sizeof(IndexedIndirectCommand)));
        }

        OD_PROFILE_SCOPE("GpuDrivenRenderer::SubmitCull");
        device->DispatchGpuDrivenCull(*cullShader, *buffers[0], *buffers[firstBuffer], *buffers[firstBuffer + 1],
            *buffers[firstBuffer + 2], frustum, static_cast<uint32_t>(inputs.size()), occlusion);
        return true;
    }
};

struct GpuDrivenRenderer::State{
    BonePaletteAtlas palettes;
    std::vector<const RenderData*> skinnedSources;
    GpuBatchStorage staticBatches;
    GpuBatchStorage dynamicBatches;
    bool staticActive = false;
    bool dynamicActive = false;
    Ref<GpuDepthPyramid> depthPyramid;
};

GpuDrivenRenderer::GpuDrivenRenderer() = default;
GpuDrivenRenderer::~GpuDrivenRenderer() = default;

void GpuDrivenRenderer::UpdateSources(const RenderContext& context){
    OD_PROFILE_SCOPE("GpuDrivenRenderer::UpdateSources");
    if(state){
        state->staticActive = state->dynamicActive = false;
        state->skinnedSources.clear();
        state->staticBatches.sources.clear();
        state->dynamicBatches.sources.clear();
        state->staticBatches.lodSources.clear();
        state->dynamicBatches.lodSources.clear();
    }
    auto* device = Graphics::GetGraphicsDevice();
    if(device == nullptr || !device->SupportsGpuDrivenRendering()){
        if(state){
            state->staticBatches.FinishSources();
            state->dynamicBatches.FinishSources();
        }
        return;
    }
    context.ForEachGpuCandidate([&](const RenderData& data){
        if(!state) state = std::make_unique<State>();
        if(data.skinnedBuffer != INVALID_RESOURCE_ID){
            if(state->palettes.Register(data.skinnedBuffer)) state->skinnedSources.push_back(&data);
        }else{
            auto& storage = data.HasFlag(RenderData::Flag::IsStatic) ? state->staticBatches : state->dynamicBatches;
            storage.AddSource(data, 0);
        }
    });
    if(state){
        auto* atlas = state->palettes.Sync(*device) ? state->palettes.buffer.get() : nullptr;
        state->staticBatches.bonePalettes = state->dynamicBatches.bonePalettes = atlas;
        if(atlas){
            for(const auto* data: state->skinnedSources){
                auto& storage = data->HasFlag(RenderData::Flag::IsStatic) ? state->staticBatches : state->dynamicBatches;
                storage.AddSource(*data, state->palettes.entries.at(data->skinnedBuffer).offset);
            }
        }
        state->staticBatches.FinishSources();
        state->dynamicBatches.FinishSources();
        state->staticBatches.FlushInstanceUpdates();
        state->dynamicBatches.FlushInstanceUpdates();
    }
}

void GpuDrivenRenderer::Prepare(const CameraRenderPass& pass, const Ref<Material>& shadowMaterial){
    OD_PROFILE_SCOPE("GpuDrivenRenderer::Prepare");
    if(state) state->staticActive = state->dynamicActive = false;
    auto* device = Graphics::GetGraphicsDevice();
    if(device == nullptr || !device->SupportsGpuDrivenRendering()) return;
    if(!state) return;

    auto prepare = [&](GpuBatchStorage& storage){
        if(storage.sources.empty()) return false;
        if(!storage.device){
            storage.device = device;
            storage.ready = storage.Initialize();
        }
        if(!storage.ready || storage.device != device) return false;
        storage.defaultShadowMaterial = shadowMaterial;
        storage.CollectCached(pass);
        storage.FlushInstanceUpdates();
        const bool hasCameraDraws = storage.Cull(pass.camera.frustum);
        return hasCameraDraws || !storage.shadowAccepted.empty();
    };
    if(pass.collectSettings.collectStatic) state->staticActive = prepare(state->staticBatches);
    if(pass.collectSettings.collectDynamic) state->dynamicActive = prepare(state->dynamicBatches);
}

bool GpuDrivenRenderer::OwnsOpaqueDraw(const RenderData& data) const{
    if(!state) return false;
    const GpuBatchStorage::DrawKey key{data.entityId, data.gpuTargetIndex};
    return (state->staticActive && state->staticBatches.accepted.find(key) != state->staticBatches.accepted.end()) ||
        (state->dynamicActive && state->dynamicBatches.accepted.find(key) != state->dynamicBatches.accepted.end());
}

bool GpuDrivenRenderer::OwnsShadowDraw(const RenderData& data) const{
    if(!state) return false;
    const GpuBatchStorage::DrawKey key{data.entityId, data.gpuTargetIndex};
    return (state->staticActive && state->staticBatches.shadowAccepted.find(key) != state->staticBatches.shadowAccepted.end()) ||
        (state->dynamicActive && state->dynamicBatches.shadowAccepted.find(key) != state->dynamicBatches.shadowAccepted.end());
}

static void SubmitIndirect(GpuBatchStorage& storage, bool shadow, bool forwardOnly = false){
    if(!(shadow ? storage.visibleShadowBatches : storage.visibleBatches)) return;
    storage.submissions.clear();
    size_t offset = 0;
    for(const auto& [key, batch]: shadow ? storage.shadowBatches : storage.batches){
        if(batch.slots.empty()) continue;
        if(batch.mayBeVisible && (shadow || batch.forwardOnly == forwardOnly)){
            storage.submissions.push_back({batch.mesh, batch.material, batch.shader.get(), offset});
        }
        offset += sizeof(IndexedIndirectCommand);
    }
    if(!storage.submissions.empty()){
        storage.device->DrawGpuDriven(*storage.buffers[0], *storage.buffers[shadow ? 6 : 3],
            *storage.buffers[shadow ? 5 : 2], storage.submissions, storage.bonePalettes);
    }
}

void GpuDrivenRenderer::DrawShadows(const Frustum& frustum){
    if(!state) return;
    OD_PROFILE_SCOPE("GpuDrivenRenderer::DrawIndirectShadows");
    if(state->staticActive && state->staticBatches.Cull(frustum, true)) SubmitIndirect(state->staticBatches, true);
    if(state->dynamicActive && state->dynamicBatches.Cull(frustum, true)) SubmitIndirect(state->dynamicBatches, true);
}

void GpuDrivenRenderer::Draw(bool forwardOnly){
    if(!state || (!state->staticActive && !state->dynamicActive)) return;
    OD_PROFILE_SCOPE("GpuDrivenRenderer::SubmitIndirectDraws");
    if(state->staticActive && !state->staticBatches.accepted.empty()) SubmitIndirect(state->staticBatches, false, forwardOnly);
    if(state->dynamicActive && !state->dynamicBatches.accepted.empty()) SubmitIndirect(state->dynamicBatches, false, forwardOnly);
}

bool GpuDrivenRenderer::HasCameraDraws() const{
    return state && ((state->staticActive && state->staticBatches.visibleBatches && !state->staticBatches.accepted.empty()) ||
                     (state->dynamicActive && state->dynamicBatches.visibleBatches && !state->dynamicBatches.accepted.empty()));
}

void GpuDrivenRenderer::CullWithHiZ(Framebuffer& depthSource, const Camera& camera){
    if(!HasCameraDraws()) return;
    {
        OD_PROFILE_SCOPE("GpuDrivenRenderer::BuildHiZ");
        state->depthPyramid = Graphics::GetGraphicsDevice()->BuildGpuDepthPyramid(depthSource, state->depthPyramid);
    }
    if(!state->depthPyramid) return;
    OD_PROFILE_SCOPE("GpuDrivenRenderer::CullHiZ");
    if(state->staticActive) state->staticBatches.Cull(camera.frustum, false, state->depthPyramid.get());
    if(state->dynamicActive) state->dynamicBatches.Cull(camera.frustum, false, state->depthPyramid.get());
}

void GpuDrivenRenderer::Reset(){
    state.reset();
}

}
