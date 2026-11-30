#include "OD/pch.h"
#include "Prefab.h"
#include <filesystem>
#include "OD/Core/Application.h"
#include "OD/Core/ImGui.h"
#include "OD/Graphics/Framebuffer.h"
#include "OD/Editor/Editor.h"

namespace OD{

Prefab::Prefab(){

}

Prefab::~Prefab(){
	if(scene != nullptr) delete scene;
}

void Prefab::OnGui(){
    if(!PathIsValid() || path == "Memory"){
        ImGui::TextUnformatted("This prefab has no asset path to preview.");
        return;
    }

    auto* editor = Application::GetModuleByType<Editor>();
    if(editor){
        ImGui::BeginDisabled(!editor->CanEditPrefab());
        if(ImGui::Button("Edit Prefab")) editor->RequestPrefabEdit(path);
        ImGui::EndDisabled();
    }

    Ref<Framebuffer> framebuffer = editor ? editor->AssetPreviewFramebuffer() : nullptr;
    if(!framebuffer || !framebuffer->IsValid() || framebuffer->Width() == 0 || framebuffer->Height() == 0){
        ImGui::TextUnformatted("Prefab preview unavailable.");
        return;
    }

    editor->SetPrefabAssetPreview(path);
    const float width = ImGui::GetContentRegionAvail().x;
    const float aspect = static_cast<float>(framebuffer->Height()) / framebuffer->Width();
    ImGui::Image(framebuffer->ColorAttachmentId(0), ImVec2(width, width * aspect), ImVec2(0, 1), ImVec2(1, 0));
}

//TODO: Create a base scene and load from this base scene
bool Prefab::LoadFromFile(const std::string& inpath){
    auto replacement = std::make_unique<Scene>(true);
    replacement->isPrefab = true;
    Entity replacementRoot = replacement->InstantiatePrefab(inpath.c_str());
    if(replacementRoot == EntityNull) return false;

    path = inpath;
    delete scene;
    scene = replacement.release();
    root = replacementRoot;
    ++revision;
    return true;
}

bool Prefab::LoadFromPackage(const std::string& inpath, Package& package){
	//Assert(false && "Not Fully work becose nested prefabs");

	path = inpath;
    if(scene != nullptr) delete scene;

    scene = new Scene(true);
	scene->isPrefab = true;
    root = scene->InstantiatePrefab(path.c_str(), package);

    return root != EntityNull; //true;
}

void Prefab::Refresh(const std::string& savedPath){
    std::error_code error;
    if(path == savedPath || std::filesystem::equivalent(path, savedPath, error)){
        LoadFromFile(path);
    } else if(scene != nullptr && scene->RefreshPrefab(savedPath)){
        ++revision;
    }
}

std::vector<std::string> Prefab::GetFileAssociations(){
    return {".prefab"};
}

}