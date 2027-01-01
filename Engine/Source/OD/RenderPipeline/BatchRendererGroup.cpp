#include "OD/pch.h"
#include "BatchRendererGroup.h"
#include "InstanceCulling.h"
#include "RenderContext.h"
#include "OD/Scene/Scene.h"
#include "OD/Scene/Layers.h"
#include "OD/Core/Hash.h"
#include "OD/Core/Instrumentor.h"
#include "OD/Graphics/Graphics.h"
#include "OD/Graphics/GraphicsDevice.h"
#include "OD/Graphics/Mesh.h"
#include "OD/Graphics/Material.h"
#include "OD/Graphics/ComputeShader.h"
#include "OD/Graphics/ComputeBuffer.h"
#include <taskflow/algorithm/for_each.hpp>
#include <ankerl/unordered_dense.h>
#include <unordered_map>
#include <utility>

namespace OD {

struct BatchRendererGroup::Impl {
#ifndef OD_BRG_DISABLE_CHUNK_SYSTEM
    struct Chunk {
        AABB bounds;
        bool hasBounds = false;
        bool boundsDirty = false;
        std::vector<uint32_t> instanceIndices;
    };
#endif

    struct Binding {
        Ref<Mesh> mesh;
        Ref<Material> material;
        Ref<SubShader> mainShader, shadowShader;
        bool forwardOnly = false;
        bool hiZ = false;
    };

    struct Commands {
        Ref<ComputeBuffer> indirect, visible;
        std::vector<IndexedIndirectCommand> args;
        std::vector<uint32_t> indices;
        std::vector<IndirectMeshDraw> draws[2];
        void Clear(){
            args.clear();
            for(auto& list : draws) list.clear();
        }
    };

    struct Batch {
        uint32_t instanceBuffer = INVALID_RESOURCE_ID;
        std::vector<Instance> instances;
        CommandAccumulator commandAccumulator;
        std::vector<Binding> bindings;
        std::vector<InstanceData> data;
        std::vector<uint32_t> dirty;
        std::vector<uint8_t> pending;
        Ref<ComputeBuffer> buffer, candidates;
        bool external = false;
        uint32_t externalCapacity = 0;
        bool layoutDirty = true;
        std::vector<std::array<uint32_t, 2>> inputs;
        std::vector<uint32_t> starts;
        Commands camera, shadow;
        bool Upload(Stats& stats, bool gpu);
        void Dispatch(Commands&, const Frustum&, const Ref<ComputeShader>&, const Ref<ComputeTexture>& = {}, bool = false);
        void Submit(Commands&, bool forwardOnly);
#ifndef OD_BRG_DISABLE_CHUNK_SYSTEM
        std::unordered_map<uint32_t, Chunk> chunks;
#endif
    };

    struct ChunkWork {
        BatchID batchId = INVALID_RESOURCE_ID;
        uint32_t chunkId = 0;
        Batch* batch = nullptr;
#ifndef OD_BRG_DISABLE_CHUNK_SYSTEM
        const Chunk* chunk = nullptr;
#endif
        std::vector<uint32_t> visibleInstances;
    };

    struct TaskflowState {
        Frustum view;
        DrawCommandList* output = nullptr;
        Impl* owner = nullptr;
        ChunkCullFunction cullChunk;
        InstanceCullFunction cullInstance;
        std::vector<ChunkWork> chunks;
    };

    Stats stats;
    CameraRenderPass pass;
    Scene* scene = nullptr;
    Ref<Material> shadowMaterial;
    Ref<ComputeShader> shader;
    bool active = false, gpu = false;
    DrawCommandList output;
    void BuildView(BatchRendererGroup&, const Frustum&, bool shadow);
    uint64_t nextBatchId = 0;
    std::vector<std::unique_ptr<Batch>> batches;
#ifndef OD_BRG_DISABLE_CHUNK_SYSTEM
    bool chunkSystemEnabled = true;
#endif

#ifdef OD_BRG_DISABLE_CHUNK_SYSTEM
    explicit Impl(bool) {}
#else
    explicit Impl(bool enableChunkSystem) : chunkSystemEnabled(enableChunkSystem) {}
#endif

    Batch* GetBatch(BatchID id) {
        return id < batches.size() ? batches[id].get() : nullptr;
    }

    const Batch* GetBatch(BatchID id) const {
        return id < batches.size() ? batches[id].get() : nullptr;
    }

    static void AddVisibleInstance(
        Batch& batch, const Instance& instance, uint32_t instanceIndex
    ) {
        CommandAccumulator& accumulator = batch.commandAccumulator;
        DrawCommandGroup& group = accumulator.groups[instance.commandIndex];
        group.command.instanceBuffer = batch.instanceBuffer;
        group.visibleInstanceIndices.push_back(instanceIndex);
        group.command.instanceCount = static_cast<uint32_t>(group.visibleInstanceIndices.size());
    }

    void WriteTo(DrawCommandList& output) const {
        output.Clear();
        size_t groupCount = 0;
        size_t totalVisible = 0;
        for (const auto& batch : batches) {
            if (!batch) continue;
            for (const DrawCommandGroup& group : batch->commandAccumulator.groups) {
                if (group.visibleInstanceIndices.empty()) continue;
                ++groupCount;
                totalVisible += group.visibleInstanceIndices.size();
            }
        }
        output.commands.reserve(groupCount);
        output.visibleInstances.reserve(totalVisible);

        for (const auto& batch : batches) {
            if (!batch) continue;
            for (const DrawCommandGroup& group : batch->commandAccumulator.groups) {
                if (group.visibleInstanceIndices.empty()) continue;
                DrawCommand command = group.command;
                command.visibleInstanceOffset = static_cast<uint32_t>(output.visibleInstances.size());
                command.instanceCount = static_cast<uint32_t>(group.visibleInstanceIndices.size());
                output.visibleInstances.insert(output.visibleInstances.end(),
                    group.visibleInstanceIndices.begin(), group.visibleInstanceIndices.end());
                output.commands.push_back(command);
            }
        }
    }

#ifndef OD_BRG_DISABLE_CHUNK_SYSTEM
    static void RecalculateChunkBounds(Chunk& chunk, const Batch& batch) {
        if(!chunk.boundsDirty) return;
        chunk.boundsDirty = false;
        chunk.hasBounds = false;
        for (uint32_t instanceIndex : chunk.instanceIndices) {
            if (instanceIndex >= batch.instances.size()) continue;
            if(!batch.instances[instanceIndex].active) continue;
            const AABB& bounds = batch.instances[instanceIndex].bounds;
            if (!chunk.hasBounds) {
                chunk.bounds = bounds;
                chunk.hasBounds = true;
            } else {
                chunk.bounds.Encapsulate(bounds);
            }
        }
    }
#endif
};

BatchRendererGroup::BatchRendererGroup(): BatchRendererGroup(true) {}
BatchRendererGroup::BatchRendererGroup(bool enableChunkSystem): impl(std::make_unique<Impl>(enableChunkSystem)) {}
BatchRendererGroup::~BatchRendererGroup() = default;
BatchRendererGroup::BatchRendererGroup(BatchRendererGroup&&) noexcept = default;
BatchRendererGroup& BatchRendererGroup::operator=(BatchRendererGroup&&) noexcept = default;

BatchID BatchRendererGroup::AddBatch(uint32_t bufferId) {
    if (!impl || impl->nextBatchId >= INVALID_RESOURCE_ID) {
        return INVALID_RESOURCE_ID;
    }

    const BatchID id = static_cast<BatchID>(impl->nextBatchId++);
    if (impl->batches.size() <= id) impl->batches.resize(static_cast<size_t>(id) + 1);
    auto batch = std::make_unique<Impl::Batch>();
    batch->instanceBuffer = bufferId;
    impl->batches[id] = std::move(batch);
    return id;
}

bool BatchRendererGroup::RemoveBatch(BatchID id) {
    if (!impl || id >= impl->batches.size() || !impl->batches[id]) return false;
    impl->batches[id].reset();
    return true;
}

bool BatchRendererGroup::SetBatchBuffer(BatchID id, uint32_t bufferId) {
    if (!impl) return false;
    Impl::Batch* batch = impl->GetBatch(id);
    if (!batch) return false;
    batch->instanceBuffer = bufferId;
    return true;
}

bool BatchRendererGroup::ReserveInstances(BatchID id, std::size_t capacity) {
    if (!impl) return false;
    Impl::Batch* batch = impl->GetBatch(id);
    if (!batch) return false;
    batch->instances.reserve(capacity);
    batch->data.reserve(capacity);
    batch->dirty.reserve(capacity);
    batch->pending.reserve(capacity);
    return true;
}

uint32_t BatchRendererGroup::AddInstance(
    BatchID batchId, uint32_t meshId, uint32_t materialId, uint32_t chunkId,
    const AABB& worldBounds
){
    if (!impl) return INVALID_RESOURCE_ID;
    Impl::Batch* batchPtr = impl->GetBatch(batchId);
    if (!batchPtr) return INVALID_RESOURCE_ID;
    Impl::Batch& batch = *batchPtr;
    if (batch.instances.size() >= INVALID_RESOURCE_ID) return INVALID_RESOURCE_ID;
    const uint32_t instanceIndex = static_cast<uint32_t>(batch.instances.size());

    Instance instance;
    instance.bounds = worldBounds;
    instance.meshId = meshId;
    instance.materialId = materialId;
    instance.chunkId = chunkId;
    if(batch.external && instanceIndex >= batch.externalCapacity) return INVALID_RESOURCE_ID;
    auto& accumulator = batch.commandAccumulator;
#ifndef OD_BRG_OMIT_BATCH_ID_FROM_COMMAND_KEY
    const CommandKey key{batchId, instance.meshId, instance.materialId};
#else
    const CommandKey key{instance.meshId, instance.materialId};
#endif
    auto [groupIt, inserted] = accumulator.groupIndices.try_emplace(key, static_cast<uint32_t>(accumulator.groups.size()));
    if(inserted){ accumulator.groups.emplace_back(); batch.bindings.emplace_back(); }

    DrawCommandGroup& group = accumulator.groups[groupIt->second];
    group.command.batchId = batchId;
    group.command.meshId = instance.meshId;
    group.command.materialId = instance.materialId;
    group.command.instanceBuffer = batch.instanceBuffer;
    instance.commandIndex = groupIt->second;
    batch.instances.push_back(instance);
    batch.data.push_back({Matrix4(1.0f), Vector4(worldBounds.center, 0.f), Vector4(worldBounds.extents, 0.f)});
    batch.pending.push_back(1);
    batch.dirty.push_back(instanceIndex);
    batch.layoutDirty = true;

#ifndef OD_BRG_DISABLE_CHUNK_SYSTEM
    if (impl->chunkSystemEnabled) {
        Impl::Chunk& chunk = batch.chunks[chunkId];
        chunk.instanceIndices.push_back(instanceIndex);
        if (!chunk.hasBounds) {
            chunk.bounds = worldBounds;
            chunk.hasBounds = true;
        } else {
            chunk.bounds.Encapsulate(worldBounds);
        }
    }
#endif

    return instanceIndex;
}

bool BatchRendererGroup::UpdateInstance(
    BatchID batchId, uint32_t instanceIndex, const AABB& worldBounds
){
    if (!impl) return false;
    Impl::Batch* batchPtr = impl->GetBatch(batchId);
    if (!batchPtr || instanceIndex >= batchPtr->instances.size()) return false;

    Impl::Batch& batch = *batchPtr;
    Instance& instance = batch.instances[instanceIndex];
    const uint32_t chunkId = instance.chunkId;
    if(!instance.active) return false;
    instance.bounds = worldBounds;
    batch.data[instanceIndex].center = Vector4(worldBounds.center, 0.f);
    batch.data[instanceIndex].extents = Vector4(worldBounds.extents, 0.f);
    if(!batch.pending[instanceIndex]){
        batch.dirty.push_back(instanceIndex);
        batch.pending[instanceIndex] = 1;
    }

#ifndef OD_BRG_DISABLE_CHUNK_SYSTEM
    if (impl->chunkSystemEnabled) {
        batch.chunks[chunkId].boundsDirty = true;
    }
#endif
    return true;
}

void BatchRendererGroup::BuildDrawCommands(
    const Frustum& view, DrawCommandList& output, const ChunkCullFunction& cullChunk,
    const InstanceCullFunction& cullInstance
) const {
    BuildDrawCommands(view, cullChunk, cullInstance);
    if (impl) impl->WriteTo(output);
    else output.Clear();
}

void BatchRendererGroup::BuildDrawCommands(
    const Frustum& view, const ChunkCullFunction& cullChunk,
    const InstanceCullFunction& cullInstance
) const {
    if (!impl) return;

    for (BatchID batchId = 0; batchId < impl->batches.size(); ++batchId) {
        Impl::Batch* batchPtr = impl->GetBatch(batchId);
        if (!batchPtr) continue;
        Impl::Batch& batch = *batchPtr;
        batch.commandAccumulator.ClearVisibleInstances();

        auto cullAndAddInstance = [&](uint32_t chunkId, uint32_t instanceIndex) {
            if (instanceIndex >= batch.instances.size() || !batch.instances[instanceIndex].active) return;
            const Instance& instance = batch.instances[instanceIndex];
            const bool instanceVisible = cullInstance ? cullInstance(batchId, chunkId, instanceIndex, instance, view) : instance.bounds.isOnFrustumSIMD(view);
            if (instanceVisible) Impl::AddVisibleInstance(batch, instance, instanceIndex);
        };

#ifdef OD_BRG_DISABLE_CHUNK_SYSTEM
        for (uint32_t instanceIndex = 0; instanceIndex < batch.instances.size(); ++instanceIndex) {
            cullAndAddInstance(batch.instances[instanceIndex].chunkId, instanceIndex);
        }
#else
        if (impl->chunkSystemEnabled) {
            for (auto& [chunkId, chunk] : batch.chunks) {
                Impl::RecalculateChunkBounds(chunk, batch);
                if (!chunk.hasBounds) continue;
                const bool chunkVisible = cullChunk ? cullChunk(batchId, chunkId, chunk.bounds, view) : chunk.bounds.isOnFrustumSIMD(view);
                if (!chunkVisible) continue;
                for (uint32_t instanceIndex : chunk.instanceIndices) {
                    cullAndAddInstance(chunkId, instanceIndex);
                }
            }
        } else {
            for (uint32_t instanceIndex = 0; instanceIndex < batch.instances.size(); ++instanceIndex) {
                cullAndAddInstance(batch.instances[instanceIndex].chunkId, instanceIndex);
            }
        }
#endif
    }

}

tf::Task BatchRendererGroup::BuildDrawCommandsTaskflow(
    tf::Taskflow& taskflow, const Frustum& view, DrawCommandList& output,
    const ChunkCullFunction& cullChunk,
    const InstanceCullFunction& cullInstance
) const{
    output.Clear();
    auto state = std::make_shared<Impl::TaskflowState>();
    state->view = view;
    state->output = &output;
    state->owner = impl.get();
    state->cullChunk = cullChunk;
    state->cullInstance = cullInstance;

    if (impl) {
        for (BatchID batchId = 0; batchId < impl->batches.size(); ++batchId) {
            Impl::Batch* batch = impl->GetBatch(batchId);
            if (!batch) continue;
            batch->commandAccumulator.ClearVisibleInstances();
#ifdef OD_BRG_DISABLE_CHUNK_SYSTEM
            Impl::ChunkWork work;
            work.batchId = batchId;
            work.batch = batch;
            state->chunks.push_back(std::move(work));
#else
            if (impl->chunkSystemEnabled) {
                for (auto& [chunkId, chunk] : batch->chunks) {
                    Impl::RecalculateChunkBounds(chunk, *batch);
                    if (!chunk.hasBounds) continue;
                    Impl::ChunkWork work;
                    work.batchId = batchId;
                    work.chunkId = chunkId;
                    work.batch = batch;
                    work.chunk = &chunk;
                    state->chunks.push_back(std::move(work));
                }
            } else {
                Impl::ChunkWork work;
                work.batchId = batchId;
                work.batch = batch;
                state->chunks.push_back(std::move(work));
            }
#endif
        }
    }

    // Each Taskflow worker owns one ChunkWork result, so culling never writes
    // into a shared vector. The dependent merge task is the only output writer.
    tf::Task cullTask = taskflow.emplace([state](tf::Subflow& subflow) {
        subflow.for_each_index(std::size_t{0}, state->chunks.size(), std::size_t{1}, [state](std::size_t workIndex) {
            Impl::ChunkWork& work = state->chunks[workIndex];
            work.visibleInstances.clear();
            const Impl::Batch& batch = *work.batch;

#ifndef OD_BRG_DISABLE_CHUNK_SYSTEM
            if (work.chunk) {
                const Impl::Chunk& chunk = *work.chunk;
                const bool chunkVisible = state->cullChunk
                    ? state->cullChunk(work.batchId, work.chunkId, chunk.bounds, state->view)
                    : chunk.bounds.isOnFrustumSIMD(state->view);
                if (!chunkVisible) return;
            }
#endif

            auto cullInstance = [&](uint32_t instanceIndex) {
                if (instanceIndex >= batch.instances.size() || !batch.instances[instanceIndex].active) return;
                const Instance& instance = batch.instances[instanceIndex];
#ifdef OD_BRG_DISABLE_CHUNK_SYSTEM
                const uint32_t chunkId = instance.chunkId;
#else
                const uint32_t chunkId = work.chunk ? work.chunkId : instance.chunkId;
#endif
                const bool visible = state->cullInstance
                    ? state->cullInstance(work.batchId, chunkId,
                        instanceIndex, instance, state->view)
                    : instance.bounds.isOnFrustumSIMD(state->view);
                if (visible) work.visibleInstances.push_back(instanceIndex);
            };

#ifdef OD_BRG_DISABLE_CHUNK_SYSTEM
            for (uint32_t instanceIndex = 0; instanceIndex < batch.instances.size(); ++instanceIndex) {
                cullInstance(instanceIndex);
            }
#else
            if (work.chunk) {
                for (uint32_t instanceIndex : work.chunk->instanceIndices) cullInstance(instanceIndex);
            } else {
                for (uint32_t instanceIndex = 0; instanceIndex < batch.instances.size(); ++instanceIndex) {
                    cullInstance(instanceIndex);
                }
            }
#endif
        });
    });

    tf::Task mergeTask = taskflow.emplace([state]() {
        if(state->owner) for(auto& batch : state->owner->batches)
            if(batch) batch->commandAccumulator.ClearVisibleInstances();
        for (const Impl::ChunkWork& work : state->chunks) {
            Impl::Batch& batch = *work.batch;
            for (uint32_t instanceIndex : work.visibleInstances) {
                const Instance& instance = batch.instances[instanceIndex];
                Impl::AddVisibleInstance(batch, instance, instanceIndex);
            }
        }

        if (state->owner) state->owner->WriteTo(*state->output);
        else state->output->Clear();
    });

    cullTask.precede(mergeTask);
    return mergeTask;
}

bool BatchRendererGroup::IsChunkSystemEnabled() const {
#ifdef OD_BRG_DISABLE_CHUNK_SYSTEM
    return false;
#else
    return impl && impl->chunkSystemEnabled;
#endif
}

const BatchRendererGroup::CommandAccumulator* BatchRendererGroup::GetCommandAccumulator(BatchID batchId) const {
    if (!impl) return nullptr;
    const Impl::Batch* batch = impl->GetBatch(batchId);
    return batch ? &batch->commandAccumulator : nullptr;
}

const BatchRendererGroup::CommandGroupIndexMap* BatchRendererGroup::GetGroupIndices(BatchID batchId) const {
    const CommandAccumulator* accumulator = GetCommandAccumulator(batchId);
    return accumulator ? &accumulator->groupIndices : nullptr;
}

const AABB* BatchRendererGroup::GetChunkBounds(BatchID batchId, uint32_t chunkId) const {
#ifdef OD_BRG_DISABLE_CHUNK_SYSTEM
    (void)batchId;
    (void)chunkId;
    return nullptr;
#else
    if (!impl) return nullptr;
    Impl::Batch* batch = impl->GetBatch(batchId);
    if (!batch) return nullptr;
    const auto chunkIt = batch->chunks.find(chunkId);
    if(chunkIt != batch->chunks.end()) Impl::RecalculateChunkBounds(chunkIt->second, *batch);
    return chunkIt != batch->chunks.end() && chunkIt->second.hasBounds
        ? &chunkIt->second.bounds
        : nullptr;
#endif
}

const std::vector<BatchRendererGroup::Instance>* BatchRendererGroup::GetBatchInstances(BatchID id) const {
    if (!impl) return nullptr;
    const Impl::Batch* batch = impl->GetBatch(id);
    return batch ? &batch->instances : nullptr;
}



static_assert(sizeof(BatchRendererGroup::InstanceData) == 96);

Ref<BatchRendererGroup> BatchRendererGroup::Attach(Scene& scene, Entity entity){
    auto& component = scene.GetRegistry().get_or_emplace<BatchRendererGroupComponent>(entity);
    if(!component.group) component.group = CreateRef<BatchRendererGroup>();
    return component.group;
}

const BatchRendererGroup::Stats& BatchRendererGroup::GetStats() const { return impl->stats; }

uint32_t BatchRendererGroup::AddInstance(BatchID id, const Ref<Mesh>& mesh, const Ref<Material>& material,
    uint32_t chunkId, const Matrix4& model, const AABB& bounds){
    if(!mesh || !material || mesh->GetId() == INVALID_RESOURCE_ID || material->GetId() == INVALID_RESOURCE_ID)
        return INVALID_RESOURCE_ID;
    const uint32_t slot = AddInstance(id, mesh->GetId(), material->GetId(), chunkId, bounds);
    if(slot == INVALID_RESOURCE_ID) return slot;
    auto& batch = *impl->GetBatch(id);
    auto& binding = batch.bindings[batch.instances[slot].commandIndex];
    binding.mesh = mesh;
    binding.material = material;
    batch.data[slot].model = model;
    return slot;
}

bool BatchRendererGroup::UpdateInstance(BatchID id, uint32_t slot, const Matrix4& model, const AABB& bounds){
    if(!UpdateInstance(id, slot, bounds)) return false;
    impl->GetBatch(id)->data[slot].model = model;
    return true;
}

const BatchRendererGroup::InstanceData* BatchRendererGroup::GetInstanceData(BatchID id, uint32_t slot) const{
    const auto* batch = impl->GetBatch(id);
    return batch && slot < batch->data.size() && batch->instances[slot].active ? &batch->data[slot] : nullptr;
}

bool BatchRendererGroup::RemoveInstance(BatchID id, uint32_t slot){
    if(!GetInstanceData(id, slot)) return false;
    auto& batch = *impl->GetBatch(id);
    batch.instances[slot].active = false;
    batch.layoutDirty = true;
#ifndef OD_BRG_DISABLE_CHUNK_SYSTEM
    if(impl->chunkSystemEnabled){
        auto& chunk = batch.chunks.at(batch.instances[slot].chunkId);
        chunk.boundsDirty = true;
    }
#endif
    return true;
}

bool BatchRendererGroup::SetExternalBuffer(BatchID id, Ref<ComputeBuffer> buffer, uint32_t capacity){
    auto* batch = impl->GetBatch(id);
    if(!batch || (buffer && (!buffer->IsValid() || capacity < batch->instances.size() ||
        capacity * sizeof(InstanceData) > buffer->VRamUsage()))) return false;
    batch->buffer = std::move(buffer);
    batch->external = batch->buffer != nullptr;
    batch->externalCapacity = capacity;
    return true;
}

namespace {
bool EnsureBuffer(Ref<ComputeBuffer>& buffer, size_t bytes){
    if(bytes == 0 || bytes > UINT32_MAX) return false;
    if(buffer && buffer->VRamUsage() >= bytes && buffer->IsValid()) return true;
    size_t capacity = 256;
    while(capacity < bytes){
        if(capacity > UINT32_MAX / 2){ capacity = bytes; break; }
        capacity *= 2;
    }
    buffer = CreateRef<ComputeBuffer>(capacity);
    return buffer->IsValid();
}
}

bool BatchRendererGroup::Impl::Batch::Upload(Stats& stats, bool gpu){
    if(data.empty()) return true;
    const size_t bytes = data.size() * sizeof(InstanceData);
    if(gpu && data.size() > 65535u * 64u) return false; // One-dimensional dispatch limit.
    if(!external){
        const bool full = !buffer || buffer->VRamUsage() < bytes || !buffer->IsValid();
        if(!EnsureBuffer(buffer, bytes)) return false;
        if(full || dirty.size() == data.size()){
            buffer->SetData(data.data(), static_cast<uint32_t>(bytes));
            stats.uploadedInstanceBytes += bytes;
        }else if(!dirty.empty()){
            std::sort(dirty.begin(), dirty.end());
            for(size_t i = 0; i < dirty.size();){
                const uint32_t first = dirty[i++];
                uint32_t last = first;
                while(i < dirty.size() && dirty[i] <= last + 1) last = dirty[i++];
                const uint32_t size = (last - first + 1) * sizeof(InstanceData);
                buffer->SetData(data.data() + first, size, first * sizeof(InstanceData));
                stats.uploadedInstanceBytes += size;
            }
        }
    }
    for(auto i : dirty) pending[i] = 0;
    dirty.clear();
    if(gpu && layoutDirty){
        // Stable candidate ranges survive camera moves, shadow splits and transform edits.
        starts.assign(bindings.size() + 1, 0);
        for(auto& instance : instances) if(instance.active) ++starts[instance.commandIndex + 1];
        for(size_t i = 1; i < starts.size(); ++i) starts[i] += starts[i - 1];
        inputs.resize(starts.back());
        auto cursor = starts;
        for(uint32_t i = 0; i < instances.size(); ++i){
            if(!instances[i].active) continue;
            const auto key = instances[i].commandIndex;
            inputs[cursor[key]++] = {i, key | (bindings[key].hiZ ? 0u : 0x80000000u)};
        }
        if(!inputs.empty()){
            const auto size = inputs.size() * sizeof(inputs.front());
            if(!EnsureBuffer(candidates, size)) return false;
            candidates->SetData(inputs.data(), static_cast<uint32_t>(size));
        }
        layoutDirty = false;
    }
    return true;
}

void BatchRendererGroup::Impl::Batch::Dispatch(Commands& list, const Frustum& f, const Ref<ComputeShader>& shader,
    const Ref<ComputeTexture>& depth, bool zeroToOne){
    if(inputs.empty() || list.args.empty()) return;
    // Only reset the counts. The original command ranges are reused for Hi-Z.
    list.indirect->SetData(list.args.data(), static_cast<uint32_t>(list.args.size() * sizeof(IndexedIndirectCommand)));
    DispatchInstanceCull(Graphics::GetGraphicsDevice(), shader, buffer, candidates, list.indirect, list.visible,
        inputs.size(), {f.topFace.n, f.bottomFace.n, f.leftFace.n, f.rightFace.n, f.nearFace.n, f.farFace.n}, depth, zeroToOne);
}

void BatchRendererGroup::Impl::Batch::Submit(Commands& list, bool forwardOnly){
    if(list.draws[forwardOnly].empty()) return;
    Graphics::DrawMeshIndirect(*list.indirect, list.draws[forwardOnly], {{0, buffer.get()}, {3, list.visible.get()}});
}

void BatchRendererGroup::Impl::BuildView(BatchRendererGroup& group, const Frustum& frustum, bool shadow){
    OD_PROFILE_SCOPE("BatchRendererGroup::BuildView");
    if(!gpu){
        output.Clear();
        if(group.onCull){
            group.onCull({pass, frustum, shadow}, output);
        }else if(!scene->GetTaskflow().empty()){
            // Never consume jobs owned by another scene system.
            group.BuildDrawCommands(frustum, output);
        }else{
            group.BuildDrawCommandsTaskflow(scene->GetTaskflow(), frustum, output);
            scene->RunAllTaskAndSync();
        }
    }
    for(auto& batch : batches){
        if(!batch) continue;
        auto& list = shadow ? batch->shadow : batch->camera;
        list.Clear();
        list.indices.clear();
    }
    auto emit = [&](Batch& batch, uint32_t key, uint32_t offset, uint32_t count){
        auto& binding = batch.bindings[key];
        auto& list = shadow ? batch.shadow : batch.camera;
        const size_t byteOffset = list.args.size() * sizeof(IndexedIndirectCommand);
        list.args.push_back({static_cast<uint32_t>(binding.mesh->IndiceCount()), count, 0, 0, offset});
        if(gpu && batch.starts[key] == batch.starts[key + 1]) return;
        list.draws[!shadow && binding.forwardOnly].push_back({binding.mesh.get(),
            shadow ? shadowMaterial.get() : binding.material.get(),
            shadow ? binding.shadowShader.get() : binding.mainShader.get(), byteOffset});
        if(shadow) ++stats.shadowCommands;
        else ++stats.cameraCommands;
    };
    if(!gpu){
        for(const auto& cmd : output.commands){
            Batch* batch = GetBatch(cmd.batchId);
            const size_t end = size_t(cmd.visibleInstanceOffset) + cmd.instanceCount;
            if(!batch || !cmd.instanceCount || end > output.visibleInstances.size()) continue;
#ifndef OD_BRG_OMIT_BATCH_ID_FROM_COMMAND_KEY
            CommandKey key{cmd.batchId, cmd.meshId, cmd.materialId};
#else
            CommandKey key{cmd.meshId, cmd.materialId};
#endif
            const auto& keys = batch->commandAccumulator.groupIndices;
            auto it = keys.find(key);
            if(it == keys.end()) continue;
            auto& indices = (shadow ? batch->shadow : batch->camera).indices;
            const uint32_t first = static_cast<uint32_t>(indices.size());
            for(size_t i = cmd.visibleInstanceOffset; i < end; ++i){
                const auto slot = output.visibleInstances[i];
                if(slot < batch->instances.size() && batch->instances[slot].active) indices.push_back(slot);
            }
            if(indices.size() > first) emit(*batch, it->second, first, static_cast<uint32_t>(indices.size() - first));
        }
    }
    for(auto& ptr : batches){
        if(!ptr || ptr->instances.empty()) continue;
        auto& batch = *ptr;
        auto& list = shadow ? batch.shadow : batch.camera;
        if(gpu){
            if(batch.inputs.empty()) continue;
            for(uint32_t i = 0; i < batch.bindings.size(); ++i) emit(batch, i, batch.starts[i], 0);
        }
        if(list.args.empty()) continue;
        const size_t count = gpu ? batch.inputs.size() : list.indices.size();
        if(!EnsureBuffer(list.indirect, list.args.size() * sizeof(IndexedIndirectCommand)) ||
           !EnsureBuffer(list.visible, count * sizeof(uint32_t))){
            LogError("BatchRendererGroup: failed to allocate draw buffers");
            list.Clear();
            continue;
        }
        if(gpu){
            batch.Dispatch(list, frustum, shader);
            if(!shadow) stats.gpuCandidates += static_cast<uint32_t>(count);
        }else{
            list.visible->SetData(list.indices.data(), static_cast<uint32_t>(count * sizeof(uint32_t)));
            list.indirect->SetData(list.args.data(), static_cast<uint32_t>(list.args.size() * sizeof(IndexedIndirectCommand)));
            if(!shadow) stats.visibleInstances += static_cast<uint32_t>(count);
        }
    }
}


void BatchRendererGroup::Prepare(Scene& scene, const CameraRenderPass& pass, const Ref<Material>& defaultShadow,
    std::vector<RenderData>& fallback){
    OD_PROFILE_SCOPE("BatchRendererGroup::Prepare");
    auto& state = *impl;
    state.active = false;
    state.stats = {};
    if(settings.layer < 0 || settings.layer >= LayerCount || !(pass.cullingMask & LayerToMask(settings.layer)) ||
       !pass.collectSettings.collectCluster ||
       !(settings.isStatic ? pass.collectSettings.collectStatic : pass.collectSettings.collectDynamic)) return;

    state.pass = pass;
    state.scene = &scene;
    state.shadowMaterial = settings.shadowMaterial ? settings.shadowMaterial : defaultShadow;
    const bool shadows = settings.castShadows && pass.settings.drawShadow;
    const bool deferred = pass.renderingPath == RenderingPath::Deferred;
    auto* device = Graphics::GetGraphicsDevice();
    bool supported = !settings.forceFallback && device && device->SupportCompute();
    if(supported && settings.gpuCulling && !onCull && !state.shader){
        state.shader = CreateInstanceCullShader(device);
    }
    state.gpu = settings.gpuCulling && !onCull && state.shader;
    for(auto& batch : state.batches){
        if(!batch) continue;
        for(auto& b : batch->bindings){
            if(!supported) break;
            if(!b.mesh || !b.material || !b.material->GetShader() || !device->CanDrawIndexedIndirect(*b.mesh)){
                supported = false;
                break;
            }
            static const auto forwardTag = Hash::StringToHash("ForwardOnly");
            const auto& tags = b.material->TagsHash();
            b.forwardOnly = deferred && std::find(tags.begin(), tags.end(), forwardTag) != tags.end();
            b.mainShader = b.material->FindDrawShader(b.material->MainPass(),
                deferred && !b.forwardOnly ? "Deferred" : "Forward", Shader::DrawType::IndirectDraw);
            if(shadows && state.shadowMaterial)
                b.shadowShader = state.shadowMaterial->FindDrawShader(state.shadowMaterial->DepthPass(), nullptr,
                    Shader::DrawType::IndirectDraw);
            if(!b.mainShader || b.mainShader->IsBlend() || (shadows && (!state.shadowMaterial || !b.shadowShader))){
                supported = false;
                break;
            }
            const bool hiZ = b.mainShader->supportsHiZOcclusion && !b.forwardOnly &&
                (b.mainShader->GetDepthTest() == DepthTest::LESS || b.mainShader->GetDepthTest() == DepthTest::LESS_EQUAL);
            if(hiZ != b.hiZ) batch->layoutDirty = true;
            b.hiZ = hiZ;
        }
        if(supported && !batch->Upload(state.stats, state.gpu)) supported = false;
    }
    if(!supported){
        // Keep off-camera casters. The regular pipeline performs per-split culling.
        for(auto& batch : state.batches){
            if(!batch) continue;
            for(size_t i = 0; i < batch->instances.size(); ++i){
                const auto& instance = batch->instances[i];
                const auto& b = batch->bindings[instance.commandIndex];
                if(!instance.active || !b.mesh || !b.material) continue;
                auto& draw = fallback.emplace_back();
                draw.aabb = instance.bounds;
                draw.targetMatrix = batch->data[i].model;
                draw.targetMesh = instance.meshId;
                draw.targetMaterial = instance.materialId;
                draw.layer = settings.layer;
                draw.distance = math::distance2(pass.camera.viewPos, instance.bounds.center);
                draw.SetFlag(RenderData::IsStatic, settings.isStatic);
                draw.SetFlag(RenderData::FromCluster, true);
                draw.SetFlag(RenderData::RenderShadow, shadows);
                if(settings.shadowMaterial) draw.customShadowPass = settings.shadowMaterial->GetId();
                ++state.stats.fallbackInstances;
            }
        }
        return;
    }
    state.active = true;
    state.BuildView(*this, pass.camera.frustum, false);
}

void BatchRendererGroup::Draw(bool forwardOnly){
    if(!impl->active) return;
    for(auto& batch : impl->batches) if(batch) batch->Submit(batch->camera, forwardOnly);
}

void BatchRendererGroup::DrawShadow(const Frustum& frustum){
    if(!impl->active || !settings.castShadows || !impl->pass.settings.drawShadow) return;
    impl->BuildView(*this, frustum, true);
    for(auto& batch : impl->batches) if(batch) batch->Submit(batch->shadow, false);
}

void BatchRendererGroup::CullHiZ(const Ref<ComputeTexture>& depth, bool zeroToOne){
    if(!impl->active || !impl->gpu) return;
    for(auto& batch : impl->batches) if(batch)
        batch->Dispatch(batch->camera, impl->pass.camera.frustum, impl->shader, depth, zeroToOne);
}

} // namespace OD

