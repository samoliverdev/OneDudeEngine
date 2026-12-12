#pragma once
#include "OD/Defines.h"
#include "OD/Core/Color.h"
#include "OD/Graphics/Texture.h"
#include "OD/Graphics/Material.h"
#include "OD/Serialization/SerializationBase.h"

namespace OD{

struct OD_API SpriteRendererComponent{
    Ref<Texture2D> sprite = nullptr;
    Color color;
    bool flipX;
    bool flipY;
    Ref<Material> material = nullptr;
    
    float pixelUnitSize = 100;

    //static void OnGui(Entity& e);

    template <class Archive>
    void serialize(Archive& ar){
        ArchiveDumpNVP(ar, color);
        ArchiveDumpNVP(ar, flipX);
        ArchiveDumpNVP(ar, flipY);
        ArchiveDumpNVP(ar, pixelUnitSize);

        ResourceRefSerialize<Texture2D> texRef(sprite);
        ArchiveDumpNVP(ar, texRef);
        ResourceRefSerialize<Material> materialRef(material);
        ArchiveDumpNVP(ar, materialRef);
    }
};

};