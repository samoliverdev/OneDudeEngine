#pragma once

// GLM selects its default types the first time any GLM header is included.
#define GLM_FORCE_CXX11
#define GLM_FORCE_SSE2
#define GLM_FORCE_DEFAULT_ALIGNED_GENTYPES
#define GLM_FORCE_QUAT_DATA_XYZW
#define GLM_ENABLE_EXPERIMENTAL

#include <glm/fwd.hpp>

namespace OD{

using Vector2 = glm::vec2;
using Vector3 = glm::vec3;
using Vector4 = glm::vec4;
using IVector2 = glm::ivec2;
using IVector3 = glm::ivec3;
using IVector4 = glm::ivec4;
using Quaternion = glm::quat;
// glm/fwd.hpp declares mat but leaves aligned_mat4 to gtc/type_aligned.hpp.
using Matrix4 = glm::mat<4, 4, float, glm::aligned_highp>;
struct Matrix4x3;

namespace math = glm;

}
