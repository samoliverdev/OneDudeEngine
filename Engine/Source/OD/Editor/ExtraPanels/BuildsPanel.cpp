#include "BuildsPanel.h"
#include "OD/Core/ImGui.h"
#include "OD/Graphics/Shader.h"
#include "OD/Scene/SceneManager.h"
#include "OD/Graphics/Model.h"
#include "OD/Graphics/Texture.h"
#include <filesystem>
#include <iostream>
#include <vector>
#include <string>
#include <functional>

#include <miniz.h>

namespace OD{

namespace fs = std::filesystem;

bool ShouldSkipZip(const fs::path& file, const std::vector<std::string>& skipList){
    std::string p = file.lexically_normal().generic_string();

    for(const auto& s : skipList){
        if(p.find(s) != std::string::npos) return true;
    }
    return false;
}
    
bool ZipDirectory(
    const fs::path& sourceDir,
    const fs::path& zipPath,
    const std::vector<std::string>& skipList,
    std::vector<fs::path>& zippedFiles // OUTPUT
){
    mz_zip_archive zip = {};
    
    if(!mz_zip_writer_init_file(&zip, zipPath.generic_string().c_str(), 0)){
        LogError("Failed to init zip");
        return false;
    }

    for(const auto& entry : fs::recursive_directory_iterator(sourceDir)){
        if(!entry.is_regular_file()) continue;

        const fs::path& filePath = entry.path();

        if(filePath.generic_string() == zipPath.generic_string()) continue;
        if(ShouldSkipZip(filePath, skipList)) continue;

        fs::path relPath = fs::relative(filePath, sourceDir);
        std::string zipEntryName = relPath.generic_string();

        if(mz_zip_writer_add_file(
            &zip,
            zipEntryName.c_str(),
            filePath.string().c_str(),
            nullptr,
            0,
            MZ_BEST_COMPRESSION
        )){
            // track ONLY successfully zipped files
            zippedFiles.push_back(filePath);
        }
        else{
            LogError("Failed to add to zip: %s", filePath.generic_string().c_str());
        }
    }

    mz_zip_writer_finalize_archive(&zip);
    mz_zip_writer_end(&zip);

    return true;
}

void DeleteZippedFiles(const std::vector<fs::path>& files){
    for(const auto& f: files){
        std::error_code ec;
        fs::remove(f, ec);

        if(ec){
            LogError("Failed to delete: %s", f.generic_string().c_str());
        }
    }
}

void RemoveEmptyDirectories(const fs::path& root){
    // reverse order ensures children are processed first
    std::vector<fs::path> dirs;

    for(const auto& entry : fs::recursive_directory_iterator(root)){
        if(entry.is_directory()){
            dirs.push_back(entry.path());
        }
    }

    // iterate backwards (deepest first)
    for(auto it = dirs.rbegin(); it != dirs.rend(); ++it){
        const fs::path& dir = *it;

        std::error_code ec;
        if(fs::is_empty(dir, ec)){
            fs::remove(dir, ec);

            if(ec){
                LogError("Failed to remove dir: %s", dir.string().c_str());
            }
        }
    }
}

// Callback type: return true to copy, false to skip
using FileCallback = std::function<bool(const fs::path& sourcePath, const fs::path& destPath)>;

bool ShouldSkipFolder(const fs::path& relativeFolder, const std::vector<std::string>& skipFolders);

void CopyDirectoryRecursive(
    const fs::path& sourceDir,
    const fs::path& destDir,
    const std::vector<std::string>& allowedExtensions = {}, // empty = all files
    FileCallback callback = nullptr,
    const std::vector<std::string>& skipFolders = {}
){
    if(!fs::exists(sourceDir) || !fs::is_directory(sourceDir)){
        //LogError("Source directory does not exist or is not a directory");
        std::cerr << "Source directory does not exist or is not a directory\n";
        return;
    }

    fs::create_directories(destDir);

    for(fs::recursive_directory_iterator it(sourceDir), end; it != end; ++it){
        const auto& entry = *it;
        const auto& path = entry.path();
        auto relativePath = fs::relative(path, sourceDir);
        auto destPath = destDir / relativePath;

        if(entry.is_directory()){
            if(ShouldSkipFolder(relativePath, skipFolders)){
                it.disable_recursion_pending();
                continue;
            }
            fs::create_directories(destPath);
        } else if(entry.is_regular_file()){
            // Check file extension
            if(!allowedExtensions.empty()){
                std::string ext = path.extension().string();
                bool match = false;
                for(const auto& allowed : allowedExtensions){
                    if (ext == allowed) {
                        match = true;
                        break;
                    }
                }
                if(!match) continue; // skip this file
            }

            // Call user callback
            if(callback){
                if(!callback(path, destPath)) continue; // skip if callback returns false
            }

            try {
                fs::copy_file(path, destPath, fs::copy_options::overwrite_existing);
            } catch(const std::exception& e){
                //LogError("Failed to copy %s : %s", path.c_str(), e.what());
                std::cerr << "Failed to copy " << path << " : " << e.what() << "\n";
            }
        }
    }
}

bool IsPathOutsideCurrentDir(const fs::path& buildPath){
    try {
        fs::path absBuildPath = fs::absolute(buildPath);
        fs::path currentPath = fs::absolute(fs::current_path());

        // Canonicalize to resolve symlinks, "..", "."
        absBuildPath = fs::weakly_canonical(absBuildPath);
        currentPath = fs::weakly_canonical(currentPath);

        // Check if absBuildPath starts with currentPath
        return absBuildPath.string().find(currentPath.string()) != 0;
    }
    catch (const fs::filesystem_error& e) {
        std::cerr << "Filesystem error: " << e.what() << "\n";
        return true; // if any error, treat as outside
    }
}

std::string GetNormalizedRelativePathFromCurrent(const fs::path& src){
    // Get absolute canonical paths
    fs::path current = fs::weakly_canonical(fs::current_path());
    fs::path absoluteSrc = fs::weakly_canonical(fs::absolute(src));

    // Make relative
    fs::path relative = fs::relative(absoluteSrc, current);

    // Convert to generic format (always '/')
    return relative.generic_string();
}

void ReplaceAll(
    std::string& text,
    const std::string& from,
    const std::string& to
){
    if(from.empty()) return;

    size_t pos = 0;
    while((pos = text.find(from, pos)) != std::string::npos){
        text.replace(pos, from.length(), to);
        pos += to.length();
    }
};

bool HasExtension(const std::string& ext, const std::vector<std::string>& list){
    return std::find(list.begin(), list.end(), ext) != list.end();
}

void ProcessTextAssets(
    const fs::path& buildPath,
    const std::vector<std::string>& textExtensions,
    const std::vector<std::string>& oldPath,
    const std::vector<std::string>& newPath
){
    for(const auto& entry : fs::recursive_directory_iterator(buildPath)){
        if(!entry.is_regular_file()) continue;

        std::string ext = entry.path().extension().string();

        if(!HasExtension(ext, textExtensions)) continue;

        // Read file
        std::ifstream in(entry.path(), std::ios::binary);
        if(!in.is_open()) continue;

        std::string content((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());

        in.close();

        ReplaceAll(content, "\\", "/");
        ReplaceAll(content, "//", "/");

        // Replace paths
        for(size_t i = 0; i < oldPath.size(); ++i){
            ReplaceAll(content, oldPath[i], newPath[i]);
        }

        // Write back
        std::ofstream out(entry.path(), std::ios::binary | std::ios::trunc);
        out << content;
        out.close();

        LogInfo("Processed text asset: %s", entry.path().generic_string().c_str());
    }
}

template <typename T> 
bool BuildAsset(
    const fs::path& src,
    const fs::path& buildPath,
    std::vector<std::string>& oldPath,
    std::vector<std::string>& newPath,
    std::string finalExt
){
    // 1 Extension check
    std::string ext = src.extension().string();

    // 2 Get normalized relative source path
    std::string relativeSrc = GetNormalizedRelativePathFromCurrent(src);
    LogInfo("Building model: %s", relativeSrc.c_str());

    fs::path relativePath(relativeSrc);

    // 3 Replace extension with .modelbin
    fs::path relativeModelPath = relativePath;
    relativeModelPath.replace_extension(finalExt);

    std::string relativeModelStr = relativeModelPath.generic_string();

    // 4 Store relative paths (manifest mapping)
    oldPath.push_back(relativeSrc);
    newPath.push_back(relativeModelStr);

    // 5 Build absolute destination path
    fs::path absoluteSavePath = fs::absolute(buildPath) / relativeModelPath;

    // Ensure directory exists
    fs::create_directories(absoluteSavePath.parent_path());

    // 6 Load and save
    Ref<T> asset = ResourceManager::Get().LoadByPath<T>(relativeSrc);
    if(asset == nullptr){
        LogError("Erro to load %s", relativeSrc.c_str());
        return false;
    }

    asset->Save(absoluteSavePath.string(), Resource::SaveType::FinalBinary);

    return false; // prevent original file copy
};

std::string NormalizePath(const fs::path& p){
    std::string s = p.lexically_normal().generic_string();
    if(!s.empty() && s.back() != '/'){
        s += '/';
    }
    return s;
}

bool IsSubPathOf(const fs::path& file, const std::string& folder){
    std::string filePath = file.lexically_normal().generic_string();
    std::string folderNorm = folder;

    // ensure folder ends with /
    if(!folderNorm.empty() && folderNorm.back() != '/'){
        folderNorm += '/';
    }

    return filePath.rfind(folderNorm, 0) == 0; // starts_with
}

std::string NormalizeRelativeFolder(const fs::path& p){
    std::string s = p.lexically_normal().generic_string();
    while(s.rfind("./", 0) == 0) s.erase(0, 2);
    while(!s.empty() && s.back() == '/') s.pop_back();
    if(s == ".") s.clear();
    return s;
}

bool ShouldSkipFolder(const fs::path& relativeFolder, const std::vector<std::string>& skipFolders){
    const std::string folderPath = NormalizeRelativeFolder(relativeFolder);
    if(folderPath.empty()) return false;

    for(const auto& skipFolder : skipFolders){
        const std::string skipPath = NormalizeRelativeFolder(fs::path(skipFolder));
        if(skipPath.empty()) continue;
        if(folderPath == skipPath) return true;
        if(folderPath.size() > skipPath.size()
            && folderPath.compare(0, skipPath.size(), skipPath) == 0
            && folderPath[skipPath.size()] == '/') return true;
    }
    return false;
}

bool ShouldSkip(
    const fs::path& src,
    const std::vector<std::string>& skipFolders
){
    for(const auto& folder : skipFolders){
        if(IsSubPathOf(src, folder)) return true;
    }
    return false;
}

void RemoveConvertedAssetMeta(
    const fs::path& buildPath,
    const std::vector<std::string>& oldPath
){
    for(const auto& rel : oldPath){
        fs::path p = buildPath / rel;

        fs::path meta = p;
        meta += ".meta";   // blending.png.meta

        if(fs::exists(meta)){
            fs::remove(meta);
            LogInfo("Removed old meta: %s", meta.string().c_str());
        }
    }
}

BuildsPanel::BuildsPanel(){
    name = "BuildsPanel";
    show = false;
}

void BuildsPanel::OnGui(){
    if(ImGui::Begin("BuildsPanel", &show)){
        ImGui::DrawString("Build Path", buildPath);

        ImGui::SeparatorText("Folders to skip");
        for(size_t i = 0; i < skipFolders.size(); ++i){
            ImGui::PushID(static_cast<int>(i));
            ImGui::DrawString("##SkipFolder", skipFolders[i]);
            ImGui::SameLine();
            const bool removeFolder = ImGui::Button("Remove");
            ImGui::PopID();
            if(removeFolder){
                skipFolders.erase(skipFolders.begin() + i);
                break;
            }
        }

        ImGui::DrawString("New folder", skipFolderInput);
        ImGui::SameLine();
        if(ImGui::Button("Add folder")){
            const std::string folder = NormalizeRelativeFolder(fs::path(skipFolderInput));
            if(!folder.empty()) skipFolders.push_back(folder);
            skipFolderInput.clear();
        }

        if(ImGui::Button("Build")) Build();

        ImGui::End();
    }
}

void BuildsPanel::Build(){
    auto& sceneManager = SceneManager::Get();

    if(sceneManager.GetActiveScene()->Running()){
        LogError("Can not build on running scene!!!");
        return;
    }

    if(IsPathOutsideCurrentDir(buildPath) == false){
        LogError("Build Path can not to be inside current path!!!");
        return;
    };

    Ref<Scene> cur = sceneManager.GetActiveScene();
    sceneManager.NewScene();

    std::vector<std::string> oldPath;
    std::vector<std::string> newPath;
    
    CopyDirectoryRecursive(
        "./",
        buildPath,
        {".meta", ".glb", ".glft", ".fbx", ".obj", ".mtl", ".dae", ".scene", ".navmesh", ".prefab", ".png", ".jpg", ".jpeg", ".material", ".glsl", ".shader", ".compute", ".wav", ".mp3", ".ttf", ".otf", ".hdr",  ".json"/*, ".ini"*/},
        [&](const fs::path& src, const fs::path& dst) -> bool {
            if(ShouldSkip(src, dontBuildAssetFolders)) return true;

            std::string ext = src.extension().string();

            // Models
            if(HasExtension(ext, {".glb", ".glft", ".fbx", ".dae"})) return BuildAsset<Model>(src, buildPath, oldPath, newPath, ".modelbin"); // return BuildModel(src, buildPath, oldPath, newPath);
            if(HasExtension(ext, {".png", ".jpg", ".jpeg"})) return BuildAsset<Texture2D>(src, buildPath, oldPath, newPath, ".texturebin"); // return BuildModel(src, buildPath, oldPath, newPath);
            if(HasExtension(ext, {".glsl", ".shader"})) return BuildAsset<Shader>(src, buildPath, oldPath, newPath, ".shaderbin"); // return BuildModel(src, buildPath, oldPath, newPath);
            //TODO: Add A Simple audio pack/save to AudioClip

            return true; // normal copy
        },
        skipFolders
    );

    ProcessTextAssets(
        buildPath,
        {".scene", ".prefab", ".material"},
        oldPath,
        newPath
    );

    RemoveConvertedAssetMeta(buildPath, oldPath);

    //-----------Zipping---------
    fs::path zipPath = fs::path(buildPath) / packZipName; //"Build.zip";

    std::vector<fs::path> zippedFiles;
    LogInfo("Creating zip: %s", zipPath.generic_string().c_str());

    if(ZipDirectory(buildPath, zipPath, dontZipAssetFolders, zippedFiles)){
        LogInfo("Zip created successfully!");
        DeleteZippedFiles(zippedFiles); // delete ONLY what was zipped
        RemoveEmptyDirectories(buildPath);
    }
    else{
        LogError("Failed to create zip!");
    }

    sceneManager.SetActiveScene(cur);
}

}
