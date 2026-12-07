#pragma BeginPassDef
    Name MainPass
    DepthTest DISABLE
    RenderPass PostProssing
#pragma EndPassDef

#include Engine/ShaderLibrary/Base.glsl
#include Engine/ShaderLibrary/Vertex.glsl

BeginUniform(0, 0, Main)
    Uniform vec4 agxCurve;
EndUniform()
Texture2D(0, 1, mainTex, mainSampler)

#if defined(VERTEX) && defined(MainPass)
    Out(0) vec2 _texCoord;

    void main(){
        _texCoord = texCoord.xy;
        OutPosition = GetLocalPos();
    }
#endif

#if defined(FRAGMENT) && defined(MainPass)
    In(0) vec2 _texCoord;
    Out(0) vec4 fragColor;

    // Unity URP's analytic SDR AgX transform, with Rec.709 in/out.
    // https://github.com/Unity-Technologies/Graphics/blob/master/Packages/com.unity.render-pipelines.core/ShaderLibrary/Color.hlsl
    // GLSL matrix constructors take columns.
    const mat3 agxInset = mat3(
        0.5448147465, 0.1404169485, 0.0888104196,
        0.3737873984, 0.7541375546, 0.1788717564,
        0.0813978551, 0.1054454970, 0.7323178240
    );
    const mat3 agxOutset = mat3(
         1.9648874117, -0.2993133649, -0.1643527425,
        -0.8559884957,  1.3263979646, -0.2381839694,
        -0.1088989160, -0.0270845997,  1.4025367120
    );

    vec3 AgXTonemap(vec3 color){
        const float inputMidGrey = 0.18;
        const float inputWhite = 16.29;
        const float whiteDistance = inputWhite - inputMidGrey;
        vec3 x = min(agxInset * max(color, vec3(0.0)), vec3(inputWhite));

        float midGrey = agxCurve.y;
        float headroom = 1.0 - midGrey;
        vec3 toePower = pow(x, vec3(agxCurve.x));
        vec3 toe = toePower / (toePower + agxCurve.z);

        vec3 distanceFromMidGrey = max(x - inputMidGrey, vec3(0.0));
        vec3 shoulderSlope = agxCurve.w * distanceFromMidGrey / headroom;
        vec3 shoulder = midGrey + headroom *
            (shoulderSlope + distanceFromMidGrey * distanceFromMidGrey / (whiteDistance * whiteDistance)) /
            (1.0 + shoulderSlope);

        vec3 mapped = mix(toe, shoulder, step(vec3(inputMidGrey), x));
        return max(agxOutset * min(mapped, vec3(1.0)), vec3(0.0));
    }

    void main(){
        vec3 color = SampleTexture2D(mainTex, mainSampler, _texCoord).rgb;
        fragColor = vec4(AgXTonemap(color), 1.0);
    }
#endif
