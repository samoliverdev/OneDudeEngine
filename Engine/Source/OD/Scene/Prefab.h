#pragma once
#include "Scene.h"

namespace OD{

class OD_API Prefab: public Resource{
    friend class Scene;
public:
    Prefab();
    ~Prefab();

    template<typename T> bool HasComponentInRoot();
    template<typename T> T& GetComponentInRoot();
    template<typename T> T* TryGetComponentInRoot();

    inline Entity Root(){ return root; }
    unsigned Revision() const { return revision; }
    void Refresh(const std::string& savedPath);

    void OnGui() override;
    bool LoadFromFile(const std::string& path) override;
    bool LoadFromPackage(const std::string& path, Package& package) override;
    std::vector<std::string> GetFileAssociations() override;
private:
    unsigned revision = 0;
    Scene* scene = nullptr;
    Entity root = EntityNull;
};

}

#include "Prefab.inl"