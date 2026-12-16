#include "OD/pch.h"
#include "OD/Core/Instrumentor.h"
#include "OD/Core/MathUtils.h"
#include "Pose.h"

namespace OD{

Pose::Pose(){}

Pose::Pose(unsigned int numJoints){
    Resize(numJoints);
}

Pose::Pose(const Pose& p){
    *this = p;
}

Pose& Pose::operator=(const Pose& p){
    if(&p == this) return *this;

    if(parents.size() != p.parents.size()){
        parents.resize(p.parents.size());
    }
    if(joints.size() != p.joints.size()){
        joints.resize(p.joints.size());
    }

    if(parents.size() != 0){
        memcpy(&parents[0], &p.parents[0], sizeof(int) * parents.size());
    }
    if(joints.size() != 0){
        memcpy(&joints[0], &p.joints[0], sizeof(Transform) * joints.size());
    }

    return *this;
}

void Pose::Resize(unsigned int size){
    parents.resize(size);
    joints.resize(size);
}

unsigned int Pose::Size(){
    return joints.size();
}

Transform Pose::GetLocalTransform(unsigned int index){
    return joints[index];
}

void Pose::SetLocalTransform(unsigned int index, const Transform& transform){
    joints[index] = transform;
}

void Pose::SetGlobalTransform(unsigned int index, const Transform& globalTransform){
    if(index >= joints.size()) return;

    if(parents[index] < 0){// If this joint has no parent (root), local = global
        joints[index] = globalTransform;
        return;
    }

    Transform parentGlobal = GetGlobalTransform(parents[index]);// Get parent's global transform
    
    // Calculate local transform: local = parentGlobal^-1 * globalTransform
    // First get the inverse of parent's global transform
    Matrix4 parentMat = parentGlobal.GetModelMatrix();
    Matrix4 globalMat = globalTransform.GetModelMatrix();
    
    Matrix4 localMat = math::simdMul(math::inverse(parentMat), globalMat);// math::inverse(parentMat) * globalMat;// Calculate local matrix
    joints[index] = Transform(localMat);// Convert back to Transform
}

Transform Pose::GetGlobalTransform(unsigned int i){
    Transform result = joints[i];
    for(int p = parents[i]; p >= 0; p = parents[p]){
        result = Transform::Combine(joints[p], result);
        //result = _joints[p].GetLocalModelMatrix() * result.GetLocalModelMatrix();
    }

    return result;
}

Matrix4 Pose::GetGlobalMatrix(unsigned int i){
    Matrix4 result = joints[i].GetModelMatrix();
    for(int p = parents[i]; p >= 0; p = parents[p]){
        result = math::simdMul(joints[p].GetModelMatrix(), result);// joints[p].GetModelMatrix() * result;
    }
    return result;
}

Matrix4 Pose::GetLocalMatrix(unsigned int index){
    return joints[index].GetModelMatrix();
}

Transform Pose::operator[](unsigned int index){
    return GetGlobalTransform(index);
}

#if 1 // Set to 0 to benchmark the original joint matrix loop.
namespace {
#if (GLM_ARCH & GLM_ARCH_SSE2_BIT) && defined(TransformLessDataOptimzation)
// Each lane holds one joint. Transpose back to columns before applying scale;
// parents still need to be evaluated in hierarchy order.
inline void StoreAxes(Matrix4* out, int column, __m128 a, __m128 b, __m128 c){
    __m128 d = _mm_setzero_ps();
    _MM_TRANSPOSE4_PS(a, b, c, d);
    out[0][column].data = a;
    out[1][column].data = b;
    out[2][column].data = c;
    out[3][column].data = d;
}

inline void LocalRotations4(const Transform* joints, Matrix4* out){
    __m128 x = joints[0].Rotation().data;
    __m128 y = joints[1].Rotation().data;
    __m128 z = joints[2].Rotation().data;
    __m128 w = joints[3].Rotation().data;
    _MM_TRANSPOSE4_PS(x, y, z, w);

    const auto xx = _mm_mul_ps(x, x), yy = _mm_mul_ps(y, y), zz = _mm_mul_ps(z, z);
    const auto xy = _mm_mul_ps(x, y), xz = _mm_mul_ps(x, z), yz = _mm_mul_ps(y, z);
    const auto wx = _mm_mul_ps(w, x), wy = _mm_mul_ps(w, y), wz = _mm_mul_ps(w, z);
    const auto twice = [](__m128 v){ return _mm_add_ps(v, v); };
    const auto diag = [&](__m128 a, __m128 b){
        return _mm_sub_ps(_mm_set1_ps(1.f), twice(_mm_add_ps(a, b)));
    };
    StoreAxes(out, 0, diag(yy, zz), twice(_mm_add_ps(xy, wz)), twice(_mm_sub_ps(xz, wy)));
    StoreAxes(out, 1, twice(_mm_sub_ps(xy, wz)), diag(xx, zz), twice(_mm_add_ps(yz, wx)));
    StoreAxes(out, 2, twice(_mm_add_ps(xz, wy)), twice(_mm_sub_ps(yz, wx)), diag(xx, yy));
}

// Local TRS matrices always have bottom row (0,0,0,1).
inline Matrix4 ComposeJoint(const Matrix4& parent, const Matrix4& local){
    Matrix4 result;
    for(int c = 0; c < 4; ++c){
        const auto v = local[c].data;
        const auto x = _mm_mul_ps(parent[0].data, _mm_shuffle_ps(v, v, 0x00));
        const auto y = _mm_mul_ps(parent[1].data, _mm_shuffle_ps(v, v, 0x55));
        const auto z = _mm_mul_ps(parent[2].data, _mm_shuffle_ps(v, v, 0xaa));
        result[c].data = _mm_add_ps(_mm_add_ps(x, y), c == 3 ? _mm_add_ps(z, parent[3].data) : z);
    }
    return result;
}
#endif

void BuildJointMatrices(const Transform* joints, const int* parents, Matrix4* out, int count){
    int i = 0;
#if (GLM_ARCH & GLM_ARCH_SSE2_BIT) && defined(TransformLessDataOptimzation)
    for(; i + 4 <= count; i += 4){
        LocalRotations4(joints + i, out + i);
        for(int j = i; j < i + 4; ++j){
            const auto scale = joints[j].Scale();
            auto& local = out[j];
            local[0] *= scale.x;
            local[1] *= scale.y;
            local[2] *= scale.z;
            local[3] = Vector4(joints[j].Position(), 1.f);
            if(parents[j] >= 0) local = ComposeJoint(out[parents[j]], local);
        }
    }
#endif
    for(; i < count; ++i){
        const Matrix4 local = joints[i].GetModelMatrix();
        out[i] = parents[i] < 0 ? local : math::simdMul(out[parents[i]], local);
    }
}
} // namespace

void Pose::GetMatrixPalette(AlignedVector<Matrix4>& out){
    if(out.size() != joints.size()) out.resize(joints.size());
    BuildJointMatrices(joints.data(), parents.data(), out.data(), static_cast<int>(joints.size()));
}
#else
void Pose::GetMatrixPalette(AlignedVector<Matrix4>& out){
    if(out.size() != joints.size()) out.resize(joints.size());
    for(size_t i = 0; i < joints.size(); ++i){
        const Matrix4 local = joints[i].GetModelMatrix();
        const int parent = parents[i];
        out[i] = parent < 0 ? local : math::simdMul(out[parent], local);
    }
}
#endif

//TODO: To Revise this function
void Pose::GetMatrixPalette(AlignedVector<Matrix4>& out, const AlignedVector<Matrix4>& invBindPoses){
    OD_CAPTURE_PROFILE_SCOPE("Pose::BuildSkinningPalette");
#if 0
    // Less Otimized
    unsigned int size = Size();
    if(out.size() != size){
        out.resize(size);
    }
    for(unsigned int i = 0; i < size; ++i){
        out[i] = GetGlobalMatrix(i) * invBindPoses[i];
    }
#else 
    GetMatrixPalette(out);
    for(int i = 0; i < out.size(); ++i){
        out[i] = math::simdMul(out[i], invBindPoses[i]); //out[i] * invBindPoses[i]; //
    }
#endif
}

std::vector<int> Pose::GetChildrens(unsigned int index){
    std::vector<int> out;
    
    for(int i = 0; i < joints.size(); i++){
        if(parents[i] == index) out.push_back(i);
    }

    return out;
}

int Pose::GetParent(unsigned int index){
    return parents[index];
}

void Pose::SetParent(unsigned int index, int parent){
    parents[index] = parent;
}

bool Pose::operator==(const Pose& other) {
	if(joints.size() != other.joints.size()) return false;
	if(parents.size() != other.parents.size()) return false;
	
	unsigned int size = (unsigned int)joints.size();
	for(unsigned int i = 0; i < size; ++i){
		Transform thisLocal = joints[i];
		Transform otherLocal = other.joints[i];

		int thisParent = parents[i];
		int otherParent = other.parents[i];

		if(thisParent != otherParent) return false;
		if(thisLocal != otherLocal) return false;
	}
    
	return true;
}

bool Pose::operator!=(const Pose& other) {
	return !(*this == other);
}

}
