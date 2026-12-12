#pragma once
#include "OD/Defines.h"
#include "OD/Base.h"
#include "OD/Serialization/SerializationBase.h"
#include "OD/Core/Color.h"
#include "OD/Core/ResourceManager.h"

namespace sol{ class state; }

namespace OD{

class Font;
class Material;

struct OD_API TextRendererComponent{
    std::string text;
    float scale = 1;
    Color color;
    bool is3d = false;

    Ref<Font> font = nullptr; //AssetManager::Get().LoadAsset<Font>("res/Engine/Fonts/OpenSans/static/OpenSans_Condensed-Bold.ttf");
    Ref<Material> material = nullptr; //CreateRef<Material>(Shader::CreateFromFile("res/Engine/Shaders/Font.glsl"));

    //static void OnGui(Entity& e);

    template <class Archive>
    void serialize(Archive & ar){
        ArchiveDumpNVP(ar, text);
        ArchiveDumpNVP(ar, scale);
        ArchiveDumpNVP(ar, color);
        ArchiveDumpNVP(ar, is3d);

        ResourceRefSerialize<Font> fontRef(font);
        ArchiveDumpNVP(ar, fontRef);
        ResourceRefSerialize<Material> materialRef(material);
        ArchiveDumpNVP(ar, materialRef);
    }
};

}