
#include "inc_KdPostProcessShader.hlsli"

Texture2D g_inputTex : register(t0);
SamplerState g_ss : register(s0);

// ※C++側cbBloomInfo・BloomDown.hlslと並びを一致させる事
cbuffer cbBloom : register(b0)
{
	float2 g_texelSize; // 入力テクスチャの1テクセルのUVサイズ
	float g_threshold; // Down用(ここでは未使用)
	float g_radius; // ぼかし半径(テクセル倍率)

	float g_useKaris; // Down用(ここでは未使用)
	float3 _blank;
};

// 3x3テントフィルタのアップサンプル。Addブレンドで1段上のRTへ加算する
float4 main(VSOutput In) : SV_Target0
{
	float2 uv = In.UV;
	float2 d = g_texelSize * g_radius;

	float3 c = 0;
	c += g_inputTex.Sample(g_ss, uv + float2(-d.x, d.y)).rgb;
	c += g_inputTex.Sample(g_ss, uv + float2(0.0f, d.y)).rgb * 2.0f;
	c += g_inputTex.Sample(g_ss, uv + float2(d.x, d.y)).rgb;

	c += g_inputTex.Sample(g_ss, uv + float2(-d.x, 0.0f)).rgb * 2.0f;
	c += g_inputTex.Sample(g_ss, uv).rgb * 4.0f;
	c += g_inputTex.Sample(g_ss, uv + float2(d.x, 0.0f)).rgb * 2.0f;

	c += g_inputTex.Sample(g_ss, uv + float2(-d.x, -d.y)).rgb;
	c += g_inputTex.Sample(g_ss, uv + float2(0.0f, -d.y)).rgb * 2.0f;
	c += g_inputTex.Sample(g_ss, uv + float2(d.x, -d.y)).rgb;

	// alpha=1：Addブレンド(SRC_ALPHA, ONE)でRGBがそのまま加算される
	return float4(c / 16.0f, 1.0f);
}
