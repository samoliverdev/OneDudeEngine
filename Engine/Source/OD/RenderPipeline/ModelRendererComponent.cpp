#include "OD/pch.h"
#include "ModelRendererComponent.h"
#include "StandRenderPipeline.h"
#include "OD/Graphics/Model.h"
#include "OD/Graphics/Material.h"
#include "OD/Core/ImGui.h"
#include "OD/Serialization/CerealImGui.h"

namespace OD{

int ModelRendererComponent::GetLodThresholdPermille(size_t index) const{
    int previous = 1000;
    for(size_t i = 0; i <= index; ++i){
        const int height = i < lodThresholdsPermille.size() ? lodThresholdsPermille[i] : previous / 2;
        previous = std::clamp(height, 0, previous);
    }
    return previous;
}

Vector2 ModelRendererComponent::GetLodRange(int level) const{
    if(!useLods || level < 0 || !model) return {-1, 0};
    const auto& levels = model->GetLodLevels();
    if(levels.size() < 2) return {-1, 0};
    const auto it = std::lower_bound(levels.begin(), levels.end(), level);
    if(it == levels.end() || *it != level) return {-1, 0};
    const size_t index = it - levels.begin();
    return {index + 1 == levels.size() ? 0.0f : GetLodThresholdPermille(index) / 1000.0f,
            index == 0 ? std::numeric_limits<float>::infinity() : GetLodThresholdPermille(index - 1) / 1000.0f};
}

void ModelRendererComponent::DrawLodControls(){
    ImGui::Checkbox("Use model LODs", &useLods);
    if(!useLods) return;
    if(!model || model->GetLodLevels().size() < 2){
        ImGui::TextDisabled("Name model nodes or meshes with _LOD0, _LOD1, ...");
        return;
    }
    const auto& levels = model->GetLodLevels();
    const int count = static_cast<int>(levels.size());
    // Edges run from 100% on the left to 0% on the right.
    std::vector<int> edges(count + 1, 0);
    edges.front() = 1000;
    for(int i = 1; i < count; ++i) edges[i] = GetLodThresholdPermille(i - 1);
    auto moveEdge = [&](int edge, int height){
        height = std::clamp(height, edges[edge + 1], edges[edge - 1]);
        if(height == edges[edge]) return;
        edges[edge] = height;
        // Freeze the other displayed boundaries, including implicit defaults.
        if(lodThresholdsPermille.size() < levels.size() - 1) lodThresholdsPermille.resize(levels.size() - 1);
        std::copy(edges.begin() + 1, edges.end() - 1, lodThresholdsPermille.begin());
    };

    ImGui::PushID(this);
    ImGui::PushID(model.get());
    ImGuiStorage* state = ImGui::GetStateStorage();
    const ImGuiID selectionKey = ImGui::GetID("selected level");
    const ImGuiID dragKey = ImGui::GetID("dragged edge");
    const ImGuiID startKey = ImGui::GetID("initial height");
    int selected = std::clamp(state->GetInt(selectionKey), 0, count - 1);
    const float width = std::max(1.0f, ImGui::GetContentRegionAvail().x);
    const float height = ImGui::GetTextLineHeight() * 2.0f + ImGui::GetStyle().FramePadding.y * 3.0f;
    const ImVec2 top = ImGui::GetCursorScreenPos();
    auto edgeX = [&](int index){ return top.x + width * (1000 - edges[index]) / 1000.0f; };
    ImGui::InvisibleButton("##LOD bar", ImVec2(width, height));
    int nearest = -1;
    if(ImGui::IsItemHovered()){
        float hitRadius = ImGui::GetFontSize() * 0.4f;
        for(int i = 1; i < count; ++i){
            const float distance = std::abs(ImGui::GetMousePos().x - edgeX(i));
            if(distance < hitRadius){
                hitRadius = distance;
                nearest = i;
            }
        }
        if(ImGui::IsItemClicked()){
            state->SetInt(dragKey, nearest);
            if(nearest > 0){
                selected = nearest - 1;
                state->SetInt(startKey, edges[nearest]);
            }else{
                selected = 0;
                while(selected + 1 < count && ImGui::GetMousePos().x >= edgeX(selected + 1)) ++selected;
            }
        }
    }
    const int dragged = ImGui::IsItemActive() ? state->GetInt(dragKey, -1) : -1;
    if(nearest > 0 || dragged > 0) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
    if(dragged > 0 && dragged < count && ImGui::IsMouseDragging(ImGuiMouseButton_Left)){
        const float delta = ImGui::GetMouseDragDelta(ImGuiMouseButton_Left).x / width;
        moveEdge(dragged, state->GetInt(startKey) - static_cast<int>(std::lround(delta * 1000)));
    }

    static constexpr ImU32 colors[] = {
        IM_COL32(52, 113, 68, 255), IM_COL32(51, 96, 142, 255), IM_COL32(133, 91, 46, 255),
        IM_COL32(111, 79, 131, 255), IM_COL32(44, 111, 112, 255)
    };
    ImDrawList* draw = ImGui::GetWindowDrawList();
    for(int i = 0; i < count; ++i){
        const float left = edgeX(i), right = edgeX(i + 1);
        if(right <= left) continue;
        draw->AddRectFilled({left, top.y}, {right, top.y + height}, ImGui::GetColorU32(colors[i % IM_ARRAYSIZE(colors)]));
        const std::string label = "LOD" + std::to_string(levels[i]);
        char percentLabel[16];
        std::snprintf(percentLabel, sizeof(percentLabel), "%g%%", edges[i + 1] / 10.0);
        auto centerText = [&](const char* text, float y, ImU32 color){
            const float textWidth = ImGui::CalcTextSize(text).x;
            if(right - left >= textWidth + 4.0f){
                draw->AddText({(left + right - textWidth) * 0.5f, y}, ImGui::GetColorU32(color), text);
            }
        };
        const float labelY = top.y + ImGui::GetStyle().FramePadding.y;
        centerText(label.c_str(), labelY, IM_COL32_WHITE);
        centerText(percentLabel, labelY + ImGui::GetTextLineHeight(), IM_COL32(255, 255, 255, 210));
        if(i == selected) draw->AddRectFilled({left, top.y + height - 2}, {right, top.y + height}, ImGui::GetColorU32(ImGuiCol_Text));
    }
    for(int i = 1; i < count; ++i){
        const ImU32 color = ImGui::GetColorU32(i == dragged || i == nearest ? ImGuiCol_Text : ImGuiCol_Border);
        draw->AddLine({edgeX(i), top.y}, {edgeX(i), top.y + height}, color, 2.0f);
    }
    if(dragged > 0 && dragged < count) ImGui::SetTooltip("%.1f%%", edges[dragged] / 10.0f);
    else ImGui::SetItemTooltip("Click a level to select it. Drag a divider to change its minimum screen height.");

    // The picker also reaches levels whose segment is too narrow to click.
    ImGui::SetNextItemWidth(std::min(width * 0.4f, ImGui::GetFontSize() * 7.0f));
    const std::string preview = "LOD" + std::to_string(levels[selected]);
    if(ImGui::BeginCombo("##LOD level", preview.c_str())){
        for(int i = 0; i < count; ++i){
            const std::string label = "LOD" + std::to_string(levels[i]);
            if(ImGui::Selectable(label.c_str(), selected == i)) selected = i;
            if(selected == i) ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }
    if(width >= ImGui::GetFontSize() * 17.0f) ImGui::SameLine();
    ImGui::SetNextItemWidth(std::min(width * 0.3f, ImGui::GetFontSize() * 4.0f));
    ImGui::BeginDisabled(selected == count - 1);
    float percent = edges[selected + 1] / 10.0f;
    if(ImGui::InputFloat("Min height (%)", &percent, 0, 0, "%.1f") && std::isfinite(percent)){
        moveEdge(selected + 1, static_cast<int>(std::lround(std::clamp(percent, 0.0f, 100.0f) * 10)));
    }
    ImGui::EndDisabled();
    state->SetInt(selectionKey, selected);
    ImGui::PopID();
    ImGui::PopID();
}

void ModelRendererComponent::OnGui(Entity& e, Scene& scene){
    ModelRendererComponent& mesh = scene.GetComponent<ModelRendererComponent>(e);

    if(ImGui::TreeNode("localTransform")){
        Transform::OnGui(mesh.localTransform);
        ImGui::TreePop();
    }

    std::string ss("model");
    if(ImGui::DrawAsset<Model>(ss, mesh.model)){
        mesh.SetModel(mesh.model);
    }
    mesh.DrawLodControls();

    int subMeshIndex = mesh.subMeshIndex;
    if(ImGui::DragInt("subMeshIndex", &subMeshIndex)){
        mesh.SetSubMeshIndex(subMeshIndex);
    }

    if(mesh.model && ImGui::TreeNode("materialSlots")){
        int index = 0;
        for(auto i: mesh.materialsOverride){
            std::string name = "["+std::to_string(index)+"]";
            ImGui::DrawAsset<Material>(name, mesh.materialsOverride[index], mesh.model->materials[index]);
            index += 1;
        }

        ImGui::TreePop();
    }

    if(mesh.model != nullptr && mesh.model->renderTargets.size() != mesh.renderTargetVisibility.size()){
        mesh.renderTargetVisibility.resize(mesh.model->renderTargets.size());
        //for(auto& i: mesh.renderTargetVisibility) i = true;
        for(int i = 0; i < mesh.renderTargetVisibility.size(); i++){
            mesh.renderTargetVisibility[i] = true;
        }
    }
    if(mesh.model && ImGui::TreeNode("renderTargetVisibility")){
        for(int i = 0; i < mesh.renderTargetVisibility.size(); ++i){
            bool temp = mesh.renderTargetVisibility[i];
            if(ImGui::Checkbox(
                mesh.model->skeleton.GetJointName(mesh.model->renderTargets[i].bindPoseIndex).c_str(), 
                &temp
            )){
                mesh.renderTargetVisibility[i] = temp;
            }
        }
        ImGui::TreePop();
    }

    ImGui::DrawAsset<Material>("customShadowPass", mesh.customShadowPass);
    ImGui::Checkbox("CastShadow", &mesh.castShadow);
    ImGui::Checkbox("Draw", &mesh.draw);
    ImGui::DrawEnumCombo<OccluderType>("Occluder Type", &mesh.occluderType);
    ImGui::SetItemTooltip("Use opaque geometry. A box should fit inside the solid part of the model.");
    if(mesh.occluderType == OccluderType::Box){
        ImGui::DragFloat3("Occluder Center", &mesh.occluderBox.center.x, 0.05f);
        ImGui::DragFloat3("Occluder Size", &mesh.occluderBox.size.x, 0.05f, 0.001f, 100000.0f, "%.3f", ImGuiSliderFlags_AlwaysClamp);
        ImGui::BeginDisabled(mesh.model == nullptr);
        if(ImGui::Button("Fit to Model AABB")){
            const AABB bounds = mesh.GetAABB();
            mesh.occluderBox.center = bounds.center;
            mesh.occluderBox.size = bounds.extents * 2.0f;
        }
        ImGui::EndDisabled();
    }

    /*ImGui::Spacing(); ImGui::Spacing(); 

    if(mesh.model != nullptr && ImGui::TreeNode("Info")){
        ImGui::Text("Mesh: %zd", mesh.model->meshs.size());
        ImGui::Text("Materials: %zd", mesh.model->materials.size());
        //ImGui::Text("Animations: %zd", mesh.model()->animations.size());
        ImGui::TreePop();
    }*/
}

void ModelRendererComponent::SetModel(Ref<Model> m){
    model = m;
    if(!model){
        materialsOverride.clear();
        renderTargetVisibility.clear();
        boundingVolume = {};
        return;
    }
    materialsOverride.resize(model->materials.size());
    renderTargetVisibility.resize(model->renderTargets.size());
    //for(auto& i: renderTargetVisibility) i = true;
    for(int i = 0; i < renderTargetVisibility.size(); i++){
        renderTargetVisibility[i] = true;
    }

    boundingVolume = Model::GenerateAABB(*model);
    //boundingVolumeSphere = Model::GenerateSphereBV(*model);
}

AABB ModelRendererComponent::GetAABB() const {
    return boundingVolume;
}

AABB ModelRendererComponent::GetGlobalAABB(TransformComponent& transform){
    //Get global scale thanks to our transform
    const Vector3 globalCenter{ transform.GlobalModelMatrix() * Vector4(boundingVolume.center, 1) };

    // Scaled orientation
    const Vector3 right = transform.Right() * boundingVolume.extents.x;
    const Vector3 up = transform.Up() * boundingVolume.extents.y;
    const Vector3 forward = transform.Forward() * boundingVolume.extents.z;

    const float newIi = math::abs(math::dot(Vector3{ 1.f, 0.f, 0.f }, right)) +
        math::abs(math::dot(Vector3{ 1.f, 0.f, 0.f }, up)) +
        math::abs(math::dot(Vector3{ 1.f, 0.f, 0.f }, forward));

    const float newIj = math::abs(math::dot(Vector3{ 0.f, 1.f, 0.f }, right)) +
        math::abs(math::dot(Vector3{ 0.f, 1.f, 0.f }, up)) +
        math::abs(math::dot(Vector3{ 0.f, 1.f, 0.f }, forward));

    const float newIk = math::abs(math::dot(Vector3{ 0.f, 0.f, 1.f }, right)) +
        math::abs(math::dot(Vector3{ 0.f, 0.f, 1.f }, up)) +
        math::abs(math::dot(Vector3{ 0.f, 0.f, 1.f }, forward));

    AABB result = AABB(globalCenter, newIi, newIj, newIk);
    result.Expand(transform.Scale());
    return result;
}

AABB ModelRendererComponent::GetGlobalAABB(Transform& transform){
    //Get global scale thanks to our transform
    const Vector3 globalCenter{ transform.GetModelMatrix() * Vector4(boundingVolume.center, 1) };

    // Scaled orientation
    const Vector3 right = transform.Right() * boundingVolume.extents.x;
    const Vector3 up = transform.Up() * boundingVolume.extents.y;
    const Vector3 forward = transform.Forward() * boundingVolume.extents.z;

    const float newIi = math::abs(math::dot(Vector3{ 1.f, 0.f, 0.f }, right)) +
        math::abs(math::dot(Vector3{ 1.f, 0.f, 0.f }, up)) +
        math::abs(math::dot(Vector3{ 1.f, 0.f, 0.f }, forward));

    const float newIj = math::abs(math::dot(Vector3{ 0.f, 1.f, 0.f }, right)) +
        math::abs(math::dot(Vector3{ 0.f, 1.f, 0.f }, up)) +
        math::abs(math::dot(Vector3{ 0.f, 1.f, 0.f }, forward));

    const float newIk = math::abs(math::dot(Vector3{ 0.f, 0.f, 1.f }, right)) +
        math::abs(math::dot(Vector3{ 0.f, 0.f, 1.f }, up)) +
        math::abs(math::dot(Vector3{ 0.f, 0.f, 1.f }, forward));

    AABB result = AABB(globalCenter, newIi, newIj, newIk);
    result.Expand(transform.Scale());
    return result;
}

void DrawPoseNode(Skeleton& skeleton, Pose& pose, int index){
    std::string name = skeleton.GetJointName(index) + "_" + std::to_string(index);
    std::vector<int> ch = pose.GetChildrens(index);

    ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow;
    if(ch.size() == 0) flags |= ImGuiTreeNodeFlags_Leaf;

    if(ImGui::TreeNodeEx(name.c_str(), flags)){
        for(auto i: ch){
            DrawPoseNode(skeleton, pose, i);
        }
        ImGui::TreePop();
    }
}

void SkinnedModelRendererComponent::CreateSkeletonEntites(Entity& selfEntity, Scene& scene){
    skeletonEntities.clear();
    UpdatePosePalette();
    Pose& pose = model->skeleton.GetBindPose();
    TransformComponent& selfTransform = scene.GetComponent<TransformComponent>(selfEntity);

    for(int i = 0; i < pose.Size(); i++){
        Entity e = scene.AddEntity(model->skeleton.GetJointName(i));
        scene.AddComponent<GizmosDrawComponent>(e);
        skeletonEntities.push_back(e);
    }

    for(int i = 0; i < pose.Size(); i++){
        TransformComponent& trans = scene.GetComponent<TransformComponent>(skeletonEntities[i]);
        int parent = pose.GetParent(i);

        if(parent < 0){
            scene.SetParent(selfEntity, skeletonEntities[i]);
            trans.SetLocalModelMatrix(localTransform.GetModelMatrix() * skeletonTransform.GetModelMatrix() * pose.GetLocalMatrix(i));
        } else {
            scene.SetParent(skeletonEntities[parent], skeletonEntities[i]);
            trans.SetLocalModelMatrix(pose.GetLocalMatrix(i));
        }  
    }
}

void SkinnedModelRendererComponent::UpdateSkeletonEntites(Pose& pose, Scene& scene){
    for(int i = 0; i < skeletonEntities.size(); i++){
        TransformComponent& trans = scene.GetComponent<TransformComponent>(skeletonEntities[i]);
        InfoComponent& info = scene.GetComponent<InfoComponent>(skeletonEntities[i]);
        int parent = pose.GetParent(i);
        
        if(parent < 0){
            trans.SetLocalModelMatrix(localTransform.GetModelMatrix() * skeletonTransform.GetModelMatrix() * pose.GetLocalMatrix(i));
        } else {
            trans.SetLocalModelMatrix(pose.GetLocalMatrix(i));
        }  
        
        /*Transform t = Transform(animatedPose.GetLocalMatrix(i));
        trans.LocalPosition(t.LocalPosition());
        trans.LocalRotation(t.LocalRotation());*/
        
        //LogWarning("Update Bone: %s", info.name.c_str());
    }
}

void SkinnedModelRendererComponent::UpdateSkeletonEntitesIn(Pose& pose, Scene& scene){
    for(int i = 0; i < skeletonEntities.size(); i++){
        TransformComponent& trans = scene.GetComponent<TransformComponent>(skeletonEntities[i]);
        pose.SetLocalTransform(i, Transform(trans.LocalPosition(), trans.LocalRotation(), trans.LocalScale()));
    }
}

void SkinnedModelRendererComponent::CreateSkeletonEntites2(Entity& selfEntity, Scene& scene){
    skeletonEntities2.clear();
    UpdatePosePalette();
    Pose& pose = model->skeleton.GetBindPose();
    TransformComponent& selfTransform = scene.GetComponent<TransformComponent>(selfEntity);

    for(int i = 0; i < skeletonSockets.size(); i++){
        Entity e = scene.AddEntity(model->skeleton.GetJointName(skeletonSockets[i]));
        scene.SetParent(selfEntity, e);
        scene.AddComponent<GizmosDrawComponent>(e);
        skeletonEntities2.push_back(e);
    }
}

void SkinnedModelRendererComponent::UpdateSkeletonEntites2(Pose& animatedPose, Scene& scene){
    for(int i = 0; i < skeletonEntities2.size(); i++){
        TransformComponent& trans = scene.GetComponent<TransformComponent>(skeletonEntities2[i]);
        Transform pose = animatedPose.GetGlobalTransform(skeletonSockets[i]);
        trans.LocalPosition(pose.Position());
        trans.LocalRotation(pose.Rotation());
    }
}

void SkinnedModelRendererComponent::OnGui(Entity& e, Scene& scene){
    SkinnedModelRendererComponent& mesh = scene.GetComponent<SkinnedModelRendererComponent>(e);

    ImGui::Checkbox("Draw", &mesh.draw);

    if(ImGui::TreeNode("localTransform")){
        Transform::OnGui(mesh.localTransform);
    }
    if(ImGui::TreeNode("skeletonTransform")){
        Transform::OnGui(mesh.skeletonTransform);
    }

    std::string ss("model");
    if(ImGui::DrawAsset<Model>(ss, mesh.model)){
        mesh.SetModel(mesh.model);
    }
    mesh.DrawLodControls();

    int subMeshIndex = mesh.subMeshIndex;
    if(ImGui::DragInt("subMeshIndex", &subMeshIndex)){
        mesh.SetSubMeshIndex(subMeshIndex);
    }

    if(mesh.model && ImGui::TreeNode("materialSlots")){
        int index = 0;
        for(auto i: mesh.materialsOverride){
            std::string name = "["+std::to_string(index)+"]";
            ImGui::DrawAsset<Material>(name, mesh.materialsOverride[index], mesh.model->materials[index]);
            index += 1;
        }

        ImGui::TreePop();
    }   

    if(mesh.model != nullptr && mesh.model->renderTargets.size() != mesh.renderTargetVisibility.size()){
        mesh.renderTargetVisibility.resize(mesh.model->renderTargets.size());
        //for(auto& i: mesh.renderTargetVisibility) i = true;
        for(int i = 0; i < mesh.renderTargetVisibility.size(); i++){ 
            mesh.renderTargetVisibility[i] = true;
        }
    }
    if(mesh.model && ImGui::TreeNode("renderTargetVisibility")){
        for(int i = 0; i < mesh.renderTargetVisibility.size(); ++i){
            bool temp = mesh.renderTargetVisibility[i];
            if(ImGui::Checkbox(
                mesh.model->skeleton.GetJointName(mesh.model->renderTargets[i].bindPoseIndex).c_str(), 
                &temp
            )){
                mesh.renderTargetVisibility[i] = temp;
            }
        }
        ImGui::TreePop();
    }

    ImGui::Checkbox("updateWhenOffscreen", &mesh.updateWhenOffscreen);

    ImGui::DrawAsset<Material>("customShadowPass", mesh.customShadowPass);
    ImGui::Checkbox("CastShadow", &mesh.castShadow);
    ImGui::Checkbox("Draw", &mesh.draw);
    ImGui::Checkbox("UseSkinnedData", &mesh.useSkinnedData);

    /*if(mesh.model == nullptr){
        ImGui::Text("Path: None");
    } else {
        ImGui::Text("Path: %s", mesh.model->Path().c_str());
    }

    int subMeshIndex = mesh.subMeshIndex;
    if(ImGui::DragInt("subMeshIndex", &subMeshIndex)){
        mesh.SetSubMeshIndex(subMeshIndex);
    }

    if(ImGui::TreeNode("materialSlots")){
        int index = 0;
        for(auto i: mesh.materialsOverride){
            std::string name = "["+std::to_string(index)+"]";
            //ImGui::DrawMaterialAsset(name, mesh.materialsOverride[index], mesh.model->materials[index]);
            ImGui::DrawAsset<Material>(name, mesh.materialsOverride[index], mesh.model->materials[index]);
            index += 1;
        }

        ImGui::TreePop();
    }

    ImGui::Spacing(); ImGui::Spacing();*/ 

    if(mesh.model != nullptr && ImGui::TreeNode("Info")){
        ImGui::Text("Mesh: %zd", mesh.model->meshs.size());
        ImGui::Text("Materials: %zd", mesh.model->materials.size());
        //ImGui::Text("Animations: %zd", mesh.model()->animations.size());
        ImGui::TreePop();
    }

    if(mesh.model == nullptr) return;

    if(ImGui::TreeNode("Debug")){
        Pose& pose = mesh.model->skeleton.GetBindPose();
        for(int i = 0; i < pose.Size(); i++){
            if(pose.GetParent(i) >= 0) continue;

            DrawPoseNode(mesh.model->skeleton, pose, i);
        }

        ImGui::TreePop();
    }
}

}
