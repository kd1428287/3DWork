#include "inc_KdSpriteShader.hlsli"
#include "../PerlinNoise.hlsli"

// KdSpriteShader::cbInkと並びを一致させる
cbuffer cbInk : register(b2)
{
	float g_progress;		// 広がり(0〜1)
	float g_aspect;			// 矩形の幅/高さ
	float g_noiseScale;
	float g_roughness;		// 縁の凹凸の振幅

	float g_tendril;		// 角度方向のにじみ量
	float g_tendrilFreq;
	float g_softness;
	float g_shapePower;		// 最終形。2=楕円、大きいほど角丸矩形

	float g_seed;
	float g_time;
	float2 _inkPad;
};

//============================================
// インクの染み ピクセルシェーダ(g_color=墨色+不透明度)
//============================================
float4 main(VSOutput In) : SV_Target0
{
	// 凹凸が矩形からはみ出さないよう、余白ぶん縮めて-1〜1に正規化する
	float2 q = (In.UV - 0.5) * 2.0 * (1.0 + g_roughness + g_tendril);
	float2 a = pow(abs(q), float2(g_shapePower, g_shapePower));
	float d = pow(a.x + a.y, 1.0 / g_shapePower);	// 最終形の距離(縁が1)

	float2 p = q * float2(g_aspect, 1.0);
	float2 dir = q / max(length(q), 1e-4);
	float t = g_time * 0.15;

	float n = PerlinFbm2D(p * g_noiseScale + g_seed + float2(t, 0.0), 4);
	float f = PerlinNoise3D(float3(dir * g_tendrilFreq, d * 1.5 + g_seed + t));

	// 中心付近は揺らさない
	d += (n * g_roughness + f * g_tendril) * saturate(d * 2.0);

	float front = g_progress * (1.0 + g_softness);
	float cover = saturate((front - d) / max(g_softness, 1e-4));

	clip(cover - 0.004);
	return float4(g_color.rgb, g_color.a * cover);
}
