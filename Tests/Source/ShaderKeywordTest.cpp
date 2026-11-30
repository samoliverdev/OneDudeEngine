#include <gtest/gtest.h>
#include "OD/Graphics/Material.h"

TEST(ShaderKeywordTest, CompilesKeywordWithUnderscore){
    auto shader = OD::Shader::CreateFromFile(TEST_SHADER_PATH "/MultiCompileUnderscore.glsl");
    ASSERT_TRUE(shader);
    ASSERT_EQ(shader->PassesCount(), 1);

    OD::Material material(shader, false);
    const auto defaultVariant = material.CurrentShader(0).drawTypes[0];
    ASSERT_TRUE(defaultVariant);

    material.EnableKeyword("FOO_ON");
    const auto enabledVariant = material.CurrentShader(0).drawTypes[0];
    ASSERT_TRUE(enabledVariant);
    EXPECT_NE(defaultVariant, enabledVariant);

    material.DisableKeyword("FOO_ON");
    EXPECT_EQ(material.CurrentShader(0).drawTypes[0], defaultVariant);
}
