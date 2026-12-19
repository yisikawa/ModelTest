// 基本ピクセルシェーダー（ソフトライティング + 5x5 PCFシャドウ + リムライト）

Texture2D    g_texDiffuse : register(t0);
SamplerState g_samLinear  : register(s0);

Texture2D<float>       g_texShadow : register(t1);
SamplerComparisonState g_samShadow : register(s1);

Texture2D    g_texToonRamp : register(t2);
SamplerState g_samClamp    : register(s2);

cbuffer CBPerFrame : register(b0)
{
    row_major float4x4 matView;
    row_major float4x4 matProj;
    float4             lightDir;
    float4             lightDiffuse;
    float4             lightAmbient;
    float4             lightSpecular;
    float4             eyePos;
    row_major float4x4 matLightView;
    row_major float4x4 matLightProj;
};

static const float shadowMapSize    = 2048.0f;
static const float minShadowBias    = 0.0005f;
static const float slopeShadowBias  = 0.0025f;
static const float specularPower    = 16.0f;
static const float specularStrength = 0.15f;
static const float rimPower         = 1.5f;
static const float rimStrength      = 0.08f;
static const bool  enableGamma      = false;
static const float toonRimModulation = 0.35f;  // 陰側のリム抑制(N・Lの累乗)
static const float toonRimAmount     = 0.30f;  // リム発生の閾値(0..1)
static const float toonRampBlur      = 0.03f;  // トゥーンランプ段差のぼかし幅(UV)

struct PS_INPUT
{
    float4 position     : SV_POSITION;
    float2 texcoord     : TEXCOORD0;
    float3 worldPos     : TEXCOORD1;
    float3 worldNormal  : TEXCOORD2;
    float4 posLightSpace: TEXCOORD3;
    bool   isFrontFace  : SV_IsFrontFace;
};

float ComputeHalfLambert(float3 normal, float3 lightDirToSurface)
{
    float diffuse = saturate(dot(normal, lightDirToSurface) * 0.5f + 0.5f);
    return diffuse * diffuse;
}

float ComputeBlinnSpecular(float3 normal, float3 lightDirToSurface, float3 viewDir)
{
    float3 halfDir = normalize(lightDirToSurface + viewDir);
    return pow(saturate(dot(normal, halfDir)), specularPower) * specularStrength;
}

float ComputeRim(float3 normal, float3 viewDir)
{
    return pow(1.0f - saturate(dot(normal, viewDir)), rimPower) * rimStrength;
}

float ComputeShadowBias(float3 normal, float3 lightDirToSurface)
{
    float ndotl = saturate(dot(normal, lightDirToSurface));
    return max(minShadowBias, slopeShadowBias * (1.0f - ndotl));
}

float SampleShadowPCF(float2 uv, float depth)
{
    float2 texelSize = float2(1.0f / shadowMapSize, 1.0f / shadowMapSize);
    float shadow = 0.0f;

    [unroll]
    for (int y = -2; y <= 2; ++y)
    {
        [unroll]
        for (int x = -2; x <= 2; ++x)
        {
            shadow += g_texShadow.SampleCmpLevelZero(
                g_samShadow,
                uv + float2((float)x, (float)y) * texelSize,
                depth);
        }
    }

    return shadow / 25.0f;
}

float ComputeShadow(float4 posLightSpace, float3 normal, float3 lightDirToSurface)
{
    float3 projCoord = posLightSpace.xyz / posLightSpace.w;
    float2 shadowUV  = projCoord.xy * float2(0.5f, -0.5f) + 0.5f;

    if (saturate(shadowUV.x) != shadowUV.x || saturate(shadowUV.y) != shadowUV.y)
        return 1.0f;

    // ライト空間の深度範囲外（far面より奥）は影なし扱い
    if (projCoord.z > 1.0f)
        return 1.0f;

    float bias = ComputeShadowBias(normal, lightDirToSurface);
    return SampleShadowPCF(shadowUV, projCoord.z - bias);
}

float3 SampleToonRamp(float u)
{
    // ランプの段差をぼかして、低ポリの面境界でトゥーンの帯が角張るのを抑える
    float3 c = g_texToonRamp.Sample(g_samClamp, float2(u, 0.5f)).rgb * 6.0f;
    c += g_texToonRamp.Sample(g_samClamp, float2(u - toonRampBlur, 0.5f)).rgb * 4.0f;
    c += g_texToonRamp.Sample(g_samClamp, float2(u + toonRampBlur, 0.5f)).rgb * 4.0f;
    c += g_texToonRamp.Sample(g_samClamp, float2(u - 2.0f * toonRampBlur, 0.5f)).rgb;
    c += g_texToonRamp.Sample(g_samClamp, float2(u + 2.0f * toonRampBlur, 0.5f)).rgb;
    return c / 16.0f;
}

float3 ApplyOutputGamma(float3 color)
{
    if (!enableGamma)
        return color;

    return pow(saturate(color), 1.0f / 2.2f);
}

float4 main(PS_INPUT input) : SV_TARGET
{
    float3 N = normalize(input.worldNormal);
    if (!input.isFrontFace)
        N = -N;
    float3 L = normalize(-lightDir.xyz);
    float3 V = normalize(eyePos.xyz - input.worldPos);

    float4 tex = g_texDiffuse.Sample(g_samLinear, input.texcoord);
    clip(tex.a - 0.1f);

    float diffuse  = ComputeHalfLambert(N, L);
    float specular = ComputeBlinnSpecular(N, L, V);
    float shadow   = ComputeShadow(input.posLightSpace, N, L);
    float rim      = ComputeRim(N, V);

#ifdef TOON
    // セルシェーディング: N・Lをランプテクスチャで階調化(影中は暗部側へ)
    float ndotl        = saturate(dot(N, L));
    float shadowFactor = smoothstep(0.15f, 0.85f, shadow);
    float rampU        = ndotl * shadowFactor;
    float3 band        = SampleToonRamp(rampU);

    float spec = smoothstep(0.3f * specularStrength, 0.8f * specularStrength, specular * shadowFactor) * specularStrength;

    float rimT    = (rim / rimStrength) * pow(ndotl, toonRimModulation);
    float rimToon = smoothstep(toonRimAmount - 0.10f, toonRimAmount + 0.10f, rimT) * rimStrength;

    float3 lighting = band * (lightAmbient.rgb + lightDiffuse.rgb)
                    + spec * lightSpecular.rgb
                    + rimToon * lightDiffuse.rgb;
#else
    float3 lighting = lightAmbient.rgb
                    + shadow * diffuse  * lightDiffuse.rgb
                    + shadow * specular * lightSpecular.rgb
                    + rim * lightDiffuse.rgb;
#endif

    float3 finalColor = tex.rgb * lighting;
    finalColor = ApplyOutputGamma(finalColor);
    return float4(finalColor, tex.a);
}
