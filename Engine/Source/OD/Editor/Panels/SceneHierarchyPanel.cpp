#include "OD/pch.h"
#include "SceneHierarchyPanel.h"
#include "OD/Editor/Editor.h"
#include "OD/Core/ImGui.h"
#include "OD/Core/Input.h"
#include "OD/Scene/Scripts.h"
#include "OD/RenderPipeline/CameraComponent.h"
#include "OD/RenderPipeline/GpuDrivenRenderer.h"
#include "OD/RenderPipeline/LightComponent.h"
#include "OD/RenderPipeline/MeshRendererComponent.h"
#include "OD/RenderPipeline/ModelRendererComponent.h"
#include "OD/RenderPipeline/EnvironmentComponent.h"
#include "OD/Physics/PhysicsSystem.h"
#include "OD/Platform/Platform.h"
#include "OD/Graphics/Model.h"
//#include "OD/AnimationSystem/Animator.h"
#include <imgui/imgui_internal.h>

namespace OD{

bool _toDestroy = false;
entt::entity _toDestroyEntity;

entt::entity _savePrefab = entt::null;

SceneHierarchyPanel::SceneHierarchyPanel(){
    name = "SceneHierarchyPanel";
    show = true;
}

void SceneHierarchyPanel::OnGui(){
    if(scene == nullptr) return;

    //if(ImGui::Begin("Scene Hierarchy")){
    ImGui::Begin("Scene Hierarchy");
        if(editor->IsEditingPrefab()){
            ImGui::TextUnformatted(std::filesystem::path(editor->prefabEditPath).filename().string().c_str());
            if(ImGui::Button("Back to Scene")) ImGui::OpenPopup("Leave Prefab Editing");
            ImGui::SameLine();
            if(ImGui::Button("Save Prefab")) editor->prefabEditAction = Editor::PrefabEditAction::Save;
            ImGui::SameLine();
            if(ImGui::Button("Save & Back")) editor->prefabEditAction = Editor::PrefabEditAction::SaveAndBack;
            if(editor->prefabSaveFailed) ImGui::TextUnformatted("Could not save prefab. See the log for details.");

            if(ImGui::BeginPopupModal("Leave Prefab Editing", nullptr, ImGuiWindowFlags_AlwaysAutoResize)){
                ImGui::TextUnformatted("Return to the scene? Changes since the last save will be discarded.");
                if(ImGui::Button("Discard and Return")){
                    editor->prefabEditAction = Editor::PrefabEditAction::Discard;
                    ImGui::CloseCurrentPopup();
                }
                ImGui::SameLine();
                if(ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
                ImGui::EndPopup();
            }
            ImGui::Separator();
        }
        /*_scene->GetRegistry().sort<InfoComponent>([](const auto &lhs, const auto &rhs) {
            return lhs.id() < rhs.id();
        });*/

        scene->GetRegistry().sort<InfoComponent>([](const entt::entity lhs, const entt::entity rhs) {
            return lhs < rhs;
        });

        /*Vector3 camPos = scene->GetMainCamera2().GetComponent<TransformComponent>().Position();
        scene->GetRegistry().sort<TransformComponent>([&](const TransformComponent& lhs, const TransformComponent& rhs) {
            return math::distance(camPos, lhs.localPosition) < math::distance(camPos, rhs.localPosition);
        });*/

        auto view = scene->GetRegistry().view<TransformComponent, InfoComponent>();
        view.use<InfoComponent>();
        for(auto e: view){
            //Entity _e(e, scene);
            DrawEntityNode(e, true);
        }

        /*auto v = _scene->GetRegistry().view<entt::entity>();
        for(auto it = v.rbegin(), last = v.rend(); it != last; ++it){
            Entity _e(*it, _scene);
            DrawEntityNode(_e, true);
        }*/
        
        /*auto v = _scene->GetRegistry().view<entt::entity>();
        std::for_each(v.rbegin(), v.rend(), [&](entt::entity e){
            Entity _e(e, _scene);
            DrawEntityNode(_e, true);
        });*/

        /*_scene->GetRegistry().view<entt::entity>().each([&](auto e){
            Entity _e(e, _scene);
            DrawEntityNode(_e, true);
        });*/

        /*if(toDestroy.IsValid()){
            _scene->DestroyEntity(toDestroy.id());
            _editor->SetSelectionEntity(Entity());
            toDestroy = Entity();
            return;
        }*/
        
        if(_toDestroy){
            LogInfo("To Destroy Entity2: %u", (unsigned int)_toDestroyEntity);
            editor->SetSelectionEntity(EntityNull);
            scene->DestroyEntityImmediate(_toDestroyEntity); //scene->DestroyEntity(_toDestroyEntity);
            _toDestroy = false;
            return;
        }

        //if(ImGui::IsMouseDown(0) && ImGui::IsWindowHovered() && !ImGui::GetIO().KeyShift){
        if(ImGui::IsMouseDown(0) && ImGui::IsWindowHovered() && !Input::IsKey(KeyCode::LShift)){
            //_editor->_selectionEntity = Entity();
            editor->SetSelectionEntity(EntityNull);
        }

        if(ImGui::BeginPopupContextWindow(0, ImGuiPopupFlags_MouseButtonRight | ImGuiPopupFlags_NoOpenOverItems)){
            if(ImGui::MenuItem("Create Empty Entity")){
                auto entity = scene->AddEntity("Empty Entity");
                if(editor->IsEditingPrefab()) scene->SetParent(editor->prefabEditRoot, entity);
            }
            if(ImGui::MenuItem("Add Prefab")){
                std::string path = Platform::OpenFile("*.prefab");
                if(!path.empty()){
                    auto entity = scene->InstantiatePrefab(path.c_str());
                    if(editor->IsEditingPrefab() && entity != EntityNull){
                        scene->SetParent(editor->prefabEditRoot, entity);
                    }
                }
            }
            ImGui::EndPopup();
        }

        /*ImGui::Button("test", ImGui::GetContentRegionAvail());
        if(ImGui::BeginDragDropTarget()){
            const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("EntityMoveDragDrop");
            if(payload != nullptr){
                Entity* path = (Entity*)payload->Data;
                LogInfo("this: %s", path->GetComponent<InfoComponent>().name.c_str());
                if(path->IsValid()){}
            }
            ImGui::EndDragDropTarget();
        }*/

        if(ImGui::IsDragDropActive() && !editor->IsEditingPrefab()){

            ImGui::BeginChild("BottomBar", ImVec2(0,0), false, 0); // Use avail width/height
            //ImGui::Text("Footer");
            ImGui::EndChild();
            if(ImGui::BeginDragDropTarget()){
                const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("EntityMoveDragDrop");
                if(payload != nullptr){
                    Entity* targetEntity = (Entity*)payload->Data;
                    LogInfo("this: %s", scene->GetComponent<InfoComponent>(*targetEntity).name.c_str());
                    if(scene->IsValid(*targetEntity) && scene->GetComponent<InfoComponent>(*targetEntity).Type() != EntityType::PrefabChild){
                        scene->CleanParent(*targetEntity);
                    }
                }

                const ImGuiPayload* payload2 = ImGui::AcceptDragDropPayload("FILE_MOVE_PAYLOAD");
                if(payload2 != nullptr){
                    std::filesystem::path* path = (std::filesystem::path*)payload2->Data;

                    auto getExtension = [](const std::filesystem::path& path) -> std::string {
                        return path.has_extension() ? path.extension().string() : "";
                    };
                    auto getFileNameWithoutExtension = [](const std::filesystem::path& path) -> std::string {
                        return path.stem().string();
                    };

                    Model m;
                    if(m.HasFileExtension(getExtension(*path))){
                        auto _path = path->generic_string();
                        //std::replace(_path.begin(), _path.end(), '\\', '/');

                        Ref<Model> model = ResourceManager::Get().LoadByPath<Model>(_path);
                        Entity mEntity = scene->AddEntity(getFileNameWithoutExtension(*path));
                        ModelRendererComponent& mRenderer = scene->AddComponent<ModelRendererComponent>(mEntity);
                        mRenderer.SetModel(model);
                    }

                    if(getExtension(*path) == ".prefab"){
                        scene->InstantiatePrefab(path->string().c_str());
                        //scene->InstantiatePrefab(*AssetManager::Get().LoadAsset<Prefab>(path->string()));
                    }

                    LogInfo("Reciving File: %s", path->string().c_str());
                }

                ImGui::EndDragDropTarget();
            }

        }
        
        //ImGui::End();
        //ImGui::EndChild();
    //}
    ImGui::End();

    if(Input::IsKeyDown(KeyCode::Delete) && editor->SelectedEntitiesCount() > 0){
        for(auto& i: editor->_selectedEntities){
            if(i != editor->prefabEditRoot && scene->IsValid(i)) scene->DestroyEntity(i);
        }
        editor->UnselectAll();
    }
}

void SceneHierarchyPanel::DrawEntityNode(Entity entity, bool root){
    Assert(scene->IsValid(entity));

    TransformComponent& transform = scene->GetComponent<TransformComponent>(entity);
    InfoComponent& info = scene->GetComponent<InfoComponent>(entity);

    Entity children = EntityNull;

    if(root && transform.HasParent()) return;

    if(showHide == false){
        if(info.hidden) return;    
        if(scene->HasComponent<HideInEditor>(entity)) return;
    }

    //ImGui::Text(info.name.c_str());

    EntityType entityType = info.Type();

    int validChildren = 0;
    for(auto i: transform.Children()){
        //Entity e(i, entity.GetScene());
        if(scene->GetComponent<InfoComponent>(i).hidden == false) validChildren += 1;
    }
    if(entityType != EntityType::Stand) validChildren = 0;

    ImGuiTreeNodeFlags flags = 
        (editor->_selectedEntities.count(entity)? ImGuiTreeNodeFlags_Selected : 0) | 
        (validChildren > 0 ? ImGuiTreeNodeFlags_OpenOnArrow : ImGuiTreeNodeFlags_Leaf);
    const bool stageRoot = entity == editor->prefabEditRoot;
    const bool canAddChildren = !editor->IsEditingPrefab() || entityType == EntityType::Stand;
    const bool canEditPrefab = entityType == EntityType::PrefabRoot && !info.PrefabPath().empty() &&
        !scene->Running() && !editor->IsEditingPrefab();
    flags |= ImGuiTreeNodeFlags_SpanAvailWidth;
    if(stageRoot) ImGui::SetNextItemOpen(true, ImGuiCond_Once);

    if(entityType == EntityType::PrefabRoot) ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(ImColor(55, 125, 205)));
    if(entityType == EntityType::PrefabChild) ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(ImColor(55, 155, 205)));

    float prefabButtonX = 0.0f;
    if(canEditPrefab){
        const float width = ImGui::CalcTextSize(">").x + 2.0f * ImGui::GetStyle().FramePadding.x;
        const float offset = ImGui::GetContentRegionAvail().x - width;
        prefabButtonX = ImGui::GetCursorPosX() + offset;

        // Keep the row selectable up to the edit button.
        ImRect labelClip = ImGui::GetCurrentWindow()->ClipRect;
        labelClip.Max.x = ImGui::GetCursorScreenPos().x + offset;
        ImGui::PushClipRect(labelClip.Min, labelClip.Max, true);
    }
    bool opened = ImGui::TreeNodeEx((void*)(uint64_t)(uint32_t)entity, flags, "%s", info.name.c_str());
    if(canEditPrefab) ImGui::PopClipRect();
    
    if(entityType != EntityType::Stand) ImGui::PopStyleColor();
    
    if(!stageRoot && scene->IsValid(entity) && ImGui::BeginDragDropSource()){
        ImGui::SetDragDropPayload("EntityMoveDragDrop", &entity, sizeof(Entity), ImGuiCond_Once);
        ImGui::EndDragDropSource();
    }

    if(ImGui::IsItemClicked()){
        //bool holdMultSelection = ImGui::GetIO().KeyShift; //Input::IsKey(KeyCode::LShift);
        bool holdMultSelection = Input::IsKey(KeyCode::LShift);// && !ImGui::GetIO().WantCaptureKeyboard;

        if(holdMultSelection){
            editor->AddSelectionEntity(entity);
        } else {    
            editor->SetSelectionEntity(entity);
        } 
    }

    if(ImGui::BeginDragDropTarget()){
        const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("EntityMoveDragDrop");
        if(payload != nullptr && payload->IsDelivery()){
            Entity* targetEntity = (Entity*)payload->Data;
            if(scene->IsValid(entity) && scene->IsValid(*targetEntity) && entity != *targetEntity){
                children = *targetEntity;
            }
        }

        const ImGuiPayload* payload2 = ImGui::AcceptDragDropPayload("FILE_MOVE_PAYLOAD");
        if(payload2 != nullptr && payload2->IsDelivery() && canAddChildren){
            std::filesystem::path* path = (std::filesystem::path*)payload2->Data;

            auto getExtension = [](const std::filesystem::path& path) -> std::string {
                return path.has_extension() ? path.extension().string() : "";
            };
            auto getFileNameWithoutExtension = [](const std::filesystem::path& path) -> std::string {
                return path.stem().string();
            };

            Model m;
            if(m.HasFileExtension(getExtension(*path))){
                auto _path = path->generic_string();
                //std::replace(_path.begin(), _path.end(), '\\', '/');

                Ref<Model> model = ResourceManager::Get().LoadByPath<Model>(_path);
                Entity mEntity = scene->AddEntity(getFileNameWithoutExtension(*path));
                ModelRendererComponent& mRenderer = scene->AddComponent<ModelRendererComponent>(mEntity);
                mRenderer.SetModel(model);
                scene->SetParent(entity, mEntity);
            }

            if(getExtension(*path) == ".prefab"){
                auto instance = scene->InstantiatePrefab(path->string().c_str());
                if(instance != EntityNull) scene->SetParent(entity, instance);
            }

            LogInfo("Reciving File: %s", path->string().c_str());
        }
        ImGui::EndDragDropTarget();
    }

    bool entityDeleted = false;
    if(ImGui::BeginPopupContextItem()){
        if(ImGui::MenuItem("Move Up")){
            TransformComponent& trans = scene->GetComponent<TransformComponent>(entity);
            if(trans.HasParent()){
                TransformComponent& parent = scene->GetComponent<TransformComponent>(trans.Parent());
                parent.MoveChildUp(entity);
            }
        }

        if(ImGui::MenuItem("Move Down")){
            TransformComponent& trans = scene->GetComponent<TransformComponent>(entity);
            if(trans.HasParent()){
                TransformComponent& parent = scene->GetComponent<TransformComponent>(trans.Parent());
                parent.MoveChildDown(entity);
            }
        }

        if(ImGui::MenuItem("Create Empty Entity", nullptr, false, canAddChildren)){
            auto emptyEntity = scene->AddEntity("Empty Entity");
            scene->SetParent(entity, emptyEntity);
        }

        if(ImGui::MenuItem("Add Prefab", nullptr, false, canAddChildren)){
            std::string path = Platform::OpenFile("*.prefab");
            if(path.empty() == false){
                auto emptyEntity = scene->InstantiatePrefab(path.c_str());
                if(emptyEntity != EntityNull) scene->SetParent(entity, emptyEntity);
            }
        }


        if(!stageRoot && info.Type() != EntityType::PrefabChild && ImGui::MenuItem("Delete Entity")){
            entityDeleted = true;
            //_toDestroy = true;
            //_toDestroyEntity = entity.id();
        }

        auto applyToContextEntities = [&](auto apply){
            if(editor->_selectedEntities.count(entity)){
                for(Entity selected: editor->_selectedEntities){
                    if(scene->IsValid(selected)) apply(selected);
                }
            }else if(scene->IsValid(entity)){
                apply(entity);
            }
        };

        const bool setStatic = ImGui::MenuItem("Set Static (Include Children)");
        const bool unsetStatic = ImGui::MenuItem("Unset Static (Include Children)");
        if(setStatic || unsetStatic){
            applyToContextEntities([&](Entity target){
                if(setStatic) scene->AddComponentRecursive<StaticRendererComponent>(target);
                else scene->RemoveComponentRecursive<StaticRendererComponent>(target);
            });
        }

        if(ImGui::BeginMenu("GPU-Driven Rendering (Include Children)")){
            const bool enable = ImGui::MenuItem("Enable GPU-Driven");
            const bool disable = ImGui::MenuItem("Disable GPU-Driven");
            const bool enableStatic = ImGui::MenuItem("Enable GPU-Driven and Static");
            const bool disableStatic = ImGui::MenuItem("Disable GPU-Driven and Static");
            if(enable || disable || enableStatic || disableStatic){
                applyToContextEntities([&](Entity target){
                    if(enable || enableStatic) scene->AddComponentRecursive<GpuDrivenRendererComponent>(target);
                    else scene->RemoveComponentRecursive<GpuDrivenRendererComponent>(target);

                    if(enableStatic) scene->AddComponentRecursive<StaticRendererComponent>(target);
                    if(disableStatic) scene->RemoveComponentRecursive<StaticRendererComponent>(target);
                });
            }
            ImGui::EndMenu();
        }

        if(info.Type() == EntityType::Stand && ImGui::MenuItem("Select All Childres")){
            editor->UnselectAll();
            for(auto& i: transform.Children()){
                editor->AddSelectionEntity(i);
            }
        }

        if(info.Type() == EntityType::PrefabRoot && ImGui::MenuItem("Unpack Prefab")){
            scene->UnpackPrefab(entity, false);
        }

        if(info.Type() == EntityType::PrefabRoot && ImGui::MenuItem("Unpack Prefab All")){
            scene->UnpackPrefab(entity, true);
        }

        if(!stageRoot && ImGui::MenuItem("Duplicate Entity")){
            scene->DuplicateEntity(entity);
        }

        if(!editor->IsEditingPrefab() && info.Type() == EntityType::Stand && ImGui::MenuItem("Save Prefab")){
            std::string path = Platform::SaveFile("*.prefab");
            if(path.empty() == false){
                auto relativePath = std::filesystem::relative(path, std::filesystem::current_path());
                std::string pathString = relativePath.string();
                std::replace(pathString.begin(), pathString.end(), '\\', '/');

                Ref<Scene> scene = SceneManager::Get().GetActiveScene();
                scene->Save(pathString.c_str(), entity);
            } 
        }
        ImGui::EndPopup();
    }

    if(canEditPrefab){
        ImGui::SameLine();
        ImGui::SetCursorPosX(prefabButtonX);
        ImGui::PushID(static_cast<int>(entity));
        if(ImGui::SmallButton(">")) editor->RequestPrefabEdit(info.PrefabPath());
        ImGui::SetItemTooltip("Edit Prefab");
        ImGui::PopID();
    }

    if(opened){
        if(entityType == EntityType::Stand){
            for(auto i: transform.Children()){
                DrawEntityNode(i, false);
            }
        }

        ImGui::TreePop();
    }

    if(entityDeleted){
        LogInfo("To Destroy Entity: %u", (unsigned int)entity);

        scene->DestroyEntityImmediate(entity); //scene->DestroyEntity(entity);
        editor->SetSelectionEntity(EntityNull);

        //toDestroy = entity;
    } else if(
        scene->IsValid(children) 
        && scene->GetComponent<InfoComponent>(entity).Type() == EntityType::Stand 
        && scene->GetComponent<InfoComponent>(children).Type() != EntityType::PrefabChild
    ){
        scene->SetParent(entity, children);
    }
}
}
