#pragma once
#include "OD/Core/Module.h"
#include "OD/Editor/Panels/SceneHierarchyPanel.h"
#include "OD/Editor/Panels/ContentBrowserPanel.h"
#include "OD/Editor/Panels/InspectorPanel.h"
#include "OD/Editor/Panels/ViewportPanel.h"
#include "OD/Editor/Panels/ProfilePanel.h"
#include "OD/Editor/Panels/BuildProfilerPanel.h"
#include "OD/Editor/Panels/RendererStatsPanel.h"
#include "OD/Editor/Panels/GlobalSettingsPanel.h"
#include "OD/Editor/Panels/RuntimeInfoPanel.h"
#include "OD/Editor/Panels/LogPanel.h"
#include "OD/Utils/FixedQueue.h"
#include "EditorCamera.h"
#include "Workspace.h"
#include <functional>
#include <future>
#include "OD/Core/LiveCommands.h"
#include "OD/Graphics/ColorReadback.h"
#include <imgui/imgui.h>

namespace OD{

class Resource;
class Framebuffer;

class OD_API Editor: public Module{
    friend class SceneHierarchyPanel;
    friend class ContentBrowserPanel;
    friend class InspectorPanel;
    friend class ViewportPanel;

public:
    Editor(bool indrawSceneToCustomFramebuffer = true):drawSceneToCustomFramebuffer(indrawSceneToCustomFramebuffer){ name = "Editor"; }

    void OnInit() override;
    void OnExit() override;
    void OnUpdate(float deltaTime) override;
    void OnRender(float deltaTime) override;
    void OnGUI() override;
    void OnResize(int width, int height) override;

    enum class GizmosType{None, Translation, Rotation, Scale};
    
    static Editor* Get();

    inline EditorCamera& EditorCam(){ return editorCam; }

    void PlayScene();
    void RequestViewportCapture(const std::string& path, bool quitWhenDone = false, LiveCommands::Reply reply = {});

    void AddMenuCommand(const std::string path, std::function<void()> command);

    inline Entity GetSelectionEntity(){ return selectionEntity; }
    inline const std::unordered_set<Entity>& GetSelectedEntities() const { return _selectedEntities; }

    inline void SetSelectionAsset(Ref<Resource> asset){
        //selectionAsset = asset;
        selectionQueue.Push(asset);
        selectionOnAsset = true;
    }

    inline void UnselectAll(){
        selectionEntity = EntityNull;
        selectedEntities.clear();
        _selectedEntities.clear();

        //selectionAsset = nullptr;
        selectionQueue.Push(nullptr);
        selectionOnAsset = false;
    }

    inline void AddCustomPanel(EditorPanel* panel){
        mainWorkspace.AddPanel(panel);
    }

    inline Ref<Framebuffer> AssetPreviewFramebuffer(){ return assetPreviewFramebuffer; }

    void SetModelAssetPreview(Ref<Model> model);
    void SetModelAssetPreview(const std::string& path);
    void SetPrefabAssetPreview(Ref<Prefab> prefab);
    void SetPrefabAssetPreview(const std::string& path);
    bool CanEditPrefab() const;
    void RequestPrefabEdit(const std::string& path);

    inline bool DrawSceneToCustomFramebuffer(){ return drawSceneToCustomFramebuffer; }
    bool IsViewportActive() const { return open && drawSceneToCustomFramebuffer; }

    template <class Archive>
    void serialize(Archive & ar){
        ArchiveDumpNVP(ar, sceneHierarchyPanel.show);
        ArchiveDumpNVP(ar, contentBrowserPanel.show);
        ArchiveDumpNVP(ar, inspectorPanel.show);
        ArchiveDumpNVP(ar, viewportPanel.show);
        ArchiveDumpNVP(ar, profilePanel.show);
        ArchiveDumpNVP(ar, rendererStatsPanel.show);
        ArchiveDumpNVP(ar, globalSettingsPanel.show);
        ArchiveDumpNVP(ar, runtimeInfoPanel.show);
        ArchiveDumpNVP(ar, logPanel.show);
    }

    int ExecutionSortPriority() override;

private:
    //static Editor* instance;

    SceneHierarchyPanel sceneHierarchyPanel;
    ContentBrowserPanel contentBrowserPanel;
    InspectorPanel inspectorPanel;
    ViewportPanel viewportPanel;
    ProfilePanel profilePanel;
    BuildProfilerPanel buildProfilerPanel;
    RendererStatsPanel rendererStatsPanel;
    GlobalSettingsPanel globalSettingsPanel; 
    RuntimeInfoPanel runtimeInfoPanel;
    LogPanel logPanel;
    MainWorkspace mainWorkspace;

    Entity selectionEntity = EntityNull;
    std::vector<Entity> selectedEntities;
    std::unordered_set<Entity> _selectedEntities;

    //Ref<Asset> selectionAsset;
    inline Ref<Resource> GetSelectionAsset(){ return selectionQueue.Back(); }
    FixedQueue<Ref<Resource>> selectionQueue{3};//Used to Keep asset alive/loaded for more time and avoid some crachs
    bool selectionOnAsset;

    //bool showSceneHierarchy = true;
    //bool showInspector = true;
    bool open = true;
    std::string viewportCapturePath;
    std::future<ColorReadback> viewportCapture;
    bool quitAfterCapture = false;
    LiveCommands::Reply viewportCaptureReply;
    void FinishViewportCapture();
    void RegisterLiveCommands();
    void OpenScenePath(const std::string& path);

    bool drawSceneToCustomFramebuffer = true;

    struct GizmoInteractionState{
        bool active = false;
        bool isUsing;
        bool isOver;
    };
    GizmoInteractionState gizmoInteractionState;

    struct TransformChangeData{
        TransformComponent oldTrans;
        TransformComponent newTrans;
    };
    std::unordered_map<Entity, TransformChangeData> transformChangesData;

    //bool isOnManipulationGizmos = false;

    bool enableAssetPreview = false;

    Vector2 viewportSize;
    GizmosType gizmoType;
    Ref<Framebuffer> framebuffer;
    std::string curScenePath;
    EditorCamera editorCam;

    ImVec2 viewportBounds[2];

    Ref<Scene> lastScene;
    Ref<Scene> prefabParentScene;
    std::string prefabEditPath;
    Entity prefabEditRoot = EntityNull;
    std::string prefabToEditPath;
    std::vector<Entity> prefabParentSelection;
    EditorCamera prefabParentCamera;
    enum class PrefabEditAction { None, Save, SaveAndBack, Discard };
    PrefabEditAction prefabEditAction = PrefabEditAction::None;
    bool prefabSaveFailed = false;
    Ref<Scene> assetPreviewScene;
    AssetPreviewCamera assetPrevieweCam;
    Ref<Framebuffer> assetPreviewFramebuffer;
    Entity assetPreviewEntity = EntityNull;
    Ref<Model> lastModelAssetPreview;
    Ref<Prefab> lastPrefabAssetPreview;
    unsigned lastPrefabPreviewRevision = 0;

    struct SnapSettings{
        bool enable = false;
        float posGridSize = 0.25f;
        float rotSnapAngle = 15;
    };
    SnapSettings snapSettings;

    enum class GizmoPivotMode { Pivot, Center };
    GizmoPivotMode pivotMode = GizmoPivotMode::Center;

    enum class GizmoSpace { Local, Global };
    GizmoSpace gizmoSpace = GizmoSpace::Local;

    inline void SetSelectionEntity(Entity entity){
        entity = GetTargetSelected(entity);

        selectionEntity = entity;
        selectedEntities.clear();
        _selectedEntities.clear();
        selectedEntities.push_back(entity);
        _selectedEntities.insert(entity);

        selectionOnAsset = false;
    }

    inline void AddSelectionEntity(Entity entity){
        entity = GetTargetSelected(entity);
        
        selectionEntity = entity;
        selectedEntities.push_back(entity);
        _selectedEntities.insert(entity);

        selectionOnAsset = false;
    }

    inline int SelectedEntitiesCount(){ return selectedEntities.size(); }

    Entity GetTargetSelected(Entity input);
    
    void HandleShotcuts();
    void StopScene();
    void NewScene();
    void OpenScene();
    void SaveScene();
    void SaveAsScene();

    bool IsEditingPrefab() const { return prefabParentScene != nullptr; }
    void EnterPrefabEditMode(std::string path);
    bool SavePrefabEdits();
    void LeavePrefabEditMode();

    void DrawMainMenuBar();

    void DrawMainPanel();
    void DrawMainWorkspace();

    void DrawGizmos();
};

}
