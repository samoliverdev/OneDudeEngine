#include "OD/Serializer/Serializer.h"
#include "OD/Serialization/SerializationCore.h"

#include <cereal/archives/json.hpp>
#include <cereal/types/array.hpp>
#include <cereal/types/map.hpp>
#include <cereal/types/string.hpp>
#include <cereal/types/unordered_map.hpp>
#include <cereal/types/vector.hpp>
#include <gtest/gtest.h>

#include <cmath>
#include <locale>
#include <sstream>

namespace {

struct Token {
    std::string text;
};

template<class Archive>
std::string save_minimal(const Archive&, const Token& token) {
    return token.text;
}

template<class Archive>
void load_minimal(const Archive&, Token& token, const std::string& text) {
    token.text = text;
}

struct Entry {
    std::int32_t id = 0;
    std::string label;

    template<class Archive>
    void serialize(Archive& archive) {
        archive(id);
        ArchiveDumpNVP(archive, label);
    }

    bool operator==(const Entry& other) const {
        return id == other.id && label == other.label;
    }
};

struct Payload {
    std::vector<Entry> entries;
    std::array<std::vector<std::int32_t>, 2> fixed;
    std::array<bool, 0> emptyFixed;
    std::vector<bool> flags;
    std::map<std::string, Entry, std::greater<std::string>> ordered;
    std::unordered_map<std::int32_t, std::array<std::string, 2>> unordered;
    std::map<std::int32_t, bool> emptyMap;
    Token token;
    std::int64_t minimum = 0;
    std::uint64_t maximum = 0;
    float fraction = 0;
    std::array<double, 5> numbers;

    void Serialize(OD::Serializer& archive) {
        archive.Field("entries", entries);
        archive.Field("fixed", fixed);
        archive.Field("emptyFixed", emptyFixed);
        archive.Field("flags", flags);
        archive.Field("ordered", ordered);
        archive.Field("unordered", unordered);
        archive.Field("emptyMap", emptyMap);
        archive.Field("token", token);
        archive.Field("minimum", minimum);
        archive.Field("maximum", maximum);
        archive.Field("fraction", fraction);
        archive.Field("numbers", numbers);
    }

    template<class Archive>
    void serialize(Archive& archive) {
        archive(CEREAL_NVP(entries));
        archive(CEREAL_NVP(fixed));
        archive(CEREAL_NVP(emptyFixed));
        archive(CEREAL_NVP(flags));
        archive(CEREAL_NVP(ordered));
        archive(CEREAL_NVP(unordered));
        archive(CEREAL_NVP(emptyMap));
        archive(CEREAL_NVP(token));
        archive(CEREAL_NVP(minimum));
        archive(CEREAL_NVP(maximum));
        archive(CEREAL_NVP(fraction));
        archive(CEREAL_NVP(numbers));
    }
};

Payload Example() {
    Payload value{};
    value.entries = {{42, "quotes \" and newline\n"}, {-7, u8"caf\u00e9 \U0001f600"}};
    value.fixed = {{{1, 2}, {}}};
    value.flags = {true, false, true};
    value.ordered = {{"first", value.entries[0]}, {"second", value.entries[1]}};
    value.unordered = {{7, {"seven", ""}}, {-5, {"minus", "five"}}};
    value.token.text = "minimal string";
    value.minimum = std::numeric_limits<std::int64_t>::min();
    value.maximum = std::numeric_limits<std::uint64_t>::max();
    value.fraction = 0.125f;
    value.numbers = {std::numeric_limits<double>::denorm_min(), -0.0,
                     std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity(),
                     std::numeric_limits<double>::quiet_NaN()};
    return value;
}

void ExpectPayload(const Payload& actual, const Payload& expected) {
    EXPECT_EQ(actual.entries, expected.entries);
    EXPECT_EQ(actual.fixed, expected.fixed);
    EXPECT_EQ(actual.emptyFixed, expected.emptyFixed);
    EXPECT_EQ(actual.flags, expected.flags);
    EXPECT_EQ(actual.ordered, expected.ordered);
    EXPECT_EQ(actual.unordered, expected.unordered);
    EXPECT_EQ(actual.emptyMap, expected.emptyMap);
    EXPECT_EQ(actual.token.text, expected.token.text);
    EXPECT_EQ(actual.minimum, expected.minimum);
    EXPECT_EQ(actual.maximum, expected.maximum);
    EXPECT_EQ(actual.fraction, expected.fraction);
    for(std::size_t i = 0; i < 4; ++i)
        EXPECT_EQ(actual.numbers[i], expected.numbers[i]);
    EXPECT_TRUE(std::signbit(actual.numbers[1]));
    EXPECT_TRUE(std::isnan(actual.numbers[4]));
}

struct CommaDecimal : std::numpunct<char> {
    char do_decimal_point() const override { return ','; }
    char do_thousands_sep() const override { return '.'; }
    std::string do_grouping() const override { return "\3"; }
};

} // namespace

TEST(SerializerJsonCompatibility, CerealReadsSerializerOutput) {
    Payload expected = Example();
    std::stringstream stream;
    stream.imbue(std::locale(std::locale::classic(), new CommaDecimal));
    OD::Serializer writer(OD::Mode::Write);
    writer("value0", expected);
    writer.Save(stream, OD::Format::Json);
    EXPECT_NE(stream.str().find("\"value0\""), std::string::npos);
    EXPECT_NE(stream.str().find("\"emptyFixed\": {}"), std::string::npos);
    EXPECT_NE(stream.str().find("\"emptyMap\": []"), std::string::npos);

    Payload actual{};
    cereal::JSONInputArchive reader(stream);
    reader(cereal::make_nvp("value0", actual));
    ExpectPayload(actual, expected);
}

TEST(SerializerJsonCompatibility, SerializerReadsCerealOutput) {
    Payload expected = Example();
    std::stringstream stream;
    {
        cereal::JSONOutputArchive writer(stream);
        writer(expected);
    }

    Payload actual{};
    actual.emptyMap.emplace(1, true);
    actual.ordered.emplace("stale", Entry{});
    actual.unordered.emplace(100, std::array<std::string, 2>{});
    OD::Serializer reader(OD::Mode::Read);
    reader.Load(stream, OD::Format::Json);
    reader.Field(nullptr, actual);
    ExpectPayload(actual, expected);
}

TEST(SerializerJsonCompatibility, NamedReadsAdvanceThePositionalCursor) {
    std::stringstream stream;
    {
        cereal::JSONOutputArchive writer(stream);
        writer(100);
        writer(cereal::make_nvp("named", 200));
        writer(300);
        writer(400);
    }

    OD::Serializer reader(OD::Mode::Read);
    reader.Load(stream, OD::Format::Json);
    double named = 0;
    std::int32_t positional = 0;
    reader("named", named);
    reader.Field(nullptr, positional);
    EXPECT_EQ(named, 200.0);
    EXPECT_EQ(positional, 300);
    reader.Field("value0", positional);
    EXPECT_EQ(positional, 100);
}

TEST(SerializerJsonCompatibility, ReadsLegacyFixedArrays) {
    std::istringstream stream(R"({"fixed":[1,2]})");
    OD::Serializer reader(OD::Mode::Read);
    reader.Load(stream, OD::Format::Json);
    std::array<std::int32_t, 2> actual{};
    reader.Field("fixed", actual);
    EXPECT_EQ(actual, (std::array<std::int32_t, 2>{1, 2}));
}

TEST(SerializerJsonCompatibility, CompactBinaryStillRoundTripsContainers) {
    Payload expected = Example();
    std::stringstream stream;
    OD::Serializer writer(OD::Mode::Write);
    writer.Field(nullptr, expected);
    writer.Save(stream, OD::Format::Binary);
    EXPECT_EQ(stream.str().substr(0, 4), "CSB2");

    Payload actual{};
    OD::Serializer reader(OD::Mode::Read);
    reader.Load(stream, OD::Format::Binary);
    reader.Field(nullptr, actual);
    ExpectPayload(actual, expected);
}
