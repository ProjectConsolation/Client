float4 PixelToClip : register(c0);

struct VsIn
{
    float2 pos : POSITION;
    float2 uv : TEXCOORD0;
};

struct VsOut
{
    float4 pos : POSITION;
    float2 uv : TEXCOORD0;
};

VsOut VS_Main(VsIn v)
{
    VsOut o;
    o.pos = float4(v.pos.x * PixelToClip.x + PixelToClip.z, v.pos.y * PixelToClip.y + PixelToClip.w, 0.0, 1.0);
    o.uv = v.uv;
    return o;
}

float4 BaseColor : register(c0);
float4 CxMult : register(c1);
float4 CxAdd : register(c2);
float4 UvClamp : register(c4);
float4 ImageParms : register(c5);
sampler2D Tex : register(s0);

float4 Finish(float4 c)
{
    c = saturate(c * CxMult + CxAdd);
    return float4(c.rgb * c.a, c.a);
}

float4 PS_Solid(float2 uv : TEXCOORD0) : COLOR
{
    return Finish(BaseColor);
}

float4 PS_Image(float2 uv : TEXCOORD0) : COLOR
{
    const float2 lo = UvClamp.xy;
    const float2 hi = UvClamp.zw;
    const float2 size = max(hi - lo, 1e-6);
    const float2 repeated = lo + frac((uv - lo) / size) * size;
    const float2 clamped = clamp(uv, lo + ImageParms.zw, hi - ImageParms.zw);
    const float2 st = lerp(clamped, repeated, ImageParms.x);
    return Finish(tex2Dgrad(Tex, st, ddx(uv), ddy(uv)));
}

float4 PS_Text(float2 uv : TEXCOORD0) : COLOR
{

    return Finish(float4(BaseColor.rgb, BaseColor.a * tex2D(Tex, uv).a));
}

sampler2D PlaneCr : register(s1);
sampler2D PlaneCb : register(s2);
sampler2D PlaneA : register(s3);

float4 PS_Video(float2 uv : TEXCOORD0) : COLOR
{
    float3 c = tex2D(Tex, uv).x * 1.164123535;
    c += tex2D(PlaneCr, uv).x * float3(1.595794678, -0.813476563, 0.0);
    c += tex2D(PlaneCb, uv).x * float3(0.0, -0.391448975, 2.017822266);
    c += float3(-0.87065506, 0.529705048, -1.081668854);
    return Finish(float4(saturate(c), BaseColor.x > 0.0 ? tex2D(PlaneA, uv).x : 1.0));
}
