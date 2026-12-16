//#define USE_ASSIMP
#ifdef USE_ASSIMP
#include "OD/pch.h"
#include "OD/Core/ResourceManager.h"
#include "AssimpLoader.h"
#include "OD/Core/Resource.h"
#include "OD/Graphics/SubShader.h"
#include "OD/Graphics/Mesh.h"
#include "OD/Graphics/Texture.h"
#include "OD/Graphics/Material.h"
#include <assimp/Importer.hpp>
#include <assimp/scene.h>
#include <assimp/postprocess.h>
#include <filesystem>

namespace OD{

bool FileExists(const std::string& path){
    return std::filesystem::exists(path);
}

namespace AssimpGLMHelpers{
	inline Matrix4 ConvertMatrixToGLMFormat(const aiMatrix4x4& from){
		Matrix4 to;
		//the a,b,c,d in assimp is the row ; the 1,2,3,4 is the column
		to[0][0] = from.a1; to[1][0] = from.a2; to[2][0] = from.a3; to[3][0] = from.a4;
		to[0][1] = from.b1; to[1][1] = from.b2; to[2][1] = from.b3; to[3][1] = from.b4;
		to[0][2] = from.c1; to[1][2] = from.c2; to[2][2] = from.c3; to[3][2] = from.c4;
		to[0][3] = from.d1; to[1][3] = from.d2; to[2][3] = from.d3; to[3][3] = from.d4;
		return to;
	}

	inline Vector3 GetGLMVec(const aiVector3D& vec){ 
		return Vector3(vec.x, vec.y, vec.z); 
	}

	inline Quaternion GetGLMQuat(const aiQuaternion& pOrientation){
		return Quaternion(pOrientation.x, pOrientation.y, pOrientation.z, pOrientation.w);
	}
};

struct LoadData{
    Model* model;
    const aiScene* scene;
    std::string directory;

    //std::map<int, Ref<Mesh>> meshDb;
    //std::map<int, Ref<Material>> materialDb;

    Pose bindPose;
    std::vector<std::string> names;
    std::vector<aiBone*> bones;
    std::vector<aiNode*> nodes;

    std::vector<aiMesh*> meshs;
    std::vector<aiMaterial*> materials;

    std::vector<int> materialIndexRemap;

    int boneCounter = 0;
};

void AddBoneData(Vector4& _weights, IVector4& _influences, unsigned int boneId, float weight){
    for(int i = 0; i < MAX_BONE_INFLUENCE; ++i){
        if(_influences[i] <= 0){
            _weights[i] = weight;
            _influences[i] = boneId;
            break;
        }
    }
}

int GetNodeIndex(LoadData& loadData, std::string name){
    for(int i = 0; i < loadData.names.size(); i++){
        if(name == loadData.names[i]) return i;
    }
    return -1;
}

int GetNodeIndex(LoadData& loadData, aiNode* node){
    for(int i = 0; i < loadData.nodes.size(); i++){
        if(node == loadData.nodes[i]) return i;
    }
    return -1;
}

std::unordered_set<std::string> CollectUsedBones(const aiScene* scene){
    std::unordered_set<std::string> usedBones;

    if(!scene || !scene->mRootNode) return usedBones;

    // Helper: Add node and all parents
    auto AddNodeAndParents = [&](aiNode* node){
        while(node){
            usedBones.insert(node->mName.C_Str());
            node = node->mParent;
        }
    };

    // Scan all meshes for bones
    for(unsigned int m = 0; m < scene->mNumMeshes; m++){
        aiMesh* mesh = scene->mMeshes[m];

        for(unsigned int b = 0; b < mesh->mNumBones; b++){
            aiBone* bone = mesh->mBones[b];

            // Find corresponding aiNode
            aiNode* node = scene->mRootNode->FindNode(bone->mName);

            if(!node) continue; // bone exists but no node? rare but possible

            // Add this bone and its entire parent chain
            AddNodeAndParents(node);
        }
    }

    return usedBones;
}

void ReadSkeletonOnlySkinBones(
    LoadData& loadData, 
    aiNode* node, 
    int parent,
    const std::unordered_set<std::string>& usedBones)
{
    // If this node is NOT a bone, do not create a new bone entry,
    // but still traverse its children (they might be bones).
    int thisBoneId = parent;

    if(usedBones.count(node->mName.C_Str()) != 0){
        // this node IS a bone used by the skin
        thisBoneId = (int)loadData.names.size();

        loadData.bindPose.Resize(thisBoneId + 1);
        loadData.bindPose.SetLocalTransform(
            thisBoneId,
            Transform(AssimpGLMHelpers::ConvertMatrixToGLMFormat(node->mTransformation))
        );
        loadData.bindPose.SetParent(thisBoneId, parent);

        loadData.names.push_back(node->mName.C_Str());
        loadData.nodes.push_back(node);
    }

    // Always recurse! Even if this is not a bone.
    // Children may contain bones.
    for(unsigned int i = 0; i < node->mNumChildren; i++){
        ReadSkeletonOnlySkinBones(loadData, node->mChildren[i], thisBoneId, usedBones);
    }
}

void ReadSkeleton(LoadData& loadData, aiNode* node, int parent = -1){
    Transform t(AssimpGLMHelpers::ConvertMatrixToGLMFormat(node->mTransformation));

    //LogInfo("Skeleton Bones -> Name: %s, Id: %d: Parent: %d", node->mName.C_Str(), (int)loadData.bindPose.Size(), parent);

    int boneId = loadData.names.size();

    if(loadData.bindPose.Size() < boneId+1){
        loadData.bindPose.Resize(boneId+1);
    }

    loadData.bindPose.SetLocalTransform(boneId, t);
    loadData.bindPose.SetParent(boneId, parent);
    loadData.names.push_back(node->mName.C_Str()); 
    loadData.nodes.push_back(node);

    for(int i = 0; i < node->mNumChildren; i++){
        ReadSkeleton(loadData, node->mChildren[i], boneId);
    }
}

void LoadSkeletonSkinned(LoadData& data, aiNode* root){
    auto usedBones = CollectUsedBones(data.scene);
    ReadSkeletonOnlySkinBones(data, root, -1, usedBones);
    data.model->skeleton.Set(data.bindPose, data.bindPose, data.names);
}

void LoadSkeleton(LoadData& data, aiNode* root){
    ReadSkeleton(data, root);
    data.model->skeleton.Set(data.bindPose, data.bindPose, data.names);
}

void LoadInvBindPoseSkinned(LoadData& data){
    if(data.model->skeleton.GetInvBindPose().size() != data.bones.size()) return;

    //Assert(data.model->skeleton.GetInvBindPose().size() == data.bones.size());

    for(int i = 0; i < data.bones.size(); i++){
        Matrix4 m = Matrix4Identity;
        if(data.bones[i] != nullptr){
            m = AssimpGLMHelpers::ConvertMatrixToGLMFormat(data.bones[i]->mOffsetMatrix);
        }

        data.model->skeleton.GetInvBindPose()[i] = m;
    }
}

void LoadInvBindPose(LoadData& data){
    if(data.model->skeleton.GetInvBindPose().size() != data.bones.size()) return;

    //Assert(data.model->skeleton.GetInvBindPose().size() == data.bones.size());

    for(int i = 0; i < data.bones.size(); i++){
        Matrix4 m = Matrix4Identity;
        if(data.bones[i] != nullptr){
            m = AssimpGLMHelpers::ConvertMatrixToGLMFormat(data.bones[i]->mOffsetMatrix);
        }

        data.model->skeleton.GetInvBindPose()[i] = m;
    }
}

int AddToBindPose(LoadData& loadData, aiBone* bone){
    int boneID = loadData.boneCounter;
    loadData.boneCounter += 1;
 
    if(loadData.names.size() < loadData.boneCounter){
        loadData.names.resize(loadData.boneCounter);
        loadData.bindPose.Resize(loadData.boneCounter);
        loadData.bones.resize(loadData.boneCounter);
    }

    auto m = AssimpGLMHelpers::ConvertMatrixToGLMFormat(bone->mNode->mTransformation);

    loadData.names[boneID] = std::string(bone->mName.C_Str());
    loadData.bones[boneID] = bone;
    loadData.bindPose.SetLocalTransform(boneID, Transform(m));

    return boneID;
}

void ExtractBoneWeightForVertices(LoadData& skeletonData, Ref<Mesh> _mesh, aiMesh* mesh){
    _mesh->weights.resize(_mesh->vertices.size());
    std::fill(_mesh->weights.begin(), _mesh->weights.end(), Vector4(0,0,0,0));
    _mesh->influences.resize(_mesh->vertices.size());
    std::fill(_mesh->influences.begin(), _mesh->influences.end(), Vector4(-1,-1,-1,-1));

    for(int boneIndex = 0; boneIndex < mesh->mNumBones; ++boneIndex){
        int boneID = -1;
        std::string boneName = mesh->mBones[boneIndex]->mName.C_Str();

        boneID = GetNodeIndex(skeletonData, boneName);

        //if(skeletonData.bones.size() < boneID+1){
        //    skeletonData.bones.resize(boneID+1);
        //}
        if(skeletonData.bones.size() < skeletonData.bindPose.Size()){
            skeletonData.bones.resize(skeletonData.bindPose.Size());
        }
        skeletonData.bones[boneID] = mesh->mBones[boneIndex];

        Assert(boneID != -1);
        if(boneID == -1){
            boneID = AddToBindPose(skeletonData, mesh->mBones[boneIndex]);
        }

        //LogInfo("Bone -> Name: %s, Id: %d", boneName.c_str(), boneID);

        assert(boneID != -1);
        auto weights = mesh->mBones[boneIndex]->mWeights;
        int numWeights = mesh->mBones[boneIndex]->mNumWeights;

        for(int weightIndex = 0; weightIndex < numWeights; ++weightIndex){
            int vertexId = weights[weightIndex].mVertexId;
            float weight = weights[weightIndex].mWeight;

            assert(vertexId <= _mesh->vertices.size());
            AddBoneData(_mesh->weights[vertexId], _mesh->influences[vertexId], boneID, weight);
        }
    }
}

void ExtractBoneWeightForVerticesNew(LoadData& skeletonData, Ref<Mesh> _mesh, aiMesh* mesh){
    const size_t vertexCount = _mesh->vertices.size();

    // Prepare final buffers
    _mesh->weights.resize(vertexCount, Vector4(0, 0, 0, 0));
    _mesh->influences.resize(vertexCount, Vector4(-1, -1, -1, -1));

    // --- TEMPORARY ACCUMULATOR (unlimited influences per vertex) ---
    struct Influence {
        int bone;
        float weight;
    };
    std::vector<std::vector<Influence>> temp(vertexCount);

    // --- PASS 1: COLLECT BONE INFLUENCES ---
    for(int boneIndex = 0; boneIndex < mesh->mNumBones; ++boneIndex){
        aiBone* aiBonePtr = mesh->mBones[boneIndex];
        std::string boneName = aiBonePtr->mName.C_Str();

        // Resolve bone ID
        int boneID = GetNodeIndex(skeletonData, boneName);
        if(boneID < 0)
            boneID = AddToBindPose(skeletonData, aiBonePtr);

        // Ensure bones array is big enough
        if(skeletonData.bones.size() < skeletonData.bindPose.Size())
            skeletonData.bones.resize(skeletonData.bindPose.Size());

        skeletonData.bones[boneID] = aiBonePtr;

        // Gather raw weights for this bone
        auto weights = aiBonePtr->mWeights;
        int numWeights = aiBonePtr->mNumWeights;

        for(int i = 0; i < numWeights; ++i){
            int vertexId = weights[i].mVertexId;
            float weight = weights[i].mWeight;

            if(vertexId < 0 || vertexId >= (int)vertexCount) continue;

            temp[vertexId].push_back({ boneID, weight });
        }
    }

    // --- PASS 2: SORT, CLAMP TO 4, NORMALIZE, WRITE TO FINAL BUFFERS ---
    for(size_t v = 0; v < vertexCount; ++v){
        auto& list = temp[v];
        if(list.empty()) continue;

        // Sort: strongest weights first
        std::sort(list.begin(), list.end(),
            [](const Influence& a, const Influence& b) {
                return a.weight > b.weight;
            });

        // Keep only the 4 strongest
        if(list.size() > 4) list.resize(4);

        // Normalize weights (sum must be 1.0)
        float sum = 0.f;
        for(auto& e : list) sum += e.weight;
        if(sum > 0.f)
            for (auto& e : list) e.weight /= sum;

        // Write to final mesh buffers
        for (int i = 0; i < 4; i++){
            if(i < (int)list.size()) {
                _mesh->influences[v][i] = list[i].bone;
                _mesh->weights[v][i] = list[i].weight;
            } else {
                _mesh->influences[v][i] = -1;
                _mesh->weights[v][i] = 0.0f;
            }
        }
    }
}


std::vector<Ref<Texture2D>> loadMaterialTextures(LoadData& loadData, aiMaterial *mat, aiTextureType type, std::string typeName){
    std::vector<Ref<Texture2D>> textures;
    for(unsigned int i = 0; i < mat->GetTextureCount(type); i++){
        aiString str;
        aiTextureMapping map;
        unsigned int uvIndex;
        ai_real blend;
        mat->GetTexture(type, i, &str, &map, &uvIndex, &blend);

        const aiTexture* paiTexture = loadData.scene->GetEmbeddedTexture(str.C_Str());

        Assert(mat->Get(AI_MATKEY_TEXTURE(type, i), str) == AI_SUCCESS);

        Ref<Texture2D> texture = nullptr;

        if(paiTexture){
            int texIndex = -1;
            for(int i = 0; i < loadData.scene->mNumTextures; i++){
                if(paiTexture == loadData.scene->mTextures[i]){
                    texIndex = i;
                    break;
                }
            }
            Assert(texIndex >= 0);
            texture = loadData.model->textures[texIndex];

            /*if(paiTexture->mHeight == 0){
                texture = Texture2D::CreateFromMemory(   //CreateRef<Texture2D>
                    (void*)paiTexture->pcData, 
                    (size_t)paiTexture->mWidth, 
                    Texture2DSetting{TextureFilter::Linear, TextureWrapping::Repeat, true}
                );
            } else {
                size_t sizeInBytes = paiTexture->mWidth * paiTexture->mHeight * 4;
                //Ref<Texture2D> 
                texture = Texture2D::CreateFromRaw(   //CreateRef<Texture2D>
                    (void*)paiTexture->pcData, 
                    sizeInBytes,
                    (size_t)paiTexture->mWidth, 
                    (size_t)paiTexture->mHeight,
                    TextureDataType::UnsignedByte,
                    Texture2DSetting{TextureFilter::Linear, TextureWrapping::Repeat, true}
                );
            }*/
        } else {
            auto ss = std::string(str.C_Str());
            [](std::string& p) {
                std::replace(p.begin(), p.end(), '\\', '/');
            }(ss);

            std::string filename = loadData.directory + '/' + ss;// std::string(str.C_Str());
            //LogWarningExtra("AssimpTexture: %s", filename.c_str());
            if(FileExists(filename)){
                texture = ResourceManager::Get().LoadByPath<Texture2D>(filename.c_str());
            } else {
                texture = ResourceManager::Get().LoadByPath<Texture2D>("Engine/Textures/White.jpg");
            }
            
            textures.push_back(texture);
        }

        if(texture == nullptr || texture->IsValid() == false) continue;
        Assert(texture != nullptr);
        Assert(texture->IsValid() != false);
        textures.push_back(texture);
    }

    /*if(textures.empty()){
        textures.push_back(AssetManager::Get().LoadAsset<Texture2D>(
            "res/Engine/Textures/White.jpg"
        ));
    }*/

    return textures;
}

Ref<Texture2D> LoadTextureInternal(LoadData& data, aiTexture* tex, ModelLoadSettings& loadSettings){
    Ref<Texture2D> texture = nullptr;

    if(tex->mHeight == 0){
        texture = Texture2D::CreateFromFileMemory(   //CreateRef<Texture2D>
            (void*)tex->pcData, 
            (size_t)tex->mWidth, 
            Texture2DSetting{TextureFilter::Linear, TextureWrapping::Repeat, true},
            std::string(tex->mFilename.C_Str())
        );
    } else {
        size_t sizeInBytes = tex->mWidth * tex->mHeight * 4;
        Ref<Texture2D> texture = Texture2D::CreateFromRaw(   //CreateRef<Texture2D>
            (void*)tex->pcData, 
            (size_t)tex->mWidth, 
            (size_t)tex->mHeight,
            TextureDataType::UnsignedByte,
            Texture2DSetting{TextureFilter::Linear, TextureWrapping::Repeat, true, TextureFormat::RGBA},
            std::string(tex->mFilename.C_Str())
        );
    }

    return texture;
}

/*int getMaterialIndex(aiMaterial *mesh, const aiScene *scene){
    int meshIndex = -1;
    for(int i = 0; i < scene->mNumMaterials; i++){
        if(mesh == scene->mMaterials[i]){
            meshIndex = i;
            break;
        }
    }
    return meshIndex;
}*/

/*Ref<Material> processMaterial(LoadData& loadData, aiMesh *mesh, const aiScene *scene, Ref<Shader> customShader){
    // process materials
    aiMaterial* material = scene->mMaterials[mesh->mMaterialIndex]; 

    //int meshIndex = getMaterialIndex(material, scene);
    //if(meshIndex != -1 && loadData.materialDb.count(meshIndex)) return loadData.materialDb[meshIndex];

    Ref<Material> out = ResourceManager::Get().Create<Material>();

    if(customShader == nullptr){
        out->shader(AssetManager::Get().LoadShaderFromFile("res/Builtins/Shaders/Model.glsl"));
    } else {
        out->shader(customShader);
    }

    // we assume a convention for sampler names in the shaders. Each diffuse texture should be named
    // as 'texture_diffuseN' where N is a sequential number ranging from 1 to MAX_SAMPLER_NUMBER. 
    // Same applies to other texture as the following list summarizes:
    // diffuse: texture_diffuseN
    // specular: texture_specularN
    // normal: texture_normalN

    // 1. diffuse maps
    std::vector<Ref<Texture2D>> diffuseMaps = loadMaterialTextures(loadData, material, aiTextureType_DIFFUSE, "texture_diffuse");
    if(diffuseMaps.size() > 0){
        //MaterialMap map;
        //map.texture = diffuseMaps[0];
        //map.type = MaterialMap::Type::Texture;
        //out.maps["texture1"] = map;
        out->SetTexture("mainTex", diffuseMaps[0]);
        out->SetVector4("color", Vector4(1, 1, 1, 1));
    }

    
    //std::vector<Texture2D> specularMaps = loadMaterialTextures(material, aiTextureType_SPECULAR, "texture_specular");
    //textures.insert(textures.end(), specularMaps.begin(), specularMaps.end());

    /qstd::vector<Texture2D> normalMaps = loadMaterialTextures(material, aiTextureType_HEIGHT, "texture_normal");
    //textures.insert(textures.end(), normalMaps.begin(), normalMaps.end());
    

   //if(meshIndex != -1) loadData.materialDb[meshIndex] = out;

    return out;
}*/

Model::MaterialTarget LoadMaterialTargets(LoadData& data, aiMaterial* material, ModelLoadSettings& loadSettings){
    Model::MaterialTarget out;

    auto TexToData = [&](Ref<Texture2D>& t) -> Model::MaterialTarget::Tex{
        if(t->Path()[0] != '#'){
            return {0, t->Path(), false};
        }

        int texIndex = -1;
        for(int i = 0; i < data.model->textures.size(); i++){
            if(data.model->textures[i] == t){
                texIndex = i;
                break;
            }
        }
        Assert(texIndex >= 0);

        return {texIndex, "", true};
    };

    std::vector<Ref<Texture2D>> diffuseMaps = loadMaterialTextures(data, material, aiTextureType_DIFFUSE, "texture_diffuse");
    if(diffuseMaps.size() > 0){
        out.argNames.push_back("mainTex");
        out.texs.push_back(TexToData(diffuseMaps[0]));
    }

    std::vector<Ref<Texture2D>> normalMaps = loadMaterialTextures(data, material, aiTextureType_NORMALS, "texture_normal");
    if(normalMaps.size() > 0){
        out.argNames.push_back("normal");
        out.texs.push_back(TexToData(normalMaps[0]));
    }
    std::vector<Ref<Texture2D>> normalMaps2 = loadMaterialTextures(data, material, aiTextureType_NORMAL_CAMERA, "texture_normal");
    if(normalMaps2.size() > 0){
        out.argNames.push_back("normal");
        out.texs.push_back(TexToData(normalMaps2[0]));
    }
    std::vector<Ref<Texture2D>> normalMaps3 = loadMaterialTextures(data, material, aiTextureType_HEIGHT, "texture_normal");
    if(normalMaps3.size() > 0){
        out.argNames.push_back("normal");
        out.texs.push_back(TexToData(normalMaps3[0]));
    }

    return out;
}

Ref<Material> LoadMaterial(LoadData& data, aiMaterial* material, ModelLoadSettings& loadSettings){
    Ref<Material> out = ResourceManager::Get().Create<Material>();

    if(loadSettings.customShader == nullptr){
        out->SetShader(ResourceManager::Get().LoadByPath<Shader>("Engine/Shaders/Model"));
    } else {
        out->SetShader(loadSettings.customShader);
    }

    // we assume a convention for sampler names in the shaders. Each diffuse texture should be named
    // as 'texture_diffuseN' where N is a sequential number ranging from 1 to MAX_SAMPLER_NUMBER. 
    // Same applies to other texture as the following list summarizes:
    // diffuse: texture_diffuseN
    // specular: texture_specularN
    // normal: texture_normalN

    // 1. diffuse maps
    std::vector<Ref<Texture2D>> diffuseMaps = loadMaterialTextures(data, material, aiTextureType_DIFFUSE, "texture_diffuse");
    if(diffuseMaps.size() > 0){
        out->SetTexture("mainTex", diffuseMaps[0]);
        out->SetVector4("color", Vector4(1, 1, 1, 1));
    }

    std::vector<Ref<Texture2D>> normalMaps = loadMaterialTextures(data, material, aiTextureType_NORMALS, "texture_normal");
    if(normalMaps.size() > 0){
        out->SetTexture("normal", normalMaps[0]);
    }
    std::vector<Ref<Texture2D>> normalMaps2 = loadMaterialTextures(data, material, aiTextureType_NORMAL_CAMERA, "texture_normal");
    if(normalMaps2.size() > 0){
        out->SetTexture("normal", normalMaps2[0]);
    }
    std::vector<Ref<Texture2D>> normalMaps3 = loadMaterialTextures(data, material, aiTextureType_HEIGHT, "texture_normal");
    if(normalMaps3.size() > 0){
        out->SetTexture("normal", normalMaps3[0]);
    }

    /*
    std::vector<Texture2D> specularMaps = loadMaterialTextures(material, aiTextureType_SPECULAR, "texture_specular");
    textures.insert(textures.end(), specularMaps.begin(), specularMaps.end());

    std::vector<Texture2D> normalMaps = loadMaterialTextures(material, aiTextureType_HEIGHT, "texture_normal");
    textures.insert(textures.end(), normalMaps.begin(), normalMaps.end());
    */

   //if(meshIndex != -1) loadData.materialDb[meshIndex] = out;

    return out;
}

int getMeshIndex(aiMesh *mesh, const aiScene *scene){
    int meshIndex = -1;
    for(int i = 0; i < scene->mNumMeshes; i++){
        if(mesh == scene->mMeshes[i]){
            meshIndex = i;
            break;
        }
    }
    return meshIndex;
}

/*Ref<Mesh> processMesh(LoadData& loadData, aiMesh *mesh, const aiScene *scene){
    //int meshIndex = getMeshIndex(mesh, scene);
    //if(meshIndex != -1 && loadData.meshDb.count(meshIndex)) return loadData.meshDb[meshIndex];

    Ref<Mesh> out = ResourceManager::Get().Create<Mesh>();

    //LogInfo("Mesh Index: %d", meshIndex);

    // walk through each of the mesh's vertices
    for(unsigned int i = 0; i < mesh->mNumVertices; i++){
        aiVector3D& pos = mesh->mVertices[i];
        out->vertices.push_back(Vector3(pos.x, pos.y, pos.z));
        
        // normals
        if (mesh->HasNormals()){
            aiVector3D& normal = mesh->mNormals[i];
            out->normals.push_back(Vector3(normal.x, normal.y, normal.z));
        }
        if(mesh->HasVertexColors(0)){
            aiColor4D& color = mesh->mColors[0][i];
            out->colors.push_back(Vector4(color.r, color.g, color.b, color.a));
        }

        if(mesh->HasTangentsAndBitangents()){
            aiVector3D& tangent = mesh->mTangents[i];
            out->tangents.push_back(Vector3(tangent.x, tangent.y, tangent.z));
            // bitangent
            
            //vector.x = mesh->mBitangents[i].x;
            //vector.y = mesh->mBitangents[i].y;
            //vector.z = mesh->mBitangents[i].z;
            //vertex.Bitangent = vector;
        }

        // texture coordinates
        if(mesh->mTextureCoords[0]){ // does the mesh contain texture coordinates?
            aiVector3D& uv = mesh->mTextureCoords[0][i];
            out->uv.push_back(Vector3(uv.x, uv.y, 0)); 
        } else {
            out->uv.push_back({0, 0, 0});
        }
    }

    // now wak through each of the mesh's faces (a face is a mesh its triangle) and retrieve the corresponding vertex indices.
    for(unsigned int i = 0; i < mesh->mNumFaces; i++){
        aiFace face = mesh->mFaces[i];
        // retrieve all indices of the face and store them in the indices vector
        for(unsigned int j = 0; j < face.mNumIndices; j++)
            out->indices.push_back(face.mIndices[j]);        
    }

    if(mesh->HasBones()){
        ExtractBoneWeightForVertices(loadData, out, mesh);
    }

    out->UpdateMesh();

    //if(meshIndex != -1) loadData.meshDb[meshIndex] = out;

    return out;
}*/

/*void processNode(LoadData& loadData, aiNode *node, const aiScene *scene, Ref<Shader> customShader){

    for(unsigned int i = 0; i < node->mNumMeshes; i++){
        // the node object only contains indices to index the actual objects in the scene. 
        // the scene contains all the data, node is just to keep stuff organized (like relations between nodes).
        aiMesh* mesh = scene->mMeshes[node->mMeshes[i]];
        loadData.model->meshs.push_back(processMesh(loadData, mesh, scene));
        loadData.model->materials.push_back(processMaterial(loadData, mesh, scene, customShader));
        
        Matrix4 m = AssimpGLMHelpers::ConvertMatrixToGLMFormat(node[i].mTransformation);
        loadData.model->matrixs.push_back(m);
    }
    // after we've processed all of the meshes (if any) we then recursively process each of the children nodes
    for(unsigned int i = 0; i < node->mNumChildren; i++){
        processNode(loadData, node->mChildren[i], scene, customShader);
    }
}*/

void LoadAnimation(LoadData& loadData, aiAnimation* animation, Clip& outClip){
    outClip.SetName(animation->mName.C_Str());
    //outClip.SetDuration(animation->mDuration);
    //outClip.SetTicksPerSecond(animation->mTicksPerSecond);
    
    
    for(int i = 0; i < animation->mNumChannels; i++){
        Interpolation interpolation = Interpolation::Linear;
        bool isCubic = interpolation == Interpolation::Cubic;

        aiNodeAnim* channel = animation->mChannels[i];
        std::string boneName = channel->mNodeName.data;

        int nodeId = GetNodeIndex(loadData, boneName);
        //LogInfo("Channel -> BoneName: %s BoneId: %d", channel->mNodeName.C_Str(), nodeId);
        Assert(nodeId != -1);

        VectorTrack& posTrack = outClip[nodeId].GetPositionTrack();
        posTrack.Resize(channel->mNumPositionKeys);
        posTrack.SetInterpolation(interpolation);
        for(int j = 0; j < channel->mNumPositionKeys; j++){
            Vector3 pos = AssimpGLMHelpers::GetGLMVec(channel->mPositionKeys[j].mValue);
            //pos = loadData.bindPose.GetLocalTransform(nodeId).localPosition();

            posTrack[j].time = channel->mPositionKeys[j].mTime / animation->mTicksPerSecond;
            //posTrack[j].value = pos;
            posTrack[j].value[0] = pos.x;
            posTrack[j].value[1] = pos.y;
            posTrack[j].value[2] = pos.z;

            posTrack[j].in[0] = isCubic ? pos.x : 0.0f;
            posTrack[j].in[1] = isCubic ? pos.y : 0.0f;
            posTrack[j].in[2] = isCubic ? pos.z : 0.0f;

            posTrack[j].out[0] = isCubic ? pos.x : 0.0f;
            posTrack[j].out[1] = isCubic ? pos.y : 0.0f;
            posTrack[j].out[2] = isCubic ? pos.z : 0.0f;
        }

        VectorTrack& scaleTrack = outClip[nodeId].GetScaleTrack();
        scaleTrack.SetInterpolation(interpolation);
        scaleTrack.Resize(channel->mNumScalingKeys);
        for(int j = 0; j < channel->mNumScalingKeys; j++){
            Vector3 scale = AssimpGLMHelpers::GetGLMVec(channel->mScalingKeys[j].mValue);
            //scale = loadData.bindPose.GetLocalTransform(nodeId).localScale();

            scaleTrack[j].time = channel->mScalingKeys[j].mTime / animation->mTicksPerSecond;
            scaleTrack[j].value[0] = scale.x;
            scaleTrack[j].value[1] = scale.y;
            scaleTrack[j].value[2] = scale.z;

            scaleTrack[j].in[0] = isCubic ? scale.x : 0.0f;
            scaleTrack[j].in[1] = isCubic ? scale.y : 0.0f;
            scaleTrack[j].in[2] = isCubic ? scale.z : 0.0f;

            scaleTrack[j].out[0] = isCubic ? scale.x : 0.0f;
            scaleTrack[j].out[1] = isCubic ? scale.y : 0.0f;
            scaleTrack[j].out[2] = isCubic ? scale.z : 0.0f;
        }

        QuaternionTrack& rotTrack = outClip[nodeId].GetRotationTrack();
        rotTrack.SetInterpolation(interpolation);
        rotTrack.Resize(channel->mNumRotationKeys);
        for(int j = 0; j < channel->mNumRotationKeys; j++){
            Quaternion rot = AssimpGLMHelpers::GetGLMQuat(channel->mRotationKeys[j].mValue);
            //rot = loadData.bindPose.GetLocalTransform(nodeId).localRotation();

            rotTrack[j].time = channel->mRotationKeys[j].mTime / animation->mTicksPerSecond;
            rotTrack[j].value[0] = rot.x;
            rotTrack[j].value[1] = rot.y;
            rotTrack[j].value[2] = rot.z;
            rotTrack[j].value[3] = rot.w;

            rotTrack[j].in[0] = isCubic ? rot.x : 0.0f;
            rotTrack[j].in[1] = isCubic ? rot.y : 0.0f;
            rotTrack[j].in[2] = isCubic ? rot.z : 0.0f;
            rotTrack[j].in[3] = isCubic ? rot.w : 0.0f;

            rotTrack[j].out[0] = isCubic ? rot.x : 0.0f;
            rotTrack[j].out[1] = isCubic ? rot.y : 0.0f;
            rotTrack[j].out[2] = isCubic ? rot.z : 0.0f;
            rotTrack[j].out[3] = isCubic ? rot.w : 0.0f;
        }

        posTrack.PrepareUniformFrameLookup();
        scaleTrack.PrepareUniformFrameLookup();
        rotTrack.PrepareUniformFrameLookup();
    }

    outClip.RecalculateDuration();
}

Ref<Mesh> LoadMesh(LoadData& data, aiMesh* mesh){
    Ref<Mesh> out = ResourceManager::Get().Create<Mesh>(std::string(mesh->mName.C_Str()));

    // walk through each of the mesh's vertices
    for(unsigned int i = 0; i < mesh->mNumVertices; i++){
        aiVector3D& pos = mesh->mVertices[i];
        out->vertices.push_back(Vector3(pos.x, pos.y, pos.z));
        
        // normals
        if (mesh->HasNormals()){
            aiVector3D& normal = mesh->mNormals[i];
            out->normals.push_back(Vector3(normal.x, normal.y, normal.z));
        }
        if(mesh->HasVertexColors(0)){
            aiColor4D& color = mesh->mColors[0][i];
            out->colors.push_back(Vector4(color.r, color.g, color.b, color.a));
        }

        if(mesh->HasTangentsAndBitangents()){
            aiVector3D& tangent = mesh->mTangents[i];
            out->tangents.push_back(Vector3(tangent.x, tangent.y, tangent.z));
            // bitangent
            /*
            vector.x = mesh->mBitangents[i].x;
            vector.y = mesh->mBitangents[i].y;
            vector.z = mesh->mBitangents[i].z;
            vertex.Bitangent = vector;
            */
        }

        // texture coordinates
        if(mesh->mTextureCoords[0]){ // does the mesh contain texture coordinates?
            aiVector3D& uv = mesh->mTextureCoords[0][i];
            out->uv.push_back(Vector3(uv.x, uv.y, 0)); 
        } else {
            out->uv.push_back({0, 0, 0});
        }
    }

    // now wak through each of the mesh's faces (a face is a mesh its triangle) and retrieve the corresponding vertex indices.
    for(unsigned int i = 0; i < mesh->mNumFaces; i++){
        aiFace face = mesh->mFaces[i];
        // retrieve all indices of the face and store them in the indices vector
        for(unsigned int j = 0; j < face.mNumIndices; j++)
            out->indices.push_back(face.mIndices[j]);        
    }

    if(mesh->HasBones()){
        ExtractBoneWeightForVerticesNew(data, out, mesh);
    }

    out->Submit();

    return out;
}

void LoadRenderTargets(LoadData& data, const aiScene* scene, aiNode* node, bool useOnlySkinnedBones, int parentLod = -1){
    int nodeLod = Model::ParseLodLevel(node->mName.C_Str());
    if(nodeLod < 0) nodeLod = parentLod;
    for(unsigned int i = 0; i < node->mNumMeshes; i++){
        // the node object only contains indices to index the actual objects in the scene. 
        // the scene contains all the data, node is just to keep stuff organized (like relations between nodes).

        aiMesh* mesh = scene->mMeshes[node->mMeshes[i]];

        Model::RenderTarget renderTarget;
        renderTarget.meshIndex = node->mMeshes[i];
        renderTarget.materialIndex = data.materialIndexRemap[mesh->mMaterialIndex];
        //renderTarget.materialIndex = mesh->mMaterialIndex;
        renderTarget.bindPoseIndex = useOnlySkinnedBones ? 0 : GetNodeIndex(data, node);
        renderTarget.lodLevel = nodeLod >= 0 ? nodeLod : Model::ParseLodLevel(mesh->mName.C_Str());

        data.model->renderTargets.push_back(renderTarget);
    }
    // after we've processed all of the meshes (if any) we then recursively process each of the children nodes
    for(unsigned int i = 0; i < node->mNumChildren; i++){
        LoadRenderTargets(data, scene, node->mChildren[i], useOnlySkinnedBones, nodeLod);
    }
}

bool AssimpLoadModel_Internal(
    Model& out,
    const aiScene* scene,
    const std::string& virtualPath,
    ModelLoadSettings loadSettings,
    std::vector<Clip>* outClips
){
    float scale = loadSettings.scale;
    if (scene->mMetaData) {
        double fbxUnitScale = 1.0;
        if (scene->mMetaData->Get("UnitScaleFactor", fbxUnitScale)) {
            scale *= static_cast<float>(fbxUnitScale);
            LogInfo("Applying automatic FBX scale: {:.4f}", scale);
        }
    }

    aiMatrix4x4 scaleMatrix;
    aiMatrix4x4::Scaling(aiVector3D(loadSettings.scale, loadSettings.scale, loadSettings.scale), scaleMatrix);
    scene->mRootNode->mTransformation = scaleMatrix * scene->mRootNode->mTransformation;
    
    LoadData loadData;
    loadData.model = &out;
    //loadData.model->SetPath(path);
    //loadData.directory = path.substr(0, path.find_last_of('/'));
    loadData.model->SetPath(virtualPath);
    loadData.directory = virtualPath;
    loadData.scene = scene;

    if(loadSettings.useOnlySkinnedBones == false){
        LoadSkeleton(loadData, scene->mRootNode);
    } else {
        LoadSkeletonSkinned(loadData, scene->mRootNode);
    }

    for(int i = 0; i < scene->mNumMeshes; i++){
        Ref<Mesh> mesh = LoadMesh(loadData, scene->mMeshes[i]);
        loadData.model->meshs.push_back(mesh);
        loadData.meshs.push_back(scene->mMeshes[i]);
    }

    /*loadData.materialIndexRemap.resize(scene->mNumMaterials);
    for(int i = 0; i < scene->mNumMaterials; i++){
        Ref<Material> m = LoadMaterial(loadData, scene->mMaterials[i], loadSettings);
        loadData.model->materials.push_back(m);
        loadData.materials.push_back(scene->mMaterials[i]);
        loadData.materialIndexRemap[i] = loadData.materials.size() - 1;
    }*/

    out.textures.resize(scene->mNumTextures);
    for(int i = 0; i < scene->mNumTextures; i++){
        out.textures[i] = LoadTextureInternal(loadData, scene->mTextures[i], loadSettings);
    }

    loadData.materialIndexRemap.resize(scene->mNumMaterials);
    std::unordered_set<unsigned int> usedMaterialIndices;
    for(unsigned int i = 0; i < scene->mNumMeshes; ++i){
        const aiMesh* mesh = scene->mMeshes[i];
        if(mesh->mMaterialIndex < scene->mNumMaterials){
            usedMaterialIndices.insert(mesh->mMaterialIndex);
        }
    }
    for(unsigned int i = 0; i < scene->mNumMaterials; ++i){
        aiString name;
        scene->mMaterials[i]->Get(AI_MATKEY_NAME, name);
        //LogInfo(("Material[" + std::to_string(i) + "]: " + std::string(name.C_Str())).c_str());

        if(usedMaterialIndices.count(i) > 0){
            loadData.model->materials.push_back(LoadMaterial(loadData, scene->mMaterials[i], loadSettings));
            loadData.model->materialTargets.push_back(LoadMaterialTargets(loadData, scene->mMaterials[i], loadSettings));
            loadData.materials.push_back(scene->mMaterials[i]);
            loadData.materialIndexRemap[i] = loadData.materials.size() - 1;
        }
    }

    for(int i = 0; i < scene->mNumAnimations; i++){
        Ref<Clip> out = CreateRef<Clip>();
        LoadAnimation(loadData, scene->mAnimations[i], *out);

        Ref<ClipT> out2 = CreateRef<ClipT>(OptimizeClipT(*out));
        loadData.model->animationClips.push_back(out2);
    }

    LoadRenderTargets(loadData, scene, scene->mRootNode, loadSettings.useOnlySkinnedBones);
    out.RebuildLodLevels();

    if(loadSettings.useOnlySkinnedBones == false){
        LoadInvBindPose(loadData);
    } else {
        LoadInvBindPoseSkinned(loadData);
    }

    for(auto i: loadData.model->renderTargets){
        Assert(i.meshIndex != -1);
        Assert(i.meshIndex < loadData.model->meshs.size());

        Assert(i.materialIndex != -1);
        Assert(i.materialIndex < loadData.model->materials.size());

        Assert(i.bindPoseIndex != -1);
        Assert(i.bindPoseIndex < loadData.model->skeleton.GetBindPose().Size());
    }

    out.rootMotionIndex = loadSettings.rootMotionIndex;
	out.rootMotionPosMask = loadSettings.rootMotionPosMask;
	//loadSettings.clipsHasRootMotion.resize(out.animationClips.size());
	for(int i = 0; i < out.animationClips.size(); i++){
		//out.animationClips[i]->SetHasRootMotion(loadSettings.clipsHasRootMotion[i]);

        auto it = loadSettings.clipsHasRootMotion.find(out.animationClips[i]->GetName());
        if(it != loadSettings.clipsHasRootMotion.end())
            out.animationClips[i]->SetHasRootMotion(it->second);
        else
            out.animationClips[i]->SetHasRootMotion(false);
	}

    return true;
}

bool AssimpLoadModel(Model& out, std::string const &path, ModelLoadSettings loadSettings, std::vector<Clip>* outClips){
    Assimp::Importer importer;

    const aiScene* scene = importer.ReadFile(
        path, 
        aiProcess_Triangulate | 
        aiProcess_GenSmoothNormals | 
        //aiProcess_FlipUVs | 
        aiProcess_CalcTangentSpace |
        aiProcess_PopulateArmatureData
        | aiProcess_GlobalScale 
        //| aiProcess_OptimizeGraph 
    );

    if(!scene || scene->mFlags & AI_SCENE_FLAGS_INCOMPLETE || !scene->mRootNode){
        LogError("ERROR::ASSIMP:: {}", importer.GetErrorString());
        return false;
    }

    return AssimpLoadModel_Internal(out, scene, path, loadSettings, outClips);
}

bool OD_API AssimpLoadModel(
    Model& out, 
    void* data,
    size_t dataSize, 
    const char* extHint,
    ModelLoadSettings loadSettings, 
    std::vector<Clip>* outClips
){
    Assimp::Importer importer;

    const aiScene* scene = importer.ReadFileFromMemory(
        data,
        dataSize,
        aiProcess_Triangulate |
        aiProcess_GenSmoothNormals |
        aiProcess_CalcTangentSpace |
        aiProcess_PopulateArmatureData |
        aiProcess_GlobalScale,
        extHint
    );

    if(!scene || scene->mFlags & AI_SCENE_FLAGS_INCOMPLETE || !scene->mRootNode){
        LogError("ERROR::ASSIMP:: {}", importer.GetErrorString());
        return false;
    }

    return AssimpLoadModel_Internal(out, scene, "#Memory", loadSettings, outClips);

    /*Assert(false && "outdate");
    Assimp::Importer importer;

    const aiScene* scene = importer.ReadFileFromMemory(
        data, dataSize, 
        aiProcess_Triangulate | 
        aiProcess_GenSmoothNormals | 
        //aiProcess_FlipUVs | 
        aiProcess_CalcTangentSpace |
        aiProcess_PopulateArmatureData
        | aiProcess_GlobalScale 
        //| aiProcess_OptimizeGraph 
        , extHit
    );

    if(!scene || scene->mFlags & AI_SCENE_FLAGS_INCOMPLETE || !scene->mRootNode){
        LogError("ERROR::ASSIMP:: {}", importer.GetErrorString());
        return false;
    }

    float scale = loadSettings.scale;
    if (scene->mMetaData) {
        double fbxUnitScale = 1.0;
        if (scene->mMetaData->Get("UnitScaleFactor", fbxUnitScale)) {
            scale *= static_cast<float>(fbxUnitScale);
            LogInfo("Applying automatic FBX scale: {:.4f}", scale);
        }
    }

    aiMatrix4x4 scaleMatrix;
    aiMatrix4x4::Scaling(aiVector3D(loadSettings.scale, loadSettings.scale, loadSettings.scale), scaleMatrix);
    scene->mRootNode->mTransformation = scaleMatrix * scene->mRootNode->mTransformation;
    
    LoadData loadData;
    loadData.model = &out;
    //loadData.model->SetPath("#Memory");
    //loadData.directory = path.substr(0, path.find_last_of('/'));
    loadData.scene = scene;

    LoadSkeleton(loadData, scene->mRootNode);

    for(int i = 0; i < scene->mNumMeshes; i++){
        Ref<Mesh> mesh = LoadMesh(loadData, scene->mMeshes[i]);
        loadData.model->meshs.push_back(mesh);
        loadData.meshs.push_back(scene->mMeshes[i]);
    }

    loadData.materialIndexRemap.resize(scene->mNumMaterials);
    std::unordered_set<unsigned int> usedMaterialIndices;
    for(unsigned int i = 0; i < scene->mNumMeshes; ++i){
        const aiMesh* mesh = scene->mMeshes[i];
        if(mesh->mMaterialIndex < scene->mNumMaterials){
            usedMaterialIndices.insert(mesh->mMaterialIndex);
        }
    }
    for(unsigned int i = 0; i < scene->mNumMaterials; ++i){
        aiString name;
        scene->mMaterials[i]->Get(AI_MATKEY_NAME, name);
        LogInfo(("Material[" + std::to_string(i) + "]: " + std::string(name.C_Str())).c_str());

        if(usedMaterialIndices.count(i) > 0){
            Ref<Material> m = LoadMaterial(loadData, scene->mMaterials[i], loadSettings);
            loadData.model->materials.push_back(m);
            loadData.materials.push_back(scene->mMaterials[i]);
            loadData.materialIndexRemap[i] = loadData.materials.size() - 1;
        }
    }

    for(int i = 0; i < scene->mNumAnimations; i++){
        Ref<Clip> out = CreateRef<Clip>();
        LoadAnimation(loadData, scene->mAnimations[i], *out);

        Ref<ClipT> out2 = CreateRef<ClipT>(OptimizeClipT(*out));
        loadData.model->animationClips.push_back(out2);
    }

    LoadRenderTargets(loadData, scene, scene->mRootNode, loadSettings.useOnlySkinnedBones);
    LoadInvBindPose(loadData);

    for(auto i: loadData.model->renderTargets){
        Assert(i.meshIndex != -1);
        Assert(i.meshIndex < loadData.model->meshs.size());

        Assert(i.materialIndex != -1);
        Assert(i.materialIndex < loadData.model->materials.size());

        Assert(i.bindPoseIndex != -1);
        Assert(i.bindPoseIndex < loadData.model->skeleton.GetBindPose().Size());
    }

    return true;*/
}

}
#endif
