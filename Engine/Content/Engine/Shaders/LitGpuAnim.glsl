// Uncomment to benchmark skinning with only the two strongest influences.
#define TestTwoBone
// Uncomment to use the nearest baked skin matrix palette.
#define TestBakedMatrices

#pragma BeginProperties
    Color4 color
    Vector4 sizeOffset 1 1 0 0
    Texture2D mainTex White
    Texture2D normalMap Normal
    Float normalStrength 1 0 10
    Texture2D emissionMap Black
    Color4 emissionColor 0 0 0 0
    Float emissionIntensity 1 
    Texture2D maskMap White
    Float occlusion 1 0 1
    Float metallic 0 0 1
    Float roughness 0.5 0.0 1.0
    Float clearCoat 0.0 0.0 1.0
    Float clearCoatRoughness 0.0 0.0 1.0
    Float cutoff 0.5 0 1
#pragma EndProperties

#pragma BeginPassDef
    Name MainPass
    SupportInstancing true
    DrawType _ INSTANCING SKINNED SKINNED2
    HiZOcclusion true
    MultiCompile Opaque Blend
    MultiCompile Forward Deferred
    MultiCompile _ HybridBakedMatrices
    RenderPass Forward Deferred DeferredCopy

    CullFace BACK
    DepthTest LESS
    Blend Off
#pragma EndPassDef

#pragma BeginPassDef
    Name Transparent
    SupportInstancing true
    DrawType _ INSTANCING SKINNED SKINNED2
    MultiCompile Forward Deferred
    MultiCompile _ HybridBakedMatrices
    RenderPass Forward Deferred DeferredCopy

    CullFace BACK
    DepthTest LEQUAL
    Blend ONE ONE_MINUS_SRC_ALPHA
    DepthMask False    
#pragma EndPassDef

#pragma BeginPassDef
    Name DepthPass
    SupportInstancing true
    DrawType _ INSTANCING SKINNED SKINNED2
    MultiCompile Opaque Blend
    MultiCompile Forward Deferred
    MultiCompile _ HybridBakedMatrices
    RenderPass DirectionalShadow OtherShadow

    CullFace BACK
    DepthTest LESS
    Blend Off
#pragma EndPassDef

#include Engine/ShaderLibrary/Base.glsl
#include Engine/ShaderLibrary/Vertex.glsl
#include Engine/ShaderLibrary/PipelineDataDef.glsl

BeginUniform(0, 0, Main)
    Uniform vec4 color;
    Uniform vec4 sizeOffset;
    Uniform vec4 emissionColor;
    Uniform float normalStrength;
    Uniform float emissionIntensity;
    Uniform float occlusion;
    Uniform float metallic;
    Uniform float roughness;
    Uniform float clearCoat;
    Uniform float clearCoatRoughness;
    Uniform float cutoff;
EndUniform()

#if defined(VERTEX) && defined(OpenGL_API) && !defined(GFX_API)
// Material::SetMatrix4 uploads arrays through glUniformMatrix4fv.
uniform mat4 invBindPose[MAX_BONES];
#elif defined(VERTEX)
BeginUniform(0, 1, GpuAnimation)
    Uniform mat4 invBindPose[MAX_BONES];
EndUniform()
#endif

Texture2D(0, 10, mainTex, mainTexSampler)
Texture2D(0, 11, normalMap, normalMapSampler)
Texture2D(0, 12, emissionMap, emissionMapSampler)
Texture2D(0, 13, maskMap, maskMapSampler)
Texture2D(0, 14, animTex, animTexSampler)
#if defined(TestBakedMatrices) || defined(HybridBakedMatrices)
Texture2D(0, 15, skinMatrixTex, skinMatrixTexSampler)
#endif

//uniform int perDrawInt_1;

#if defined(VERTEX)
    Out(2) vec2 outTexCoord;
#if !defined(DepthPass)
    Out(0) vec3 outPos;
    Out(1) vec3 outNormal;
    Out(3) vec3 outWorldPos;
    Out(4) vec3 outWorldNormal;
    //Out(5) mat3 outTBN;
    Out(5) vec3 outT;
    Out(6) vec3 outB;
    Out(7) vec3 outN;

    Out(8) vec4 perInstanceDataOut;
#endif

#if defined(SKINNED) || defined(SKINNED2)
    mat4 GetBoneSkinMatrix(int joint, vec4 instanceData){
        return LoadBoneMatrix(joint);
    }
#elif defined(TestBakedMatrices) || defined(HybridBakedMatrices)
    mat4 FetchSkinMatrix(int joint, int frame){
        int row = joint * 3;
        vec4 row0 = texelFetch(skinMatrixTex, ivec2(frame, row), 0);
        vec4 row1 = texelFetch(skinMatrixTex, ivec2(frame, row + 1), 0);
        vec4 row2 = texelFetch(skinMatrixTex, ivec2(frame, row + 2), 0);
        return transpose(mat4(row0, row1, row2, vec4(0.0, 0.0, 0.0, 1.0)));
    }

    mat4 GetBoneSkinMatrix(int joint, vec4 instanceData){
        mat4 a = FetchSkinMatrix(joint, int(instanceData.x));
        if(instanceData.z <= 0.0) return a;
        mat4 b = FetchSkinMatrix(joint, int(instanceData.y));
        return a + (b - a) * instanceData.z;
    }
#else
    vec3 QMulV(vec4 q, vec3 v){
        return q.xyz * 2.0 * dot(q.xyz, v) +
            v * (q.w * q.w - dot(q.xyz, q.xyz)) +
            cross(q.xyz, v) * 2.0 * q.w;
    }

    mat4 GetBoneSkinMatrix(int joint, vec4 instanceData){
        int frameA = int(instanceData.x + 0.5);
        int frameB = int(instanceData.y + 0.5);
        int row = joint * 3;

        vec4 positionA = texelFetch(animTex, ivec2(frameA, row), 0);
        vec4 rotationA = texelFetch(animTex, ivec2(frameA, row + 1), 0);
        vec4 scaleA = texelFetch(animTex, ivec2(frameA, row + 2), 0);
        vec4 positionB = texelFetch(animTex, ivec2(frameB, row), 0);
        vec4 rotationB = texelFetch(animTex, ivec2(frameB, row + 1), 0);
        vec4 scaleB = texelFetch(animTex, ivec2(frameB, row + 2), 0);

        if(dot(rotationA, rotationB) < 0.0) rotationB = -rotationB;
        float blend = clamp(instanceData.z, 0.0, 1.0);
        vec3 position = mix(positionA.xyz, positionB.xyz, blend);
        vec4 rotation = normalize(mix(rotationA, rotationB, blend));
        vec3 scale = mix(scaleA.xyz, scaleB.xyz, blend);

        vec3 xBasis = QMulV(rotation, vec3(scale.x, 0.0, 0.0));
        vec3 yBasis = QMulV(rotation, vec3(0.0, scale.y, 0.0));
        vec3 zBasis = QMulV(rotation, vec3(0.0, 0.0, scale.z));
        return mat4(
            xBasis.x, xBasis.y, xBasis.z, 0.0,
            yBasis.x, yBasis.y, yBasis.z, 0.0,
            zBasis.x, zBasis.y, zBasis.z, 0.0,
            position.x, position.y, position.z, 1.0
        ) * invBindPose[joint];
    }
#endif

    mat4 GetSkinMatrix(vec4 instanceData){
    #ifdef TestTwoBone
        // Imported weights are not guaranteed to be sorted.
        int first = weights.x >= weights.y ? 0 : 1;
        int second = 1 - first;
        for(int i = 2; i < 4; ++i){
            if(weights[i] > weights[first]){
                second = first;
                first = i;
            }else if(weights[i] > weights[second]){
                second = i;
            }
        }

        vec2 topWeights = vec2(weights[first], weights[second]);
        float weightSum = topWeights.x + topWeights.y;
        mat4 skin = mat4(1.0);
        if(weightSum > 0.0){
            topWeights /= weightSum;
            int jointA = boneIds[first];
            int jointB = boneIds[second];
            mat4 poseA = GetBoneSkinMatrix(jointA, instanceData);
            mat4 poseB = GetBoneSkinMatrix(jointB, instanceData);
            skin = poseA * topWeights.x + poseB * topWeights.y;
        }
    #else
        mat4 pose0 = GetBoneSkinMatrix(boneIds.x, instanceData);
        mat4 pose1 = GetBoneSkinMatrix(boneIds.y, instanceData);
        mat4 pose2 = GetBoneSkinMatrix(boneIds.z, instanceData);
        mat4 pose3 = GetBoneSkinMatrix(boneIds.w, instanceData);
        mat4 skin = mat4(0.0);
        skin += pose0 * weights.x;
        skin += pose1 * weights.y;
        skin += pose2 * weights.z;
        skin += pose3 * weights.w;
    #endif
        return skin;
    }

    void main(){
        vec4 instanceData = GetPerInstanceData();
        mat4 skin = GetSkinMatrix(instanceData);
        vec4 localPos = skin * vec4(pos, 1.0);
        mat4 targetModelMatrix = GetModelMatrix();
        outTexCoord = texCoord;
        OutPosition = projection * view * targetModelMatrix * localPos;

    #if !defined(DepthPass)
        mat3 skinNormal = mat3(skin);
        vec3 localNormal = normalize(skinNormal * normal);
        vec3 localTangents = normalize(skinNormal * tangents);
        vec3 T = normalize(vec3(targetModelMatrix * vec4(localTangents, 0.0)));
        vec3 B = normalize(vec3(targetModelMatrix * vec4(cross(localTangents, localNormal), 0.0)));
        vec3 N = normalize(vec3(targetModelMatrix * vec4(localNormal, 0.0)));

        outPos = localPos.xyz;// pos;
        outNormal = localNormal;
        perInstanceDataOut = instanceData;

        //outTBN = mat3(T, B, N);
        outT = T;
        outB = B;
        outN = N;

        outWorldPos = vec3(targetModelMatrix * localPos); //vec3(targetModelMatrix * vec4(pos, 1.0));
        //vsOut.worldNormal = vec3(targetModelMatrix * vec4(normal, 0));
        outWorldNormal = normalize( mat3(transpose(inverse(targetModelMatrix))) * localNormal ); // for non-uniform scale objects

    #endif
    }
#endif

#if defined(FRAGMENT) && defined(DepthPass)
    In(2) vec2 outTexCoord;

    void main(){
        vec2 uv = outTexCoord * sizeOffset.xy + sizeOffset.zw;
        if(SampleTexture2D(mainTex, mainTexSampler, uv).a < cutoff) discard;
    }
#elif defined(FRAGMENT)
    #include Engine/ShaderLibrary/Core.glsl
    #include Engine/ShaderLibrary/Common.glsl
    #include Engine/ShaderLibrary/Surface.glsl
    #include Engine/ShaderLibrary/Shadows.glsl
    #include Engine/ShaderLibrary/Light.glsl
    #include Engine/ShaderLibrary/PBR.glsl

    In(0) vec3 outPos;
    In(1) vec3 outNormal;
    In(2) vec2 outTexCoord;
    In(3) vec3 outWorldPos;
    In(4) vec3 outWorldNormal;
    //In(5) mat3 outTBN;
    In(5) vec3 outT;
    In(6) vec3 outB;
    In(7) vec3 outN;

    In(8) vec4 perInstanceDataOut;

    #ifdef Deferred
        /*Out(9) vec4 gAlbedoSpec;
        Out(1) vec3 gPosition;
        Out(2) vec3 gNormal;
        Out(3) vec3 gEmission;
        Out(4) vec3 gOther;*/

        //layout(location = 0) out vec3 gPosition;
        layout(location = 0) out vec3 gNormal;
        layout(location = 1) out vec4 gAlbedoSpec;
        layout(location = 2) out vec4 gOther;
        layout(location = 3) out vec3 gEmission;

    #else
        Out(0) vec4 fragColor;
    #endif

    vec3 GetEmission(vec2 baseUV){
        vec4 map = ToLinear(SampleTexture2D(emissionMap, emissionMapSampler, baseUV)); //texture(emissionMap, baseUV);
        return (map.rgb * emissionColor.rgb) * emissionIntensity;
    }

    vec4 GetMask(vec2 baseUV){
        return SampleTexture2D(maskMap, maskMapSampler, baseUV);// texture(maskMap, baseUV);
    }

    float GetMetallic(vec2 baseUV){
        float _metallic = metallic;
        _metallic *= GetMask(baseUV).r;
        return _metallic;
    }

    float GetOcclusion(vec2 baseUV){
        //return 1.0;

        float strength = occlusion;
        float _occlusion = GetMask(baseUV).g;
        _occlusion = mix(_occlusion, 1.0, strength);
        return _occlusion;
    }

    vec3 GetNormal(mat3 TBN, vec2 uv){
        vec3 n = SampleTexture2D(normalMap, normalMapSampler, uv).xyz; // texture(normal, uv).xyz;
        n = n * 2.0 - 1.0;
        n.xy *= normalStrength;
        n = normalize(n);
        return normalize(TBN * n);
    }

    float Dither(vec2 fragCoord) {
        return fract(sin(dot(gl_FragCoord.xy, vec2(12.9898, 78.233))) * 43758.5453) * 0.001;
        //return fract(sin(dot(fragCoord, vec2(12.9898, 78.233))) * 43758.5453) * 0.003;
    }

    void main(){
        //vec4 sizeOffset = vec4(1.0, 1.0, 0.0, 0.0);
        vec2 uv = outTexCoord * sizeOffset.xy + sizeOffset.zw;
        vec4 base = ToLinear(SampleTexture2D(mainTex, mainTexSampler, uv)); //textureSRGB(mainTex, uv);
        if(base.a < cutoff) discard;
        base = base * color;
        
        /*vec3 normalMap = texture(normal, uv).rgb);
        vec3 _normal = normalize(normalMap * 2.0 - 1.0); // transforms from [-1,1] to [0,1] 
        _normal = normalize(fsIn.TBN * _normal);*/ 
        
        //vec3 _normal = GetNormal(mat3(outT, outB, outN), uv);// GetNormal(outTBN, uv);

        vec3 N = normalize(outN);
        vec3 T = normalize(outT);
        T = normalize(T - N * dot(N, T));
        vec3 B = normalize(cross(N, T));
        mat3 TBN = mat3(T, B, N);
        vec3 _normal = GetNormal(TBN, uv);

        vec3 viewPos = invView[3].xyz;

        Surface surface;
        surface.position = outWorldPos;
        surface.normal = _normal; //normalize(outWorldNormal); //outWorldNormal;// _normal;
        surface.viewDirection = normalize(viewPos - outWorldPos);
        surface.depth = -(view * vec4(outWorldPos, 1)).z;
        surface.color = base.rgb;
        surface.alpha = base.a;
        surface.occlusion = SampleTexture2D(maskMap, maskMapSampler, uv).r; //GetOcclusion(uv);
        surface.metallic = metallic * SampleTexture2D(maskMap, maskMapSampler, uv).b; //GetMetallic(uv);
        surface.roughness = clamp(roughness, 0.025, 1) * SampleTexture2D(maskMap, maskMapSampler, uv).g;
        surface.clearCoat = clearCoat;
        surface.clearCoatRoughness = clamp(clearCoatRoughness, 0.025, 1); //clearCoatRoughness;

        #ifdef Deferred
        
        //gPosition = surface.position;
        gNormal = vec3(pack_normal_octahedron(surface.normal), surface.clearCoat);
        gAlbedoSpec = vec4(surface.color.rgb, surface.clearCoatRoughness);
        gOther = vec4(surface.roughness, surface.metallic, surface.occlusion, perInstanceDataOut.w); //perDrawInt_1);
        gEmission = GetEmission(uv);
        /*gOther.r = surface.smoothness;
        gOther.g = surface.metallic;
        gOther.b = surface.occlusion;*/
        
        #else

        /*vec3 lightDir = normalize(_DirectionalLightDirections[0].xyz);
        float diff = max(dot(_normal, lightDir), 0.0);
        vec3 diffuse = diff * _DirectionalLightColors[0].rgb;
        vec4 texColor = base;
        vec3 ambient = _AmbientLight;// * texColor.rgb;
        fragColor = vec4((diffuse + ambient) * texColor.rgb, texColor.a);
        return;*/

        //fragColor = vec4(surface.normal, 1);
        //return;

        #if defined(Transparent)

        LightingResult lighting = GetFinalLighting(surface);
        vec3 finalColor = lighting.diffuse * surface.alpha + lighting.specular;
        fragColor = vec4(finalColor, surface.alpha);

        #else
        
        vec3 color = GetFinalColor(surface);
        color += GetEmission(uv);
        fragColor = vec4(color, surface.alpha);

        //fragColor = vec4(outWorldPos, 1);
        //return;

        //fragColor = vec4(gi.specular, surface.alpha);
        #endif
        
        #endif
    }
#endif
