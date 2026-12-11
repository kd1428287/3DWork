
#include "inc_KdPostProcessShader.hlsli"

Texture2D g_inputTex : register(t0);
SamplerState g_ss : register(s0);

// ※C++側cbBloomInfo・BloomUp.hlslと並びを一致させる事
cbuffer cbBloom : register(b0)
{
	float2 g_texelSize; // 入力テクスチャの1テクセルのUVサイズ
	float g_threshold; // 抽出のしきい値(0で全体を使う)
	float g_radius; // Up用(ここでは未使用)

	float g_useKaris; // 1=輝度重み付き平均(最初の段のみ。輝点のちらつき対策)
	float3 _blank;
};

float Luma(float3 c)
{
	return dot(c, float3(0.2126f, 0.7152f, 0.0722f));
}

// offsetはテクセル単位
float3 Fetch(float2 uv, float2 offset)
{
	float3 c = g_inputTex.Sample(g_ss, uv + offset * g_texelSize).rgb;
	return max(c - g_threshold, 0.0f);
}

// 13タップのダウンサンプル(1/2へ縮小)
float4 main(VSOutput In) : SV_Target0
{
	float2 uv = In.UV;

	float3 a = Fetch(uv, float2(-2.0f, 2.0f));
	float3 b = Fetch(uv, float2(0.0f, 2.0f));
	float3 c = Fetch(uv, float2(2.0f, 2.0f));
	float3 d = Fetch(uv, float2(-2.0f, 0.0f));
	float3 e = Fetch(uv, float2(0.0f, 0.0f));
	float3 f = Fetch(uv, float2(2.0f, 0.0f));
	float3 g = Fetch(uv, float2(-2.0f, -2.0f));
	float3 h = Fetch(uv, float2(0.0f, -2.0f));
	float3 i = Fetch(uv, float2(2.0f, -2.0f));
	float3 j = Fetch(uv, float2(-1.0f, 1.0f));
	float3 k = Fetch(uv, float2(1.0f, 1.0f));
	float3 l = Fetch(uv, float2(-1.0f, -1.0f));
	float3 m = Fetch(uv, float2(1.0f, -1.0f));

	// 重なり合う5つの4タップ平均(中央が0.5、四隅が各0.125)
	float3 g0 = (a + b + d + e) * 0.25f;
	float3 g1 = (b + c + e + f) * 0.25f;
	float3 g2 = (d + e + g + h) * 0.25f;
	float3 g3 = (e + f + h + i) * 0.25f;
	float3 g4 = (j + k + l + m) * 0.25f;

	float3 result;
	if (g_useKaris > 0.5f)
	{
		// 明るい平均ほど重みを下げ、極端に明るい1粒がにじみを支配しないようにする
		float w0 = 0.125f / (1.0f + Luma(g0));
		float w1 = 0.125f / (1.0f + Luma(g1));
		float w2 = 0.125f / (1.0f + Luma(g2));
		float w3 = 0.125f / (1.0f + Luma(g3));
		float w4 = 0.5f / (1.0f + Luma(g4));
		result = (g0 * w0 + g1 * w1 + g2 * w2 + g3 * w3 + g4 * w4) / (w0 + w1 + w2 + w3 + w4);
	}
	else
	{
		result = g4 * 0.5f + (g0 + g1 + g2 + g3) * 0.125f;
	}

	// alpha=1：Alphaブレンドでも上書きになる
	return float4(result, 1.0f);
}
