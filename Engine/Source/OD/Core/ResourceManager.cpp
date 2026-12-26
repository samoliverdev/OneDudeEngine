#include "OD/pch.h"
#include "ResourceManager.h"
#include "OD/Scene/Prefab.h"
#include <execution>
#include <filesystem>
#include <efsw/efsw.hpp>

namespace OD{

ResourceManager globalAssetManager;

bool ResourceTypesDB::HasAssetByExtension(std::string fileExtension){
    return assetFuncs.find(fileExtension) != assetFuncs.end();
}


ResourceTypesDB& ResourceTypesDB::Get(){
    static ResourceTypesDB global;
    return global;
}

#ifdef USE_WEAK_PTR
std::unordered_map<std::string, WeakRef<Resource>>& ResourceManager::GetDB(Type id){
    return data[id];
}
#else
std::unordered_map<std::string, Ref<Asset>>& AssetManager::GetDB(Type id){
    return data[id];
}
#endif

void ResourceManager::Mount(Package* p){
    packages.push_back(p);
}

void ResourceManager::UnMount(Package* p){
    if(!p) return;
    packages.erase(std::remove(packages.begin(), packages.end(), p), packages.end());
}

void ResourceManager::UnloadAll(){
    //for(auto& [type, db]: data){
        /*for(auto& [path, asset]: db){
            LogWarning("Unload Asset: %s %ld", asset->Path().c_str(), asset.use_count());
            Assert(asset.use_count() == 1);
            asset.reset();  // Explicitly release shared_ptr
        }*/
    //    db.clear();  // Clear inner map
    //}
    //data.clear();  // Then clear the outer map
    
    data.clear(); //Fixme: Crach in Debug Mode and using Engine.dll
}

ResourceManager& ResourceManager::Get(){
    return globalAssetManager;
}

class ResourceManagerFileUpdateListener : public efsw::FileWatchListener {
public:
    ResourceManager* assetManager = nullptr;

    void handleFileAction(
        efsw::WatchID watchid, const std::string& dir,
        const std::string& filename, efsw::Action action,
        std::string oldFilename) override 
    {
        Assert(false && "Outdate becose weak_ptr update");
        /*switch ( action ) {
            case efsw::Actions::Add:
                std::cout << "DIR (" << dir << ") FILE (" << filename << ") has event Added"
                        << std::endl;
                break;
            case efsw::Actions::Delete:
                std::cout << "DIR (" << dir << ") FILE (" << filename << ") has event Delete"
                        << std::endl;
                break;
            case efsw::Actions::Modified:
                std::cout << "DIR (" << dir << ") FILE (" << filename << ") has event Modified"
                    << std::endl;
                break;
            case efsw::Actions::Moved:
                std::cout << "DIR (" << dir << ") FILE (" << filename << ") has event Moved from ("
                        << oldFilename << ")" << std::endl;
                break;
            default:
                std::cout << "Should never happen!" << std::endl;
        }*/

        auto removeBasePath = [](const std::string& fullPath, const std::string& basePath) -> std::string {
            if (fullPath.rfind(basePath, 0) == 0) { // basePath is a prefix
                return fullPath.substr(basePath.length());
            }
            return fullPath; // basePath not found at start
        };

        auto convertToForwardSlashes = [](std::string path) -> std::string {
            std::replace(path.begin(), path.end(), '\\', '/');
            return path;
        };

        std::string fullPath = dir + filename;
        fullPath = removeBasePath(fullPath, std::filesystem::current_path().string() + "\\");
        fullPath = convertToForwardSlashes(fullPath);
        LogInfo("FileWatching: %s", fullPath.c_str());

        if(action == efsw::Actions::Modified){
            for(auto& i: assetManager->data){
                if(i.second.count(fullPath) > 0){
                    std::lock_guard<std::mutex> lock(assetManager->toApplyHotReloadMutex);
                    //assetManager->toApplyHotReload.push_back(i.second[fullPath]);
                    #ifndef USE_WEAK_PTR
                    assetManager->toApplyHotReload.insert(i.second[fullPath]); //current code comented becose weak_ptr update
                    #endif
                }
            }
        }
    }
};

void ResourceManager::StartHotReload(){
    efsw::FileWatcher* fileWatcher = new efsw::FileWatcher();
    ResourceManagerFileUpdateListener* listener = new ResourceManagerFileUpdateListener();
    listener->assetManager = this;
    LogInfo("Start Filewatch on: %s", std::filesystem::current_path().string().c_str());
    efsw::WatchID watchID = fileWatcher->addWatch(std::filesystem::current_path().string(), listener, true);
    fileWatcher->watch();
}

void ResourceManager::StopHotReload(){
    delete listener;
    delete fileWatcher;
}

void ResourceManager::RefreshPrefab(const std::string& path){
    // Loading components can add entries to the resource cache.
    std::vector<Ref<Prefab>> prefabs;
    for(const auto& entry: GetDB(GetType<Prefab>())){
        if(auto asset = entry.second.lock()){
            prefabs.push_back(std::static_pointer_cast<Prefab>(asset));
        }
    }
    for(const auto& prefab: prefabs) prefab->Refresh(path);
}

void ResourceManager::ApplyHotReload(){
    std::lock_guard<std::mutex> lock(toApplyHotReloadMutex);
    for(auto& i: toApplyHotReload){
        LogInfo("Apply HotReload: %s", i->Path().c_str());
        i->Reload();
    }
    toApplyHotReload.clear();
}

}