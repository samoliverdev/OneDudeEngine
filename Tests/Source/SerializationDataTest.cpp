#include "SerializationData.h"
#include "OD/Serialization/SerializationCore.h"

#include <cereal/archives/json.hpp>
#include <cereal/types/string.hpp>
#include <cereal/types/vector.hpp>
#include <gtest/gtest.h>

#include <sstream>

TEST(SerializationDataTest, RoundTripsWithoutCerealInDataHeader) {
    const SerializationData expected{"sample", {1, 2, 3, 5, 8}};
    std::stringstream stream;

    {
        cereal::JSONOutputArchive archive(stream);
        archive(expected);
    }

    const auto json = stream.str();
    EXPECT_NE(json.find("\"name\""), std::string::npos);
    EXPECT_NE(json.find("\"values\""), std::string::npos);

    SerializationData actual;
    {
        cereal::JSONInputArchive archive(stream);
        archive(actual);
    }

    EXPECT_EQ(actual.name, expected.name);
    EXPECT_EQ(actual.values, expected.values);
}
