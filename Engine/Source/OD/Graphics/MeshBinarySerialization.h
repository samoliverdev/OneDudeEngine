#pragma once
#include "OD/Core/Math.h"
#include <cereal/archives/binary.hpp>
#include <array>
#include <type_traits>
#include <vector>

namespace OD::Detail {

template<class Archive, glm::length_t Components, class Scalar, glm::qualifier Layout>
void ArchiveMeshAttribute(Archive& archive,
                          std::vector<glm::vec<Components, Scalar, Layout>>& values) {
    cereal::size_type count = values.size();
    archive(cereal::make_size_tag(count));
    if constexpr (Archive::is_loading::value) {
        values.resize(static_cast<std::size_t>(count));
    }
    if (values.empty()) return;

    using Vector = glm::vec<Components, Scalar, Layout>;
    if constexpr (sizeof(Vector) == Components * sizeof(Scalar)) {
        static_assert(std::is_trivially_copyable_v<Vector>);
        archive(cereal::binary_data(values.data(), values.size() * sizeof(Vector)));
    } else {
        using Packed = std::array<Scalar, Components>;
        static_assert(sizeof(Packed) == Components * sizeof(Scalar));
        std::vector<Packed> packed(values.size());
        if constexpr (Archive::is_saving::value) {
            for (std::size_t i = 0; i < values.size(); ++i) {
                for (glm::length_t j = 0; j < Components; ++j) packed[i][j] = values[i][j];
            }
        }
        archive(cereal::binary_data(packed.data(), packed.size() * sizeof(Packed)));
        if constexpr (Archive::is_loading::value) {
            for (std::size_t i = 0; i < values.size(); ++i) {
                for (glm::length_t j = 0; j < Components; ++j) values[i][j] = packed[i][j];
            }
        }
    }
}

} // namespace OD::Detail
