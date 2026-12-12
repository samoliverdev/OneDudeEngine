#pragma once

#include "OD/Serialization/SerializationBase.h"

#include <string>
#include <vector>

// This data header deliberately has no cereal dependency.
struct SerializationData {
    std::string name;
    std::vector<int> values;

    template<class Archive>
    void serialize(Archive& archive) {
        ArchiveDumpNVP(archive, name);
        ArchiveDumpNamed(archive, "values", values);
    }
};
