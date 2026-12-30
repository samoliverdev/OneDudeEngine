#pragma BeginProperties
    Texture2D mainTex White
    Float columns 1 1 256
    Float rows 1 1 256
    Float intensity 1 0 32
#pragma EndProperties

#pragma BeginPassDef
    Name MainPass
    SupportInstancing true
    DrawType INSTANCING

    CullFace NONE
    DepthTest LESS
    DepthMask False
    Blend SRC_ALPHA ONE
    RenderPass DefaultWindows Forward
#pragma EndPassDef

#include Engine/ShaderLibrary/Base.glsl
#include Standard/Shaders/BaseParticle.glsl

BeginUniform(0, 0, Main)
    Uniform float columns;
    Uniform float rows;
    Uniform float intensity;
EndUniform()
Texture2D(0, 1, mainTex, mainSampler)

#if defined(VERTEX) && defined(MainPass)
    Out(0) vec4 frameUV;
    Out(2) float blendWeight;
    Out(1) vec4 outColor;

    void main(){
        mat4 targetModelMatrix = GetModelMatrix();
        vec2 grid = max(floor(vec2(columns, rows) + 0.5), vec2(1.0));
        float frame = GetParticleFrame();
        frameUV = vec4(ParticleFrameUV(texCoord.xy, grid, frame),
                       ParticleFrameUV(texCoord.xy, grid, frame + 1.0));
        blendWeight = fract(frame);
        OutPosition = projection * view * targetModelMatrix * GetLocalPos();
        outColor = GetColor();
    }
#endif

#if defined(FRAGMENT) && defined(MainPass)
    #include Engine/ShaderLibrary/Core.glsl

    In(0) vec4 frameUV;
    In(2) float blendWeight;
    In(1) vec4 outColor;

    Out(0) vec4 fragColor;

    void main(){
        vec4 a = ToLinear(SampleTexture2D(mainTex, mainSampler, frameUV.xy));
        vec4 b = ToLinear(SampleTexture2D(mainTex, mainSampler, frameUV.zw));
        vec4 texColor = mix(a, b, blendWeight);
        fragColor = texColor * outColor;
        fragColor.rgb *= intensity;
    }
#endif
