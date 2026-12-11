#include "OD/Graphics/Material.h"
#include "OD/Graphics/Mesh.h"
#include "OD/Graphics/UniformBuffer.h"
#include "OD/Graphics/Graphics.h"
#include "OD/Graphics/Camera.h"
#include "OD/Graphics/InstancingBuffer.h"
#include "OD/Core/Instrumentor.h"
#include "OD/Core/ResourceManager.h"

namespace OD {
template<typename UpdateMaterial>
void RendererList::Submit2(UpdateMaterial&& updateMaterial, bool skipEntityId){
    OD_PROFILE_SCOPE("RendererList::Submit2");
    auto* materialView = ResourceManager::Get().GetAllocatorView<Material>();
    auto* meshView = ResourceManager::Get().GetAllocatorView<Mesh>();
    auto* instancingBufferView = ResourceManager::Get().GetAllocatorView<InstancingBuffer>();
    auto* uniformBufferView = ResourceManager::Get().GetAllocatorView<UniformBuffer>();
    Material* lastMat = nullptr;

    {
    OD_PROFILE_SCOPE("RendererList::Submit2::drawCommands");
    drawCommands.Each2([&](auto& cm){
        OD_PROFILE_SCOPE("RendererList::Submit2::drawCommands::0");
        Material* _mat = overrideMaterial != INVALID_RESOURCE_ID ? materialView->Get(overrideMaterial) : materialView->Get(cm.material);
        Mesh* mesh = meshView->Get(cm.meshs);
        if(_mat == nullptr || mesh == nullptr) return;

        if(_mat != lastMat){
            updateMaterial(*_mat);
            /*_mat->DisableKeyword("INSTANCING");
            _mat->DisableKeyword("INSTANCINGMATRIX43");
            _mat->DisableKeyword("SKINNED");*/
        }

        lastMat = _mat;
        //if(skipEntityId) cm.perDrawData.Int_0_SetMask(0, false);
        Graphics::DrawMesh(*mesh, *_mat, cm.trans);//, &cm.perDrawData);
    });
    }
    lastMat = nullptr;

    {
    OD_PROFILE_SCOPE("RendererList::Submit2::drawCommandsNorSort");
    drawCommandsNorSort.Each2([&](auto& cm){
        //OD_PROFILE_SCOPE("RendererList::Submit2::drawCommands::0");
        Material* _mat = overrideMaterial != INVALID_RESOURCE_ID ? materialView->Get(overrideMaterial) : materialView->Get(cm.material);
        Mesh* mesh = meshView->Get(cm.meshs);
        if(_mat == nullptr || mesh == nullptr) return;

        if(_mat != lastMat){
            updateMaterial(*_mat);
        }

        lastMat = _mat;
        //if(skipEntityId) cm.perDrawData.Int_0_SetMask(0, false);
        Graphics::DrawMesh(*mesh, *_mat, cm.trans);//, &cm.perDrawData);
    });
    }
    lastMat = nullptr;

    // ---------------Submiting DrawIntancingCommands-----------------
    {
    OD_PROFILE_SCOPE("RendererList::Submit2::drawIntancingCommands");
    drawIntancingCommands.Each([&](auto& cm){
        if(cm.trans.size() == 0 && cm.buffers.size() == 0) return;
        Material* _mat = overrideMaterial != INVALID_RESOURCE_ID ? materialView->Get(overrideMaterial) : materialView->Get(cm.material);
        Mesh* mesh = meshView->Get(cm.meshs);
        if(_mat == nullptr || mesh == nullptr) return;

        if(_mat != lastMat){
            updateMaterial(*_mat);
            //_mat->DisableKeyword("SKINNED");
            /*#ifdef USE_INSTANCING_MATRIX43
            _mat->EnableKeyword("INSTANCINGMATRIX43");
            #else
            _mat->EnableKeyword("INSTANCING");
            #endif*/
        }
        
        lastMat = _mat;
        if(cm.trans.size() > 0){
            Graphics::DrawMeshInstancing(*mesh, *_mat, &cm.trans[0], cm.trans.size());
        }
        for(uint32_t bufferId: cm.buffers){
            InstancingBuffer* buffer = instancingBufferView->Get(bufferId);
            if(buffer != nullptr) Graphics::DrawMeshInstancing(*mesh, *_mat, *buffer, buffer->Count());
        }
    });
    }
    lastMat = nullptr;

    auto drawSkinned = [&](Mesh& mesh, Material& mat, const Matrix4& transform, AlignedVector<Matrix4>& pose, uint32_t bufferId){
        auto* buffer = uniformBufferView->Get(bufferId);
        if(buffer && mat.CurrentShader().drawTypes[static_cast<int>(Shader::DrawType::SkinnedDraw2)]){
            Graphics::DrawMeshSkinned(mesh, mat, transform, buffer, static_cast<int>(pose.size()));
        }else{
            Graphics::DrawMeshSkinned(mesh, mat, transform, pose.data(), static_cast<int>(pose.size()));
        }
    };

    // ---------------Submiting SkinnedDrawCommands-----------------
    {
    OD_PROFILE_SCOPE("RendererList::Submit2::skinnedDrawCommands");
    skinnedDrawCommands.Each2([&](auto& cm){
        Material* _mat = overrideMaterial != INVALID_RESOURCE_ID ? materialView->Get(overrideMaterial) : materialView->Get(cm.material);
        Mesh* mesh = meshView->Get(cm.meshs);
        if(_mat == nullptr || mesh == nullptr || cm.posePalette == nullptr) return;

        if(_mat != lastMat){
            updateMaterial(*_mat);
        }

        lastMat = _mat;
        //if(skipEntityId) cm.perDrawData.Int_0_SetMask(0, false);
        drawSkinned(*mesh, *_mat, cm.trans, *cm.posePalette, cm.skinnedData);
    });
    }
    lastMat = nullptr;
    {
    OD_PROFILE_SCOPE("RendererList::Submit2::skinnedDrawCommandsNorSort");
    skinnedDrawCommandsNorSort.Each2([&](auto& cm){
        Material* _mat = overrideMaterial != INVALID_RESOURCE_ID ? materialView->Get(overrideMaterial) : materialView->Get(cm.material);
        Mesh* mesh = meshView->Get(cm.meshs);
        if(_mat == nullptr || mesh == nullptr || cm.posePalette == nullptr) return;

        if(_mat != lastMat){
            updateMaterial(*_mat);
        }

        lastMat = _mat;

        //if(skipEntityId) cm.perDrawData.Int_0_SetMask(0, false);

        drawSkinned(*mesh, *_mat, cm.trans, *cm.posePalette, cm.skinnedData);
    });
    }
    lastMat = nullptr;

    {
    OD_PROFILE_SCOPE("RendererList::Submit2::skinnedDrawCommandsNorSort"); //TODO: Review this and maybe rename
    sortDrawMultTypeCommands.Each2([&](auto& cm){//TODO: Review this and maybe rename
        Material* _mat = overrideMaterial != INVALID_RESOURCE_ID ? materialView->Get(overrideMaterial) : materialView->Get(cm.material);
        Mesh* mesh = meshView->Get(cm.meshs);
        if(_mat == nullptr || mesh == nullptr) return;

        if(_mat != lastMat){
            updateMaterial(*_mat);
        }

        lastMat = _mat;

        if(cm.type == DrawMultTypeCommand::Type::Stand){
            Graphics::DrawMesh(*mesh, *_mat, cm.standTrans);//, &cm.perDrawData);
        }
        if(cm.type == DrawMultTypeCommand::Type::Skinned){
            if(cm.skinnedPosePalette != nullptr) drawSkinned(*mesh, *_mat, cm.skinnedTrans, *cm.skinnedPosePalette, cm.skinnedBuffer);
        }
        if(cm.type == DrawMultTypeCommand::Type::Instancing){
            InstancingBuffer* buffer = instancingBufferView->Get(cm.instancingBuffer);
            if(buffer != nullptr) Graphics::DrawMeshInstancing(*mesh, *_mat, *buffer, buffer->Count());
        }

    });
    }
    lastMat = nullptr;

}
}
