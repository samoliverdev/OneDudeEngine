#pragma once
#include "OD/Defines.h"
#include "OD/Serialization/SerializationBase.h"
#include "OD/Core/Color.h"

namespace OD{

class Shader;
class Material;
class Texture2D;
class Font;

struct OD_API Text3DRendererComponent{
    std::string text;
    //float scale = 1;
    Color color;

    Ref<Font> font = nullptr; //AssetManager::Get().LoadAsset<Font>("Engine/Fonts/OpenSans/static/OpenSans_Condensed-Bold.ttf");
    Ref<Material> material = nullptr; //CreateRef<Material>(Shader::CreateFromFile("Engine/Shaders/FontMSDF.glsl"));

    template <class Archive>
    void serialize(Archive & ar){
        ArchiveDumpNVP(ar, text);
        ArchiveDumpNVP(ar, color);

        ResourceRefSerialize<Font> fontRef(font);
        ArchiveDumpNVP(ar, fontRef);
        ResourceRefSerialize<Material> materialRef(material);
        ArchiveDumpNVP(ar, materialRef);
    }
};

}